. Dans la section « X SETTINGS » -> « System », on trouve une option « Software Update ». 
  Pourriez-vous m'indiquer vers quoi pointe ce lien ? Que vérifie le système lorsqu'il 
  compare la version actuelle du GamePad avec une mise à jour disponible ? Est-il possible 
  de configurer notre propre serveur et d'y héberger une nouvelle version ? Il en va de 
  même pour le bouton « + Store » situé dans le menu principal : où le système se connecte-t-il 
  pour récupérer des applications ? À quel serveur s'adresse-t-il, et quel est ce lien ?

▸ Thought for 6s, 214 tokens
  Je vais lire wup-homebrew-2.10.1/menu/common/release.c et
  wup-homebrew-2.10.1/menu/common/catalog.c pour vous montrer exactement les URLs, les fichiers
  JSON attendus et comment héberger votre propre serveur.

● Explored 5 files (release.c, catalog.c, catalog.h, +2) (ctrl+o to expand)

▸ Thought for 18s
  Oui, les deux sont 100 % personnalisables et ne demandent qu'un hébergement HTTPS statique (par
  exemple GitHub / GitHub Pages gratuit, ou votre propre serveur web avec certificat SSL valide
  type Let's Encrypt).

  Voici exactement comment chacun fonctionne dans le code source :
  ──────
  1. X Réglages › Système › Mise à jour logicielle
  Défini dans wup-homebrew-2.10.1/menu/common/release.h et
  wup-homebrew-2.10.1/menu/common/release.c :

  • Serveur actuel (RELEASES_URL) :
  https://api.github.com/repos/ravensclawx/wup-homebrew/releases/latest
  • Ce qu'il vérifie pour comparer les versions :
      1. Il télécharge le JSON en HTTPS et lit le champ "tag_name" (ex. "v2.10.1", en retirant le
      v).
      2. Il compare ce numéro chiffre par chiffre avec MENU_VERSION
      (wup-homebrew-2.10.1/menu/app/app.cfg:16) via version_newer()
      (wup-homebrew-2.10.1/menu/common/version.h).
      3. Si la version distante est plus récente, il cherche dans "assets" un fichier nommé
      exactement wup-homebrew-update.zip et télécharge son "browser_download_url".
  • Contenu de wup-homebrew-update.zip :
      • Un ZIP non compressé contenant kernel.bin (slot kernel avec en-tête 4 Ko GPST) et
      homebrew_menu.bin (slot menu avec en-tête 4 Ko WMNU), généré automatiquement par
      wup-homebrew-2.10.1/menu/tools/mkrelease.py.
  • Pour utiliser votre propre serveur :
      • Modifiez RELEASES_URL dans wup-homebrew-2.10.1/menu/common/release.h:13 vers :
          • Soit votre propre dépôt GitHub
          (https://api.github.com/repos/<utilisateur>/<depot>/releases/latest) en publiant une
          Release avec wup-homebrew-update.zip ;
          • Soit votre propre serveur HTTPS pointant vers un petit fichier statique latest.json au
          même format :
            {
              "tag_name": "v2.11.0",
              "assets": [
                {
                  "name": "wup-homebrew-update.zip",
                  "size": 650000,
                  "browser_download_url": "https://votre-serveur.fr/wup/wup-homebrew-update.zip"
                }
              ]
            }



  ──────
  2. Touche + Store (App Store)

  Défini dans wup-homebrew-2.10.1/menu/common/catalog.h et
  wup-homebrew-2.10.1/menu/common/catalog.c :

  • Serveur actuel par défaut (CATALOG_URL) :
  https://ravensclawx.github.io/wup-homebrew-apps/v2
  • Structure attendue (format statique libget) :
      • <url>/repo.json : catalogue JSON (packages avec name, title, author, version, category,
      description, md5, filesize en Ko).
      • <url>/zips/<name>.zip : archive contenant apps/<name>/<name>.wup (le GamePad vérifie
      automatiquement le MD5 et compare version avec /.get/packages/<name>/info.json).
      • <url>/packages/<name>/icon.png : icône PNG 64×64 affichée dans la boutique.
  • Pour utiliser votre propre serveur Store (sans même recompiler !) :
      • Le GamePad accepte jusqu'à 8 sources HTTPS (/.get/repos.txt) : vous pouvez ajouter
      directement votre URL dans le menu Store (ou changer CATALOG_URL dans
      wup-homebrew-2.10.1/menu/common/catalog.h:13 pour qu'elle soit intégrée par défaut).


  │ Contrainte importante : le client réseau du GamePad (wup_https.h, BearSSL) n'accepte que du
  │ https:// avec un certificat SSL public valide (GitHub / GitHub Pages, Cloudflare, Let's
  Encrypt…
  │ — pas de http:// simple ni de certificat auto-signé).

  Si vous voulez, je peux vous préparer un script Python générateur de Store + Release qui fabrique
  en 1 clic tout le dossier statique prêt à publier sur votre serveur HTTPS ou GitHub Pages
  (latest.json, wup-homebrew-update.zip, repo.json, les 13 zips/*.zip avec MD5 et toutes les
  icônes) !

──────────────────────────────────────────────────────────────────────────────────────────────────────
> Oui: Si vous voulez, je peux vous préparer un script Python générateur de Store + Release qui
  fabrique en 1 clic tout le dossier statique prêt à publier sur votre serveur HTTPS ou GitHub Pages
    (latest.json, wup-homebrew-update.zip, repo.json, les 13 zips/*.zip avec MD5 et toutes les
    icônes). mon site web: https://freelance-addons.net/ mon GitHub: https://github.com/ZelTroN-2k3/
▸ Thought for 10s, 1.1k tokens
  Je vais vérifier les catégories attendues par l'App Store dans wup-homebrew-2.10.1/menu/app/ui.c,
  puis créer le générateur complet de Release + App Store prêt à publier sur
  https://freelance-addons.net/wup/ (ou votre GitHub ZelTroN-2k3).

○ Thought for 54.3s (Initial generation succeeded across all assets and metadata without error. A...)
● Ran (Select-String -Path "D:\www\wup-homebrew\wup-homebrew-2.10.1\menu\app\ui.c" -Pattern "cate...)
● Explored 1 file (ui.c)
… 3 more actions (2 edits, 1 command) …
● Edited 1 file (build_store_and_release.py)
● Explored 2 files (latest.json, repo.json) (ctrl+o to expand)

▸ Thought for 5s, 273 tokens

  C'est créé et généré !

  Fichiers créés

  • **build_store_and_release.py** : script Python générateur complet (0 dépendance externe).
  • **generer_store_release.bat** : lanceur 1 clic Windows (préconfiguré pour
  https://freelance-addons.net/wup).

  Dossier prêt à publier généré dans D:\www\wup-homebrew\dist-web\

  • **dist-web/index.html** : page vitrine web (toutes vos 13 apps avec icônes, liens .zip, lien
  GitHub ZelTroN-2k3 et URL Store).
  • **dist-web/latest.json** & **dist-web/wup-homebrew-update.zip** (645 Ko, contenant kernel.bin +
  homebrew_menu.bin prêts pour Mise à jour logicielle).
  • dist-web/store/repo.json** + les 13 archives store/zips/*.zip (MD5 vérifiés) + les 13 icônes
  64×64** store/packages/*/icon.png.
  • **dist-web/.htaccess** : désactive le cache Apache sur les .json pour que le GamePad voie
  toujours la dernière version.
  ──────
  Comment mettre en ligne et tester

  1. Déployez le contenu de dist-web\ dans le dossier /wup/ de votre site
  https://freelance-addons.net/wup/ (ou sur GitHub Pages en relançant avec --base-url
  https://zeltron-2k3.github.io/wup-homebrew).
  2. Pour + Store sur le GamePad (sans même recompiler) :
      • Ouvrez + Store › appuyez sur Y (Dépôts) › + Ajouter un dépôt… › saisissez :
        https://freelance-addons.net/wup/store

      • Vos 13 applications apparaîtront aussitôt avec leurs icônes, descriptions et
      installation/mise à jour en 1 clic !
  3. Pour Mise à jour logicielle (quand vous voudrez basculer dessus) :
      • Il suffira de remplacer RELEASES_URL dans wup-homebrew-2.10.1/menu/common/release.h:13 par
      https://freelance-addons.net/wup/latest.json (ou votre dépôt GitHub
      https://api.github.com/repos/ZelTroN-2k3/<depot>/releases/latest) et d'incrémenter
      MENU_VERSION dans wup-homebrew-2.10.1/menu/app/app.cfg:16.


  Dites-moi quand le dossier est en ligne ou si vous voulez que j'intègre directement
  https://freelance-addons.net/wup/ par défaut dans le firmware du GamePad !

──────────────────────────────────────────────────────────────────────────────────────────────────────
