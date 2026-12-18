using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace WupManager.Services;

public record FtpEntry(string Name, bool IsDirectory, long Size)
{
    public string Icon => IsDirectory ? "📁" : (Name.EndsWith(".wup", StringComparison.OrdinalIgnoreCase) ? "📦" : "📄");
    public string TypeText => IsDirectory ? Loc.T("dir_type") : Path.GetExtension(Name).TrimStart('.').ToUpperInvariant() is { Length: > 0 } ext ? ext : Loc.T("file_type");
    public string SizeText => IsDirectory ? "—" : Size >= 1024 * 1024 ? $"{Size / 1048576.0:0.0} Mo" : Size >= 1024 ? $"{Size / 1024.0:0.0} Ko" : $"{Size} o";
}

public record GamePadStatus(bool FtpOpen, bool UpdatePortOpen, bool NetloaderOpen);

public sealed class FtpSession : IDisposable
{
    private TcpClient? _ctl;
    private StreamReader? _rd;
    private StreamWriter? _wr;
    private readonly SemaphoreSlim _gate = new(1, 1);

    public bool IsConnected => _ctl is { Connected: true };
    public string Host { get; private set; } = "";

    public async Task ConnectAsync(string host, string password, CancellationToken ct = default)
    {
        await _gate.WaitAsync(ct);
        try
        {
            CloseInternal();
            var c = new TcpClient();
            using var cts = CancellationTokenSource.CreateLinkedTokenSource(ct);
            cts.CancelAfter(4000);
            await c.ConnectAsync(host, 21, cts.Token);
            c.ReceiveTimeout = 8000;
            c.SendTimeout = 8000;
            var ns = c.GetStream();
            _ctl = c;
            _rd = new StreamReader(ns, Encoding.UTF8, false, 4096, true);
            _wr = new StreamWriter(ns, new UTF8Encoding(false), 1024, true) { NewLine = "\r\n", AutoFlush = true };
            Host = host;

            var greet = await ReadReplyAsync(ct);
            if (!greet.StartsWith("220")) throw new IOException($"Réponse FTP inattendue : {greet}");

            var r = await CmdInternalAsync("USER pad", ct);
            if (r.StartsWith("331"))
            {
                r = await CmdInternalAsync($"PASS {password}", ct);
                if (!r.StartsWith("230")) throw new IOException($"Authentification FTP refusée : {r}");
            }
            else if (!r.StartsWith("230"))
            {
                throw new IOException($"Connexion FTP refusée : {r}");
            }
            await CmdInternalAsync("TYPE I", ct);
        }
        catch
        {
            CloseInternal();
            throw;
        }
        finally
        {
            _gate.Release();
        }
    }

    public async Task<bool> PingAsync(CancellationToken ct = default)
    {
        if (!IsConnected) return false;
        await _gate.WaitAsync(ct);
        try
        {
            var r = await CmdInternalAsync("NOOP", ct);
            return r.StartsWith("200");
        }
        catch
        {
            CloseInternal();
            return false;
        }
        finally
        {
            _gate.Release();
        }
    }

    public async Task<List<FtpEntry>> ListAsync(string remoteDir, CancellationToken ct = default)
    {
        await _gate.WaitAsync(ct);
        try
        {
            EnsureConnected();
            var cwd = await CmdInternalAsync($"CWD {remoteDir}", ct);
            if (!cwd.StartsWith("250")) throw new IOException($"Impossible d'ouvrir {remoteDir} : {cwd}");
            using var data = await OpenPasvAsync(ct);
            var r1 = await CmdInternalAsync("LIST", ct);
            if (!r1.StartsWith("150") && !r1.StartsWith("125")) throw new IOException($"LIST refusé : {r1}");

            using var ms = new MemoryStream();
            await data.GetStream().CopyToAsync(ms, ct);
            data.Close();
            await ReadReplyAsync(ct);

            var text = Encoding.UTF8.GetString(ms.ToArray());
            var list = new List<FtpEntry>();
            foreach (var raw in text.Split('\n', StringSplitOptions.RemoveEmptyEntries))
            {
                var line = raw.TrimEnd('\r');
                var parsed = ParseListLine(line);
                if (parsed is not null && parsed.Name is not "." and not "..")
                    list.Add(parsed);
            }
            return list.OrderByDescending(e => e.IsDirectory).ThenBy(e => e.Name, StringComparer.OrdinalIgnoreCase).ToList();
        }
        finally
        {
            _gate.Release();
        }
    }

    public async Task UploadAsync(string localPath, string remotePath, IProgress<int>? progress = null, CancellationToken ct = default)
    {
        await _gate.WaitAsync(ct);
        try
        {
            EnsureConnected();
            using var data = await OpenPasvAsync(ct);
            var r1 = await CmdInternalAsync($"STOR {remotePath}", ct);
            if (!r1.StartsWith("150") && !r1.StartsWith("125")) throw new IOException($"STOR refusé : {r1}");

            await using var fs = File.OpenRead(localPath);
            var total = Math.Max(1L, fs.Length);
            long sent = 0;
            var buf = new byte[4096];
            var ds = data.GetStream();
            int n;
            while ((n = await fs.ReadAsync(buf, ct)) > 0)
            {
                await ds.WriteAsync(buf.AsMemory(0, n), ct);
                sent += n;
                progress?.Report((int)(sent * 100 / total));
            }
            await ds.FlushAsync(ct);
            data.Close();
            var r2 = await ReadReplyAsync(ct);
            if (!r2.StartsWith("226") && !r2.StartsWith("250")) throw new IOException($"Échec fin transfert : {r2}");
        }
        finally
        {
            _gate.Release();
        }
    }

    public async Task DownloadAsync(string remotePath, string localPath, IProgress<int>? progress = null, CancellationToken ct = default)
    {
        await _gate.WaitAsync(ct);
        try
        {
            EnsureConnected();
            using var data = await OpenPasvAsync(ct);
            var r1 = await CmdInternalAsync($"RETR {remotePath}", ct);
            if (!r1.StartsWith("150") && !r1.StartsWith("125")) throw new IOException($"RETR refusé : {r1}");

            Directory.CreateDirectory(Path.GetDirectoryName(localPath)!);
            await using var fs = File.Create(localPath);
            var buf = new byte[4096];
            var ds = data.GetStream();
            int n;
            while ((n = await ds.ReadAsync(buf, ct)) > 0)
                await fs.WriteAsync(buf.AsMemory(0, n), ct);
            data.Close();
            progress?.Report(100);
            var r2 = await ReadReplyAsync(ct);
            if (!r2.StartsWith("226") && !r2.StartsWith("250")) throw new IOException($"Échec téléchargement : {r2}");
        }
        finally
        {
            _gate.Release();
        }
    }

    public async Task MakeDirAsync(string remotePath, CancellationToken ct = default)
    {
        await _gate.WaitAsync(ct);
        try
        {
            EnsureConnected();
            var r = await CmdInternalAsync($"MKD {remotePath}", ct);
            if (!r.StartsWith("257")) throw new IOException($"MKD refusé : {r}");
        }
        finally { _gate.Release(); }
    }

    public async Task DeleteAsync(string remotePath, bool isDir, CancellationToken ct = default)
    {
        await _gate.WaitAsync(ct);
        try
        {
            EnsureConnected();
            var r = await CmdInternalAsync($"{(isDir ? "RMD" : "DELE")} {remotePath}", ct);
            if (!r.StartsWith("250")) throw new IOException($"Suppression refusée : {r}");
        }
        finally { _gate.Release(); }
    }

    public async Task DisconnectAsync()
    {
        await _gate.WaitAsync();
        try
        {
            if (_wr is not null && _ctl is { Connected: true })
            {
                try { await _wr.WriteLineAsync("QUIT"); } catch { }
            }
            CloseInternal();
        }
        finally { _gate.Release(); }
    }

    private void EnsureConnected()
    {
        if (!IsConnected || _rd is null || _wr is null)
            throw new IOException("Non connecté au GamePad en FTP.");
    }

    private async Task<TcpClient> OpenPasvAsync(CancellationToken ct)
    {
        var r = await CmdInternalAsync("PASV", ct);
        var m = Regex.Match(r, @"\((\d+),(\d+),(\d+),(\d+),(\d+),(\d+)\)");
        if (!m.Success) throw new IOException($"PASV invalide : {r}");
        var ip = $"{m.Groups[1].Value}.{m.Groups[2].Value}.{m.Groups[3].Value}.{m.Groups[4].Value}";
        var port = int.Parse(m.Groups[5].Value) * 256 + int.Parse(m.Groups[6].Value);
        var data = new TcpClient();
        using var cts = CancellationTokenSource.CreateLinkedTokenSource(ct);
        cts.CancelAfter(5000);
        await data.ConnectAsync(ip, port, cts.Token);
        data.ReceiveTimeout = 10000;
        data.SendTimeout = 10000;
        return data;
    }

    private async Task<string> CmdInternalAsync(string cmd, CancellationToken ct)
    {
        await _wr!.WriteLineAsync(cmd.AsMemory(), ct);
        return await ReadReplyAsync(ct);
    }

    private async Task<string> ReadReplyAsync(CancellationToken ct)
    {
        var line = await _rd!.ReadLineAsync(ct) ?? throw new IOException("Connexion FTP fermée par le GamePad.");
        if (line.Length >= 4 && line[3] == '-')
        {
            var code = line[..3];
            while (true)
            {
                var next = await _rd.ReadLineAsync(ct) ?? throw new IOException("Connexion FTP fermée.");
                if (next.StartsWith(code + " ")) return next;
            }
        }
        return line;
    }

    private static FtpEntry? ParseListLine(string line)
    {
        // Standard Unix-style listing from menu/app/ftpd.c: "drwxr-xr-x 1 0 0 0 Jan 01 1970 apps"
        var m = Regex.Match(line, @"^([d\-])[rwx\-]{9}\s+\d+\s+\S+\s+\S+\s+(\d+)\s+\S+\s+\S+\s+\S+\s+(.+)$");
        if (!m.Success) return null;
        return new FtpEntry(m.Groups[3].Value.Trim(), m.Groups[1].Value == "d", long.TryParse(m.Groups[2].Value, out var sz) ? sz : 0);
    }

    private void CloseInternal()
    {
        try { _wr?.Dispose(); } catch { }
        try { _rd?.Dispose(); } catch { }
        try { _ctl?.Close(); } catch { }
        _wr = null; _rd = null; _ctl = null;
    }

    public void Dispose() => CloseInternal();
}

public static class NetTools
{
    public static async Task<bool> CheckPortAsync(string host, int port, int timeoutMs = 450, CancellationToken ct = default)
    {
        if (string.IsNullOrWhiteSpace(host)) return false;
        try
        {
            using var tcp = new TcpClient();
            using var cts = CancellationTokenSource.CreateLinkedTokenSource(ct);
            cts.CancelAfter(timeoutMs);
            await tcp.ConnectAsync(host, port, cts.Token);
            return true;
        }
        catch { return false; }
    }

    public static async Task<GamePadStatus> ProbeAsync(string host, CancellationToken ct = default)
    {
        var tFtp = CheckPortAsync(host, 21, 500, ct);
        var tUpd = CheckPortAsync(host, 28802, 500, ct);
        var tNl = CheckPortAsync(host, 28800, 350, ct);
        await Task.WhenAll(tFtp, tUpd, tNl);
        return new GamePadStatus(tFtp.Result, tUpd.Result, tNl.Result);
    }

    public static async Task<string?> DiscoverGamePadAsync(CancellationToken ct = default)
    {
        // 1) Try Netloader UDP discovery ("wupboot" -> "bootwup" on UDP 28801)
        try
        {
            using var udp = new UdpClient { EnableBroadcast = true };
            udp.Client.ReceiveTimeout = 450;
            var msg = Encoding.ASCII.GetBytes("wupboot");
            await udp.SendAsync(msg, msg.Length, new IPEndPoint(IPAddress.Broadcast, 28801));
            using var cts = CancellationTokenSource.CreateLinkedTokenSource(ct);
            cts.CancelAfter(450);
            var res = await udp.ReceiveAsync(cts.Token);
            if (Encoding.ASCII.GetString(res.Buffer).StartsWith("bootwup"))
                return res.RemoteEndPoint.Address.ToString();
        }
        catch { }

        // 2) Parallel scan of local IPv4 /24 subnet for GamePad FTP banner ("220 GamePad") or TCP 28802
        var prefix = GetLocalSubnetPrefix();
        if (prefix is null) return null;

        using var foundCts = CancellationTokenSource.CreateLinkedTokenSource(ct);
        string? found = null;
        var tasks = Enumerable.Range(1, 254).Select(async i =>
        {
            var ip = $"{prefix}.{i}";
            if (await IsGamePadFtpAsync(ip, foundCts.Token) || await IsGamePadDbgAsync(ip, foundCts.Token))
            {
                found = ip;
                foundCts.Cancel();
            }
        });
        try { await Task.WhenAll(tasks); } catch { }
        return found;
    }

    private static async Task<bool> IsGamePadFtpAsync(string ip, CancellationToken ct)
    {
        try
        {
            using var tcp = new TcpClient();
            using var cts = CancellationTokenSource.CreateLinkedTokenSource(ct);
            cts.CancelAfter(350);
            await tcp.ConnectAsync(ip, 21, cts.Token);
            var buf = new byte[64];
            var n = await tcp.GetStream().ReadAsync(buf, cts.Token);
            return Encoding.ASCII.GetString(buf, 0, n).Contains("GamePad", StringComparison.OrdinalIgnoreCase);
        }
        catch { return false; }
    }

    private static async Task<bool> IsGamePadDbgAsync(string ip, CancellationToken ct)
    {
        try
        {
            using var tcp = new TcpClient();
            using var cts = CancellationTokenSource.CreateLinkedTokenSource(ct);
            cts.CancelAfter(350);
            await tcp.ConnectAsync(ip, 28802, cts.Token);
            var s = tcp.GetStream();
            await s.WriteAsync(Encoding.ASCII.GetBytes("ping\n"), cts.Token);
            var buf = new byte[32];
            var n = await s.ReadAsync(buf, cts.Token);
            return Encoding.ASCII.GetString(buf, 0, n).Contains("pong", StringComparison.OrdinalIgnoreCase);
        }
        catch { return false; }
    }

    private static string? GetLocalSubnetPrefix()
    {
        foreach (var ni in NetworkInterface.GetAllNetworkInterfaces())
        {
            if (ni.OperationalStatus != OperationalStatus.Up) continue;
            if (ni.NetworkInterfaceType is NetworkInterfaceType.Loopback or NetworkInterfaceType.Tunnel) continue;
            var props = ni.GetIPProperties();
            if (props.GatewayAddresses.Count == 0) continue;
            foreach (var ua in props.UnicastAddresses)
            {
                if (ua.Address.AddressFamily == AddressFamily.InterNetwork)
                {
                    var parts = ua.Address.ToString().Split('.');
                    if (parts.Length == 4) return $"{parts[0]}.{parts[1]}.{parts[2]}";
                }
            }
        }
        return null;
    }

    public static List<string> ListComPorts()
    {
        var ports = new List<string>();
        try
        {
            using var key = Registry.LocalMachine.OpenSubKey(@"HARDWARE\DEVICEMAP\SERIALCOMM");
            if (key is not null)
            {
                foreach (var name in key.GetValueNames())
                {
                    if (key.GetValue(name) is string p && !string.IsNullOrWhiteSpace(p))
                        ports.Add(p);
                }
            }
        }
        catch { }
        return ports.Distinct().OrderBy(p => p).ToList();
    }

    public static async Task<int> RunProcessAsync(
        string fileName,
        string arguments,
        string workingDir,
        Dictionary<string, string>? env,
        Action<string> onLine,
        CancellationToken ct)
    {
        var psi = new ProcessStartInfo
        {
            FileName = fileName,
            Arguments = arguments,
            WorkingDirectory = workingDir,
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8
        };
        psi.Environment["PYTHONUNBUFFERED"] = "1";
        if (env is not null)
            foreach (var kv in env) psi.Environment[kv.Key] = kv.Value;

        using var proc = new Process { StartInfo = psi, EnableRaisingEvents = true };
        proc.Start();
        using var reg = ct.Register(() => { try { if (!proc.HasExited) proc.Kill(true); } catch { } });

        var tOut = ReadStreamByChunkAsync(proc.StandardOutput, onLine, ct);
        var tErr = ReadStreamByChunkAsync(proc.StandardError, onLine, ct);
        await Task.WhenAll(tOut, tErr, proc.WaitForExitAsync(ct));
        return proc.ExitCode;
    }

    private static async Task ReadStreamByChunkAsync(StreamReader reader, Action<string> onLine, CancellationToken ct)
    {
        var sb = new StringBuilder();
        var buf = new char[256];
        int n;
        while ((n = await reader.ReadAsync(buf, ct)) > 0)
        {
            for (int i = 0; i < n; i++)
            {
                char c = buf[i];
                if (c is '\r' or '\n')
                {
                    if (sb.Length > 0) { onLine(sb.ToString()); sb.Clear(); }
                }
                else sb.Append(c);
            }
        }
        if (sb.Length > 0) onLine(sb.ToString());
    }
}
