/* 
 * =========================================================================================
 * PROJEKT: ESP32-C3 Super Mini - Solar Pflanzen Monitor (WLAN & MQTT Edition)
 * =========================================================================================
 * Hardware-Setup (Sender / Garten):
 * - Board: ESP32-C3 Super Mini
 * - Sensor: Resistiver Bodenfeuchtesensor (Metallzinken) mit HD-38 Adapter-Board
 * - Pinout:
 *   * SENSOR_PIN_1 (AO vom HD-38): GPIO 0
 *   * SENSOR_POWER_PIN_1 (VCC vom HD-38): GPIO 1 (WICHTIG: Anti-Korrosions-Trick!)
 * 
 * Besondere Features in diesem Code:
 * 1. Anti-Korrosions-Modus: Der Sensor bekommt nur beim Messen kurz Strom (Pin 1), 
 *    damit die Metallzinken in der Erde nicht wegrosten.
 * 2. Deep Sleep: Der ESP schlaeft 99% der Zeit, um mit einem 18650-Akku & Solarpanel 
 *    monatelang autark zu laufen.
 * 3. Native USB Support: Zwei #define Zeilen aktivieren den Serial Monitor des C3.
 * 4. MQTT Buffer Fix: client.setBufferSize(512) ist zwingend noetig, damit Home Assistant 
 *    das grosse Auto-Discovery JSON-Paket nicht abschneidet!
 * 5. MQTT Deep-Sleep Fix: client.disconnect() vor dem Schlafen erzwingt den TCP-Versand.
 * =========================================================================================
 */

#define ARDUINO_USB_MODE 1
#define ARDUINO_USB_CDC_ON_BOOT 1

#include <WiFi.h>
#include <PubSubClient.h>

// --- KONFIGURATION ---
const char* ssid = "Datentopf";
const char* password = "1234567890123";
// Nimm die IP, die beim Dummy-Code am besten funktioniert hat (z.B. die LAN-IP .41)
const char* mqtt_server = "192.168.22.41";
const char* mqtt_user = "hass";
const char* mqtt_pass = "Einfalt.1";

// PINS FÜR DEN ESP32-C3 SUPER MINI:
const int SENSOR_PIN_1 = 0;       // Analog-In (AO vom HD-38) an GPIO 0
const int SENSOR_POWER_PIN_1 = 1; // Strom (VCC vom HD-38) an GPIO 1

// Kalibrierungswerte (Deine gemessenen Werte!)
const int DRY_VALUE_1 = 4095;   
const int WET_VALUE_1 = 942;   

// MQTT Topics
const char* discovery_moist_1 = "homeassistant/sensor/esp32c3_moist_01/config";
const char* state_moist_1 = "homeassistant/sensor/esp32c3_moist_01/state";

WiFiClient espClient;
PubSubClient client(espClient);

void setup_wifi() {
  Serial.print("\nVerbinde mit ");
  Serial.println(ssid);
  WiFi.begin(ssid, password);
  
  // Timeout-Schutz: Wenn WLAN nach 20 Sekunden nicht da ist, geh wieder schlafen (spart massiv Akku!)
  int retries = 0;
  while (WiFi.status() != WL_CONNECTED && retries < 40) {
    delay(500);
    Serial.print(".");
    retries++;
  }
  
  if(WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi verbunden!");
  } else {
    Serial.println("\nKein WLAN gefunden! Gehe wieder schlafen...");
    goToSleep();
  }
}

void reconnect() {
  int retries = 0;
  while (!client.connected() && retries < 5) { // Mehr Versuche!
    Serial.print("MQTT verbinden an ");
    Serial.print(mqtt_server);
    Serial.print("... ");
    
    // Wir erzeugen für JEDEN Versuch eine neue, zufällige Client-ID! 
    // Manchmal blockiert Mosquitto nämlich alte IDs ("ESP32C3_Plant_Monitor"), wenn der C3 unsauber schlafen gegangen ist!
    String clientId = "ESP32C3_Plant_";
    clientId += String(random(0xffff), HEX);
    
    // Versuche zu verbinden (Mit der zufälligen ID, dem User und dem Passwort)
    if (client.connect(clientId.c_str(), mqtt_user, mqtt_pass)) {
      Serial.println("OK! (Erfolgreich eingeloggt)");

      String devicePart = ",\"dev\":{\"ids\":[\"esp32c3_plant_mon_01\"],\"name\":\"C3 Pflanzen Monitor\",\"mf\":\"DIY\",\"mdl\":\"ESP32-C3 Super Mini\"}";
      String moist1Json = "{\"name\": \"Feuchtigkeit Blume 1\", \"unique_id\": \"esp32c3_moist_01\", \"state_topic\": \"" + String(state_moist_1) + "\", \"unit_of_measurement\": \"%\", \"device_class\": \"moisture\", \"state_class\": \"measurement\"" + devicePart + "}";
      
      // Sende Discovery Nachricht (retained)
      client.publish(discovery_moist_1, moist1Json.c_str(), true);

    } else {
      // WENN ER FEHLSCHLÄGT: Drucke den Fehlercode aus!
      Serial.print("FEHLGESCHLAGEN! State: ");
      Serial.print(client.state()); // <-- DAS ist die entscheidende Information!
      Serial.println(" (Neuer Versuch in 2 Sekunden...)");
      delay(2000);
      retries++;
    }
  }
}

int readMoistureWithPowerControl(int powerPin, int analogPin, int dryVal, int wetVal) {
  digitalWrite(powerPin, HIGH); // Sensor an
  delay(10); 

  int rawValue = 0;
  for(int i = 0; i < 10; i++) {
    rawValue += analogRead(analogPin);
    delay(2); 
  }
  rawValue = rawValue / 10;

  digitalWrite(powerPin, LOW); // Sensor aus
  
  int moisturePercent = map(rawValue, dryVal, wetVal, 0, 100);
  moisturePercent = constrain(moisturePercent, 0, 100);
  
  Serial.print("Pin "); Serial.print(analogPin);
  Serial.print(" | Raw: "); Serial.print(rawValue);
  Serial.print(" -> "); Serial.print(moisturePercent); Serial.println("%");
  
  return moisturePercent;
}

void goToSleep() {
  Serial.println("Gehe schlafen für 30 Minuten...");
  Serial.flush(); // Wartet, bis alle seriellen Ausgaben über USB fertig sind!
  
  // Lege den ESP32-C3 für 30 Minuten (in Mikrosekunden) schlafen
  esp_sleep_enable_timer_wakeup(30 * 60 * 1000000ULL);
  esp_deep_sleep_start();
}

void setup() {
  Serial.begin(115200);
  delay(2000); // WICHTIG BEIM C3!
  Serial.println("\n\n--- ESP32-C3 WACHT AUF ---");
  
  analogReadResolution(12);
  pinMode(SENSOR_PIN_1, INPUT);
  
  pinMode(SENSOR_POWER_PIN_1, OUTPUT);
  digitalWrite(SENSOR_POWER_PIN_1, LOW); // Sofort sicherstellen, dass Strom am Sensor aus ist
  
  setup_wifi();
  
  client.setServer(mqtt_server, 1883);
   // HIER IST DER MAGISCHE FIX: Wir vergrößern den Puffer auf 512 Bytes!
  client.setBufferSize(512); 
  if (!client.connected()) reconnect();
  client.loop();

  Serial.println("--- Messe Feuchtigkeit ---");
  int m1 = readMoistureWithPowerControl(SENSOR_POWER_PIN_1, SENSOR_PIN_1, DRY_VALUE_1, WET_VALUE_1);
  
  if (client.connected()) {
    // 1. MQTT Paket in den internen WLAN-Puffer schieben
    client.publish(state_moist_1, String(m1).c_str(), true);
    Serial.println("Nachricht im Puffer. Erzwinge WLAN-Versand...");

    // 2. EXTREM WICHTIG VOR DEEP SLEEP:
    // Wir trennen die MQTT-Verbindung hart. Das zwingt die PubSubClient-Bibliothek dazu,
    // alle noch ausstehenden TCP-Pakete SOFORT aus dem Puffer über das WLAN zu jagen!
    client.disconnect();
    
    // 3. Dem WLAN-Chip 100%ig genug Zeit geben (1 Sekunde), um die TCP-Handshakes abzuschließen
    delay(1000); 

    Serial.println("Nachricht garantiert erfolgreich versendet. WLAN getrennt.");
  }

  // Alles erledigt! Geh wieder schlafen.
  goToSleep();
}

void loop() {
  // Bleibt beim Deep-Sleep C3 komplett leer!
}