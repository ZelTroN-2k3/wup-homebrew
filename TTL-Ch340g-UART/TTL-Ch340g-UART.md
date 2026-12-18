  Test de boucle 100 % réussi sur votre CH340G (COM10) !

  • Port attribué : COM10 (USB-SERIAL CH340, VID:PID = 1A86:7523, pilote wch.cn)
  • Test 1 (ASCII) : OK
  • Test 2 (4096 octets binaires @ 115200 bauds) : OK en 0,36 s (11 528 o/s — débit maximal nominal,
  0 erreur)
  ──────
  Adaptation de la tension TXD = 3,653 V pour le GamePad (2,8 V)

  3,653 V est légèrement au-dessus de 3,3 V (typique des CH340G). Voici le câblage sûr :

  • Option idéale (si vous avez une 2ᵉ résistance de 3,3 kΩ ou 2,2 kΩ) — Pont diviseur :
    TXD (CH340G, 3,65 V) ──[ 1 kΩ ]──┬──▶ Pad 1 RXD (GamePad)
                                     │
                                 [ 3,3 kΩ ]   (→ 2,80 V exacts ; ou 2,2 kΩ → 2,51 V)
                                     │
                                    GND

  • Option minimale (si vous n'avez qu'une résistance de 1 kΩ) : TXD (CH340G) ──[ 1 kΩ ]──▶ Pad 1
  RXD (GamePad) limite le courant à ~0,85 mA (acceptable grâce aux diodes de protection, mais le
  pont diviseur reste préférable si vous avez la résistance).

  Résumé complet du câblage CH340G ↔ GamePad :

   CH340G         │ Liaison                                      │ GamePad
  ────────────────┼──────────────────────────────────────────────┼─────────────────────────────────
   GND            │ fil direct                                   │ Pad 5 (GND)
   TXD            │ pont diviseur 1 kΩ / 3,3 kΩ (ou 1 kΩ en      │ Pad 1 (RXD)
                  │ série)                                       │
   RXD            │ fil direct                                   │ Pad 3 (TXD)
   5V / VCC / 3V3 │ (garder le cavalier sur VCC↔3V3, ne rien     │ Pad 4 (2.8 V) laissé libre
                  │ relier au GamePad)                           │
   —              │ bouton / fil volant vers GND pour démarrer   │ Pad 2 (UART BOOT) ↔ Pad 5 (GND)
                  │ en mode UART                                 │
  ──────
  Vos commandes prêtes pour COM10

  Depuis D:\www\wup-homebrew\wup-homebrew-2.10.1\menu (une fois soudé et le GamePad démarré en mode
  UART avec Pad 2 à la masse) :

    # 1. Test de communication
    python tools/flash/wuptool/wuptool.py --port COM10 info --no-poweroff

    # 2. Sauvegarde complète 32 Mio (~1h30-1h45, chargeur secteur branché)
    python tools/flash/gamepad_flash.py --port COM10 backup

    # 3. Installation de wup-homebrew
    python tools/flash/gamepad_flash.py --port COM10 install-cfw

  (N'oubliez pas de retirer le fil de boucle entre TXD et RXD avant de brancher le GamePad.) Dites-
  moi dès que vous êtes soudé et prêt à tester wuptool.py info !

──────────────────────────────────────────────────────────────────────────────────────────────────────
  Parfait, c'est exactement comme ça qu'il faut procéder (tout valider avant de toucher au
  GamePad).

  Pour le test de boucle sur COM10 seul, il faut temporairement un fil sur la breadboard entre :

  • le point milieu du pont diviseur (là où vous avez mesuré 2,753 V), et
  • la broche RXD du CH340G.

  Si ce fil n'était pas encore branché, ajoutez-le et dites-moi de relancer le test. S'il était
  déjà branché, dites-moi la tension mesurée sur RXD (à vide puis branché au point milieu).

────────────────────────────────────────────────────────────

  Validation 100 % réussie à travers votre pont diviseur 2,753 V sur COM10 !

  • Test 1 (ASCII @ 2,75 V) : OK
  • Test 2 (16 Kio binaires @ 2,75 V, 115200 bauds) : OK en 1,42 s (11 536 o/s — 0 erreur sur 16
  384 octets)

  Cela prouve à la fois que votre pont diviseur 1 kΩ / 3,3 kΩ est bien câblé, que la tension vers
  le GamePad est parfaitement sûre (2,753 V pour une logique 2,8 V) et que le CH340G décode sans
  aucune erreur un signal 2,75 V sur son entrée RXD à 115200 bauds.
  ──────
  Étapes suivantes pour brancher le GamePad

  1. Retirez le fil temporaire de boucle (entre le point milieu du pont diviseur et RXD du CH340G).
  2. Reliez vos fils soudés sur le GamePad à la breadboard :
      • Pad 5 (GND) → rail GND (commun avec le CH340G et la 3,3 kΩ)
      • Pad 1 (RXD GamePad) → point milieu du pont diviseur (2,753 V)
      • Pad 3 (TXD GamePad) → RXD du CH340G
      • Pad 2 (UART BOOT) → fil/bouton vers GND (uniquement pendant l'allumage en mode UART)
      • Pad 4 (2.8 V) → laisser libre
  3. Vérification rapide : pad 2 libre → le GamePad démarre normalement sur Nintendo, puis
  éteignez-le.
  4. Mode UART : maintenez Pad 2 relié à GND, appuyez sur Power (écran noir, normal), puis dites-
  moi quand lancer :
    python tools/flash/wuptool/wuptool.py --port COM10 info --no-poweroff


  Bon courage pour la soudure, je suis prêt dès que le GamePad est connecté !

──────────────────────────────────────────────────────────────────────────────────────────────────────