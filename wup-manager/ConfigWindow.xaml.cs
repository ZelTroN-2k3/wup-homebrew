using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Shapes;
using Microsoft.Win32;
using WupManager.Services;

namespace WupManager;

public partial class ConfigWindow : Window
{
    private static readonly int[] Intervals = [3, 5, 10];
    private static readonly int[] Chunks = [512, 1024, 4096];

    private readonly MainWindow _main;
    private readonly List<Border> _accentDots = [];
    private bool _loading = true;

    public ConfigWindow(MainWindow main)
    {
        InitializeComponent();
        Owner = main;
        _main = main;

        BuildAccentDots();
        SyncFromMain();
        ApplyLocalizedText();
        _loading = false;
    }

    private void BuildAccentDots()
    {
        AccentPanel.Children.Clear();
        _accentDots.Clear();
        for (int i = 0; i < MainWindow.AccentColors.Length; i++)
        {
            int idx = i;
            var ring = new Border
            {
                Width = 28, Height = 28, CornerRadius = new CornerRadius(14),
                BorderThickness = new Thickness(2.5), BorderBrush = Brushes.Transparent,
                Margin = new Thickness(0, 0, 6, 0), Padding = new Thickness(2), Cursor = Cursors.Hand,
                Child = new Ellipse { Fill = new SolidColorBrush(MainWindow.AccentColors[i]) }
            };
            ring.MouseLeftButtonUp += (_, _) =>
            {
                _main.SetAccent(idx);
                HighlightSelections();
            };
            AccentPanel.Children.Add(ring);
            _accentDots.Add(ring);
        }
    }

    private void SyncFromMain()
    {
        _loading = true;
        AutoConnectChk.IsChecked = _main.Settings.AutoConnect;
        AutoRebuildCfgChk.IsChecked = _main.Settings.AutoRebuild;
        FtpPassCfgBox.Password = _main.Settings.SavedFtpPassword;
        RomsDirBox.Text = _main.EffectiveRomsDir;
        SavesDirBox.Text = _main.EffectiveSavesDir;

        IntervalBox.ItemsSource = Intervals.Select(s => $"{s} s").ToList();
        int iIdx = Array.IndexOf(Intervals, _main.Settings.ProbeIntervalSec);
        IntervalBox.SelectedIndex = iIdx >= 0 ? iIdx : 0;

        RefreshChunkItems();
        HighlightSelections();
        _loading = false;
    }

    private void RefreshChunkItems()
    {
        int prev = Array.IndexOf(Chunks, _main.Settings.WifiReadChunk);
        ChunkBox.ItemsSource = new[]
        {
            Loc.T("cfg_chunk_512"),
            Loc.T("cfg_chunk_1024"),
            Loc.T("cfg_chunk_4096")
        };
        ChunkBox.SelectedIndex = prev >= 0 ? prev : 0;
    }

    private void ApplyLocalizedText()
    {
        Title = Loc.T("cfg_title");
        SecLangTxt.Text = Loc.T("cfg_sec_lang");
        SecThemeTxt.Text = Loc.T("cfg_sec_theme");
        DarkBtn.Content = Loc.T("theme_dark");
        LightBtn.Content = Loc.T("theme_light");
        AccentLbl.Text = Loc.T("cfg_accent_lbl");
        SecConnTxt.Text = Loc.T("cfg_sec_conn");
        AutoConnectChk.Content = Loc.T("cfg_autoconnect");
        FtpPassCfgLbl.Text = Loc.T("cfg_ftp_pass");
        IntervalLbl.Text = Loc.T("cfg_interval");
        ChunkLbl.Text = Loc.T("cfg_chunk");
        SecPathsTxt.Text = Loc.T("cfg_sec_paths");
        AutoRebuildCfgChk.Content = Loc.T("chk_autorebuild");
        RomsDirLbl.Text = Loc.T("cfg_roms_dir");
        SavesDirLbl.Text = Loc.T("cfg_saves_dir");
        BrowseRomsBtn.Content = Loc.T("btn_browse");
        BrowseSavesBtn.Content = Loc.T("btn_browse");
        ResetBtn.Content = Loc.T("cfg_reset");
        CloseBtn.Content = Loc.T("btn_close");

        bool was = _loading; _loading = true;
        RefreshChunkItems();
        _loading = was;
        HighlightSelections();
    }

    private void HighlightSelections()
    {
        var accent = (Brush)FindResource("AccentBlue");
        Button[] flags = [FlagFrBtn, FlagEnBtn, FlagItBtn, FlagCnBtn, FlagRuBtn];
        foreach (var b in flags)
        {
            bool on = b.Tag as string == Loc.Current;
            b.BorderBrush = on ? accent : Brushes.Transparent;
            b.Opacity = on ? 1.0 : 0.65;
        }
        DarkBtn.Style = (Style)FindResource(!_main.Settings.LightTheme ? "PrimaryBtn" : "ModernBtn");
        LightBtn.Style = (Style)FindResource(_main.Settings.LightTheme ? "PrimaryBtn" : "ModernBtn");

        for (int i = 0; i < _accentDots.Count; i++)
            _accentDots[i].BorderBrush = i == _main.Settings.AccentIndex ? (Brush)FindResource("TextPrimary") : Brushes.Transparent;
        AccentNameTxt.Text = Loc.AccentName(_main.Settings.AccentIndex);
    }

    private void FlagBtn_Click(object sender, RoutedEventArgs e)
    {
        if (sender is Button b && b.Tag is string code)
        {
            _main.SetLanguage(code);
            ApplyLocalizedText();
        }
    }

    private void DarkBtn_Click(object sender, RoutedEventArgs e) { _main.SetLightTheme(false); HighlightSelections(); }
    private void LightBtn_Click(object sender, RoutedEventArgs e) { _main.SetLightTheme(true); HighlightSelections(); }

    private void SettingChanged(object sender, RoutedEventArgs e)
    {
        if (_loading) return;
        _main.UpdateGeneralSettings(AutoConnectChk.IsChecked == true, AutoRebuildCfgChk.IsChecked == true);
    }

    private void FtpPassCfgBox_PasswordChanged(object sender, RoutedEventArgs e)
    {
        if (_loading) return;
        _main.SetSavedFtpPassword(FtpPassCfgBox.Password);
    }

    private void IntervalBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || IntervalBox.SelectedIndex < 0) return;
        _main.SetProbeInterval(Intervals[IntervalBox.SelectedIndex]);
    }

    private void ChunkBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || ChunkBox.SelectedIndex < 0) return;
        _main.SetWifiReadChunk(Chunks[ChunkBox.SelectedIndex]);
    }

    private void BrowseRomsBtn_Click(object sender, RoutedEventArgs e)
    {
        var dlg = new OpenFolderDialog { InitialDirectory = _main.EffectiveRomsDir };
        if (dlg.ShowDialog(this) == true)
        {
            _main.SetCustomFolders(dlg.FolderName, null);
            RomsDirBox.Text = _main.EffectiveRomsDir;
        }
    }

    private void BrowseSavesBtn_Click(object sender, RoutedEventArgs e)
    {
        var dlg = new OpenFolderDialog { InitialDirectory = _main.EffectiveSavesDir };
        if (dlg.ShowDialog(this) == true)
        {
            _main.SetCustomFolders(null, dlg.FolderName);
            SavesDirBox.Text = _main.EffectiveSavesDir;
        }
    }

    private void ResetBtn_Click(object sender, RoutedEventArgs e)
    {
        if (MessageBox.Show(this, Loc.T("cfg_reset_confirm"), Loc.T("btn_config"), MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes)
            return;
        _main.ResetAllSettings();
        SyncFromMain();
        ApplyLocalizedText();
    }

    private void CloseBtn_Click(object sender, RoutedEventArgs e) => Close();
}
