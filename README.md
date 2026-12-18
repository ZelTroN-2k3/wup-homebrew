# wup-homebrew — Espace de travail personnalisé (Wii U GamePad)

Dossier complet pour compiler, tester en émulateur, publier en OTA et installer **wup-homebrew v2.10.6** (édition personnalisée FR basée sur 2.10.1) sur un **Wii U GamePad (WUP-010)**, accompagné de l'utilitaire Windows **[WUP Manager.exe](WUP%20Manager.exe)**.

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
| **`App-Wup/`** | Dossier contenant vos 13 applications `.wup` compilées + ROMs / archives prêtes à installer (Web HTTP / FTP / Netloader) |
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
  - **`+ Store`** : préconfiguré sur `https://freelance-addons.net/wup/store` (13 apps) + dépôt officiel `ravensclawx.github.io`.
- **13 applications `.wup` dédiées** (`wup-homebrew-2.10.1/apps/` & `App-Wup/`) : **Sketchpad** (dessin au stylet + export BMP), **Horloge de bureau** (station de charge, mode nuit + **météo locale Wi-Fi HTTPS sans clé**), **Piano / Synthé tactile** (2 octaves, 4 instruments, 48 kHz temps réel + oscilloscope), et **10 jeux tactiles/capteurs avec effets sonores 48 kHz** (**2048**, **Démineur**, **Tetris**, **Snake**, **Tilt Maze** à l'accéléromètre, **Casse-Briques** tactile/gyro, **Puissance 4 & Morpion**, **Sudoku**, **Space Invaders** et **Flappy Pad**).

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
