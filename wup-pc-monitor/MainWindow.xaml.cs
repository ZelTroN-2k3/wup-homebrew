using System;
using System.ComponentModel;
using System.Drawing;
using System.IO;
using System.Windows;
using System.Windows.Media;
using Microsoft.Win32;
using Forms = System.Windows.Forms;
using MediaColor = System.Windows.Media.Color;

namespace WupPcMonitor;

public partial class MainWindow : Window
{
    private readonly TelemetryService _svc = new();
    private Forms.NotifyIcon? _tray;
    private bool _reallyClosing;
    private bool _lightTheme;

    private const string RunKey = @"Software\Microsoft\Windows\CurrentVersion\Run";
    private const string RunName = "WupPcMonitor";

    public MainWindow()
    {
        InitializeComponent();
        SetupTray();
        LoadStartupCheck();

        PcIpTxt.Text = $"IP PC : {TelemetryService.GetLocalLanIp()}:28820";
        _svc.OnSnapshot += snap => Dispatcher.BeginInvoke(() => UpdateUi(snap));
        _svc.Start();

        // Start minimized to tray if launched with --minimized (Windows startup)
        var args = Environment.GetCommandLineArgs();
        if (Array.Exists(args, a => a.Equals("--minimized", StringComparison.OrdinalIgnoreCase)))
        {
            Hide();
        }
    }

    private void SetupTray()
    {
        try
        {
            var uri = new Uri("pack://application:,,,/wup_pc_monitor.ico");
            var sri = System.Windows.Application.GetResourceStream(uri);
            Icon? ico = sri != null ? new Icon(sri.Stream) : SystemIcons.Application;

            var menu = new Forms.ContextMenuStrip();
            menu.Items.Add("Ouvrir WUP PC Monitor", null, (_, _) => RestoreWindow());
            menu.Items.Add(new Forms.ToolStripSeparator());
            menu.Items.Add("Quitter", null, (_, _) => QuitApp());

            _tray = new Forms.NotifyIcon
            {
                Icon = ico,
                Text = "WUP PC Monitor Pro (UDP 28820)",
                Visible = true,
                ContextMenuStrip = menu
            };
            _tray.DoubleClick += (_, _) => RestoreWindow();
        }
        catch { }
    }

    private void RestoreWindow()
    {
        Show();
        WindowState = WindowState.Normal;
        Activate();
    }

    private void QuitApp()
    {
        _reallyClosing = true;
        Close();
    }

    private void LoadStartupCheck()
    {
        try
        {
            using var k = Registry.CurrentUser.OpenSubKey(RunKey, false);
            StartupChk.IsChecked = k?.GetValue(RunName) != null;
        }
        catch { }
    }

    private void StartupChk_Click(object sender, RoutedEventArgs e)
    {
        try
        {
            using var k = Registry.CurrentUser.OpenSubKey(RunKey, true);
            if (k == null) return;
            if (StartupChk.IsChecked == true)
            {
                var exe = Environment.ProcessPath ?? "";
                if (!string.IsNullOrEmpty(exe))
                    k.SetValue(RunName, $"\"{exe}\" --minimized");
            }
            else
            {
                k.DeleteValue(RunName, false);
            }
        }
        catch { }
    }

    private void PadIpBox_TextChanged(object sender, System.Windows.Controls.TextChangedEventArgs e)
    {
        _svc.ManualPadIp = PadIpBox.Text;
    }

    private void UpdateUi(PcSnapshot s)
    {
        var pad = _svc.ConnectedPadIp;
        if (pad != null)
        {
            StatusDot.Fill = (SolidColorBrush)FindResource("AccentGreen");
            StatusTxt.Text = $"GamePad : {pad}";
        }
        else
        {
            StatusDot.Fill = (SolidColorBrush)FindResource("AccentAmber");
            StatusTxt.Text = $"Diffusion LAN (#{s.Seq})";
        }

        PcIpTxt.Text = $"IP PC : {s.PcIp}:28820";

        // CPU
        CpuPctTxt.Text = $"{s.CpuPct} %";
        CpuNameTxt.Text = s.CpuName;
        CpuBar.Value = s.CpuPct;
        string freq = s.CpuMhz > 0 ? $"{s.CpuMhz / 1000.0:0.00} GHz" : "-";
        CpuMetaTxt.Text = $"Cœurs : {s.CpuCores} | Fréq : {freq} | Proc : {s.ProcCount}";

        // RAM
        RamPctTxt.Text = $"{s.RamPct} %";
        RamDetailTxt.Text = $"{s.RamUsedMb / 1024.0:0.0} / {s.RamTotalMb / 1024.0:0.0} Go";
        RamBar.Value = s.RamPct;
        RamMetaTxt.Text = $"Libre : {s.RamAvailMb / 1024.0:0.0} Go | Validée : {s.RamCommitMb / 1024.0:0.0} Go";

        // GPU
        GpuPctTxt.Text = $"{s.GpuPct} %";
        GpuNameTxt.Text = s.GpuName;
        GpuBar.Value = s.GpuPct;
        string vram = s.VramTotalMb > 0 ? $"{s.VramUsedMb / 1024.0:0.1}/{s.VramTotalMb / 1024.0:0.0} Go" : "-";
        string gtmp = s.GpuTempC >= 0 ? $"{s.GpuTempC}°C" : "-";
        string gfan = s.GpuFanPct <= 100 ? $"{s.GpuFanPct}%" : "-";
        GpuMetaTxt.Text = $"VRAM : {vram} | Temp : {gtmp} | Fan : {gfan}";

        // Disk & Network
        DiskPctTxt.Text = $"{s.DiskPct} %";
        DiskRwTxt.Text = $"Lect : {s.DiskReadKbs / 1024.0:0.1} Mo/s | Écr : {s.DiskWriteKbs / 1024.0:0.1} Mo/s";
        DiskBar.Value = s.DiskPct;
        string rx = s.NetRxKbs >= 1024 ? $"{s.NetRxKbs / 1024.0:0.1} Mo/s" : $"{s.NetRxKbs} Ko/s";
        string tx = s.NetTxKbs >= 1024 ? $"{s.NetTxKbs / 1024.0:0.1} Mo/s" : $"{s.NetTxKbs} Ko/s";
        NetMetaTxt.Text = $"{s.NetName} : ↓ {rx} | ↑ {tx}";

        if (_tray != null)
            _tray.Text = $"WUP PC Monitor — CPU {s.CpuPct}% | RAM {s.RamPct}% | GPU {s.GpuPct}%";
    }

    private void ThemeBtn_Click(object sender, RoutedEventArgs e)
    {
        _lightTheme = !_lightTheme;
        var res = System.Windows.Application.Current.Resources;
        if (_lightTheme)
        {
            res["BgMain"] = new SolidColorBrush(MediaColor.FromRgb(243, 246, 250));
            res["BgCard"] = new SolidColorBrush(MediaColor.FromRgb(255, 255, 255));
            res["BgCardAlt"] = new SolidColorBrush(MediaColor.FromRgb(233, 238, 245));
            res["BgInput"] = new SolidColorBrush(MediaColor.FromRgb(255, 255, 255));
            res["BorderBrushSubtle"] = new SolidColorBrush(MediaColor.FromRgb(206, 214, 226));
            res["TextPrimary"] = new SolidColorBrush(MediaColor.FromRgb(20, 26, 38));
            res["TextSecondary"] = new SolidColorBrush(MediaColor.FromRgb(86, 98, 120));
            ThemeBtn.Content = "🌙 Sombre";
        }
        else
        {
            res["BgMain"] = new SolidColorBrush(MediaColor.FromRgb(17, 19, 24));
            res["BgCard"] = new SolidColorBrush(MediaColor.FromRgb(27, 31, 39));
            res["BgCardAlt"] = new SolidColorBrush(MediaColor.FromRgb(35, 40, 51));
            res["BgInput"] = new SolidColorBrush(MediaColor.FromRgb(20, 23, 29));
            res["BorderBrushSubtle"] = new SolidColorBrush(MediaColor.FromRgb(45, 51, 64));
            res["TextPrimary"] = new SolidColorBrush(MediaColor.FromRgb(242, 244, 248));
            res["TextSecondary"] = new SolidColorBrush(MediaColor.FromRgb(155, 163, 180));
            ThemeBtn.Content = "☀ Clair";
        }
    }

    private void HideTrayBtn_Click(object sender, RoutedEventArgs e) => Hide();
    private void QuitBtn_Click(object sender, RoutedEventArgs e) => QuitApp();

    private void Window_StateChanged(object sender, EventArgs e)
    {
        if (WindowState == WindowState.Minimized && TrayChk.IsChecked == true)
            Hide();
    }

    private void Window_Closing(object sender, CancelEventArgs e)
    {
        if (!_reallyClosing && TrayChk.IsChecked == true)
        {
            e.Cancel = true;
            Hide();
            return;
        }
        _svc.Dispose();
        if (_tray != null)
        {
            _tray.Visible = false;
            _tray.Dispose();
            _tray = null;
        }
    }
}
