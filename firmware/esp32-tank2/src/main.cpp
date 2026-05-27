// =============================================================================
// Dispensing Tank 2 — Remote ESP32 Firmware
// Location: Far Location B (away from main unit)
//
// Hardware (see diagram.json):
//   GPIO 34 — Potentiometer (simulates piezometer level sensor, 0-100%)
//   GPIO 25 — Green LED     (simulates inlet valve — ON = valve OPEN)
//   GPIO 21 — SDA           (LCD1602 I2C data)
//   GPIO 22 — SCL           (LCD1602 I2C clock)
//
// MQTT communication (WiFi):
//   Publish:   chem/tank2/level  — tank level percent (0-100), every 500ms
//   Subscribe: chem/tank2/valve  — "OPEN" or "CLOSE" from Main Unit ESP32
//
// The Main Unit ESP32 reads this level and decides when to open/close the
// valve. This ESP32 just reports level and obeys valve commands.
// =============================================================================

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ── Configuration ─────────────────────────────────────────────────────────────
#define WIFI_SSID       "Wokwi-GUEST"
#define WIFI_PASSWORD   ""
// HiveMQ Cloud broker — TLS on port 8883.
// setInsecure() skips certificate validation (acceptable for Wokwi / dev).
#define MQTT_BROKER     "4da3141d80374eae842153c980256a7f.s1.eu.hivemq.cloud"
#define MQTT_PORT       8883
#define MQTT_CLIENT_ID  "esp32-tank2"
#define MQTT_USERNAME   "lahiru"
#define MQTT_PASSWORD   "Temppwd1243"

// ── Pin Definitions ───────────────────────────────────────────────────────────
#define PIN_POT    34   // Piezometer level sensor (ADC)
#define PIN_VALVE  25   // Inlet valve indicator (LED)
#define PIN_SDA    21   // LCD I2C data
#define PIN_SCL    22   // LCD I2C clock

// ── MQTT topics ───────────────────────────────────────────────────────────────
#define TOPIC_LEVEL   "chem/tank2/level"
#define TOPIC_VALVE   "chem/tank2/valve"
#define TOPIC_STATUS  "chem/tank2/status"   // "online" / "offline" (LWT)

// ── Thresholds (match config.h on main unit) ─────────────────────────────────
#define LEVEL_LOW_PCT  25
#define LEVEL_FULL_PCT 90

// ── Peripherals ───────────────────────────────────────────────────────────────
LiquidCrystal_I2C lcd(0x27, 16, 2);

// ── State ─────────────────────────────────────────────────────────────────────
WiFiClientSecure wifiClient;
PubSubClient     mqttClient(wifiClient);

bool  valveOpen   = false;
float levelPct    = 0.0f;

unsigned long lastPublishMs = 0;
#define PUBLISH_INTERVAL_MS 500UL
#define WIFI_RETRY_INTERVAL_MS 5000UL
#define MQTT_RETRY_INTERVAL_MS 2000UL
unsigned long lastWifiRetryMs = (unsigned long)(0UL - WIFI_RETRY_INTERVAL_MS);
unsigned long lastMqttRetryMs = (unsigned long)(0UL - MQTT_RETRY_INTERVAL_MS);

// =============================================================================
// MQTT callback — receives valve commands from Main Unit
// =============================================================================
void mqttCallback(char* topic, byte* payload, unsigned int length) {
    char msg[16] = {0};
    unsigned int copyLen = (length < sizeof(msg) - 1) ? length : sizeof(msg) - 1;
    memcpy(msg, payload, copyLen);

    if (strcmp(topic, TOPIC_VALVE) == 0) {
        if (strcmp(msg, "OPEN") == 0) {
            valveOpen = true;
            digitalWrite(PIN_VALVE, HIGH);
            Serial.println("[VALVE] Command: OPEN — LED ON");
        } else {
            valveOpen = false;
            digitalWrite(PIN_VALVE, LOW);
            Serial.println("[VALVE] Command: CLOSE — LED OFF");
        }
    }
}

// =============================================================================
// WiFi + MQTT helpers
// =============================================================================
void connectWiFi() {
    if (WiFi.status() == WL_CONNECTED) return;

    unsigned long now = millis();
    if (now - lastWifiRetryMs < WIFI_RETRY_INTERVAL_MS) return;
    lastWifiRetryMs = now;

    Serial.print("[WiFi] Connecting to ");
    Serial.println(WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    // Non-blocking: status polled every loop() iteration
}

void mqttReconnect() {
    if (mqttClient.connected() || WiFi.status() != WL_CONNECTED) return;

    unsigned long now = millis();
    if (now - lastMqttRetryMs < MQTT_RETRY_INTERVAL_MS) return;
    lastMqttRetryMs = now;

    Serial.printf("[MQTT] Connecting to %s:%d (Tank2)...", MQTT_BROKER, MQTT_PORT);
    // Connect with Last Will Testament — broker publishes "offline" if we drop
    if (mqttClient.connect(MQTT_CLIENT_ID,
                           MQTT_USERNAME, MQTT_PASSWORD,
                           TOPIC_STATUS, 0, true, "offline")) {
        Serial.println(" connected");
        mqttClient.publish(TOPIC_STATUS, "online", true);   // announce presence
        mqttClient.subscribe(TOPIC_VALVE);
        Serial.println("[MQTT] Subscribed: " TOPIC_VALVE);
    } else {
        Serial.print(" failed rc=");
        Serial.println(mqttClient.state());
    }
}

// =============================================================================
// setup()
// =============================================================================
void setup() {
    Serial.begin(115200);
    Serial.println();
    Serial.println("==============================================");
    Serial.println(" Dispensing Tank 2 — Remote ESP32");
    Serial.println(" Far Location B");
    Serial.println("==============================================");

    pinMode(PIN_VALVE, OUTPUT);
    digitalWrite(PIN_VALVE, LOW);

    // LCD initialise
    Wire.begin(PIN_SDA, PIN_SCL);
    lcd.init();
    lcd.backlight();
    lcd.setCursor(0, 0); lcd.print("Tank 2 Ready    ");
    lcd.setCursor(0, 1); lcd.print("Valve: CLOSED   ");

    // ── WiFi (blocking connect — acceptable in setup) ─────────────────────────
    Serial.print("[WiFi] Connecting to ");
    Serial.print(WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    {
        unsigned long t = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t < 10000UL) {
            delay(250);
            Serial.print(".");
        }
    }
    Serial.println();
    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("[WiFi] Connected");
        Serial.print("[WiFi] IP: ");
        Serial.println(WiFi.localIP());
    } else {
        Serial.println("[WiFi] Not connected — will retry in loop()");
    }
    lastWifiRetryMs = millis();

    // ── MQTT (TLS — HiveMQ Cloud) ─────────────────────────────────────────────
    wifiClient.setInsecure();   // skip cert verification (dev/Wokwi mode)
    mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
    mqttClient.setCallback(mqttCallback);
    mqttClient.setKeepAlive(30);
    mqttReconnect();

    Serial.println("[BOOT] Tank 2 ready. Publishing level every 500ms.");
}

// =============================================================================
// loop()
// =============================================================================
void loop() {
    connectWiFi();

    static bool wifiWasUp = false;
    bool wifiUp = (WiFi.status() == WL_CONNECTED);
    if (wifiUp && !wifiWasUp)  Serial.println("[WiFi] Connected");
    if (!wifiUp && wifiWasUp)  Serial.println("[WiFi] Disconnected — will reconnect");
    wifiWasUp = wifiUp;

    if (!mqttClient.connected()) {
        mqttReconnect();
    }
    mqttClient.loop();

    unsigned long now = millis();

    if (now - lastPublishMs >= PUBLISH_INTERVAL_MS) {
        lastPublishMs = now;

        int rawADC = analogRead(PIN_POT);
        levelPct   = (rawADC / 4095.0f) * 100.0f;

        char buf[12];
        snprintf(buf, sizeof(buf), "%.1f", levelPct);
        mqttClient.publish(TOPIC_LEVEL, buf, true);

        // Update LCD display
        char line1[17];
        snprintf(line1, sizeof(line1), "Level: %5.1f%%  ", levelPct);
        lcd.setCursor(0, 0);
        lcd.print(line1);
        lcd.setCursor(0, 1);
        lcd.print(valveOpen ? "Valve: OPEN     " : "Valve: CLOSED   ");

        int filled = (int)(levelPct / 10);
        char bar[11] = {0};
        for (int i = 0; i < 10; i++) bar[i] = (i < filled) ? '#' : '-';
        Serial.printf("[TANK2] [%s] %5.1f%% | Valve: %s\n",
                      bar, levelPct, valveOpen ? "OPEN " : "CLOSED");

        if (levelPct < LEVEL_LOW_PCT) {
            Serial.println("[TANK2] ⚠ Level LOW — waiting for main unit to refill");
        } else if (levelPct >= LEVEL_FULL_PCT) {
            Serial.println("[TANK2] ✓ Level FULL");
        }
    }
}
