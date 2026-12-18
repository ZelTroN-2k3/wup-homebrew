# Où modifier le code et comment recompiler

Tout le code source de **wup-homebrew 2.10.1** (licence GPL-3.0) et de **WUP Manager** est modifiable et recompilable directement sous Windows.

---

## 1. Dossiers clés & commandes de recompilation

| Ce que vous voulez modifier | Dossier / fichiers | Commande de recompilation (PowerShell) |
|---|---|---|
| **Homebrew Menu** (UI, thèmes, tactile, NFC, caméra, Menu rapide, explorateur, Wi-Fi, HTTP Keep-Alive, Releases OTA, Store, flash PC) | `wup-homebrew-2.10.1/menu/app/` & `menu/common/` (`ui.c`, `main.c`, `remote.c`, `httpd.c`, `dbgsrv.c`, `ftpd.c`, `release.c`, `catalog.c`, `config.h`…) | Dans `wup-homebrew-2.10.1\menu` :<br>`python ..\libwup\tools\wupbuild.py app` *(matériel)*<br>`python tools\build_emu_menu.py` *(émulateur)* |
| **Site statique Releases + App Store** (`freelance-addons.net/wup/`) | `build_store_and_release.py`, `releases_notes.json`, `releases/` | Double-clic sur **`generer_store_release.bat`** *(génère `dist-web/`)* |
| **Applications `.wup` dédiées** (13 apps : `Sketchpad`, `Horloge Bureau`, `Piano Synthé`, `2048`, `Démineur`, `Tetris`, `Snake`, `Tilt Maze`, `Casse-Briques`, `Puissance 4 & Morpion`, `Sudoku`, `Space Invaders`, `Flappy Pad`) | `wup-homebrew-2.10.1/apps/<nom>/` (`main.c`, `app.cfg`, `icon.png`, `common/sfx.h`) | Dans `wup-homebrew-2.10.1\libwup` :<br>`python tools\wupbuild.py ..\apps\<nom>`<br>*(puis copier `build\apps\*.wup` vers `App-Wup\`)* |
| **Utilitaire Windows `WUP Manager.exe`** | `wup-manager/` (`MainWindow.xaml/.cs`, `ConfigWindow`, `HelpWindow`, `InfoWindow`, `Services/`) | Dans `wup-manager` :<br>`dotnet publish WupManager.csproj -c Release -r win-x64 --no-self-contained -p:PublishSingleFile=true -p:_RequiresILLinkPack=false -o publish`<br>`Copy-Item "publish\WUP Manager.exe" "..\WUP Manager.exe" -Force` |
| **Kernel / pilotes matériels** | `wup-homebrew-2.10.1/kernel/src/` | Recompilation de `kernel\build\kernel.bin` via `clang` / `ld.lld` |
| **SDK / runtime `libwup`** | `wup-homebrew-2.10.1/libwup/src/` | Recompilé automatiquement par `wupbuild.py` |
| **Early hook** (démarrage / Autoboot) | `wup-homebrew-2.10.1/menu/boot/early.c` | Compilé automatiquement par `mkflash.py` / `install.py` |

> **Note importante** : si vous modifiez l'interface entre le kernel et `libwup` (`libwup/include/wupk.h`), il faut toujours recompiler et flasher le kernel et le menu ensemble. De même, `sizeof(config_t)` dans `menu/app/config.h` doit rester fixé à **76 octets**.

---

## 2. Tester sur PC sans flasher : l'émulateur `wup-emu`

L'émulateur natif Windows est déjà compilé dans `wup-homebrew-2.10.1\build-vs2022\emulator\Release\wup-emu.exe`.

- **Lancement rapide** : double-cliquez sur **`lancer_emulateur.bat`** (ou cliquez sur **Lancer wup-emu** dans `WUP Manager.exe`).
- **Tester une app `.wup` directement** :
  ```powershell
  cd wup-homebrew-2.10.1\emulator
  ..\build-vs2022\emulator\Release\wup-emu.exe --flash emu_flash.bin --kernel ..\kernel\build\kernel.bin --menu ..\libwup\build\apps\2048_gamepad.wup
  ```
- **Contrôles** : souris = écran tactile, flèches = D-pad, `X` = bouton A, `F12` = capture d'écran, mode `--headless --screenshot out.bmp` pour les captures automatisées.
- **Limites de l'émulateur** : parfait pour l'UI LVGL, les menus, le tactile, le stockage littlefs et les apps `.wup` ; le vrai Wi-Fi 5 GHz (HTTP/FTP/Météo), le NFC, l'infrarouge, la caméra et le micro nécessitent le GamePad réel.

---

## 3. Déployer sur votre GamePad réel

- **Mettre à jour le firmware (~19 s via Wi-Fi)** :
  1. Sur le GamePad : **Réglages › Système › Recevoir une mise à jour PC**.
  2. Sur PC : lancez **`WUP Manager.exe`** → **Flasher le GamePad (Wi-Fi)** *(recompilation 1 clic disponible directement dans l'application)*.
- **Installer des `.wup` ou transférer des fichiers** :
  - Ouvrez **`http://<IP-du-GamePad>`** (ex. `http://192.168.1.7`) dans n'importe quel navigateur PC ou smartphone et glissez-déposez vos `.wup` depuis `App-Wup/`.
  - Ou utilisez les onglets **Netloader** / **FTP** de **`WUP Manager.exe`**.
