using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;
using Microsoft.Win32;
using WupManager.Services;

namespace WupManager;

public record BackupItem(string Name, string Size, string Date, string FullPath);

public class ManagerSettings
{
    public string Ip { get; set; } = "192.168.1.7";
    public bool AutoRebuild { get; set; } = false;
    public bool AutoConnect { get; set; } = false;
    public string SavedFtpPassword { get; set; } = "";
    public int ProbeIntervalSec { get; set; } = 3;
    public int WifiReadChunk { get; set; } = 512;
    public string CustomRomsDir { get; set; } = "";
    public string CustomSavesDir { get; set; } = "";
    public string Language { get; set; } = "FR";
    public bool LightTheme { get; set; } = false;
    public int AccentIndex { get; set; } = 0;
}

public partial class MainWindow : Window
{
    public static readonly Color[] AccentColors =
    [
        Color.FromRgb(0x00, 0x96, 0xC8), // Wii U Blue
        Color.FromRgb(0x21, 0x96, 0xF3), // Blue
        Color.FromRgb(0xE5, 0x39, 0x35), // Red
        Color.FromRgb(0x2E, 0x9E, 0x5B), // Green
        Color.FromRgb(0x8E, 0x44, 0xAD), // Purple
        Color.FromRgb(0xF3, 0x9C, 0x12), // Orange
    ];

    public ManagerSettings Settings { get; private set; } = new();
    public string EffectiveRomsDir => !string.IsNullOrWhiteSpace(Settings.CustomRomsDir) && Directory.Exists(Settings.CustomRomsDir) ? Settings.CustomRomsDir : _appWupDir;
    public string EffectiveSavesDir => !string.IsNullOrWhiteSpace(Settings.CustomSavesDir) ? Settings.CustomSavesDir : Path.Combine(_workspaceRoot, "saves_backup");

    private readonly string _workspaceRoot;
    private readonly string _repoRoot;
    private readonly string _menuDir;
    private readonly string _emuDir;
    private readonly string _backupsDir;
    private readonly string _appWupDir;
    private readonly string _settingsPath;

    private readonly FtpSession _ftp = new();
    private readonly DispatcherTimer _statusTimer;
    private CancellationTokenSource? _taskCts;
    private string _ftpCwd = "/";
    private bool _taskRunning;
    private bool _probing;
    private GamePadStatus _lastStatus = new(false, false, false);

    public MainWindow()
    {
        InitializeComponent();

        _workspaceRoot = FindWorkspaceRoot();
        _repoRoot = Path.Combine(_workspaceRoot, "wup-homebrew-2.10.1");
        _menuDir = Path.Combine(_repoRoot, "menu");
        _emuDir = Path.Combine(_repoRoot, "emulator");
        _backupsDir = Path.Combine(_repoRoot, "wup-firmware", "backups");
        _appWupDir = Path.Combine(_workspaceRoot, "App-Wup");
        _settingsPath = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "WupManager", "settings.json");

        LoadSettings();
        ApplyTheme();
        ApplyLanguage();
        RefreshComPorts();
        RefreshBackups();

        _statusTimer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(Math.Clamp(Settings.ProbeIntervalSec, 3, 30)) };
        _statusTimer.Tick += async (_, _) => await RefreshStatusAsync();
        _statusTimer.Start();

        Loaded += async (_, _) =>
        {
            Log("WUP Manager v1.2.0 OK.");
            await RefreshStatusAsync();
            if (Settings.AutoConnect && _lastStatus.FtpOpen)
                await EnsureFtpConnectedAsync();
        };
    }

    private static string FindWorkspaceRoot()
    {
        var dir = AppContext.BaseDirectory;
        for (int i = 0; i < 6 && !string.IsNullOrEmpty(dir); i++)
        {
            if (Directory.Exists(Path.Combine(dir, "wup-homebrew-2.10.1")))
                return dir;
            dir = Path.GetDirectoryName(dir.TrimEnd(Path.DirectorySeparatorChar)) ?? "";
        }
        return @"D:\www\wup-homebrew";
    }

    private void LoadSettings()
    {
        try
        {
            if (File.Exists(_settingsPath))
            {
                var s = JsonSerializer.Deserialize<ManagerSettings>(File.ReadAllText(_settingsPath));
                if (s is not null) Settings = s;
            }
        }
        catch { Settings = new(); }

        if (string.IsNullOrWhiteSpace(Settings.Ip)) Settings.Ip = "192.168.1.7";
        if (!Loc.Languages.Contains(Settings.Language)) Settings.Language = "FR";
        Settings.AccentIndex = Math.Clamp(Settings.AccentIndex, 0, AccentColors.Length - 1);
        if (Settings.ProbeIntervalSec is not (3 or 5 or 10)) Settings.ProbeIntervalSec = 3;
        if (Settings.WifiReadChunk is not (512 or 1024 or 4096)) Settings.WifiReadChunk = 512;

        Loc.Current = Settings.Language;
        IpBox.Text = Settings.Ip;
        AutoRebuildChk.IsChecked = Settings.AutoRebuild;
        if (!string.IsNullOrEmpty(Settings.SavedFtpPassword)) FtpPassBox.Password = Settings.SavedFtpPassword;
    }

    private void SaveSettings()
    {
        try
        {
            Directory.CreateDirectory(Path.GetDirectoryName(_settingsPath)!);
            Settings.Ip = IpBox.Text.Trim();
            Settings.AutoRebuild = AutoRebuildChk.IsChecked == true;
            Settings.Language = Loc.Current;
            File.WriteAllText(_settingsPath, JsonSerializer.Serialize(Settings, new JsonSerializerOptions { WriteIndented = true }));
        }
        catch { }
    }

    // ---- Called live from ConfigWindow
    public void SetLanguage(string code)
    {
        if (!Loc.Languages.Contains(code)) return;
        Loc.Current = code;
        Settings.Language = code;
        ApplyLanguage();
        SaveSettings();
    }

    public void SetLightTheme(bool light)
    {
        Settings.LightTheme = light;
        ApplyTheme();
        SaveSettings();
    }

    public void SetAccent(int idx)
    {
        Settings.AccentIndex = Math.Clamp(idx, 0, AccentColors.Length - 1);
        ApplyTheme();
        SaveSettings();
    }

    public void UpdateGeneralSettings(bool autoConnect, bool autoRebuild)
    {
        Settings.AutoConnect = autoConnect;
        Settings.AutoRebuild = autoRebuild;
        AutoRebuildChk.IsChecked = autoRebuild;
        SaveSettings();
    }

    public void SetSavedFtpPassword(string pw)
    {
        Settings.SavedFtpPassword = pw;
        FtpPassBox.Password = pw;
        SaveSettings();
    }

    public void SetProbeInterval(int sec)
    {
        Settings.ProbeIntervalSec = sec;
        _statusTimer.Interval = TimeSpan.FromSeconds(sec);
        SaveSettings();
    }

    public void SetWifiReadChunk(int bytes)
    {
        Settings.WifiReadChunk = bytes;
        SaveSettings();
    }

    public void SetCustomFolders(string? romsDir, string? savesDir)
    {
        if (romsDir is not null) Settings.CustomRomsDir = romsDir;
        if (savesDir is not null) Settings.CustomSavesDir = savesDir;
        SaveSettings();
    }

    public void ResetAllSettings()
    {
        Settings = new ManagerSettings { Ip = IpBox.Text.Trim() };
        Loc.Current = Settings.Language;
        AutoRebuildChk.IsChecked = Settings.AutoRebuild;
        FtpPassBox.Password = "";
        _statusTimer.Interval = TimeSpan.FromSeconds(Settings.ProbeIntervalSec);
        ApplyTheme();
        ApplyLanguage();
        SaveSettings();
    }

    private void ApplyTheme()
    {
        var res = Application.Current.Resources;
        if (Settings.LightTheme)
        {
            res["BgMain"] = new SolidColorBrush(Color.FromRgb(0xF2, 0xF4, 0xF8));
            res["BgCard"] = new SolidColorBrush(Color.FromRgb(0xFF, 0xFF, 0xFF));
            res["BgCardAlt"] = new SolidColorBrush(Color.FromRgb(0xE8, 0xEC, 0xF2));
            res["BgInput"] = new SolidColorBrush(Color.FromRgb(0xF7, 0xF9, 0xFC));
            res["BgList"] = new SolidColorBrush(Color.FromRgb(0xFA, 0xFB, 0xFD));
            res["BgConsole"] = new SolidColorBrush(Color.FromRgb(0x16, 0x1A, 0x22));
            res["TextConsole"] = new SolidColorBrush(Color.FromRgb(0xE4, 0xEA, 0xF4));
            res["BgBadge"] = new SolidColorBrush(Color.FromRgb(0xE9, 0xED, 0xF4));
            res["BorderBrushSubtle"] = new SolidColorBrush(Color.FromRgb(0xD4, 0xDA, 0xE4));
            res["TextPrimary"] = new SolidColorBrush(Color.FromRgb(0x18, 0x1C, 0x24));
            res["TextSecondary"] = new SolidColorBrush(Color.FromRgb(0x5B, 0x64, 0x74));
            res["DangerBg"] = new SolidColorBrush(Color.FromRgb(0xFD, 0xEB, 0xEC));
            res["DangerFg"] = new SolidColorBrush(Color.FromRgb(0xC6, 0x28, 0x28));
            res["ScrollThumb"] = new SolidColorBrush(Color.FromRgb(0xC5, 0xCC, 0xD8));
            res["ScrollThumbHover"] = new SolidColorBrush(Color.FromRgb(0x98, 0xA3, 0xB5));
        }
        else
        {
            res["BgMain"] = new SolidColorBrush(Color.FromRgb(0x11, 0x13, 0x18));
            res["BgCard"] = new SolidColorBrush(Color.FromRgb(0x1B, 0x1F, 0x27));
            res["BgCardAlt"] = new SolidColorBrush(Color.FromRgb(0x23, 0x28, 0x33));
            res["BgInput"] = new SolidColorBrush(Color.FromRgb(0x14, 0x17, 0x1D));
            res["BgList"] = new SolidColorBrush(Color.FromRgb(0x12, 0x15, 0x1B));
            res["BgConsole"] = new SolidColorBrush(Color.FromRgb(0x0D, 0x0F, 0x13));
            res["TextConsole"] = new SolidColorBrush(Color.FromRgb(0xD4, 0xDC, 0xE8));
            res["BgBadge"] = new SolidColorBrush(Color.FromRgb(0x26, 0x2A, 0x34));
            res["BorderBrushSubtle"] = new SolidColorBrush(Color.FromRgb(0x2D, 0x33, 0x40));
            res["TextPrimary"] = new SolidColorBrush(Color.FromRgb(0xF2, 0xF4, 0xF8));
            res["TextSecondary"] = new SolidColorBrush(Color.FromRgb(0x9B, 0xA3, 0xB4));
            res["DangerBg"] = new SolidColorBrush(Color.FromRgb(0x3D, 0x1C, 0x1E));
            res["DangerFg"] = new SolidColorBrush(Color.FromRgb(0xFF, 0x8A, 0x80));
            res["ScrollThumb"] = new SolidColorBrush(Color.FromRgb(0x3E, 0x46, 0x56));
            res["ScrollThumbHover"] = new SolidColorBrush(Color.FromRgb(0x5A, 0x65, 0x7B));
        }

        res["AccentBlue"] = new SolidColorBrush(AccentColors[Settings.AccentIndex]);
        RenderStatusBadges();
    }

    private void ApplyLanguage()
    {
        Title = Loc.T("win_title");
        SubtitleTxt.Text = Loc.T("subtitle");
        IpLabelTxt.Text = Loc.T("ip_label");
        DetectBtn.Content = Loc.T("btn_detect");
        DetectBtn.ToolTip = Loc.T("tip_detect");
        UpdateConnectButton(_ftp.IsConnected);
        ConnectBtn.ToolTip = Loc.T("tip_connect");
        OpenWebBtn.Content = Loc.T("btn_open_web");
        OpenWebBtn.ToolTip = Loc.T("tip_open_web");
        LaunchStreamBtn.Content = Loc.T("btn_pc_stream");
        LaunchStreamBtn.ToolTip = Loc.T("tip_pc_stream");
        HelpBtnTxt.Text = Loc.T("btn_help");
        InfoBtnTxt.Text = Loc.T("btn_info");
        ConfigBtnTxt.Text = Loc.T("btn_config");

        TabFw.Header = Loc.T("tab_fw");
        TabApps.Header = Loc.T("tab_apps");
        TabBackups.Header = Loc.T("tab_backups");

        FwTitleTxt.Text = Loc.T("fw_title");
        FwDescTxt.Text = Loc.T("fw_desc");
        AutoRebuildChk.Content = Loc.T("chk_autorebuild");
        FlashWifiBtn.Content = Loc.T("btn_flash_wifi");
        RebuildBtn.Content = Loc.T("btn_rebuild");
        GenReleaseBtn.Content = Loc.T("btn_gen_release");
        GenReleaseBtn.ToolTip = Loc.T("tip_gen_release");
        LaunchEmuBtn.Content = Loc.T("btn_emu");
        DemoUiBtn.Content = Loc.T("btn_demo");
        DemoUiBtn.ToolTip = Loc.T("tip_demo");
        CancelTaskBtn.Content = Loc.T("btn_cancel");
        if (!_taskRunning) PhaseTxt.Text = Loc.T("phase_ready");

        UartTitleTxt.Text = Loc.T("uart_title");
        UartDescTxt.Text = Loc.T("uart_desc");
        UartInfoBtn.Content = Loc.T("btn_uart_info");
        UartBackupBtn.Content = Loc.T("btn_uart_backup");
        UartFlashBtn.Content = Loc.T("btn_uart_flash");

        LogTitleTxt.Text = Loc.T("log_title");
        ClearLogBtn.Content = Loc.T("btn_clear");

        NlTitleTxt.Text = Loc.T("nl_title");
        NlDescTxt.Text = Loc.T("nl_desc");
        SendWupBtn.Content = Loc.T("btn_send_wup");

        FtpUpBtn.Content = Loc.T("btn_parent");
        FtpPassLbl.Text = Loc.T("ftp_pass_lbl");
        FtpRefreshBtn.Content = Loc.T("btn_refresh");
        FtpUploadBtn.Content = Loc.T("btn_ftp_up");
        FtpDownloadBtn.Content = Loc.T("btn_ftp_down");
        FtpMkdirBtn.Content = Loc.T("btn_ftp_mkdir");
        FtpSavesBtn.Content = Loc.T("btn_ftp_saves");
        FtpDelBtn.Content = Loc.T("btn_ftp_del");
        ColName.Header = Loc.T("col_name");
        ColType.Header = Loc.T("col_type");
        ColSize.Header = Loc.T("col_size");
        if (!_ftp.IsConnected) FtpFooterTxt.Text = Loc.T("ftp_footer_init");
        FtpList.Items.Refresh();

        BkTitleTxt.Text = Loc.T("bk_title");
        ColFolder.Header = Loc.T("col_folder");
        ColFlash.Header = Loc.T("col_flash");
        ColDate.Header = Loc.T("col_date");
        OpenBkBtn.Content = Loc.T("btn_open_bk");
        OpenRomsBtn.Content = Loc.T("btn_open_roms");
        OpenDistBtn.Content = Loc.T("btn_open_dist");
        EditNotesBtn.Content = Loc.T("btn_edit_notes");
        OpenProjBtn.Content = Loc.T("btn_open_proj");

        HelpTitleTxt.Text = Loc.T("help_title");
        HelpBodyTxt.Text = Loc.T("help_body");
        PathsInfoTxt.Text = Loc.F("project_dir", _repoRoot);

        RenderStatusBadges();
    }

    private void ConfigBtn_Click(object sender, RoutedEventArgs e) => new ConfigWindow(this).ShowDialog();
    private void HelpBtn_Click(object sender, RoutedEventArgs e) => new HelpWindow(this).ShowDialog();
    private void InfoBtn_Click(object sender, RoutedEventArgs e) => new InfoWindow(this, _repoRoot, _backupsDir).ShowDialog();

    private async void Window_Closing(object? sender, System.ComponentModel.CancelEventArgs e)
    {
        SaveSettings();
        _statusTimer.Stop();
        _taskCts?.Cancel();
        await _ftp.DisconnectAsync();
    }

    // ---- Status & Connection
    private void RenderStatusBadges()
    {
        var green = (Brush)FindResource("AccentGreen");
        var accent = (Brush)FindResource("AccentBlue");
        var primary = (Brush)FindResource("TextPrimary");
        var secondary = (Brush)FindResource("TextSecondary");
        var grey = new SolidColorBrush(Color.FromRgb(0x77, 0x7E, 0x8C));

        if (_ftp.IsConnected)
        {
            FtpDot.Fill = accent;
            FtpStatusTxt.Text = Loc.T("st_connected");
            FtpStatusTxt.Foreground = primary;
        }
        else if (_lastStatus.FtpOpen)
        {
            FtpDot.Fill = green;
            FtpStatusTxt.Text = Loc.T("st_online");
            FtpStatusTxt.Foreground = primary;
        }
        else
        {
            FtpDot.Fill = grey;
            FtpStatusTxt.Text = Loc.T("st_offline");
            FtpStatusTxt.Foreground = secondary;
        }

        if (_lastStatus.UpdatePortOpen)
        {
            UpdDot.Fill = green;
            UpdStatusTxt.Text = Loc.T("st_upd_open");
            UpdStatusTxt.Foreground = primary;
        }
        else
        {
            UpdDot.Fill = grey;
            UpdStatusTxt.Text = Loc.T("st_upd_closed");
            UpdStatusTxt.Foreground = secondary;
        }
    }

    private async Task RefreshStatusAsync()
    {
        if (_probing || _taskRunning) return;
        _probing = true;
        try
        {
            var ip = IpBox.Text.Trim();
            if (_ftp.IsConnected)
            {
                var ok = await _ftp.PingAsync();
                if (!ok) UpdateConnectButton(false);
            }
            _lastStatus = await NetTools.ProbeAsync(ip);
            RenderStatusBadges();
        }
        finally { _probing = false; }
    }

    private void UpdateConnectButton(bool connected)
    {
        ConnectBtn.Content = connected ? Loc.T("btn_disconnect") : Loc.T("btn_connect");
        ConnectBtn.Style = (Style)FindResource(connected ? "ModernBtn" : "PrimaryBtn");
    }

    private async void DetectBtn_Click(object sender, RoutedEventArgs e)
    {
        DetectBtn.IsEnabled = false;
        Log("Scan Wi-Fi...");
        try
        {
            var ip = await NetTools.DiscoverGamePadAsync();
            if (ip is not null)
            {
                IpBox.Text = ip;
                SaveSettings();
                Log($"GamePad -> {ip}");
                await RefreshStatusAsync();
            }
            else
            {
                Log("GamePad non trouvé.");
            }
        }
        finally { DetectBtn.IsEnabled = true; }
    }

    private async void ConnectBtn_Click(object sender, RoutedEventArgs e)
    {
        if (_ftp.IsConnected)
        {
            await _ftp.DisconnectAsync();
            UpdateConnectButton(false);
            Log("Disconnected.");
            await RefreshStatusAsync();
            return;
        }
        await EnsureFtpConnectedAsync();
    }

    private async Task<bool> EnsureFtpConnectedAsync()
    {
        var ip = IpBox.Text.Trim();
        if (string.IsNullOrWhiteSpace(ip)) return false;
        if (_ftp.IsConnected && _ftp.Host == ip) return true;
        SaveSettings();
        ConnectBtn.IsEnabled = false;
        try
        {
            await _ftp.ConnectAsync(ip, FtpPassBox.Password);
            UpdateConnectButton(true);
            Log($"Connected -> {ip} (PC icon active)");
            await RefreshStatusAsync();
            await LoadFtpDirAsync(_ftpCwd);
            return true;
        }
        catch (Exception ex)
        {
            UpdateConnectButton(false);
            Log($"FTP error ({ip}): {ex.Message}");
            FtpFooterTxt.Text = ex.Message;
            return false;
        }
        finally { ConnectBtn.IsEnabled = true; }
    }

    // ---- Task runner helpers
    private void SetBusy(bool busy, string phase = "")
    {
        _taskRunning = busy;
        if (busy) _statusTimer.Stop();
        else _statusTimer.Start();
        FlashWifiBtn.IsEnabled = !busy;
        RebuildBtn.IsEnabled = !busy;
        GenReleaseBtn.IsEnabled = !busy;
        DemoUiBtn.IsEnabled = !busy;
        SendWupBtn.IsEnabled = !busy;
        UartInfoBtn.IsEnabled = !busy;
        UartBackupBtn.IsEnabled = !busy;
        UartFlashBtn.IsEnabled = !busy;
        CancelTaskBtn.Visibility = busy ? Visibility.Visible : Visibility.Collapsed;
        if (!string.IsNullOrEmpty(phase)) PhaseTxt.Text = phase;
        if (!busy) { _taskCts?.Dispose(); _taskCts = null; }
    }

    private void Log(string msg)
    {
        Dispatcher.Invoke(() =>
        {
            LogBox.AppendText($"[{DateTime.Now:HH:mm:ss}] {msg}\n");
            LogBox.ScrollToEnd();
        });
    }

    private void SetProgress(string phase, int pct)
    {
        Dispatcher.Invoke(() =>
        {
            PhaseTxt.Text = phase;
            UpdateProgress.Value = Math.Clamp(pct, 0, 100);
            PctTxt.Text = $"{Math.Clamp(pct, 0, 100)} %";
        });
    }

    private void ClearLogBtn_Click(object sender, RoutedEventArgs e) => LogBox.Clear();

    private void CancelTaskBtn_Click(object sender, RoutedEventArgs e)
    {
        _taskCts?.Cancel();
        Log("Cancel...");
    }

    // ---- Tab 1: Firmware & Update
    private async Task<bool> RunRebuildAsync(CancellationToken ct)
    {
        SetProgress("homebrew_menu.wup...", 15);
        Log("=== Build Homebrew Menu ===");
        int r1 = await NetTools.RunProcessAsync("python", @"..\libwup\tools\wupbuild.py app", _menuDir, null, Log, ct);
        if (r1 != 0) { Log($"Build failed ({r1})."); return false; }

        SetProgress("homebrew_menu_emu.wup...", 65);
        int r2 = await NetTools.RunProcessAsync("python", @"tools\build_emu_menu.py", _menuDir, null, Log, ct);
        if (r2 != 0) { Log($"Emu build failed ({r2})."); return false; }

        SetProgress("OK", 100);
        return true;
    }

    private async void RebuildBtn_Click(object sender, RoutedEventArgs e)
    {
        _taskCts = new CancellationTokenSource();
        SetBusy(true, "Build...");
        try { await RunRebuildAsync(_taskCts.Token); }
        catch (OperationCanceledException) { Log("Cancelled."); }
        catch (Exception ex) { Log($"Error: {ex.Message}"); }
        finally { SetBusy(false); }
    }

    private void OpenWebBtn_Click(object sender, RoutedEventArgs e)
    {
        var ip = IpBox.Text.Trim();
        if (string.IsNullOrWhiteSpace(ip)) return;
        SaveSettings();
        var url = ip.StartsWith("http://", StringComparison.OrdinalIgnoreCase) || ip.StartsWith("https://", StringComparison.OrdinalIgnoreCase)
            ? ip : $"http://{ip}/";
        try
        {
            Process.Start(new ProcessStartInfo(url) { UseShellExecute = true });
            Log($"Web UI -> {url}");
        }
        catch (Exception ex) { Log($"Web UI error: {ex.Message}"); }
    }

    private void LaunchStreamBtn_Click(object sender, RoutedEventArgs e)
    {
        string[] candidates =
        {
            Path.Combine(AppContext.BaseDirectory, "WUP PC Stream.exe"),
            Path.Combine(_workspaceRoot, "WUP PC Stream.exe"),
            Path.Combine(_workspaceRoot, "wup-pc-stream", "publish_sf", "WUP PC Stream.exe")
        };
        var exe = candidates.FirstOrDefault(File.Exists);
        if (exe == null)
        {
            MessageBox.Show("WUP PC Stream.exe introuvable.\nCompilez wup-pc-stream/build.bat ou placez WUP PC Stream.exe à côté de WUP Manager.exe.",
                "WUP Manager", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }
        try
        {
            Process.Start(new ProcessStartInfo(exe)
            {
                WorkingDirectory = Path.GetDirectoryName(exe) ?? _workspaceRoot,
                UseShellExecute = true
            });
            Log($"WUP PC Stream -> {exe}");
        }
        catch (Exception ex) { Log($"PC Stream error: {ex.Message}"); }
    }

    private void LaunchMonitorBtn_Click(object sender, RoutedEventArgs e)
    {
        string[] candidates =
        {
            Path.Combine(AppContext.BaseDirectory, "WUP PC Monitor.exe"),
            Path.Combine(_workspaceRoot, "WUP PC Monitor.exe"),
            Path.Combine(_workspaceRoot, "wup-pc-monitor", "publish_sf", "WUP PC Monitor.exe")
        };
        var exe = candidates.FirstOrDefault(File.Exists);
        if (exe == null)
        {
            MessageBox.Show("WUP PC Monitor.exe introuvable.\nCompilez wup-pc-monitor/build.bat ou placez WUP PC Monitor.exe à côté de WUP Manager.exe.",
                "WUP Manager", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }
        try
        {
            Process.Start(new ProcessStartInfo
            {
                FileName = exe,
                WorkingDirectory = Path.GetDirectoryName(exe) ?? _workspaceRoot,
                UseShellExecute = true
            });
            Log($"WUP PC Monitor -> {exe}");
        }
        catch (Exception ex) { Log($"PC Monitor error: {ex.Message}"); }
    }

    private async void GenReleaseBtn_Click(object sender, RoutedEventArgs e)
    {
        var script = Path.Combine(_workspaceRoot, "build_store_and_release.py");
        if (!File.Exists(script))
        {
            MessageBox.Show($"Script introuvable :\n{script}", "WUP Manager", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }
        _taskCts = new CancellationTokenSource();
        SetBusy(true, Loc.T("phase_gen_release"));
        SetProgress(Loc.T("phase_gen_release"), 25);
        Log("=== Build Releases + Store (dist-web/) ===");
        try
        {
            int rc = await NetTools.RunProcessAsync("python", "-u build_store_and_release.py --base-url https://freelance-addons.net/wup", _workspaceRoot, null, Log, _taskCts.Token);
            if (rc == 0)
            {
                SetProgress(Loc.T("phase_gen_done"), 100);
                Log("OK -> dist-web/");
                var distDir = Path.Combine(_workspaceRoot, "dist-web");
                if (Directory.Exists(distDir))
                    Process.Start(new ProcessStartInfo("explorer.exe", distDir) { UseShellExecute = true });
            }
            else
            {
                SetProgress($"Error ({rc})", 0);
                Log($"Generation failed ({rc}).");
            }
        }
        catch (OperationCanceledException) { Log("Cancelled."); }
        catch (Exception ex) { Log($"Error: {ex.Message}"); }
        finally { SetBusy(false); }
    }

    private void OpenDistBtn_Click(object sender, RoutedEventArgs e)
    {
        var distDir = Path.Combine(_workspaceRoot, "dist-web");
        Directory.CreateDirectory(distDir);
        Process.Start(new ProcessStartInfo("explorer.exe", distDir) { UseShellExecute = true });
    }

    private void EditNotesBtn_Click(object sender, RoutedEventArgs e)
    {
        var notes = Path.Combine(_workspaceRoot, "releases_notes.json");
        if (!File.Exists(notes))
        {
            MessageBox.Show($"Fichier introuvable :\n{notes}", "WUP Manager", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }
        try { Process.Start(new ProcessStartInfo(notes) { UseShellExecute = true }); }
        catch (Exception ex) { Log($"Open notes error: {ex.Message}"); }
    }

    private async void FlashWifiBtn_Click(object sender, RoutedEventArgs e)
    {
        var ip = IpBox.Text.Trim();
        if (string.IsNullOrWhiteSpace(ip)) return;
        SaveSettings();

        _taskCts = new CancellationTokenSource();
        SetBusy(true, "...");
        UpdateProgress.Value = 0; PctTxt.Text = "0 %";

        /* Wait for any background status probe to finish so it never touches TCP 28802 during the flash */
        while (_probing) await Task.Delay(50);

        bool portReady = _lastStatus.UpdatePortOpen || await NetTools.CheckPortAsync(ip, 28802, 700);
        if (!portReady)
        {
            SetBusy(false, Loc.T("phase_ready"));
            MessageBox.Show(Loc.F("msg_port_closed", ip), Loc.T("msg_port_closed_title"), MessageBoxButton.OK, MessageBoxImage.Information);
            return;
        }
        if (!_lastStatus.UpdatePortOpen) await Task.Delay(250);

        if (_ftp.IsConnected) await _ftp.DisconnectAsync();

        try
        {
            if (AutoRebuildChk.IsChecked == true)
            {
                if (!await RunRebuildAsync(_taskCts.Token)) return;
            }

            int chunk = Settings.WifiReadChunk <= 512 ? 256 : Settings.WifiReadChunk;
            Log($"=== Wi-Fi Flash -> {ip} (fast CRC / chunk {chunk} B) ===");
            SetProgress("...", 2);
            var env = new Dictionary<string, string>
            {
                ["WUP_PORT"] = $"tcp:{ip}",
                ["WUP_READ_CHUNK"] = chunk.ToString()
            };
            var rx = new Regex(@"(Reading|Writing|Verifying)\s+(\d+)\s*/\s*(\d+)", RegexOptions.Compiled);

            int code = await NetTools.RunProcessAsync("python", @"-u tools\install.py", _menuDir, env, line =>
            {
                var m = rx.Match(line);
                if (m.Success)
                {
                    var kind = m.Groups[1].Value;
                    int done = int.Parse(m.Groups[2].Value);
                    int tot = Math.Max(1, int.Parse(m.Groups[3].Value));
                    int pct = kind switch
                    {
                        "Reading" => done * 30 / tot,
                        "Writing" => 30 + done * 45 / tot,
                        "Verifying" => 75 + done * 25 / tot,
                        _ => 0
                    };
                    string label = kind switch
                    {
                        "Reading" => Loc.F("phase_reading", done, tot),
                        "Writing" => Loc.F("phase_writing", done, tot),
                        "Verifying" => Loc.F("phase_verifying", done, tot),
                        _ => line
                    };
                    SetProgress(label, pct);
                }
                else if (!string.IsNullOrWhiteSpace(line))
                {
                    Log(line);
                }
            }, _taskCts.Token);

            if (code == 0)
            {
                SetProgress(Loc.T("phase_done"), 100);
                Log("OK: " + Loc.T("phase_done"));
            }
            else
            {
                SetProgress(Loc.T("phase_err"), (int)UpdateProgress.Value);
                Log($"Flash failed ({code}).");
            }
        }
        catch (OperationCanceledException) { Log("Cancelled."); SetProgress(Loc.T("phase_ready"), 0); }
        catch (Exception ex) { Log($"Error: {ex.Message}"); }
        finally
        {
            SetBusy(false);
            UpdateConnectButton(false);
            await RefreshStatusAsync();
        }
    }

    private async void DemoUiBtn_Click(object sender, RoutedEventArgs e)
    {
        var ip = IpBox.Text.Trim();
        if (!await NetTools.CheckPortAsync(ip, 28802, 700))
        {
            MessageBox.Show(Loc.F("msg_port_closed", ip), Loc.T("msg_port_closed_title"), MessageBoxButton.OK, MessageBoxImage.Information);
            return;
        }
        _taskCts = new CancellationTokenSource();
        SetBusy(true, "Demo...");
        try
        {
            var script =
                "import sys, time; sys.path.insert(0, r'" + Path.Combine(_repoRoot, "libwup", "tools") + "'); " +
                "from wupmon import WupMon; m = WupMon('tcp:" + ip + "', timeout=5.0); " +
                "steps=[('prep',0,158,0x10000,0.6),('prep',80,158,0x50000,0.6),('prep',158,158,0xa0000,0.5)," +
                "('write',20,132,0x18000,0.6),('write',66,132,0x48000,0.6),('write',132,132,0x94000,0.6)," +
                "('verify',60,158,0x38000,0.6),('verify',158,158,0xa0000,0.5),('done',132,132,0,0)]; " +
                "[ (m.cmd('upd %s %d %d 0x%x'%(p,d,t,a)), print(p,d,'/',t), time.sleep(s) if s else None) for p,d,t,a,s in steps ]";
            int r = await NetTools.RunProcessAsync("python", $"-c \"{script}\"", _menuDir, null, Log, _taskCts.Token);
            SetProgress(r == 0 ? Loc.T("phase_done") : Loc.T("phase_err"), r == 0 ? 100 : 0);
        }
        catch (Exception ex) { Log($"Demo error: {ex.Message}"); }
        finally { SetBusy(false); }
    }

    private async void LaunchEmuBtn_Click(object sender, RoutedEventArgs e)
    {
        try
        {
            Log("Starting wup-emu...");
            await NetTools.RunProcessAsync("python", "sync_emu_apps.py", _emuDir, null, Log, CancellationToken.None);
            var exe = Path.Combine(_repoRoot, "build-vs2022", "emulator", "Release", "wup-emu.exe");
            Process.Start(new ProcessStartInfo
            {
                FileName = exe,
                Arguments = "--flash \"emu_flash.bin\" --flash-writeback --kernel \"..\\kernel\\build\\kernel.bin\" --menu \"..\\menu\\build\\apps\\homebrew_menu_emu.wup\"",
                WorkingDirectory = _emuDir,
                UseShellExecute = false
            });
        }
        catch (Exception ex) { Log($"Emulator error: {ex.Message}"); }
    }

    // ---- UART
    private void RefreshComPorts()
    {
        var ports = NetTools.ListComPorts();
        ComPortBox.ItemsSource = ports;
        if (ports.Count > 0) ComPortBox.SelectedIndex = ports.Count - 1;
    }

    private void RefreshComBtn_Click(object sender, RoutedEventArgs e) => RefreshComPorts();

    private string SelectedComArg() => ComPortBox.SelectedItem is string p && !string.IsNullOrWhiteSpace(p) ? $"--port {p} " : "";

    private async Task RunUartCmdAsync(string label, string scriptArgs)
    {
        _taskCts = new CancellationTokenSource();
        SetBusy(true, label);
        Log($"=== {label} ===");
        try
        {
            int r = await NetTools.RunProcessAsync("python", scriptArgs, _menuDir, null, Log, _taskCts.Token);
            SetProgress(r == 0 ? $"{label}: OK" : $"{label}: err ({r})", r == 0 ? 100 : 0);
            RefreshBackups();
        }
        catch (OperationCanceledException) { Log("UART cancelled."); }
        catch (Exception ex) { Log($"UART error: {ex.Message}"); }
        finally { SetBusy(false); }
    }

    private async void UartInfoBtn_Click(object sender, RoutedEventArgs e) =>
        await RunUartCmdAsync(Loc.T("btn_uart_info"), $@"tools\flash\wuptool\wuptool.py {SelectedComArg()}info --no-poweroff");

    private async void UartBackupBtn_Click(object sender, RoutedEventArgs e) =>
        await RunUartCmdAsync(Loc.T("btn_uart_backup"), $@"tools\flash\gamepad_flash.py {SelectedComArg()}backup");

    private async void UartFlashBtn_Click(object sender, RoutedEventArgs e)
    {
        if (MessageBox.Show(Loc.T("dlg_uart_confirm"), "UART", MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes)
            return;
        await RunUartCmdAsync(Loc.T("btn_uart_flash"), $@"tools\flash\gamepad_flash.py {SelectedComArg()}install-cfw");
    }

    // ---- Tab 2: Netloader & FTP
    private void DropZone_DragOver(object sender, DragEventArgs e)
    {
        if (e.Data.GetDataPresent(DataFormats.FileDrop))
        {
            var files = (string[])e.Data.GetData(DataFormats.FileDrop);
            e.Effects = files.Any(f => f.EndsWith(".wup", StringComparison.OrdinalIgnoreCase)) ? DragDropEffects.Copy : DragDropEffects.None;
        }
        else e.Effects = DragDropEffects.None;
        e.Handled = true;
    }

    private async void DropZone_Drop(object sender, DragEventArgs e)
    {
        if (!e.Data.GetDataPresent(DataFormats.FileDrop)) return;
        var files = (string[])e.Data.GetData(DataFormats.FileDrop);
        var wup = files.FirstOrDefault(f => f.EndsWith(".wup", StringComparison.OrdinalIgnoreCase));
        if (wup is not null) await SendWupAsync(wup);
    }

    private async void SendWupBtn_Click(object sender, RoutedEventArgs e)
    {
        var dlg = new OpenFileDialog
        {
            Filter = "GamePad Apps (*.wup)|*.wup|*.*|*.*",
            InitialDirectory = Directory.Exists(Path.Combine(_repoRoot, "libwup", "build", "apps")) ? Path.Combine(_repoRoot, "libwup", "build", "apps") : _workspaceRoot
        };
        if (dlg.ShowDialog() == true) await SendWupAsync(dlg.FileName);
    }

    private async Task SendWupAsync(string wupPath)
    {
        _taskCts = new CancellationTokenSource();
        SetBusy(true, $"Netloader: {Path.GetFileName(wupPath)}...");
        Log($"=== Netloader: {wupPath} ===");
        try
        {
            var ip = IpBox.Text.Trim();
            var args = $@"..\libwup\tools\wuplink.py ""{wupPath}""" + (string.IsNullOrWhiteSpace(ip) ? "" : $" --host {ip}");
            int r = await NetTools.RunProcessAsync("python", args, _menuDir, null, Log, _taskCts.Token);
            SetProgress(r == 0 ? "Netloader: OK" : "Netloader: error", r == 0 ? 100 : 0);
        }
        catch (Exception ex) { Log($"Netloader error: {ex.Message}"); }
        finally { SetBusy(false); }
    }

    private async Task LoadFtpDirAsync(string dir)
    {
        try
        {
            if (!_ftp.IsConnected && !await EnsureFtpConnectedAsync()) return;
            var entries = await _ftp.ListAsync(dir);
            _ftpCwd = dir;
            FtpPathBox.Text = dir;
            FtpList.ItemsSource = entries;
            FtpFooterTxt.Text = Loc.F("ftp_items_fmt", entries.Count, dir, _ftp.Host);
        }
        catch (Exception ex)
        {
            FtpFooterTxt.Text = $"FTP: {ex.Message}";
            Log($"FTP ({dir}): {ex.Message}");
        }
    }

    private async void FtpRefreshBtn_Click(object sender, RoutedEventArgs e) => await LoadFtpDirAsync(_ftpCwd);

    private async void FtpUpBtn_Click(object sender, RoutedEventArgs e)
    {
        if (_ftpCwd == "/") return;
        var parent = _ftpCwd.TrimEnd('/');
        int idx = parent.LastIndexOf('/');
        await LoadFtpDirAsync(idx <= 0 ? "/" : parent[..idx]);
    }

    private async void FtpList_DoubleClick(object sender, MouseButtonEventArgs e)
    {
        if (FtpList.SelectedItem is not FtpEntry entry || !entry.IsDirectory) return;
        var next = _ftpCwd == "/" ? $"/{entry.Name}" : $"{_ftpCwd.TrimEnd('/')}/{entry.Name}";
        await LoadFtpDirAsync(next);
    }

    private async void FtpUploadBtn_Click(object sender, RoutedEventArgs e)
    {
        if (!await EnsureFtpConnectedAsync()) return;
        var dlg = new OpenFileDialog
        {
            Multiselect = true,
            InitialDirectory = Directory.Exists(EffectiveRomsDir) ? EffectiveRomsDir : _workspaceRoot
        };
        if (dlg.ShowDialog() != true) return;
        foreach (var file in dlg.FileNames)
        {
            var remote = _ftpCwd == "/" ? $"/{Path.GetFileName(file)}" : $"{_ftpCwd.TrimEnd('/')}/{Path.GetFileName(file)}";
            FtpFooterTxt.Text = $"{Path.GetFileName(file)}...";
            try
            {
                await _ftp.UploadAsync(file, remote, new Progress<int>(p => FtpFooterTxt.Text = $"{Path.GetFileName(file)}... {p} %"));
                Log($"FTP upload: {remote}");
            }
            catch (Exception ex) { Log($"FTP upload error {file}: {ex.Message}"); }
        }
        await LoadFtpDirAsync(_ftpCwd);
    }

    private async void FtpDownloadBtn_Click(object sender, RoutedEventArgs e)
    {
        if (FtpList.SelectedItem is not FtpEntry entry || entry.IsDirectory) return;
        var dlg = new SaveFileDialog { FileName = entry.Name };
        if (dlg.ShowDialog() != true) return;
        var remote = _ftpCwd == "/" ? $"/{entry.Name}" : $"{_ftpCwd.TrimEnd('/')}/{entry.Name}";
        try
        {
            FtpFooterTxt.Text = $"{entry.Name}...";
            await _ftp.DownloadAsync(remote, dlg.FileName);
            FtpFooterTxt.Text = $"OK: {dlg.FileName}";
            Log($"FTP download: {remote} -> {dlg.FileName}");
        }
        catch (Exception ex) { Log($"FTP download error: {ex.Message}"); }
    }

    private string? PromptInput(string title, string prompt)
    {
        var win = new Window
        {
            Title = title, Width = 360, Height = 155, WindowStartupLocation = WindowStartupLocation.CenterOwner,
            Owner = this, ResizeMode = ResizeMode.NoResize, Background = (Brush)FindResource("BgCard"),
            Foreground = (Brush)FindResource("TextPrimary")
        };
        var sp = new StackPanel { Margin = new Thickness(16) };
        sp.Children.Add(new TextBlock { Text = prompt, Margin = new Thickness(0, 0, 0, 8) });
        var tb = new TextBox { Margin = new Thickness(0, 0, 0, 12) };
        sp.Children.Add(tb);
        var btns = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right };
        var ok = new Button { Content = Loc.T("dlg_create"), Style = (Style)FindResource("PrimaryBtn"), IsDefault = true, Margin = new Thickness(0, 0, 8, 0) };
        var cancel = new Button { Content = Loc.T("dlg_cancel"), Style = (Style)FindResource("ModernBtn"), IsCancel = true };
        ok.Click += (_, _) => { win.DialogResult = true; win.Close(); };
        btns.Children.Add(ok); btns.Children.Add(cancel);
        sp.Children.Add(btns);
        win.Content = sp;
        win.Loaded += (_, _) => tb.Focus();
        return win.ShowDialog() == true ? tb.Text.Trim() : null;
    }

    private async void FtpMkdirBtn_Click(object sender, RoutedEventArgs e)
    {
        if (!await EnsureFtpConnectedAsync()) return;
        var name = PromptInput(Loc.T("dlg_mkdir_title"), Loc.T("dlg_mkdir_prompt"));
        if (string.IsNullOrWhiteSpace(name)) return;
        var remote = _ftpCwd == "/" ? $"/{name}" : $"{_ftpCwd.TrimEnd('/')}/{name}";
        try { await _ftp.MakeDirAsync(remote); await LoadFtpDirAsync(_ftpCwd); }
        catch (Exception ex) { MessageBox.Show(ex.Message, "FTP"); }
    }

    private async void FtpDeleteBtn_Click(object sender, RoutedEventArgs e)
    {
        if (FtpList.SelectedItem is not FtpEntry entry) return;
        if (MessageBox.Show(Loc.F("dlg_del_confirm", entry.Name), "FTP", MessageBoxButton.YesNo, MessageBoxImage.Warning) != MessageBoxResult.Yes)
            return;
        var remote = _ftpCwd == "/" ? $"/{entry.Name}" : $"{_ftpCwd.TrimEnd('/')}/{entry.Name}";
        try { await _ftp.DeleteAsync(remote, entry.IsDirectory); await LoadFtpDirAsync(_ftpCwd); }
        catch (Exception ex) { MessageBox.Show(ex.Message, "FTP"); }
    }

    private async void FtpBackupSavesBtn_Click(object sender, RoutedEventArgs e)
    {
        if (!await EnsureFtpConnectedAsync()) return;
        var dstRoot = Path.Combine(EffectiveSavesDir, DateTime.Now.ToString("yyyyMMdd-HHmmss"));
        FtpFooterTxt.Text = "/save...";
        try
        {
            int count = await DownloadTreeAsync("/save", dstRoot);
            FtpFooterTxt.Text = $"{count} -> {dstRoot}";
            Log($"/save backup: {count} -> {dstRoot}");
        }
        catch (Exception ex) { FtpFooterTxt.Text = $"FTP /save: {ex.Message}"; Log($"/save: {ex.Message}"); }
    }

    private async Task<int> DownloadTreeAsync(string remoteDir, string localDir)
    {
        int count = 0;
        var items = await _ftp.ListAsync(remoteDir);
        foreach (var it in items)
        {
            var r = $"{remoteDir.TrimEnd('/')}/{it.Name}";
            var l = Path.Combine(localDir, it.Name);
            if (it.IsDirectory) count += await DownloadTreeAsync(r, l);
            else { await _ftp.DownloadAsync(r, l); count++; }
        }
        return count;
    }

    // ---- Tab 3: Backups & Shortcuts
    private void RefreshBackups()
    {
        var list = new List<BackupItem>();
        if (Directory.Exists(_backupsDir))
        {
            foreach (var d in Directory.GetDirectories(_backupsDir).OrderByDescending(x => x))
            {
                var fl = Path.Combine(d, "flash.bin");
                string sz = File.Exists(fl) ? $"{new FileInfo(fl).Length / 1048576.0:0.0} Mo" : "—";
                list.Add(new BackupItem(Path.GetFileName(d), sz, Directory.GetLastWriteTime(d).ToString("dd/MM/yyyy HH:mm"), d));
            }
        }
        BackupsList.ItemsSource = list;
    }

    private void RefreshBackupsBtn_Click(object sender, RoutedEventArgs e) => RefreshBackups();
    private void OpenBackupsBtn_Click(object sender, RoutedEventArgs e) => OpenFolder(_backupsDir);
    private void OpenAppWupBtn_Click(object sender, RoutedEventArgs e) => OpenFolder(EffectiveRomsDir);
    private void OpenRootBtn_Click(object sender, RoutedEventArgs e) => OpenFolder(_workspaceRoot);

    private static void OpenFolder(string path)
    {
        Directory.CreateDirectory(path);
        Process.Start(new ProcessStartInfo { FileName = path, UseShellExecute = true });
    }
}
