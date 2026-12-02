#!/usr/bin/env bash
# Rescans WiFi and lists visible networks, so we can check whether the
# ESP32 "XY-SK60-DPS" access point is visible to this machine.
set -euo pipefail

nmcli device wifi rescan
sleep 3
nmcli -f SSID,CHAN,SIGNAL,SECURITY device wifi list
