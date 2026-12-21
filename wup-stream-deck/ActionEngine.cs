using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;

namespace WupStreamDeck;

public static class ActionEngine
{
    private const uint KEYEVENTF_EXTENDEDKEY = 0x0001;
    private const uint KEYEVENTF_KEYUP = 0x0002;

    [DllImport("user32.dll", SetLastError = true)]
    private static extern void keybd_event(byte bVk, byte bScan, uint dwFlags, UIntPtr dwExtraInfo);

    [DllImport("user32.dll")]
    private static extern bool LockWorkStation();

    [DllImport("user32.dll")]
    private static extern short VkKeyScan(char ch);

    /* ---- CoreAudio Master Volume Reader (lightweight COM interop) ---- */
    [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")]
    private class MMDeviceEnumerator { }

    [Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IMMDeviceEnumerator
    {
        int NotImpl1();
        [PreserveSig]
        int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice endpoint);
    }

    [Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IMMDevice
    {
        [PreserveSig]
        int Activate(ref Guid iid, int clsCtx, IntPtr activationParams, [MarshalAs(UnmanagedType.IUnknown)] out object interfacePtr);
    }

    [Guid("5CDF2C82-841E-4546-9722-0CF74078229A"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IAudioEndpointVolume
    {
        // Slots 3..8 (6 methods before GetMasterVolumeLevelScalar)
        [PreserveSig] int RegisterControlChangeNotify(IntPtr pNotify);
        [PreserveSig] int UnregisterControlChangeNotify(IntPtr pNotify);
        [PreserveSig] int GetChannelCount(out uint pnChannelCount);
        [PreserveSig] int SetMasterVolumeLevel(float fLevelDB, IntPtr pguidEventContext);
        [PreserveSig] int SetMasterVolumeLevelScalar(float fLevel, IntPtr pguidEventContext);
        [PreserveSig] int GetMasterVolumeLevel(out float pfLevelDB);
        // Slot 9
        [PreserveSig] int GetMasterVolumeLevelScalar(out float pfLevel);
        // Slots 10..14 (5 methods before GetMute)
        [PreserveSig] int SetChannelVolumeLevel(uint nChannel, float fLevelDB, IntPtr pguidEventContext);
        [PreserveSig] int SetChannelVolumeLevelScalar(uint nChannel, float fLevel, IntPtr pguidEventContext);
        [PreserveSig] int GetChannelVolumeLevel(uint nChannel, out float pfLevelDB);
        [PreserveSig] int GetChannelVolumeLevelScalar(uint nChannel, out float pfLevel);
        [PreserveSig] int SetMute([MarshalAs(UnmanagedType.Bool)] bool bMute, IntPtr pguidEventContext);
        // Slot 15
        [PreserveSig] int GetMute([MarshalAs(UnmanagedType.Bool)] out bool pbMute);
    }

    public static (byte VolPct, bool Muted) GetMasterVolume()
    {
        IMMDeviceEnumerator? enumerator = null;
        IMMDevice? dev = null;
        object? obj = null;
        try
        {
            enumerator = (IMMDeviceEnumerator)new MMDeviceEnumerator();
            if (enumerator.GetDefaultAudioEndpoint(0, 1, out dev) != 0 || dev == null)
                return (65, false);
            Guid iid = typeof(IAudioEndpointVolume).GUID;
            if (dev.Activate(ref iid, 23, IntPtr.Zero, out obj) != 0 || obj is not IAudioEndpointVolume vol)
                return (65, false);
            vol.GetMasterVolumeLevelScalar(out float lvl);
            vol.GetMute(out bool muted);
            int pct = Math.Clamp((int)Math.Round(lvl * 100f), 0, 100);
            return ((byte)pct, muted);
        }
        catch
        {
            return (65, false);
        }
        finally
        {
            if (obj != null) try { Marshal.ReleaseComObject(obj); } catch { }
            if (dev != null) try { Marshal.ReleaseComObject(dev); } catch { }
            if (enumerator != null) try { Marshal.ReleaseComObject(enumerator); } catch { }
        }
    }

    public static void TapKey(byte vk, bool extended = false)
    {
        uint ext = extended ? KEYEVENTF_EXTENDEDKEY : 0;
        keybd_event(vk, 0, ext, UIntPtr.Zero);
        Thread.Sleep(18);
        keybd_event(vk, 0, ext | KEYEVENTF_KEYUP, UIntPtr.Zero);
    }

    public static (bool Ok, string Message) Execute(DeckButton btn)
    {
        try
        {
            string type = (btn.ActionType ?? "Hotkey").Trim();
            string payload = (btn.Payload ?? "").Trim();

            if (type.Equals("Media", StringComparison.OrdinalIgnoreCase))
            {
                switch (payload.ToUpperInvariant())
                {
                    case "PLAY_PAUSE": TapKey(0xB3, true); return (true, "Media: Play/Pause");
                    case "NEXT":       TapKey(0xB0, true); return (true, "Media: Piste suivante");
                    case "PREV":       TapKey(0xB1, true); return (true, "Media: Piste precedente");
                    case "STOP":       TapKey(0xB2, true); return (true, "Media: Stop");
                    case "VOL_UP":     TapKey(0xAF, true); return (true, "Volume PC +");
                    case "VOL_DN":     TapKey(0xAE, true); return (true, "Volume PC -");
                    case "MUTE":       TapKey(0xAD, true); return (true, "Audio Muet bascule");
                    default:           return (false, "Action Media inconnue");
                }
            }

            if (type.Equals("System", StringComparison.OrdinalIgnoreCase))
            {
                switch (payload.ToUpperInvariant())
                {
                    case "LOCK":       LockWorkStation(); return (true, "Session verrouillee");
                    case "SCREENSHOT": return SendHotkey("Win+Shift+S");
                    case "TASKMGR":    return SendHotkey("Ctrl+Shift+Esc");
                    case "DESKTOP":    return SendHotkey("Win+D");
                    case "EXPLORER":
                        Process.Start(new ProcessStartInfo("explorer.exe") { UseShellExecute = true });
                        return (true, "Explorateur ouvert");
                    default:
                        return (false, "Action Systeme inconnue");
                }
            }

            if (type.Equals("Url", StringComparison.OrdinalIgnoreCase))
            {
                if (string.IsNullOrWhiteSpace(payload)) return (false, "URL vide");
                Process.Start(new ProcessStartInfo(payload) { UseShellExecute = true });
                return (true, $"Ouvert: {btn.Label}");
            }

            if (type.Equals("Program", StringComparison.OrdinalIgnoreCase))
            {
                if (string.IsNullOrWhiteSpace(payload)) return (false, "Commande vide");
                string target = payload;
                string args = "";
                // Smart fallback for Laragon if installed on D:\laragon
                if (target.Equals(@"C:\laragon\laragon.exe", StringComparison.OrdinalIgnoreCase) && !File.Exists(target))
                {
                    if (File.Exists(@"D:\laragon\laragon.exe")) target = @"D:\laragon\laragon.exe";
                }
                if (target.StartsWith('"'))
                {
                    int end = target.IndexOf('"', 1);
                    if (end > 1)
                    {
                        args = target[(end + 1)..].Trim();
                        target = target[1..end];
                    }
                }
                else if (!File.Exists(target) && !Directory.Exists(target))
                {
                    int sp = target.IndexOf(' ');
                    if (sp > 0)
                    {
                        args = target[(sp + 1)..].Trim();
                        target = target[..sp];
                    }
                }
                Process.Start(new ProcessStartInfo(target, args) { UseShellExecute = true });
                return (true, $"Lance: {btn.Label}");
            }

            if (type.Equals("Text", StringComparison.OrdinalIgnoreCase))
            {
                if (string.IsNullOrEmpty(payload)) return (false, "Texte vide");
                var t = new Thread(() =>
                {
                    try { System.Windows.Forms.Clipboard.SetText(payload); } catch { }
                });
                t.SetApartmentState(ApartmentState.STA);
                t.Start();
                t.Join(400);
                Thread.Sleep(30);
                SendHotkey("Ctrl+V");
                return (true, $"Texte colle ({payload.Length} car.)");
            }

            // Default: Hotkey
            return SendHotkey(payload);
        }
        catch (Exception ex)
        {
            return (false, ex.Message.Length > 36 ? ex.Message[..36] : ex.Message);
        }
    }

    public static (bool Ok, string Message) SendHotkey(string combo)
    {
        if (string.IsNullOrWhiteSpace(combo)) return (false, "Raccourci vide");
        var parts = combo.Split('+', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
        var mods = new List<byte>();
        byte mainVk = 0;

        foreach (var raw in parts)
        {
            string k = raw.ToUpperInvariant();
            if (k is "CTRL" or "CONTROL") { mods.Add(0xA2); continue; } // VK_LCONTROL
            if (k is "SHIFT" or "MAJ")    { mods.Add(0xA0); continue; } // VK_LSHIFT
            if (k is "ALT")               { mods.Add(0xA4); continue; } // VK_LMENU
            if (k is "WIN" or "LWIN")     { mods.Add(0x5B); continue; } // VK_LWIN
            mainVk = ResolveVk(k);
        }

        if (mainVk == 0 && mods.Count == 0) return (false, $"Touche inconnue: {combo}");

        foreach (var m in mods) keybd_event(m, 0, m == 0x5B ? KEYEVENTF_EXTENDEDKEY : 0, UIntPtr.Zero);
        if (mainVk != 0)
        {
            bool ext = IsExtendedKey(mainVk);
            keybd_event(mainVk, 0, ext ? KEYEVENTF_EXTENDEDKEY : 0, UIntPtr.Zero);
            Thread.Sleep(24);
            keybd_event(mainVk, 0, (ext ? KEYEVENTF_EXTENDEDKEY : 0) | KEYEVENTF_KEYUP, UIntPtr.Zero);
        }
        else
        {
            Thread.Sleep(24);
        }
        for (int i = mods.Count - 1; i >= 0; i--)
        {
            byte m = mods[i];
            keybd_event(m, 0, (m == 0x5B ? KEYEVENTF_EXTENDEDKEY : 0) | KEYEVENTF_KEYUP, UIntPtr.Zero);
        }
        return (true, $"OK: {combo}");
    }

    private static bool IsExtendedKey(byte vk)
        => vk is 0x21 or 0x22 or 0x23 or 0x24 or 0x25 or 0x26 or 0x27 or 0x28 or 0x2D or 0x2E or 0x5B;

    private static byte ResolveVk(string k)
    {
        if (k.Length == 1)
        {
            char c = k[0];
            if (c >= 'A' && c <= 'Z') return (byte)c;
            if (c >= '0' && c <= '9') return (byte)c;
            if (c == '.') return 0xBE;
            if (c == ',') return 0xBC;
            if (c == '/') return 0xBF;
            if (c == '-') return 0xBD;
            if (c == '=') return 0xBB;
            short scan = VkKeyScan(c);
            if (scan != -1) return (byte)(scan & 0xFF);
        }
        if (k.StartsWith('F') && int.TryParse(k[1..], out int fn) && fn >= 1 && fn <= 24)
            return (byte)(0x70 + fn - 1);

        return k switch
        {
            "ESC" or "ESCAPE" => 0x1B,
            "TAB" => 0x09,
            "ENTER" or "RETURN" => 0x0D,
            "SPACE" or "ESPACE" => 0x20,
            "BACK" or "BACKSPACE" => 0x08,
            "DEL" or "DELETE" or "SUPPR" => 0x2E,
            "INS" or "INSERT" => 0x2D,
            "HOME" => 0x24,
            "END" => 0x23,
            "PGUP" => 0x21,
            "PGDN" => 0x22,
            "LEFT" or "GAUCHE" => 0x25,
            "UP" or "HAUT" => 0x26,
            "RIGHT" or "DROITE" => 0x27,
            "DOWN" or "BAS" => 0x28,
            "PLUS" => 0xBB,
            "MINUS" => 0xBD,
            "PRTSCR" or "SNAPSHOT" => 0x2C,
            _ => 0
        };
    }
}
