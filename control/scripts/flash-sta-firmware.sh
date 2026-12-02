#!/usr/bin/env bash
# Builds and flashes the firmware + LittleFS image, then opens the serial monitor so you can
# watch it join the home WiFi network and report its IP / mDNS hostname.
set -euo pipefail

cd "$(dirname "$0")/.."

PIO="${PIO_BIN:-pio}"

"$PIO" run -t upload
"$PIO" run -t uploadfs
"$PIO" device monitor
