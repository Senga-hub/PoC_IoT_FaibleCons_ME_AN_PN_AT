#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME680.h>
#include <LiquidCrystal_I2C.h>
#include "config.h"
 
#define HUMIDITE_PIN 5
#define SEUIL_HUMIDITE 40
 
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
 
// Gestion du temps
unsigned long derniereMesure = 0;
const unsigned long intervalleMesure = 2000;
 
unsigned long dernierePublication = 0;
const unsigned long intervallePublication = 10000;
 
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
 
    if(humidite > SEUIL_HUMIDITE){
        digitalWrite(HUMIDITE_PIN, HIGH);
    }else{
        digitalWrite(HUMIDITE_PIN, LOW);
    }
        Serial.print("Temperature : ");
        Serial.print(temperature, 2);
        Serial.println(" C");
 
        Serial.print("Humidite : ");
        Serial.print(humidite, 2);
        Serial.println(" %");
 
        Serial.println("--------------------");
 
        if (ecranAllume) {
            afficherLCD();
        }
 
    } else {
        mesureValide = false;
        Serial.println("Erreur de mesure");
    }
}
 
// Fonction de publication MQTT
void publierMQTT() {
    if (io.status() == AIO_CONNECTED && mesureValide) {
 
        bool tempOK = feedTemperature->save(temperature);
        bool humOK = feedHumidite->save(humidite);
 
        if (tempOK && humOK) {
            Serial.println("MQTT : mesures publiees");
        } else {
            Serial.println("MQTT : erreur de publication");
        }
    }
}
 
void setup() {
    Serial.begin(115200);
    Wire.begin(21, 22);
 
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
 
    Serial.println("Systeme initialise !");
    Serial.println("LCD : OFF");
 
    // Connexion Adafruit IO
    Serial.println("Connexion a Adafruit IO...");
    io.connect();
}
 
void loop() {
    // Maintien de la connexion MQTT
    io.run();
 
    // Gestion du bouton
    gererBouton();
 
    // Acquisition toutes les 2 secondes
    if (millis() - derniereMesure >= intervalleMesure) {
        derniereMesure = millis();
        mesurer();
    }
 
    // Publication toutes les 10 secondes
    if (millis() - dernierePublication >= intervallePublication) {
        dernierePublication = millis();
        publierMQTT();
    }
}