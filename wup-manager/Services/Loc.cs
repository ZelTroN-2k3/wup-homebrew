namespace WupManager.Services;

public static class Loc
{
    public static readonly string[] Languages = ["FR", "EN", "IT", "CN", "RU"];
    public static readonly Dictionary<string, string> LanguageLabels = new()
    {
        ["FR"] = "🇫🇷 FR",
        ["EN"] = "🇬🇧 EN",
        ["IT"] = "🇮🇹 IT",
        ["CN"] = "🇨🇳 中文",
        ["RU"] = "🇷🇺 RU"
    };

    public static string Current { get; set; } = "FR";

    public static string T(string key)
    {
        if (Table.TryGetValue(key, out var map))
        {
            if (map.TryGetValue(Current, out var val)) return val;
            if (map.TryGetValue("EN", out var fb)) return fb;
        }
        return key;
    }

    public static string F(string key, params object[] args) => string.Format(T(key), args);

    public static string AccentName(int idx) => T($"accent_{idx}");

    private static readonly Dictionary<string, Dictionary<string, string>> Table = new()
    {
        ["win_title"] = new() {
            ["FR"] = "WUP Manager — Wii U GamePad",
            ["EN"] = "WUP Manager — Wii U GamePad",
            ["IT"] = "WUP Manager — Wii U GamePad",
            ["CN"] = "WUP Manager — Wii U GamePad 管理器",
            ["RU"] = "WUP Manager — Wii U GamePad"
        },
        ["subtitle"] = new() {
            ["FR"] = "Wii U GamePad • wup-homebrew",
            ["EN"] = "Wii U GamePad • wup-homebrew",
            ["IT"] = "Wii U GamePad • wup-homebrew",
            ["CN"] = "Wii U GamePad • wup-homebrew 助手",
            ["RU"] = "Wii U GamePad • wup-homebrew"
        },
        ["ip_label"] = new() {
            ["FR"] = "IP :", ["EN"] = "IP:", ["IT"] = "IP:", ["CN"] = "IP：", ["RU"] = "IP:"
        },
        ["btn_detect"] = new() {
            ["FR"] = "Détecter", ["EN"] = "Detect", ["IT"] = "Rileva", ["CN"] = "自动扫描", ["RU"] = "Найти"
        },
        ["tip_detect"] = new() {
            ["FR"] = "Rechercher le GamePad sur votre réseau Wi-Fi",
            ["EN"] = "Search for the GamePad on your Wi-Fi network",
            ["IT"] = "Cerca il GamePad sulla rete Wi-Fi",
            ["CN"] = "在本地 Wi-Fi 网络中自动搜索 GamePad",
            ["RU"] = "Найти GamePad в локальной сети Wi-Fi"
        },
        ["btn_connect"] = new() {
            ["FR"] = "Connecter", ["EN"] = "Connect", ["IT"] = "Connetti", ["CN"] = "连接", ["RU"] = "Подключить"
        },
        ["btn_disconnect"] = new() {
            ["FR"] = "Déconnecter", ["EN"] = "Disconnect", ["IT"] = "Disconnetti", ["CN"] = "断开", ["RU"] = "Отключить"
        },
        ["tip_connect"] = new() {
            ["FR"] = "Maintient un lien actif avec le GamePad (affiche l'icône PC dans la barre du haut)",
            ["EN"] = "Keeps an active link with the GamePad (shows the PC icon in the top bar)",
            ["IT"] = "Mantiene il collegamento attivo col GamePad (mostra l'icona PC nella barra in alto)",
            ["CN"] = "保持与 GamePad 的活动连接（顶部状态栏显示 PC 图标）",
            ["RU"] = "Поддерживает активную связь с GamePad (показывает значок ПК в верхней панели)"
        },
        ["theme_dark"] = new() {
            ["FR"] = "🌙 Sombre", ["EN"] = "🌙 Dark", ["IT"] = "🌙 Scuro", ["CN"] = "🌙 深色", ["RU"] = "🌙 Тёмная"
        },
        ["theme_light"] = new() {
            ["FR"] = "☀ Clair", ["EN"] = "☀ Light", ["IT"] = "☀ Chiaro", ["CN"] = "☀ 浅色", ["RU"] = "☀ Светлая"
        },
        ["tip_theme"] = new() {
            ["FR"] = "Basculer entre le thème sombre et clair",
            ["EN"] = "Switch between dark and light theme",
            ["IT"] = "Passa dal tema scuro a quello chiaro",
            ["CN"] = "切换深色 / 浅色主题",
            ["RU"] = "Переключить тёмную и светлую тему"
        },
        ["tip_accent"] = new() {
            ["FR"] = "Couleur d'accent de l'interface",
            ["EN"] = "Interface accent color",
            ["IT"] = "Colore di accento dell'interfaccia",
            ["CN"] = "界面强调色",
            ["RU"] = "Акцентный цвет интерфейса"
        },
        ["accent_0"] = new() { ["FR"] = "Bleu Wii U", ["EN"] = "Wii U Blue", ["IT"] = "Blu Wii U", ["CN"] = "Wii U 蓝", ["RU"] = "Синий Wii U" },
        ["accent_1"] = new() { ["FR"] = "Bleu", ["EN"] = "Blue", ["IT"] = "Blu", ["CN"] = "蓝色", ["RU"] = "Синий" },
        ["accent_2"] = new() { ["FR"] = "Rouge", ["EN"] = "Red", ["IT"] = "Rosso", ["CN"] = "红色", ["RU"] = "Красный" },
        ["accent_3"] = new() { ["FR"] = "Vert", ["EN"] = "Green", ["IT"] = "Verde", ["CN"] = "绿色", ["RU"] = "Зелёный" },
        ["accent_4"] = new() { ["FR"] = "Violet", ["EN"] = "Purple", ["IT"] = "Viola", ["CN"] = "紫色", ["RU"] = "Фиолетовый" },
        ["accent_5"] = new() { ["FR"] = "Orange", ["EN"] = "Orange", ["IT"] = "Arancione", ["CN"] = "橙色", ["RU"] = "Оранжевый" },

        ["st_connected"] = new() { ["FR"] = "GamePad : Connecté", ["EN"] = "GamePad: Connected", ["IT"] = "GamePad: Connesso", ["CN"] = "GamePad：已连接", ["RU"] = "GamePad: Подключён" },
        ["st_online"] = new() { ["FR"] = "GamePad : En ligne", ["EN"] = "GamePad: Online", ["IT"] = "GamePad: Online", ["CN"] = "GamePad：在线", ["RU"] = "GamePad: В сети" },
        ["st_offline"] = new() { ["FR"] = "GamePad : Hors ligne", ["EN"] = "GamePad: Offline", ["IT"] = "GamePad: Offline", ["CN"] = "GamePad：离线", ["RU"] = "GamePad: Не в сети" },
        ["st_upd_open"] = new() { ["FR"] = "Port MàJ : Prêt", ["EN"] = "Update Port: Ready", ["IT"] = "Porta Agg.: Pronta", ["CN"] = "更新端口：就绪", ["RU"] = "Порт обн.: Готов" },
        ["st_upd_closed"] = new() { ["FR"] = "Port MàJ : Fermé", ["EN"] = "Update Port: Closed", ["IT"] = "Porta Agg.: Chiusa", ["CN"] = "更新端口：关闭", ["RU"] = "Порт обн.: Закрыт" },

        ["tab_fw"] = new() { ["FR"] = "⚡ Firmware & Mise à jour", ["EN"] = "⚡ Firmware & Update", ["IT"] = "⚡ Firmware & Aggiornamento", ["CN"] = "⚡ 固件与更新", ["RU"] = "⚡ Прошивка и обновление" },
        ["tab_apps"] = new() { ["FR"] = "📦 Applications & Fichiers (Netloader / FTP)", ["EN"] = "📦 Apps & Files (Netloader / FTP)", ["IT"] = "📦 App & File (Netloader / FTP)", ["CN"] = "📦 应用与文件 (Netloader / FTP)", ["RU"] = "📦 Приложения и файлы (Netloader / FTP)" },
        ["tab_backups"] = new() { ["FR"] = "🛡 Sauvegardes & Raccourcis", ["EN"] = "🛡 Backups & Shortcuts", ["IT"] = "🛡 Backup & Scorciatoie", ["CN"] = "🛡 备份与快捷方式", ["RU"] = "🛡 Резервные копии и справка" },

        ["fw_title"] = new() {
            ["FR"] = "Mise à jour du GamePad par Wi-Fi",
            ["EN"] = "Wi-Fi GamePad Firmware Update",
            ["IT"] = "Aggiornamento GamePad via Wi-Fi",
            ["CN"] = "通过 Wi-Fi 更新 GamePad 固件",
            ["RU"] = "Обновление GamePad по Wi-Fi"
        },
        ["fw_desc"] = new() {
            ["FR"] = "Sur le GamePad : Réglages › Système › Recevoir une mise à jour PC (ou Mode développeur), puis cliquez ci-dessous.",
            ["EN"] = "On GamePad: Settings › System › Receive PC Update (or Developer Mode), then click below.",
            ["IT"] = "Sul GamePad: Impostazioni › Sistema › Ricevi aggiornamento PC (o Modalità sviluppatore), poi clicca qui sotto.",
            ["CN"] = "在 GamePad 上打开：设置 › 系统 › 接收电脑更新（或开发者模式），然后点击下方按钮。",
            ["RU"] = "На GamePad: Настройки › Система › Принять обновление с ПК (или Режим разработчика), затем нажмите ниже."
        },
        ["chk_autorebuild"] = new() {
            ["FR"] = "Recompiler avant de flasher",
            ["EN"] = "Rebuild before flashing",
            ["IT"] = "Ricompila prima di flashare",
            ["CN"] = "刷入前自动重新编译",
            ["RU"] = "Пересобрать перед прошивкой"
        },
        ["btn_flash_wifi"] = new() {
            ["FR"] = "🚀 Flasher le GamePad (Wi-Fi)",
            ["EN"] = "🚀 Flash GamePad (Wi-Fi)",
            ["IT"] = "🚀 Flasha GamePad (Wi-Fi)",
            ["CN"] = "🚀 Wi-Fi 刷入固件",
            ["RU"] = "🚀 Прошить GamePad (Wi-Fi)"
        },
        ["btn_rebuild"] = new() {
            ["FR"] = "🔨 Recompiler le Menu",
            ["EN"] = "🔨 Rebuild Menu",
            ["IT"] = "🔨 Ricompila Menu",
            ["CN"] = "🔨 重新编译菜单",
            ["RU"] = "🔨 Пересобрать меню"
        },
        ["btn_emu"] = new() {
            ["FR"] = "🎮 Lancer l'émulateur",
            ["EN"] = "🎮 Launch Emulator",
            ["IT"] = "🎮 Avvia Emulatore",
            ["CN"] = "🎮 启动模拟器",
            ["RU"] = "🎮 Запустить эмулятор"
        },
        ["btn_demo"] = new() {
            ["FR"] = "✨ Démo écran MàJ",
            ["EN"] = "✨ Update UI Demo",
            ["IT"] = "✨ Demo schermata Agg.",
            ["CN"] = "✨ 演示更新界面",
            ["RU"] = "✨ Демо экрана обн."
        },
        ["tip_demo"] = new() {
            ["FR"] = "Affiche la nouvelle interface sur le GamePad sans rien écrire en flash",
            ["EN"] = "Shows the update interface on the GamePad without writing to flash",
            ["IT"] = "Mostra l'interfaccia di aggiornamento sul GamePad senza scrivere sulla flash",
            ["CN"] = "在 GamePad 上预览更新界面（不写入闪存）",
            ["RU"] = "Показывает экран обновления на GamePad без записи во флеш"
        },
        ["btn_cancel"] = new() { ["FR"] = "✖ Annuler", ["EN"] = "✖ Cancel", ["IT"] = "✖ Annulla", ["CN"] = "✖ 取消", ["RU"] = "✖ Отмена" },
        ["phase_ready"] = new() { ["FR"] = "Prêt.", ["EN"] = "Ready.", ["IT"] = "Pronto.", ["CN"] = "就绪。", ["RU"] = "Готово." },

        ["uart_title"] = new() { ["FR"] = "Câble UART (mode secours / dump)", ["EN"] = "UART Cable (recovery / dump)", ["IT"] = "Cavo UART (ripristino / dump)", ["CN"] = "UART 串口线（救砖 / 备份）", ["RU"] = "Кабель UART (восстановление / дамп)" },
        ["uart_desc"] = new() { ["FR"] = "Allumer le GamePad avec Pad 2 relié à GND", ["EN"] = "Power on GamePad with Pad 2 tied to GND", ["IT"] = "Accendi il GamePad con Pad 2 collegato a GND", ["CN"] = "将 Pad 2 接地 (GND) 后按电源键开机", ["RU"] = "Включите GamePad, замкнув Pad 2 на GND" },
        ["btn_uart_info"] = new() { ["FR"] = "Info Flash", ["EN"] = "Flash Info", ["IT"] = "Info Flash", ["CN"] = "闪存信息", ["RU"] = "Инфо флеш" },
        ["btn_uart_backup"] = new() { ["FR"] = "Sauvegarder (32 Mo)", ["EN"] = "Backup (32 MB)", ["IT"] = "Backup (32 MB)", ["CN"] = "备份闪存 (32 MB)", ["RU"] = "Бэкап (32 МБ)" },
        ["btn_uart_flash"] = new() { ["FR"] = "Flasher CFW (UART)", ["EN"] = "Flash CFW (UART)", ["IT"] = "Flasha CFW (UART)", ["CN"] = "UART 刷入 CFW", ["RU"] = "Прошить CFW (UART)" },

        ["log_title"] = new() { ["FR"] = "Journal des opérations", ["EN"] = "Operation Log", ["IT"] = "Registro operazioni", ["CN"] = "操作日志", ["RU"] = "Журнал операций" },
        ["btn_clear"] = new() { ["FR"] = "Effacer", ["EN"] = "Clear", ["IT"] = "Pulisci", ["CN"] = "清空", ["RU"] = "Очистить" },

        ["nl_title"] = new() { ["FR"] = "Envoi rapide d'application (.wup) via Netloader", ["EN"] = "Quick App Send (.wup) via Netloader", ["IT"] = "Invio rapido app (.wup) via Netloader", ["CN"] = "通过 Netloader 快速发送应用 (.wup)", ["RU"] = "Быстрая отправка приложений (.wup) через Netloader" },
        ["nl_desc"] = new() { ["FR"] = "Glissez-déposez un fichier .wup ici (ou cliquez sur Envoyer) après avoir appuyé sur Y dans le Homebrew Menu.", ["EN"] = "Drag & drop a .wup file here (or click Send) after pressing Y in the Homebrew Menu.", ["IT"] = "Trascina qui un file .wup (o clicca Invia) dopo aver premuto Y nell'Homebrew Menu.", ["CN"] = "在 Homebrew Menu 按 Y 键后，将 .wup 文件拖放到此处（或点击发送）。", ["RU"] = "Перетащите файл .wup сюда (или нажмите Отправить), нажав Y в Homebrew Menu." },
        ["btn_send_wup"] = new() { ["FR"] = "📤 Envoyer un .wup…", ["EN"] = "📤 Send .wup…", ["IT"] = "📤 Invia .wup…", ["CN"] = "📤 发送 .wup…", ["RU"] = "📤 Отправить .wup…" },

        ["btn_parent"] = new() { ["FR"] = "⬆ Parent", ["EN"] = "⬆ Up", ["IT"] = "⬆ Su", ["CN"] = "⬆ 上级", ["RU"] = "⬆ Вверх" },
        ["ftp_pass_lbl"] = new() { ["FR"] = "MdP FTP (opt.) :", ["EN"] = "FTP Pass (opt.):", ["IT"] = "Pass FTP (opz.):", ["CN"] = "FTP 密码(可选)：", ["RU"] = "Пароль FTP:" },
        ["btn_refresh"] = new() { ["FR"] = "↻ Actualiser", ["EN"] = "↻ Refresh", ["IT"] = "↻ Aggiorna", ["CN"] = "↻ 刷新", ["RU"] = "↻ Обновить" },
        ["btn_ftp_up"] = new() { ["FR"] = "⬆ Envoyer fichier / ROM", ["EN"] = "⬆ Upload File / ROM", ["IT"] = "⬆ Carica File / ROM", ["CN"] = "⬆ 上传文件 / ROM", ["RU"] = "⬆ Загрузить файл / ROM" },
        ["btn_ftp_down"] = new() { ["FR"] = "⬇ Télécharger", ["EN"] = "⬇ Download", ["IT"] = "⬇ Scarica", ["CN"] = "⬇ 下载", ["RU"] = "⬇ Скачать" },
        ["btn_ftp_mkdir"] = new() { ["FR"] = "📁 Nouveau dossier", ["EN"] = "📁 New Folder", ["IT"] = "📁 Nuova cartella", ["CN"] = "📁 新建文件夹", ["RU"] = "📁 Новая папка" },
        ["btn_ftp_saves"] = new() { ["FR"] = "💾 Sauvegarder /save", ["EN"] = "💾 Backup /save", ["IT"] = "💾 Backup /save", ["CN"] = "💾 备份 /save", ["RU"] = "💾 Бэкап /save" },
        ["btn_ftp_del"] = new() { ["FR"] = "🗑 Supprimer", ["EN"] = "🗑 Delete", ["IT"] = "🗑 Elimina", ["CN"] = "🗑 删除", ["RU"] = "🗑 Удалить" },
        ["col_name"] = new() { ["FR"] = "Nom", ["EN"] = "Name", ["IT"] = "Nome", ["CN"] = "名称", ["RU"] = "Имя" },
        ["col_type"] = new() { ["FR"] = "Type", ["EN"] = "Type", ["IT"] = "Tipo", ["CN"] = "类型", ["RU"] = "Тип" },
        ["col_size"] = new() { ["FR"] = "Taille", ["EN"] = "Size", ["IT"] = "Dimensione", ["CN"] = "大小", ["RU"] = "Размер" },
        ["ftp_footer_init"] = new() { ["FR"] = "Cliquez sur « Connecter » ou « Actualiser » pour parcourir la flash du GamePad.", ["EN"] = "Click \"Connect\" or \"Refresh\" to browse the GamePad flash.", ["IT"] = "Clicca \"Connetti\" o \"Aggiorna\" per esplorare la flash del GamePad.", ["CN"] = "点击「连接」或「刷新」以浏览 GamePad 闪存。", ["RU"] = "Нажмите «Подключить» или «Обновить» для просмотра флеш-памяти GamePad." },

        ["bk_title"] = new() { ["FR"] = "Sauvegardes de la Flash (wup-firmware\\backups)", ["EN"] = "Flash Backups (wup-firmware\\backups)", ["IT"] = "Backup della Flash (wup-firmware\\backups)", ["CN"] = "闪存备份 (wup-firmware\\backups)", ["RU"] = "Резервные копии флеш (wup-firmware\\backups)" },
        ["col_folder"] = new() { ["FR"] = "Dossier", ["EN"] = "Folder", ["IT"] = "Cartella", ["CN"] = "文件夹", ["RU"] = "Папка" },
        ["col_flash"] = new() { ["FR"] = "Flash", ["EN"] = "Flash", ["IT"] = "Flash", ["CN"] = "闪存", ["RU"] = "Флеш" },
        ["col_date"] = new() { ["FR"] = "Date", ["EN"] = "Date", ["IT"] = "Data", ["CN"] = "日期", ["RU"] = "Дата" },
        ["btn_open_bk"] = new() { ["FR"] = "📂 Ouvrir Backups", ["EN"] = "📂 Open Backups", ["IT"] = "📂 Apri Backup", ["CN"] = "📂 打开备份目录", ["RU"] = "📂 Открыть бэкапы" },
        ["btn_open_roms"] = new() { ["FR"] = "📂 Ouvrir App-Wup (ROMs)", ["EN"] = "📂 Open App-Wup (ROMs)", ["IT"] = "📂 Apri App-Wup (ROM)", ["CN"] = "📂 打开 App-Wup (ROM)", ["RU"] = "📂 Открыть App-Wup (ROM)" },
        ["btn_open_proj"] = new() { ["FR"] = "📂 Ouvrir le projet", ["EN"] = "📂 Open Project", ["IT"] = "📂 Apri Progetto", ["CN"] = "📂 打开项目目录", ["RU"] = "📂 Открыть проект" },
        ["help_title"] = new() { ["FR"] = "Aide rapide", ["EN"] = "Quick Help", ["IT"] = "Guida rapida", ["CN"] = "快速帮助", ["RU"] = "Краткая справка" },
        ["help_body"] = new() {
            ["FR"] = "• Mise à jour sans Mode développeur :\nSur le GamePad, ouvrez Réglages › Système › Recevoir une mise à jour PC. Le port 28802 s'ouvre automatiquement puis se referme dès que vous quittez l'écran.\n\n• Icône PC dans la barre du haut :\nCliquez sur Connecter en haut de WUP Manager : l'icône >_ s'allume dans la barre supérieure du GamePad tant que le lien TCP/Wi-Fi est actif.\n\n• Raccourcis accueil GamePad :\n+ App Store  •  - Stream  •  X Réglages\nY Netloader  •  L Favori  •  R Tri  •  TV Télécommande",
            ["EN"] = "• Update without Developer Mode:\nOn the GamePad, open Settings › System › Receive PC Update. Port 28802 opens automatically and closes as soon as you leave the screen.\n\n• Top-bar PC Icon:\nClick Connect at the top of WUP Manager: the >_ icon lights up in the GamePad top bar while the TCP/Wi-Fi link is active.\n\n• GamePad Home Shortcuts:\n+ App Store  •  - Stream  •  X Settings\nY Netloader  •  L Favorite  •  R Sort  •  TV Remote",
            ["IT"] = "• Aggiornamento senza Modalità sviluppatore:\nSul GamePad, apri Impostazioni › Sistema › Ricevi aggiornamento PC. La porta 28802 si apre e si richiude automaticamente all'uscita.\n\n• Icona PC nella barra in alto:\nClicca Connetti in alto su WUP Manager: l'icona >_ si accende nella barra del GamePad finché il collegamento TCP/Wi-Fi è attivo.\n\n• Scorciatoie Home GamePad:\n+ App Store  •  - Stream  •  X Impostazioni\nY Netloader  •  L Preferito  •  R Ordina  •  TV Telecomando",
            ["CN"] = "• 无需开发者模式即可更新：\n在 GamePad 上打开「设置 › 系统 › 接收电脑更新」。端口 28802 将自动开启，退出该界面后立即关闭。\n\n• 顶部状态栏 PC 图标：\n点击 WUP Manager 顶部的「连接」，当 TCP/Wi-Fi 连接处于活动状态时，GamePad 顶部栏将亮起 >_ 图标。\n\n• GamePad 主界面快捷键：\n+ 应用商店  •  - 串流  •  X 设置\nY 网络加载  •  L 收藏  •  R 排序  •  TV 遥控器",
            ["RU"] = "• Обновление без Режима разработчика:\nНа GamePad откройте Настройки › Система › Принять обновление с ПК. Порт 28802 откроется и автоматически закроется при выходе.\n\n• Значок ПК в верхней панели:\nНажмите «Подключить» в WUP Manager: значок >_ загорится в верхней панели GamePad, пока активно TCP/Wi-Fi соединение.\n\n• Горячие клавиши GamePad:\n+ App Store  •  - Stream  •  X Настройки\nY Netloader  •  L Избранное  •  R Сортировка  •  TV Пульт"
        },
        ["project_dir"] = new() { ["FR"] = "Dossier projet : {0}", ["EN"] = "Project folder: {0}", ["IT"] = "Cartella progetto: {0}", ["CN"] = "项目目录：{0}", ["RU"] = "Папка проекта: {0}" },
        ["msg_port_closed_title"] = new() { ["FR"] = "Port de mise à jour fermé", ["EN"] = "Update Port Closed", ["IT"] = "Porta aggiornamento chiusa", ["CN"] = "更新端口未开启", ["RU"] = "Порт обновления закрыт" },
        ["msg_port_closed"] = new() {
            ["FR"] = "Le port de mise à jour (28802) n'est pas ouvert sur {0}.\n\nSur le GamePad, ouvrez :\nRéglages › Système › Recevoir une mise à jour PC\n(ou activez le Mode développeur), puis réessayez.",
            ["EN"] = "Update port (28802) is not open on {0}.\n\nOn the GamePad, open:\nSettings › System › Receive PC Update\n(or enable Developer Mode), then try again.",
            ["IT"] = "La porta di aggiornamento (28802) non è aperta su {0}.\n\nSul GamePad, apri:\nImpostazioni › Sistema › Ricevi aggiornamento PC\n(o attiva Modalità sviluppatore), poi riprova.",
            ["CN"] = "{0} 上的更新端口 (28802) 未开启。\n\n请在 GamePad 上打开：\n设置 › 系统 › 接收电脑更新\n（或开启开发者模式），然后重试。",
            ["RU"] = "Порт обновления (28802) закрыт на {0}.\n\nНа GamePad откройте:\nНастройки › Система › Принять обновление с ПК\n(или включите Режим разработчика) и повторите попытку."
        },
        ["phase_reading"] = new() { ["FR"] = "Préparation ({0} / {1} secteurs)...", ["EN"] = "Preparing ({0} / {1} sectors)...", ["IT"] = "Preparazione ({0} / {1} settori)...", ["CN"] = "准备中（{0} / {1} 扇区）...", ["RU"] = "Подготовка ({0} / {1} секторов)..." },
        ["phase_writing"] = new() { ["FR"] = "Écriture du firmware ({0} / {1} secteurs)...", ["EN"] = "Writing firmware ({0} / {1} sectors)...", ["IT"] = "Scrittura firmware ({0} / {1} settori)...", ["CN"] = "写入固件中（{0} / {1} 扇区）...", ["RU"] = "Запись прошивки ({0} / {1} секторов)..." },
        ["phase_verifying"] = new() { ["FR"] = "Vérification de la flash ({0} / {1} secteurs)...", ["EN"] = "Verifying flash ({0} / {1} sectors)...", ["IT"] = "Verifica flash ({0} / {1} settori)...", ["CN"] = "校验闪存中（{0} / {1} 扇区）...", ["RU"] = "Проверка флеш ({0} / {1} секторов)..." },
        ["phase_done"] = new() { ["FR"] = "Mise à jour installée et vérifiée !", ["EN"] = "Update installed and verified!", ["IT"] = "Aggiornamento installato e verificato!", ["CN"] = "更新已安装并校验完成！", ["RU"] = "Обновление установлено и проверено!" },
        ["phase_err"] = new() { ["FR"] = "Mise à jour interrompue (voir le journal).", ["EN"] = "Update interrupted (see log).", ["IT"] = "Aggiornamento interrotto (vedi registro).", ["CN"] = "更新中断（请查看日志）。", ["RU"] = "Обновление прервано (см. журнал)." },
        ["dlg_create"] = new() { ["FR"] = "Créer", ["EN"] = "Create", ["IT"] = "Crea", ["CN"] = "创建", ["RU"] = "Создать" },
        ["dlg_cancel"] = new() { ["FR"] = "Annuler", ["EN"] = "Cancel", ["IT"] = "Annulla", ["CN"] = "取消", ["RU"] = "Отмена" },
        ["dlg_mkdir_title"] = new() { ["FR"] = "Nouveau dossier FTP", ["EN"] = "New FTP Folder", ["IT"] = "Nuova cartella FTP", ["CN"] = "新建 FTP 文件夹", ["RU"] = "Новая папка FTP" },
        ["dlg_mkdir_prompt"] = new() { ["FR"] = "Nom du nouveau dossier :", ["EN"] = "New folder name:", ["IT"] = "Nome nuova cartella:", ["CN"] = "新文件夹名称：", ["RU"] = "Имя новой папки:" },
        ["dlg_del_confirm"] = new() { ["FR"] = "Supprimer « {0} » sur le GamePad ?", ["EN"] = "Delete \"{0}\" on the GamePad?", ["IT"] = "Eliminare « {0} » sul GamePad?", ["CN"] = "确定要在 GamePad 上删除「{0}」吗？", ["RU"] = "Удалить «{0}» на GamePad?" },
        ["dlg_uart_confirm"] = new() { ["FR"] = "Lancer le flash complet de wup-homebrew via le câble UART ?", ["EN"] = "Start full wup-homebrew flash over UART cable?", ["IT"] = "Avviare il flash completo di wup-homebrew via cavo UART?", ["CN"] = "确定要通过 UART 串口线刷入 wup-homebrew 吗？", ["RU"] = "Начать полную прошивку wup-homebrew по кабелю UART?" },
        ["ftp_items_fmt"] = new() { ["FR"] = "{0} élément(s) dans {1}  •  Connecté à ftp://{2}", ["EN"] = "{0} item(s) in {1}  •  Connected to ftp://{2}", ["IT"] = "{0} elementi in {1}  •  Connesso a ftp://{2}", ["CN"] = "{1} 中共 {0} 项  •  已连接 ftp://{2}", ["RU"] = "{0} элем. в {1}  •  Подключено к ftp://{2}" },
        ["dir_type"] = new() { ["FR"] = "Dossier", ["EN"] = "Folder", ["IT"] = "Cartella", ["CN"] = "文件夹", ["RU"] = "Папка" },
        ["file_type"] = new() { ["FR"] = "Fichier", ["EN"] = "File", ["IT"] = "File", ["CN"] = "文件", ["RU"] = "Файл" },

        // Header buttons (Config / Help / Info)
        ["btn_config"] = new() { ["FR"] = "Config", ["EN"] = "Settings", ["IT"] = "Config", ["CN"] = "设置", ["RU"] = "Настройки" },
        ["btn_help"] = new() { ["FR"] = "Aide", ["EN"] = "Help", ["IT"] = "Aiuto", ["CN"] = "帮助", ["RU"] = "Помощь" },
        ["btn_info"] = new() { ["FR"] = "Info", ["EN"] = "Info", ["IT"] = "Info", ["CN"] = "信息", ["RU"] = "Инфо" },
        ["btn_close"] = new() { ["FR"] = "Fermer", ["EN"] = "Close", ["IT"] = "Chiudi", ["CN"] = "关闭", ["RU"] = "Закрыть" },
        ["btn_browse"] = new() { ["FR"] = "Parcourir…", ["EN"] = "Browse…", ["IT"] = "Sfoglia…", ["CN"] = "浏览…", ["RU"] = "Обзор…" },

        // Config Window
        ["cfg_title"] = new() { ["FR"] = "Configuration — WUP Manager", ["EN"] = "Settings — WUP Manager", ["IT"] = "Configurazione — WUP Manager", ["CN"] = "配置 — WUP Manager", ["RU"] = "Настройки — WUP Manager" },
        ["cfg_sec_lang"] = new() { ["FR"] = "Langue de l'interface", ["EN"] = "Interface Language", ["IT"] = "Lingua interfaccia", ["CN"] = "界面语言", ["RU"] = "Язык интерфейса" },
        ["cfg_sec_theme"] = new() { ["FR"] = "Apparence & Thème", ["EN"] = "Appearance & Theme", ["IT"] = "Aspetto e Tema", ["CN"] = "外观与主题", ["RU"] = "Внешний вид и тема" },
        ["cfg_accent_lbl"] = new() { ["FR"] = "Couleur d'accent :", ["EN"] = "Accent color:", ["IT"] = "Colore accento:", ["CN"] = "强调色：", ["RU"] = "Акцентный цвет:" },
        ["cfg_sec_conn"] = new() { ["FR"] = "Connexion & GamePad", ["EN"] = "Connection & GamePad", ["IT"] = "Connessione e GamePad", ["CN"] = "连接与 GamePad", ["RU"] = "Подключение и GamePad" },
        ["cfg_autoconnect"] = new() { ["FR"] = "Connexion automatique au démarrage (allume l'icône >_ sur le GamePad)", ["EN"] = "Auto-connect on startup (lights up >_ icon on the GamePad)", ["IT"] = "Connessione automatica all'avvio (accende icona >_ sul GamePad)", ["CN"] = "启动时自动连接（点亮 GamePad 顶部 >_ 图标）", ["RU"] = "Автоподключение при запуске (включает значок >_ на GamePad)" },
        ["cfg_ftp_pass"] = new() { ["FR"] = "Mot de passe FTP mémorisé (optionnel) :", ["EN"] = "Saved FTP password (optional):", ["IT"] = "Password FTP salvata (opzionale):", ["CN"] = "记住 FTP 密码（可选）：", ["RU"] = "Сохранённый пароль FTP (необяз.):" },
        ["cfg_interval"] = new() { ["FR"] = "Vérification réseau :", ["EN"] = "Network check interval:", ["IT"] = "Controllo rete:", ["CN"] = "网络检测间隔：", ["RU"] = "Интервал проверки сети:" },
        ["cfg_chunk"] = new() { ["FR"] = "Blocs lecture Wi-Fi (flash) :", ["EN"] = "Wi-Fi flash read chunk:", ["IT"] = "Blocchi lettura Wi-Fi:", ["CN"] = "Wi-Fi 刷机读取块大小：", ["RU"] = "Размер блока чтения Wi-Fi:" },
        ["cfg_chunk_512"] = new() { ["FR"] = "512 o — Fiable (recommandé)", ["EN"] = "512 B — Reliable (recommended)", ["IT"] = "512 B — Affidabile (consigliato)", ["CN"] = "512 字节 — 稳定（推荐）", ["RU"] = "512 Б — Надёжно (реком.)" },
        ["cfg_chunk_1024"] = new() { ["FR"] = "1 Ko — Équilibré", ["EN"] = "1 KB — Balanced", ["IT"] = "1 KB — Bilanciato", ["CN"] = "1 KB — 均衡", ["RU"] = "1 КБ — Сбалансированно" },
        ["cfg_chunk_4096"] = new() { ["FR"] = "4 Ko — Rapide (signal fort)", ["EN"] = "4 KB — Fast (strong signal)", ["IT"] = "4 KB — Veloce (segnale forte)", ["CN"] = "4 KB — 快速（强信号）", ["RU"] = "4 КБ — Быстро (сильный сигнал)" },
        ["cfg_sec_paths"] = new() { ["FR"] = "Dossiers & Compilation", ["EN"] = "Folders & Build", ["IT"] = "Cartelle e Compilazione", ["CN"] = "目录与编译", ["RU"] = "Папки и сборка" },
        ["cfg_roms_dir"] = new() { ["FR"] = "Dossier ROMs par défaut :", ["EN"] = "Default ROMs folder:", ["IT"] = "Cartella ROM predefinita:", ["CN"] = "默认 ROM 目录：", ["RU"] = "Папка ROM по умолчанию:" },
        ["cfg_saves_dir"] = new() { ["FR"] = "Dossier sauvegardes /save :", ["EN"] = "/save backups folder:", ["IT"] = "Cartella backup /save:", ["CN"] = "/save 存档备份目录：", ["RU"] = "Папка бэкапов /save:" },
        ["cfg_reset"] = new() { ["FR"] = "Réinitialiser les paramètres", ["EN"] = "Reset Settings", ["IT"] = "Ripristina impostazioni", ["CN"] = "重置默认设置", ["RU"] = "Сбросить настройки" },
        ["cfg_reset_confirm"] = new() { ["FR"] = "Réinitialiser tous les paramètres par défaut ?", ["EN"] = "Reset all settings to defaults?", ["IT"] = "Ripristinare tutte le impostazioni predefinite?", ["CN"] = "确定要恢复所有默认设置吗？", ["RU"] = "Сбросить все настройки по умолчанию?" },

        // Help Window
        ["help_win_title"] = new() { ["FR"] = "Aide — Fonctionnement de WUP Manager", ["EN"] = "Help — How WUP Manager Works", ["IT"] = "Aiuto — Guida a WUP Manager", ["CN"] = "帮助 — WUP Manager 使用指南", ["RU"] = "Помощь — Руководство WUP Manager" },
        ["help_h1"] = new() { ["FR"] = "1. Mettre à jour le GamePad par Wi-Fi (sans Mode développeur)", ["EN"] = "1. Update GamePad over Wi-Fi (no Developer Mode needed)", ["IT"] = "1. Aggiornare il GamePad via Wi-Fi (senza Modalità sviluppatore)", ["CN"] = "1. 通过 Wi-Fi 更新 GamePad（无需开发者模式）", ["RU"] = "1. Обновление GamePad по Wi-Fi (без Режима разработчика)" },
        ["help_p1"] = new() {
            ["FR"] = "• Sur le GamePad, ouvrez Réglages › Système › Recevoir une mise à jour PC.\n• Le voyant « Port MàJ » passe au vert dans WUP Manager.\n• Cliquez sur « Flasher le GamePad (Wi-Fi) » (cochez « Recompiler avant de flasher » si vous avez modifié le code).\n• L'écran plein « Mise à jour via PC » s'affiche sur le GamePad (barre de progression + LED HOME + extinction auto en 3 s). Ne coupez jamais l'alimentation pendant l'écriture !",
            ["EN"] = "• On the GamePad, open Settings › System › Receive PC Update.\n• The \"Update Port\" badge turns green in WUP Manager.\n• Click \"Flash GamePad (Wi-Fi)\" (check \"Rebuild before flashing\" if you edited the code).\n• The full-screen \"PC Update\" UI appears on the GamePad (progress bar + HOME LED + 3 s auto power-off). Never power off during writing!",
            ["IT"] = "• Sul GamePad, apri Impostazioni › Sistema › Ricevi aggiornamento PC.\n• L'indicatore \"Porta Agg.\" diventa verde in WUP Manager.\n• Clicca \"Flasha GamePad (Wi-Fi)\" (spunta \"Ricompila prima di flashare\" se hai modificato il codice).\n• Sul GamePad appare la schermata completa con barra, LED HOME e spegnimento automatico in 3 s. Non spegnere durante la scrittura!",
            ["CN"] = "• 在 GamePad 上打开：设置 › 系统 › 接收电脑更新。\n• WUP Manager 顶部的「更新端口」将变为绿色。\n• 点击「Wi-Fi 刷入固件」（如果修改了源码，请勾选「刷入前自动重新编译」）。\n• GamePad 将全屏显示更新进度、点亮 HOME 指示灯并在完成后 3 秒自动关机。写入期间切勿断电！",
            ["RU"] = "• На GamePad откройте Настройки › Система › Принять обновление с ПК.\n• Индикатор «Порт обн.» станет зелёным в WUP Manager.\n• Нажмите «Прошить GamePad (Wi-Fi)» (отметьте «Пересобрать», если меняли код).\n• На GamePad появится экран обновления (прогресс + LED HOME + автоотключение через 3 с). Не выключайте питание во время записи!"
        },
        ["help_h2"] = new() { ["FR"] = "2. Connexion active & icône >_ dans la barre supérieure", ["EN"] = "2. Active Link & >_ Icon in Top Bar", ["IT"] = "2. Connessione attiva e icona >_ nella barra in alto", ["CN"] = "2. 活动连接与顶部栏 >_ 图标", ["RU"] = "2. Активная связь и значок >_ в верхней панели" },
        ["help_p2"] = new() {
            ["FR"] = "• Cliquez sur « Connecter » (ou activez la connexion automatique dans Config).\n• Dès que le lien TCP/Wi-Fi est établi, une petite icône >_ de votre couleur d'accent s'allume dans la barre supérieure du GamePad.\n• Elle s'éteint automatiquement dès que vous cliquez sur « Déconnecter » ou fermez WUP Manager.",
            ["EN"] = "• Click \"Connect\" (or enable auto-connect in Settings).\n• Once the TCP/Wi-Fi link is active, a small >_ icon in your accent color lights up in the GamePad's top bar.\n• It turns off automatically when you click \"Disconnect\" or close WUP Manager.",
            ["IT"] = "• Clicca \"Connetti\" (o attiva la connessione automatica in Config).\n• Quando il collegamento TCP/Wi-Fi è attivo, appare l'icona >_ nella barra superiore del GamePad.\n• Si spegne automaticamente quando disconnetti o chiudi WUP Manager.",
            ["CN"] = "• 点击「连接」（或在设置中开启启动自动连接）。\n• 建立 TCP/Wi-Fi 连接后，GamePad 顶部栏会亮起主题色的 >_ 图标。\n• 断开连接或关闭 WUP Manager 后图标自动消失。",
            ["RU"] = "• Нажмите «Подключить» (или включите автоподключение в Настройках).\n• При активной TCP/Wi-Fi связи в верхней панели GamePad загорится значок >_.\n• Он автоматически исчезнет после отключения или закрытия WUP Manager."
        },
        ["help_h3"] = new() { ["FR"] = "3. Installer des applications (.wup), ROMs & sauvegardes", ["EN"] = "3. Apps (.wup), ROMs & Saves", ["IT"] = "3. App (.wup), ROM e salvataggi", ["CN"] = "3. 应用 (.wup)、ROM 与存档", ["RU"] = "3. Приложения (.wup), ROM и сохранения" },
        ["help_p3"] = new() {
            ["FR"] = "• Netloader : appuyez sur Y sur l'accueil du GamePad, puis glissez-déposez un fichier .wup dans l'onglet Applications.\n• FTP : parcourez la flash (/apps, /save…), envoyez vos ROMs ou sauvegardez /save sur votre PC en 1 clic.",
            ["EN"] = "• Netloader: press Y on the GamePad Home screen, then drag & drop any .wup file in the Apps tab.\n• FTP: browse flash (/apps, /save…), upload ROMs, or back up /save to your PC in 1 click.",
            ["IT"] = "• Netloader: premi Y nella Home del GamePad, poi trascina un file .wup nella scheda App.\n• FTP: esplora la flash (/apps, /save…), carica ROM o fai il backup di /save sul PC in 1 clic.",
            ["CN"] = "• Netloader：在 GamePad 主页按 Y 键，然后将 .wup 文件拖放到「应用与文件」标签页。\n• FTP：浏览闪存 (/apps, /save…)，上传 ROM 或一键备份 /save 到电脑。",
            ["RU"] = "• Netloader: нажмите Y на главном экране GamePad, затем перетащите .wup во вкладку Приложения.\n• FTP: просмотр флеш (/apps, /save…), загрузка ROM и бэкап /save в 1 клик."
        },
        ["help_h4"] = new() { ["FR"] = "4. Câble UART (secours) & raccourcis GamePad", ["EN"] = "4. UART Cable (Recovery) & GamePad Shortcuts", ["IT"] = "4. Cavo UART (ripristino) e scorciatoie GamePad", ["CN"] = "4. UART 串口救砖与 GamePad 快捷键", ["RU"] = "4. Кабель UART (восстановление) и горячие клавиши" },
        ["help_p4"] = new() {
            ["FR"] = "• UART : éteignez le GamePad, maintenez Pad 2 à la masse (GND), appuyez sur Power (écran noir normal), sélectionnez le port COM et lancez Info / Sauvegarde 32 Mo / Flash CFW.\n• Raccourcis accueil : + App Store • - Stream • X Réglages • Y Netloader • L Favori • R Tri • TV Télécommande.",
            ["EN"] = "• UART: power off GamePad, hold Pad 2 to GND, press Power (blank screen is normal), select the COM port and run Info / 32 MB Backup / Flash CFW.\n• Home shortcuts: + App Store • - Stream • X Settings • Y Netloader • L Favorite • R Sort • TV Remote.",
            ["IT"] = "• UART: spegni il GamePad, collega Pad 2 a GND, premi Power (schermo nero normale), scegli la porta COM e avvia Info / Backup 32 MB / Flash CFW.\n• Scorciatoie Home: + App Store • - Stream • X Impostazioni • Y Netloader • L Preferito • R Ordina • TV Telecomando.",
            ["CN"] = "• UART：关闭 GamePad，将 Pad 2 接 GND 后按电源键（黑屏属正常），选择 COM 口执行信息/32MB 备份/刷入 CFW。\n• 主页快捷键：+ 应用商店 • - 串流 • X 设置 • Y 网络加载 • L 收藏 • R 排序 • TV 遥控器。",
            ["RU"] = "• UART: выключите GamePad, замкните Pad 2 на GND, нажмите Power (чёрный экран — норма), выберите COM-порт и запустите Инфо / Бэкап 32 МБ / Прошивка CFW.\n• Горячие клавиши: + App Store • - Stream • X Настройки • Y Netloader • L Избранное • R Сортировка • TV Пульт."
        },

        // Info Window
        ["info_win_title"] = new() { ["FR"] = "Informations — Firmware & Logiciel", ["EN"] = "Info — Firmware & Software", ["IT"] = "Informazioni — Firmware e Software", ["CN"] = "信息 — 固件与软件详情", ["RU"] = "Информация — Прошивка и ПО" },
        ["info_sec_app"] = new() { ["FR"] = "Application PC", ["EN"] = "PC Application", ["IT"] = "Applicazione PC", ["CN"] = "电脑端应用", ["RU"] = "Приложение ПК" },
        ["info_sec_fw"] = new() { ["FR"] = "Firmware Wii U GamePad", ["EN"] = "Wii U GamePad Firmware", ["IT"] = "Firmware Wii U GamePad", ["CN"] = "Wii U GamePad 固件", ["RU"] = "Прошивка Wii U GamePad" },
        ["info_sec_bins"] = new() { ["FR"] = "Binaires locaux compilés", ["EN"] = "Local Compiled Binaries", ["IT"] = "Binari locali compilati", ["CN"] = "本地已编译二进制文件", ["RU"] = "Локальные собранные файлы" },
        ["info_sec_tools"] = new() { ["FR"] = "Outils détectés sur ce PC", ["EN"] = "Detected PC Tools", ["IT"] = "Strumenti rilevati su questo PC", ["CN"] = "已检测到的本地工具", ["RU"] = "Обнаруженные инструменты ПК" },
        ["info_lbl_name"] = new() { ["FR"] = "Nom :", ["EN"] = "Name:", ["IT"] = "Nome:", ["CN"] = "名称：", ["RU"] = "Название:" },
        ["info_lbl_ver"] = new() { ["FR"] = "Version :", ["EN"] = "Version:", ["IT"] = "Versione:", ["CN"] = "版本：", ["RU"] = "Версия:" },
        ["info_lbl_author"] = new() { ["FR"] = "Auteur :", ["EN"] = "Author:", ["IT"] = "Autore:", ["CN"] = "作者：", ["RU"] = "Автор:" },
        ["info_lbl_license"] = new() { ["FR"] = "Licence :", ["EN"] = "License:", ["IT"] = "Licenza:", ["CN"] = "许可证：", ["RU"] = "Лицензия:" },
        ["info_lbl_target"] = new() { ["FR"] = "Matériel cible :", ["EN"] = "Target hardware:", ["IT"] = "Hardware supportato:", ["CN"] = "目标硬件：", ["RU"] = "Целевое устройство:" },
        ["info_lbl_platform"] = new() { ["FR"] = "Plateforme :", ["EN"] = "Platform:", ["IT"] = "Piattaforma:", ["CN"] = "运行平台：", ["RU"] = "Платформа:" },
        ["info_ok"] = new() { ["FR"] = "Détecté", ["EN"] = "Detected", ["IT"] = "Rilevato", ["CN"] = "已检测到", ["RU"] = "Обнаружен" },
        ["info_missing"] = new() { ["FR"] = "Absent", ["EN"] = "Missing", ["IT"] = "Assente", ["CN"] = "未找到", ["RU"] = "Отсутствует" },
        ["info_backup_ok"] = new() { ["FR"] = "Sauvegarde 32 Mo présente ({0})", ["EN"] = "32 MB backup found ({0})", ["IT"] = "Backup 32 MB presente ({0})", ["CN"] = "已存在 32 MB 备份 ({0})", ["RU"] = "Бэкап 32 МБ найден ({0})" },

        // v1.2.0: Web UI + Release & Store generator
        ["btn_open_web"] = new() { ["FR"] = "🌐 Interface Web", ["EN"] = "🌐 Web Interface", ["IT"] = "🌐 Interfaccia Web", ["CN"] = "🌐 网页管理", ["RU"] = "🌐 Веб-интерфейс" },
        ["tip_open_web"] = new() { ["FR"] = "Ouvrir l'interface Web embarquée du GamePad (http://IP/) dans votre navigateur", ["EN"] = "Open the GamePad's embedded Web UI (http://IP/) in your browser", ["IT"] = "Apri l'interfaccia Web del GamePad (http://IP/) nel browser", ["CN"] = "在浏览器中打开 GamePad 内置网页界面 (http://IP/)", ["RU"] = "Открыть встроенный веб-интерфейс GamePad (http://IP/) в браузере" },
        ["btn_pc_stream"] = new() { ["FR"] = "📡 PC Stream", ["EN"] = "📡 PC Stream", ["IT"] = "📡 PC Stream", ["CN"] = "📡 串流屏幕", ["RU"] = "📡 ПК Стрим" },
        ["tip_pc_stream"] = new() { ["FR"] = "Lancer WUP PC Stream Pro (diffuser votre écran PC / jeux web à 60 FPS + audio vers le GamePad)", ["EN"] = "Launch WUP PC Stream Pro (stream PC screen / web games at 60 FPS + audio to the GamePad)", ["IT"] = "Avvia WUP PC Stream Pro (trasmetti schermo PC / giochi web a 60 FPS + audio sul GamePad)", ["CN"] = "启动 WUP PC Stream Pro（以 60 FPS 和音频将电脑画面/网页游戏串流到 GamePad）", ["RU"] = "Запустить WUP PC Stream Pro (трансляция экрана ПК / веб-игр в 60 FPS + звук на GamePad)" },
        ["btn_gen_release"] = new() { ["FR"] = "📦 Générer Release + Store", ["EN"] = "📦 Build Release + Store", ["IT"] = "📦 Genera Release + Store", ["CN"] = "📦 生成发布包与商店", ["RU"] = "📦 Собрать Release + Store" },
        ["tip_gen_release"] = new() { ["FR"] = "Génère dist-web/ (releases.json, latest.json, ZIPs MD5 et icônes) prêt à publier", ["EN"] = "Builds dist-web/ (releases.json, latest.json, MD5 ZIPs & icons) ready to publish", ["IT"] = "Genera dist-web/ (releases.json, latest.json, ZIP MD5 e icone) pronto da pubblicare", ["CN"] = "生成可直接发布的 dist-web/（含 releases.json、商店 ZIP 及图标）", ["RU"] = "Создаёт dist-web/ (releases.json, latest.json, ZIP с MD5 и иконками)" },
        ["btn_open_dist"] = new() { ["FR"] = "📂 Ouvrir dist-web", ["EN"] = "📂 Open dist-web", ["IT"] = "📂 Apri dist-web", ["CN"] = "📂 打开 dist-web", ["RU"] = "📂 Открыть dist-web" },
        ["btn_edit_notes"] = new() { ["FR"] = "📝 Notes de version", ["EN"] = "📝 Release Notes", ["IT"] = "📝 Note di rilascio", ["CN"] = "📝 版本说明", ["RU"] = "📝 Заметки о релизах" },
        ["phase_gen_release"] = new() { ["FR"] = "Génération de dist-web (Releases + Store)…", ["EN"] = "Building dist-web (Releases + Store)…", ["IT"] = "Generazione di dist-web (Releases + Store)…", ["CN"] = "正在生成 dist-web（发布包与商店）…", ["RU"] = "Сборка dist-web (Releases + Store)…" },
        ["phase_gen_done"] = new() { ["FR"] = "dist-web/ généré avec succès !", ["EN"] = "dist-web/ built successfully!", ["IT"] = "dist-web/ generato con successo!", ["CN"] = "dist-web/ 生成成功！", ["RU"] = "dist-web/ успешно собран!" }
    };
}
