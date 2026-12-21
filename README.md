<div align="center">

<img src="wup-homebrew-2.10.1/website/img/hero-gamepad-bootscreen.png" alt="Wii U GamePad affichant le Boot-Screen wup-homebrew v2.10.13" width="100%">

<br><br>

<h1>wup-homebrew — Édition FR Pro (Wii U GamePad)</h1>

<p>
  <strong>Écosystème complet pour transformer votre Wii U GamePad (WUP-010) en console portable autonome, manette/écran PC 60 FPS, pupitre de monitoring matériel et télécommande universelle — 100 % sans fil.</strong>
</p>

<p>
  <a href="https://github.com/ZelTroN-2k3/wup-homebrew/releases/latest">
    <img src="https://img.shields.io/badge/Release-v2.10.13-0096C8?style=for-the-badge&logo=github" alt="Release v2.10.13">
  </a>
  <a href="https://freelance-addons.net/wup/">
    <img src="https://img.shields.io/badge/Portail_%26_Store-freelance--addons.net%2Fwup-0ea5e9?style=for-the-badge&logo=googlechrome&logoColor=white" alt="Portail Web">
  </a>
  <img src="https://img.shields.io/badge/%2B_Store-40_Apps_%E2%80%A2_9_Dossiers-10b981?style=for-the-badge" alt="40 Apps 9 Dossiers">
  <img src="https://img.shields.io/badge/Windows-.NET_8_WPF_Pro-2563eb?style=for-the-badge&logo=windows&logoColor=white" alt="Windows .NET 8 WPF">
  <img src="https://img.shields.io/badge/Licence-GPL--3.0-6366f1?style=for-the-badge" alt="GPL-3.0">
</p>

<p>
  <a href="#-nouveautés-v21013">✨ Nouveautés</a> •
  <a href="#-aperçu-du-homebrew-menu">📸 Captures GamePad</a> •
  <a href="#-outils-pc-windows-pro">🖥 Outils PC Pro</a> •
  <a href="#-catalogue--store-40-applications--9-dossiers">🎮 40 Apps &amp; Store</a> •
  <a href="#-installation-2-méthodes-au-choix">🔧 Installation (2 méthodes)</a> •
  <a href="#-démarrage-rapide">🚀 Démarrage rapide</a>
</p>

</div>

---

## ✨ Nouveautés `v2.10.13`

- **Boot-Screen animé & personnalisable** : écran de démarrage moderne *« Wii U Homebrew »* (grand logo `U` anti-aliasé 4×4, halos concentriques, barre d'accent lumineuse et badge version) synchronisé avec le carillon sonore et la respiration progressive de la **LED HOME**, adapté au thème **Clair / Sombre** et aux **6 couleurs d'accent**.
- **Durée réglable & image perso `/config/boot.bmp`** : dans *Réglages › Apparence*, choisissez **`1 s / 2 s / 4 s / 6 s / Jusqu'à appui`**, lancez un **Aperçu** ou passez à tout moment (`A / B / + / - / HOME` ou tactile). Envoyez n'importe quelle image (PNG, JPG, WebP, BMP) depuis le nouvel onglet **Boot-Screen** de la Console Web locale (`http://<IP>`).
- **Homebrew Menu rapide et complet** (`472 Ko`, `468 Ko` de heap libre) : **9 dossiers colorés** avec pastilles de compteurs, **40 applications** prêtes dans le `+ Store`, Console Web HTTP/1.1 Keep-Alive (4 onglets), flash Wi-Fi `fcrc` (~19 s) et raccourcis directs **`-` (PC Stream Pro)** et **`TV` (TV Remote Pro)**.
- **3 logiciels Windows .NET 8 WPF Pro** : **[WUP Manager.exe](WUP%20Manager.exe)**, **[WUP PC Stream.exe](WUP%20PC%20Stream.exe)** (60 FPS DXGI + x264 AVX2 + audio WASAPI) et **[WUP PC Monitor.exe](WUP%20PC%20Monitor.exe)** (télémétrie PC temps réel UDP `28820`).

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

Trois applications natives Windows (**.NET 8 WPF**, exécutables autonomes) conçues sur mesure pour piloter, diffuser et surveiller votre PC depuis le Wii U GamePad sans aucun câble.

<table>
  <tr>
    <td width="33%" valign="top">
      <h3 align="center">WUP Manager.exe</h3>
      <p align="center"><sub>v1.2.0 • 5 Langues • Sombre/Clair + 6 Accents</sub></p>
      <img src="wup-homebrew-2.10.1/website/img/tools/wup-manager-fw.webp" alt="WUP Manager.exe — Firmware &amp; Mise à jour">
      <p><b>Centre de contrôle tout-en-un :</b> flash Wi-Fi ultra-rapide (<code>~19 s</code> via <code>fcrc</code>), Netloader <code>.wup</code> par glisser-déposer, explorateur FTP, sauvegarde <code>/save</code>, recompilation 1 clic, générateur Release + Store (<code>dist-web/</code>), émulateur <code>wup-emu</code> et outils câble UART.</p>
      <p align="center"><a href="https://freelance-addons.net/wup/wup-manager.html"><b>Voir les captures &amp; le guide →</b></a></p>
    </td>
    <td width="33%" valign="top">
      <h3 align="center">WUP PC Stream.exe Pro</h3>
      <p align="center"><sub>v2.0.0 • DXGI GPU + x264 AVX2 + WASAPI</sub></p>
      <img src="wup-homebrew-2.10.1/website/img/tools/wup-pc-stream-main.webp" alt="WUP PC Stream.exe Pro">
      <p><b>Streaming PC 60 FPS :</b> diffuse votre écran ou une fenêtre navigateur (jeux Web Laragon, Brave, Chrome, YouTube) en H.264 matériel 854×480 + audio 48 kHz, avec retour tactile absolu, 4 profils clavier, visualiseur live boutons/sticks, vibreur et curseur luminosité.</p>
      <p align="center"><a href="https://freelance-addons.net/wup/wup-pc-stream.html"><b>Voir les captures &amp; le guide →</b></a></p>
    </td>
    <td width="33%" valign="top">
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

## 🎮 Catalogue `+ Store` (40 Applications • 9 Dossiers)

Préconfiguré sur **`https://freelance-addons.net/wup/store`** — appuyez simplement sur **`+`** sur le GamePad pour parcourir les **9 dossiers** et installer en Wi-Fi.

<table>
  <tr>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/apps/doom/1.webp" alt="DOOM sur Wii U GamePad"><br>
      <sub><b>DOOM / Heretic / Wolf3D / Blake Stone</b><br>Portages Shareware OPL2 + double sticks</sub>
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
      <img src="wup-homebrew-2.10.1/website/img/freebox-fr.png" alt="TV Remote Free"><br>
      <sub><b>TV Remote Free v2.0.2</b><br>Freebox Delta/Révolution RUDP HID + mDNS</sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/app-heliotrack.png" alt="HelioTrack S3 PRO"><br>
      <sub><b>HelioTrack S3 v3.2 PRO</b><br>Pupitre SCADA Wi-Fi ESP32-S3</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/app-sysmon.png" alt="WUP System Monitor"><br>
      <sub><b>WUP System Monitor v1.1</b><br>3 profils batterie • Flash • Test LCD</sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/app-calcpro.png" alt="Calc Pro"><br>
      <sub><b>Calc Pro</b><br>Scientifique • Programmeur 32-bit • Élec</sub>
    </td>
    <td align="center" width="33%">
      <img src="wup-homebrew-2.10.1/website/img/app-piano.png" alt="Piano &amp; Synthé"><br>
      <sub><b>Piano &amp; Synthé tactile</b><br>2 octaves • 4 instruments • 48 kHz live</sub>
    </td>
  </tr>
</table>

<details>
<summary><b>Voir la liste complète des 40 applications classées dans les 9 dossiers</b></summary>

| Dossier | Nb | Applications incluses |
|---|---:|---|
| **Shareware** | 8 | **Duke Nukem 1** (16:9 60 FPS), **DOOM** (OPL2), **Heretic** (OPL2), **Wolfenstein 3D**, **Blake Stone**, **Raptor: Call of the Shadows**, **Commander Keen 4**, **Jazz Jackrabbit** |
| **Freeware** | 3 | **Tyrian 2000** (tactile + OPL2), **Prince of Persia** (SDLPoP), **Micropolis Pro v2.0** (SimCity Classic modernisé) |
| **Games** | 5 | **Fruit Ninja** (tactile + gyro), **Mini Golf** (9 parcours), **Air Hockey 2J & Pong**, **Rhythm Pad** (48 kHz + LED tempo), **Tower Defense** (15 vagues) |
| **Mini-games** | 11 | **2048**, **Casse-Briques**, **Démineur**, **Flappy Pad**, **Puissance 4 & Morpion**, **Simon Says** (micro + secousse), **Snake**, **Space Invaders**, **Sudoku**, **Tetris**, **Tilt Maze** |
| **Utilities** | 6 | **PC Stream Pro**, **Moonlight**, **TV Remote Pro**, **TV Remote Free** (Freebox HID), **Horloge de bureau** (météo HTTPS), **HelioTrack S3 PRO** (SCADA ESP32-S3) |
| **Softwares** | 2 | **RetroArch 1.19.1** (cœurs dynamiques **Gambatte** GB/GBC &amp; **QuickNES** NES), **Calc Pro** |
| **System** | 2 | **PC Monitor Pro** (performances PC en direct), **WUP System Monitor v1.1** (batterie, Flash 8 Mo, test LCD, capteurs 9 axes) |
| **Multimedia** | 2 | **Piano & Synthé tactile** (oscilloscope 48 kHz), **Sketchpad** (dessin au stylet + export BMP) |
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

> 📖 Retrouvez le guide pas à pas complet + le tutoriel interactif iFixit (#57150) dans **[guide_d_installation_wup_homebrew_via_uart.md](guide_d_installation_wup_homebrew_via_uart.md)** et sur **[freelance-addons.net/wup/install.html](https://freelance-addons.net/wup/install.html#uart-mod)**.

---

## 📁 Structure du dépôt

| Dossier / Fichier | Description |
|---|---|
| **[`wup-homebrew-2.10.1/`](wup-homebrew-2.10.1/)** | Code source du firmware, du kernel ARM9, de `libwup`, du Homebrew Menu (`menu/`), des 40 apps (`apps/`, `wup-moonlight/`, `wup-retroarch/`), de l'émulateur `wup-emu` et du site vitrine multilingue (`website/`) |
| **[`WUP Manager.exe`](WUP%20Manager.exe)** / **[`wup-manager/`](wup-manager/)** | Utilitaire Windows .NET 8 WPF tout-en-un (flash Wi-Fi &amp; UART, Netloader, FTP, recompilation, OTA, émulateur) |
| **[`WUP PC Stream.exe`](WUP%20PC%20Stream.exe)** / **[`wup-pc-stream/`](wup-pc-stream/)** | Streamer PC 60 FPS (DXGI D3D11 + x264 AVX2 + audio WASAPI 48 kHz + retour tactile/clavier) |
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
