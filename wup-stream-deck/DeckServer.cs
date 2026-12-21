using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;

namespace WupStreamDeck;

public sealed class DeckServer : IDisposable
{
    public const int Port = 28825;
    private const uint Magic = 0x44505557u; // "WUPD"

    private readonly UdpClient _udp;
    private readonly CancellationTokenSource _cts = new();
    private readonly object _epLock = new();
    private IPEndPoint? _padEp;
    private DateTime _lastSeen = DateTime.MinValue;
    private ushort _seq = 1;

    public DeckProfile Profile { get; set; }
    public event Action<string, bool>? ConnectionChanged;
    public event Action<string>? LogMessage;
    public event Action<int, int>? ButtonTriggered;

    public DeckServer(DeckProfile profile)
    {
        Profile = profile;
        _udp = new UdpClient();
        _udp.Client.SetSocketOption(SocketOptionLevel.Socket, SocketOptionName.ReuseAddress, true);
        _udp.Client.Bind(new IPEndPoint(IPAddress.Any, Port));
        _udp.EnableBroadcast = true;

        Task.Run(RxLoop);
        Task.Run(HeartbeatLoop);
    }

    public string? ConnectedPadIp
    {
        get { lock (_epLock) return _padEp != null && (DateTime.UtcNow - _lastSeen).TotalSeconds < 10 ? _padEp.Address.ToString() : null; }
    }

    public void PushAllPages()
    {
        IPEndPoint? ep;
        lock (_epLock) ep = _padEp;
        if (ep == null) return;
        for (int p = 0; p < Profile.Pages.Count && p < 4; p++)
            SendPage(ep, p);
    }

    private async Task RxLoop()
    {
        while (!_cts.IsCancellationRequested)
        {
            try
            {
                var res = await _udp.ReceiveAsync(_cts.Token);
                var data = res.Buffer;
                var from = new IPEndPoint(res.RemoteEndPoint.Address, Port);

                bool newlyConnected;
                lock (_epLock)
                {
                    newlyConnected = _padEp == null || !_padEp.Address.Equals(from.Address) ||
                                     (DateTime.UtcNow - _lastSeen).TotalSeconds >= 10;
                    _padEp = from;
                    _lastSeen = DateTime.UtcNow;
                }
                if (newlyConnected)
                {
                    ConnectionChanged?.Invoke(from.Address.ToString(), true);
                    LogMessage?.Invoke($"GamePad connecte ({from.Address})");
                }

                // HELLO text packet
                if (data.Length >= 10 && Encoding.ASCII.GetString(data, 0, 10) == "WUPD_HELLO")
                {
                    for (int p = 0; p < Profile.Pages.Count && p < 4; p++)
                        SendPage(from, p);
                    continue;
                }

                // Binary press / volume packet (10 bytes)
                if (data.Length >= 10 && BitConverter.ToUInt32(data, 0) == Magic)
                {
                    byte type = data[4];
                    byte page = data[5];
                    byte btnIdx = data[6];
                    sbyte param = (sbyte)data[7];

                    if (type == 1 && page < Profile.Pages.Count && btnIdx < Profile.Pages[page].Buttons.Count)
                    {
                        var btn = Profile.Pages[page].Buttons[btnIdx];
                        ButtonTriggered?.Invoke(page, btnIdx);
                        var (ok, msg) = ActionEngine.Execute(btn);
                        LogMessage?.Invoke($"[P{page + 1} #{btnIdx + 1}] {btn.Label} -> {msg}");
                        SendAck(from, page, btnIdx, ok, msg);
                        SendPage(from, page); // refresh live volume immediately
                    }
                    else if (type == 3)
                    {
                        ActionEngine.TapKey(param > 0 ? (byte)0xAF : (byte)0xAE, true);
                        LogMessage?.Invoke(param > 0 ? "[ZR] Volume PC +" : "[ZL] Volume PC -");
                        SendPage(from, Math.Min((int)page, Profile.Pages.Count - 1));
                    }
                }
            }
            catch (OperationCanceledException) { break; }
            catch { await Task.Delay(50); }
        }
    }

    private async Task HeartbeatLoop()
    {
        bool wasConnected = false;
        while (!_cts.IsCancellationRequested)
        {
            try
            {
                await Task.Delay(2000, _cts.Token);
                IPEndPoint? ep;
                bool alive;
                lock (_epLock)
                {
                    alive = _padEp != null && (DateTime.UtcNow - _lastSeen).TotalSeconds < 10;
                    ep = _padEp;
                }
                if (alive && ep != null)
                {
                    wasConnected = true;
                    for (int p = 0; p < Profile.Pages.Count && p < 4; p++)
                        SendPage(ep, p);
                }
                else if (wasConnected)
                {
                    wasConnected = false;
                    ConnectionChanged?.Invoke("", false);
                    LogMessage?.Invoke("GamePad deconnecte (en attente...)");
                }
            }
            catch (OperationCanceledException) { break; }
            catch { }
        }
    }

    private static void WriteFixedAscii(BinaryWriter bw, string? s, int size)
    {
        var buf = new byte[size];
        if (!string.IsNullOrEmpty(s))
        {
            string clean = SanitizeAscii(s);
            var bytes = Encoding.ASCII.GetBytes(clean);
            int n = Math.Min(bytes.Length, size - 1);
            Array.Copy(bytes, buf, n);
        }
        bw.Write(buf);
    }

    private static string SanitizeAscii(string s)
    {
        var sb = new StringBuilder(s.Length);
        foreach (char c in s)
        {
            char ch = c switch
            {
                'é' or 'è' or 'ê' or 'ë' => 'e',
                'É' or 'È' or 'Ê' or 'Ë' => 'E',
                'à' or 'â' or 'ä' => 'a',
                'À' or 'Â' or 'Ä' => 'A',
                'î' or 'ï' => 'i',
                'ô' or 'ö' => 'o',
                'ù' or 'û' or 'ü' => 'u',
                'ç' => 'c',
                'Ç' => 'C',
                _ => (c >= 32 && c <= 126) ? c : ' '
            };
            sb.Append(ch);
        }
        return sb.ToString();
    }

    private void SendPage(IPEndPoint ep, int pageIdx)
    {
        var pg = Profile.Pages[pageIdx];
        var (vol, muted) = ActionEngine.GetMasterVolume();
        using var ms = new MemoryStream(700);
        using var bw = new BinaryWriter(ms, Encoding.ASCII, leaveOpen: true);

        bw.Write(Magic);
        bw.Write((byte)1); // PAGE_SYNC
        bw.Write((byte)pageIdx);
        bw.Write((byte)Profile.Pages.Count);
        bw.Write(vol);
        bw.Write((byte)(muted ? 1 : 0));
        bw.Write((byte)1); // live flag
        bw.Write(_seq++);
        WriteFixedAscii(bw, Environment.MachineName, 24);
        WriteFixedAscii(bw, pg.Name, 20);

        for (int i = 0; i < 15; i++)
        {
            var b = pg.Buttons[i];
            WriteFixedAscii(bw, b.Label, 18);
            WriteFixedAscii(bw, b.Sub, 18);
            bw.Write(b.R);
            bw.Write(b.G);
            bw.Write(b.B);
            bw.Write(b.Icon);
            bw.Write((byte)0);
        }

        var pkt = ms.ToArray();
        try { _udp.Send(pkt, pkt.Length, ep); } catch { }
    }

    private void SendAck(IPEndPoint ep, byte page, byte btnIdx, bool ok, string status)
    {
        using var ms = new MemoryStream(48);
        using var bw = new BinaryWriter(ms, Encoding.ASCII, leaveOpen: true);
        bw.Write(Magic);
        bw.Write((byte)2); // ACK
        bw.Write(page);
        bw.Write(btnIdx);
        bw.Write((byte)(ok ? 1 : 0));
        WriteFixedAscii(bw, status, 40);
        var pkt = ms.ToArray();
        try { _udp.Send(pkt, pkt.Length, ep); } catch { }
    }

    public void Dispose()
    {
        _cts.Cancel();
        try { _udp.Close(); } catch { }
        _udp.Dispose();
    }
}
