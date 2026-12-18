using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;
using Path = System.IO.Path;
using WupManager.Services;

namespace WupManager;

public partial class InfoWindow : Window
{
    public InfoWindow(Window owner, string repoRoot, string backupsDir)
    {
        InitializeComponent();
        Owner = owner;

        Title = Loc.T("info_win_title");
        AppMetaTxt.Text = $"v1.1.0  •  .NET 8 WPF (Windows x64)";
        SecFwTxt.Text = Loc.T("info_sec_fw");
        SecBinsTxt.Text = Loc.T("info_sec_bins");
        SecToolsTxt.Text = Loc.T("info_sec_tools");
        LblName.Text = Loc.T("info_lbl_name");
        LblVer.Text = Loc.T("info_lbl_ver");
        LblAuthor.Text = Loc.T("info_lbl_author");
        LblLicense.Text = Loc.T("info_lbl_license");
        LblTarget.Text = Loc.T("info_lbl_target");
        CloseBtn.Content = Loc.T("btn_close");

        var cfg = ReadAppCfg(Path.Combine(repoRoot, "menu", "app", "app.cfg"));
        ValName.Text = cfg.GetValueOrDefault("name", "Homebrew Menu (wup-homebrew)");
        ValVer.Text = cfg.GetValueOrDefault("version", "2.10.1");
        ValAuthor.Text = $"{cfg.GetValueOrDefault("author", "wup-homebrew")} (ravensclawx + custom build)";
        ValLicense.Text = "GPL-3.0-or-later";
        ValTarget.Text = "Wii U GamePad (WUP-010) — LVC rev 7677";

        var menuWup = Path.Combine(repoRoot, "menu", "build", "apps", "homebrew_menu.wup");
        var emuWup = Path.Combine(repoRoot, "menu", "build", "apps", "homebrew_menu_emu.wup");
        var kernBin = Path.Combine(repoRoot, "kernel", "build", "kernel.bin");
        BinsTxt.Text =
            $"• homebrew_menu.wup     : {DescribeFile(menuWup)}\n" +
            $"• homebrew_menu_emu.wup : {DescribeFile(emuWup)}\n" +
            $"• kernel.bin            : {DescribeFile(kernBin)}";

        AddToolRow("Python 3", CheckExe("python", "--version"));
        AddToolRow("LLVM / clang", CheckExe("clang", "--version"));
        var emuExe = Path.Combine(repoRoot, "build-vs2022", "emulator", "Release", "wup-emu.exe");
        AddToolRow("wup-emu.exe", File.Exists(emuExe) ? Loc.T("info_ok") : null);

        string? bkInfo = FindBackup(backupsDir);
        AddToolRow("Flash Backup", bkInfo);
    }

    private void AddToolRow(string name, string? status)
    {
        bool ok = !string.IsNullOrEmpty(status);
        var row = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 3, 0, 3) };
        row.Children.Add(new Ellipse
        {
            Width = 9, Height = 9, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 0, 8, 0),
            Fill = (Brush)FindResource(ok ? "AccentGreen" : "AccentRed")
        });
        row.Children.Add(new TextBlock { Text = $"{name} : ", FontWeight = FontWeights.SemiBold, FontSize = 12.5 });
        row.Children.Add(new TextBlock
        {
            Text = ok ? status : Loc.T("info_missing"),
            Foreground = (Brush)FindResource("TextSecondary"), FontSize = 12.5
        });
        ToolsPanel.Children.Add(row);
    }

    private static Dictionary<string, string> ReadAppCfg(string path)
    {
        var d = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        if (!File.Exists(path)) return d;
        foreach (var raw in File.ReadAllLines(path))
        {
            var line = raw.Trim();
            if (line.Length == 0 || line.StartsWith('#')) continue;
            int eq = line.IndexOf('=');
            if (eq > 0) d[line[..eq].Trim()] = line[(eq + 1)..].Trim();
        }
        return d;
    }

    private static string DescribeFile(string path)
    {
        if (!File.Exists(path)) return Loc.T("info_missing");
        var fi = new FileInfo(path);
        return $"{fi.Length / 1024} Ko  ({fi.LastWriteTime:dd/MM/yyyy HH:mm})";
    }

    private static string? CheckExe(string exe, string args)
    {
        try
        {
            var psi = new ProcessStartInfo
            {
                FileName = exe, Arguments = args, UseShellExecute = false,
                CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true
            };
            using var p = Process.Start(psi);
            if (p is null) return null;
            var line = p.StandardOutput.ReadLine();
            p.WaitForExit(1500);
            return p.ExitCode == 0 ? (string.IsNullOrWhiteSpace(line) ? Loc.T("info_ok") : line.Trim()) : null;
        }
        catch { return null; }
    }

    private static string? FindBackup(string backupsDir)
    {
        if (!Directory.Exists(backupsDir)) return null;
        foreach (var d in Directory.GetDirectories(backupsDir).OrderByDescending(x => x))
        {
            var fl = Path.Combine(d, "flash.bin");
            if (File.Exists(fl) && new FileInfo(fl).Length >= 33554432)
                return Loc.F("info_backup_ok", Path.GetFileName(d));
        }
        return null;
    }

    private void CloseBtn_Click(object sender, RoutedEventArgs e) => Close();
}
