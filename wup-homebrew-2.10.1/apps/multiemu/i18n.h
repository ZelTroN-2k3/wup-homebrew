#pragma once
/* 5-language UI strings for WUP Multi-Emu Pro (ASCII clean for libwup Inter AA font) */
enum {
    LANG_FR = 0,
    LANG_EN = 1,
    LANG_IT = 2,
    LANG_ES = 3,
    LANG_DE = 4,
    LANG_COUNT = 5
};

typedef struct {
    const char *code;
    const char *name;
    const char *tab_all;
    const char *roms_found;
    const char *no_roms_title;
    const char *no_roms_line1;
    const char *no_roms_line2;
    const char *play_btn;
    const char *footer_hint;
    const char *installing_cores;
    const char *loading_game;
    const char *err_core_load;
    const char *err_rom_load;
    const char *pause_title;
    const char *pause_resume;
    const char *pause_save;
    const char *pause_load;
    const char *pause_aspect;
    const char *pause_fps;
    const char *pause_reset;
    const char *pause_library;
    const char *pause_quit;
    const char *aspect_pixel;
    const char *aspect_43;
    const char *aspect_full;
    const char *slot_free;
    const char *slot_used;
    const char *toast_saved;
    const char *toast_loaded;
    const char *toast_no_state;
    const char *settings_title;
    const char *settings_lang;
    const char *settings_rescan;
    const char *settings_close;
    const char *on_str;
    const char *off_str;
} lang_strings_t;

static const lang_strings_t I18N[LANG_COUNT] = {
    /* FR */ {
        "FR", "Francais", "Tous", "jeux",
        "Aucune ROM trouvee !",
        "Copiez vos jeux (.gb .gbc .nes .sms .gg .pce .zip)",
        "dans /roms/ ou /apps/retroarch/roms/ via WUP Manager.",
        "JOUER",
        "A: Lancer   L/R: Console   X: Langue   +: Reglages   HOME: Quitter",
        "Installation des 4 coeurs integres...",
        "Chargement du jeu...",
        "Erreur de chargement du coeur (.so)",
        "Impossible de charger cette ROM !",
        "PAUSE", "Reprendre la partie", "Sauvegarder", "Charger",
        "Affichage", "Compteur FPS", "Redemarrer le jeu",
        "Bibliotheque de jeux", "Quitter vers Homebrew Menu",
        "Pixel-Perfect", "4:3 Etire", "Plein ecran",
        "Libre", "Occupe",
        "Partie sauvegardee !", "Partie chargee !", "Emplacement vide !",
        "REGLAGES", "Langue", "Actualiser la liste des jeux", "Fermer",
        "OUI", "NON"
    },
    /* EN */ {
        "EN", "English", "All", "games",
        "No ROMs found!",
        "Copy your games (.gb .gbc .nes .sms .gg .pce .zip)",
        "into /roms/ or /apps/retroarch/roms/ via WUP Manager.",
        "PLAY",
        "A: Launch   L/R: Console   X: Language   +: Settings   HOME: Quit",
        "Installing 4 built-in cores...",
        "Loading game...",
        "Failed to load emulation core (.so)",
        "Failed to load this ROM!",
        "PAUSED", "Resume Game", "Save State", "Load State",
        "Display", "FPS Counter", "Restart Game",
        "Game Library", "Exit to Homebrew Menu",
        "Pixel-Perfect", "4:3 Fit", "Full Screen",
        "Empty", "Saved",
        "State saved!", "State loaded!", "Slot is empty!",
        "SETTINGS", "Language", "Rescan Game Library", "Close",
        "ON", "OFF"
    },
    /* IT */ {
        "IT", "Italiano", "Tutti", "giochi",
        "Nessuna ROM trovata!",
        "Copia i giochi (.gb .gbc .nes .sms .gg .pce .zip)",
        "in /roms/ o /apps/retroarch/roms/ con WUP Manager.",
        "GIOCA",
        "A: Avvia   L/R: Console   X: Lingua   +: Opzioni   HOME: Esci",
        "Installazione 4 core integrati...",
        "Caricamento gioco...",
        "Errore caricamento core (.so)",
        "Impossibile caricare la ROM!",
        "PAUSA", "Riprendi partita", "Salva stato", "Carica stato",
        "Schermo", "Contatore FPS", "Riavvia gioco",
        "Libreria giochi", "Torna al Homebrew Menu",
        "Pixel-Perfect", "4:3 Adatta", "Schermo intero",
        "Libero", "Salvato",
        "Stato salvato!", "Stato caricato!", "Slot vuoto!",
        "IMPOSTAZIONI", "Lingua", "Aggiorna lista giochi", "Chiudi",
        "SI", "NO"
    },
    /* ES */ {
        "ES", "Espanol", "Todos", "juegos",
        "No se encontraron ROMs!",
        "Copia tus juegos (.gb .gbc .nes .sms .gg .pce .zip)",
        "en /roms/ o /apps/retroarch/roms/ con WUP Manager.",
        "JUGAR",
        "A: Jugar   L/R: Consola   X: Idioma   +: Ajustes   HOME: Salir",
        "Instalando 4 nucleos integrados...",
        "Cargando juego...",
        "Error al cargar el nucleo (.so)",
        "No se pudo cargar esta ROM!",
        "PAUSA", "Continuar partida", "Guardar estado", "Cargar estado",
        "Pantalla", "Contador FPS", "Reiniciar juego",
        "Biblioteca de juegos", "Salir al Homebrew Menu",
        "Pixel-Perfect", "4:3 Ajustado", "Pantalla completa",
        "Libre", "Ocupado",
        "Estado guardado!", "Estado cargado!", "Ranura vacia!",
        "AJUSTES", "Idioma", "Actualizar biblioteca", "Cerrar",
        "SI", "NO"
    },
    /* DE */ {
        "DE", "Deutsch", "Alle", "Spiele",
        "Keine ROMs gefunden!",
        "Kopiere Spiele (.gb .gbc .nes .sms .gg .pce .zip)",
        "nach /roms/ oder /apps/retroarch/roms/ via WUP Manager.",
        "START",
        "A: Start   L/R: Konsole   X: Sprache   +: Optionen   HOME: Ende",
        "Installiere 4 integrierte Cores...",
        "Lade Spiel...",
        "Core (.so) konnte nicht geladen werden",
        "ROM konnte nicht geladen werden!",
        "PAUSE", "Spiel fortsetzen", "Spielstand sichern", "Spielstand laden",
        "Anzeige", "FPS-Anzeige", "Spiel neu starten",
        "Spielebibliothek", "Zurueck zum Homebrew Menu",
        "Pixel-Perfect", "4:3 Vollhoehe", "Vollbild",
        "Frei", "Belegt",
        "Gespeichert!", "Geladen!", "Slot ist leer!",
        "EINSTELLUNGEN", "Sprache", "Spieleliste aktualisieren", "Schliessen",
        "AN", "AUS"
    }
};
