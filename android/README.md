# Crossguide on an Android phone

An app that runs the Crossguide interface on a phone, to try a change without flashing the reader. It is the real
firmware code with the desktop simulator's stand-in hardware, built for Android instead of a computer.

## What it shows

- The panel at its own size, 684 x 1216, scaled to the phone. It stays fixed as on the reader: turn the phone to
  read a landscape page.
- The reader's buttons in a bar below: the three cover keys (Prev, Home, Next), OK (the BOOT button) and Power. Long
  presses work. The phone's volume keys are the reader's.
- More > Add files copies files to the app's SD card and restarts the reader. Fonts go to `fonts`, articles (`.pwa`)
  to `pocketwiki`, the rest to the top. For recordings the app asks: Music, or Audiobook, where several files (or a
  `.zip` of them, as LibriVox offers) become one book's chapters. Any other `.zip` is unpacked as it is, so one laid out
  like an SD card fills all the folders. The reader plays MP3 and FLAC; AAC (`.m4a`, `.m4b`) is not built in.
- More > Share screenshot saves the panel as a PNG in panel pixels.
- More > Flash a reader writes the firmware to a reader on the phone's USB-C port; see below.
- More > Reset SD card puts the sample files back, for a first-run look.

It does not show refresh speed, ghosting or the panel's grays, and it plays no sound, records silence and has no
Bluetooth. Check those on the reader. The firmware's serial log is in `Android/data/com.crossguide.simulator/files/log.txt`.

The first start puts sample files on the card: *Fables* by Aesop (the [Standard Ebooks](https://standardebooks.org)
edition, public domain, its cover turned into a JPEG), the repository's test books and the sample wiki articles.

## Flashing a reader

Connect an E-Ink 4 Plus to the phone with a USB-C data cable and wake it. Android offers to open the app; More > Flash a
reader does the same. "Flash the reader" writes the firmware that came with the app, "Flash another file" a full image
or an app image (`firmware.bin`) from the phone. Nothing is written until one is tapped.

- The reader's settings stay, unless the file is a full image with settings of its own. The SD card is not touched.
- The app refuses files for another chip, other chips, and readers locked to their maker's firmware. It checks what it
  wrote against the file.
- If the reader is not found, turn it off, hold OK, and turn it on while you hold it. This also works after a flash that
  stopped halfway.

`EspFlasher.java` speaks the protocol of Espressif's esptool, with the same helper program (`flasher-stub`).
`test/flash_test.py <full image>` runs it and esptool against a stand-in chip and compares the two. It does not cover
`UsbReader.java`, which needs a phone and a reader.

## Building

Needs JDK 17 or newer, Gradle 8.13 or newer, Python 3, git, zip and the Android SDK in `ANDROID_HOME` with
`platforms;android-35`, `build-tools;35.0.0`, `ndk;28.2.13676358` and `cmake;3.22.1`. Then:

    android/build.sh crossguide.apk

- `CROSSGUIDE_ANDROID_KEY` is the signing keystore; without it, one is made in `android/crossguide.keystore`. Keep it:
  Android installs an update only when the key is the same.
- `CROSSGUIDE_ANDROID_CARD` is a folder with more files for the sample SD card.
- `CROSSGUIDE_FIRMWARE` is the full image that "Flash the reader" writes. Without it, the app only offers another file.
  Make one from a firmware build with `esptool --chip esp32s31 merge-bin`: `bootloader.bin` at 0x2000, `partitions.bin`
  at 0x8000, `boot_app0.bin` at 0xe000 and `firmware.bin` at 0x10000.
- `-Pabi=x86_64` after the output name builds for the Android emulator on a computer.

`app/CMakeLists.txt` repeats the flags of `[env:simulator_metalio_eink4_plus]` in `platformio.simulator.ini`; change both
together. `patches/simulator.patch` holds the Android changes to the simulator.
