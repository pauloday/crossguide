# Classic Bluetooth audio for the ESP32-S31

`lib/ClassicBt/esp32s31/cf_libbredr_app.a` is built here. It holds, in one relocatable object:

- `main/cf_bt.c`: the small interface the firmware uses (`lib/ClassicBt/include/cf_bt.h`)
- ESP-IDF's Bluedroid host (A2DP source, AVRCP) and the ESP32-S31's BR/EDR controller library

Only the `cf_bt_*` symbols are visible. The Arduino libraries are built with the NimBLE host and the LE controller, which
the page turner uses; many names are the same in both, so the two can only be in one firmware this way. They share the
radio and must not run at the same time (`src/btaudio/ClassicLink.cpp` sees to it).

## Rebuilding

The archive carries controller code of one ESP-IDF commit and calls the PHY, coexistence, FreeRTOS and heap functions of
the Arduino libraries. Both must be of the same ESP-IDF commit: `esp-idf.txt` beside the archive names it, and
`scripts/crossfade_audio_classic.py` stops the firmware build when they differ. After an update of the Arduino platform:

    git -C <esp-idf> checkout <commit in framework-arduinoespressif32-libs/versions.txt>
    git -C <esp-idf> submodule update --init --recursive
    . <esp-idf>/export.sh
    scripts/classic_bt/build.sh

`sdkconfig.defaults` is the Arduino libraries' own configuration for the S31 with Bluedroid and classic Bluetooth in place
of NimBLE and LE. Take it from the new libraries again if they changed.

The archive's file name matters: the libraries' linker script places the sections of `*libbredr_app.a`.

## Internal RAM

Espressif's libraries put about 26 KB of Bluetooth code in internal RAM. That RAM is taken from boot on, also with
Bluetooth off, and can leave too little for Wi-Fi to start. `to_flash.sh`, the last step of `build.sh`, moves that code to
flash. It is modelled on ESP-IDF's `CONFIG_BT_CTRL_RUN_IN_FLASH_ONLY`, which ESP-IDF does not offer for the S31. The two
Bluetooth interrupts now wait while flash is being written (`cf_bt_intr_alloc` in `src/btaudio/ClassicLink.cpp`), so a long
write can disturb Bluetooth audio. The firmware update from the memory card stops it first.

Licences: ESP-IDF and Bluedroid are Apache-2.0; the controller library is Espressif's prebuilt esp32s31-bt-lib (its NOTICE is in ESP-IDF).
