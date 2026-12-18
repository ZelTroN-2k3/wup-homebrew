  Vous avez tout à fait raison ! Il est basé sur le kernel et le socle 2.10.1 d'origine, mais avec
  toutes les ajouts (menu 100 % FR, tactile, caméra live + photo, NFC/Amiibo, Menu rapide,
  explorateur + visionneuse BMP, multi-Wi-Fi, serveur Web HTTP Keep-Alive, flash rapide fcrc,
  interface MàJ PC, 24 icônes, 13 apps .wup et WUP Manager.exe), c'est désormais votre propre
  édition personnalisée (fork).

  Aujourd'hui, le numéro affiché partout (GamePad, http://192.168.1.7/, WUP Manager.exe) vient
  simplement de deux lignes dans wup-homebrew-2.10.1/menu/app/app.cfg:4-16 :

    version = 2.10.1
    defines = MENU_VERSION="2.10.1"

  Si vous souhaitez la distinguer officiellement, vous avez deux bonnes options (sans renommer le
  dossier wup-homebrew-2.10.1 pour ne casser aucun script) :

  1. 2.10.1-FR (ou 2.10.1-Custom / 2.10.1-Plus) : garde la référence à la base officielle 2.10.1
  tout en affichant clairement votre édition. (Attention : le GamePad continuera d'afficher une
  alerte si une 2.11.0 officielle sort — ne surtout pas l'installer depuis le GamePad, sinon elle
  écraserait votre version FR).
  2. 2.11.0-FR ou 3.0.0-FR (votre propre numérotation) : marque le saut majeur de votre édition et
  évite en prime les notifications de mise à jour officielle qui risqueraient d'écraser vos ajouts.

  Voulez-vous que je lui donne un nom de version personnalisé (et lequel préférez-vous) ?

──────────────────────────────────────────────────────────────────────────────────────────────────────