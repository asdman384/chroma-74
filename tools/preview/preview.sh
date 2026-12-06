#!/bin/sh
# Render the screen layout on the host computer. No device is necessary.
# Requirements: python with the "ziglang" and "pillow" packages (pip install ziglang pillow).
# Usage: tools/preview/preview.sh [python] [output_dir]
# The default output directory is tools/preview/out (not in git).
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$HERE/../.."
PY="${1:-python}"
OUT="${2:-$HERE/out}"
GFX="$ROOT/.pio/libdeps/seeed_xiao_esp32c3/Adafruit GFX Library/src"
mkdir -p "$OUT"

# 32-bit target: Adafruit GFX reads font pointers as 32-bit values.
"$PY" -m ziglang c++ -target x86-windows-gnu -std=c++17 -O1 -DARDUINO=100 -w \
  -I "$HERE/stubs" -I "$GFX" -I "$ROOT/src" \
  "$HERE/preview.cpp" "$ROOT/src/ui.cpp" "$GFX/Adafruit_GFX.cpp" \
  -o "$OUT/preview.exe"

"$OUT/preview.exe" "$OUT"

"$PY" - "$OUT" <<'EOF'
import sys, glob, os
from PIL import Image
for p in glob.glob(os.path.join(sys.argv[1], "*.pgm")):
    Image.open(p).save(p[:-4] + ".png")
    os.remove(p)
EOF
echo "PNG files are in $OUT"
