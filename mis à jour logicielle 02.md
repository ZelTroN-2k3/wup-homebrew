> test éfféctué pour + Store tout et conforme. test pour Mis a jour du logicielle "à jour" ok. peut
  on affichée les vesion actuélle et suivante: je m'explique actuélement il verifie
  https://freelance-addons.net/wup/latest.json et compare la version gamepad et celle qui et sur le
  sit web, je voudrai fair comme GitHub afficher les "Releases" et pouvoir choisir la version que je
  veux installée. et pour chaque version avoir un petit résumée de cele-ci. dit moi si cela et
  possible.
▸ Thought for 5s, 276 tokens
  Super nouvelle pour les tests réussis sur + Store et Mise à jour logicielle ! Je regarde
  rapidement l'écran actuel de mise à jour dans wup-homebrew-2.10.1/menu/app/ui.c pour vous
  expliquer exactement comment on peut afficher la liste des Releases avec notes de version et
  choix libre d'installation (mise à jour ou retour arrière).

● Explored 1 file (ui.c) (ctrl+o to expand)

▸ Thought for 8s, 703 tokens

  Oui, c'est tout à fait possible et même très propre, car le format JSON est 100 % identique à
  l'API GitHub /releases (donc compatible à la fois avec
  https://freelance-addons.net/wup/releases.json et avec votre futur dépôt GitHub ZelTroN-2k3).

  Voici comment cela fonctionnerait :

  1. Côté serveur (releases.json)

  Au lieu d'un seul objet (latest.json), le GamePad lit un tableau JSON contenant l'historique de
  vos versions (jusqu'à 12 releases) :

  • tag_name : ex. "v2.11.0", "v2.10.1"
  • name : titre court (ex. "Édition FR + Serveur HTTP + 13 Apps")
  • published_at : date de sortie
  • body : le résumé / changelog affiché sur le GamePad
  • assets : lien vers le ZIP de cette version (ex. wup-homebrew-update-v2.10.1.zip ou wup-
  homebrew-update.zip) + taille

  2. Côté GamePad (X Réglages › Système › Mise à jour logicielle)

  • Écran liste des Releases :
      • Affiche en tête votre version actuelle (Installée : v2.10.1) et l'état (À jour ou Mise à
      jour disponible).
      • Liste toutes les versions publiées avec un badge clair : Nouvelle, Installée ou Ancienne
      (ce qui permet aussi de revenir à une version précédente ou de réinstaller en 1 clic !).
  • Écran détail d'une Release (en appuyant sur A ou en touchant une ligne) :
      • Version, date, taille (Ko), résumé complet de la version (body).
      • Bouton Installer vX.Y.Z (avec confirmation, barre de progression et extinction auto en fin
      de flash).
  • La notification automatique au démarrage (et la LED HOME) continue de vérifier si la toute
  dernière release est plus récente que le GamePad.

  3. Côté générateur PC (build_store_and_release.py)

  • Le script conserve automatiquement les anciens ZIPs dans un historique (releases/), lit vos
  notes de version (un simple fichier releases_notes.json facile à éditer), et régénère releases.
  json, latest.json + la section Releases sur index.html.

  Voulez-vous que je mette tout cela en place maintenant ?

──────────────────────────────────────────────────────────────────────────────────────────────────────
> peut tu crée la nouvelle version: (Pour publier une future version 2.10.6, il vous suffira de
  changer MENU_VERSION dans wup-homebrew-2.10.1/menu/app/app.cfg, d'ajouter son résumé dans
  releases_notes.json, de recompiler et de double-cliquer sur generer_store_release.bat — l'ancienne
  v2.10.1 restera automatiquement conservée dans la liste pour pouvoir revenir en arrière si besoin
  !).

▸ Thought for 6s, 339 tokens

  Je passe la version en 2.10.6 dans wup-homebrew-2.10.1/menu/app/app.cfg, j'ajoute ses notes de
  version dans releases_notes.json, puis je recompile les menus et régénère dist-web/ avec les deux
  Releases (v2.10.6 et v2.10.1).

● Edited 2 files (app.cfg, releases_notes.json)
● Ran (cd D:\www\wup-homebrew\wup-homebrew-2.10.1\menu; python ..\libwup\too...) (ctrl+o to expand)

  Recompilation de la v2.10.6 et génération de dist-web/ en cours…

▸ Thought for 7s, 441 tokens
  La version v2.10.6 est compilée et prête à publier !
  Ce qui a été généré (D:\www\wup-homebrew\dist-web\)

  • Menus compilés en v2.10.6 : wup-homebrew-2.10.1/menu/build/apps/homebrew_menu.wup et
  wup-homebrew-2.10.1/menu/build/apps/homebrew_menu_emu.wup (543 Ko, 0 avertissement).
  • **dist-web/releases.json** : contient désormais 2 Releases avec leurs résumés issus de
  releases_notes.json :
      1. v2.10.6 (647 Ko) — Gestionnaire de Releases, Store perso & HTTP Keep-Alive (releases/wup-
      homebrew-update-v2.10.6.zip)
      2. v2.10.1 (647 Ko) — Édition FR complète (base) (releases/wup-homebrew-update-v2.10.1.zip)
  • **dist-web/latest.json** & **dist-web/wup-homebrew-update.zip** : pointent sur v2.10.6
  (rétrocompatible avec votre GamePad actuellement en v2.10.1 !).
  • **dist-web/index.html** : mis à jour avec les 2 Releases et vos 13 apps du Store.
  Pour tester la mise à jour OTA directement depuis le GamePad !

  1. Téléversez le contenu de dist-web\ sur https://freelance-addons.net/wup/.
  2. Directement sur votre GamePad (même sans WUP Manager.exe !) :
      • Ouvrez X Réglages › Système › Mise à jour logicielle : il va détecter la v2.10.6 sur votre
      site et vous proposer de l'installer en direct par Wi-Fi !
      • Au redémarrage, votre GamePad sera en v2.10.6 et l'écran Mise à jour logicielle affichera
      la liste complète des Releases (v2.10.6 Installée + v2.10.1 Ancienne) avec leurs résumés !
────────────────────────────────────────────────────────────
test effectué tout et fonctionel.

