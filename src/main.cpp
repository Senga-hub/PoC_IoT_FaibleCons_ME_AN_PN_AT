#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME680.h>
#include <LiquidCrystal_I2C.h>
#include "config.h"
#include <ESP_Mail_Client.h>
#include <WiFi.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <driver/gpio.h>
#include <math.h>
// Configuration SMTP
#define SMTP_HOST "smtp.gmail.com"
#define SMTP_PORT 465
// Configuration du seuil d'humidite
#define HUMIDITE_PIN 5
#define BUZZER_PIN 4
#define DUREE_BIP 200
#define DUREE_SILENCE DUREE_BIP

// Le timer alterne le buzzer meme pendant les operations Wi-Fi.
esp_timer_handle_t timerBuzzer = nullptr;
bool alerteActive = false;
portMUX_TYPE verrouBuzzer = portMUX_INITIALIZER_UNLOCKED;
int64_t debutAlerteUs = 0;
#define SEUIL_HUMIDITE 60.0
// Configuration du chauffage
#define CHAUFFAGE_PIN 18
// Seuils de temperature et d'humidite (a adapter avec ceux qu'on a decides)
// SEUIL_HUMIDITE (30) sert de seuil maximum pour le deshumidificateur
#define SEUIL_TEMP_MIN 15.0
#define SEUIL_TEMP_MAX 35.0
#define SEUIL_HUMIDITE_MIN 30.0
#define HYSTERESIS_TEMP 0.5
#define HYSTERESIS_HUM 2.0
// Configuration du Light Sleep
#define uS_TO_mS_FACTOR 1000ULL
#define TIME_TO_SLEEP 10000
// Niveaux de vigilance : 0 = base, 1 = standard, 2 = eleve
// Pres des seuils : on mesure plus souvent et on est plus sensible aux variations
// Loin des seuils : on dort plus longtemps et on ignore les petites variations
const unsigned long dureesVeille[3] = {60000, 30000, 10000};
const float seuilVariationTemp[3] = {1.0, 0.5, 0.2};
const float seuilVariationHum[3] = {6.0, 3.0, 1.0};
int vigilanceTemp = 1;
int vigilanceHum = 1;
// Message de vie : envoi force toutes les 30 minutes
#define MESSAGE_DE_VIE 1800000
SMTPSession smtp;
bool mail_envoye = false;
// Initialisation des composants
Adafruit_BME680 bme;
LiquidCrystal_I2C lcd(0x27, 16, 2);
// Feeds Adafruit IO
AdafruitIO_Feed *feedTemperature = io.feed("temperature");
AdafruitIO_Feed *feedHumidite = io.feed("humidity");
AdafruitIO_Feed *feedChauffage = io.feed("chauffage");
AdafruitIO_Feed *feedDeshum = io.feed("deshumidificateur");
// Configuration du bouton
const int pinBouton = 34;
bool ecranAllume = false;
const unsigned long intervalleLCD = 3000;
unsigned long dernierChangementLCD = 0;
bool pageActionneurs = false;
bool etatBouton = LOW;
bool dernierEtatBouton = LOW;
// Gestion de l'anti-rebond
unsigned long dernierRebond = 0;
const unsigned long dureeRebond = 50;
// Variables de mesure
float temperature = 0.0;
float humidite = 0.0;
bool mesureValide = false;
// Dernieres valeurs transmises
float derniereTemperatureEnvoyee = 0.0;
float derniereHumiditeEnvoyee = 0.0;
bool premierEnvoi = true;
unsigned long derniereTransmission = 0;
// Etat du chauffage et du deshumidificateur (simule : moniteur serie + dashboard)
bool chauffageActif = false;
bool deshumActif = false;
bool etatChange = false;
// Gestion du temps
unsigned long derniereMesure = 0;
unsigned long intervalleMesure = TIME_TO_SLEEP;
bool premiereMesure = true;
// Fonction d'envoi de mail
bool envoyerMail() {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("WiFi non connecte");
        return false;
    }

    Session_Config config;
    config.server.host_name = SMTP_HOST;
    config.server.port = SMTP_PORT;
    config.login.email = AUTHOR_EMAIL;
    config.login.password = AUTHOR_PASSWORD;
    config.login.user_domain = "";
    SMTP_Message message;
    message.sender.name = "ESP32";
    message.sender.email = AUTHOR_EMAIL;
    message.subject = "Alerte humidite";
    message.addRecipient("Destinataire", RECIPIENT_EMAIL);
    String texte = "Attention, humidite trop elevee : "
    + String(humidite, 2) + " %";
    message.text.content = texte.c_str();
    if (!smtp.connect(&config)) {
        Serial.println(smtp.errorReason());
        return false;
    }

    if (!MailClient.sendMail(&smtp, &message)) {
        Serial.println(smtp.errorReason());
        return false;
    }

    Serial.println("Mail envoye !");
    return true;
}

// Affichage LCD : mesures ou etat des actionneurs
void afficherLCD() {
    lcd.setCursor(0, 0);
    lcd.print("                ");
    lcd.setCursor(0, 1);
    lcd.print("                ");
    lcd.setCursor(0, 0);
    if (pageActionneurs) {
        lcd.print("Chauffage : ");
        lcd.print(chauffageActif ? "ON" : "OFF");
        lcd.setCursor(0, 1);
        lcd.print("Deshumid. : ");
        lcd.print(deshumActif ? "ON" : "OFF");
    } else if (mesureValide) {
        lcd.print("Temp : ");
        lcd.print(temperature, 1);
        lcd.write(223);
        lcd.print("C");
        lcd.setCursor(0, 1);
        lcd.print("Hum  : ");
        lcd.print(humidite, 1);
        lcd.print(" %");
    } else {
        lcd.print("Mesure indispo.");
    }
}

void gererAlternanceLCD() {
    if (!ecranAllume) return;
    unsigned long ecoule = millis() - dernierChangementLCD;
    if (ecoule >= intervalleLCD) {
        unsigned long pages = ecoule / intervalleLCD;
        dernierChangementLCD += pages * intervalleLCD;
        if (pages % 2) pageActionneurs = !pageActionneurs;
        afficherLCD();
    }
}

// Fonction de gestion du bouton
void gererBouton() {
    bool lecture = digitalRead(pinBouton);
    if (lecture != dernierEtatBouton) {
        dernierRebond = millis();
    }

    if (millis() - dernierRebond >= dureeRebond) {
        if (lecture != etatBouton) {
            etatBouton = lecture;
            if (etatBouton == HIGH) {
                ecranAllume = !ecranAllume;
                if (ecranAllume) {
                    lcd.display();
                    lcd.backlight();
                    pageActionneurs = false;
                    dernierChangementLCD = millis();
                    afficherLCD();

                    Serial.println("LCD : ON");
                } else {
                    lcd.noDisplay();
                    lcd.noBacklight();
                    Serial.println("LCD : OFF");
                }

            }

        }

    }

    dernierEtatBouton = lecture;
    gererAlternanceLCD();
}

// Alerte sonore intermittente : 200 ms ON / 200 ms OFF
void callbackBuzzer(void *arg) {
    portENTER_CRITICAL(&verrouBuzzer);
    if (!alerteActive) { portEXIT_CRITICAL(&verrouBuzzer); return; }
    int64_t phase = (esp_timer_get_time() - debutAlerteUs) %
                    ((DUREE_BIP + DUREE_SILENCE) * 1000LL);
    digitalWrite(BUZZER_PIN, phase < DUREE_BIP * 1000LL ? HIGH : LOW);
    portEXIT_CRITICAL(&verrouBuzzer);
}

void actualiserAlerte(bool active) {
    if (active == alerteActive || timerBuzzer == nullptr) return;
    if (active) {
        portENTER_CRITICAL(&verrouBuzzer);
        debutAlerteUs = esp_timer_get_time();
        alerteActive = true;
        portEXIT_CRITICAL(&verrouBuzzer);
        digitalWrite(BUZZER_PIN, HIGH);
        if (esp_timer_start_periodic(timerBuzzer, DUREE_BIP * 1000ULL) == ESP_OK) {
            Serial.println("Buzzer : alerte intermittente ON");
        } else {
            portENTER_CRITICAL(&verrouBuzzer);
            alerteActive = false;
            digitalWrite(BUZZER_PIN, LOW);
            portEXIT_CRITICAL(&verrouBuzzer);
            Serial.println("Erreur timer buzzer");
        }
    } else {
        esp_timer_stop(timerBuzzer);
        portENTER_CRITICAL(&verrouBuzzer);
        alerteActive = false;
        digitalWrite(BUZZER_PIN, LOW);
        portEXIT_CRITICAL(&verrouBuzzer);
        Serial.println("Buzzer : OFF");
    }
}

// Fonction de regulation du chauffage et du deshumidificateur (avec hysteresis)
void reguler() {
    bool ancienChauffage = chauffageActif;
    bool ancienDeshum = deshumActif;
    // Chauffage : s'allume sous le seuil mini, s'eteint un peu au dessus
    if (temperature < SEUIL_TEMP_MIN) {
        chauffageActif = true;
    } else if (temperature >= SEUIL_TEMP_MIN + HYSTERESIS_TEMP) {
        chauffageActif = false;
    }

    // Securite : pas de chauffage si on depasse le seuil maxi
    if (temperature >= SEUIL_TEMP_MAX) {
        chauffageActif = false;
    }

    // Deshumidificateur : s'allume au dessus du seuil, s'eteint un peu en dessous
    if (humidite > SEUIL_HUMIDITE) {
        deshumActif = true;
    } else if (humidite <= SEUIL_HUMIDITE - HYSTERESIS_HUM) {
        deshumActif = false;
    }

    digitalWrite(CHAUFFAGE_PIN, chauffageActif ? HIGH : LOW);
    digitalWrite(HUMIDITE_PIN, deshumActif ? HIGH : LOW);
    // Si un etat a change, on le signale
    if (ancienChauffage != chauffageActif || ancienDeshum != deshumActif) {
        etatChange = true;
        Serial.print("Chauffage : ");
        Serial.print(chauffageActif ? "ON" : "OFF");
        Serial.print(" | Deshumidificateur : ");
        Serial.println(deshumActif ? "ON" : "OFF");
    }

}

// Calcul du niveau de vigilance selon la distance au seuil le plus proche
int calculerVigilance(float valeur, float seuilMin, float seuilMax) {
    // Hors des seuils : vigilance elevee
    if (valeur <= seuilMin || valeur >= seuilMax) {
        return 2;
    }

    float plage = seuilMax - seuilMin;
    float distance = min(valeur - seuilMin, seuilMax - valeur);
    if (distance < 0.10 * plage) {
        return 2;
    } else if (distance < 0.25 * plage) {
        return 1;
    }

    return 0;
}

// Fonction d'acquisition des mesures
void mesurer() {
    if (bme.performReading()) {
        temperature = bme.temperature;
        humidite = bme.humidity;
        mesureValide = true;
        // Regulation du chauffage et du deshumidificateur
        reguler();
        // Niveau de vigilance : il change la duree de veille et les ecarts
        vigilanceTemp = calculerVigilance(temperature, SEUIL_TEMP_MIN, SEUIL_TEMP_MAX);
        vigilanceHum = calculerVigilance(humidite, SEUIL_HUMIDITE_MIN, SEUIL_HUMIDITE);
        intervalleMesure = dureesVeille[max(vigilanceTemp, vigilanceHum)];
        // Affichage moniteur serie
        Serial.println("--------------------");
        Serial.print("Temperature : ");
        Serial.print(temperature, 2);
        Serial.println(" C");
        Serial.print("Humidite : ");
        Serial.print(humidite, 2);
        Serial.println(" %");
        Serial.print("Vigilance temp/hum : ");
        Serial.print(vigilanceTemp);
        Serial.print("/");
        Serial.println(vigilanceHum);
        // Actualisation du LCD si allume
        if (ecranAllume) {
            afficherLCD();
        }

        actualiserAlerte(temperature < SEUIL_TEMP_MIN ||
                         temperature > SEUIL_TEMP_MAX ||
                         humidite < SEUIL_HUMIDITE_MIN ||
                         humidite > SEUIL_HUMIDITE);

    } else {
        mesureValide = false;
        actualiserAlerte(false);
        Serial.println("Erreur de mesure");
        // Securite : capteur en erreur, on coupe le chauffage et le deshumidificateur
        if (chauffageActif || deshumActif) etatChange = true;
        chauffageActif = false;
        deshumActif = false;
        digitalWrite(CHAUFFAGE_PIN, LOW);
        digitalWrite(HUMIDITE_PIN, LOW);
        if (ecranAllume) afficherLCD();
    }

}

// Verification de la necessite d'une transmission
bool transmissionNecessaire() {
    if (!mesureValide) {
        return false;
    }

    // Transmission obligatoire au premier demarrage
    if (premierEnvoi) {
        Serial.println("Premier envoi");
        return true;
    }

    // Un changement d'etat du chauffage ou du deshumidificateur doit etre transmis
    if (etatChange) {
        Serial.println("Changement d'etat");
        return true;
    }

    // Message de vie
    if (millis() - derniereTransmission >= MESSAGE_DE_VIE) {
        Serial.println("Message de vie");
        return true;
    }

    // Comparaison avec les dernieres valeurs envoyees
    float ecartTemperature =
    fabsf(temperature - derniereTemperatureEnvoyee);
    float ecartHumidite =
    fabsf(humidite - derniereHumiditeEnvoyee);
    Serial.print("Variation temperature : ");
    Serial.print(ecartTemperature, 2);
    Serial.println(" C");
    Serial.print("Variation humidite : ");
    Serial.print(ecartHumidite, 2);
    Serial.println(" %");
    // Les ecarts depend du niveau de vigilance (base / standard / eleve)
    return ecartTemperature >= seuilVariationTemp[vigilanceTemp] ||
    ecartHumidite >= seuilVariationHum[vigilanceHum];
}

// Fonction de connexion Adafruit IO
bool connecterAdafruit() {
    Serial.println("WiFi : ON");
    WiFi.mode(WIFI_STA);
    Serial.println("Connexion a Adafruit IO...");
    io.connect();
    unsigned long debutConnexion = millis();
    while (io.status() != AIO_CONNECTED &&
    millis() - debutConnexion < 10000) {
        io.run();
        gererBouton();
        delay(10);
    }

    if (io.status() == AIO_CONNECTED &&
    WiFi.status() == WL_CONNECTED) {
        Serial.println("Adafruit IO connecte !");
        return true;
    } else {
        Serial.println("Echec connexion Adafruit IO");
        return false;
    }

}

// Fonction de publication MQTT
void publierMQTT() {
    if (io.status() == AIO_CONNECTED && mesureValide) {
        bool tempOK = feedTemperature->save(temperature);
        bool humOK = feedHumidite->save(humidite);
        // Etat du chauffage et du deshumidificateur
        bool chauffageOK = feedChauffage->save(chauffageActif ? 1 : 0);
        bool deshumOK = feedDeshum->save(deshumActif ? 1 : 0);
        if (tempOK && humOK && chauffageOK && deshumOK) {
            // Memorisation des valeurs transmises
            derniereTemperatureEnvoyee = temperature;
            derniereHumiditeEnvoyee = humidite;
            premierEnvoi = false;
            derniereTransmission = millis();
            etatChange = false;
            Serial.println("MQTT : mesures publiees");
        } else {
            Serial.println("MQTT : erreur de publication");
        }

    } else {
        Serial.println("MQTT : publication impossible");
    }

}

// Fonction de desactivation du Wi-Fi
void desactiverWiFi() {
    WiFi.disconnect();
    WiFi.mode(WIFI_OFF);
    Serial.println("WiFi : OFF");
}

// Fonction de mise en Light Sleep
void mettreEnVeille(unsigned long duree) {
    if (duree == 0) {
        return;
    }

    // Reveil aussi pour changer de page LCD, sans nouvelle mesure.
    if (ecranAllume) {
        unsigned long ecouleLCD = millis() - dernierChangementLCD;
        if (ecouleLCD >= intervalleLCD) return;
        unsigned long restantLCD = intervalleLCD - ecouleLCD;
        if (restantLCD < duree) duree = restantLCD;
    }

    // Reveil automatique avant la prochaine mesure ou page LCD
    esp_sleep_enable_timer_wakeup(
    duree * uS_TO_mS_FACTOR
    );
    // Reveil lors d'un appui ou relachement du bouton
    if (digitalRead(pinBouton) == LOW) {
        gpio_wakeup_enable(
        GPIO_NUM_34,
        GPIO_INTR_HIGH_LEVEL
        );
    } else {
        gpio_wakeup_enable(
        GPIO_NUM_34,
        GPIO_INTR_LOW_LEVEL
        );
    }

    esp_sleep_enable_gpio_wakeup();
    if (!alerteActive) {
        Serial.print("Light Sleep : ");
        Serial.print(duree);
        Serial.println(" ms");
    }
    Serial.flush();
    // En alerte, reveil au prochain changement sonore, sans acquisition.
    if (alerteActive) {
        int64_t pas = DUREE_BIP * 1000LL;
        int64_t restant = pas - (esp_timer_get_time() - debutAlerteUs) % pas;
        uint64_t veilleUs = duree * uS_TO_mS_FACTOR;
        if ((uint64_t)restant < veilleUs) veilleUs = restant;
        if (veilleUs < 3000) { delay(3); return; }
        esp_sleep_enable_timer_wakeup(veilleUs);
    }
    // Mise en veille
    esp_err_t resultat = esp_light_sleep_start();
    if (resultat != ESP_OK) {
        Serial.print("Erreur Light Sleep : ");
        Serial.println(resultat);
        delay(10);
        return;
    }

    // Identification de la cause du reveil
    esp_sleep_wakeup_cause_t cause =
    esp_sleep_get_wakeup_cause();
    if (cause == ESP_SLEEP_WAKEUP_GPIO) {
        Serial.println("Reveil par bouton");
        gererBouton();
        delay(dureeRebond + 5);
        gererBouton();
    } else if (cause == ESP_SLEEP_WAKEUP_TIMER && !alerteActive) {
        Serial.println("Reveil par temporisateur");
    }

}

// Initialisation du systeme
void setup() {
    Serial.begin(115200);
    Wire.begin(21, 22);
    // Initialisation de la sortie humidite
    pinMode(HUMIDITE_PIN, OUTPUT);
    digitalWrite(HUMIDITE_PIN, LOW);
    pinMode(BUZZER_PIN, OUTPUT);
    digitalWrite(BUZZER_PIN, LOW);
    esp_timer_create_args_t args = {};
    args.callback = callbackBuzzer;
    args.name = "buzzer";
    if (esp_timer_create(&args, &timerBuzzer) != ESP_OK) {
        timerBuzzer = nullptr;
        Serial.println("Erreur creation timer buzzer");
    }
    // Initialisation de la sortie chauffage
    pinMode(CHAUFFAGE_PIN, OUTPUT);
    digitalWrite(CHAUFFAGE_PIN, LOW);
    // Initialisation du bouton
    pinMode(pinBouton, INPUT);
    // Initialisation du BME680
    if (!bme.begin(0x77)) {
        Serial.println("BME680 introuvable !");
        while (1) {
            delay(1000);
        }

    }

    bme.setTemperatureOversampling(BME680_OS_8X);
    bme.setHumidityOversampling(BME680_OS_2X);
    bme.setIIRFilterSize(BME680_FILTER_SIZE_3);
    bme.setGasHeater(0, 0);
    // Initialisation du LCD
    lcd.init();
    lcd.clear();
    lcd.noDisplay();
    lcd.noBacklight();
    // Wi-Fi desactive par defaut
    WiFi.mode(WIFI_OFF);
    Serial.println("Systeme initialise !");
    Serial.println("LCD : OFF");
    Serial.println("WiFi : OFF");
}

// Boucle principale
void loop() {
    // Gestion du bouton
    gererBouton();
    // Acquisition selon le niveau de vigilance
    if (premiereMesure ||
    millis() - derniereMesure >= intervalleMesure) {
        premiereMesure = false;
        derniereMesure = millis();
        // Acquisition et affichage
        mesurer();
        // Verification de la necessite d'un envoi
        if (transmissionNecessaire()) {
            Serial.println("Transmission necessaire");
            // Connexion uniquement si necessaire
            if (connecterAdafruit()) {
                publierMQTT();
                // Temps de traitement MQTT
                unsigned long debutEnvoi = millis();
                while (millis() - debutEnvoi < 500) {
                    io.run();
                    gererBouton();
                    delay(10);
                }

            }

            // Coupure du Wi-Fi apres transmission
            desactiverWiFi();
        } else if (mesureValide) {
            Serial.println("Variation insuffisante");
            Serial.println("Aucune transmission MQTT");
            Serial.println("WiFi maintenu OFF");
        }

        Serial.println("--------------------");
    }

    // Stabilisation du bouton avant la veille
    if (millis() - dernierRebond < dureeRebond) {
        delay(5);
        return;
    }

    // Calcul du temps restant avant la prochaine mesure
    unsigned long tempsEcoule =
    millis() - derniereMesure;
    if (tempsEcoule < intervalleMesure) {
        unsigned long tempsRestant =
        intervalleMesure - tempsEcoule;
        // Mise en Light Sleep
        mettreEnVeille(tempsRestant);
    }

}

