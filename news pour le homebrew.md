# Feuille de route & Nouveautés — wup-homebrew v2.10.6 (Wii U GamePad)

*Dernière mise à jour : 18 décembre 2026*

---

## ✅ Déjà implémenté dans cette version

### Base personnalisée du Homebrew Menu (`wup-homebrew-2.10.1/menu/`)
- **Interface 100 % bilingue Français / Anglais** (`ui.c`, `main.c`, `wuplink.c`, `clock.c`, `remote.c`) : clavier virtuel AZERTY/QWERTY automatique, Netloader, Streamer, App Store, Stockage (`Ko`/`Mo`), dates et messages d'erreur intégralement traduits.
- **Écran tactile activé par défaut & sans zones mortes** : actif dans tout le menu (désactivable dans *Réglages > Apparence*), toujours actif sur le clavier virtuel, le diagnostic matériel, la télécommande TV et l'écran de mise à jour ; badges de la barre du bas et pastilles `FAV` corrigés.
- **Personnalisation, confort & ergonomie** :
  - Thèmes Clair / Sombre, 6 couleurs d'accent, vue Grille / Liste, favoris épinglés (`L`), tri par nom ou taille (`R`), pourcentage batterie, retour haptique, veille écran automatique (`1 / 3 / 5 min`), extinction écran / GamePad.
  - **Menu rapide (Quick Menu)** (`HOME`, `ZL` ou `H Menu` depuis l'accueil) : carte flottante tactile/boutons avec luminosité, reprendre la dernière app, thème clair/sombre, Sensor Bar IR, filtre favoris, explorateur de fichiers, veille écran et extinction GamePad.
  - **Explorateur de fichiers intégré** (*Menu rapide* ou *Réglages > Explorateur de fichiers*) : navigation littlefs (`/apps`, `/save`, `/photos`, `/nfc`, `/remotes`…), taille récursive des dossiers, **visionneuse BMP 24 bits** (photos caméra en 640×480), lancement direct `.wup`, aperçu texte/hex et suppression récursive (`X`).
  - **Multi-profils Wi-Fi** (`/config/wifi_profiles`, jusqu'à 6 réseaux) : écran *Réseau > Réseaux enregistrés*, reconnexion directe sans ressaisir le mot de passe et bascule automatique au démarrage si le réseau principal est hors de portée.
  - **Raccourcis, Historique & Icônes** (`/config/last_app`) : bannière **Reprendre** en haut de l'accueil (Liste & Grille), filtre **Favoris uniquement** (`ZR` sur l'accueil ou dans *Menu rapide* / *Apparence*) et **cache porté à 24 icônes** (`ICONS = 24`).
- **Matériel** :
  - Interrupteur **Sensor Bar IR** et écran complet **Diagnostic matériel** (18 boutons, 2 sticks, tactile, accéléro, gyro, VU-mètre micro, vibreur, LED HOME, Sensor Bar IR, batterie, casque, volume, région).
  - **Aperçu Caméra en direct + Capture photo** (`[Y] Caméra` dans *Diagnostic matériel*, 640×480 temps réel via tampon DMA dans le second framebuffer sans surcharge heap, mode miroir `X`, capture photo 320×240 BMP dans `/photos/` avec `A` ou tactile).
  - **Lecteur / Inspecteur NFC & Amiibo** (*Réglages > Système > Lecteur NFC / Amiibo*) : lecture UID, protocole, type de puce (NTAG213/215/216, Amiibo avec ID de figurine, Ultralight EV1, ISO-DEP, FeliCa, MIFARE), aperçu hexadécimal et dump binaire sur la flash (`/nfc/`).
  - **LED du bouton HOME intelligente** (option activable dans *Apparence*) : flash PC (80 %), impulsion batterie faible ≤ 15 % hors charge, mises à jour disponibles (50 %), lien PC/FTP/Netloader actif (25 %), veille discrète (8 %).
  - **Télécommande IR enrichie** (`menu/app/remote.c`) : ajout des marques européennes **Philips** (RC-5) et **Panasonic** (Kaseikyo 48 bits), export des télécommandes apprises au format Flipper `.ir` (`/remotes/`) et import `.ir`.

### Mises à jour PC sécurisées & utilitaire Windows
- **Écran `>_ Recevoir une mise à jour PC`** (*Réglages > Système*) : ouvre temporairement le port `28802` uniquement sur cet écran (sans activer le *Mode développeur* global) et le referme automatiquement en quittant.
- **Interface plein écran « Mise à jour via PC »** : s'affiche automatiquement lors d'un flash Wi-Fi (réveille l'écran, bloque les boutons/veille, allume la **LED HOME**), affiche chaque phase (*Préparation*, *Installation*, *Vérification*) avec barre de progression, secteurs et adresse, puis un écran de fin avec **bouton « Éteindre le GamePad »** et **extinction automatique en 3 s**.
- **Icône `>_` en direct dans la barre supérieure** du GamePad dès qu'une connexion TCP/Wi-Fi avec `WUP Manager.exe` (FTP ou port MàJ) est active.
- **Flash Wi-Fi ultra-rapide & fiable (~19 s)** :
  - Libération du verrou réseau `LOCK_TCPIP_CORE()`, réponses TCP regroupées en un seul segment, `tcp_nagle_disable` et protection contre les sondes parasites sur le port `28802` dans `dbgsrv.c`.
  - Nouvelle commande **`fcrc`** (vérification CRC32 calculée sur le GamePad : **~1,5 Ko** transmis au lieu de 1,34 Mo), `TCP_NODELAY` dans `wupmon.py`, saut automatique du kernel inchangé et reconnexion TCP automatique dans `install.py`.
- **Mini-interface Web HTTP/1.1 embarquée (`menu/app/httpd.c`, port TCP 80)** :
  - Accessible depuis n'importe quel navigateur PC ou smartphone sur `http://<IP-du-GamePad>` dès que le Wi-Fi et le partage sont actifs (avec **favicon** Wii U intégré, dossier `/config` protégé).
  - **HTTP/1.1 Keep-Alive**, 6 connexions simultanées avec éviction des préconnexions inactives, fermeture propre `ST_CLOSING` sans `ERR_CONNECTION_RESET`, pools TCP lwIP agrandis (`32` PCB / `10` listeners) et cache d'espace flash (5 s).
  - État du GamePad en direct (batterie, charge, Wi-Fi, firmware, barre de stockage, apps), **installation `.wup` multiple par glisser-déposer**, **explorateur de fichiers Web** avec **aperçu inline des photos/dessins `.bmp`**, téléchargement, envoi, création de dossier et suppression.
- **Écosystème OTA & App Store personnalisé (`https://freelance-addons.net/wup/`)** :
  - **Gestionnaire de Releases OTA** (*Réglages › Système › Mise à jour logicielle*, `menu/common/release.c`, `ui.c`) : lit `releases.json` (format compatible GitHub `/releases`), affiche la version installée, la liste complète des versions (*Nouvelle / Installée / Ancienne*), le **résumé détaillé** de chaque version et permet l'**installation, la réinstallation ou le retour arrière (downgrade)** en 1 clic directement sur le GamePad (validé en OTA `v2.10.1 → v2.10.6`).
  - **App Store personnalisé intégré par défaut (`+ Store`)** (`menu/common/catalog.h/.c`) : préconfiguré sur `https://freelance-addons.net/wup/store` (vos 13 applications) tout en conservant le dépôt officiel `ravensclawx.github.io` (RetroArch, Doom, Moonlight).
  - **Générateur 1 clic PC** (`build_store_and_release.py`, `generer_store_release.bat`, `releases_notes.json`) : archive les anciens ZIPs dans `releases/` et génère le site statique complet dans `dist-web/` (`index.html`, `releases.json`, `latest.json`, `wup-homebrew-update.zip`, `store/repo.json`, 13 `zips/*.zip` avec MD5 et icônes).
- **`WUP Manager.exe` (v1.1.0, Windows .NET 8 WPF)** :
  - Flash Wi-Fi (mise en pause automatique de la sonde `_statusTimer` pendant le flash, sortie temps réel `python -u`, mode `fcrc`) & UART, recompilation 1 clic, lancement de `wup-emu`, démo d'interface GamePad (sans écriture).
  - Netloader `.wup` par glisser-déposer, explorateur FTP intégré (ROMs / fichiers) et sauvegarde `/save` en 1 clic.
  - Boutons **? Aide**, **ℹ Info** (firmware, auteur, version, binaires compilés et outils PC détectés) et **⚙ Config** (5 drapeaux vectoriels **FR / EN / IT / 中文 / RU**, thèmes Sombre/Clair, 6 couleurs d'accent, connexion auto au démarrage, dossiers personnalisés, ascenseurs fins assortis au thème).

### Applications `.wup` dédiées (`wup-homebrew-2.10.1/apps/` → `App-Wup/`, 13 apps)
- **Sketchpad** (`sketchpad.wup`) : carnet de dessin au stylet (palette 12 couleurs, 4 tailles, traits interpolés, gomme, fond clair/sombre, annuler, export BMP dans `/photos/`).
- **Horloge de bureau / Station de charge** (`horloge_bureau.wup`) : grande horloge numérique 7 segments adaptée au socle Wii U, date, indicateur de charge/batterie, **météo locale en direct via Wi-Fi HTTPS sans clé** (*ipwho.is* + *Open-Meteo* : ville, température, vent, icône météo, rafraîchissement auto 15 min / `ZR`), mode nuit (affichage rouge tamisé + baisse du rétroéclairage) et 5 thèmes.
- **Piano / Synthé tactile** (`piano_synthe.wup`) : clavier musical 2 octaves (14 touches blanches + 10 noires) jouable au stylet (glissando), moteur polyphonique 4 voix temps réel 48 kHz stéréo, **4 instruments** (*Piano*, *Synthé*, *Orgue*, *Basse*), Octave `−/+`, Sustain, mode Démo (`A`), Accord (`B`) et oscilloscope temps réel.
- **2048 GamePad** (`2048_gamepad.wup`) : jeu 2048 jouable à la croix, au stick ou en glissant au stylet, effets sonores synthétisés (`sfx.h`), meilleur score sauvegardé dans `/save/game_2048/`, annulation 1 coup.
- **Démineur au stylet** (`demineur.wup`) : 3 difficultés, mode Creuser / Drapeau (`L`/`R` ou bouton tactile), effets sonores, chronomètre et compteur de mines.
- **Tetris GamePad** (`tetris_gamepad.wup`) : 7 tétriminos, pièce fantôme, pièce suivante, réserve (`L`/`R`), effets sonores, niveaux et meilleur score sauvegardé.
- **Snake GamePad** (`snake_gamepad.wup`) : jouable à la croix, au stick ou au tactile, pommes dorées bonus, effets sonores, vitesse progressive et meilleur score sauvegardé.
- **Tilt Maze — Labyrinthe à bille** (`tilt_maze.wup`) : 5 niveaux de labyrinthe pilotés par l'**accéléromètre/gyroscope** (`wup_motion`) avec calibration `[Y]` (ou au stick/croix), trous avec vibration, chrono et effets sonores.
- **Casse-Briques (Breakout)** (`casse-briques.wup`) : 6 rangées de briques, jouable au stylet, au stick ou à l'inclinaison `[X]`, 3 bonus (raquette large, multi-billes, vie +1), record sauvegardé dans `/save/casse_briques/` et sons 48 kHz.
- **Puissance 4 & Morpion** (`puissance_4_et_morpion.wup`) : 2 jeux de plateau dans une même app (switch 1 tap / `L`/`R`), mode **1J contre IA** (IA intelligente / Minimax) ou **2 Joueurs** au stylet, animations de chute, score et effets sonores.
- **Sudoku au stylet** (`sudoku.wup`) : générateur de grilles 9×9 valides, 3 difficultés (*Facile / Moyen / Difficile*), mode **Notes au crayon** (mini-chiffres 3×3), détection automatique des conflits, Indice `[Y]`, chrono et effets sonores.
- **Space Invaders** (`space_invaders.wup`) : 5×11 aliens animés (3 types), 4 boucliers verts destructibles, OVNI bonus, vagues progressives, contrôle stick/croix/stylet, record sauvegardé (`/save/space_invaders/`) et sons rétro.
- **Flappy Pad** (`flappy_pad.wup`) : arcade tactile / `A`, ciel dynamique jour/coucher de soleil, tuyaux défilants, médailles (*Bronze / Argent / Or / Platine*), record sauvegardé (`/save/flappy_pad/`) et effets sonores.

---

*Toutes les fonctionnalités planifiées pour cette version ont été implémentées, compilées et validées sur matériel réel.*
