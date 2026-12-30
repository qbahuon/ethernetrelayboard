# NC1601 WEB_Relay_Con V.1

M0517LBN marqué sur la carte, identifié M0516LBN par OpenOCD. Limites retenues
64 Kio APROM et 4 Kio SRAM. Sorties actives à zéro, mode quasi-bidirectionnel.
Les relais 1 à 6 utilisent P4.2 puis P1.4 à P1.0 en ordre décroissant.
Les voies 7 et 8 sont bloquées car P0.0 et P0.1 déclenchent chacune les deux.
Les relais 9 à 16 utilisent P0.2, P0.3, P2.1 à P2.4, P4.0 et P4.1.
Ne plus utiliser les anciennes images cs14 ou cs10.

## Essai Ethernet sans flash

Brochage SPI1 avec CS P0.4 confirmé en GPIO (révision 6, banques 0 et 3). Avec Repos V2 installé, cartes assemblées
hors tension, charges débranchées, ST-Link sans fil 3,3 V et alimentation
12 V sur la carte bleue, lancer SPI1/test.cmd. La sonde vérifie le firmware,
exécute le test en RAM puis redémarre la carte. Vérifier la stabilité de la
révision et le changement de banque de 0 à 3. Aucun câble réseau nécessaire.

## Compilation

Depuis le dépôt, avec GNU Make, GCC Arm Embedded, binutils et newlib-nano
(testé avec GCC 14.2.1 et le BSP Nuvoton ci-dessous) :

```sh
git clone https://github.com/OpenNuvoton/M051BSP.git ../M051BSP
git -C ../M051BSP checkout 3ddb60f8a016f27ea0f94d9067653390295144be
make
```

Le script limite l'application aux 60 premiers Kio. La configuration commence
à 0xF000 (page de 512 octets). Une configuration valide existante est prioritaire.
Les avertissements nosys pour close, fstat, isatty et lseek concernent des
services système inutilisés. Horloge interne HIRC, SPI1 mode 0, cible 1 MHz
(fréquence réelle selon diviseur), CS manuel.

Le binaire expérimental build/nc1601-spi1.bin reste à valider sur matériel.
Le serveur HTTP commande les sorties par GET sans authentification.
Tester sans charges sur un réseau isolé.

La pile TCP suppose une requête dans un seul segment et ne gère pas les
retransmissions. Une requête longue ou segmentée peut échouer. Le tampon RX
accepte 767 octets utiles au maximum, en-têtes Ethernet inclus.

## Test réseau

La cible `make ping` produit une image ARP et ICMP sans HTTP à 192.168.1.150.
Utiliser PingV2/test.cmd avec les charges débranchées. Les adresses de
check.tcl correspondent au binaire fourni. Les vérifier avec nm après compilation.
Le dossier PingNC contient la version précédente avec un ordre MAC incorrect.

La banque 3 reçoit 00 24 58 10 54 55 aux offsets 0 à 5 pour la MAC
54:55:58:10:00:24. Le pilote relit les six registres avant de lancer la réception.
PING_RX compte les échos identifiés avant validation des sommes de contrôle.
TX_OK compte les émissions terminées par le contrôleur, ARP et ICMP confondus.
