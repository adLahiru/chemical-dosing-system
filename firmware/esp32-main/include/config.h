#pragma once
// =============================================================================
//  ██████╗ ██████╗ ███╗   ██╗███████╗██╗ ██████╗
// ██╔════╝██╔═══██╗████╗  ██║██╔════╝██║██╔════╝
// ██║     ██║   ██║██╔██╗ ██║█████╗  ██║██║  ███╗
// ██║     ██║   ██║██║╚██╗██║██╔══╝  ██║██║   ██║
// ╚██████╗╚██████╔╝██║ ╚████║██║     ██║╚██████╔╝
//  ╚═════╝ ╚═════╝ ╚═╝  ╚═══╝╚═╝     ╚═╝ ╚═════╝
//
//  Hospital Disinfectant Dispensing System — CONFIG FILE
//  Change anything here; main.cpp picks it up automatically.
// =============================================================================

// ─────────────────────────────────────────────────────────────────────────────
// SECTION 1 │ CHEMICAL–WATER MIXING RATIO
// ─────────────────────────────────────────────────────────────────────────────
// Target disinfectant concentration: 500 PPM equivalent
//
// MIXING_RATIO_CHEM_TO_WATER:
//   Parts of concentrated chemical per 1000 parts of water.
//   e.g.  0.5  →  0.5 mL chemical per 1000 mL water  ≈ 500 PPM
//         1.0  →  1.0 mL chemical per 1000 mL water  ≈ 1000 PPM
//
// The system checks actual flow rates and sets alarmConc if the
// live ratio deviates beyond MIXING_RATIO_TOLERANCE_PCT.
#define MIXING_RATIO_CHEM_TO_WATER     0.5f   // mL chemical / 1000 mL water
#define MIXING_RATIO_TOLERANCE_PCT    20.0f   // ± % deviation before alarm


// ─────────────────────────────────────────────────────────────────────────────
// SECTION 2 │ TANK CAPACITIES
// ─────────────────────────────────────────────────────────────────────────────
#define WATER_TANK_CAPACITY_L         50.0f   // litres — purified water tank
#define CHEM_TANK_CAPACITY_L          10.0f   // litres — concentrated chemical
#define DISP_TANK_CAPACITY_L           5.0f   // litres — each dispensing tank


// ─────────────────────────────────────────────────────────────────────────────
// SECTION 3 │ FLOW RATES
// ─────────────────────────────────────────────────────────────────────────────
// Water flows by gravity → rate ∝ tank level.
//   waterFlow [L/min] = (level% / 100) × MAX_WATER_FLOW
#define MAX_WATER_FLOW                10.0f   // L/min at 100% water level

// Chemical pump: pressure/level dependent.
//   chemFlow [mL/min] = level% × CHEM_FLOW_FACTOR
#define CHEM_FLOW_FACTOR               0.5f   // mL/min per % level


// ─────────────────────────────────────────────────────────────────────────────
// SECTION 4 │ WARNING / ALARM THRESHOLDS
// ─────────────────────────────────────────────────────────────────────────────
// Levels below these values trigger warnings on LCD2.
#define WATER_LOW_WARN_PCT            15      // % — "LOW WATER" warning
#define CHEM_LOW_WARN_PCT             20      // % — "LOW CHEMICAL" warning

// Dispensing tanks: trigger a refill when ADC reading drops below this value.
//   ADC range 0–4095 → 1024 ≈ 25%
#define DISP_TANK_REFILL_ADC_THRESH  1024    // ~25% of tank capacity

// Stop a dispensing cycle (or skip its start) when the target tank is this full.
//   ADC 4095 = 100%.  3686 ≈ 90%  — leaves a small safety headroom.
#define DISP_TANK_FULL_ADC_THRESH    3686    // ~90% — considered full


// ─────────────────────────────────────────────────────────────────────────────
// SECTION 5 │ DISPENSING / REFILL PARAMETERS
// ─────────────────────────────────────────────────────────────────────────────
// How much diluted solution to deliver per refill cycle.
#define REFILL_TARGET_VOLUME_ML      500.0f   // mL per refill

// Minimum refill time guard (prevents instant close if flow is huge).
#define REFILL_MIN_DURATION_MS     12000UL    // ms  — 12 s minimum dispensing phase

// Maximum refill time guard (safety cut-off).
#define REFILL_MAX_DURATION_MS    120000UL    // ms  (2 minutes)


// ─────────────────────────────────────────────────────────────────────────────
// SECTION 6 │ TIMING INTERVALS (milliseconds)
// ─────────────────────────────────────────────────────────────────────────────
#define SENSOR_READ_INTERVAL_MS       100UL   // how often to read ADC & buttons
#define LCD1_UPDATE_INTERVAL_MS       500UL   // flow rate display refresh
#define LCD2_UPDATE_INTERVAL_MS       250UL   // status / alarm display refresh (fast for countdown)
#define OLED_UPDATE_INTERVAL_MS      1000UL   // water gauge refresh


// ─────────────────────────────────────────────────────────────────────────────
// SECTION 7 │ BUZZER TIMING (milliseconds)
// ─────────────────────────────────────────────────────────────────────────────
#define BZ_BEEP_ON_MS                 150UL   // buzzer ON duration per beep
#define BZ_BEEP_OFF_MS                150UL   // buzzer OFF gap between beeps
#define BZ_RAPID_COUNT                  5     // beeps per burst (valve-block)
#define BZ_RAPID_PAUSE_MS             800UL   // silence between bursts
#define BZ_SHORT_COUNT                  3     // beeps for concentration alarm


// ─────────────────────────────────────────────────────────────────────────────
// SECTION 8 │ I2C HARDWARE ADDRESSES
// ─────────────────────────────────────────────────────────────────────────────
#define OLED_I2C_ADDR               0x3C    // SSD1306
#define LCD1_I2C_ADDR               0x27    // Flow-rate LCD  (Bus A)
#define LCD2_I2C_ADDR               0x27    // Status LCD     (Bus B)


// ─────────────────────────────────────────────────────────────────────────────
// SECTION 9 │ OLED DISPLAY SIZE
// ─────────────────────────────────────────────────────────────────────────────
#define OLED_SCREEN_WIDTH            128
#define OLED_SCREEN_HEIGHT            64


// ─────────────────────────────────────────────────────────────────────────────
// SECTION 10 │ SERIAL DEBUG
// ─────────────────────────────────────────────────────────────────────────────
#define SERIAL_BAUD_RATE           115200
#define DEBUG_ENABLED                   1    // set 0 to silence all Serial prints
