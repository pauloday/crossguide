# Crossguide

<table>
  <tr>
    <td width="33%"><img src="docs/images/screens/start.png" alt="Start screen" width="100%"></td>
    <td width="33%"><img src="docs/images/screens/library.png" alt="Library with the icons for maps, wiki and audio" width="100%"></td>
    <td width="33%"><img src="docs/images/screens/wiki.png" alt="A wiki article with links" width="100%"></td>
  </tr>
</table>

Crossguide is firmware for the Metalio E-Ink 4 Plus: books, music, audiobooks,
podcasts, offline maps and an offline wiki, in one calm interface.

It is an early, personal project. The screens above are from the simulator.

## What it does

- **Opens where you were.** There is no home screen: it starts on the book, map,
  article or audio you had open. A tap brings up a menu with icons for the rest.
- **Books.** The book list is split into Reading, Unread and Finished. Reads EPUB and text books, with any `.ttf` or `.otf` font.
- **Audio.** The headphones icon opens music, audiobooks and podcasts. They play on the reader's speaker, or on
  USB-C or Bluetooth headphones.
- **Recorder.** Record a voice note; the reader writes the words out by itself, and the recording stays.
- **Maps.** OpenStreetMap from the memory card. See [Offline maps](docs/offline-maps.md).
- **Wiki.** PocketWiki archives from the memory card, with search and links.
  See [Offline wiki](docs/offline-wiki.md).

The [guide](USER_GUIDE.md) covers reading, fonts and settings.

## How current it is with CrossPoint

Crossguide is built on top of CrossPoint and takes in its changes from time to time.

| What | Details |
| --- | --- |
| Last update from CrossPoint | 17 December 2026 |
| CrossPoint version | 2.1.0 |
| CrossPoint commit | [`7b87ed8a`](https://github.com/crosspoint-reader/crosspoint-reader/commit/7b87ed8a) on the Metalio E-Ink 4 Plus branch ([pull request 4277](https://github.com/crosspoint-reader/crosspoint-reader/pull/4277)) |
| Single fixes taken since | 17 December 2026: the first automatic Wi-Fi connection gets the full time ([`665c2ec2`](https://github.com/crosspoint-reader/crosspoint-reader/commit/665c2ec2)), a refused Wi-Fi scan is retried ([`e0f8fa18`](https://github.com/crosspoint-reader/crosspoint-reader/commit/e0f8fa18)), the reader stays awake during auto page turn ([`1946892a`](https://github.com/crosspoint-reader/crosspoint-reader/commit/1946892a)), 100% only at a book's end ([`57c17e41`](https://github.com/crosspoint-reader/crosspoint-reader/commit/57c17e41)) |

Other fixes and features added to CrossPoint after 3 December 2026 are not in
Crossguide yet.

## Supported devices

| Device | Status |
| --- | --- |
| Metalio E-Ink 4 Plus | Supported. This is the device Crossguide is made for. |
| Xteink X4 Pro | Can be built, but audio, maps and the wiki are not tested there. |

Crossguide needs a touch screen and extra memory (PSRAM) for `.ttf` fonts. The other
devices CrossPoint runs on are not supported and get no Crossguide builds. For
those, use [CrossPoint Reader](https://crosspointreader.com) itself.

## Install

You need a supported device, a USB-C cable and a computer with Chrome or
Edge.

1. Download the file for your device from the
   [latest release](https://github.com/pauloday/crossguide/releases/latest):
   `crossguide-<version>-metalio_eink4_plus.bin` for the Metalio E-Ink 4 Plus, or
   `crossguide-<version>-x4pro.bin` for the Xteink X4 Pro.
2. Connect the device to your computer with the USB-C cable and wake it.
3. Open the CrossPoint flash tools at <https://crosspointreader.com/#flash-tools>
   and select your device.
4. Choose "Custom .bin" and give it the file you downloaded. The page adds the
   other parts the device needs.
5. Wait for it to finish. The device restarts into Crossguide.

Installing does not touch the books on the memory card.

To add reading fonts, copy `.ttf` or `.otf` files to a `fonts` folder on the
memory card. See [SD card fonts](docs/sd-card-fonts.md).

### Update

Install the newer file the same way. The device can also look for a new Crossguide
release itself over Wi-Fi: Tools > System > Check for updates. It picks the
file for its own model.

### Go back to CrossPoint

Open the same flash tools page, select your device and install a CrossPoint
release.

## Versions

Crossguide has its own version number, separate from CrossPoint's. The device shows
it when it starts, at the bottom of Tools and under Tools > System > About.

- `1.0.0` is a release, downloaded from this page.
- `1.0.1-dev.1735-65ef328` is a build made from source: the version it is
  working toward, a build number that goes up with every change, and the exact
  commit. A `+` at the end means it had unsaved changes.

Each [release](https://github.com/pauloday/crossguide/releases) lists what
changed.

## Build it yourself

You need [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html)
6.2 or newer, running on Python 3.13.

```bash
git clone --recursive https://github.com/pauloday/crossguide.git
```

```bash
cd crossguide
```

Build and flash a connected Metalio E-Ink 4 Plus:

```bash
pio run -e metalio_eink4_plus -t upload
```

The Xteink X4 Pro uses another platform version. Build it in its own
PlatformIO folder, so the two never share tools:

```bash
PLATFORMIO_CORE_DIR=~/.platformio-x4pro pio run -e x4pro -t upload
```

[THEME-NOTES.md](THEME-NOTES.md) explains how the Crossguide code is laid out, how
to run the desktop preview and how to pull in changes from CrossPoint.

### Making a release

1. Set the new version under `[crossguide]` in `platformio.ini` and push.
2. Publish a GitHub release whose tag is that version, for example `0.2.0`
   (no `v`).
3. The "Crossguide release" workflow builds the firmware for both devices and
   attaches `crossguide-<version>-metalio_eink4_plus.bin` and
   `crossguide-<version>-x4pro.bin` to the release, each with its license file.

The tag must equal the version in `platformio.ini`, or the workflow stops.

## Credits and license

Crossguide is built on [Kaft](https://github.com/maxvoltar/kaft-crosspoint), which designed
its interface, [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader)
and the [FreeInk SDK](https://github.com/Free-Ink/freeink-sdk). Audio comes from
Crossfade, maps from [ExplorInk](https://github.com/rfordinal/explorink) and the wiki from
[PocketWiki](https://github.com/mohitagw15856/PocketWiki). Metalio E-Ink 4 Plus support
comes from the CrossPoint community.

The code Crossguide adds was written by AI coding agents. The code is under the [MIT License](LICENSE), as CrossPoint is. Fonts and
third-party code keep their own licenses, listed in [licenses](licenses/).
