#!/bin/bash
# Builds lib/ClassicBt/esp32s31/cf_libbredr_app.a (README.md). In an ESP-IDF shell (export.sh) of the commit named in
# lib/ClassicBt/esp32s31/esp-idf.txt:
#   scripts/classic_bt/build.sh [build directory]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
out="$root/lib/ClassicBt/esp32s31"
build="${1:-/tmp/crossfade_classic_bt}"
p=riscv32-esp-elf-

commit="$(git -C "$IDF_PATH" rev-parse HEAD)"
idf=(python "$IDF_PATH/tools/idf.py" --no-hints -C "$here" -B "$build" -D "SDKCONFIG=$build/sdkconfig" -D IDF_TARGET=esp32s31)
[ -f "$build/build.ninja" ] || "${idf[@]}" reconfigure
ninja -C "$build" esp-idf/bt/libbt.a esp-idf/main/libmain.a

wrapper="$build/esp-idf/main/CMakeFiles/__idf_main.dir/cf_bt.c.obj"
controller="$IDF_PATH/components/bt/controller/lib_esp32s31/esp32s31-bt-lib"
"${p}nm" --defined-only "$wrapper" | awk '$2 == "T" { print $3 }' > "$build/keep.txt"
roots=()
while read -r s; do roots+=(-u "$s"); done < "$build/keep.txt"

# One relocatable object of the wrapper and everything it needs of the host and the controller, unused sections left
# out; then every other symbol made local, so nothing meets the NimBLE host and LE controller of the Arduino libraries.
"${p}ld" -r --gc-sections "${roots[@]}" -Map "$build/cf_bt.map" -o "$build/all.o" "$wrapper" \
  --start-group "$build/esp-idf/bt/libbt.a" "$controller/libbredr_app.a" "$controller/libbtdm_common.a" --end-group
"${p}objcopy" --strip-debug --remove-section=.comment --keep-global-symbols="$build/keep.txt" "$build/all.o" "$build/cf_bt_all.o"
"${p}objcopy" --strip-unneeded "$build/cf_bt_all.o"
"$here/to_flash.sh" "$build/cf_bt_all.o"

mkdir -p "$out"
rm -f "$out/cf_libbredr_app.a"
# The name matters: the Arduino libraries' linker script puts the controller's sections of "*libbredr_app.a" in place.
"${p}ar" rcsD "$out/cf_libbredr_app.a" "$build/cf_bt_all.o"
echo "$commit" > "$out/esp-idf.txt"
"${p}size" "$build/cf_bt_all.o"
