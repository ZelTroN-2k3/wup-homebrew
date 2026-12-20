using System.Windows;
using System.Windows.Media;

namespace WupPcStream;

public partial class App : Application
{
    public static void ApplyTheme(bool dark, string accentHex)
    {
        var r = Current.Resources;
        if (dark)
        {
            r["BgMain"]            = Brush("#111318");
            r["BgCard"]            = Brush("#1B1F27");
            r["BgCardAlt"]         = Brush("#232833");
            r["BgInput"]           = Brush("#14171D");
            r["BgConsole"]         = Brush("#0D0F13");
            r["TextConsole"]       = Brush("#D4DCE8");
            r["BgBadge"]           = Brush("#262A34");
            r["BorderBrushSubtle"] = Brush("#2D3340");
            r["TextPrimary"]       = Brush("#F2F4F8");
            r["TextSecondary"]     = Brush("#9BA3B4");
            r["DangerBg"]          = Brush("#3D1C1E");
            r["DangerFg"]          = Brush("#FF8A80");
            r["ScrollThumb"]       = Brush("#3E4656");
            r["ScrollThumbHover"]  = Brush("#5A657B");
        }
        else
        {
            r["BgMain"]            = Brush("#EFF3F8");
            r["BgCard"]            = Brush("#FFFFFF");
            r["BgCardAlt"]         = Brush("#E6ECF4");
            r["BgInput"]           = Brush("#F6F8FB");
            r["BgConsole"]         = Brush("#141820");
            r["TextConsole"]       = Brush("#DCE4F0");
            r["BgBadge"]           = Brush("#E4EAF3");
            r["BorderBrushSubtle"] = Brush("#CBD5E1");
            r["TextPrimary"]       = Brush("#131C2B");
            r["TextSecondary"]     = Brush("#526078");
            r["DangerBg"]          = Brush("#FDE8E8");
            r["DangerFg"]          = Brush("#C62828");
            r["ScrollThumb"]       = Brush("#B4C0D2");
            r["ScrollThumbHover"]  = Brush("#8A9AB2");
        }
        r["AccentBlue"] = Brush(string.IsNullOrWhiteSpace(accentHex) ? "#0096C8" : accentHex);
    }

    private static SolidColorBrush Brush(string hex) =>
        new((Color)ColorConverter.ConvertFromString(hex));
}
