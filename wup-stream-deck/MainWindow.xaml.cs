using System.Drawing;
using System.Net;
using System.Net.Sockets;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using WpfBrush = System.Windows.Media.Brush;
using WpfColor = System.Windows.Media.Color;

namespace WupStreamDeck;

public partial class MainWindow : Window
{
    private DeckProfile _profile;
    private DeckServer _server;
    private int _curPage = 0;
    private int _selBtn = 0;
    private byte _editR = 14, _editG = 165, _editB = 233;
    private System.Windows.Forms.NotifyIcon? _tray;
    private bool _realExit = false;

    private static readonly (byte R, byte G, byte B)[] Palette =
    {
        (14, 165, 233), (59, 130, 246), (99, 102, 241), (168, 85, 247), (236, 72, 153),
        (239, 68, 68),  (245, 158, 11), (16, 185, 129), (20, 184, 166), (148, 163, 184)
    };

    public MainWindow()
    {
        InitializeComponent();

        CmbActionType.ItemsSource = DeckProfile.ActionTypes;
        CmbIcon.ItemsSource = DeckProfile.IconNames;

        BuildColorSwatches();

        _profile = DeckProfile.LoadOrCreateDefault();
        _server = new DeckServer(_profile);
        _server.ConnectionChanged += OnConnectionChanged;
        _server.LogMessage += AddLog;
        _server.ButtonTriggered += OnButtonTriggered;

        TxtLocalIp.Text = $"IP PC : {GetLocalIp()}  •  Port UDP {DeckServer.Port}";
        SetupTray();

        RenderPageTabs();
        RenderDeckGrid();
        LoadEditorForSelection();
        AddLog("Serveur UDP 28825 demarre — lancez WUP Stream Deck Pro sur votre Wii U GamePad.");
    }

    private void SetupTray()
    {
        try
        {
            _tray = new System.Windows.Forms.NotifyIcon
            {
                Text = "WUP Stream Deck Pro (UDP 28825)",
                Icon = System.Drawing.Icon.ExtractAssociatedIcon(Environment.ProcessPath ?? ""),
                Visible = false
            };
            _tray.DoubleClick += (_, _) => RestoreFromTray();
            var menu = new System.Windows.Forms.ContextMenuStrip();
            menu.Items.Add("Ouvrir WUP Stream Deck Pro", null, (_, _) => RestoreFromTray());
            menu.Items.Add("Quitter", null, (_, _) => { _realExit = true; Close(); });
            _tray.ContextMenuStrip = menu;
        }
        catch { }
    }

    private void RestoreFromTray()
    {
        Dispatcher.Invoke(() =>
        {
            Show();
            WindowState = WindowState.Normal;
            Activate();
            if (_tray != null) _tray.Visible = false;
        });
    }

    private static string GetLocalIp()
    {
        try
        {
            using var s = new Socket(AddressFamily.InterNetwork, SocketType.Dgram, 0);
            s.Connect("8.8.8.8", 65530);
            if (s.LocalEndPoint is IPEndPoint ep) return ep.Address.ToString();
        }
        catch { }
        return "127.0.0.1";
    }

    private void BuildColorSwatches()
    {
        ColorSwatches.Children.Clear();
        foreach (var (r, g, b) in Palette)
        {
            var btn = new System.Windows.Controls.Button
            {
                Width = 28,
                Height = 28,
                Margin = new Thickness(0, 0, 6, 6),
                Background = new SolidColorBrush(WpfColor.FromRgb(r, g, b)),
                BorderBrush = System.Windows.Media.Brushes.White,
                BorderThickness = new Thickness(1),
                Cursor = System.Windows.Input.Cursors.Hand,
                ToolTip = $"#{r:X2}{g:X2}{b:X2}"
            };
            btn.Click += (_, _) =>
            {
                _editR = r; _editG = g; _editB = b;
                ApplyEditAndSync(saveNow: false);
            };
            ColorSwatches.Children.Add(btn);
        }
    }

    private void RenderPageTabs()
    {
        PageTabsPanel.Children.Clear();
        for (int i = 0; i < _profile.Pages.Count; i++)
        {
            int idx = i;
            bool act = idx == _curPage;
            var b = new System.Windows.Controls.Button
            {
                Content = $"{idx + 1}. {_profile.Pages[idx].Name}",
                Style = (Style)FindResource(act ? "PrimaryBtn" : "ModernBtn"),
                Margin = new Thickness(0, 0, 6, 0),
                Padding = new Thickness(10, 5, 10, 5)
            };
            b.Click += (_, _) =>
            {
                _curPage = idx;
                _selBtn = 0;
                RenderPageTabs();
                RenderDeckGrid();
                LoadEditorForSelection();
            };
            PageTabsPanel.Children.Add(b);
        }
        TxtPageName.Text = _profile.Pages[_curPage].Name;
    }

    private void RenderDeckGrid()
    {
        DeckGrid.Children.Clear();
        var pg = _profile.Pages[_curPage];
        for (int i = 0; i < pg.Buttons.Count; i++)
        {
            int idx = i;
            var bt = pg.Buttons[idx];
            bool sel = idx == _selBtn;
            var col = WpfColor.FromRgb(bt.R, bt.G, bt.B);
            var tint = WpfColor.FromRgb((byte)(18 + bt.R / 7), (byte)(24 + bt.G / 7), (byte)(38 + bt.B / 7));

            var card = new Border
            {
                Margin = new Thickness(5),
                CornerRadius = new CornerRadius(12),
                Background = new SolidColorBrush(tint),
                BorderBrush = new SolidColorBrush(sel ? Colors.White : col),
                BorderThickness = new Thickness(sel ? 2.5 : 1.5),
                Cursor = System.Windows.Input.Cursors.Hand,
                Padding = new Thickness(8)
            };

            var sp = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            sp.Children.Add(new Border
            {
                Width = 38, Height = 4, CornerRadius = new CornerRadius(2),
                Background = new SolidColorBrush(col),
                HorizontalAlignment = System.Windows.HorizontalAlignment.Center,
                Margin = new Thickness(0, 0, 0, 8)
            });
            sp.Children.Add(new TextBlock
            {
                Text = bt.Label,
                FontWeight = FontWeights.Bold,
                FontSize = 13,
                Foreground = System.Windows.Media.Brushes.White,
                TextAlignment = TextAlignment.Center,
                TextTrimming = TextTrimming.CharacterEllipsis
            });
            sp.Children.Add(new TextBlock
            {
                Text = bt.Sub,
                FontSize = 11,
                Foreground = new SolidColorBrush(WpfColor.FromRgb(164, 180, 204)),
                TextAlignment = TextAlignment.Center,
                TextTrimming = TextTrimming.CharacterEllipsis,
                Margin = new Thickness(0, 3, 0, 0)
            });
            sp.Children.Add(new TextBlock
            {
                Text = bt.ActionType,
                FontSize = 9.5,
                Foreground = new SolidColorBrush(col),
                TextAlignment = TextAlignment.Center,
                Margin = new Thickness(0, 5, 0, 0)
            });

            card.Child = sp;
            card.MouseLeftButtonDown += (_, e) =>
            {
                _selBtn = idx;
                RenderDeckGrid();
                LoadEditorForSelection();
                if (e.ClickCount == 2) BtnTestKey_Click(this, new RoutedEventArgs());
            };
            DeckGrid.Children.Add(card);
        }
    }

    private void LoadEditorForSelection()
    {
        var bt = _profile.Pages[_curPage].Buttons[_selBtn];
        EditorHeader.Text = $"Éditeur — Page {_curPage + 1} • Touche #{_selBtn + 1}";
        TxtLabel.Text = bt.Label;
        TxtSub.Text = bt.Sub;
        CmbActionType.SelectedItem = DeckProfile.ActionTypes.Contains(bt.ActionType) ? bt.ActionType : "Hotkey";
        CmbIcon.SelectedIndex = Math.Clamp((int)bt.Icon, 0, DeckProfile.IconNames.Length - 1);
        TxtPayload.Text = bt.Payload;
        _editR = bt.R; _editG = bt.G; _editB = bt.B;
    }

    private void ApplyEditAndSync(bool saveNow)
    {
        var bt = _profile.Pages[_curPage].Buttons[_selBtn];
        bt.Label = string.IsNullOrWhiteSpace(TxtLabel.Text) ? "Macro" : TxtLabel.Text.Trim();
        bt.Sub = TxtSub.Text.Trim();
        bt.ActionType = CmbActionType.SelectedItem?.ToString() ?? "Hotkey";
        bt.Icon = (byte)Math.Clamp(CmbIcon.SelectedIndex, 0, DeckProfile.IconNames.Length - 1);
        bt.Payload = TxtPayload.Text.Trim();
        bt.R = _editR; bt.G = _editG; bt.B = _editB;

        if (saveNow)
        {
            _profile.Save();
            _server.PushAllPages();
            AddLog($"Touche P{_curPage + 1} #{_selBtn + 1} ({bt.Label}) enregistree & synchronisee.");
        }
        RenderDeckGrid();
    }

    private void BtnSaveKey_Click(object sender, RoutedEventArgs e) => ApplyEditAndSync(saveNow: true);

    private void BtnTestKey_Click(object sender, RoutedEventArgs e)
    {
        ApplyEditAndSync(saveNow: true);
        var bt = _profile.Pages[_curPage].Buttons[_selBtn];
        var (ok, msg) = ActionEngine.Execute(bt);
        AddLog($"[Test PC] {bt.Label} -> {(ok ? "OK" : "ERR")}: {msg}");
    }

    private void TxtPageName_LostFocus(object sender, RoutedEventArgs e)
    {
        string nm = TxtPageName.Text.Trim();
        if (!string.IsNullOrEmpty(nm))
        {
            _profile.Pages[_curPage].Name = nm;
            _profile.Save();
            _server.PushAllPages();
            RenderPageTabs();
        }
    }

    private void BtnSync_Click(object sender, RoutedEventArgs e)
    {
        _profile.Save();
        _server.PushAllPages();
        AddLog(_server.ConnectedPadIp != null
            ? $"Synchronisation forcee vers {_server.ConnectedPadIp}."
            : "Aucun GamePad connecte pour l'instant (lancez l'app sur le GamePad).");
    }

    private void BtnReset_Click(object sender, RoutedEventArgs e)
    {
        if (System.Windows.MessageBox.Show("Reinitialiser les 60 touches aux valeurs par defaut ?",
            "WUP Stream Deck Pro", MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes)
            return;
        _profile = DeckProfile.CreateDefault();
        _profile.Save();
        _server.Profile = _profile;
        _server.PushAllPages();
        RenderPageTabs();
        RenderDeckGrid();
        LoadEditorForSelection();
        AddLog("Profil par defaut restaure et synchronise.");
    }

    private void BtnTray_Click(object sender, RoutedEventArgs e)
    {
        if (_tray != null)
        {
            _tray.Visible = true;
            Hide();
        }
    }

    private void OnConnectionChanged(string ip, bool connected)
    {
        Dispatcher.Invoke(() =>
        {
            if (connected)
            {
                StatusText.Text = $"GamePad connecté : {ip}";
                StatusText.Foreground = (WpfBrush)FindResource("AccentGreen");
                StatusBadge.BorderBrush = (WpfBrush)FindResource("AccentGreen");
                StatusBadge.Background = new SolidColorBrush(WpfColor.FromRgb(12, 42, 32));
            }
            else
            {
                StatusText.Text = "En attente du GamePad (UDP 28825)...";
                StatusText.Foreground = (WpfBrush)FindResource("AccentAmber");
                StatusBadge.BorderBrush = (WpfBrush)FindResource("AccentAmber");
                StatusBadge.Background = new SolidColorBrush(WpfColor.FromRgb(42, 32, 16));
            }
        });
    }

    private void OnButtonTriggered(int page, int btnIdx)
    {
        Dispatcher.Invoke(() =>
        {
            if (page == _curPage)
            {
                _selBtn = btnIdx;
                RenderDeckGrid();
                LoadEditorForSelection();
            }
        });
    }

    private void AddLog(string msg)
    {
        Dispatcher.Invoke(() =>
        {
            LogList.Items.Insert(0, $"[{DateTime.Now:HH:mm:ss}] {msg}");
            while (LogList.Items.Count > 80) LogList.Items.RemoveAt(LogList.Items.Count - 1);
        });
    }

    private void Window_Closing(object sender, System.ComponentModel.CancelEventArgs e)
    {
        if (!_realExit && _tray != null && _tray.Visible)
        {
            e.Cancel = true;
            Hide();
            return;
        }
        _server.Dispose();
        _tray?.Dispose();
    }
}
