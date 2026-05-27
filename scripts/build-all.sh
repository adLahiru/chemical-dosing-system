#!/usr/bin/env bash
# =============================================================================
# Build all 3 ESP32 PlatformIO projects
# Run from repo root:  bash scripts/build-all.sh
# Or via npm:          npm run build
# =============================================================================
set -e

ROOT="$(cd "$(dirname "$0")/.." && pwd)"

echo ""
echo "=============================================="
echo "  Building ESP32 Firmwares (PlatformIO)"
echo "=============================================="

echo ""
echo "--- firmware/esp32-main (Water + Chem + Mixing + Displays) ---"
cd "$ROOT/firmware/esp32-main" && pio run

echo ""
echo "--- firmware/esp32-tank1 (Far Location A) ---"
cd "$ROOT/firmware/esp32-tank1" && pio run

echo ""
echo "--- firmware/esp32-tank2 (Far Location B) ---"
cd "$ROOT/firmware/esp32-tank2" && pio run

echo ""
echo "=============================================="
echo "  ✓ All 3 firmwares compiled successfully"
echo ""
echo "  Next: Open VS Code workspace and start"
echo "  Wokwi simulations for each diagram.json"
echo "=============================================="
