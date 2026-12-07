
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME680.h>
#include <LiquidCrystal_I2C.h>
#include "config.h"
#include <ESP_Mail_Client.h>
#include <WiFi.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <math.h>

// Configuration SMTP
#define SMTP_HOST "smtp.gmail.com"
#define SMTP_PORT 465

// Configuration du seuil d'humidite
#define HUMIDITE_PIN 5
#define SEUIL_HUMIDITE 30

// Configuration du Light Sleep
#define uS_TO_mS_FACTOR 1000ULL
#define TIME_TO_SLEEP 10000

// Seuils de variation pour la transmission MQTT
#define SEUIL_VARIATION_TEMP 0.5
#define SEUIL_VARIATION_HUM 1.0

SMTPSession smtp;
bool mail_envoye = false;

// Initialisation des composants
Adafruit_BME680 bme;
LiquidCrystal_I2C lcd(0x27, 16, 2);

// Feeds Adafruit IO
AdafruitIO_Feed *feedTemperature = io.feed("temperature");
AdafruitIO_Feed *feedHumidite = io.feed("humidity");

// Configuration du bouton
const int pinBouton = 34;
bool ecranAllume = false;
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

// Gestion du temps
unsigned long derniereMesure = 0;
const unsigned long intervalleMesure = TIME_TO_SLEEP;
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


// Fonction d'affichage LCD
void afficherLCD() {

    lcd.setCursor(0, 0);
    lcd.print("                ");
    lcd.setCursor(0, 0);
    lcd.print("Temp : ");
    lcd.print(temperature, 1);
    lcd.write(223);
    lcd.print("C");

    lcd.setCursor(0, 1);
    lcd.print("                ");
    lcd.setCursor(0, 1);
    lcd.print("Hum  : ");
    lcd.print(humidite, 1);
    lcd.print(" %");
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

                    if (mesureValide) {
                        afficherLCD();
                    } else {
                        lcd.setCursor(0, 0);
                        lcd.print("Attente mesure");
                    }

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
}


// Fonction d'acquisition des mesures
void mesurer() {

    if (bme.performReading()) {

        temperature = bme.temperature;
        humidite = bme.humidity;
        mesureValide = true;

        // Gestion du seuil d'humidite
        if (humidite > SEUIL_HUMIDITE) {
            digitalWrite(HUMIDITE_PIN, HIGH);
        } else {
            digitalWrite(HUMIDITE_PIN, LOW);
        }

        // Affichage moniteur serie
        Serial.println("--------------------");

        Serial.print("Temperature : ");
        Serial.print(temperature, 2);
        Serial.println(" C");

        Serial.print("Humidite : ");
        Serial.print(humidite, 2);
        Serial.println(" %");

        // Actualisation du LCD si allume
        if (ecranAllume) {
            afficherLCD();
        }

    } else {

        mesureValide = false;
        Serial.println("Erreur de mesure");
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

    return ecartTemperature >= SEUIL_VARIATION_TEMP ||
           ecartHumidite >= SEUIL_VARIATION_HUM;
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

        if (tempOK && humOK) {

            // Memorisation des valeurs transmises
            derniereTemperatureEnvoyee = temperature;
            derniereHumiditeEnvoyee = humidite;

            premierEnvoi = false;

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

    // Reveil automatique avant la prochaine mesure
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

    Serial.print("Light Sleep : ");
    Serial.print(duree);
    Serial.println(" ms");

    Serial.flush();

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

    } else if (cause == ESP_SLEEP_WAKEUP_TIMER) {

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

    // Acquisition toutes les 10 secondes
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
