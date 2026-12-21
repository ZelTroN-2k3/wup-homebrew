<div align="center">

<img src="wup-homebrew-2.10.1/website/img/hero-gamepad-bootscreen.png" alt="Wii U GamePad affichant le Boot-Screen wup-homebrew v2.10.16" width="100%">

<br><br>

<h1>wup-homebrew — Édition FR Pro (Wii U GamePad)</h1>

<p>
  <strong>Écosystème complet pour transformer votre Wii U GamePad (WUP-010) en console portable autonome, manette/écran PC 60 FPS, pupitre de monitoring matériel et télécommande universelle — 100 % sans fil.</strong>
</p>

<p>
  <a href="https://github.com/ZelTroN-2k3/wup-homebrew/releases/latest">
    <img src="https://img.shields.io/badge/Release-v2.10.16-0096C8?style=for-the-badge&logo=github" alt="Release v2.10.16">
  </a>
  <a href="https://freelance-addons.net/wup/">
    <img src="https://img.shields.io/badge/Portail_%26_Store-freelance--addons.net%2Fwup-0ea5e9?style=for-the-badge&logo=googlechrome&logoColor=white" alt="Portail Web">
  </a>
  <img src="https://img.shields.io/badge/%2B_Store-47_Apps_%E2%80%A2_9_Dossiers-10b981?style=for-the-badge" alt="47 Apps 9 Dossiers">
  <img src="https://img.shields.io/badge/Windows-.NET_8_WPF_Pro-2563eb?style=for-the-badge&logo=windows&logoColor=white" alt="Windows .NET 8 WPF">
  <img src="https://img.shields.io/badge/Licence-GPL--3.0-6366f1?style=for-the-badge" alt="GPL-3.0">
</p>

<p>
  <a href="#-nouveautés-v21016">✨ Nouveautés</a> •
  <a href="#-aperçu-du-homebrew-menu">📸 Captures GamePad</a> •
  <a href="#-outils-pc-windows-pro">🖥 Outils PC Pro</a> •
  <a href="#-catalogue--store-47-applications--9-dossiers">🎮 47 Apps &amp; Store</a> •
  <a href="#-installation-2-méthodes-au-choix">🔧 Installation (2 méthodes)</a> •
  <a href="#-démarrage-rapide">🚀 Démarrage rapide</a>
</p>

</div>

---

## ✨ Nouveautés `v2.10.16`

- **🎮 WUP Multi-Emu Pro (remplace RetroArch — 1 seul `.wup`, 5 consoles à 60 FPS !)** : émulateur multi-consoles tout-en-un ultra-simple qui embarque et extrait automatiquement ses 4 cœurs libretro ARM9 (**NES / Famicom**, **Game Boy / GBC**, **Sega Master System**, **Game Gear**, **PC Engine / TurboGrafx-16**) dès le premier lancement ! Interface moderne 16-bit Wii U tactile en **5 langues** (`FR / EN / IT / ES / DE`), 6 onglets de consoles, support natif des ROMs `.zip`, rendu jeu 8-bit paletté write-through 60 FPS (`wup_screen8()` + LUT RGB565 + blitter 32-bit RLE), audio 48 kHz fluide à régulation dynamique de débit et menu pause tactile instantané. *Copiez simplement vos ROMs dans `/apps/multiemu/roms/` !*
- **🕹 WUP Pinball Pro (Flipper Arcade 60 FPS)** : physique 240 Hz, gâchettes `L/ZL` &amp; `R/ZR`, vibreur calibré sur chaque bumper, secousse physique **« Tilt »** au gyroscope/accéléromètre, **Multiball 3 billes**, 3 thèmes (`Cyber Neon`, `Wii U Cosmic`, `Retro Gold`), effets sonores polyphoniques 48 kHz 0-division et sauvegarde Top 3 High-Scores.
- **♟ Échecs &amp; Dames Pro** : suite tactique tactile au stylet + Croix/Stick, règles complètes **Échecs FIDE** (roque, prise en passant, promotion) &amp; **Dames 8×8** (rafles en chaîne, dames volantes), IA Alpha-Beta sur **3 niveaux** (*Débutant / Club / Maître*), **mode 2 joueurs face à face** sur le même GamePad (plateau rotatif automatique 180°), 3 thèmes et sauvegarde automatique sur Flash.
- **👾 Hexen: Beyond Heretic** : portage natif du FPS Dark Fantasy culte (suite d'Heretic), 3 classes jouables (*Combattant / Clerc / Mage*), double sticks analogiques, musique OPL2 48 kHz, moteur optimisé en RAM étendue `large = yes` et pack Shareware `hexen1.pak` inclus.
- **Catalogue `+ Store` enrichi à 47 applications (141 captures 854×480)** + classement automatique dans les 9 dossiers du Homebrew Menu (`v2.10.16`) et toujours les 4 styles de **Boot-Screen animés**, la **Capture Web `/api/screenshot`** et le **Mode Manette Xbox 360 (ViGEm)** !

---

## 📸 Aperçu du Homebrew Menu

<table>
  <tr>
    <td align="center" width="50%">
      <img src="wup-homebrew-2.10.1/website/img/home-folders.png" alt="Homebrew Menu — Vue 9 Dossiers"><br>
      <sub><b>Vue 9 Dossiers colorés</b> • Icônes dédiées &amp; pastilles de compteurs (<code>ZR</code>)</sub>
    </td>
    <td align="center" width="50%">
      <img src="wup-homebrew-2.10.1/website/img/home-grid.png" alt="Homebrew Menu — Vue Grille"><br>
      <sub><b>Vue Grille / Liste</b> • 100 % bilingue FR/EN, tactile &amp; clavier AZERTY</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="wup-homebrew-2.10.1/website/img/pcstream-dark.png" alt="PC Stream Pro sur GamePad"><br>
      <sub><b>PC Stream Pro (<code>-</code>)</b> • Streaming H.264 60 FPS &amp; menu HOME tactile FR</sub>
    </td>
    <td align="center" width="50%">
      <img src="wup-homebrew-2.10.1/website/img/settings-fr.png" alt="Réglages Homebrew Menu"><br>
      <sub><b>Réglages complets</b> • Dual-Boot, OTA Releases, Wi-Fi multi-profils &amp; Diag matériel</sub>
    </td>
  </tr>
</table>

---

## 🖥 Outils PC Windows Pro

Quatre applications natives Windows (**.NET 8 WPF**, exécutables autonomes) conçues sur mesure pour piloter, diffuser, automatiser et surveiller votre PC depuis le Wii U GamePad sans aucun câble.

<table>
  <tr>
    <td width="50%" valign="top">
      <h3 align="center">WUP Manager.exe</h3>
      <p align="center"><sub>v1.2.0 • 5 Langues • Sombre/Clair + 6 Accents</sub></p>
      <img src="wup-homebrew-2.10.1/website/img/tools/wup-manager-fw.webp" alt="WUP Manager.exe — Firmware &amp; Mise à jour">
      <p><b>Centre de contrôle tout-en-un :</b> flash Wi-Fi ultra-rapide (<code>~19 s</code> via <code>fcrc</code>), Netloader <code>.wup</code> par glisser-déposer, explorateur FTP, sauvegarde <code>/save</code>, recompilation 1 clic, générateur Release + Store (<code>dist-web/</code>), émulateur <code>wup-emu</code> et outils câble UART.</p>
      <p align="center"><a href="https://freelance-addons.net/wup/wup-manager.html"><b>Voir les captures &amp; le guide →</b></a></p>
    </td>
    <td width="50%" valign="top">
      <h3 align="center">WUP PC Stream.exe Pro</h3>
      <p align="center"><sub>v2.1.0 • DXGI GPU + x264 AVX2 + WASAPI + Xbox 360 ViGEm</sub></p>
      <img src="wup-homebrew-2.10.1/website/img/tools/wup-pc-stream-main.webp" alt="WUP PC Stream.exe Pro v2.1">
      <p><b>Streaming PC 60 FPS &amp; Manette Xbox 360 :</b> diffuse votre écran ou une fenêtre de jeu en H.264 854×480 + audio 48 kHz, avec <b>mode vraie manette Xbox 360 (ViGEm/XInput + vibration)</b> pour Steam, 4 profils clavier/souris, tactile absolu et visualiseur live.</p>
      <p align="center"><a href="https://freelance-addons.net/wup/wup-pc-stream.html"><b>Voir les captures &amp; le guide →</b></a></p>
    </td>
  </tr>
  <tr>
    <td width="50%" valign="top">
      <h3 align="center">WUP Stream Deck Pro.exe</h3>
      <p align="center"><sub>v1.0.0 • Macro Pad UDP 28825 • 15 Touches × 4 Pages</sub></p>
      <img src="wup-homebrew-2.10.1/website/img/tools/wup-stream-deck-main.webp" alt="WUP Stream Deck Pro.exe">
      <p><b>Macro Pad PC tactile sans fil :</b> 60 touches personnalisables en direct (OBS Studio, Audio/Médias, Dev &amp; Laragon, Windows) avec éditeur visuel 5×3, 20 icônes, 6 types d'actions (Hotkey, Media, Program, URL, Text, System) et volume Windows live.</p>
      <p align="center"><a href="https://freelance-addons.net/wup/wup-stream-deck.html"><b>Voir les captures &amp; le guide →</b></a></p>
    </td>
    <td width="50%" valign="top">
      <h3 align="center">WUP PC Monitor.exe Pro</h3>
      <p align="center"><sub>v1.0.0 • Agent UDP 28820 • Barre des tâches</sub></p>
      <img src="wup-homebrew-2.10.1/website/img/tools/wup-pc-monitor-dark.webp" alt="WUP PC Monitor.exe Pro">
      <p><b>Moniteur matériel temps réel :</b> transforme le GamePad posé sur son socle en tableau de bord PC (CPU &amp; jusqu'à 32 cœurs, GPU VRAM/°C/ventilo, RAM, Disques, Réseau DL/UL, Top 8 processus) avec découverte LAN auto et alerte LED HOME.</p>
      <p align="center"><a href="https://freelance-addons.net/wup/wup-pc-monitor.html"><b>Voir les captures &amp; le guide →</b></a></p>
    </td>
  </tr>
</table>

<details>
<summary><b>Voir plus de captures des outils PC (FTP/Netloader, Testeur Contrôles Live, PC Monitor sur GamePad)</b></summary>
<br>
<table>
  <tr>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/tools/wup-manager-apps.webp" alt="WUP Manager — Netloader &amp; FTP"><br>
      <sub><b>WUP Manager</b> — Netloader &amp; Explorateur FTP</sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/tools/wup-pc-stream-controls.webp" alt="WUP PC Stream — Contrôles &amp; Testeur Live"><br>
      <sub><b>WUP PC Stream</b> — Contrôles &amp; Testeur Live</sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/apps/pc_monitor_pro/1.webp" alt="PC Monitor Pro sur Wii U GamePad"><br>
      <sub><b>PC Monitor Pro</b> — Rendu live sur le GamePad</sub>
    </td>
  </tr>
</table>
</details>

---

## 🎮 Catalogue `+ Store` (47 Applications • 9 Dossiers)

Préconfiguré sur **`https://freelance-addons.net/wup/store`** — appuyez simplement sur **`+`** sur le GamePad pour parcourir les **9 dossiers** et installer en Wi-Fi (141 captures réelles 854×480).

<table>
  <tr>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/apps/wup_multi_emu_pro/1.webp" alt="WUP Multi-Emu Pro sur Wii U GamePad"><br>
      <sub><b>WUP Multi-Emu Pro</b><br>5 consoles 60 FPS • 1 seul .wup • 5 langues</sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/apps/wup_pinball_pro/2.webp" alt="WUP Pinball Pro sur Wii U GamePad"><br>
      <sub><b>WUP Pinball Pro</b><br>Flipper 60 FPS • Vibreur &amp; Tilt Gyro</sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/apps/echecs_dames_pro/3.webp" alt="Échecs &amp; Dames Pro sur Wii U GamePad"><br>
      <sub><b>Échecs &amp; Dames Pro</b><br>Tactile • IA 3 niveaux • Mode 2J Rotatif</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/apps/hexen/2.webp" alt="Hexen sur Wii U GamePad"><br>
      <sub><b>Hexen / DOOM / Heretic / Wolf3D</b><br>Portages Shareware OPL2 + double sticks</sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/apps/duke_nukem_1/1.webp" alt="Duke Nukem 1 sur Wii U GamePad"><br>
      <sub><b>Duke Nukem 1 (1991)</b><br>16:9 Widescreen 60 FPS • QuickSave/Load</sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/app-micropolis.png" alt="Micropolis Pro v2.0"><br>
      <sub><b>Micropolis Pro v2.0</b><br>SimCity Classic • Jour/Nuit &amp; Météo</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/remote-fr.png" alt="TV Remote Pro"><br>
      <sub><b>TV Remote Pro (<code>TV</code>)</b><br>29 appareils IR • 6 macros • TV-B-Gone</sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/apps/smart_home_pro/1.webp" alt="Smart Home Pro"><br>
      <sub><b>Smart Home Pro</b><br>Météo 5j • Home Assistant / MQTT / ESP32</sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/app-heliotrack.png" alt="HelioTrack S3 PRO"><br>
      <sub><b>HelioTrack S3 v3.2 PRO</b><br>Pupitre SCADA Wi-Fi ESP32-S3</sub>
    </td>
  </tr>
</table>

<details>
<summary><b>Voir la liste complète des 47 applications classées dans les 9 dossiers</b></summary>

| Dossier | Nb | Applications incluses |
|---|---:|---|
| **Shareware** | 9 | **Hexen: Beyond Heretic** (OPL2 + `hexen1.pak`), **Duke Nukem 1** (16:9 60 FPS), **DOOM** (OPL2), **Heretic** (OPL2), **Wolfenstein 3D**, **Blake Stone**, **Raptor: Call of the Shadows**, **Commander Keen 4**, **Jazz Jackrabbit** |
| **Freeware** | 3 | **Tyrian 2000** (tactile + OPL2), **Prince of Persia** (SDLPoP), **Micropolis Pro v2.0** (SimCity Classic modernisé) |
| **Games** | 8 | **WUP Multi-Emu Pro** (5 consoles 60 FPS : NES, GB/GBC, SMS, GG, PC Engine — 1 seul `.wup`, 5 langues), **WUP Pinball Pro** (Flipper 60 FPS, vibreur, Tilt gyro, Multiball x3), **Échecs &amp; Dames Pro** (tactile, IA 3 niveaux, 2J rotatif), **Fruit Ninja** (tactile + gyro), **Mini Golf** (9 parcours), **Air Hockey 2J &amp; Pong**, **Rhythm Pad** (48 kHz + LED tempo), **Tower Defense** (15 vagues) |
| **Mini-games** | 11 | **2048**, **Casse-Briques**, **Démineur**, **Flappy Pad**, **Puissance 4 &amp; Morpion**, **Simon Says** (micro + secousse), **Snake**, **Space Invaders**, **Sudoku**, **Tetris**, **Tilt Maze** |
| **Utilities** | 9 | **Smart Home Pro** (Météo 5j Open-Meteo HTTPS + 12 tuiles HTTP/HA/MQTT/ESP32 + Mode Nuit), **WUP Stream Deck Pro** (Macro Pad PC sans fil 15 touches × 4 pages + `WUP Stream Deck Pro.exe`), **NFC Studio Pro** (inspecteur NFC-A, NDEF URL/Wi-Fi/Texte, hexa par pages, coffre `/nfc/`, Amiibo &amp; Démo), **PC Stream Pro**, **Moonlight**, **TV Remote Pro**, **TV Remote Free** (Freebox HID), **Horloge de bureau**, **HelioTrack S3 PRO** (SCADA ESP32-S3) |
| **Softwares** | 1 | **Calc Pro** (Scientifique, Programmeur 32-bit, Électronique) |
| **System** | 2 | **PC Monitor Pro** (performances PC en direct), **WUP System Monitor v1.1** (batterie, Flash 8 Mo, test LCD, capteurs 9 axes) |
| **Multimedia** | 3 | **WUP Web Radio** (station Wi-Fi MP3 48 kHz fixe-point Helix, 16 stations FR/Electro/Lo-Fi/Jazz + URL perso, ICY &amp; égaliseur 16 bandes), **Piano &amp; Synthé tactile** (oscilloscope 48 kHz), **Sketchpad** (dessin au stylet + export BMP) |
| **Dev-Tools** | 1 | **Net Sensor Lab** (scanner LAN `/24`, ping/TCP, oscilloscope micro 48 kHz, niveau 2D &amp; traceur IMU) |

</details>

---

## 🔧 Installation (2 méthodes au choix)

Deux façons d'installer **wup-homebrew** en dual-boot sécurisé sur votre Wii U GamePad — puis toutes les mises à jour suivantes se font **100 % en Wi-Fi** (OTA ou `WUP Manager.exe`).

<table>
  <tr>
    <td width="50%" valign="top">
      <h3 align="center">Méthode 1 • Avec console Wii U</h3>
      <p align="center"><sub>Aroma / Tiramisu 5.5.x • Carte SD • Sans soudure (~2 min)</sub></p>
      <p align="center"><img src="wup-homebrew-2.10.1/website/img/method1-wiiu.svg" alt="Méthode 1 — Carte SD + Console Wii U communiquant avec le GamePad"></p>
      <p><b>Installation logicielle rapide :</b> copiez <code>homebrew_menu_installer.wuhb</code> dans <code>sd:/wiiu/apps/</code>, lancez <b>Install</b> depuis la Wii U, puis allumez le GamePad en maintenant <b>A</b>.</p>
      <p align="center"><a href="https://freelance-addons.net/wup/install.html#method-wiiu"><b>Guide complet Méthode 1 →</b></a></p>
    </td>
    <td width="50%" valign="top">
      <h3 align="center">Méthode 2 • Sans console Wii U (Matériel)</h3>
      <p align="center"><sub>CH340G 2,8 V • Pont 1 kΩ / 3,3 kΩ • Dump Flash 32 Mio</sub></p>
      <p align="center"><img src="wup-homebrew-2.10.1/website/img/method2-no-wiiu.svg" alt="Méthode 2 — Sans console Wii U ni carte SD, flash direct UART"></p>
      <p><b>Installation matérielle autonome :</b> démontage, soudures plates sur les 5 pads UART, adaptation <b>2,8 V</b> (<code>2,753 V</code> mesurés), sauvegarde intégrale <b>32 Mio</b> + EEPROM et flash CFW vérifié.</p>
      <p align="center"><a href="https://freelance-addons.net/wup/install.html#uart-mod"><b>Guide matériel complet Méthode 2 →</b></a></p>
    </td>
  </tr>
</table>

### Méthode 1 — Installation logicielle via console Wii U (Aroma / Tiramisu)

<p align="center">
  <img src="wup-homebrew-2.10.1/website/img/wiiu-install-flow.svg" alt="Schéma d'installation initiale via console Wii U (Aroma / Tiramisu)" width="100%">
</p>

1. **Copier l'installeur sur la carte SD** : placez `homebrew_menu_installer.wuhb` dans `sd:/wiiu/apps/` *(supprimez d'abord une ancienne v1 si elle était installée)*.
2. **Lancer depuis la Wii U** : choisissez **Install** puis appuyez sur **`A`** (le firmware s'écrit sur la banque secondaire et ne bascule qu'après vérification CRC-32 complète).
3. **Premier démarrage** : éteignez le GamePad, rallumez-le en maintenant **`A`** pour lancer le **Boot-Screen & Homebrew Menu**, puis configurez votre **Wi-Fi 5 GHz** dans *Réglages › Réseau*.

<table>
  <tr>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/install-step1-sd.svg" alt="Étape 1 — Carte SD Wii U"><br>
      <sub><b>1. Carte SD</b> • <code>sd:/wiiu/apps/</code></sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/install-step2-installer.svg" alt="Étape 2 — Installeur Wii U"><br>
      <sub><b>2. Installeur Wii U</b> • <code>Install + [A]</code></sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/install-step3-boot-a.webp" alt="Étape 3 — Maintenir A au démarrage"><br>
      <sub><b>3. Maintenir [A]</b> • Boot-Screen &amp; Wi-Fi</sub>
    </td>
  </tr>
</table>

### Méthode 2 — Installation matérielle UART (sans console Wii U)

Installation réalisée directement sur un Wii U GamePad autonome (WUP-010) sans console Wii U : démontage, soudures plates sur les 5 pads UART (`P14` / `TP128`), adaptation logique **2,8 V** via pont diviseur **`1 kΩ / 3,3 kΩ`** (`3,653 V → 2,753 V` mesurés, test loopback 16 Ko `0` erreur), sauvegarde intégrale Flash **32 Mio** + EEPROM UIC, puis flash dual-boot vérifié par CRC-32.

<table>
  <tr>
    <td align="center" width="50%">
      <img src="wup-homebrew-2.10.1/website/img/uart-schematic.svg" alt="Schéma montage UART 2,8 V CH340G"><br>
      <sub><b>Schéma d'adaptation 2,8 V</b> • CH340G + pont diviseur 1 kΩ / 3,3 kΩ</sub>
    </td>
    <td align="center" width="50%">
      <img src="wup-homebrew-2.10.1/website/img/drc-20-bottom.jpg" alt="Carte mère Wii U GamePad DRC-20"><br>
      <sub><b>Carte mère GamePad (DRC-20)</b> • Repérage P14 / TP128</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="wup-homebrew-2.10.1/website/img/uart-pads-back.jpg" alt="Pads UART sous la batterie"><br>
      <sub><b>Pads UART 1 à 4</b> • Accès sous la batterie</sub>
    </td>
    <td align="center" width="50%">
      <img src="wup-homebrew-2.10.1/website/img/uart-ch340g.jpg" alt="Adaptateur USB-TTL CH340G"><br>
      <sub><b>Interface USB-TTL CH340G</b> • Cavalier 3V3 ↔ VCC</sub>
    </td>
  </tr>
</table>

> 📖 Retrouvez le guide pas à pas complet + le tutoriel interactif iFixit (#57150) sur **[freelance-addons.net/wup/install.html](https://freelance-addons.net/wup/install.html#uart-mod)**.

---

## 📁 Structure du dépôt

| Dossier / Fichier | Description |
|---|---|
| **[`wup-homebrew-2.10.1/`](wup-homebrew-2.10.1/)** | Code source du firmware, du kernel ARM9, de `libwup`, du Homebrew Menu (`menu/`), des 47 apps (`apps/`, `wup-moonlight/`, cœurs libretro), de l'émulateur `wup-emu` et du site vitrine multilingue (`website/`) |
| **[`WUP Manager.exe`](WUP%20Manager.exe)** / **[`wup-manager/`](wup-manager/)** | Utilitaire Windows .NET 8 WPF tout-en-un (flash Wi-Fi &amp; UART, Netloader, FTP, recompilation, OTA, émulateur) |
| **[`WUP PC Stream.exe`](WUP%20PC%20Stream.exe)** / **[`wup-pc-stream/`](wup-pc-stream/)** | Streamer PC 60 FPS (DXGI D3D11 + x264 AVX2 + audio WASAPI 48 kHz + manette Xbox 360 ViGEm + tactile/clavier) |
| **[`WUP Stream Deck Pro.exe`](WUP%20Stream%20Deck%20Pro.exe)** / **[`wup-stream-deck/`](wup-stream-deck/)** | Macro Pad PC tactile sans fil UDP `28825` (15 touches × 4 pages, OBS/Audio/Dev/Windows) |
| **[`WUP PC Monitor.exe`](WUP%20PC%20Monitor.exe)** / **[`wup-pc-monitor/`](wup-pc-monitor/)** | Agent Windows temps réel UDP `28820` pour `PC Monitor Pro` sur le GamePad |
| **[`App-Wup/`](App-Wup/)** | Binaires `.wup` précompilés prêts à installer par Web HTTP / FTP / Netloader |
| **[`build_store_and_release.py`](build_store_and_release.py)** | Générateur 1 clic du portail statique `dist-web/` (`releases.json`, `store/repo.json`, ZIPs MD5, site 5 langues) |
| **[`releases_notes.json`](releases_notes.json)** | Historique complet des notes de version OTA |
| **[`lancer_emulateur.bat`](lancer_emulateur.bat)** | Lance rapidement l'émulateur `wup-emu` sur PC avec synchronisation automatique des apps |

---

## 🚀 Démarrage rapide

1. **Téléchargez la dernière Release** sur **[GitHub Releases](https://github.com/ZelTroN-2k3/wup-homebrew/releases/latest)** ou mettez à jour directement en OTA depuis le GamePad (*Réglages › Système › Mise à jour logicielle*).
2. **Lancez [`WUP Manager.exe`](WUP%20Manager.exe)** puis cliquez sur **Connecter** : l'icône `>_` s'allume dans la barre supérieure du GamePad.
3. **Pour flasher une mise à jour en Wi-Fi (~19 s)** : ouvrez *Réglages › Système › Recevoir une mise à jour PC* sur le GamePad, puis cliquez sur **Flasher le GamePad (Wi-Fi)** dans `WUP Manager.exe`.
4. **Pour diffuser votre PC en 60 FPS** : appuyez sur **`-`** (*Stream*) sur le GamePad et cliquez sur **📡 PC Stream** dans `WUP Manager.exe` (ou lancez [`WUP PC Stream.exe`](WUP%20PC%20Stream.exe)).
5. **Pour surveiller votre PC en direct** : ouvrez **PC Monitor Pro** sur le GamePad et lancez [`WUP PC Monitor.exe`](WUP%20PC%20Monitor.exe).
6. **Depuis votre navigateur (PC ou mobile)** : ouvrez **`http://<IP-du-GamePad>`** pour gérer vos apps &amp; dossiers, installer des `.wup`, changer votre **Boot-Screen (`/config/boot.bmp`)** ou explorer la Flash.

---

<div align="center">
  <sub>Logiciel libre sous licence <b>GPL-3.0-or-later</b> • Édition personnalisée FR maintenue par <a href="https://github.com/ZelTroN-2k3"><b>ZelTroN-2k3</b></a> • Basé sur <a href="https://github.com/ravensclawx/wup-homebrew">ravensclawx/wup-homebrew</a> • Projet non officiel, non affilié à Nintendo.</sub>
</div>
