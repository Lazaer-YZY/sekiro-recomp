#!/bin/bash
# no test-only stub key may reach a player. our test key that keeps Wolf alive in test fights
# (test_nodeath), and every key beginning with test_, must never be set by a release: not in the steam_stub.ini the app writes, not in a
# Menu preset, not in the Menu's or the launcher's code. The release APK packs no steam_stub.ini of its own (the app writes it at start from
# its code), so the APK check reads what the app is built from: every dex string and every text file under assets/, as packed.
#   check_no_test_keys.sh src <folder>   OUR sources: patches/ludashi (patches, Menu, controls and second-screen Java); any test_ name fails (pending/: not built, not read)
#   check_no_test_keys.sh apk <file>     the built APK: any test_ name in a dex or a text asset that is not in test_names_upstream.txt fails;
#                                        and OUR binaries in it (assets/sek/**/*.dll, assets/aot/**/*.so, lib/*/libsek*.so): any test_ name
#                                        (plain or UTF-16) fails, and "TEST: " at the start of a string (a log line of a test key) fails
#                                        (2026-12-25: test4's stub 86fde4b7 carries our test keys; the release stub must not)
#   check_no_test_keys.sh bin <file>     the same binary rule on one file (a stub before it is packed)
#                                        (upstream Winlator and its libraries carry ~30 such names: AndroidX, Material, jsoncpp)
# exit 0: none found; 1: found (each listed); 2: could not be read. Allowed: the name of the test-build marker file (test_build.txt).
set -uo pipefail
ALLOW='^test_build$'
mode=${1:?src <folder> | apk <file>}; what=${2:?the folder or APK}
UP=${SEK_TEST_NAMES_UPSTREAM:-$(dirname "$0")/test_names_upstream.txt}
found() { grep -aoE '(^|[^A-Za-z0-9_])test_[A-Za-z0-9_]+' | sed -E 's/^[^t]*//' | grep -vE "$ALLOW" | sort | uniq -c; }
upstream() { [ "$mode" = apk ] && [ -s "$UP" ] && grep -vxF -f <(grep -v '^#' "$UP" | tr -d '\r') || cat; }   # apk only: drop the names known from upstream
# our binaries: test_ names anywhere (plain or UTF-16LE), "TEST: " only where a string begins (NUL before it, or the file's start)
binscan() { python -I -c '
import re,sys
b=open(sys.argv[1],"rb").read(); out=set()
for m in re.finditer(rb"(?<![A-Za-z0-9_])test_[A-Za-z0-9_]+",b): out.add(m.group().decode())
for m in re.finditer(rb"(?<![A-Za-z0-9_]\x00)t\x00e\x00s\x00t\x00_\x00(?:[A-Za-z0-9_]\x00)+",b): out.add(m.group().decode("utf-16le"))
for m in re.finditer(rb"(?:^|\x00)TEST: ",b): out.add("\"TEST: \" log line")
for m in re.finditer(rb"(?:^|\x00\x00)T\x00E\x00S\x00T\x00:\x00 \x00",b): out.add("\"TEST: \" log line (UTF-16)")
print(" ".join(sorted(out)))' "$1"; }
case $mode in
  bin)
    [ -s "$what" ] || { echo "no file $what"; exit 2; }
    k=$(binscan "$(cygpath -m "$what" 2>/dev/null || echo "$what")"); r=; [ -n "$k" ] && r="$(basename "$what"): $k" ;;
  src)
    [ -d "$what" ] || { echo "no folder $what"; exit 2; }
    r=$(grep -rlaE '(^|[^A-Za-z0-9_])test_[A-Za-z0-9_]+' --include='*.java' --include='*.kt' --include='*.patch' --include='*.ini' \
        --include='*.json' --include='*.txt' --include='*.xml' --exclude-dir=pending "$what" 2>/dev/null | while read -r f; do
          k=$(found < "$f"); [ -n "$k" ] && printf '%s: %s\n' "$f" "$(printf '%s' "$k" | awk '{print $2}' | tr '\n' ' ')"; done)
    ;;
  apk)
    [ -s "$what" ] || { echo "no APK $what"; exit 2; }
    t=$(mktemp -d) || exit 2; trap 'rm -rf "${t:?}"' EXIT
    unzip -qq -o "$what" 'classes*.dex' -d "$t" 2>/dev/null; ls "$t"/classes*.dex >/dev/null 2>&1 || { echo "no dex in $what"; exit 2; }
    unzip -qq -o "$what" 'assets/*.ini' 'assets/*.txt' 'assets/*.json' 'assets/*.cfg' 'assets/*.conf' 'assets/*/*.ini' 'assets/*/*.txt' \
      'assets/*/*.json' 'assets/*/*/*.ini' 'assets/*/*/*.txt' -d "$t" 2>/dev/null
    unzip -qq -o "$what" 'assets/sek/*.dll' 'assets/sek/*/*.dll' 'assets/aot/*.so' 'assets/aot/*/*.so' 'assets/aot/*/*/*.so' 'lib/*/libsek*.so' -d "$t/bin" 2>/dev/null
    rb=$(find "$t/bin" -type f 2>/dev/null | while read -r f; do k=$(binscan "$(cygpath -m "$f" 2>/dev/null || echo "$f")"); [ -n "$k" ] && printf '%s: %s\n' "${f#$t/bin/}" "$k"; done)
    nb=$(find "$t/bin" -type f 2>/dev/null | wc -l)
    r=$(for f in "$t"/classes*.dex $(find "$t/assets" -type f 2>/dev/null); do
          k=$(found < "$f" | awk '{print $2}' | upstream); [ -n "$k" ] && printf '%s: %s\n' "${f#$t/}" "$(printf '%s' "$k" | tr '\n' ' ')"; done)
    r=$(printf '%s\n%s' "$r" "$rb" | sed '/^$/d'); echo "(our binaries read: $nb)"
    ;;
  *) echo "mode: src, apk or bin"; exit 2 ;;
esac
if [ -n "$r" ]; then printf 'TEST KEYS FOUND (a release must not set them):\n%s\n' "$r"; exit 1; fi
echo "no test_ key in $mode $what"
