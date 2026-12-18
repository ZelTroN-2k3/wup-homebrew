# Guide complet : Installer wup-homebrew sur un GamePad Wii U sans console (via UART)

Ce guide explique comment installer **wup-homebrew v2.10.1** (`ravensclawx/wup-homebrew`) en dual-boot sur un GamePad Wii U (modèle WUP-010) **sans posséder de console Wii U**, en utilisant l'interface de débogage **UART** accessible sous la batterie.

Une fois installé, le GamePad conserve son firmware d'origine (démarrage normal) et démarre sur le **Homebrew Menu** autonome (en maintenant **A** au démarrage) capable de se connecter à votre Wi-Fi domestique, d'installer des applications via un App Store intégré (Moonlight, RetroArch, Doom, etc.), d'utiliser **Stream** (Cemu, melonDS, Azahar) et de se mettre à jour sans câble.

---

## 1. Prérequis

### Matériel
* **Un GamePad Wii U (WUP-010)** avec son **chargeur secteur** (fortement recommandé pendant le dump et le flash) ou une batterie chargée à 100 %.
* **Un adaptateur USB-UART** (ex. FTDI FT232RL ou CP2102) fonctionnant en **3.3 V** (ou idéalement doté d'une broche `VCCIO` externe).
* **Une résistance de 1 kΩ** (recommandée/sécuritaire si l'adaptateur est fixe en 3.3 V).
* **Un fer à souder à pointe fine**, de l'étain et du fil fin (ex. fil Kynar / 30 AWG).
* *(Recommandé)* Un petit bouton poussoir momentané ou un cavalier (*jumper*) entre le **pad 2** et la masse (**GND**).
* Un tournevis cruciforme (pour retirer le cache batterie).

### Logiciel (PC Windows — déjà préparé dans ce dossier)
* **Python 3** avec `pyserial` et `Pillow` (installés).
* **LLVM pour Windows** (`clang`, `ld.lld`, `llvm-objcopy`, `llvm-ar`) + `meson` et `ninja` (installés — nécessaires à `mkflash.py` pour compiler le *early hook* `boot/early.c`, et pour recompiler le kernel ou le menu si besoin).
* **Sources et binaires prêts dans `wup-homebrew-2.10.1\` :**
  * Kernel compilé : `wup-homebrew-2.10.1\kernel\build\kernel.bin`
  * Homebrew Menu compilé : `wup-homebrew-2.10.1\menu\build\apps\homebrew_menu.wup`

---

## 2. Avertissements de sécurité (À lire avant de commencer)

> **ATTENTION — Tension logique 2.8 V :**
> * N'utilisez **JAMAIS** un adaptateur USB-UART configuré en **5 V**, et ne branchez **JAMAIS** le 3.3 V ou le 5 V de l'adaptateur sur le pad 4 (2.8 V), au risque de détruire définitivement le GamePad.
> * Le GamePad utilise une logique en **2.8 V** :
>   * **Adaptateur avec broche `VCCIO` :** alimentez-la directement depuis le **pad 4** du GamePad (2.8 V).
>   * **Adaptateur fixe en 3.3 V :** placez une **résistance de 1 kΩ en série** sur la ligne `TX (adaptateur) → RXD / Pad 1 (GamePad)` pour limiter le courant et protéger la puce.

> **ATTENTION — Firmware supporté :**
> * Seul le dernier firmware officiel Nintendo **LVC rev 7677** (`NR4_12_20140805_release`) est supporté. `gamepad_flash.py install-cfw` vérifie automatiquement la version et refuse d'écrire si elle ne correspond pas.

> **ATTENTION — Sauvegarde obligatoire et règle sur `wuptool` :**
> * Faites toujours un **dump complet de la mémoire flash (32 Mio)** avec `gamepad_flash.py backup` avant toute écriture. Le mode de démarrage UART étant gravé dans la ROM matérielle (*mask ROM*), cette sauvegarde garantit de pouvoir restaurer le GamePad en cas de problème.
> * **Ne lancez jamais** `wuptool.py write` manuellement avec un fichier qui ne correspond pas à des blocs complets de 64 Kio (sa commande `W` efface par blocs de 64 Kio). Utilisez **toujours `gamepad_flash.py`**.
> * **Ne coupez jamais l'alimentation** pendant une écriture (pendant une lecture/backup, c'est sans danger et reprenable avec `--resume`).

---

## 3. Étape 1 : Repérage et soudure des 5 pads UART

Il n'est **pas nécessaire** de démonter entièrement le GamePad.

1. Dévissez et retirez le **cache batterie** au dos du GamePad.
2. Débranchez et retirez la **batterie** pour exposer la rangée de **5 pads de test** situés dans le compartiment.
3. Avant toute soudure, vérifiez le repérage visuel :
   * Les photos enregistrées dans votre dossier local **`board\`** (`gamepad_batt_pins2.png`, `drc_01.bottom.jpg`, `drc-20_bottom.jpg` et les photos des pads série).
   * La documentation officielle : `wup-homebrew-2.10.1\menu\docs\wiring.md` et le dépôt `Arisotura/wupbootdump`.
4. Soudez vos fils en faisant des **soudures très plates** afin de pouvoir remettre la batterie et le cache sans écraser les fils :

| Pad | Signal GamePad | Connexion à l'adaptateur USB-UART | Couleur (`wupbootdump`) |
| :---: | :--- | :--- | :--- |
| **1** | `RXD` (entrée pad) | `TX` adaptateur *(+ résistance 1 kΩ en série si 3.3 V fixe)* | Noir |
| **2** | `UART BOOT` | Relié à `GND` pour démarrer en mode UART ; **libre** en démarrage normal | Vert |
| **3** | `TXD` (sortie pad) | `RX` adaptateur | Bleu |
| **4** | `Vcc 2.8 V` | Broche `VCCIO` / référence uniquement (**ne jamais y brancher 3.3 V ou 5 V**) | Jaune |
| **5** | `GND` | `GND` adaptateur *(ou plan de masse / TP128 / fil noir batterie)* | Rouge |

### Vérification avant branchement PC
Laissez le **pad 2 libre** (non relié à `GND`), remettez la batterie et appuyez sur Power. Le GamePad doit démarrer normalement sur l'écran Nintendo. Éteignez-le ensuite complètement.

---

## 4. Étape 2 : Ouvrir un terminal dans le bon dossier

Toutes les commandes ci-dessous doivent être lancées depuis le dossier **`menu`** du projet :

```powershell
cd D:\www\wup-homebrew\wup-homebrew-2.10.1\menu
```

Branchez votre adaptateur USB-UART au PC. `gamepad_flash.py` détecte normalement le port série automatiquement ; si besoin, repérez son numéro dans le *Gestionnaire de périphériques* Windows (ex. `COM3`) et ajoutez `--port COM3` aux commandes.

---

## 5. Étape 3 : Passage en mode UART et test de communication

1. Assurez-vous que le GamePad est **complètement éteint**.
2. Reliez le **pad 2 à la masse (`GND`)** (ou maintenez votre bouton poussoir enfoncé).
3. Tout en maintenant cette connexion, appuyez sur le bouton **Power** du GamePad.
   * *Comportement normal :* l'écran reste noir et aucun son ne sort. Le GamePad attend un payload sur UART1 (`115200 8N1`).
4. Relâchez Power (et le bouton du pad 2 une fois l'allumage enclenché).
5. Testez la liaison série :

```powershell
python tools/flash/wuptool/wuptool.py info --no-poweroff
```
*(Si nécessaire, précisez le port : `python tools/flash/wuptool/wuptool.py --port COM3 info --no-poweroff`.)*

### Vérification
Le terminal doit afficher l'identifiant de la puce flash, par exemple :
`Flash: 20 BA 19` (Micron N25Q256, 32 MiB) ainsi que la partition de démarrage active.

> **Note :** Si vous utilisez `--no-poweroff`, le payload reste chargé en RAM sur le GamePad : vous pourrez enchaîner avec `gamepad_flash.py --attached ...` sans redémarrer, ou bien éteindre complètement le GamePad et le rallumer en mode UART avant l'étape suivante.

---

## 6. Étape 4 : Sauvegarde complète (Dump) de la mémoire flash d'origine

> **Temps à prévoir :** à 115200 bauds, une lecture complète de 32 Mio prend ~50 minutes. Comme `gamepad_flash.py backup` effectue désormais **une double lecture systématique de chaque Mio** pour garantir l'intégrité, comptez environ **1 h 30 à 1 h 45**. Branchez le **chargeur secteur** du GamePad avant de commencer.

1. Démarrez le GamePad en mode UART (pad 2 à `GND` + Power), puis lancez depuis `wup-homebrew-2.10.1\menu` :

```powershell
python tools/flash/gamepad_flash.py backup
```
*(Si le backup est interrompu, vous pouvez le reprendre sans tout recommencer avec : `python tools/flash/gamepad_flash.py backup --resume <dossier_backup>`.)*

2. Le script sauvegarde la flash dans `wup-homebrew-2.10.1\wup-firmware\backups\gamepad_AAAAMMJJ-HHMMSS\` et doit se terminer par **`BACKUP OK`**. Il rejette automatiquement toute image corrompue, incomplète ou à moitié supérieure en miroir.
3. *(Recommandé)* Sauvegardez également l'EEPROM UIC (contient les données de calibration/carte) :

```powershell
python tools/flash/gamepad_flash.py --attached eeprom ..\wup-firmware\backups\eeprom.bin
```
*(Retirez `--attached` si vous avez redémarré le GamePad entre-temps.)*

### Vérification
Vérifiez que `flash.bin` fait exactement **33 554 432 octets (32 Mio)** et copiez tout le dossier de sauvegarde en lieu sûr (il contient la clé d'appairage unique de votre GamePad : ne le publiez jamais en ligne).

---

## 7. Étape 5 : Flash de wup-homebrew

Les binaires `kernel\build\kernel.bin` et `menu\build\apps\homebrew_menu.wup` sont déjà compilés et prêts.

1. Si vous avez éteint le GamePad après le backup, rallumez-le en **mode UART** (pad 2 à `GND` + Power).
2. Lancez l'installation depuis `wup-homebrew-2.10.1\menu` :

```powershell
python tools/flash/gamepad_flash.py install-cfw
```
*(Ajoutez `--attached` si le payload `wuptool` tourne déjà depuis l'étape précédente, ou `--port COMx` si nécessaire.)*

### Ce que fait le script en toute sécurité
* Vérifie que `Product1` contient bien le firmware officiel rev 7677 et les octets attendus.
* Écrit par secteurs de 4 Kio dans l'ordre sûr : le menu et le kernel dans la zone libre (`0x10000`–`0xD1FFF`, en-têtes en dernier), le *early hook* dans `Product1`, puis en tout dernier le branchement de 4 octets vers le hook.
* Vérifie chaque écriture par CRC-32 calculé directement sur le GamePad.
* Termine en affichant **`INSTALLED`**.

---

## 8. Étape 6 : Premier démarrage et configuration Wi-Fi

1. Éteignez complètement le GamePad (maintien long sur Power ou retrait/reconnexion de la batterie).
2. Assurez-vous que le **pad 2 est libre** (non relié à `GND`).
3. **Test stock :** appuyez simplement sur **Power** → le firmware Nintendo d'origine doit démarrer normalement. Éteignez ensuite le GamePad.
4. **Test Homebrew :** maintenez le bouton **A** enfoncé tout en appuyant sur **Power** → le **Homebrew Menu** démarre.
5. Connectez le GamePad à votre réseau Wi-Fi domestique dans **Settings**.

### Et après ?
* **Démarrage normal :** appuyez sur Power (firmware Nintendo d'origine).
* **Démarrage Homebrew :** maintenez **A** en appuyant sur Power (option *Autoboot* disponible dans les paramètres).
* **Applications :** utilisez l'**App Store** intégré (en Wi-Fi) pour installer **Moonlight**, **RetroArch**, **Doom**, etc., ou transférez des `.wup` via **File Sharing (FTP)**.
* **Mises à jour :** plus besoin de câble UART — passez par `Settings > System > Software Update` en Wi-Fi.
* **Conservez l'accès aux pads UART** (ou vos fils isolés proprement) tant que vous n'avez pas validé que tout fonctionne comme prévu.

---

## 9. Restauration / Revenir au firmware d'origine

À tout moment, en redémarrant en mode UART :

* **Vérifier l'état des blocs modifiés sans rien écrire :**
  ```powershell
  python tools/flash/gamepad_flash.py compare ..\wup-firmware\backups\gamepad_AAAAMMJJ-HHMMSS
  ```
* **Restaurer le firmware d'origine (annuler le hook dans `Product1`) :**
  ```powershell
  python tools/flash/gamepad_flash.py restore ..\wup-firmware\backups\gamepad_AAAAMMJJ-HHMMSS
  ```
* *(Optionnel)* **Effacer aussi le kernel et le menu de la zone libre `0x10000`–`0xFFFFF` :**
  ```powershell
  python tools/flash/gamepad_flash.py blank ..\wup-firmware\backups\gamepad_AAAAMMJJ-HHMMSS
  ```

---

## 10. Dépannage rapide

| Problème | Cause probable | Solution |
| :--- | :--- | :--- |
| **Aucune réponse à `wuptool.py info`** | Fils `TX` et `RX` inversés, ou mauvaise séquence d'allumage. | Inversez `TX` et `RX` (sans danger), **éteignez complètement** le GamePad (la boot ROM n'accepte qu'un seul envoi par allumage) puis rallumez en maintenant le pad 2 à `GND`. |
| **Le GamePad ne s'allume pas adaptateur branché** | Fuite de courant (*back-powering*) par la broche `RXD` du GamePad. | Débranchez `RXD` (ou l'adaptateur USB) pendant l'allumage en mode UART, ou vérifiez la résistance de 1 kΩ en série sur `TX adaptateur → RXD pad`. |
| **Port série non trouvé** | Auto-détection incertaine sur Windows. | Repérez le port dans le *Gestionnaire de périphériques* et passez `--port COMx` (ex. `--port COM3`). |
| **Erreur « Product1 does not hold firmware 7677 »** | Le GamePad n'a pas le dernier firmware officiel Nintendo. | `wup-homebrew` 2.x ne supporte que la révision **7677** (`NR4_12_20140805_release`). Aucune écriture n'a été effectuée. |
| **Recompiler le firmware plus tard sur Windows** | Mise à jour locale du code source. | Ajoutez `C:\Program Files\LLVM\bin` et `C:\Users\zeltr\AppData\Roaming\Python\Python314\Scripts` au `PATH`, puis recompilez `kernel` et lancez `python ..\libwup\tools\wupbuild.py app` depuis `menu\`. |
