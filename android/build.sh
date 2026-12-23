#!/usr/bin/env bash
# Builds the Android app. See README.md.
#   android/build.sh [output.apk] [extra Gradle arguments]
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
repo=$(dirname "$here")
out=${1:-$here/crossguide.apk}
shift || true
export ANDROID_HOME=${ANDROID_HOME:-$HOME/android-sdk}
key=${CROSSGUIDE_ANDROID_KEY:-$here/crossguide.keystore}

mkdir -p "$here/.deps"
cd "$here/.deps"

# clone <folder> <repository> <commit or tag>
clone() {
  [ -e "$1/.ready" ] && return
  rm -rf "$1"
  git clone -q "$2" "$1"
  git -C "$1" -c advice.detachedHead=false checkout -q "$3"
  if [ -f "$here/patches/$1.patch" ]; then git -C "$1" apply "$here/patches/$1.patch"; fi
  touch "$1/.ready"
}

# A changed patch means a fresh copy.
[ simulator/.ready -nt "$here/patches/simulator.patch" ] || rm -f simulator/.ready

# The first two match the pins in platformio.simulator.ini.
clone simulator https://github.com/maxvoltar/crosspoint-simulator.git a4f72d898bb9165c4bb1b6d3e8c8274db41d6048
clone AnimatedGIF https://github.com/bitbank2/AnimatedGIF.git d01888f0255fd0781fc2b8600b9111b14c999584
clone ArduinoJson https://github.com/bblanchon/ArduinoJson.git v7.4.2
clone QRCode https://github.com/ricmoo/QRCode.git 0d50ea4
clone SDL2 https://github.com/libsdl-org/SDL.git release-2.32.10

# Sources PlatformIO generates before a build.
cd "$repo"
python3 scripts/gen_i18n.py lib/I18n/translations lib/I18n --strip-unused --compress > /dev/null
python3 scripts/gen_mode_masks.py > /dev/null
python3 scripts/gen_mapstyle.py > /dev/null
python3 scripts/build_html.py > /dev/null

# What the app's SD card holds on first start: sample-card, test books, sample
# articles and, when CROSSGUIDE_ANDROID_CARD names a folder, everything in it.
card=$(mktemp -d)
trap 'rm -rf "$card"' EXIT
mkdir -p "$card/pocketwiki" "$here/.deps/assets"
cp -r "$here/sample-card/." test/epubs/*.epub "$card/"
cp test/wiki/fixtures/*.pwa "$card/pocketwiki/"
if [ -n "${CROSSGUIDE_ANDROID_CARD:-}" ]; then cp -r "$CROSSGUIDE_ANDROID_CARD/." "$card/"; fi
rm -f "$here/.deps/assets/card.zip"
(cd "$card" && zip -qr "$here/.deps/assets/card.zip" .)

# What the app flashes a reader with.
python3 "$here/flasher-stub/pack.py" "$here/.deps/assets/flasher-stub.bin"
rm -f "$here/.deps/assets/firmware.bin"
if [ -n "${CROSSGUIDE_FIRMWARE:-}" ]; then cp "$CROSSGUIDE_FIRMWARE" "$here/.deps/assets/firmware.bin"; fi

if [ ! -f "$key" ]; then
  keytool -genkeypair -keystore "$key" -storepass android -keypass android -alias crossguide \
    -keyalg RSA -validity 20000 -dname "CN=Crossguide" 2> /dev/null
fi

version=$(python3 - <<'PY'
import configparser
ini = configparser.ConfigParser()
ini.read("platformio.ini", encoding="utf-8")
print(ini["crossguide"]["version"])
PY
)-$(git rev-parse --short HEAD)
ccache=()
if command -v ccache > /dev/null; then ccache=(-Pccache=1); fi
gradle -q -p "$here" assembleRelease -PcrossguideVersion="$version" -PcrossguideKey="$key" "${ccache[@]}" "$@"
cp "$here/app/build/outputs/apk/release/app-release.apk" "$out"
echo "Built $out"
