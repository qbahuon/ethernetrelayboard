# NC1601 · 1.0 RC2

Version de validation pour WEB_Relay_Con V.1, contrôleur marqué M0517LBN,
PDID 0x10005a00, ENC28J60 sur SPI1, CS P0.4. Les essais matériels précédents ont validé
Ping V2 et WebNC. Cette version plus complète doit être validée avant usage.

## Premier essai sous Windows

1. Extraire le dossier NC1601-RC2 dans C:\test à côté de xpack-openocd-0.12.0-7.
2. Hors tension, débrancher les charges des contacts des relais. Assembler les cartes.
   Garder le câblage SWD validé (SWDIO, SWCLK, RST, GND commun).
   Laisser le fil 3,3 V du ST-Link débranché. Retirer tout pont RESET-GND.
3. Brancher Ethernet au réseau local de confiance, USB du ST-Link puis alimentation
   12 V sur la carte bleue. Ne jamais mettre le 12 V sur la carte noire.
4. Dans CMD, lancer les commandes ci-dessous et répondre O.

```cmd
cd /d C:\test\NC1601-RC2
flash.cmd
```

Le script remplace l’application, vérifie la Flash, puis effectue un ping et deux GET.
Résultat dans resultat.txt. Ouvrir http://192.168.1.150/ et vérifier les LED sans cliquer.
En cas de déclenchement inattendu, couper le 12 V. Pour revenir à WebNC, lancer
`C:\test\NC1601-RC2\WebNC\flash.cmd` dans les mêmes conditions. Cela conserve les réglages
RC2. Un nouveau flash RC2 récupère ses réglages, y compris les éventuels démarrages ON.
Le script teste uniquement l’adresse et le port d’usine sans authentification.

## Réglages

- 16 sorties configurables, 7 et 8 désactivées par défaut. L'état affiché est celui commandé.
  Les contacts physiques ne fournissent aucun retour au microcontrôleur.
- Interrupteur, lumière, impulsion de 10 à 60 000 ms, prise ou désactivation.
  Groupes 1 à 8. Masquer un relais le retire du tableau de bord. Pour empêcher
  les commandes API et MQTT, sélectionner Désactivé. Les sorties démarrent OFF
  par défaut. Une option ON choisie s'applique aussi après coupure ou watchdog.
- Une plage quotidienne par voie, heures locales, décalage UTC fixe en minutes.
  Pas de changement d'heure automatique. Renseigner un serveur NTP IPv4 local.
  Le déclenchement se fait à la minute prévue après synchronisation, sans rattrapage.
  Le mode impulsion démarre une impulsion à l'heure de début.
- IP par défaut 192.168.1.150/24, port 80. Si DHCP est activé, chercher l'adresse
  dans les baux du routeur. Après 30 s sans bail, la carte utilise l’IP de secours
  et continue à chercher un bail. Réserver cette IP. Pour plusieurs cartes,
  changer aussi la MAC avant de les raccorder ensemble (six octets décimaux
  séparés par des points, par exemple 2.0.0.1.2.3 pour 02:00:00:01:02:03).
- Système permet d'activer HTTP Basic, utilisateur admin. Au départ, accès libre.
  Choisir un mot de passe dédié de 8 à 24 octets. * conserve un secret. Vide le supprime.
  HTTP et MQTT sont en clair. Isoler la carte, sans redirection de ports Internet.
  Les secrets sont stockés en Flash, exclus des lectures API et des exports.
- Le titre accepte 24 octets et les noms 15, accents compris. Éviter les caractères
  |, guillemets doubles, chevrons et antislash. Export JSON et réimport via Système.
  L'import écrit les voies successivement, puis le titre et, au choix, MQTT et réseau.
  Une interruption peut produire un import partiel. Importer uniquement ses propres
  fichiers de confiance. Vérifier la MAC et l'IP avant import sur une autre carte.
  Ne pas enregistrer ni importer pendant une impulsion. Les sauvegardes alternent
  entre deux emplacements avec contrôle CRC. Réseau et MQTT redémarrent la carte.
  La réinitialisation remet les valeurs d'usine, sans effacement sécurisé des anciennes pages.

## Home Assistant et Mosquitto

Installer Mosquitto broker et configurer l'intégration MQTT de Home Assistant.
Créer un compte local dédié sans privilèges administrateur. Autoriser la publication
sur le préfixe de la carte et homeassistant/…/config et l'abonnement aux commandes
et à homeassistant/status. Dans MQTT, saisir l'IPv4 du serveur, port 1883,
utilisateur (16 octets), mot de passe (24 octets), préfixe unique et activer
MQTT et la découverte. Après redémarrage, consulter les appareils de l'intégration.
Home Assistant n'a pas encore été testé en conditions réelles.

Le préfixe par défaut dérive de l'identifiant du microcontrôleur. Il accepte 1 à 16
caractères alphanumériques, tiret ou souligné. Pour un préfixe tableau1, publier
ON ou OFF sur tableau1/set/1 et lire tableau1/state/1. Pour une impulsion publier
PRESS. Les boutons généraux utilisent tableau1/set/off et tableau1/set/restart avec PRESS.
Ne jamais retenir les commandes. État de connexion sur tableau1/available.
La découverte publie switch, light, button, deux capteurs (version, uptime) et
deux boutons de maintenance. Les sorties désactivées ne sont pas annoncées.
Un changement de type peut nécessiter un nettoyage des anciennes entités.
Désactiver la découverte ne supprime pas automatiquement les annonces déjà conservées.

## API HTTP locale

```cmd
curl.exe http://192.168.1.150/api/status
curl.exe http://192.168.1.150/api/config
curl.exe http://192.168.1.150/api/relay/1
```

Avec authentification ajouter `-u admin` pour saisir le mot de passe. Les POST
requièrent l'en-tête X-NC: 1. Les exemples ci-dessous actionnent des sorties.

```cmd
curl.exe -X POST -H "X-NC: 1" http://192.168.1.150/api/relay/1/on
curl.exe -X POST -H "X-NC: 1" http://192.168.1.150/api/relay/1/off
curl.exe -X POST -H "X-NC: 1" "http://192.168.1.150/api/relay/1/pulse?ms=500"
curl.exe -X POST -H "X-NC: 1" http://192.168.1.150/api/all/off
```

GET /api/version renvoie aussi le statut. POST /api/relay/N/ accepte on, off,
toggle, pulse ou pulse?ms=500. Même syntaxe pour /api/group/N/. /api/all/on,
 /api/all/off et /api/restart sont des POST. Les bits de enabled et mask vont
de R1 (bit 0) à R16 (bit 15). Pour automatiser, préférer on et off à toggle.
La modification des réglages passe par POST /api/config, corps texte séparé
par |, tel que produit par l'interface, 175 octets maximum.

## Limites

Pile IPv4 compacte avec une requête HTTP à la fois et une connexion MQTT 3.1.1 QoS 0.
Sérialiser les appels, vérifier les états et recharger la page si nécessaire.
Le client se reconnecte sur perte de connexion. Il ne garantit pas la livraison.
Aucun cloud requis. Pas d'OTA, HTTPS, TLS, DNS ni journal persistant.
Ne pas employer comme dispositif de sécurité ou pour une charge dont le
déclenchement imprévu pourrait être dangereux.

## Changements RC2

La configuration RC1 est conservée, mot de passe compris. Dans Relais, choisir
R7 ou R8 et changer le Type. Les deux sorties peuvent entraîner les deux relais
sur la carte testée. Les associations P0.0 vers R7 et P0.1 vers R8 restent
à vérifier sur une carte où les deux voies sont indépendantes.

La ligne CPU affiche le pourcentage d’échantillons du minuteur hors boucle
de scrutation sur la dernière seconde. La scrutation inclut les tâches de fond.
Il ne s’agit pas du taux d’occupation total du cœur. La RAM statique inclut
l’alignement. Le pic de pile est estimé depuis le démarrage par marquage de
la zone inutilisée. Les trois valeurs proviennent de /api/status.
