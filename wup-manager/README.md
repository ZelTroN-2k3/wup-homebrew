# WUP Manager (Windows)

Utilitaire Windows natif (**.NET 8 WPF**, exécutable autonome en fichier unique) dédié à la gestion d'un **Wii U GamePad** sous **wup-homebrew**.

---

## Fonctionnalités (v1.2.0)

### Barre supérieure
- **IP du GamePad** mémorisée + bouton **Détecter** (découverte UDP `wupboot` + scan rapide du réseau local).
- **Connecter / Déconnecter** : maintient une session TCP/Wi-Fi active qui allume l'icône `>_` dans la barre supérieure du GamePad (même avec le *Mode développeur* désactivé).
- **🌐 Interface Web (`http://IP/`)** : ouvre directement l'interface Web embarquée du GamePad dans votre navigateur en 1 clic.
- **📡 PC Stream** : lance directement **`WUP PC Stream.exe`** (streaming écran PC / jeux web 60 FPS DXGI + audio WASAPI vers le GamePad).
- **Voyants en temps réel** : état du GamePad (*Connecté / En ligne / Hors ligne*) et du port de mise à jour (`28802`).
- **? Aide** : guide complet pas à pas (mise à jour Wi-Fi, lien actif, Netloader, FTP, UART, raccourcis GamePad).
- **ℹ Info** : informations de l'application, détails du firmware lus depuis `menu/app/app.cfg` (nom, version, auteur, licence, matériel), taille/date des binaires locaux et détection des outils PC (`Python 3`, `LLVM/clang`, `wup-emu.exe`, backup 32 Mo).
- **⚙ Config** :
  - **5 langues en direct** via drapeaux vectoriels (**FR / EN / IT / 中文 / RU**).
  - **Thèmes** : **Sombre / Clair** + **6 couleurs d'accent** assorties au Homebrew Menu (*Bleu Wii U, Bleu, Rouge, Vert, Violet, Orange*) et ascenseurs fins assortis.
  - **Connexion & GamePad** : connexion automatique au démarrage, mot de passe FTP mémorisé, intervalle de vérification (`3 / 5 / 10 s`), taille de blocs de lecture Wi-Fi (`512 o / 1 Ko / 4 Ko`).
  - **Dossiers & Compilation** : recompilation auto avant flash, dossier ROMs par défaut, dossier des sauvegardes `/save`, réinitialisation des paramètres.

### Onglets principaux
1. **⚡ Firmware & Mise à jour** : flash Wi-Fi ultra-rapide (`tools/install.py` en mode `fcrc`, sortie temps réel `python -u`, mise en pause automatique de la sonde `_statusTimer` pendant tout le flash) avec barre de progression synchronisée PC + GamePad, recompilation 1 clic, **📦 Générer Release + Store (`dist-web/`)** en 1 clic (`build_store_and_release.py`), lancement de l'émulateur `wup-emu`, démo de l'écran de mise à jour (sans écriture), et opérations **UART** (*Info Flash*, *Sauvegarde 32 Mo*, *Flasher CFW*).
2. **📦 Applications & Fichiers** : glisser-déposer `.wup` via **Netloader** (`wuplink.py`) et **explorateur FTP intégré** (envoi de fichiers/ROMs, téléchargement, création de dossiers, suppression, sauvegarde récursive de `/save`).
3. **🛡 Sauvegardes & Raccourcis** : liste des backups flash (`wup-firmware\backups\`), raccourcis dossiers (*Backups*, *App-Wup*, *dist-web*, *Notes de version `releases_notes.json`*, *Projet*) et aide rapide.

---

## Recompilation (Windows, .NET 8 SDK)

Depuis le dossier `wup-manager\` :

```powershell
dotnet publish WupManager.csproj -c Release -r win-x64 --no-self-contained -p:PublishSingleFile=true -p:_RequiresILLinkPack=false -p:DebugType=None -p:DebugSymbols=false -o publish_sf
Copy-Item "publish_sf\WUP Manager.exe" "..\WUP Manager.exe" -Force
```

Les paramètres utilisateur sont enregistrés dans `%AppData%\WupManager\settings.json`.
