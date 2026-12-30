# NC1601 WEB_Relay_Con V.1

M0517LBN marqué sur la carte, identifié M0516LBN par OpenOCD. Limites retenues
64 Kio APROM et 4 Kio SRAM. Sorties actives à zéro, mode quasi-bidirectionnel.
Les relais 1 à 6 utilisent P4.2 puis P1.4 à P1.0 en ordre décroissant.
Les voies 7 et 8 sont désactivées par défaut car P0.0 et P0.1 déclenchent chacune les deux.
Les relais 9 à 16 utilisent P0.2, P0.3, P2.1 à P2.4, P4.0 et P4.1.
Ne plus utiliser les anciennes images cs14 ou cs10.

## Firmware 1.0 RC2

Voir le [guide Windows, API et MQTT](NC1601-RC2/GUIDE.md).
Utiliser NC1601-RC2/flash.cmd sur la carte testée. Les dossiers WebNC,
PingV2 et SPI1 concernent les essais précédents. Ne pas utiliser PingNC,
qui a un ordre de registres MAC incorrect.

## Compilation

GCC Arm Embedded 14.2.1, binutils, newlib-nano, GNU Make et Python 3.

```sh
git clone https://github.com/OpenNuvoton/M051BSP.git ../M051BSP
git -C ../M051BSP checkout 3ddb60f8a016f27ea0f94d9067653390295144be
make full
arm-none-eabi-size build/nc1601.elf
```

Le résultat est build/nc1601.bin. Le code et la copie initiale des données
doivent tenir sous 0xF000. Les réglages occupent deux emplacements de 1 Kio
en 0xF000 et 0xF400. RAM 4 Kio, pile réservée 1 Kio. Les avertissements
nosys concernent des appels système inutilisés. La cible full utilise
APROM_main.c pour SPI1, ENC28J60 et GPIO, et les modules de firmware/ pour
l'application. Les cibles web, ping et diagnostic sont historiques.

## Vérification en émulation

Après compilation, mettre les outils ARM dans le PATH. Utiliser Python
avec unicorn 2.1.4 et playwright, Chromium dans /usr/bin/chromium et un
Mosquitto réservé aux tests sur la boucle locale, sans authentification.

```sh
python3 tests/arm.py
python3 tests/network.py
python3 tests/ui.py
# Dans un autre terminal, lancer mosquitto -p 31883
python3 tests/broker.py
```

Ces tests exécutent les fonctions du binaire sur CPU émulé, avec mise en
mémoire de trames synthétiques et simulation des accès Flash. Le test broker
relaie les données MQTT par socket locale. Le test UI fournit les réponses
émulées à Chromium. Ni le démarrage physique, ni les horloges, le watchdog,
le routage réel et Home Assistant ne sont validés par ces tests.

Pour assembler le kit Windows incluant le retour à WebNC, lancer
`python3 NC1601-RC2/package.py ../NC1601-RC2.zip` depuis la racine du dépôt.
Le script utilise les binaires versionnés.
