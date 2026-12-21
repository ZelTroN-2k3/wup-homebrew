using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace WupPcStream;

public class StreamSettings
{
    public string Ip { get; set; } = "";
    public int Quality { get; set; } = 1;
    public int Profile { get; set; } = 0;
    public bool Touch { get; set; } = true;
    public bool Audio { get; set; } = true;
    public bool Aspect { get; set; } = true;
    public bool Cursor { get; set; } = true;
    public bool Preview { get; set; } = true;
    public bool DarkTheme { get; set; } = true;
    public string AccentHex { get; set; } = "#0096C8";
    public bool AutoStart { get; set; } = false;
}

public record KeyMapRow(string Key, string Action);

public partial class MainWindow : Window
{
    private readonly DispatcherTimer _uiTimer = new() { Interval = TimeSpan.FromMilliseconds(50) };
    private readonly byte[] _previewBytes = new byte[NativeStream.FrameW * NativeStream.FrameH * 4];
    private WriteableBitmap? _previewBmp;
    private StreamSettings _cfg = new();
    private bool _loading = true;
    private bool _wasRunning = false;
    private bool _wasConnected = false;
    private string _lastStatus = "";
    private int _previewTick = 0;

    private static readonly KeyMapRow[][] ProfileMaps =
    [
        [
            new("Croix / Stick Gauche", "Flèches ↑ ↓ ← →"),
            new("Stick Droit",          "Déplacement fluide de la souris"),
            new("Écran Tactile",        "Curseur absolu + Clic gauche / Glisser"),
            new("A / B",                "Espace  /  Entrée"),
            new("X / Y",                "Shift  /  Échap"),
            new("L / R",                "Ctrl  /  E"),
            new("ZL / ZR",              "Clic Droit  /  Clic Gauche"),
            new("+ / −",                "Entrée  /  Échap  (HOME = Menu Stream)"),
        ],
        [
            new("Croix / Stick Gauche", "Z / Q / S / D  (AZERTY)"),
            new("Stick Droit",          "Visée / Caméra Souris"),
            new("Écran Tactile",        "Curseur absolu + Clic gauche / Glisser"),
            new("A / B",                "Espace  /  Shift"),
            new("X / Y",                "E  /  R"),
            new("L / R",                "Ctrl  /  Tab"),
            new("ZL / ZR",              "Clic Droit  /  Clic Gauche"),
            new("+ / −",                "Entrée  /  Échap  (HOME = Menu Stream)"),
        ],
        [
            new("Croix / Stick Gauche", "W / A / S / D  (QWERTY)"),
            new("Stick Droit",          "Visée / Caméra Souris"),
            new("Écran Tactile",        "Curseur absolu + Clic gauche / Glisser"),
            new("A / B",                "Espace  /  Shift"),
            new("X / Y",                "E  /  R"),
            new("L / R",                "Ctrl  /  Tab"),
            new("ZL / ZR",              "Clic Droit  /  Clic Gauche"),
            new("+ / −",                "Entrée  /  Échap  (HOME = Menu Stream)"),
        ],
        [
            new("Croix / Stick Gauche", "Défilement Flèches ↑ ↓ ← →"),
            new("Stick Droit",          "Curseur Souris"),
            new("Écran Tactile",        "Clic gauche & glisser direct"),
            new("A / B",                "Clic Gauche  /  Retour (Backspace)"),
            new("X / Y",                "Espace  /  F5 (Actualiser page)"),
            new("L / R",                "Page Précédente  /  Page Suivante"),
            new("ZL / ZR",              "Clic Droit  /  Clic Gauche"),
            new("+ / −",                "Entrée  /  Échap  (HOME = Menu Stream)"),
        ],
        [
            new("Sticks L & R",         "Sticks analogiques Xbox 360 16-bit (Zone morte 6%)"),
            new("Croix directionnelle", "D-Pad Xbox 360 (↑ ↓ ← →)"),
            new("B / A  (position Xbox)","Xbox A (Bas)  /  Xbox B (Droite)"),
            new("Y / X  (position Xbox)","Xbox X (Gauche)  /  Xbox Y (Haut)"),
            new("L / R  &  ZL / ZR",    "LB / RB  &  Gâchettes LT / RT (0–255)"),
            new("L3 / R3",              "Clic Stick Gauche (LS)  /  Stick Droit (RS)"),
            new("+ / − / TV",           "Start  /  Back  /  Bouton Xbox Guide (Steam)"),
            new("Retour de force",      "Vibration XInput → Moteur GamePad Wii U en direct !"),
        ],
        [
            new("Sticks L & R",         "Sticks analogiques Xbox 360 16-bit (Zone morte 6%)"),
            new("Croix directionnelle", "D-Pad Xbox 360 (↑ ↓ ← →)"),
            new("A / B  (direct)",      "Xbox A  /  Xbox B (lettres identiques)"),
            new("X / Y  (direct)",      "Xbox X  /  Xbox Y (lettres identiques)"),
            new("L / R  &  ZL / ZR",    "LB / RB  &  Gâchettes LT / RT (0–255)"),
            new("L3 / R3",              "Clic Stick Gauche (LS)  /  Stick Droit (RS)"),
            new("+ / − / TV",           "Start  /  Back  /  Bouton Xbox Guide (Steam)"),
            new("Retour de force",      "Vibration XInput → Moteur GamePad Wii U en direct !"),
        ]
    ];

    private static readonly string[] ProfileTitles =
    [
        "Jeu Web : Flèches + Espace / Entrée / Shift / Échap",
        "Jeu Web : ZQSD + Souris (AZERTY)",
        "Jeu Web : WASD + Souris (QWERTY)",
        "Bureau / Navigation Web (Tactile & Souris)",
        "Manette Xbox 360 (ViGEm / XInput — Disposition Xbox B→A, A→B)",
        "Manette Xbox 360 (ViGEm / XInput — Disposition Nintendo A→A, B→B)"
    ];

    public MainWindow()
    {
        InitializeComponent();
        LoadSettings();
        App.ApplyTheme(_cfg.DarkTheme, _cfg.AccentHex);
        ThemeBtn.Content = _cfg.DarkTheme ? "☀️ Clair" : "🌙 Sombre";
        _uiTimer.Tick += UiTimer_Tick;
    }

    private string SettingsPath => Path.Combine(AppContext.BaseDirectory, "wup_pc_stream.json");

    private void LoadSettings()
    {
        try
        {
            if (File.Exists(SettingsPath))
            {
                var loaded = JsonSerializer.Deserialize<StreamSettings>(File.ReadAllText(SettingsPath));
                if (loaded != null) _cfg = loaded;
            }
        }
        catch { }
    }

    private void SaveSettings()
    {
        if (_loading) return;
        try
        {
            File.WriteAllText(SettingsPath, JsonSerializer.Serialize(_cfg, new JsonSerializerOptions { WriteIndented = true }));
        }
        catch { }
    }

    private void Log(string line)
    {
        var ts = DateTime.Now.ToString("HH:mm:ss");
        LogBox.AppendText($"[{ts}] {line}\r\n");
        LogBox.ScrollToEnd();
    }

    private void Window_Loaded(object sender, RoutedEventArgs e)
    {
        _loading = true;
        IpBox.Text = _cfg.Ip;
        QualityCmb.SelectedIndex = Math.Clamp(_cfg.Quality, 0, 2);
        ProfileCmb.SelectedIndex = Math.Clamp(_cfg.Profile, 0, 5);
        TouchChk.IsChecked = _cfg.Touch;
        AudioChk.IsChecked = _cfg.Audio;
        AspectChk.IsChecked = _cfg.Aspect;
        CursorChk.IsChecked = _cfg.Cursor;
        PreviewChk.IsChecked = _cfg.Preview;
        AutoStartChk.IsChecked = _cfg.AutoStart;

        RefreshSources();
        UpdateMappingTable();
        PushOptionsToCore();

        _previewBmp = new WriteableBitmap(NativeStream.FrameW, NativeStream.FrameH, 96, 96, PixelFormats.Bgr32, null);
        PreviewImg.Source = _previewBmp;
        _loading = false;

        Log("WUP PC Stream Pro v2.1 prêt (DXGI GPU + x264 AVX2 + WASAPI + Manette Xbox 360 ViGEm).");
        Log("Sur le GamePad : appuyez sur [-] dans le Homebrew Menu pour ouvrir Stream.");
        if (NativeStream.wup_core_refresh_vigem() != 0)
            Log("Pilote ViGEmBus détecté : les profils Manette Xbox 360 (Steam / XInput) sont prêts !");
        else
            Log("Info : installez ViGEmBus (bouton dans l'onglet Stream) pour activer le mode Manette Xbox 360.");

        _uiTimer.Start();
        if (_cfg.AutoStart) StartStreaming();
    }

    private void Window_Closing(object? sender, System.ComponentModel.CancelEventArgs e)
    {
        _uiTimer.Stop();
        _cfg.Ip = IpBox.Text.Trim();
        SaveSettings();
        try { NativeStream.wup_core_stop(); } catch { }
    }

    private void RefreshSources()
    {
        var myHwnd = new WindowInteropHelper(this).Handle;
        var prevHwnd = (SourceCmb.SelectedItem as NativeStream.WindowEntry)?.Hwnd ?? IntPtr.Zero;
        var wins = NativeStream.EnumerateWindows(myHwnd);
        SourceCmb.ItemsSource = wins;
        int idx = wins.FindIndex(w => w.Hwnd == prevHwnd);
        SourceCmb.SelectedIndex = idx >= 0 ? idx : 0;
        ApplyTargetSource();
    }

    private void ApplyTargetSource()
    {
        var item = SourceCmb.SelectedItem as NativeStream.WindowEntry;
        NativeStream.wup_core_set_target(item?.Hwnd ?? IntPtr.Zero);
    }

    private void PushOptionsToCore()
    {
        NativeStream.wup_core_set_profile(_cfg.Profile);
        NativeStream.wup_core_set_options(
            _cfg.Touch ? 1 : 0,
            _cfg.Audio ? 1 : 0,
            _cfg.Aspect ? 1 : 0,
            _cfg.Cursor ? 1 : 0);
    }

    private void UpdateMappingTable()
    {
        int p = Math.Clamp(_cfg.Profile, 0, ProfileMaps.Length - 1);
        MapProfileTitleTxt.Text = ProfileTitles[p];
        MappingList.ItemsSource = ProfileMaps[p];
    }

    private void StartStreaming()
    {
        _cfg.Ip = IpBox.Text.Trim();
        SaveSettings();
        PushOptionsToCore();
        ApplyTargetSource();

        string? ip = string.IsNullOrWhiteSpace(_cfg.Ip) ? null : _cfg.Ip;
        Log(ip == null
            ? $"Démarrage du stream (Auto-détection Wi-Fi, qualité #{_cfg.Quality + 1})..."
            : $"Connexion au GamePad ({ip}, qualité #{_cfg.Quality + 1})...");

        NativeStream.wup_core_start(ip, _cfg.Quality);
        UpdateRunButtons(true);
    }

    private void StopStreaming()
    {
        Log("Arrêt du stream demandé...");
        NativeStream.wup_core_stop();
        UpdateRunButtons(false);
    }

    private void UpdateRunButtons(bool running)
    {
        StartBtn.Visibility = running ? Visibility.Collapsed : Visibility.Visible;
        StopBtn.Visibility  = running ? Visibility.Visible : Visibility.Collapsed;
        IpBox.IsEnabled = !running;
        QualityCmb.IsEnabled = !running;
        RumbleBtn.IsEnabled = running;
        BacklightSlider.IsEnabled = running;
    }

    private void UiTimer_Tick(object? sender, EventArgs e)
    {
        NativeStream.wup_core_get_status(out var st);

        bool running = st.Running != 0;
        bool conn = st.Connected != 0;

        if (running != _wasRunning)
        {
            _wasRunning = running;
            UpdateRunButtons(running);
        }
        if (conn != _wasConnected)
        {
            _wasConnected = conn;
            Log(conn
                ? $"GamePad connecté ! Mode capture : {(st.UseDxgi != 0 ? "DXGI GPU (D3D11)" : "GDI rapide")}."
                : "GamePad déconnecté.");
        }

        if (!string.IsNullOrEmpty(st.Status) && st.Status != _lastStatus)
        {
            _lastStatus = st.Status;
            StatusBannerTxt.Text = st.Status;
        }

        /* Header status pills */
        if (conn)
        {
            ConnDot.Fill = (Brush)FindResource("AccentGreen");
            ConnTxt.Text = "GamePad : Connecté";
            FpsDot.Fill = st.Fps >= 50f ? (Brush)FindResource("AccentGreen")
                        : st.Fps >= 30f ? (Brush)FindResource("AccentOrange")
                        : (Brush)FindResource("AccentRed");
            FpsTxt.Text = $"{st.Fps:0.0} FPS";
            CaptureModeTxt.Text = st.UseDxgi != 0 ? "DXGI GPU • 60 FPS" : "GDI Rapide";
            BattTxt.Text = st.Battery >= 0 ? $"🔋 {st.Battery}%{(st.Charging != 0 ? "+" : "")}" : "🔋 --";
        }
        else if (running)
        {
            ConnDot.Fill = (Brush)FindResource("AccentOrange");
            ConnTxt.Text = "GamePad : Recherche...";
            FpsDot.Fill = (Brush)FindResource("AccentOrange");
            FpsTxt.Text = "...";
            CaptureModeTxt.Text = "Connexion en cours";
            BattTxt.Text = "🔋 --";
        }
        else
        {
            ConnDot.Fill = new SolidColorBrush(Color.FromRgb(119, 126, 140));
            ConnTxt.Text = "GamePad : Hors ligne";
            FpsDot.Fill = new SolidColorBrush(Color.FromRgb(119, 126, 140));
            FpsTxt.Text = "0.0 FPS";
            CaptureModeTxt.Text = "En attente";
            BattTxt.Text = "🔋 --";
        }

        /* ViGEmBus / Xbox 360 live status */
        bool vigemInst = st.VigemInstalled != 0;
        bool vigemAct  = st.VigemActive != 0;
        bool wantXbox  = _cfg.Profile >= 4;
        if (vigemAct)
        {
            string slotStr = st.VigemSlot >= 0 ? $"Joueur #{st.VigemSlot + 1}" : "Active";
            string rmbStr  = st.VigemRumble >= 24 ? " • 📳 Vibration" : "";
            XboxDot.Fill = (Brush)FindResource("AccentGreen");
            XboxPillTxt.Text = $"Xbox 360 : {slotStr}{rmbStr}";
            VigemStatusTxt.Text = $"🟢 Manette Xbox 360 active ({slotStr})";
            VigemStatusTxt.Foreground = (Brush)FindResource("AccentGreen");
            VigemSubTxt.Text = st.VigemRumble >= 24
                ? "Vibration XInput active → moteur GamePad Wii U !"
                : "Reconnue nativement par Steam, Game Pass & tous les jeux XInput.";
            VigemInstallBtn.Visibility = Visibility.Collapsed;
        }
        else if (vigemInst)
        {
            XboxDot.Fill = wantXbox ? (Brush)FindResource("AccentOrange") : new SolidColorBrush(Color.FromRgb(119, 126, 140));
            XboxPillTxt.Text = wantXbox ? "Xbox 360 : Prête" : "ViGEmBus : OK";
            VigemStatusTxt.Text = "🟢 Pilote ViGEmBus détecté";
            VigemStatusTxt.Foreground = (Brush)FindResource("AccentGreen");
            VigemSubTxt.Text = wantXbox
                ? "La manette Xbox 360 virtuelle se branchera automatiquement au démarrage du stream."
                : "Sélectionnez un profil « Manette Xbox 360 » ci-dessus pour Steam & jeux PC.";
            VigemInstallBtn.Visibility = Visibility.Collapsed;
        }
        else
        {
            XboxDot.Fill = wantXbox ? (Brush)FindResource("AccentRed") : (Brush)FindResource("AccentOrange");
            XboxPillTxt.Text = "ViGEmBus : Absent";
            VigemStatusTxt.Text = "🟠 Pilote ViGEmBus requis (Mode Xbox 360)";
            VigemStatusTxt.Foreground = (Brush)FindResource("AccentOrange");
            VigemSubTxt.Text = "Installation unique (officiel Nefarius) pour émuler une vraie manette Xbox 360.";
            VigemInstallBtn.Visibility = Visibility.Visible;
        }

        /* Live Preview (~15 FPS: every 2nd UI tick when connected & checked) */
        if (conn && _cfg.Preview && _previewBmp != null)
        {
            if ((++_previewTick & 1) == 0 && NativeStream.wup_core_copy_preview(_previewBytes, _previewBytes.Length) != 0)
            {
                _previewBmp.WritePixels(
                    new Int32Rect(0, 0, NativeStream.FrameW, NativeStream.FrameH),
                    _previewBytes, NativeStream.FrameW * 4, 0);
                PreviewPlaceholder.Visibility = Visibility.Collapsed;
                PreviewImg.Visibility = Visibility.Visible;
            }
        }
        else
        {
            PreviewImg.Visibility = Visibility.Collapsed;
            PreviewPlaceholder.Visibility = Visibility.Visible;
        }

        /* Live GamePad Input Visualizer */
        var onBg  = (Brush)FindResource("AccentBlue");
        var offBg = (Brush)FindResource("BgBadge");
        void SetPad(Border bd, uint mask) => bd.Background = ((st.Buttons & mask) != 0) ? onBg : offBg;

        SetPad(PadA, NativeStream.BTN_A);
        SetPad(PadB, NativeStream.BTN_B);
        SetPad(PadX, NativeStream.BTN_X);
        SetPad(PadY, NativeStream.BTN_Y);
        SetPad(PadUp, NativeStream.BTN_UP);
        SetPad(PadDown, NativeStream.BTN_DOWN);
        SetPad(PadLeft, NativeStream.BTN_LEFT);
        SetPad(PadRight, NativeStream.BTN_RIGHT);
        SetPad(PadL, NativeStream.BTN_L);
        SetPad(PadR, NativeStream.BTN_R);
        SetPad(PadZL, NativeStream.BTN_ZL);
        SetPad(PadZR, NativeStream.BTN_ZR);
        SetPad(PadPlus, NativeStream.BTN_PLUS);
        SetPad(PadMinus, NativeStream.BTN_MINUS);
        SetPad(PadTV, NativeStream.BTN_TV);
        SetPad(PadL3, NativeStream.BTN_L3);
        SetPad(PadR3, NativeStream.BTN_R3);

        StickLTxt.Text = $"Stick Gauche : X={st.Lx,5}   Y={st.Ly,5}";
        StickRTxt.Text = $"Stick Droit  : X={st.Rx,5}   Y={st.Ry,5}";
        TouchStateTxt.Text = st.Touched != 0
            ? $"Tactile      : ACTIF ({st.Tx}, {st.Ty})"
            : "Tactile      : Relâché";
    }

    /* Event Handlers */
    private void StartBtn_Click(object sender, RoutedEventArgs e) => StartStreaming();
    private void StopBtn_Click(object sender, RoutedEventArgs e) => StopStreaming();
    private void RefreshSrcBtn_Click(object sender, RoutedEventArgs e) { RefreshSources(); Log("Liste des fenêtres actualisée."); }
    private void RumbleBtn_Click(object sender, RoutedEventArgs e) => NativeStream.wup_core_rumble(260);

    private void SourceCmb_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading) return;
        ApplyTargetSource();
        if (SourceCmb.SelectedItem is NativeStream.WindowEntry we)
            Log($"Source active : {we.Title}");
    }

    private void QualityCmb_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || QualityCmb.SelectedIndex < 0) return;
        _cfg.Quality = QualityCmb.SelectedIndex;
        SaveSettings();
    }

    private void ProfileCmb_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || ProfileCmb.SelectedIndex < 0) return;
        _cfg.Profile = ProfileCmb.SelectedIndex;
        PushOptionsToCore();
        UpdateMappingTable();
        SaveSettings();
        Log($"Profil contrôles : {ProfileTitles[_cfg.Profile]}");
    }

    private void Opt_Changed(object sender, RoutedEventArgs e)
    {
        if (_loading) return;
        _cfg.Touch  = TouchChk.IsChecked == true;
        _cfg.Audio  = AudioChk.IsChecked == true;
        _cfg.Aspect = AspectChk.IsChecked == true;
        _cfg.Cursor = CursorChk.IsChecked == true;
        PushOptionsToCore();
        SaveSettings();
    }

    private void PreviewChk_Changed(object sender, RoutedEventArgs e)
    {
        if (_loading) return;
        _cfg.Preview = PreviewChk.IsChecked == true;
        SaveSettings();
    }

    private void BacklightSlider_ValueChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
    {
        if (BacklightValTxt == null) return;
        int lvl = (int)Math.Round(BacklightSlider.Value);
        BacklightValTxt.Text = $"{lvl}/6";
        if (!_loading && _wasConnected) NativeStream.wup_core_backlight(lvl);
    }

    private void ThemeBtn_Click(object sender, RoutedEventArgs e)
    {
        _cfg.DarkTheme = !_cfg.DarkTheme;
        App.ApplyTheme(_cfg.DarkTheme, _cfg.AccentHex);
        ThemeBtn.Content = _cfg.DarkTheme ? "☀️ Clair" : "🌙 Sombre";
        SaveSettings();
    }

    private void DarkThemeBtn_Click(object sender, RoutedEventArgs e)
    {
        _cfg.DarkTheme = true;
        App.ApplyTheme(true, _cfg.AccentHex);
        ThemeBtn.Content = "☀️ Clair";
        SaveSettings();
    }

    private void LightThemeBtn_Click(object sender, RoutedEventArgs e)
    {
        _cfg.DarkTheme = false;
        App.ApplyTheme(false, _cfg.AccentHex);
        ThemeBtn.Content = "🌙 Sombre";
        SaveSettings();
    }

    private void AccentBtn_Click(object sender, RoutedEventArgs e)
    {
        if (sender is Button b && b.Tag is string hex)
        {
            _cfg.AccentHex = hex;
            App.ApplyTheme(_cfg.DarkTheme, hex);
            SaveSettings();
        }
    }

    private void AutoStartChk_Changed(object sender, RoutedEventArgs e)
    {
        if (_loading) return;
        _cfg.AutoStart = AutoStartChk.IsChecked == true;
        SaveSettings();
    }

    private void VigemRefreshBtn_Click(object sender, RoutedEventArgs e)
    {
        int ok = NativeStream.wup_core_refresh_vigem();
        Log(ok != 0
            ? "Pilote ViGEmBus détecté ! Le mode Manette Xbox 360 (Steam / XInput) est opérationnel."
            : "Pilote ViGEmBus toujours non détecté. Si vous venez de l'installer, attendez 3 secondes et recliquez sur ↻.");
    }

    private void VigemInstallBtn_Click(object sender, RoutedEventArgs e)
    {
        var res = MessageBox.Show(
            "Le pilote gratuit et open-source ViGEmBus (Nefarius) permet à Windows et Steam de reconnaître votre Wii U GamePad comme une véritable manette Xbox 360.\n\n" +
            "• Oui : lancer l'installation automatique via Windows (winget install Nefarius.ViGEmBus)\n" +
            "• Non : ouvrir la page officielle de téléchargement ViGEmBus (.exe) dans votre navigateur",
            "Installer le pilote ViGEmBus (Xbox 360)",
            MessageBoxButton.YesNoCancel,
            MessageBoxImage.Question);

        if (res == MessageBoxResult.Yes)
        {
            try
            {
                Log("Lancement de winget install Nefarius.ViGEmBus...");
                Process.Start(new ProcessStartInfo("cmd.exe",
                    "/k winget install --id Nefarius.ViGEmBus --accept-package-agreements --accept-source-agreements && echo. && echo Installation terminee ! Vous pouvez fermer cette fenetre et cliquer sur [↻] dans WUP PC Stream.")
                {
                    UseShellExecute = true
                });
            }
            catch (Exception ex)
            {
                Log($"Erreur winget ({ex.Message}) — ouverture de la page officielle...");
                Process.Start(new ProcessStartInfo("https://github.com/nefarius/ViGEmBus/releases/latest") { UseShellExecute = true });
            }
        }
        else if (res == MessageBoxResult.No)
        {
            Process.Start(new ProcessStartInfo("https://github.com/nefarius/ViGEmBus/releases/latest") { UseShellExecute = true });
            Log("Page officielle ViGEmBus ouverte. Une fois installé, cliquez sur [↻].");
        }
    }

    private void HelpBtn_Click(object sender, RoutedEventArgs e)
    {
        MessageBox.Show(
            "WUP PC Stream Pro v2.1 — Guide rapide\n\n" +
            "1. Sur le Wii U GamePad, ouvrez le Homebrew Menu et appuyez sur [-] pour lancer Stream (« Prêt à connecter »).\n" +
            "2. Sur le PC, choisissez votre source (Écran complet ou fenêtre de jeu / navigateur).\n" +
            "3. Choisissez un profil Clavier/Souris OU un profil Manette Xbox 360 (ViGEm / Steam / XInput avec sticks analogiques + gâchettes + vibration !).\n" +
            "4. Vous pouvez changer de fenêtre, de profil ou de thème en direct pendant le stream !\n" +
            "5. Appuyez sur HOME sur le GamePad pour mettre en pause ou déconnecter proprement.",
            "Aide — WUP PC Stream Pro v2.1",
            MessageBoxButton.OK,
            MessageBoxImage.Information);
    }
}
