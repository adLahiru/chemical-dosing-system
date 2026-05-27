# Hospital Chemical Dosing System

An embedded IoT system for automated hospital chemical dosing using three ESP32 microcontrollers communicating over MQTT (WiFi). Each ESP32 runs as a standalone PlatformIO/Wokwi project; a lightweight Node.js broker ties them together.

---

## Architecture

```
┌─────────────────────────────────────────────────────────────┐
│  Main Unit ESP32  (firmware/esp32-main)                     │
│  • Water tank level sensor (pot)   • Chemical tank sensor   │
│  • Water valve LED                 • Chemical pump LED      │
│  • Mixing chamber valve LED        • Distribution pump LED  │
│  • Leak / valve-block / conc sensors  • Buzzer alarm        │
│  • OLED water gauge                • 2× LCD status panels   │
│  • Controls Tank 1 & Tank 2 via MQTT                        │
└──────────────────────┬──────────────────────────────────────┘
                       │ MQTT (WiFi → localhost:1883)
        ┌──────────────┴──────────────┐
        ▼                             ▼
┌────────────────┐           ┌────────────────┐
│ Tank 1 ESP32   │           │ Tank 2 ESP32   │
│ Far Location A │           │ Far Location B │
│ (esp32-tank1)  │           │ (esp32-tank2)  │
│ • Piezometer   │           │ • Piezometer   │
│ • Inlet valve  │           │ • Inlet valve  │
│ • LCD display  │           │ • LCD display  │
└────────────────┘           └────────────────┘
        │                             │
        └──────────┬──────────────────┘
                   ▼
        ┌─────────────────────┐
        │  Aedes MQTT Broker  │
        │  localhost:1883     │
        └─────────────────────┘
```

### MQTT Topics

| Topic | Direction | Description |
|---|---|---|
| `chem/water/level` | Main → Broker | Water tank level % |
| `chem/water/flow` | Main → Broker | Water flow rate L/min |
| `chem/chem/level` | Main → Broker | Chemical tank level % |
| `chem/chem/flow` | Main → Broker | Chemical flow rate mL/min |
| `chem/system/state` | Main → Broker | IDLE / MIXING / DISPENSING |
| `chem/system/active_tank` | Main → Broker | 0, 1, or 2 |
| `chem/system/alarms` | Main → Broker | JSON alarm array |
| `chem/system/queue` | Main → Broker | JSON dispensing queue |
| `chem/outputs/water_valve` | Main → Broker | OPEN / CLOSED |
| `chem/outputs/chem_pump` | Main → Broker | ON / OFF |
| `chem/outputs/chamber_valve` | Main → Broker | OPEN / CLOSED |
| `chem/outputs/dist_pump` | Main → Broker | ON / OFF |
| `chem/outputs/tank1_valve` | Main → Broker | OPEN / CLOSED |
| `chem/outputs/tank2_valve` | Main → Broker | OPEN / CLOSED |
| `chem/tank1/level` | Tank1 → Broker | Tank 1 level % |
| `chem/tank1/valve` | Broker → Tank1 | OPEN / CLOSE command |
| `chem/tank2/level` | Tank2 → Broker | Tank 2 level % |
| `chem/tank2/valve` | Broker → Tank2 | OPEN / CLOSE command |

---

## Project Structure

```
chemical-dosing-system/
├── firmware/
│   ├── esp32-main/               Main unit (water + chem + mixing + displays)
│   │   ├── src/main.cpp          Full Arduino/PlatformIO firmware (~1000 lines)
│   │   ├── include/config.h      Tunable constants (WiFi creds, thresholds, pins)
│   │   ├── diagram.json          14-component Wokwi circuit
│   │   ├── platformio.ini        PubSubClient + Adafruit SSD1306 + LiquidCrystal_I2C
│   │   └── wokwi.toml            net.forward localhost:1883
│   │
│   ├── esp32-tank1/              Dispensing Tank 1 — Far Location A
│   │   ├── src/main.cpp          Level publish + valve subscribe + LCD
│   │   ├── diagram.json          ESP32 + pot + LED + LCD1602
│   │   ├── platformio.ini        PubSubClient + LiquidCrystal_I2C
│   │   └── wokwi.toml            net.forward localhost:1883
│   │
│   └── esp32-tank2/              Dispensing Tank 2 — Far Location B
│       ├── src/main.cpp          (same structure as tank1)
│       ├── diagram.json
│       ├── platformio.ini
│       └── wokwi.toml
│
├── broker/
│   └── index.js                  Aedes MQTT broker (port 1883 + WS 9001)
│
├── scripts/
│   └── build-all.sh              Build all 3 PlatformIO projects
│
├── .gitignore
├── ChemicalDosing.code-workspace  VS Code multi-root workspace
├── package.json                  npm scripts
└── README.md
```

---

## Quick Start

### Prerequisites

- [Node.js](https://nodejs.org) v18+
- [PlatformIO CLI](https://docs.platformio.org/en/latest/core/installation/) (`pip install platformio`)
- [VS Code](https://code.visualstudio.com/) with extensions:
  - **PlatformIO IDE** (`platformio.platformio-ide`)
  - **Wokwi for VS Code** (`wokwi.wokwi-vscode`) + a free [Wokwi license](https://wokwi.com/license)

### One-Time Setup

```bash
# 1. Clone the repository
git clone https://github.com/<your-username>/chemical-dosing-system.git
cd chemical-dosing-system

# 2. Install Node.js dependencies (broker only)
npm install

# 3. Build all 3 ESP32 firmwares (takes 3–5 min first time)
npm run build
```

### Daily Startup

**Step 1 — Start the MQTT broker (terminal):**
```bash
npm run dev
```

**Step 2 — Open the VS Code workspace:**
```
File → Open Workspace from File → ChemicalDosing.code-workspace
```

**Step 3 — Start all 3 Wokwi simulations:**
```
In VS Code Explorer:
  → Right-click firmware/esp32-main/diagram.json  → "Start Wokwi Simulation"
  → Right-click firmware/esp32-tank1/diagram.json → "Start Wokwi Simulation"
  → Right-click firmware/esp32-tank2/diagram.json → "Start Wokwi Simulation"
```

Each simulation opens as an interactive tab. Rotate potentiometers with the mouse, watch LEDs animate, and see MQTT messages flow in the broker terminal.

---

## How the Simulation Works

| Input | Simulates | Effect |
|---|---|---|
| Main pot1 (GPIO34) | Water tank level sensor | Water level reading |
| Main pot2 (GPIO35) | Chemical tank level sensor | Chem level reading |
| Main btn1 (GPIO23) | Leak sensor | Triggers LEAK alarm + buzzer |
| Main btn2 (GPIO19) | Valve blockage sensor | Triggers VALVE_BLOCK alarm |
| Main btn3 (GPIO13) | Concentration sensor | Triggers CONCENTRATION alarm |
| Tank1 pot (GPIO34) | Piezometer (tank fill level) | < 25% → main unit queues refill |
| Tank2 pot (GPIO34) | Piezometer (tank fill level) | < 25% → main unit queues refill |

### Dispensing Cycle

1. Turn Tank 1 pot below 25% → Main unit enqueues Tank 1
2. Main unit enters **MIXING** (10 second countdown, all local LEDs ON)
3. Main unit enters **DISPENSING** → opens Tank 1 valve via MQTT
4. Tank 1 LED turns GREEN (valve OPEN), LCD shows `Valve: OPEN`
5. Turn Tank 1 pot up to ≥ 90% → Main unit closes valve
6. System returns to **IDLE**

---

## Rebuilding Firmware

After changing C++ source code, rebuild before restarting Wokwi:

```bash
npm run build           # rebuild all 3
npm run build:main      # rebuild main unit only
npm run build:tank1     # rebuild tank 1 only
npm run build:tank2     # rebuild tank 2 only
```

---

## License

MIT
