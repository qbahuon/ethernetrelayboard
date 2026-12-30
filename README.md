# NC1601 WEB_Relay_Con V.1

Firmware expérimental pour M0516LBN, Cortex-M0, 64 Kio APROM et 4 Kio SRAM.
Vérifier le marquage et le PDID avant programmation. Le routage des relais P2/P0,
leur polarité et le CS restent à confirmer sur la carte. Tester sans charges.
Le code suppose que 0 coupe les relais. Utiliser uniquement sur un réseau isolé.
Le serveur HTTP commande les sorties par GET sans authentification.

## Compilation

Depuis le dépôt, avec GNU Make, GCC Arm Embedded, binutils et newlib-nano
(testé avec GCC 14.2.1 et le BSP Nuvoton ci-dessous) :

```sh
git clone https://github.com/OpenNuvoton/M051BSP.git ../M051BSP
git -C ../M051BSP checkout 3ddb60f8a016f27ea0f94d9067653390295144be
make CS=14
```

Le script limite l'application aux 60 premiers Kio. La configuration commence
à 0xF000 (page de 512 octets). Une configuration valide existante est prioritaire.
Les avertissements nosys pour close, fstat, isatty et lseek concernent des
services système inutilisés. Horloge interne HIRC, SPI0 mode 0, cible 1 MHz
(fréquence réelle selon diviseur), CS manuel.

## Choix de la variante

Hors tension, mesurer la continuité entre /CS de l’ENC28J60 et les GPIO.
CS=14 sélectionne P1.4, CS=10 P1.0, CS=46 P4.6 et CS=0 les trois.
P4.6 sert aussi à ICE_CLK. Les versions 46 et 0 peuvent couper la connexion SWD
et créer un conflit électrique avec la sonde. Éviter ces versions sans confirmation
du câblage, isolation de la sonde et possibilité de connexion sous reset.
Le mode 0 suppose que les trois lignes peuvent être pilotées ensemble.

## Programmation et contrôle local

Avec le fichier OpenOCD déjà utilisé pour cette sonde et cette cible, remplacer
carte.cfg par sa valeur réelle. Sauvegarder l’APROM avant programmation.
Éviter un effacement intégral pour conserver les paramètres.

```sh
openocd -f carte.cfg -c "init; reset halt; dump_image sauvegarde.bin 0x0 0x10000; shutdown"
openocd -f carte.cfg -c "program build/nc1601-cs14.bin verify reset exit 0x00000000"
ping 192.168.1.150
```

Utiliser un PC sur le même segment Ethernet, par exemple 192.168.1.20/24 si libre.
Le firmware ne gère ni DHCP ni passerelle. Si le ping échoue, vérifier l’IP sauvegardée
et les échanges ARP. Avec le fichier ELF et SWD, inspecter cfg.ip, enc_revision
(0 ou 255 suggère un problème SPI) et enc_ready (1 après validation des registres).
Contrôler CS, SCK, MOSI et MISO à l'analyseur logique. La LED de liaison ne valide
pas le SPI. Pour les anciennes révisions, consulter les errata Microchip ENC28J60
concernant les lectures MAC/MII à basse fréquence.

La pile TCP suppose une requête dans un seul segment et ne gère pas les
retransmissions. Une requête longue ou segmentée peut échouer. Le tampon RX
accepte 767 octets utiles au maximum, en-têtes Ethernet inclus.

## Diagnostic passif après activation imprévue des relais

Ne pas exploiter les variantes cs10/cs14 avec des charges. Le câblage et la
polarité de la NC1601 restent à mesurer. La cible `make diagnostic` remplace
l'application par un lecteur des entrées au repos. Aucun pilotage des sorties,
aucun SPI, aucun HTTP. La carte peut malgré tout activer un relais au reset.
Les scripts Windows du kit correspondent uniquement au binaire fourni
(diag à 0x2000005c, vérifier avec nm après toute recompilation).

Pour cartographier le connecteur, utiliser uniquement la carte noire isolée
de la carte bleue, en diagnostic, avec une résistance de 1 kΩ en série
vers GND. Lancer OpenOCD depuis le dossier du kit avec -f mesure.tcl après
les options ST-Link et numicro. Pendant la fenêtre de six secondes, toucher
une seule pastille de signal numérotée avec la résistance pendant une seconde.
Ne pas toucher aux alimentations. Refaire une mesure à vide pour contrôler
les parasites. Le test détecte seulement les entrées initialement hautes.
