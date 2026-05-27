// =============================================================================
// Hospital Disinfectant Chemical Dispensing System — MAIN UNIT
// ESP32 Arduino | Wokwi Simulation
//
// ARCHITECTURE:
//  This ESP32 handles the water + chemical supply tanks and the mixing/
//  dispensing state machine.  The two dispensing tanks are REMOTE — each
//  has its own dedicated ESP32 (see esp32-tank1/ and esp32-tank2/).
//  Communication to/from the remote tanks is via MQTT over WiFi.
//
// PIN SUMMARY (local hardware):
//  34 pot1  Water tank level ADC        35 pot2  Chemical tank level ADC
//  26 led2  Water valve (GREEN)         25 led1  Chemical pump (BLUE)
//  27 led5  Mixing chamber valve        14 led7  Distribution pump (BLUE)
//  23 btn1  Leak sensor (INPUT_PULLUP)  19 btn2  Valve block (INPUT_PULLUP)
//  13 btn3  Concentration (INPUT_PULLUP) 18 bz2  Buzzer
//  33 SDA-A (OLED + lcd1)              32 SCL-A (OLED + lcd1)
//  21 SDA-B (lcd2)                     22 SCL-B (lcd2)
//
// MQTT topics (remote tank communication):
//  Subscribe:  chem/tank1/level   — Tank1 ESP32 publishes level (0-100%)
//              chem/tank2/level   — Tank2 ESP32 publishes level (0-100%)
//  Publish:    chem/tank1/valve   — "OPEN" / "CLOSE" to Tank1 ESP32
//              chem/tank2/valve   — "OPEN" / "CLOSE" to Tank2 ESP32
//  Publish:    chem/water/level   — Water tank level (%)
//              chem/water/flow    — Water flow rate (L/min)
//              chem/chem/level    — Chemical tank level (%)
//              chem/chem/flow     — Chemical flow rate (mL/min)
//              chem/system/state  — IDLE / MIXING / DISPENSING
//              chem/system/alarms — JSON array of active alarms
// =============================================================================

#include <Arduino.h>
#include "config.h"
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>

// ── WiFi + MQTT Configuration ────────────────────────────────────────────────
// Wokwi uses "Wokwi-GUEST" as the simulated WiFi SSID (no password).
// On real hardware, replace with your network credentials.
#define WIFI_SSID       "Wokwi-GUEST"
#define WIFI_PASSWORD   ""
// HiveMQ Cloud broker — TLS on port 8883.
// setInsecure() is used to skip certificate validation (acceptable for Wokwi
// simulation and development). For production, supply the HiveMQ CA cert.
#define MQTT_BROKER     "4da3141d80374eae842153c980256a7f.s1.eu.hivemq.cloud"
#define MQTT_PORT       8883
#define MQTT_CLIENT_ID  "esp32-main-unit"
#define MQTT_USERNAME   "lahiru"
#define MQTT_PASSWORD   "Temppwd1243"

// ── Local Pin Definitions ────────────────────────────────────────────────────
// NOTE: PIN_POT3, PIN_POT4 (tank levels) and PIN_LED3, PIN_LED4 (tank valves)
//       have been REMOVED — those components are now on the remote Tank ESP32s
//       and communicate over MQTT.
#define PIN_POT1   34   // Water tank level
#define PIN_POT2   35   // Chemical tank level

#define PIN_LED2   26   // Water valve
#define PIN_LED1   25   // Chemical pump
#define PIN_LED5   27   // Mixing chamber valve
#define PIN_LED7   14   // Distribution pump

#define PIN_BTN1   23   // Leak sensor
#define PIN_BTN2   19   // Valve block sensor
#define PIN_BTN3   13   // Concentration issue sensor
#define PIN_BZ2    18   // Buzzer

// ── I2C Buses ────────────────────────────────────────────────────────────────
#define SDA_A 33
#define SCL_A 32
#define SDA_B 21
#define SCL_B 22

// ── SimpleI2CLCD ─────────────────────────────────────────────────────────────
class SimpleI2CLCD {
    TwoWire& _w;
    uint8_t  _addr;
    uint8_t  _bl   = 0x08;
    uint8_t  _cols = 20;
    uint8_t  _rows = 4;

    void pulse(uint8_t data) {
        _w.beginTransmission(_addr); _w.write(data | 0x04);  _w.endTransmission();
        delayMicroseconds(1);
        _w.beginTransmission(_addr); _w.write(data & ~0x04); _w.endTransmission();
        delayMicroseconds(50);
    }
    void nibble(uint8_t v, uint8_t mode) { pulse((v & 0xF0) | mode | _bl); }
    void cmd(uint8_t v)  { nibble(v,0x00); nibble(v<<4,0x00); }
    void data(uint8_t v) { nibble(v,0x01); nibble(v<<4,0x01); }

public:
    SimpleI2CLCD(uint8_t addr, TwoWire& wire) : _w(wire), _addr(addr) {}

    void begin(uint8_t cols, uint8_t rows) {
        _cols = cols; _rows = rows;
        delay(50);
        nibble(0x30,0); delay(5);
        nibble(0x30,0); delayMicroseconds(150);
        nibble(0x30,0); delayMicroseconds(150);
        nibble(0x20,0);
        cmd(0x28);
        cmd(0x08);
        clear();
        cmd(0x06);
        cmd(0x0C);
    }
    void init()      {}
    void clear()     { cmd(0x01); delay(2); }
    void backlight() { _bl = 0x08; }
    void noBacklight(){ _bl = 0x00; }
    void setCursor(uint8_t col, uint8_t row) {
        const uint8_t off[] = {0x00, 0x40, 0x14, 0x54};
        if (row >= _rows) row = _rows - 1;
        cmd(0x80 | (col + off[row]));
    }
    void print(const char* s)   { while (*s) data((uint8_t)*s++); }
    void print(int v)           { char b[12]; snprintf(b,sizeof(b),"%d",v);   print(b); }
    void print(float v, int dp) { char b[16]; dtostrf(v,1,dp,b);              print(b); }
};

// ── MQTT + WiFi objects ───────────────────────────────────────────────────────
WiFiClientSecure wifiClient;
PubSubClient     mqttClient(wifiClient);

// ── Display objects ───────────────────────────────────────────────────────────
Adafruit_SSD1306  oled(OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, &Wire, -1);
LiquidCrystal_I2C lcd1(LCD1_I2C_ADDR, 16, 2);
SimpleI2CLCD      lcd2(LCD2_I2C_ADDR, Wire1);

// ── Sensor readings ───────────────────────────────────────────────────────────
int   waterADC, chemADC;
float waterPct, chemPct;
float waterFlow;
float chemFlow;
bool  btn1Pressed, btn2Pressed, btn3Pressed;

// ── Remote dispensing tank levels (received via MQTT) ────────────────────────
// Stored as ADC-equivalent (0–4095) to keep the state machine logic unchanged
float tank1Level = 20.0f;  // % received from MQTT
float tank2Level = 20.0f;  // % received from MQTT
int   tank1ADC   = 0;      // derived from tank1Level for threshold comparisons
int   tank2ADC   = 0;      // derived from tank2Level

// Track last commanded state of remote tank valves (for dashboard reporting)
bool tank1ValveOpen = false;
bool tank2ValveOpen = false;

// ── Alarm flags ───────────────────────────────────────────────────────────────
bool alarmLeak       = false;
bool alarmValveBlock = false;
bool alarmConc       = false;
bool warnLowWater    = false;
bool warnLowChem     = false;

// ── Dispensing queue ──────────────────────────────────────────────────────────
int  dispQueue[2]      = {0, 0};
int  dispQueueHead     = 0;
int  dispQueueTail     = 0;
int  dispQueueSize     = 0;
bool tank1Queued       = false;
bool tank2Queued       = false;
bool dispensingActive  = false;
int  activeTank        = 0;

enum DispPhase { PHASE_IDLE, PHASE_MIXING, PHASE_DISPENSING };
DispPhase dispPhase    = PHASE_IDLE;

unsigned long dispStartMs = 0;
#define MIXING_DELAY_MS  10000UL

// ── Buzzer state machine ──────────────────────────────────────────────────────
enum BuzzerMode { BZ_OFF, BZ_CONTINUOUS, BZ_RAPID, BZ_SHORT3 };
BuzzerMode buzzerMode      = BZ_OFF;
int        buzzerBeepsDone = 0;
bool       buzzerState     = false;
unsigned long buzzerLastMs = 0;

// ── Timing ────────────────────────────────────────────────────────────────────
unsigned long lastSensorMs  = 0;
unsigned long lastLcd1Ms    = 0;
unsigned long lastOledMs    = 0;
unsigned long lastLcd2Ms    = 0;
unsigned long lastMqttPubMs = 0;
#define MQTT_PUBLISH_INTERVAL_MS 1000UL
#define WIFI_RETRY_INTERVAL_MS 5000UL
#define MQTT_RETRY_INTERVAL_MS 2000UL
unsigned long lastWifiRetryMs = (unsigned long)(0UL - WIFI_RETRY_INTERVAL_MS);
unsigned long lastMqttRetryMs = (unsigned long)(0UL - MQTT_RETRY_INTERVAL_MS);

// =============================================================================
// MQTT callback — receives messages from subscribed topics
// =============================================================================
void mqttCallback(char* topic, byte* payload, unsigned int length) {
    char msg[32] = {0};
    unsigned int copyLen = (length < sizeof(msg) - 1) ? length : sizeof(msg) - 1;
    memcpy(msg, payload, copyLen);

    float val = atof(msg);

    if (strcmp(topic, "chem/tank1/level") == 0) {
        tank1Level = val;
        tank1ADC   = (int)(val / 100.0f * 4095.0f);
    } else if (strcmp(topic, "chem/tank2/level") == 0) {
        tank2Level = val;
        tank2ADC   = (int)(val / 100.0f * 4095.0f);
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

    Serial.printf("[MQTT] Connecting to %s:%d (Main)...", MQTT_BROKER, MQTT_PORT);
    // Connect with Last Will Testament — broker publishes "offline" if we drop
    if (mqttClient.connect(MQTT_CLIENT_ID,
                           MQTT_USERNAME, MQTT_PASSWORD,
                           "chem/main/status", 0, true, "offline")) {
        Serial.println(" connected");
        mqttClient.publish("chem/main/status", "online", true);  // announce presence
        mqttClient.subscribe("chem/tank1/level");
        mqttClient.subscribe("chem/tank2/level");
        Serial.println("[MQTT] Subscribed: chem/tank1/level, chem/tank2/level");
    } else {
        Serial.print(" failed rc=");
        Serial.println(mqttClient.state());
    }
}

// Publish current system telemetry to MQTT (for Node-RED dashboard)
void publishTelemetry() {
    char buf[32];

    snprintf(buf, sizeof(buf), "%.1f", waterPct);
    mqttClient.publish("chem/water/level", buf, true);

    snprintf(buf, sizeof(buf), "%.2f", waterFlow);
    mqttClient.publish("chem/water/flow", buf, true);

    snprintf(buf, sizeof(buf), "%.1f", chemPct);
    mqttClient.publish("chem/chem/level", buf, true);

    snprintf(buf, sizeof(buf), "%.2f", chemFlow);
    mqttClient.publish("chem/chem/flow", buf, true);

    const char* stateStr = (dispPhase == PHASE_MIXING)     ? "MIXING"     :
                           (dispPhase == PHASE_DISPENSING) ? "DISPENSING" : "IDLE";
    mqttClient.publish("chem/system/state", stateStr, true);

    snprintf(buf, sizeof(buf), "%d", activeTank);
    mqttClient.publish("chem/system/active_tank", buf, true);

    // Build alarms JSON array
    String alarmsJson = "[";
    bool first = true;
    if (alarmLeak)       { if (!first) alarmsJson += ","; alarmsJson += "\"LEAK\"";          first = false; }
    if (alarmValveBlock) { if (!first) alarmsJson += ","; alarmsJson += "\"VALVE_BLOCK\"";   first = false; }
    if (alarmConc)       { if (!first) alarmsJson += ","; alarmsJson += "\"CONCENTRATION\""; first = false; }
    if (warnLowWater)    { if (!first) alarmsJson += ","; alarmsJson += "\"LOW_WATER\"";     first = false; }
    if (warnLowChem)     { if (!first) alarmsJson += ","; alarmsJson += "\"LOW_CHEMICAL\"";  first = false; }
    alarmsJson += "]";
    mqttClient.publish("chem/system/alarms", alarmsJson.c_str(), true);

    // Actuator states (for Node-RED dashboard panels)
    mqttClient.publish("chem/outputs/water_valve",   digitalRead(PIN_LED2) ? "OPEN"   : "CLOSED", true);
    mqttClient.publish("chem/outputs/chem_pump",     digitalRead(PIN_LED1) ? "ON"     : "OFF",    true);
    mqttClient.publish("chem/outputs/chamber_valve", digitalRead(PIN_LED5) ? "OPEN"   : "CLOSED", true);
    mqttClient.publish("chem/outputs/dist_pump",     digitalRead(PIN_LED7) ? "ON"     : "OFF",    true);
    mqttClient.publish("chem/outputs/tank1_valve",   tank1ValveOpen        ? "OPEN"   : "CLOSED", true);
    mqttClient.publish("chem/outputs/tank2_valve",   tank2ValveOpen        ? "OPEN"   : "CLOSED", true);

    // Dispensing queue JSON: "[]", "[1]", "[2]", "[1,2]", etc.
    String q = "[";
    for (int i = 0; i < dispQueueSize; i++) {
        if (i > 0) q += ",";
        q += dispQueue[(dispQueueHead + i) % 2];
    }
    q += "]";
    mqttClient.publish("chem/system/queue", q.c_str(), true);
}

// Send valve command to a remote dispensing tank ESP32 via MQTT
void setTank1Valve(bool open) {
    tank1ValveOpen = open;
    mqttClient.publish("chem/tank1/valve", open ? "OPEN" : "CLOSE", true);
    Serial.printf("[MQTT] Tank1 valve → %s\n", open ? "OPEN" : "CLOSE");
}

void setTank2Valve(bool open) {
    tank2ValveOpen = open;
    mqttClient.publish("chem/tank2/valve", open ? "OPEN" : "CLOSE", true);
    Serial.printf("[MQTT] Tank2 valve → %s\n", open ? "OPEN" : "CLOSE");
}

// ── Helpers ───────────────────────────────────────────────────────────────────
void setLocalOutputs(bool state) {
    // Only controls the local outputs (water valve, chem pump, chamber valve,
    // distribution pump). Tank valves are remote — commanded via MQTT.
    digitalWrite(PIN_LED1, state);
    digitalWrite(PIN_LED2, state);
    digitalWrite(PIN_LED5, state);
    digitalWrite(PIN_LED7, state);
}

void enqueueDispense(int tankId) {
    if (dispQueueSize >= 2) return;
    dispQueue[dispQueueTail] = tankId;
    dispQueueTail = (dispQueueTail + 1) % 2;
    dispQueueSize++;
}

int dequeueDispense() {
    if (dispQueueSize == 0) return 0;
    int id = dispQueue[dispQueueHead];
    dispQueueHead = (dispQueueHead + 1) % 2;
    dispQueueSize--;
    return id;
}

// =============================================================================
// setup()
// =============================================================================
void setup() {
    Serial.begin(115200);
    Serial.println("[BOOT] Hospital Dispensing System — Main Unit starting...");

    // Output pins (local hardware only — no tank valve pins here)
    pinMode(PIN_LED1, OUTPUT);
    pinMode(PIN_LED2, OUTPUT);
    pinMode(PIN_LED5, OUTPUT);
    pinMode(PIN_LED7, OUTPUT);
    pinMode(PIN_BZ2,  OUTPUT);
    setLocalOutputs(LOW);
    digitalWrite(PIN_BZ2, LOW);

    // Input pins
    pinMode(PIN_BTN1, INPUT_PULLUP);
    pinMode(PIN_BTN2, INPUT_PULLUP);
    pinMode(PIN_BTN3, INPUT_PULLUP);

    // I2C Bus A (Wire) → OLED + lcd1
    Wire.begin(SDA_A, SCL_A);
    if (!oled.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR, false, false)) {
        Serial.println("[ERROR] OLED init failed");
    } else {
        oled.clearDisplay();
        oled.setTextColor(SSD1306_WHITE);
        oled.display();
        Serial.println("[OK] OLED ready");
    }

    lcd1.init();
    lcd1.backlight();
    lcd1.print("Flow Rate Display");
    Serial.println("[OK] LCD1 ready");

    // I2C Bus B (Wire1) → lcd2
    Wire1.begin(SDA_B, SCL_B);
    lcd2.begin(20, 4);
    lcd2.backlight();
    lcd2.print("Status Display      ");
    Serial.println("[OK] LCD2 ready");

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
        Serial.print("[WiFi] Connected — IP: ");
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

    delay(500);
    lcd1.clear();
    lcd2.clear();
    Serial.println("[BOOT] Setup complete.");
}

// =============================================================================
// readSensors()
// =============================================================================
void readSensors() {
    // Local supply tanks (still directly connected via ADC)
    waterADC = analogRead(PIN_POT1);
    chemADC  = analogRead(PIN_POT2);

    waterPct = map(waterADC, 0, 4095, 0, 100);
    chemPct  = map(chemADC,  0, 4095, 0, 100);

    waterFlow = (waterPct / 100.0f) * MAX_WATER_FLOW;
    chemFlow  = chemPct * CHEM_FLOW_FACTOR;

    // NOTE: tank1ADC / tank2ADC are derived from MQTT-received tank1Level /
    // tank2Level (updated in mqttCallback). They are NOT read from local ADC.
    // tank1ADC = analogRead(PIN_POT4);  ← REMOVED (remote tank)
    // tank2ADC = analogRead(PIN_POT3);  ← REMOVED (remote tank)

    btn1Pressed = (digitalRead(PIN_BTN1) == LOW);
    btn2Pressed = (digitalRead(PIN_BTN2) == LOW);
    btn3Pressed = (digitalRead(PIN_BTN3) == LOW);

    warnLowWater = (waterPct < WATER_LOW_WARN_PCT);
    warnLowChem  = (chemPct  < CHEM_LOW_WARN_PCT);

    if (!alarmConc && waterFlow > 0.1f) {
        float expectedChemFlow = waterFlow * MIXING_RATIO_CHEM_TO_WATER;
        float deviation = fabsf(chemFlow - expectedChemFlow) / expectedChemFlow * 100.0f;
        if (deviation > MIXING_RATIO_TOLERANCE_PCT) {
            alarmConc = true;
#if DEBUG_ENABLED
            Serial.printf("[AUTO-CONC] Ratio deviation %.1f%% (limit %.1f%%)\n",
                          deviation, (float)MIXING_RATIO_TOLERANCE_PCT);
#endif
        }
    }
}

// =============================================================================
// checkAlarms()
// =============================================================================
void checkAlarms() {
    if (btn1Pressed) {
        if (!alarmLeak) {
            alarmLeak = true;
            Serial.println("[ALARM] CHEMICAL LEAK DETECTED");
        }
        setLocalOutputs(LOW);
        setTank1Valve(false);  // close remote valves via MQTT
        setTank2Valve(false);
        dispensingActive = false;
        activeTank       = 0;
        buzzerMode       = BZ_CONTINUOUS;
        return;
    } else {
        if (alarmLeak) {
            Serial.println("[INFO] Leak alarm cleared");
            alarmLeak  = false;
            buzzerMode = BZ_OFF;
        }
    }

    if (btn2Pressed) {
        if (!alarmValveBlock) {
            alarmValveBlock = true;
            buzzerBeepsDone = 0;
            Serial.println("[ALARM] VALVE BLOCKED");
        }
        digitalWrite(PIN_LED7, LOW);
        buzzerMode = BZ_RAPID;
        return;
    } else {
        if (alarmValveBlock) {
            Serial.println("[INFO] Valve block alarm cleared");
            alarmValveBlock = false;
            if (buzzerMode == BZ_RAPID) buzzerMode = BZ_OFF;
        }
    }

    if (btn3Pressed) {
        if (!alarmConc) {
            alarmConc       = true;
            buzzerBeepsDone = 0;
            Serial.println("[ALARM] CONCENTRATION ISSUE");
        }
        digitalWrite(PIN_LED5, LOW);
        digitalWrite(PIN_LED1, LOW);
        digitalWrite(PIN_LED2, LOW);
        buzzerMode = BZ_SHORT3;
        return;
    } else {
        if (alarmConc) {
            Serial.println("[INFO] Concentration alarm cleared");
            alarmConc = false;
            if (buzzerMode == BZ_SHORT3) {
                buzzerMode = BZ_OFF;
                digitalWrite(PIN_BZ2, LOW);
            }
        }
    }
}

// =============================================================================
// manageDispensing()
// Tank valve commands now sent via MQTT to remote ESP32s
// =============================================================================
void manageDispensing() {
    if (alarmLeak || alarmValveBlock || alarmConc) {
        if (dispensingActive || dispPhase != PHASE_IDLE) {
            digitalWrite(PIN_LED2, LOW);
            digitalWrite(PIN_LED1, LOW);
            digitalWrite(PIN_LED5, LOW);
            digitalWrite(PIN_LED7, LOW);
            setTank1Valve(false);   // ← MQTT command to remote Tank1 ESP32
            setTank2Valve(false);   // ← MQTT command to remote Tank2 ESP32
            dispensingActive = false;
            dispPhase        = PHASE_IDLE;
            activeTank       = 0;
        }
        return;
    }

    // tank1ADC / tank2ADC are set in mqttCallback from the remote tank levels
    if (tank1ADC < DISP_TANK_REFILL_ADC_THRESH && !tank1Queued) {
        tank1Queued = true;
        enqueueDispense(1);
        Serial.println("[QUEUE] Tank 1 added to refill queue");
    }
    if (tank2ADC < DISP_TANK_REFILL_ADC_THRESH && !tank2Queued) {
        tank2Queued = true;
        enqueueDispense(2);
        Serial.println("[QUEUE] Tank 2 added to refill queue");
    }

    if (tank1ADC >= DISP_TANK_REFILL_ADC_THRESH) tank1Queued = false;
    if (tank2ADC >= DISP_TANK_REFILL_ADC_THRESH) tank2Queued = false;

    unsigned long now = millis();

    if (dispPhase == PHASE_IDLE) {
        if (dispQueueSize > 0) {
            activeTank = dequeueDispense();
            int preCheckADC = (activeTank == 1) ? tank1ADC : tank2ADC;
            if (preCheckADC >= DISP_TANK_FULL_ADC_THRESH) {
                Serial.printf("[SKIP] Tank %d already full — skipping\n", activeTank);
                activeTank = 0; dispensingActive = false;
            } else {
                dispensingActive = true;
                dispStartMs      = now;
                digitalWrite(PIN_LED2, HIGH);
                digitalWrite(PIN_LED1, HIGH);
                digitalWrite(PIN_LED5, LOW);
                digitalWrite(PIN_LED7, LOW);
                setTank1Valve(false);   // ← both remote valves OFF during mixing
                setTank2Valve(false);
                dispPhase = PHASE_MIXING;
                Serial.printf("[DISPENSE] Tank %d: MIXING phase started (%lums)\n",
                              activeTank, MIXING_DELAY_MS);
            }
        }

    } else if (dispPhase == PHASE_MIXING) {
        int mixCheckADC = (activeTank == 1) ? tank1ADC : tank2ADC;
        if (mixCheckADC >= DISP_TANK_FULL_ADC_THRESH) {
            digitalWrite(PIN_LED2, LOW);
            digitalWrite(PIN_LED1, LOW);
            dispensingActive = false; dispPhase = PHASE_IDLE; activeTank = 0;
            Serial.println("[ABORT] Tank full during MIXING");

        } else if (now - dispStartMs >= MIXING_DELAY_MS) {
            digitalWrite(PIN_LED2, LOW);
            digitalWrite(PIN_LED1, LOW);
            digitalWrite(PIN_LED5, HIGH);
            digitalWrite(PIN_LED7, HIGH);
            // Open the correct REMOTE tank valve via MQTT
            if (activeTank == 1) setTank1Valve(true);   // ← MQTT to Tank1 ESP32
            else                 setTank2Valve(true);   // ← MQTT to Tank2 ESP32
            dispPhase   = PHASE_DISPENSING;
            dispStartMs = now;
            Serial.printf("[DISPENSE] Tank %d: DISPENSING phase started\n", activeTank);
        }

    } else if (dispPhase == PHASE_DISPENSING) {
        int  dispCheckADC = (activeTank == 1) ? tank1ADC : tank2ADC;
        bool tankFull     = (dispCheckADC >= DISP_TANK_FULL_ADC_THRESH);
        bool safetyCap    = (now - dispStartMs >= REFILL_MAX_DURATION_MS);

        if (tankFull || safetyCap) {
            // Close remote tank valve via MQTT
            if (activeTank == 1) setTank1Valve(false);  // ← MQTT to Tank1 ESP32
            else                 setTank2Valve(false);  // ← MQTT to Tank2 ESP32
            digitalWrite(PIN_LED7, LOW);
            digitalWrite(PIN_LED5, LOW);
            if (tankFull)
                Serial.printf("[DISPENSE] Tank %d full — stopped by level\n", activeTank);
            else
                Serial.printf("[DISPENSE] Tank %d: safety timeout reached\n", activeTank);
            activeTank = 0; dispensingActive = false; dispPhase = PHASE_IDLE;
        }
    }
}

// =============================================================================
// controlBuzzer()
// =============================================================================
void controlBuzzer() {
    unsigned long now = millis();
    switch (buzzerMode) {
        case BZ_CONTINUOUS:
            digitalWrite(PIN_BZ2, HIGH);
            break;
        case BZ_RAPID: {
            static int  rapidCount = 0;
            static bool inPause    = false;
            static unsigned long pauseStart = 0;
            if (inPause) {
                if (now - pauseStart >= BZ_RAPID_PAUSE_MS) { inPause = false; rapidCount = 0; }
                else { digitalWrite(PIN_BZ2, LOW); }
                break;
            }
            if (now - buzzerLastMs >= (buzzerState ? BZ_BEEP_ON_MS : BZ_BEEP_OFF_MS)) {
                buzzerState = !buzzerState;
                digitalWrite(PIN_BZ2, buzzerState ? HIGH : LOW);
                buzzerLastMs = now;
                if (!buzzerState) {
                    rapidCount++;
                    if (rapidCount >= BZ_RAPID_COUNT) { inPause = true; pauseStart = now; }
                }
            }
            break;
        }
        case BZ_SHORT3: {
            static int  s3Count = 0;
            static bool s3Done  = false;
            if (s3Done) break;
            if (now - buzzerLastMs >= (buzzerState ? BZ_BEEP_ON_MS : BZ_BEEP_OFF_MS)) {
                buzzerState = !buzzerState;
                digitalWrite(PIN_BZ2, buzzerState ? HIGH : LOW);
                buzzerLastMs = now;
                if (!buzzerState) {
                    s3Count++;
                    if (s3Count >= BZ_SHORT_COUNT) { s3Done = true; }
                }
            }
            if (buzzerMode != BZ_SHORT3) { s3Count = 0; s3Done = false; }
            break;
        }
        case BZ_OFF:
        default:
            digitalWrite(PIN_BZ2, LOW);
            break;
    }
}

// =============================================================================
// updateOLED()
// =============================================================================
void updateOLED() {
    oled.clearDisplay();
    oled.setTextSize(1);
    oled.setCursor(10, 0);
    oled.print("Water Tank");
    const int barX = 40, barY = 12, barW = 48, barH = 44;
    oled.drawRect(barX, barY, barW, barH, SSD1306_WHITE);
    int fillH = (int)((waterPct / 100.0f) * (barH - 2));
    if (fillH > 0) {
        oled.fillRect(barX + 1, barY + 1 + (barH - 2 - fillH), barW - 2, fillH, SSD1306_WHITE);
    }
    oled.setTextSize(1);
    char pctBuf[8];
    snprintf(pctBuf, sizeof(pctBuf), "%3d%%", (int)waterPct);
    oled.setCursor(barX + 10, barY + barH + 3);
    oled.print(pctBuf);
    if (warnLowWater) {
        oled.setCursor(0, 52);
        oled.print("!! LOW !!");
    }
    oled.display();
}

// =============================================================================
// updateLCD1()
// =============================================================================
void updateLCD1() {
    char buf[17];
    lcd1.setCursor(0, 0);
    snprintf(buf, sizeof(buf), "W:%5.1f L/m    ", waterFlow);
    lcd1.print(buf);
    lcd1.setCursor(0, 1);
    snprintf(buf, sizeof(buf), "C:%5.0f mL/m   ", chemFlow);
    lcd1.print(buf);
}

// =============================================================================
// updateLCD2()  — Row 3 now shows MQTT-received tank levels (not raw ADC)
// =============================================================================
void updateLCD2() {
    char buf[21] = {0};

    // Row 0: Status
    if (alarmLeak) {
        snprintf(buf, 21, "!! LEAK DETECTED !! ");
    } else if (alarmValveBlock) {
        snprintf(buf, 21, "ALARM: VALVE BLOCKED");
    } else if (alarmConc) {
        snprintf(buf, 21, "ALARM: CONC  ERROR  ");
    } else if (warnLowWater) {
        snprintf(buf, 21, "WARN:  LOW WATER    ");
    } else if (warnLowChem) {
        snprintf(buf, 21, "WARN:  LOW CHEMICAL ");
    } else if (dispPhase == PHASE_MIXING) {
        unsigned long elapsed = millis() - dispStartMs;
        int secsLeft = (int)((MIXING_DELAY_MS - min(elapsed, MIXING_DELAY_MS)) / 1000UL) + 1;
        snprintf(buf, 21, "MIXING  T%d  %2ds left", activeTank, secsLeft);
    } else if (dispPhase == PHASE_DISPENSING) {
        // Use MQTT-received level (percentage) instead of ADC
        int tPct = (int)((activeTank == 1) ? tank1Level : tank2Level);
        snprintf(buf, 21, "FILLING T%d   %3d%%->90", activeTank, tPct);
    } else {
        snprintf(buf, 21, "System OK  Standby  ");
    }
    lcd2.setCursor(0, 0);
    lcd2.print(buf);

    // Row 1: Water supply
    {
        int pct = (int)waterPct;
        int filled = pct / 10;
        char bar[11] = {0};
        for (int i = 0; i < 10; i++) bar[i] = (i < filled) ? '#' : '-';
        snprintf(buf, 21, "W:[%s]%3d%%  ", bar, pct);
    }
    lcd2.setCursor(0, 1);
    lcd2.print(buf);

    // Row 2: Chemical supply
    {
        int pct = (int)chemPct;
        int filled = pct / 10;
        char bar[11] = {0};
        for (int i = 0; i < 10; i++) bar[i] = (i < filled) ? '#' : '-';
        snprintf(buf, 21, "C:[%s]%3d%%  ", bar, pct);
    }
    lcd2.setCursor(0, 2);
    lcd2.print(buf);

    // Row 3: Dispensing tank levels (now from MQTT, not ADC)
    {
        int t1pct = (int)tank1Level;   // received via MQTT from Tank1 ESP32
        int t2pct = (int)tank2Level;   // received via MQTT from Tank2 ESP32
        snprintf(buf, 21, "T1:%3d%% T2:%3d%%[WIFI]", t1pct, t2pct);
    }
    lcd2.setCursor(0, 3);
    lcd2.print(buf);
}

// =============================================================================
// loop()
// =============================================================================
void loop() {
    connectWiFi();

    static bool wifiWasUp = false;
    bool wifiUp = (WiFi.status() == WL_CONNECTED);
    if (wifiUp && !wifiWasUp) {
        Serial.print("[WiFi] Connected — IP: ");
        Serial.println(WiFi.localIP());
    }
    if (!wifiUp && wifiWasUp) Serial.println("[WiFi] Disconnected — will reconnect");
    wifiWasUp = wifiUp;

    if (!mqttClient.connected()) {
        mqttReconnect();
    }
    mqttClient.loop();

    unsigned long now = millis();

    if (now - lastSensorMs >= SENSOR_READ_INTERVAL_MS) {
        lastSensorMs = now;
        readSensors();
    }

    checkAlarms();
    manageDispensing();
    controlBuzzer();

    if (now - lastLcd1Ms >= LCD1_UPDATE_INTERVAL_MS) {
        lastLcd1Ms = now;
        updateLCD1();
    }

    if (now - lastLcd2Ms >= LCD2_UPDATE_INTERVAL_MS) {
        lastLcd2Ms = now;
        updateLCD2();
    }

    if (now - lastOledMs >= OLED_UPDATE_INTERVAL_MS) {
        lastOledMs = now;
        updateOLED();
    }

    // Publish telemetry to Node-RED dashboard
    if (now - lastMqttPubMs >= MQTT_PUBLISH_INTERVAL_MS) {
        lastMqttPubMs = now;
        publishTelemetry();
    }
}
