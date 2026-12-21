using System.IO;
using System.Text.Json;

namespace WupStreamDeck;

public class DeckButton
{
    public string Label { get; set; } = "Macro";
    public string Sub { get; set; } = "";
    public byte R { get; set; } = 14;
    public byte G { get; set; } = 165;
    public byte B { get; set; } = 233;
    public byte Icon { get; set; } = 13;
    public string ActionType { get; set; } = "Hotkey"; // Hotkey | Media | Program | Url | Text | System
    public string Payload { get; set; } = "";
}

public class DeckPage
{
    public string Name { get; set; } = "Page";
    public List<DeckButton> Buttons { get; set; } = new();
}

public class DeckProfile
{
    public List<DeckPage> Pages { get; set; } = new();

    public static readonly string[] IconNames =
    {
        "0 - Play / Pause", "1 - Suivant", "2 - Precedent", "3 - Volume +", "4 - Volume -",
        "5 - Muet Audio", "6 - Micro", "7 - Enregistrer", "8 - OBS / Stream", "9 - Web / Globe",
        "10 - Terminal / Code", "11 - Dossier", "12 - Parametres", "13 - Eclair / Macro", "14 - Verrouiller",
        "15 - Power / Fermer", "16 - Ecran / Scene", "17 - Ciseaux / Couper", "18 - Serveur / Laragon", "19 - Etoile / Favori"
    };

    public static readonly string[] ActionTypes = { "Hotkey", "Media", "Program", "Url", "Text", "System" };

    public static string ProfilePath
    {
        get
        {
            string dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "WupStreamDeck");
            Directory.CreateDirectory(dir);
            return Path.Combine(dir, "profile.json");
        }
    }

    public static DeckProfile LoadOrCreateDefault()
    {
        try
        {
            if (File.Exists(ProfilePath))
            {
                var p = JsonSerializer.Deserialize<DeckProfile>(File.ReadAllText(ProfilePath));
                if (p != null && p.Pages.Count == 4 && p.Pages.TrueForAll(pg => pg.Buttons.Count == 15))
                    return p;
            }
        }
        catch { }
        var def = CreateDefault();
        def.Save();
        return def;
    }

    public void Save()
    {
        try
        {
            var opts = new JsonSerializerOptions { WriteIndented = true };
            File.WriteAllText(ProfilePath, JsonSerializer.Serialize(this, opts));
        }
        catch { }
    }

    private static DeckButton Btn(string label, string sub, byte r, byte g, byte b, byte icon, string type, string payload)
        => new() { Label = label, Sub = sub, R = r, G = g, B = b, Icon = icon, ActionType = type, Payload = payload };

    public static DeckProfile CreateDefault()
    {
        return new DeckProfile
        {
            Pages = new List<DeckPage>
            {
                new()
                {
                    Name = "Media & Audio",
                    Buttons = new List<DeckButton>
                    {
                        Btn("Play / Pause",  "Media",       16, 185, 129, 0,  "Media",   "PLAY_PAUSE"),
                        Btn("Piste Prec.",   "Precedent",   14, 165, 233, 2,  "Media",   "PREV"),
                        Btn("Piste Suiv.",   "Suivant",     14, 165, 233, 1,  "Media",   "NEXT"),
                        Btn("Volume -",      "Audio -",    245, 158,  11, 4,  "Media",   "VOL_DN"),
                        Btn("Volume +",      "Audio +",    245, 158,  11, 3,  "Media",   "VOL_UP"),
                        Btn("Muet Audio",    "Mute PC",    239,  68,  68, 5,  "Media",   "MUTE"),
                        Btn("Spotify",       "Musique",     34, 197,  94, 19, "Url",     "https://open.spotify.com"),
                        Btn("Capture Ecran", "Win+Maj+S",  139,  92, 246, 16, "Hotkey",  "Win+Shift+S"),
                        Btn("Calculatrice",  "calc.exe",    59, 130, 246, 12, "Program", "calc.exe"),
                        Btn("Explorateur",   "Win+E",      245, 158,  11, 11, "Program", "explorer.exe"),
                        Btn("Couper",        "Ctrl+X",     236,  72, 153, 17, "Hotkey",  "Ctrl+X"),
                        Btn("Copier",        "Ctrl+C",      20, 184, 166, 13, "Hotkey",  "Ctrl+C"),
                        Btn("Coller",        "Ctrl+V",      20, 184, 166, 13, "Hotkey",  "Ctrl+V"),
                        Btn("Annuler",       "Ctrl+Z",     148, 163, 184, 2,  "Hotkey",  "Ctrl+Z"),
                        Btn("Refaire",       "Ctrl+Y",     148, 163, 184, 1,  "Hotkey",  "Ctrl+Y"),
                    }
                },
                new()
                {
                    Name = "OBS & Montage",
                    Buttons = new List<DeckButton>
                    {
                        Btn("Live Stream",   "Ctrl+Alt+F1", 239,  68,  68, 8,  "Hotkey", "Ctrl+Alt+F1"),
                        Btn("Enregistrer",   "Ctrl+Alt+F2", 244,  63,  94, 7,  "Hotkey", "Ctrl+Alt+F2"),
                        Btn("Pause Rec",     "Ctrl+Alt+F3", 245, 158,  11, 0,  "Hotkey", "Ctrl+Alt+F3"),
                        Btn("Muet Micro",    "Ctrl+Alt+M",  239,  68,  68, 6,  "Hotkey", "Ctrl+Alt+M"),
                        Btn("Replay Buf.",   "Ctrl+Alt+R",  168,  85, 247, 19, "Hotkey", "Ctrl+Alt+R"),
                        Btn("Scene 1",       "Webcam",       14, 165, 233, 16, "Hotkey", "Ctrl+Alt+1"),
                        Btn("Scene 2",       "Ecran PC",     59, 130, 246, 16, "Hotkey", "Ctrl+Alt+2"),
                        Btn("Scene 3",       "Jeu / Capture",16, 185, 129, 8,  "Hotkey", "Ctrl+Alt+3"),
                        Btn("Scene 4",       "Pause BRB",   245, 158,  11, 16, "Hotkey", "Ctrl+Alt+4"),
                        Btn("Transition",    "Ctrl+Alt+T",  139,  92, 246, 13, "Hotkey", "Ctrl+Alt+T"),
                        Btn("Couper Clip",   "Ctrl+K",      236,  72, 153, 17, "Hotkey", "Ctrl+K"),
                        Btn("Marqueur",      "Touche M",     20, 184, 166, 19, "Hotkey", "M"),
                        Btn("Exporter",      "Ctrl+M",       16, 185, 129, 13, "Hotkey", "Ctrl+M"),
                        Btn("Zoom Timeline", "Ctrl++",       59, 130, 246, 3,  "Hotkey", "Ctrl+Plus"),
                        Btn("Dezoom",        "Ctrl+-",       59, 130, 246, 4,  "Hotkey", "Ctrl+Minus"),
                    }
                },
                new()
                {
                    Name = "Dev & Laragon",
                    Buttons = new List<DeckButton>
                    {
                        Btn("Laragon",       "Serveur Web",  14, 165, 233, 18, "Program", @"C:\laragon\laragon.exe"),
                        Btn("Localhost",     "http://local", 16, 185, 129, 9,  "Url",     "http://localhost"),
                        Btn("phpMyAdmin",    "Base MySQL",  245, 158,  11, 18, "Url",     "http://localhost/phpmyadmin"),
                        Btn("Terminal",      "PowerShell",  139,  92, 246, 10, "Program", "powershell.exe"),
                        Btn("VS Code",       "Editeur",      59, 130, 246, 10, "Program", "code"),
                        Btn("GitHub Repo",   "wup-homebrew", 99, 102, 241, 9,  "Url",     "https://github.com/ZelTroN-2k3/wup-homebrew"),
                        Btn("Site WUP",      "freelance",    20, 184, 166, 9,  "Url",     "https://freelance-addons.net/wup/"),
                        Btn("Gestion Tache", "Ctrl+Maj+Esc",239,  68,  68, 12, "Hotkey",  "Ctrl+Shift+Esc"),
                        Btn("Bloc-notes",    "notepad.exe", 148, 163, 184, 11, "Program", "notepad.exe"),
                        Btn("Dossier WUP",   "D:\\www",     245, 158,  11, 11, "Program", @"D:\www\wup-homebrew"),
                        Btn("Enregistrer",   "Ctrl+S",       16, 185, 129, 13, "Hotkey",  "Ctrl+S"),
                        Btn("Tout Sauv.",    "Ctrl+Maj+S",   16, 185, 129, 13, "Hotkey",  "Ctrl+Shift+S"),
                        Btn("Commenter",     "Ctrl+/",      168,  85, 247, 10, "Hotkey",  "Ctrl+/"),
                        Btn("Formater",      "Alt+Maj+F",    14, 165, 233, 19, "Hotkey",  "Alt+Shift+F"),
                        Btn("Build Projet",  "Ctrl+Maj+B",  236,  72, 153, 13, "Hotkey",  "Ctrl+Shift+B"),
                    }
                },
                new()
                {
                    Name = "Windows & Apps",
                    Buttons = new List<DeckButton>
                    {
                        Btn("Navigateur",    "Web",          14, 165, 233, 9,  "Url",    "https://www.google.com"),
                        Btn("Bureau",        "Win+D",        59, 130, 246, 16, "Hotkey", "Win+D"),
                        Btn("Fenetre Suiv.", "Alt+Tab",     139,  92, 246, 1,  "Hotkey", "Alt+Tab"),
                        Btn("Fermer App",    "Alt+F4",      239,  68,  68, 15, "Hotkey", "Alt+F4"),
                        Btn("Plein Ecran",   "F11",          16, 185, 129, 16, "Hotkey", "F11"),
                        Btn("Emojis",        "Win+.",       245, 158,  11, 19, "Hotkey", "Win+."),
                        Btn("Presse-Papier", "Win+V",        20, 184, 166, 11, "Hotkey", "Win+V"),
                        Btn("Parametres",    "Win+I",        99, 102, 241, 12, "Hotkey", "Win+I"),
                        Btn("Recherche",     "Win+S",        14, 165, 233, 13, "Hotkey", "Win+S"),
                        Btn("Verrouiller",   "Win+L",       239,  68,  68, 14, "System", "LOCK"),
                        Btn("Ecran Gauche",  "Win+Gauche",   59, 130, 246, 2,  "Hotkey", "Win+Left"),
                        Btn("Ecran Droite",  "Win+Droite",   59, 130, 246, 1,  "Hotkey", "Win+Right"),
                        Btn("Maximiser",     "Win+Haut",     16, 185, 129, 3,  "Hotkey", "Win+Up"),
                        Btn("Minimiser",     "Win+Bas",     245, 158,  11, 4,  "Hotkey", "Win+Down"),
                        Btn("Console Web",   "WUP Menu",    168,  85, 247, 18, "Url",    "https://freelance-addons.net/wup/apps.html"),
                    }
                }
            }
        };
    }
}
