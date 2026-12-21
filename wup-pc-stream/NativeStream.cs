using System.Runtime.InteropServices;
using System.Text;

namespace WupPcStream;

[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
public struct WupCoreStatus
{
    public int Running;
    public int Connected;
    public int UseDxgi;
    public float Fps;
    public int Battery;
    public int Charging;
    public uint Buttons;
    public int Lx, Ly, Rx, Ry;
    public int Touched, Tx, Ty;
    public int Volume;
    public int VigemInstalled;
    public int VigemActive;
    public int VigemSlot;
    public int VigemRumble;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 160)]
    public string Status;
}

public static class NativeStream
{
    private const string DllName = "wup_stream_core.dll";

    public const int FrameW = 854;
    public const int FrameH = 480;

    public const uint BTN_A     = 0x8000;
    public const uint BTN_B     = 0x4000;
    public const uint BTN_X     = 0x2000;
    public const uint BTN_Y     = 0x1000;
    public const uint BTN_LEFT  = 0x0800;
    public const uint BTN_RIGHT = 0x0400;
    public const uint BTN_UP    = 0x0200;
    public const uint BTN_DOWN  = 0x0100;
    public const uint BTN_ZL    = 0x0080;
    public const uint BTN_ZR    = 0x0040;
    public const uint BTN_L     = 0x0020;
    public const uint BTN_R     = 0x0010;
    public const uint BTN_PLUS  = 0x0008;
    public const uint BTN_MINUS = 0x0004;
    public const uint BTN_L3    = 0x10000;
    public const uint BTN_R3    = 0x20000;
    public const uint BTN_TV    = 0x40000;

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    public static extern int wup_core_start(string? ip, int quality);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void wup_core_stop();

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void wup_core_set_target(IntPtr hwnd);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void wup_core_set_profile(int profile);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int wup_core_refresh_vigem();

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void wup_core_set_options(int touch, int audio, int aspect, int cursor);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void wup_core_rumble(int ms);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void wup_core_backlight(int level);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void wup_core_get_status(out WupCoreStatus status);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int wup_core_copy_preview(byte[] dstBgra, int dstBytes);

    /* Win32 window enumeration for Source selector */
    public record WindowEntry(IntPtr Hwnd, string Title)
    {
        public override string ToString() => Title;
    }

    private delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
    [DllImport("user32.dll")] private static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lParam);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll")] private static extern IntPtr GetWindow(IntPtr hWnd, uint uCmd);
    [DllImport("user32.dll")] private static extern int GetWindowLong(IntPtr hWnd, int nIndex);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetWindowText(IntPtr hWnd, StringBuilder lpString, int nMaxCount);
    [DllImport("user32.dll")] private static extern bool GetWindowRect(IntPtr hWnd, out RECT lpRect);

    [StructLayout(LayoutKind.Sequential)]
    private struct RECT { public int Left, Top, Right, Bottom; }

    public static List<WindowEntry> EnumerateWindows(IntPtr ignoreHwnd)
    {
        var list = new List<WindowEntry>
        {
            new(IntPtr.Zero, "🖥️ Écran complet (Moniteur principal)")
        };

        EnumWindows((hwnd, _) =>
        {
            if (hwnd == ignoreHwnd) return true;
            if (!IsWindowVisible(hwnd)) return true;
            if (GetWindow(hwnd, 4 /* GW_OWNER */) != IntPtr.Zero) return true;
            if ((GetWindowLong(hwnd, -20 /* GWL_EXSTYLE */) & 0x80 /* WS_EX_TOOLWINDOW */) != 0) return true;

            var sb = new StringBuilder(160);
            if (GetWindowText(hwnd, sb, sb.Capacity) <= 0) return true;
            if (!GetWindowRect(hwnd, out var r) || (r.Right - r.Left) < 120 || (r.Bottom - r.Top) < 80) return true;

            list.Add(new WindowEntry(hwnd, "🪟 " + sb.ToString()));
            return true;
        }, IntPtr.Zero);

        return list;
    }
}
