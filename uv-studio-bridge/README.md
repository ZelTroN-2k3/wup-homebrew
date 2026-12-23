# UV Studio v1.2.1 pour Wii U GamePad (`.wup`) — Pont & Guide Quansheng UV-K1

Ce dossier accompagne l'application **`UV Studio v1.2.1`** (`App-Wup/uv_studio.wup`, disponible dans `+ Store › Utilities`) pour le **Wii U GamePad** (`wup-homebrew`), qui porte nativement le protocole officiel **F4HWN UV Studio** pour les postes **Quansheng UV-K1 / UV-K5 V3**.

---

## Option 1 — Connexion Wi-Fi via PC Windows (zéro soudure, Hot-Reconnect v1.2)

1. Branchez votre **Quansheng UV-K1** au PC (câble **USB-C data** ou câble de programmation **Kenwood K1**).
2. Double-cliquez sur **`lancer_pont_uv_studio.bat`** *(ou lancez `python uv_bridge.py` — le port COM est détecté automatiquement à `38400` bauds)*.
   - **Reconnexion série à chaud (v1.2)** : lors d'un flash firmware ou d'un redémarrage USB-C (passage du Bootloader au VCP F4HWN `VID 0x36B7 / PID 0xFFFF`), le pont **garde le GamePad connecté en Wi-Fi** et rouvre automatiquement le nouveau port COM avec `DTR=True` pour permettre l'envoi automatique des assets `FWA1`.
3. Sur le GamePad Wii U, lancez **UV Studio** → onglet **`Connexion`** :
   - Sélectionnez **`Wi-Fi Pont`**.
   - Cliquez **`Auto-Detecter le pont sur le LAN (UDP 38401)`**.
   - Cliquez **`Connecter Maintenant`** (interroge automatiquement le firmware `0x0514` dès la connexion).

---

## Option 2 — Connexion directe 100 % autonome par câble (UART1 GamePad ↔ Kenwood K1)

> **Prérequis :** Flashez `wup-homebrew v2.10.17+` (`kernel.bin` avec API `WUPK v10` UART1 brut).

Reliez directement les pads **UART1 sous le cache batterie du GamePad** à une prise **Kenwood K1 (double jack 2,5 mm + 3,5 mm)** branchée sur le Quansheng UV-K1 :

| Pad batterie GamePad (2,8 V) | Protection | Broche Kenwood K1 (Quansheng 3,3 V) |
| :---: | :---: | :--- |
| **Pad 3 (`TXD`)** | Direct | **Jack 2,5 mm — Bague (*Ring*)** (`RX` radio) |
| **Pad 1 (`RXD`)** | **Résistance 1 kΩ en série** *(ou level-shifter 2,8 V ↔ 3,3 V)* | **Jack 3,5 mm — Corps (*Sleeve*)** (`TX` radio) |
| **Pad 5 (`GND`)** | Direct | **Jack 2,5 mm — Corps (*Sleeve*)** (`GND`) |

> **IMPORTANT :** Ne reliez **JAMAIS** le Pad 4 (`2.8 V`) du GamePad au poste radio !

Dans **UV Studio** sur le GamePad → onglet **`Connexion`** → sélectionnez **`UART1 Direct`** (`38400 bauds`) → **`Connecter Maintenant`**.

---

## Option 3 — Pont Wi-Fi autonome sans PC (ESP32)

Flashez **`uv_bridge_esp32.ino`** sur n'importe quel **ESP32 / ESP32-C3 / ESP32-S3** (logique native **3,3 V**, zéro résistance nécessaire avec le Quansheng), reliez `GPIO16/17/GND` à la prise Kenwood K1, et cliquez **`Auto-Detecter`** sur le GamePad !

---

## Fonctions intégrées dans UV Studio v1.2.1 (7 onglets)

1. **`Live`** : écran LCD **128×64** temps réel (4 palettes, grille, inversé, capture BMP) + clavier UV-K1 complet avec **appui long naturel** (> 420 ms) + lecture auto firmware `0x0514`.
2. **`Canaux`** : lecture et édition rapide des canaux mémoire UV-K1 (`0x0000` / `0x4000` / `0x8000`).
3. **`Journal RF`** : suivi live + historique des activités RX/TX, filtres et export CSV.
4. **`Logo`** : éditeur 128×64 tactile (crayon, gomme, inverser, presets, indicatif personnalisé), liste déroulante jusqu'à **32 fichiers** `.bmp` / `.raw` (`Haut`/`Bas` + D-Pad) et lecture/écriture `0xC000` (`F4HWNLGO`).
5. **`Backup`** : infos `0x0514`, télémétrie RSSI/ADC, sauvegarde/restauration **Calibration `0xB000`** (`calibration.dat` 512 o), EEPROM canaux et dump Flash SPI externe 2 Mo (`0x0738`).
6. **`Apps/Flash`** :
   - **Catalogue en ligne GitHub HTTPS** (Firmwares F4HWN `v8.0.0`, `v7.0.0`, `v6.3.0`, `Service`, `FieldOps`, `Transfer`, `Labs`, `Stock UV-K1` + catalogue des **Apps `.app`**) avec mise à jour en direct (**`GitHub Maj`**).
   - **Flash Bootloader (`PTT + Power`) + envoi automatique des assets `FWA1`** (polices et menus v7/v8) après redémarrage, avec bouton de secours **`Assets FWA1`** en 1 clic dans `Fichiers locaux`.
   - Gestionnaire et installeur d'apps overlay `.app` (`0x0730..0x0737`).
7. **`Connexion`** : Wi-Fi Pont / UART1 Direct / Mode Démo + schéma de câblage intégré.

> **Astuce capture d'écran** : maintenez **`L + R`** puis appuyez sur **`SELECT (-)`** dans UV Studio (ou n'importe quelle autre app v2.10.17+) pour enregistrer une capture HD 854×480 dans `/screenshots/` !

## Dossiers utilisés sur la mémoire Flash du GamePad (Console Web `http://<IP-du-GamePad>`)

- **Firmwares UV-K1 (`.bin`)** : `/save/uvstudio/fw/`
- **Apps overlay F4HWN (`.app`)** : `/save/uvstudio/apps/`
- **Logos de démarrage (`.bmp` 128×64 ou `.raw` 1 024 o)** : `/save/uvstudio/logos/`
- **Sauvegardes générées** : `/save/uvstudio/` (`calibration.dat` 0xB000, `eeprom_k1.bin`, `ext_flash.bin`, `rflog.csv`, `screen.bmp`).
- **Captures d'écran GamePad (`L + R + SELECT`)** : `/screenshots/cap_XXX.bmp`.
