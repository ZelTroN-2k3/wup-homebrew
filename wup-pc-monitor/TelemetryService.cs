using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.Win32;

namespace WupPcMonitor;

public sealed class ProcEntry
{
    public string Name { get; set; } = "";
    public ushort CpuX10 { get; set; }
    public uint RamMb { get; set; }
}

public sealed class PcSnapshot
{
    public ushort Seq { get; set; }
    public string HostName { get; set; } = Environment.MachineName;
    public string CpuName { get; set; } = "CPU";
    public string GpuName { get; set; } = "GPU";
    public string PcIp { get; set; } = "0.0.0.0";

    public byte CpuPct { get; set; }
    public byte CpuCores { get; set; }
    public byte[] CorePct { get; set; } = new byte[32];
    public ushort CpuMhz { get; set; }
    public short CpuTempC { get; set; } = -1;
    public ushort ProcCount { get; set; }
    public uint ThreadCount { get; set; }
    public uint UptimeSec { get; set; }

    public byte RamPct { get; set; }
    public uint RamUsedMb { get; set; }
    public uint RamTotalMb { get; set; }
    public uint RamAvailMb { get; set; }
    public uint RamCommitMb { get; set; }

    public byte GpuPct { get; set; }
    public short GpuTempC { get; set; } = -1;
    public byte GpuFanPct { get; set; } = 255;
    public uint VramUsedMb { get; set; }
    public uint VramTotalMb { get; set; }
    public ushort GpuMhz { get; set; }
    public ushort GpuPowerW { get; set; }

    public byte DiskPct { get; set; }
    public uint DiskReadKbs { get; set; }
    public uint DiskWriteKbs { get; set; }
    public string Drv0Lbl { get; set; } = "C:";
    public uint Drv0FreeGb10 { get; set; }
    public uint Drv0TotGb10 { get; set; }
    public string Drv1Lbl { get; set; } = "";
    public uint Drv1FreeGb10 { get; set; }
    public uint Drv1TotGb10 { get; set; }

    public string NetName { get; set; } = "LAN";
    public uint NetRxKbs { get; set; }
    public uint NetTxKbs { get; set; }
    public uint NetLinkMbps { get; set; }

    public ProcEntry[] Procs { get; set; } = Enumerable.Range(0, 8).Select(_ => new ProcEntry()).ToArray();
}

public sealed class TelemetryService : IDisposable
{
    public const int Port = 28820;
    public const uint Magic = 0x4D505557u; // "WUPM"

    private readonly CancellationTokenSource _cts = new();
    private UdpClient? _udp;
    private ushort _seq;

    private string? _lastPadIp;
    private DateTime _lastPadSeen = DateTime.MinValue;
    public string? ManualPadIp { get; set; }
    public bool BroadcastEnabled { get; set; } = true;

    public string? ConnectedPadIp => (DateTime.UtcNow - _lastPadSeen).TotalSeconds < 10 ? _lastPadIp : null;
    public PcSnapshot Latest { get; private set; } = new();
    public event Action<PcSnapshot>? OnSnapshot;

    // Static hardware info
    private string _cpuName = "CPU";
    private ushort _cpuMhz;
    private string _gpuNameFallback = "GPU";
    private uint _gpuVramFallbackMb;
    private bool _hasNvidiaSmi;

    // Per-core CPU deltas via NtQuerySystemInformation
    private long[]? _prevIdle;
    private long[]? _prevKernel;
    private long[]? _prevUser;

    // PDH language-independent disk & GPU counters
    private IntPtr _pdhQuery = IntPtr.Zero;
    private IntPtr _pdhDiskPct = IntPtr.Zero;
    private IntPtr _pdhDiskRead = IntPtr.Zero;
    private IntPtr _pdhDiskWrite = IntPtr.Zero;
    private IntPtr _pdhGpuUtil = IntPtr.Zero;
    private bool _pdhReady;

    // Network delta
    private long _prevNetRx = -1, _prevNetTx = -1;
    private DateTime _prevNetTime = DateTime.UtcNow;

    // Process CPU delta
    private readonly Dictionary<int, TimeSpan> _prevProcCpu = new();
    private DateTime _prevProcTime = DateTime.UtcNow;
    private ProcEntry[] _cachedProcs = Enumerable.Range(0, 8).Select(_ => new ProcEntry()).ToArray();
    private int _cachedProcCount;
    private uint _cachedThreadCount;

    // GPU async cache
    private readonly object _gpuLock = new();
    private string _gpuName = "GPU";
    private byte _gpuPct;
    private short _gpuTemp = -1;
    private byte _gpuFan = 255;
    private uint _vramUsed, _vramTotal;
    private ushort _gpuMhz, _gpuPowerW;

    public void Start()
    {
        InitStaticInfo();
        InitPdh();
        try
        {
            _udp = new UdpClient(new IPEndPoint(IPAddress.Any, Port));
            _udp.EnableBroadcast = true;
            // Ignore ICMP Port Unreachable resets on Windows
            const int SIO_UDP_CONNRESET = -1744830452;
            try { _udp.Client.IOControl((IOControlCode)SIO_UDP_CONNRESET, new byte[] { 0, 0, 0, 0 }, null); } catch { }
        }
        catch
        {
            _udp = new UdpClient();
            _udp.EnableBroadcast = true;
        }

        Task.Run(() => ListenLoopAsync(_cts.Token));
        Task.Run(() => GpuPollLoopAsync(_cts.Token));
        Task.Run(() => SampleAndSendLoopAsync(_cts.Token));
    }

    private void InitStaticInfo()
    {
        try
        {
            using var k = Registry.LocalMachine.OpenSubKey(@"HARDWARE\DESCRIPTION\System\CentralProcessor\0");
            if (k != null)
            {
                var raw = (k.GetValue("ProcessorNameString") as string ?? "CPU").Trim();
                _cpuName = CleanHardwareName(raw, 39);
                var mhz = k.GetValue("~MHz");
                if (mhz is int m && m > 0) _cpuMhz = (ushort)Math.Clamp(m, 0, 65535);
            }
        }
        catch { }

        try
        {
            using var k = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0000");
            if (k != null)
            {
                var raw = (k.GetValue("DriverDesc") as string ?? "GPU").Trim();
                _gpuNameFallback = CleanHardwareName(raw, 39);
                _gpuName = _gpuNameFallback;
                var q = k.GetValue("HardwareInformation.qwMemorySize");
                if (q is long ql && ql > 0) _gpuVramFallbackMb = (uint)(ql / (1024L * 1024L));
                else if (k.GetValue("HardwareInformation.MemorySize") is int mi && mi > 0) _gpuVramFallbackMb = (uint)((uint)mi / (1024u * 1024u));
                _vramTotal = _gpuVramFallbackMb;
            }
        }
        catch { }

        // Detect nvidia-smi availability
        _hasNvidiaSmi = FindNvidiaSmi() != null;
    }

    private static string? FindNvidiaSmi()
    {
        string[] paths =
        {
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), "nvidia-smi.exe"),
            @"C:\Program Files\NVIDIA Corporation\NVSMI\nvidia-smi.exe"
        };
        return paths.FirstOrDefault(File.Exists);
    }

    private static string CleanHardwareName(string s, int maxLen)
    {
        s = s.Replace("(R)", "").Replace("(TM)", "").Replace("CPU", "").Replace("Processor", "");
        while (s.Contains("  ")) s = s.Replace("  ", " ");
        int at = s.IndexOf('@');
        if (at > 0) s = s[..at];
        s = s.Trim();
        return s.Length > maxLen ? s[..maxLen] : s;
    }

    private void InitPdh()
    {
        try
        {
            if (PdhOpenQuery(IntPtr.Zero, IntPtr.Zero, out _pdhQuery) == 0)
            {
                PdhAddEnglishCounterW(_pdhQuery, @"\PhysicalDisk(_Total)\% Disk Time", IntPtr.Zero, out _pdhDiskPct);
                PdhAddEnglishCounterW(_pdhQuery, @"\PhysicalDisk(_Total)\Disk Read Bytes/sec", IntPtr.Zero, out _pdhDiskRead);
                PdhAddEnglishCounterW(_pdhQuery, @"\PhysicalDisk(_Total)\Disk Write Bytes/sec", IntPtr.Zero, out _pdhDiskWrite);
                PdhAddEnglishCounterW(_pdhQuery, @"\GPU Engine(*engtype_3D)\Utilization Percentage", IntPtr.Zero, out _pdhGpuUtil);
                PdhCollectQueryData(_pdhQuery);
                _pdhReady = true;
            }
        }
        catch { _pdhReady = false; }
    }

    private async Task ListenLoopAsync(CancellationToken ct)
    {
        while (!ct.IsCancellationRequested && _udp != null)
        {
            try
            {
                var res = await _udp.ReceiveAsync(ct);
                if (res.Buffer.Length >= 4 && Encoding.ASCII.GetString(res.Buffer, 0, Math.Min(res.Buffer.Length, 10)).StartsWith("WUPM_HELLO"))
                {
                    _lastPadIp = res.RemoteEndPoint.Address.ToString();
                    _lastPadSeen = DateTime.UtcNow;
                }
            }
            catch (OperationCanceledException) { break; }
            catch { await Task.Delay(150, ct); }
        }
    }

    private async Task GpuPollLoopAsync(CancellationToken ct)
    {
        var smi = FindNvidiaSmi();
        while (!ct.IsCancellationRequested)
        {
            if (smi != null)
            {
                try
                {
                    using var p = new Process();
                    p.StartInfo = new ProcessStartInfo
                    {
                        FileName = smi,
                        Arguments = "--query-gpu=name,utilization.gpu,temperature.gpu,fan.speed,memory.used,memory.total,clocks.gr,power.draw --format=csv,noheader,nounits",
                        UseShellExecute = false,
                        RedirectStandardOutput = true,
                        CreateNoWindow = true
                    };
                    p.Start();
                    string line = (await p.StandardOutput.ReadLineAsync(ct)) ?? "";
                    await p.WaitForExitAsync(ct);
                    var parts = line.Split(',');
                    if (parts.Length >= 8)
                    {
                        lock (_gpuLock)
                        {
                            _gpuName = CleanHardwareName(parts[0].Trim(), 39);
                            _gpuPct = (byte)Math.Clamp(ParseDouble(parts[1]), 0, 100);
                            double t = ParseDouble(parts[2], -1);
                            _gpuTemp = t >= 0 ? (short)Math.Clamp(t, 0, 150) : (short)-1;
                            double fn = ParseDouble(parts[3], -1);
                            _gpuFan = fn >= 0 ? (byte)Math.Clamp(fn, 0, 100) : (byte)255;
                            _vramUsed = (uint)Math.Max(0, ParseDouble(parts[4]));
                            _vramTotal = (uint)Math.Max(0, ParseDouble(parts[5]));
                            _gpuMhz = (ushort)Math.Clamp(ParseDouble(parts[6]), 0, 65535);
                            _gpuPowerW = (ushort)Math.Clamp(ParseDouble(parts[7]), 0, 2000);
                        }
                    }
                }
                catch { }
            }
            try { await Task.Delay(1000, ct); } catch { break; }
        }
    }

    private static double ParseDouble(string s, double def = 0)
    {
        s = s.Trim();
        return double.TryParse(s, NumberStyles.Float, CultureInfo.InvariantCulture, out double v) ? v : def;
    }

    private async Task SampleAndSendLoopAsync(CancellationToken ct)
    {
        int tick = 0;
        while (!ct.IsCancellationRequested)
        {
            try
            {
                if (tick % 3 == 0) SampleProcesses();
                var snap = CaptureSnapshot();
                Latest = snap;
                OnSnapshot?.Invoke(snap);
                SendPacket(Serialize(snap));
                tick++;
            }
            catch { }
            try { await Task.Delay(500, ct); } catch { break; }
        }
    }

    private void SampleProcesses()
    {
        try
        {
            var now = DateTime.UtcNow;
            double dtMs = Math.Max(100, (now - _prevProcTime).TotalMilliseconds);
            _prevProcTime = now;
            int ncpu = Math.Max(1, Environment.ProcessorCount);

            var procs = Process.GetProcesses();
            _cachedProcCount = procs.Length;
            uint threads = 0;
            var list = new List<(string name, double cpu, uint ram)>(procs.Length);
            var seen = new HashSet<int>();

            foreach (var pr in procs)
            {
                try
                {
                    seen.Add(pr.Id);
                    threads += (uint)pr.Threads.Count;
                    uint ram = (uint)(pr.WorkingSet64 / (1024L * 1024L));
                    double cpu = 0;
                    if (pr.Id != 0)
                    {
                        var total = pr.TotalProcessorTime;
                        if (_prevProcCpu.TryGetValue(pr.Id, out var prev))
                        {
                            double deltaMs = (total - prev).TotalMilliseconds;
                            cpu = Math.Clamp((deltaMs / (dtMs * ncpu)) * 100.0, 0, 100);
                        }
                        _prevProcCpu[pr.Id] = total;
                    }
                    if (pr.Id != 0) list.Add((pr.ProcessName, cpu, ram));
                }
                catch { }
                finally { pr.Dispose(); }
            }
            _cachedThreadCount = threads;

            // Prune exited PIDs
            foreach (var k in _prevProcCpu.Keys.Where(k => !seen.Contains(k)).ToList())
                _prevProcCpu.Remove(k);

            var top = list.OrderByDescending(x => x.cpu >= 0.5 ? x.cpu * 1000.0 + x.ram : x.ram * 0.01)
                          .Take(8)
                          .ToList();
            var arr = new ProcEntry[8];
            for (int i = 0; i < 8; i++)
            {
                if (i < top.Count)
                {
                    arr[i] = new ProcEntry
                    {
                        Name = top[i].name.Length > 19 ? top[i].name[..19] : top[i].name,
                        CpuX10 = (ushort)Math.Clamp(Math.Round(top[i].cpu * 10.0), 0, 1000),
                        RamMb = top[i].ram
                    };
                }
                else arr[i] = new ProcEntry();
            }
            _cachedProcs = arr;
        }
        catch { }
    }

    private PcSnapshot CaptureSnapshot()
    {
        var s = new PcSnapshot
        {
            Seq = ++_seq,
            HostName = Environment.MachineName,
            CpuName = _cpuName,
            CpuMhz = _cpuMhz,
            PcIp = GetLocalLanIp(),
            ProcCount = (ushort)Math.Clamp(_cachedProcCount, 0, 65535),
            ThreadCount = _cachedThreadCount,
            UptimeSec = (uint)(Environment.TickCount64 / 1000L),
            Procs = _cachedProcs
        };

        // 1. CPU total & per-core via NtQuerySystemInformation
        SampleCpuCores(s);

        // 2. RAM via GlobalMemoryStatusEx
        var ms = new MEMORYSTATUSEX { dwLength = (uint)Marshal.SizeOf<MEMORYSTATUSEX>() };
        if (GlobalMemoryStatusEx(ref ms))
        {
            s.RamTotalMb = (uint)(ms.ullTotalPhys / (1024UL * 1024UL));
            s.RamAvailMb = (uint)(ms.ullAvailPhys / (1024UL * 1024UL));
            s.RamUsedMb = s.RamTotalMb > s.RamAvailMb ? s.RamTotalMb - s.RamAvailMb : 0;
            s.RamPct = (byte)Math.Clamp((int)ms.dwMemoryLoad, 0, 100);
            ulong commit = ms.ullTotalPageFile > ms.ullAvailPageFile ? ms.ullTotalPageFile - ms.ullAvailPageFile : 0;
            s.RamCommitMb = (uint)(commit / (1024UL * 1024UL));
        }

        // 3. PDH Disk + fallback GPU %
        if (_pdhReady)
        {
            PdhCollectQueryData(_pdhQuery);
            s.DiskPct = (byte)Math.Clamp(ReadPdhDouble(_pdhDiskPct), 0, 100);
            s.DiskReadKbs = (uint)Math.Max(0, ReadPdhDouble(_pdhDiskRead) / 1024.0);
            s.DiskWriteKbs = (uint)Math.Max(0, ReadPdhDouble(_pdhDiskWrite) / 1024.0);
        }

        // 4. GPU from NVIDIA cache or fallback
        lock (_gpuLock)
        {
            s.GpuName = _gpuName;
            s.GpuPct = _hasNvidiaSmi ? _gpuPct : (byte)Math.Clamp(_pdhReady ? ReadPdhDouble(_pdhGpuUtil) : 0, 0, 100);
            s.GpuTempC = _gpuTemp;
            s.GpuFanPct = _gpuFan;
            s.VramUsedMb = _vramUsed;
            s.VramTotalMb = _vramTotal > 0 ? _vramTotal : _gpuVramFallbackMb;
            s.GpuMhz = _gpuMhz;
            s.GpuPowerW = _gpuPowerW;
        }

        // 5. Drives C: and D: (first 2 fixed ready drives)
        try
        {
            var fixedDrives = DriveInfo.GetDrives().Where(d => d.IsReady && d.DriveType == DriveType.Fixed).Take(2).ToList();
            if (fixedDrives.Count >= 1)
            {
                s.Drv0Lbl = fixedDrives[0].Name.TrimEnd('\\');
                s.Drv0FreeGb10 = (uint)(fixedDrives[0].AvailableFreeSpace * 10L / (1024L * 1024L * 1024L));
                s.Drv0TotGb10 = (uint)(fixedDrives[0].TotalSize * 10L / (1024L * 1024L * 1024L));
            }
            if (fixedDrives.Count >= 2)
            {
                s.Drv1Lbl = fixedDrives[1].Name.TrimEnd('\\');
                s.Drv1FreeGb10 = (uint)(fixedDrives[1].AvailableFreeSpace * 10L / (1024L * 1024L * 1024L));
                s.Drv1TotGb10 = (uint)(fixedDrives[1].TotalSize * 10L / (1024L * 1024L * 1024L));
            }
        }
        catch { }

        // 6. Network RX/TX KB/s
        SampleNetwork(s);

        return s;
    }

    private void SampleCpuCores(PcSnapshot s)
    {
        int ncpu = Math.Clamp(Environment.ProcessorCount, 1, 32);
        s.CpuCores = (byte)ncpu;
        int structSize = Marshal.SizeOf<SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION>();
        int bufSize = structSize * ncpu;
        IntPtr ptr = Marshal.AllocHGlobal(bufSize);
        try
        {
            if (NtQuerySystemInformation(8 /* SystemProcessorPerformanceInformation */, ptr, bufSize, out _) == 0)
            {
                if (_prevIdle == null || _prevIdle.Length != ncpu)
                {
                    _prevIdle = new long[ncpu];
                    _prevKernel = new long[ncpu];
                    _prevUser = new long[ncpu];
                    for (int i = 0; i < ncpu; i++)
                    {
                        var info = Marshal.PtrToStructure<SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION>(ptr + i * structSize);
                        _prevIdle[i] = info.IdleTime;
                        _prevKernel[i] = info.KernelTime;
                        _prevUser[i] = info.UserTime;
                    }
                    return;
                }

                long sumBusy = 0, sumTotal = 0;
                for (int i = 0; i < ncpu; i++)
                {
                    var info = Marshal.PtrToStructure<SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION>(ptr + i * structSize);
                    long dIdle = info.IdleTime - _prevIdle[i];
                    long dKern = info.KernelTime - _prevKernel![i];
                    long dUser = info.UserTime - _prevUser![i];
                    _prevIdle[i] = info.IdleTime;
                    _prevKernel[i] = info.KernelTime;
                    _prevUser[i] = info.UserTime;

                    long tot = dKern + dUser;
                    long busy = tot - dIdle;
                    if (tot > 0 && busy >= 0)
                    {
                        s.CorePct[i] = (byte)Math.Clamp((busy * 100L) / tot, 0, 100);
                        sumBusy += busy;
                        sumTotal += tot;
                    }
                }
                if (sumTotal > 0)
                    s.CpuPct = (byte)Math.Clamp((sumBusy * 100L) / sumTotal, 0, 100);
            }
        }
        finally
        {
            Marshal.FreeHGlobal(ptr);
        }
    }

    private void SampleNetwork(PcSnapshot s)
    {
        try
        {
            long rx = 0, tx = 0;
            string bestName = "LAN";
            long bestSpeed = 0;
            foreach (var ni in NetworkInterface.GetAllNetworkInterfaces())
            {
                if (ni.OperationalStatus != OperationalStatus.Up) continue;
                if (ni.NetworkInterfaceType is NetworkInterfaceType.Loopback or NetworkInterfaceType.Tunnel) continue;
                var st = ni.GetIPv4Statistics();
                rx += st.BytesReceived;
                tx += st.BytesSent;
                if (ni.Speed > bestSpeed)
                {
                    bestSpeed = ni.Speed;
                    bestName = ni.Name;
                }
            }
            s.NetName = bestName.Length > 23 ? bestName[..23] : bestName;
            s.NetLinkMbps = (uint)Math.Max(0, bestSpeed / 1_000_000L);

            var now = DateTime.UtcNow;
            double dt = Math.Max(0.1, (now - _prevNetTime).TotalSeconds);
            if (_prevNetRx >= 0 && rx >= _prevNetRx && tx >= _prevNetTx)
            {
                s.NetRxKbs = (uint)((rx - _prevNetRx) / (1024.0 * dt));
                s.NetTxKbs = (uint)((tx - _prevNetTx) / (1024.0 * dt));
            }
            _prevNetRx = rx;
            _prevNetTx = tx;
            _prevNetTime = now;
        }
        catch { }
    }

    public static string GetLocalLanIp()
    {
        try
        {
            foreach (var ni in NetworkInterface.GetAllNetworkInterfaces())
            {
                if (ni.OperationalStatus != OperationalStatus.Up) continue;
                if (ni.NetworkInterfaceType is NetworkInterfaceType.Loopback or NetworkInterfaceType.Tunnel) continue;
                foreach (var ua in ni.GetIPProperties().UnicastAddresses)
                {
                    if (ua.Address.AddressFamily == AddressFamily.InterNetwork && !IPAddress.IsLoopback(ua.Address))
                        return ua.Address.ToString();
                }
            }
        }
        catch { }
        return "127.0.0.1";
    }

    private void SendPacket(byte[] payload)
    {
        if (_udp == null) return;
        var targets = new HashSet<string>();

        if (ConnectedPadIp != null) targets.Add(ConnectedPadIp);
        if (!string.IsNullOrWhiteSpace(ManualPadIp) && IPAddress.TryParse(ManualPadIp.Trim(), out _))
            targets.Add(ManualPadIp.Trim());

        if (BroadcastEnabled)
        {
            targets.Add("255.255.255.255");
            // Also send directed subnet broadcast (e.g. 192.168.1.255) for routers that block 255.255.255.255
            var lan = GetLocalLanIp();
            var oct = lan.Split('.');
            if (oct.Length == 4) targets.Add($"{oct[0]}.{oct[1]}.{oct[2]}.255");
        }

        foreach (var ip in targets)
        {
            try { _udp.Send(payload, payload.Length, ip, Port); } catch { }
        }
    }

    private static void WriteFixedStr(BinaryWriter bw, string s, int len)
    {
        var bytes = Encoding.ASCII.GetBytes(s ?? "");
        int n = Math.Min(bytes.Length, len - 1);
        bw.Write(bytes, 0, n);
        for (int i = n; i < len; i++) bw.Write((byte)0);
    }

    public static byte[] Serialize(PcSnapshot s)
    {
        using var ms = new MemoryStream(560);
        using var bw = new BinaryWriter(ms, Encoding.ASCII);

        bw.Write(Magic);               // 0..3
        bw.Write((ushort)1);           // 4..5 version
        bw.Write(s.Seq);               // 6..7
        WriteFixedStr(bw, s.HostName, 24);
        WriteFixedStr(bw, s.CpuName, 40);
        WriteFixedStr(bw, s.GpuName, 40);
        WriteFixedStr(bw, s.PcIp, 20);

        // CPU
        bw.Write(s.CpuPct);
        bw.Write(s.CpuCores);
        bw.Write(s.CorePct, 0, 32);
        bw.Write(s.CpuMhz);
        bw.Write(s.CpuTempC);
        bw.Write(s.ProcCount);
        bw.Write(s.ThreadCount);
        bw.Write(s.UptimeSec);

        // RAM
        bw.Write(s.RamPct);
        bw.Write((byte)0);
        bw.Write((ushort)0);
        bw.Write(s.RamUsedMb);
        bw.Write(s.RamTotalMb);
        bw.Write(s.RamAvailMb);
        bw.Write(s.RamCommitMb);

        // GPU
        bw.Write(s.GpuPct);
        bw.Write(s.GpuFanPct);
        bw.Write(s.GpuTempC);
        bw.Write(s.VramUsedMb);
        bw.Write(s.VramTotalMb);
        bw.Write(s.GpuMhz);
        bw.Write(s.GpuPowerW);

        // Disk
        bw.Write(s.DiskPct);
        bw.Write((byte)0);
        bw.Write((ushort)0);
        bw.Write(s.DiskReadKbs);
        bw.Write(s.DiskWriteKbs);
        WriteFixedStr(bw, s.Drv0Lbl, 8);
        bw.Write(s.Drv0FreeGb10);
        bw.Write(s.Drv0TotGb10);
        WriteFixedStr(bw, s.Drv1Lbl, 8);
        bw.Write(s.Drv1FreeGb10);
        bw.Write(s.Drv1TotGb10);

        // Network
        WriteFixedStr(bw, s.NetName, 24);
        bw.Write(s.NetRxKbs);
        bw.Write(s.NetTxKbs);
        bw.Write(s.NetLinkMbps);

        // Top 8 Processes (26 bytes each: 20 name + 2 cpu_x10 + 4 ram_mb)
        for (int i = 0; i < 8; i++)
        {
            var pr = i < s.Procs.Length ? s.Procs[i] : new ProcEntry();
            WriteFixedStr(bw, pr.Name, 20);
            bw.Write(pr.CpuX10);
            bw.Write(pr.RamMb);
        }

        return ms.ToArray();
    }

    private double ReadPdhDouble(IntPtr counter)
    {
        if (counter == IntPtr.Zero) return 0;
        if (PdhGetFormattedCounterValue(counter, 0x00000200 /* PDH_FMT_DOUBLE */, out _, out var val) == 0)
            return double.IsFinite(val.doubleValue) ? val.doubleValue : 0;
        return 0;
    }

    public void Dispose()
    {
        _cts.Cancel();
        try { _udp?.Close(); _udp?.Dispose(); } catch { }
        if (_pdhQuery != IntPtr.Zero) { try { PdhCloseQuery(_pdhQuery); } catch { } _pdhQuery = IntPtr.Zero; }
    }

    // ---- Native Win32 P/Invoke ----
    [StructLayout(LayoutKind.Sequential)]
    private struct MEMORYSTATUSEX
    {
        public uint dwLength;
        public uint dwMemoryLoad;
        public ulong ullTotalPhys;
        public ulong ullAvailPhys;
        public ulong ullTotalPageFile;
        public ulong ullAvailPageFile;
        public ulong ullTotalVirtual;
        public ulong ullAvailVirtual;
        public ulong ullAvailExtendedVirtual;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION
    {
        public long IdleTime;
        public long KernelTime;
        public long UserTime;
        public long DpcTime;
        public long InterruptTime;
        public uint InterruptCount;
        public uint Reserved;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct PDH_FMT_COUNTERVALUE
    {
        public uint CStatus;
        public double doubleValue;
    }

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool GlobalMemoryStatusEx(ref MEMORYSTATUSEX lpBuffer);

    [DllImport("ntdll.dll")]
    private static extern int NtQuerySystemInformation(int infoClass, IntPtr info, int len, out int retLen);

    [DllImport("pdh.dll")]
    private static extern int PdhOpenQuery(IntPtr dataSource, IntPtr userData, out IntPtr query);

    [DllImport("pdh.dll", CharSet = CharSet.Unicode)]
    private static extern int PdhAddEnglishCounterW(IntPtr query, string fullCounterPath, IntPtr userData, out IntPtr counter);

    [DllImport("pdh.dll")]
    private static extern int PdhCollectQueryData(IntPtr query);

    [DllImport("pdh.dll")]
    private static extern int PdhGetFormattedCounterValue(IntPtr counter, uint format, out uint type, out PDH_FMT_COUNTERVALUE value);

    [DllImport("pdh.dll")]
    private static extern int PdhCloseQuery(IntPtr query);
}
