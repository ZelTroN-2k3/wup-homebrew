  En pratique, non, il est fortement déconseillé (et incompatible avec les apps existantes) de
  dépasser les 8,0 Mo — voici pourquoi, chiffres à l'appui d'après la cartographie de votre puce
  flash 32 Mo (Micron N25Q256) dans wup-homebrew-2.10.1/libwup/src/fs.c et
  wup-homebrew-2.10.1/kernel/src/flash.c :

  1. Comment sont utilisés les 32 Mo de la flash du GamePad

   Zone                  │ Taille │ Contenu
  ───────────────────────┼────────┼────────────────────────────────────────────────────────────────
   0x0000000 – 0x000FFFF │  64 Ko │ Bootloader Stage 2 Nintendo (protégé en écriture)
   0x0010000 – 0x00FFFFF │ 960 Ko │ wup-homebrew (Homebrew Menu, réglages, kernel)
   0x0100000 – 0x04FFFFF │   4 Mo │ Firmware Nintendo #1 (LVC + firmware radio Wi-Fi,
                         │        │ indispensable même sous wup-homebrew)
   0x0500000 – 0x08FFFFF │   4 Mo │ Firmware Nintendo #2 (copie de secours officielle)
   0x0900000 – 0x10FFFFF │   8 Mo │ Lang1 (écrans/messages Nintendo, copie 1)
   0x1100000 – 0x18FFFFF │   8 Mo │ Lang2 (écrans/messages Nintendo, copie 2)
   0x1900000 – 0x1FFFFFF │   7 Mo │ Données du Démarrage rapide Wii U (Quick Start) + calibration
                         │        │ usine

  wup-homebrew place votre stockage littlefs dans la copie de langue inutilisée (Lang1 ou Lang2,
  soit 8,0 Mo d'un seul tenant), ce qui permet de garder le mode Wii U officiel 100 % intact.
  ──────
  2. Pourquoi on ne peut pas simplement l'agrandir

  • Compatibilité des applications .wup : chaque application (RetroArch, Doom, Moonlight, ou toute
  app de l'App Store) embarque sa propre copie compilée de
  wup-homebrew-2.10.1/libwup/src/fs.c:36-70, limitée à LANG_SIZE = 8 Mo (MAX_BLOCKS = 2048 blocs de
  4 Ko) sur une seule plage Lang1 ou Lang2. Si on étendait la partition (par ex. en mordant sur
  Firmware #2 ou Quick Start), toutes les apps externes deviendraient incapables de lire le
  stockage et il faudrait tout reformater et recompiler chaque app.
  • Pas de port SD et limite 32 Mo : le GamePad n'a pas de lecteur microSD, et même en micro-
  soudant une flash SPI 64 Mo, le kernel (wup-homebrew-2.10.1/kernel/src/flash.c:48) et toutes les
  apps libwup sont bornés à 32 Mo (0x2000000).
  ──────
  3. Bonne nouvelle en pratique

  • Vos 13 applications .wup actuelles ne pèsent ensemble que ~0,9 Mo sur les 8,0 Mo : il vous
  reste donc plus de 7 Mo libres (de quoi installer encore des dizaines d'apps, des sauvegardes,
  des photos et des ROMs NES / GB / GBC).
  • Pour les gros jeux (PC, Wii U, DS, 3DS…), le mode Stream (-) ou Moonlight diffuse directement
  depuis votre PC en 0 octet de flash sur le GamePad !

──────────────────────────────────────────────────────────────────────────────────────────────────────