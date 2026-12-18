  Très bien, la carte FTD1232 (FTDI FT232RL, généralement la petite carte rouge/bleue avec un
  cavalier 3.3V / 5V) convient parfaitement pour le GamePad Wii U — à condition de respecter deux
  précautions importantes.
  ──────
  1. Vérification obligatoire avant de brancher au GamePad

  1. Placez le cavalier sur 3.3V (JAMAIS sur 5V).
  2. Vérifiez au multimètre (adaptateur branché seul au PC) : mesurez entre GND et VCC, et entre
  GND et TX → vous devez lire ~3,3 V (certaines copies mal sérigraphiées peuvent sortir du 5 V si
  le cavalier est inversé).
  ──────
  2. Câblage recommandé avec votre FTD1232 (le plus simple et le plus sûr)

  Laissez le cavalier sur 3.3V, ne branchez ni VCC de l'adaptateur ni le Pad 4 du GamePad, et
  placez une résistance de 1 kΩ en série sur la ligne TX → Pad 1 :

   FTD1232       │                Liaison                │ Pad GamePad
  ───────────────┼───────────────────────────────────────┼─────────────────────────────────────────
   GND           │              fil direct               │ Pad 5 (GND)
   TX            │       résistance 1 kΩ en série        │ Pad 1 (RXD)
   RX            │              fil direct               │ Pad 3 (TXD)
   (non branché) │                   —                   │ Pad 4 (2.8 V) (laisser libre)
   VCC, DTR, CTS │                   —                   │ (laisser libres)
   —             │ bouton poussoir / fil volant vers GND │ Pad 2 (UART BOOT) ↔ Pad 5 (GND)
                 │                                       │ (uniquement pour démarrer en mode UART)

  │ Alternative native 2,8 V (uniquement si vous maîtrisez le multimètre) : sur la carte rouge
  │ FTD1232 classique, retirer complètement le cavalier 3.3V/5V permet d'alimenter VCCIO en vrai 2,
  8
  │ V depuis le Pad 4 du GamePad via la broche VCC (ou la broche centrale du cavalier). Ne le
  faites
  │ que si vous avez vérifié au multimètre (carte débranchée) que la broche est totalement isolée
  du
  │ 5 V USB une fois le cavalier retiré. En cas de doute, gardez le montage ci-dessus (3.3V +
  │ résistance 1 kΩ + Pad 4 libre).
  ──────
  3. Deux pièges fréquents avec le FTD1232

  • Le GamePad refuse de s'allumer quand le FTD1232 est branché : au repos, la broche TX reste à 3,
  3 V et peut « pré-alimenter » (back-power) le GamePad. Dans ce cas, débranchez le câble USB du
  FTD1232 (ou le fil TX), allumez le GamePad en mode UART (Pad 2 à GND + Power), puis rebranchez
  l'USB avant de lancer wuptool.py.
  • Aucune réponse à wuptool.py info : sur certaines cartes, TX/RX sont inversés. Inversez les deux
  fils de données, éteignez complètement le GamePad, rallumez-le en mode UART (un seul essai
  accepté par allumage) et retentez.

  Si vous branchez votre FTD1232 au PC maintenant, dites-le-moi : je peux vérifier immédiatement si
  le pilote FTDI est reconnu et quel port COM Windows lui attribue.

──────────────────────────────────────────────────────────────────────────────────────────────────────