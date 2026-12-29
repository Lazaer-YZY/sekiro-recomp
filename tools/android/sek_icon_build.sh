#!/usr/bin/env bash
# The neutral launcher icon: vector layers (all densities; minSdk 28, so no legacy PNGs) and the preview sheet, into
# out/icon/. Patch 0013 carries res/; rerun this and refresh the patch after a design change.
#   bash tools/android/sek_icon_build.sh [out dir]
set -euo pipefail
cd "$(dirname "$0")/../.."
O=${1:-out/icon}; OW=$(cygpath -m "$PWD/$O")
python -I tools/android/sek_icon_gen.py "$OW"
EDGE="/c/Program Files (x86)/Microsoft/Edge/Application/msedge.exe"
"$EDGE" --headless=new --disable-gpu --hide-scrollbars --window-size=1500,1030 \
  --screenshot="$(cygpath -w "$PWD/$O/preview/sheet.png")" "file:///${OW// /%20}/preview/preview.html" >/dev/null 2>&1
find "$O/res" -type f | sort
