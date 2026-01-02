#include <esp_now.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <Adafruit_NeoPixel.h>

// ================= STRUCTURE =================
typedef struct struct_message {
  int vitesse;     // -100 à 100
  int direction;   // -100 à 100
  bool arme;       // true / false
} struct_message;

int centerVitesse;
int centerDirection;

#define DEADZONE 50
#define ADC_MIN 0
#define ADC_MAX 4095

struct_message data;

// ================= CONFIG =================
const int pinVitesse   = 13;   // ADC 4 ESP32C3
const int pinDirection = 12;   // ADC 3 ESP32C3
const int pinArme      = 11;   // Bouton ESP32C3

// MAC du récepteur
uint8_t broadcastAddress[] = {0xB0,0xA6,0x04,0x00,0x3B,0x20};

// ================= WS2812 =================
#define LED_PIN   48
#define LED_COUNT 1
Adafruit_NeoPixel led(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);

// ================= WATCHDOG =================
unsigned long lastSendOK = 0;
const unsigned long WATCHDOG_TIMEOUT = 1000; // ms

// ================= CALLBACK =================
void OnDataSent(const wifi_tx_info_t *tx_info, esp_now_send_status_t status) {
  if (status == ESP_NOW_SEND_SUCCESS) {
    lastSendOK = millis();
    led.setPixelColor(0, led.Color(0, 30, 0)); // 🟢 OK
  } else {
    led.setPixelColor(0, led.Color(60, 0, 0)); // 🔴 erreur
  }
  led.show();
}

// ================= SETUP =================
void setup() {
  Serial.begin(115200);
  delay(2000);

  Serial.println("=== DEMARRAGE EMETTEUR ESP32-C3 ===");

  pinMode(pinArme, INPUT_PULLUP);

  // --- WS2812 boot ---
  led.begin();
  led.clear();
  led.setPixelColor(0, led.Color(0, 0, 60)); // 🔵 boot
  led.show();

  // WiFi STA obligatoire
  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE);

  Serial.print("MAC émetteur : ");
  Serial.println(WiFi.macAddress());

  // Init ESP-NOW
  if (esp_now_init() != ESP_OK) {
    Serial.println("❌ Erreur initialisation ESP-NOW");
    while (true);
  }
  Serial.println("✅ ESP-NOW initialisé");

  esp_now_register_send_cb(OnDataSent);

  // Ajout du peer
  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, broadcastAddress, 6);
  peerInfo.channel = 1;
  peerInfo.encrypt = false;

  if (esp_now_add_peer(&peerInfo) != ESP_OK) {
    Serial.println("❌ Erreur ajout du peer");
    while (true);
  }

  Serial.println("✅ Peer ajouté avec succès");
  Serial.println("=================================");

  lastSendOK = millis();

  // Calibrage du centre joystick
  centerVitesse   = analogRead(pinVitesse);
  centerDirection = analogRead(pinDirection);

  Serial.println("=== Calibration joystick ===");
  Serial.print("Centre Vitesse   : "); Serial.println(centerVitesse);
  Serial.print("Centre Direction : "); Serial.println(centerDirection);
  Serial.println("============================");
}

// ================= LOOP =================
void loop() {
  // Lecture brute
  int vitesseRaw   = analogRead(pinVitesse);
  int directionRaw = analogRead(pinDirection);

  Serial.print("RAW Vitesse: "); Serial.print(vitesseRaw);
  Serial.print(" | RAW Direction: "); Serial.println(directionRaw);

  // Zone morte
  bool vitesseDead = false;
  bool directionDead = false;

  if (abs(vitesseRaw - centerVitesse) <= DEADZONE) {
    vitesseDead = true;
    Serial.println("Vitesse dans zone morte");
  }

  if (abs(directionRaw - centerDirection) <= DEADZONE) {
    directionDead = true;
    Serial.println("Direction dans zone morte");
  }

  // Mapping centré
  int vitesseMapped = 0;
  int directionMapped = 0;

  if (!vitesseDead) {
    if (vitesseRaw > centerVitesse) {
      vitesseMapped = map(vitesseRaw,
                          centerVitesse + DEADZONE, ADC_MAX,
                          0, 100);
    } else {
      vitesseMapped = map(vitesseRaw,
                          ADC_MIN, centerVitesse - DEADZONE,
                          -100, 0);
    }
  }

  if (!directionDead) {
    if (directionRaw > centerDirection) {
      directionMapped = map(directionRaw,
                            centerDirection + DEADZONE, ADC_MAX,
                            0, -20);
    } else {
      directionMapped = map(directionRaw,
                            ADC_MIN, centerDirection - DEADZONE,
                            20, 0);
    }
  }

  // Sécurité
  vitesseMapped   = constrain(vitesseMapped, -100, 100);
  directionMapped = constrain(directionMapped, -100, 100);

  Serial.print("Mapped Vitesse: "); Serial.print(vitesseMapped);
  Serial.print(" | Mapped Direction: "); Serial.println(directionMapped);
  Serial.println("----------------------------");

  // Bouton armement
  data.arme = !digitalRead(pinArme);

  // Mise à jour des valeurs à envoyer
  data.vitesse   = vitesseMapped;
  data.direction = directionMapped;

  // Envoi ESP-NOW
  esp_err_t result = esp_now_send(
    broadcastAddress,
    (uint8_t*)&data,
    sizeof(data)
  );

  if (result != ESP_OK) {
    Serial.println("❌ Erreur esp_now_send()");
  }

  // -------- WATCHDOG --------
  if (millis() - lastSendOK > WATCHDOG_TIMEOUT) {
    // perte liaison
    led.setPixelColor(0, led.Color(60, 0, 0)); // 🔴 watchdog
    led.show();
  }

  delay(50);
}
