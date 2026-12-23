#!/bin/bash
# Moves the Bluetooth code of one relocatable object out of internal RAM (README.md, "Internal RAM"):
#   scripts/classic_bt/to_flash.sh <object>
# * .iram1.* becomes .text.cf_iram1.*, which the linker script puts in flash; .critical_iram stays in internal RAM.
#   Modelled on ESP-IDF's CONFIG_BT_CTRL_RUN_IN_FLASH_ONLY, which ESP-IDF does not offer for the S31.
# * esp_intr_alloc becomes cf_bt_intr_alloc (src/btaudio/ClassicLink.cpp), which leaves out ESP_INTR_FLAG_IRAM: the
#   interrupts wait while flash is written, as their handlers cannot run then. A long write can disturb Bluetooth.
set -euo pipefail
p="${CROSS_PREFIX:-riscv32-esp-elf-}"
object="$1"
args=(--redefine-sym esp_intr_alloc=cf_bt_intr_alloc)
while read -r s; do args+=(--rename-section "$s=.text.cf_iram1${s#.iram1}"); done < <(
  "${p}objdump" -h "$object" | awk '$2 ~ /^\.iram1/ { print $2 }' | sort -u)
"${p}objcopy" "${args[@]}" "$object"
if "${p}objdump" -h "$object" | grep -q ' \.iram1'; then
  echo "to_flash.sh: .iram1 is left in $object" >&2
  exit 1
fi
