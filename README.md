# wup-homebrew — Espace de travail personnalisé (Wii U GamePad)

Dossier complet pour compiler, tester en émulateur, publier en OTA et installer **wup-homebrew v2.10.8** (édition personnalisée FR basée sur 2.10.1) sur un **Wii U GamePad (WUP-010)**, accompagné de l'utilitaire Windows **[WUP Manager.exe](WUP%20Manager.exe)**.

---

## Contenu du dossier

| Élément | Description |
|---|---|
| **`WUP Manager.exe`** | Utilitaire Windows natif (.NET 8 WPF, v1.2.0) tout-en-un : flash Wi-Fi & UART, recompilation, accès Interface Web, génération Release + Store (`dist-web/`), Netloader (`.wup`), explorateur FTP, sauvegarde `/save`, émulateur, 5 langues et thèmes |
| **`wup-manager/`** | Code source C# WPF de `WUP Manager.exe` ([wup-manager/README.md](wup-manager/README.md)) |
| **`wup-homebrew-2.10.1/`** | Code source personnalisé du firmware, du kernel, de `libwup`, du Homebrew Menu et de l'émulateur `wup-emu` ([wup-homebrew-2.10.1/README.md](wup-homebrew-2.10.1/README.md)) |
| **`lancer_emulateur.bat`** | Lance rapidement l'émulateur `wup-emu` sur PC avec synchronisation automatique des apps |
| **`guide_d_installation_wup_homebrew_via_uart.md`** | Guide détaillé d'installation et de dump 32 Mo via câble UART (sans console Wii U) |
| **`Où modifier le code et comment recompiler.md`** | Mémo des dossiers clés et commandes de recompilation |
| **`App-Wup/`** | Dossier contenant vos **33 applications `.wup` compilées** (toutes disponibles dans le `+ Store`, réparties dans les **9/9 dossiers actifs**) prêtes à installer (Web HTTP / FTP / Netloader) |
| **`build_store_and_release.py`** / **`generer_store_release.bat`** | Générateur 1 clic de votre site statique **`dist-web/`** (`releases.json`, `latest.json`, `store/repo.json`, ZIPs MD5, icônes, `index.html`) à partir de `releases_notes.json` et `releases/` |
| **`dist-web/`** | Dossier statique prêt à téléverser sur **`https://freelance-addons.net/wup/`** (ou GitHub Pages `ZelTroN-2k3`) |
| **`board/`**, **`FTD1232/`**, **`TTL-Ch340g-UART/`** | Schémas de brochage et photos des pads UART / batterie du GamePad |

---

## Nouveautés apportées à cette version

### Côté GamePad (`wup-homebrew-2.10.1/menu/`)
- **Interface 100 % bilingue Français / Anglais** (`TR(en, fr)`) : tous les écrans, alertes, notifications, Netloader, Streamer, App Store, Stockage (`Ko`/`Mo`), erreurs réseau et format de date, avec **clavier virtuel AZERTY / QWERTY** automatique.
- **Écran tactile activé par défaut & sans zones mortes** : fonctionne partout dans le menu (et toujours actif sur le clavier, le diagnostic matériel, la télécommande TV et l'écran de mise à jour), avec option pour le désactiver dans *Réglages > Apparence*.
- **Personnalisation, confort, 9 Dossiers & accueil (`v2.10.8`)** : thèmes **Clair / Sombre**, **6 couleurs d'accent** (*Bleu Wii U, Bleu, Rouge, Vert, Violet, Orange*), **3 modes d'affichage** (**Grille / Liste / Dossiers**) basculables instantanément via **`ZR`** à l'accueil (ou *Menu rapide* `H` / *Réglages > Apparence*). La vue **Dossiers** affiche en grille 3×3 les **9 répertoires colorés** (*Games, Mini-games, Shareware, Softwares, Utilities, System, Dev-Tools, Multimedia, Freeware*) avec leur **pastille circulaire colorée de compteur en haut à droite**, reclassement libre de chaque app (`Y` dans un dossier ou via le Web local, sauvegardé dans `/config/folders.txt`), limite portée à **48 apps** (`APPS_MAX = 48`) avec cache dynamique d'icônes, **Favoris** (`L`), **Tri nom / taille** (`R`), bannière **Reprendre la dernière app** (`/config/last_app`), **Menu rapide (Quick Menu)** (`HOME` / `ZL` / `H Menu`), **Explorateur de fichiers intégré** avec **visionneuse BMP 24 bits** et lancement `.wup`, **Multi-profils Wi-Fi** (jusqu'à 6 réseaux), pourcentage batterie, retour haptique et veille écran automatique (`1 / 3 / 5 min`).
- **Matériel & diagnostic** : interrupteur **Sensor Bar IR**, écran complet **Diagnostic matériel** (*Réglages > Système* : 18 boutons, 2 sticks, tactile, accéléromètre, gyroscope, VU-mètre micro, vibreur, LED HOME, Sensor Bar IR, batterie, casque, volume et région) avec **aperçu Caméra 640×480 en direct + capture photo BMP** (`/photos/`), **Lecteur / Inspecteur NFC & Amiibo** avec dump (`/nfc/`), **LED du bouton HOME intelligente** (batterie faible, lien PC/FTP, veille, MàJ), et **Télécommande IR enrichie** (ajout **Philips RC-5**, **Panasonic Kaseikyo**, export/import Flipper `.ir` dans `/remotes/`).
- **Mise à jour Wi-Fi sécurisée & visuelle** :
  - **Écran `>_ Recevoir une mise à jour PC`** (*Réglages > Système*) : ouvre temporairement le port `28802` uniquement tant que vous êtes sur cet écran, sans activer le *Mode développeur* global, puis le referme dès la sortie.
  - **Interface plein écran « Mise à jour via PC »** : s'ouvre automatiquement au démarrage du flash (réveille l'écran, bloque les boutons/veille, allume la **LED HOME**), affiche chaque phase (*Préparation*, *Installation*, *Vérification*) avec barre de progression, secteurs et adresse, puis un écran de fin avec **bouton « Éteindre le GamePad »** et **extinction automatique au bout de 3 secondes**.
  - **Icône `>_` dans la barre supérieure** : s'allume en couleur d'accent dès qu'une connexion TCP/Wi-Fi avec `WUP Manager.exe` (FTP ou port MàJ) est active.
  - **Flash Wi-Fi ultra-rapide (~19 s)** : commande **`fcrc`** (CRC32 calculé sur le GamePad : ~1,5 Ko transmis au lieu de 1,34 Mo), réponses TCP regroupées et protection contre les sondes parasites dans `dbgsrv.c`, `TCP_NODELAY` dans `wupmon.py`, saut automatique du kernel inchangé et reconnexion TCP automatique dans `tools/install.py`.
- **Console Web locale HTTP/1.1 modernisée (`http://<IP>`, `v2.10.8`)** : tableau de bord pro **Sombre / Clair** en Keep-Alive (6 connexions, zéro coupure), 3 onglets (*Applications & Dossiers*, *Installer `.wup`*, *Explorateur Flash*), bandeau télémétrie (batterie, Wi-Fi, jauge Flash, compteurs), grille interactive des **9 dossiers avec pastilles de compteurs**, recherche instantanée, **changement de dossier en 1 clic** par app (`POST /api/folder`), suppression directe, file d'installation `.wup` multi-fichiers avec débit (`Ko/s`) et choix optionnel du dossier cible, explorateur à fil d'Ariane et aperçu `.bmp`/`.png`.
- **Mises à jour OTA (Releases) & App Store personnalisé (`https://freelance-addons.net/wup/`)** :
  - **Portail Web Store & Releases modernisé (`dist-web/index.html`)** : interface vitrine Sombre/Clair avec bouton 1-clic *Copier URL Store*, grille interactive des **9 dossiers avec pastilles circulaires colorées**, recherche temps réel, chaque application rangée dans sa section de dossier, et timeline des Releases firmware.
  - **Mises à jour (Releases)** (*Réglages › Système › Mise à jour logicielle*) : lit `releases.json` (format GitHub `/releases`), affiche la liste des versions (*Nouvelle / Installée / Ancienne*), leur résumé détaillé et permet l'installation ou le retour arrière en direct par Wi-Fi.
  - **`+ Store` organisé par 9 dossiers (`v2.10.8`)** : préconfiguré sur `https://freelance-addons.net/wup/store` (**33 apps** sur **9/9 dossiers actifs**) + dépôt officiel `ravensclawx.github.io`, affiche directement la **grille 3×3 des 9 dossiers** avec **pastille circulaire colorée de compteur** (et badge `MàJ`), chargement rapide à la demande des icônes par dossier (avec 3 tentatives HTTPS automatiques + vue *Toutes les apps* sur `L`) et classement automatique dans le bon dossier à l'installation.
- **33 applications `.wup` dédiées** (`wup-homebrew-2.10.1/apps/` & `App-Wup/`), classées dans les **9 dossiers** :
  - **Shareware (7 portages PC classiques)** :
    - **DOOM (Épisode 1 Shareware `doom1.wad` en `.pak`)** (`doom.wup` + `doom1.pak`) : portage complet **doomgeneric** optimisé ARM9 (`large = yes`, audio **OPL2 AdLib + DMX SFX**, double sticks FPS, tactile, vibrations & sauvegardes).
    - **Heretic (Épisode 1 Shareware v1.2 `HERETIC1.WAD` en `.pak`)** (`heretic.wup` 268 Ko + `heretic1.pak` 2,29 Mo) : FPS dark fantasy cousin de DOOM (Raven Software / Chocolate Heretic, `large = yes`, lecture directe `DPAK`, audio **OPL2 AdLib + DMX SFX**, inventaire d'artefacts, vol/regard haut-bas, double sticks, tactile & vibrations).
    - **Wolfenstein 3D (Épisode 1 Shareware v1.4, `.wl1`)** (`wolfenstein_3d.wup` autonome 738 Ko) : portage complet **Wolf4SDL** (`large = yes`, 3 formats d'affichage sur `-`, audio **AdLib OPL2 + voix 48 kHz**, double sticks FPS, tactile, vibrations & sauvegardes).
    - **Blake Stone: Aliens of Gold (Épisode 1 Shareware v3.0 `.BS1` en `.pak`)** (`blake_stone.wup` 239 Ko + `bs1data.pak` 1,20 Mo) : FPS sci-fi moteur Wolf3D évolué (Apogee / Blake4SDL, cache LRU `VSWAP` + lecture directe `BPAK` 10 fichiers `.BS1`, musiques **OPL2 AdLib** + voix/SFX 8-bit, sols/plafonds texturés, radar Automap, double sticks & vibrations).
    - **Raptor: Call of the Shadows (Shareware v1.2 en `.pak`)** (`raptor.wup` 164 Ko + `raptor.pak` 1,92 Mo) : shoot'em up culte Apogee / Cygnus Studios (lecture directe `BPAK` de `FILE0000/0001.GLB`, mémoire virtuelle LRU ~1,3 Mo, musiques **OPL2 AdLib + SFX DMX**, **pilotage au stylet tactile + stick**, boutique d'armement, MegaBomb & vibrations).
    - **Commander Keen 4 (Omnispeak)** (`commander_keen_4.wup` autonome) : épisode complet *Secret of the Oracle* 100 % autonome avec audio AdLib/PC Speaker et contrôles GamePad.
    - **Jazz Jackrabbit (OpenJazz, Épisode 1 Shareware)** (`jazz_jackrabbit.wup` + `jazzsw.pak`) : jeu de plateforme culte d'Epic MegaGames avec musiques tracker PSM et bruitages.
  - **Freeware (3 classiques Open-Source / Freeware)** :
    - **Tyrian 2000 (OpenTyrian)** (`tyrian_2000.wup` + `tyrian21.pak`) : shoot'em up Freeware complet avec musiques OPL2, jouable au stick **et au stylet tactile**.
    - **Prince of Persia (SDLPoP)** (`prince_of_persia.wup` autonome 441 Ko) : portage fidèle avec synthé **OPL2 entier (`dbopl`)**, bruitages numérisés et contrôles réactifs.
    - **Micropolis (SimCity Classic GPLv3, tactile au stylet)** (`micropolis.wup` autonome 316 Ko) : moteur original 1989 en C pur avec 960 tuiles, 61 sprites, 8 scénarios classiques, 22 bruitages WAV, barre 18 outils tactile, mini-carte 120×100, 8 calques de données, budget, catastrophes et 3 emplacements de sauvegarde Flash.
  - **Games (5 jeux GamePad natifs)** : **Fruit Ninja** (tranchage katana tactile + ralenti *Focus* au gyroscope), **Mini Golf** (9 parcours labyrinthe au stylet), **Air Hockey 2J & Pong Arcade** (2 joueurs sur le même GamePad ou 1J vs IA), **Rhythm Pad** (synthé musical polyphonique 48 kHz, 4 pistes 112–164 BPM & LED HOME sur le tempo) et **Tower Defense** (stratégie au stylet, 3 cartes, 4 tours améliorables, 15 vagues & Boss).
  - **Mini-games (11 jeux arcade & réflexion)** : **2048 GamePad**, **Casse-Briques** (tactile/gyro), **Démineur**, **Flappy Pad**, **Puissance 4 & Morpion**, **Simon Says** (avec **micro** « SOUFFLE ! » & **secousse** « SECOUE ! »), **Snake GamePad**, **Space Invaders**, **Sudoku**, **Tetris GamePad** et **Tilt Maze** (accéléromètre/gyro).
  - **Multimedia (2 apps créatives)** : **Piano & Synthé tactile** (2 octaves, 4 instruments, 48 kHz temps réel + oscilloscope) et **Sketchpad** (dessin au stylet + export BMP).
  - **Utilities (2 utilitaires)** :
    - **Horloge de bureau** (station de charge, mode nuit + **météo locale Wi-Fi HTTPS sans clé**).
    - **HelioTrack S3 v3.0 PRO (`heliotrack_s3.wup`)** : pupitre SCADA / HMI industriel Wi-Fi pour **Solar Tracker Arduino Nano ESP32-S3-R8** (miroir **ST7920 128×64** zoomable **6× plein écran**, boussole solaire & MPU-6050, pilote vérins homme-mort 400 ms + INA226, grapheur 120 pts + export CSV, réglages NVS/GPS Astro, journal 20 événements & SMS Free Mobile, 3 thèmes HMI, verrouillage Pupitre, mode Kiosque et effets sonores 48 kHz).
  - **Softwares (1 logiciel pro)** :
    - **Calc Pro (`calc_pro.wup`, 96 Ko)** : calculatrice tactile pro 3 modes — **Scientifique** (`sin/cos/tan`, `DEG/RAD`, `log/ln`, mémoire, historique), **Programmeur** (**HEX / DEC / OCT / BIN 32 bits** cliquables bit à bit, `8/16/32-bit`, opérateurs binaires) et **Électronique** (**code couleur résistances 4 bandes interactif**, **Loi d'Ohm** & **calculateur résistance LED E24**).
  - **System (1 outil système)** :
    - **WUP System Monitor (`wup_system_monitor.wup`, 65 Ko)** : moniteur matériel 4 onglets — **Batterie & courbe** en direct + contrôles rapides (luminosité, LED HOME, vibreur, Sensor Bar IR), **analyse Flash 8 Mo** par dossier & top apps, **Test LCD** (7 mires plein écran pixels morts) et **télémétrie capteurs 9 axes** + sticks.
  - **Dev-Tools (1 laboratoire dev)** :
    - **Net Sensor Lab (`net_sensor_lab.wup`, 118 Ko)** : boîte à outils dev 4 onglets — **Scanner LAN Wi-Fi `/24`** parallèle non-bloquant (détection hôtes actifs & HTTP `:80`), **Test 10 ports TCP & Ping continu** avec graphe de latence (`ms`), **Oscilloscope Micro 48 kHz** (trigger, RMS dB, fréquence Hz, gain/zoom/pause) et **Niveau à Bulle 2D** en degrés (`Zero (A)`) + **traceur 3 axes Accéléro/Gyro**.

### Côté PC Windows (`WUP Manager.exe` v1.2.0)
- **Mise à jour, Publication & Firmware** : flash Wi-Fi ultra-rapide (`fcrc`, mise en pause automatique des sondes d'état pendant le flash, progression synchronisée PC + GamePad), recompilation 1 clic (`homebrew_menu.wup` + `homebrew_menu_emu.wup`), bouton **🌐 Interface Web (`http://IP/`)**, bouton **📦 Générer Release + Store (`dist-web/`)** + raccourci **📝 Notes de version**, lancement `wup-emu`, démo de l'écran de mise à jour (sans écriture), et outils câble **UART** (*Info Flash*, *Sauvegarde 32 Mo*, *Flasher CFW*).
- **Applications & Fichiers** : glisser-déposer `.wup` via **Netloader**, et **explorateur FTP intégré** (envoi de ROMs, téléchargement, création de dossier, suppression, sauvegarde `/save` en 1 clic).
- **Interface moderne** : boutons vectoriels **? Aide**, **ℹ Info** (version firmware, auteur, binaires compilés et outils PC détectés) et **⚙ Config** (roue crantée) regroupant les **5 drapeaux vectoriels** (**FR / EN / IT / 中文 / RU**), thèmes **Sombre / Clair**, **6 couleurs d'accent**, connexion auto au démarrage, dossiers personnalisés et ascenseurs fins assortis au thème.

---

## Démarrage rapide

1. Lancez **`WUP Manager.exe`** (double-clic).
2. Cliquez sur **Connecter** (ou activez la connexion automatique dans **⚙ Config**) : l'icône `>_` s'allume dans la barre supérieure du GamePad.
3. Pour mettre à jour le GamePad sans câble : ouvrez **Réglages › Système › Recevoir une mise à jour PC** sur le GamePad, puis cliquez sur **Flasher le GamePad (Wi-Fi)** dans `WUP Manager.exe` (~19 s).
4. Depuis n'importe quel navigateur PC ou smartphone : ouvrez **`http://<IP-du-GamePad>`** (ex. `http://192.168.1.7`) pour installer vos `.wup` par glisser-déposer, parcourir les fichiers ou afficher vos photos/dessins `.bmp`.
