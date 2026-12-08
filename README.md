# Prototype IoT basse consommation

Ce projet mesure la température et l’humidité avec un ESP32 et un BME680. Il affiche les mesures sur un écran LCD, déclenche un buzzer en cas de dépassement des seuils et publie les mesures et l’état des actionneurs sur Adafruit IO. Le Wi-Fi est activé uniquement lors d’une transmission; l’ESP32 utilise le mode Light Sleep entre les mesures.

## Matériel

- ESP32 DevKit (ESP32-WROOM-32)
- BME680 en I²C
- Écran LCD 16×2 avec adaptateur I²C
- Bouton poussoir et résistance de 10 kΩ
- Buzzer compatible avec une sortie logique 3,3 V
- Câbles Dupont et câble USB de données
- Compte Adafruit IO et réseau Wi-Fi

Le firmware calcule les états du chauffage et du déshumidificateur, commute GPIO 18 et GPIO 5 et les publie sur le dashboard; les relais et actionneurs physiques restent à câbler et à tester séparément. Le voyant rouge représenté sur le schéma n’est pas utilisé par le firmware actuel. Pour le test décrit ici, ne branchez pas de chauffage ou d’appareil secteur.

## Branchement

![Schéma de branchement du prototype](poc-iot_final_schéma.png)

| Module | Broche ESP32 | Connexion |
| --- | --- | --- |
| BME680 | 3V3, GND | VIN sur 3V3, GND commun |
| BME680 | GPIO 21 | SDA (SDI sur certains modules) |
| BME680 | GPIO 22 | SCL (SCK sur certains modules) |
| LCD I²C | 3V3 ou alimentation adaptée, GND | VCC et GND |
| LCD I²C | GPIO 21, GPIO 22 | SDA, SCL (bus partagé avec le BME680) |
| Bouton | GPIO 34 | Une borne du bouton; l’autre borne au 3V3 |
| Résistance bouton | GPIO 34, GND | 10 kΩ entre GPIO 34 et GND (pull-down externe) |
| Buzzer | GPIO 4, GND | Signal sur GPIO 4, masse sur GND |
| Sortie chauffage | GPIO 18 | Signal logique destiné à l’entrée d’un module relais |
| Sortie déshumidificateur | GPIO 5 | Signal logique destiné à l’entrée d’un module relais |

Reliez toutes les masses (GND) ensemble. Le GPIO 34 est une entrée seule et ne possède pas de résistance pull-up/pull-down interne: la résistance externe du bouton est nécessaire. Le BME680 est initialisé à l’adresse I²C `0x77` et le LCD à `0x27`; adaptez le code si vos modules utilisent d’autres adresses.

**Attention à la tension du LCD :** certains adaptateurs I²C alimentés en 5 V tirent aussi SDA et SCL vers 5 V, ce qui peut endommager l’ESP32. Vérifiez le niveau logique de votre module et utilisez un convertisseur de niveau I²C si nécessaire. Pour tout actionneur réel, utilisez un module de commande adapté et faites vérifier le câblage de puissance; ne reliez jamais une charge secteur directement à l’ESP32 ou à une breadboard.

## Configuration

Le fichier `include/config.h` contient des identifiants privés et est volontairement ignoré par Git. Créez-le localement et remplacez les valeurs d’exemple par vos identifiants :

```cpp
#pragma once

#define IO_USERNAME "votre_nom_utilisateur_adafruit"
#define IO_KEY "votre_cle_adafruit_io"
#define WIFI_SSID "nom_du_wifi"
#define WIFI_PASS "mot_de_passe_wifi"

#define AUTHOR_EMAIL "adresse_gmail_expediteur"
#define AUTHOR_PASSWORD "mot_de_passe_application_gmail"
#define RECIPIENT_EMAIL "adresse_destinataire"

#include "AdafruitIO_WiFi.h"
```

Pour l’envoi SMTP Gmail, utilisez un mot de passe d’application lorsque la validation en deux étapes est activée, et non le mot de passe habituel du compte. Ne publiez pas ce fichier et ne commitez jamais vos clés ou mots de passe.

## Compiler et téléverser

1. Installez Visual Studio Code et l’extension **PlatformIO IDE**.
2. Clonez le dépôt et ouvrez son dossier racine dans VS Code.
3. Créez `include/config.h` comme décrit ci-dessus. Vérifiez que le câble USB permet le transfert de données et que le port série de l’ESP32 est détecté.
4. Laissez PlatformIO installer les bibliothèques déclarées dans `platformio.ini`.
5. Compilez puis téléversez le programme depuis la barre PlatformIO, ou utilisez le terminal PlatformIO :

	```sh
	pio run
	pio run --target upload
	```

6. Ouvrez le moniteur série à 115200 bauds :

	```sh
	pio device monitor --baud 115200
	```

Si le téléversement reste bloqué sur la connexion, maintenez le bouton **BOOT** de l’ESP32 pendant le début du transfert, puis relâchez-le lorsque l’écriture démarre.

## Tester le prototype

1. À la mise sous tension, vérifiez dans le moniteur série que le BME680 est détecté et que les premières mesures de température et d’humidité apparaissent. Le LCD reste éteint au démarrage.
2. Appuyez sur le bouton pour allumer ou éteindre le LCD. Lorsqu’il est allumé, l’écran alterne entre les mesures et l’état des sorties.
3. Connectez l’ESP32 à Internet. Le programme tente une connexion à Adafruit IO lors de la première transmission, d’un changement d’état, d’une variation suffisante des mesures ou du message de vie. Le Wi-Fi est ensuite coupé; l’absence de connexion permanente est donc normale.
4. Consultez le [dashboard Adafruit IO](https://io.adafruit.com/Nicolas_Perez/dashboards/miniprojet-iot). Les feeds utilisés par le code sont `temperature`, `humidity`, `chauffage` et `deshumidificateur`.
5. Pour vérifier le buzzer sans modifier les seuils, faites varier l’environnement du capteur avec prudence. Les seuils définis dans `src/main.cpp` sont 15 °C et 35 °C pour la température, et 30 % et 60 % pour l’humidité.

Les mesures sont espacées de 10, 30 ou 60 secondes selon la proximité des seuils. Une alarme sonore intermittente signale une mesure hors des seuils; une erreur du BME680 apparaît dans le moniteur série et les sorties sont désactivées.

