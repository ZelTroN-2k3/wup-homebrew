# wup-homebrew — Espace de travail personnalisé (Wii U GamePad)

Dossier complet pour compiler, tester en émulateur, publier en OTA et installer **wup-homebrew v2.10.7** (édition personnalisée FR basée sur 2.10.1) sur un **Wii U GamePad (WUP-010)**, accompagné de l'utilitaire Windows **[WUP Manager.exe](WUP%20Manager.exe)**.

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
| **`App-Wup/`** | Dossier contenant vos 21 applications `.wup` compilées (20 apps Store public dont **Wolfenstein 3D Shareware** + **HelioTrack S3 v3.0 PRO** privé) prêtes à installer (Web HTTP / FTP / Netloader) |
| **`build_store_and_release.py`** / **`generer_store_release.bat`** | Générateur 1 clic de votre site statique **`dist-web/`** (`releases.json`, `latest.json`, `store/repo.json`, ZIPs MD5, icônes, `index.html`) à partir de `releases_notes.json` et `releases/` |
| **`dist-web/`** | Dossier statique prêt à téléverser sur **`https://freelance-addons.net/wup/`** (ou GitHub Pages `ZelTroN-2k3`) |
| **`board/`**, **`FTD1232/`**, **`TTL-Ch340g-UART/`** | Schémas de brochage et photos des pads UART / batterie du GamePad |

---

## Nouveautés apportées à cette version

### Côté GamePad (`wup-homebrew-2.10.1/menu/`)
- **Interface 100 % bilingue Français / Anglais** (`TR(en, fr)`) : tous les écrans, alertes, notifications, Netloader, Streamer, App Store, Stockage (`Ko`/`Mo`), erreurs réseau et format de date, avec **clavier virtuel AZERTY / QWERTY** automatique.
- **Écran tactile activé par défaut & sans zones mortes** : fonctionne partout dans le menu (et toujours actif sur le clavier, le diagnostic matériel, la télécommande TV et l'écran de mise à jour), avec option pour le désactiver dans *Réglages > Apparence*.
- **Personnalisation, confort & accueil** : thèmes **Clair / Sombre**, **6 couleurs d'accent** (*Bleu Wii U, Bleu, Rouge, Vert, Violet, Orange*), vue **Grille / Liste** (**cache 24 icônes**), **Favoris** (`L`) + filtre **Favoris uniquement** (`ZR`), **Tri nom / taille** (`R`), bannière **Reprendre la dernière app** (`/config/last_app`), **Menu rapide (Quick Menu)** (`HOME` / `ZL` / `H Menu`), **Explorateur de fichiers intégré** avec **visionneuse BMP 24 bits** et lancement `.wup`, **Multi-profils Wi-Fi** (jusqu'à 6 réseaux avec bascule automatique), pourcentage batterie, retour haptique et veille écran automatique (`1 / 3 / 5 min`).
- **Matériel & diagnostic** : interrupteur **Sensor Bar IR**, écran complet **Diagnostic matériel** (*Réglages > Système* : 18 boutons, 2 sticks, tactile, accéléromètre, gyroscope, VU-mètre micro, vibreur, LED HOME, Sensor Bar IR, batterie, casque, volume et région) avec **aperçu Caméra 640×480 en direct + capture photo BMP** (`/photos/`), **Lecteur / Inspecteur NFC & Amiibo** avec dump (`/nfc/`), **LED du bouton HOME intelligente** (batterie faible, lien PC/FTP, veille, MàJ), et **Télécommande IR enrichie** (ajout **Philips RC-5**, **Panasonic Kaseikyo**, export/import Flipper `.ir` dans `/remotes/`).
- **Mise à jour Wi-Fi sécurisée & visuelle** :
  - **Écran `>_ Recevoir une mise à jour PC`** (*Réglages > Système*) : ouvre temporairement le port `28802` uniquement tant que vous êtes sur cet écran, sans activer le *Mode développeur* global, puis le referme dès la sortie.
  - **Interface plein écran « Mise à jour via PC »** : s'ouvre automatiquement au démarrage du flash (réveille l'écran, bloque les boutons/veille, allume la **LED HOME**), affiche chaque phase (*Préparation*, *Installation*, *Vérification*) avec barre de progression, secteurs et adresse, puis un écran de fin avec **bouton « Éteindre le GamePad »** et **extinction automatique au bout de 3 secondes**.
  - **Icône `>_` dans la barre supérieure** : s'allume en couleur d'accent dès qu'une connexion TCP/Wi-Fi avec `WUP Manager.exe` (FTP ou port MàJ) est active.
  - **Flash Wi-Fi ultra-rapide (~19 s)** : commande **`fcrc`** (CRC32 calculé sur le GamePad : ~1,5 Ko transmis au lieu de 1,34 Mo), réponses TCP regroupées et protection contre les sondes parasites dans `dbgsrv.c`, `TCP_NODELAY` dans `wupmon.py`, saut automatique du kernel inchangé et reconnexion TCP automatique dans `tools/install.py`.
- **Mini-interface Web HTTP/1.1 embarquée (`http://<IP>`)** : Keep-Alive (6 connexions, zéro coupure), accessible depuis tout navigateur PC ou smartphone (favicon Wii U intégré, état batterie/stockage/Wi-Fi en direct, **glisser-déposer multiple `.wup`**, explorateur de fichiers avec aperçu inline des `.bmp`).
- **Mises à jour OTA (Releases) & App Store personnalisé (`https://freelance-addons.net/wup/`)** :
  - **Mises à jour (Releases)** (*Réglages › Système › Mise à jour logicielle*) : lit `releases.json` (format GitHub `/releases`), affiche la liste des versions (*Nouvelle / Installée / Ancienne*), leur résumé détaillé et permet l'installation ou le retour arrière en direct par Wi-Fi.
  - **`+ Store`** : préconfiguré sur `https://freelance-addons.net/wup/store` (**20 apps**) + dépôt officiel `ravensclawx.github.io`, avec gestion mémoire RAM optimisée en **v2.10.7** (libération immédiate de la pile 128 Ko via `wup_thread_join`, libération mutuelle des icônes Accueil/Store, purge du cache PNG LVGL `+64 Ko`, et **3 tentatives HTTPS automatiques** pour garantir l'affichage de 100 % des icônes).
- **21 applications `.wup` dédiées** (`wup-homebrew-2.10.1/apps/` & `App-Wup/`) :
  - **20 apps Store public** :
    - **Portage FPS culte** : **Wolfenstein 3D (Épisode 1 Shareware v1.4, `.wl1` uniquement)** (`wolfenstein_3d.wup` autonome 738 Ko avec extraction auto au 1er lancement) : portage complet de **Wolf4SDL** sur `libwup` (`large = yes`, écran 8-bit 3 formats `768×480` / `854×480` / `640×400` sur `-`, audio **AdLib OPL2 + voix numérisées 48 kHz**, **double sticks FPS**, croix, tactile, vibrations et sauvegardes dans `/save/wolfenstein_3d/`).
    - **3 utilitaires** : **Sketchpad** (dessin au stylet + export BMP), **Horloge de bureau** (station de charge, mode nuit + **météo locale Wi-Fi HTTPS sans clé**), **Piano / Synthé tactile** (2 octaves, 4 instruments, 48 kHz temps réel + oscilloscope).
    - **16 jeux tactiles/capteurs avec effets sonores 48 kHz (`sfx.h` + `draw2d.h`)** : **2048**, **Démineur**, **Tetris**, **Snake**, **Tilt Maze** (accéléromètre/gyro), **Casse-Briques** (tactile/gyro), **Puissance 4 & Morpion**, **Sudoku**, **Space Invaders**, **Flappy Pad**, **Fruit Ninja** (tranchage katana tactile + ralenti *Focus* au gyroscope), **Mini Golf** (9 parcours labyrinthe au stylet : sable, eau, bumpers, pentes, portails), **Air Hockey 2J & Pong Arcade** (2 joueurs locaux sur le même GamePad au double stick/boutons/tactile ou 1J vs IA), **Rhythm Pad** (synthé musical polyphonique 48 kHz temps réel, 4 pistes 112–164 BPM, 4 pads & LED HOME sur le tempo), **Simon Says** (4 modes dont *Défi GamePad* avec **micro** « SOUFFLE ! » & **secousse** « SECOUE ! ») et **Tower Defense** (stratégie au stylet, 3 cartes, 4 tours améliorables, 15 vagues & Boss).
  - **HelioTrack S3 v3.0 PRO (`heliotrack_s3.wup`, privé `store = no`)** : pupitre SCADA / HMI industriel Wi-Fi pour **Solar Tracker Arduino Nano ESP32-S3-R8** (5 onglets : miroir **ST7920 128×64 matriciel** sans bordure zoomable **6× plein écran** au toucher, boussole solaire & horizon MPU-6050, **pilote vérins** homme-mort 400 ms + jauge courant INA226 4,5 A, **grapheur courbes temps réel 120 pts + export CSV**, **réglages Flash NVS + éditeur GPS Astro Lat/Lon + profils usine + carrousel + reboot**, **journal 20 événements & SMS Free Mobile**, **3 thèmes HMI Bleu/Ambre/Jour**, **verrouillage sécurité Pupitre**, **mode Kiosque 3 m**, **barres Wi-Fi + batterie GamePad**, **bandeau d'alarme dynamique** et **effets sonores 48 kHz**).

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
