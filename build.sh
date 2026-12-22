#!/bin/bash
# build.sh [PORT] [--solo SCENE] [--bench] — build PharmacyRave for the Waveshare ESP32-S3-Touch-AMOLED-1.43C; with a
# PORT, flash it over USB too. Needs arduino-cli with the ESP32 core 3.3.11, and the PopkaStudio submodule (its lib/Halo
# and the board's partition table). The submodule stays as it is: a copy of its lib in build/popka gets patches/*.patch.
#   ./build.sh                        build only
#   ./build.sh /dev/cu.usbmodem101    build and flash
#   ./build.sh --solo dna             that scene alone — a quick compile check, never flashed (own build folder)
#   ./build.sh --bench                it plays a test track from flash instead of listening (silent measurements: SCENES.md);
#                                     needs python3 with numpy and Pillow (or PYTHON=…)
set -eo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
SK="$ROOT/PharmacyRave"; POPKA="$ROOT/PopkaStudio"
PORT=""; SOLO=""; BENCH=""
while [ $# -gt 0 ]; do
  case "$1" in
    --solo) SOLO="${2:?--solo: which scene}"; shift ;;
    --bench) BENCH=1 ;;
    -*) echo "unknown option $1"; exit 1 ;;
    *) PORT="$1" ;;
  esac
  shift
done
command -v arduino-cli > /dev/null || { echo "arduino-cli is missing: https://arduino.github.io/arduino-cli/latest/installation/"; exit 1; }
[ -d "$POPKA/lib/Halo" ] || { echo "PopkaStudio is missing: git submodule update --init"; exit 1; }
FLAGS="-DHALO_BOARD_AMOLED143C"
if [ -n "$BENCH" ]; then
  mkdir -p "$ROOT/build/rave"
  "${PYTHON:-python3}" "$ROOT/tools/rave_sim.py" --make-bench "$ROOT/build/rave/bench_track.raw" || { echo "no test track (above)"; exit 1; }
  FLAGS="$FLAGS -DRAVE_BENCH -Wa,-I$ROOT/build/rave"
fi
if [ -n "$SOLO" ]; then
  ID=$(grep -E "^#define RAVE_ID_$(echo "$SOLO" | tr a-z A-Z) " "$SK/scenes.h" | awk '{print $3}') || true
  [ -n "$ID" ] || { echo "no scene '$SOLO' in scenes.h"; exit 1; }
  FLAGS="$FLAGS -DRAVE_SOLO=$ID"
fi
FQBN="esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,FlashMode=qio,PartitionScheme=default_8MB,USBMode=hwcdc,CDCOnBoot=cdc,UploadSpeed=921600"
# PopkaStudio's libraries with our patches: made again when the submodule or a patch changes
LIBS="$ROOT/build/popka"
STAMP="$({ git -C "$POPKA" rev-parse HEAD; git -C "$POPKA" diff -- lib; cat "$ROOT"/patches/*.patch; } 2>/dev/null | shasum)"
if [ "$(cat "$LIBS/stamp" 2>/dev/null)" != "$STAMP" ]; then
  rm -rf "$LIBS"; mkdir -p "$LIBS"; cp -R "$POPKA/lib" "$LIBS/lib"
  for P in "$ROOT"/patches/*.patch; do
    patch -p1 -s -N -F 0 -d "$LIBS" < "$P" || { echo "patches/$(basename "$P") doesn't fit this PopkaStudio: update the patch, or drop it if Halo has the change now"; exit 1; }
  done
  echo "$STAMP" > "$LIBS/stamp"
fi
OUT="$ROOT/build/PharmacyRave${SOLO:+-$SOLO}${BENCH:+-bench}"; LOG="$OUT.log"; mkdir -p "$OUT"
arduino-cli compile --fqbn "$FQBN" \
  --build-property "compiler.cpp.extra_flags=$FLAGS" --build-property "compiler.c.extra_flags=$FLAGS" \
  --build-property "recipe.hooks.prebuild.9.pattern=/bin/cp -f \"$POPKA/boards/amoled143c/partitions.csv\" \"{build.path}/partitions.csv\"" \
  --build-property "upload.maximum_size=5242880" \
  --libraries "$LIBS/lib" --build-path "$OUT" "$SK" > "$LOG" 2>&1 || {
    grep -E "(error|Error)" -A3 "$LOG" | grep -v "^--$" | head -40 || true; tail -3 "$LOG"; echo "(full log: $LOG)"; exit 1; }
grep -E "PharmacyRave/[A-Za-z_]+\.(h|ino):[0-9]+:[0-9]+: warning" -A2 "$LOG" | head -20 || true
grep -E "^Sketch uses|^Global" "$LOG"
[ -n "$PORT" ] || exit 0
[ -z "$SOLO" ] || { echo "(a --solo build is a check only: not flashed)"; exit 0; }
arduino-cli upload -p "$PORT" --fqbn "$FQBN" --input-dir "$OUT"
