#!/usr/bin/env bash
# Stages the port's own pieces into the app tree's assets/sek/ (called by sek_app_build.sh before Gradle). All are our builds
# from our sources; nothing derived from the game (no AOT library: the player provides it, our notes §6).
#   SEK_FEX_DLL   our FEX ARM64EC DLL            (default out/wine_push/libarm64ecfex_status2.dll = ba65dca0: per-function hash
#                 check, SEK_AOT_STATUS, inlined libraries; booted on the Thor 2026-12-14)
#   SEK_DXVK_BUILD  which of WSL ~/sekw/dxvk/<build>/ (default ec-2.7.1-ship2, an older release build;
#                 the check below takes only the DXVK of the current release: all of patches/dxvk, d3d11 df19fb7c).
#                 SEK_DXVK_DIR=<folder> takes the DLLs from a Windows folder instead. Any other DXVK stops the build unless
#                 SEK_DXVK_NOT_RELEASE=1 (a test APK; never a release): since 2026-12-22, after a test APK shipped ec-2.7.1-dl.
#   SEK_STUB_DLL  the offline Steam stub         (default out/steamstub/steam_api64.dll, tools/steamstub/build.sh)
#   SEK_RECOMP_DIR  the on-phone recompiler package (default out/recomp-android: libsekrecomp.so, data/, licenses/; no game
#                 bytes): the tool into jniLibs/arm64-v8a, data/ and licenses/ into assets/aot/. Absent = the APK cannot build on the phone.
#   SEK_GEN8_DRIVER  the Adreno 8xx Turnip (default downloads/turnip-gen8/Turnip_Gen8_V39_Patched.zip, StevenMXZ release
#                 v39, sha256 bd457b30...: the driver another port bundles for 8xx after it held 7/7 on a test phone; Mesa,
#                 MIT licence) into assets/sek/drivers/turnip-gen8-v39p/; SekSetup installs it as an adrenotools driver on 8xx.
# Writes assets/sek/manifest.txt ("sha256 path" per file; SekSetup.installPieces checks every copy against it) and
# assets/sek/patterns.txt (tools/steamstub/patterns.txt, the AOB patterns the stub uses, for the exe analysis).
#   SEK_APP_WORK=<work copy> bash tools/android/sek_app_assets.sh
set -euo pipefail
export MSYS_NO_PATHCONV=1
cd "$(dirname "$0")/../.."
W=${SEK_APP_WORK:-out/app/ludashi}
A=$W/app/src/main/assets/sek
FEX=${SEK_FEX_DLL:-out/wine_push/libarm64ecfex_status2.dll}
STUB=${SEK_STUB_DLL:-out/steamstub/steam_api64.dll}
DXVK_NAMES="d3d11 dxgi d3d10core d3d9 d3d8"
rm -rf "$A"; mkdir -p "$A/dxvk" "$A/stub"
[ -f "$FEX" ] || { echo "FEX DLL $FEX missing (tools/wsl/sek_build_fex_ec.sh)" >&2; exit 1; }
[ -f "$STUB" ] || { echo "stub $STUB missing (tools/steamstub/build.sh)" >&2; exit 1; }
cp "$FEX" "$A/libarm64ecfex.dll"
cp "$STUB" "$A/stub/steam_api64.dll"
# our reading library for direct_read (app patch 0075: the check runs only when C:\sek\sek_rd_ec.dll is there; installPieces copies
# every DLL of assets/sek there and lists it in manifest.txt): SEK_RD_DLL=<sek_rd_ec.dll>; none by default
if [ -n "${SEK_RD_DLL:-}" ]; then [ -f "$SEK_RD_DLL" ] || { echo "SEK_RD_DLL $SEK_RD_DLL missing" >&2; exit 1; }; cp "$SEK_RD_DLL" "$A/sek_rd_ec.dll"; echo "sek_rd_ec.dll: $(sha256sum < "$A/sek_rd_ec.dll" | cut -c1-8)"; fi
# our title_drop library (patch 0075 since 12-26: title_drop needs C:\sek\sek_drop_ec.dll): SEK_DROP_DLL=<sek_drop_ec.dll>; none by default
if [ -n "${SEK_DROP_DLL:-}" ]; then [ -f "$SEK_DROP_DLL" ] || { echo "SEK_DROP_DLL $SEK_DROP_DLL missing" >&2; exit 1; }; cp "$SEK_DROP_DLL" "$A/sek_drop_ec.dll"; echo "sek_drop_ec.dll: $(sha256sum < "$A/sek_drop_ec.dll" | cut -c1-8)"; fi
if [ -n "${SEK_DXVK_DIR:-}" ]; then
  for d in $DXVK_NAMES; do cp "$SEK_DXVK_DIR/$d.dll" "$A/dxvk/"; done
else
  WA=$(cd "$A/dxvk" && pwd -W | sed 's|^\([A-Za-z]\):|/mnt/\L\1|')
  for d in $DXVK_NAMES; do wsl -d Ubuntu-24.04 -- cp "/home/${WSL_USER:?set WSL_USER to your WSL user name}/sekw/dxvk/${SEK_DXVK_BUILD:-ec-2.7.1-ship2}/$d.dll" "$WA/"; done
fi
RELEASE_D3D11=fd222676577cdabd2f38dc893ba20854a4005de8dea703d04250ec2829c76fdf   # ship8 d3d11.dll (out/release/v0.4.0_cand/dxvk_ship8: ship7 + 0065, its upload limits set in the right order: loads 9 s again in place of 16; 0.4.0, 2027-01-02). Before: ship7 d3d11.dll (out/lowram/dxvk_ship7: ship6 + DXVK 0063 and 0064, for phones with little memory; off elsewhere; 0.3.6, 2027-01-01). Before: ship6 df19fb7c (0.2.4 to 0.3.5; out/geo/dxvk_ship6: ship5 + DXVK 0060, the cheaper buffer maps; release DXVK of 0.2.4). Before: ship5 1948ae99 (0.2.3), ec-2.7.1-ship2 74424c1d (0.2.1), g4i 4838fc57 (0.1.5, 0.2.0)
if [ "$(sha256sum < "$A/dxvk/d3d11.dll" | cut -c1-64)" != "$RELEASE_D3D11" ]; then
  if [ "${SEK_DXVK_NOT_RELEASE:-0}" = 1 ]; then echo "DXVK: NOT the release build (SEK_DXVK_NOT_RELEASE=1): a test APK only" >&2
  else echo "DXVK: the bundled d3d11.dll is not the release build ship8 (fd222676); set SEK_DXVK_NOT_RELEASE=1 for a test APK" >&2; exit 1; fi
fi
# What the bundled DXVK can do, read from its d3d11.dll (the DXVK_SEK_* switches compiled in), for status.json (the Menu falls back
# when ui_assist=0): assets/sek/dxvk_build.txt.
sw=$( { grep -a -o 'DXVK_SEK_[A-Z_]*' "$A/dxvk/d3d11.dll" || true; } | sort -u | tr '\n' ' ' | sed 's/ $//')
# Never bundle a diagnostic DXVK: pending 0006, the frame census, is recognised by DXVK_SEK_GEOM_FILE.
case " $sw " in *" DXVK_SEK_GEOM_FILE "*) echo "this DXVK has the frame census (DXVK patch 0006, a diagnostic): not for an APK; use a 0001+0002(+0004) build" >&2; exit 1 ;; esac
if [ -n "${SEK_DXVK_DIR:-}" ]; then dn=$(basename "$SEK_DXVK_DIR"); else dn=${SEK_DXVK_BUILD:-ec-2.7.1-ship2}; fi
{ echo "name=$dn"; echo "switches=$sw"
  case " $sw " in *" DXVK_SEK_UI_ASSIST "*) echo ui_assist=1 ;; *) echo ui_assist=0 ;; esac; } > "$A/dxvk_build.txt"
cat "$A/dxvk_build.txt"
# The recorded pipeline list (shader hashes and render states only), when this DXVK can use it. The tool refuses anything else.
PL=${SEK_PIPE_LIST:-tools/android/pipelist/pipes.skp}
case " $sw " in
  *" DXVK_SEK_PIPE_GUARD "*) if [ -f "$PL" ]; then python -I tools/analysis/sek_pipe_list.py check "$PL"; cp "$PL" "$A/pipes.skp"; else echo "pipeline list: none"; fi ;;
  *) echo "pipeline list: left out, this DXVK lacks patch 0040" ;;
esac
# The shader list for Low (our rule; app patch 0087 takes it when shadows are off): SEK_PIPE_LIST_LOW=<file>; none by default
if [ -n "${SEK_PIPE_LIST_LOW:-}" ]; then
  [ -f "$A/pipes.skp" ] || { echo "SEK_PIPE_LIST_LOW without the main list (this DXVK lacks patch 0040, or no SEK_PIPE_LIST)" >&2; exit 1; }
  [ -f "$SEK_PIPE_LIST_LOW" ] || { echo "SEK_PIPE_LIST_LOW $SEK_PIPE_LIST_LOW missing" >&2; exit 1; }
  python -I tools/analysis/sek_pipe_list.py check "$SEK_PIPE_LIST_LOW"; cp "$SEK_PIPE_LIST_LOW" "$A/pipes_low.skp"; echo "pipeline list for Low: $(sha256sum < "$A/pipes_low.skp" | cut -c1-8)"
fi
# Defaults chosen at build time (app patch 0087, assets/sek/defaults.txt): SEK_DEFAULTS="ntspin=1 mt_uiwait=1 pipes_low=adreno6|all maps_adreno6=0" (test6
# 2026-12-27); none by default, and then no file (the app as before). Only these keys and values are taken.
if [ -n "${SEK_DEFAULTS:-}" ]; then
  : > "$A/defaults.txt"
  for kv in $SEK_DEFAULTS; do
    case "$kv" in ntspin=1|mt_uiwait=1|pipes_low=adreno6|pipes_low=all|maps_adreno6=0) echo "$kv" >> "$A/defaults.txt" ;; *) echo "SEK_DEFAULTS: $kv is not a known default" >&2; exit 1 ;; esac
  done
  case " $SEK_DEFAULTS " in *" pipes_low="*) [ -f "$A/pipes_low.skp" ] || { echo "SEK_DEFAULTS names pipes_low but no SEK_PIPE_LIST_LOW" >&2; exit 1; } ;; esac
  echo "build defaults: $(tr '\n' ' ' < "$A/defaults.txt")"
fi
# "About and licences" (com.sekirorecomp.menu.AboutPage, 0.3.0): its texts as assets/licenses; none for a tree without that page.
LA=$W/app/src/main/assets/licenses; rm -rf "$LA"
if [ -f "$W/app/src/main/java/com/sekirorecomp/menu/AboutPage.java" ]; then
  LT=${SEK_LICENCE_TEXTS:-docs/public/app_licences}; mkdir -p "$LA"
  for f in about.txt notices.txt GPL-3.0.txt LGPL-2.1.txt Apache-2.0.txt; do [ -s "$LT/$f" ] || { echo "licence text $LT/$f missing" >&2; exit 1; }; cp "$LT/$f" "$LA/"; done
  [ -s "$W/THIRD_PARTY_NOTICES.txt" ] || { echo "$W/THIRD_PARTY_NOTICES.txt missing" >&2; exit 1; }; cp "$W/THIRD_PARTY_NOTICES.txt" "$LA/winlator-ludashi.txt"
  sed -i "s/@VERSION@/${SEK_VERSION:-test build}/g" "$LA/about.txt"; ! grep -q "@VERSION@" "$LA"/*.txt || { echo "a licence text still has @VERSION@" >&2; exit 1; }
  echo "licence texts: $(ls "$LA" | wc -l) files"
fi
R=${SEK_RECOMP_DIR:-out/recomp-android}; AA=$W/app/src/main/assets/aot; JL=$W/app/src/main/jniLibs/arm64-v8a
rm -rf "$AA"; rm -f "$JL/libsekrecomp.so"
if [ -f "$R/libsekrecomp.so" ] && [ -f "$R/data/VERSION" ]; then
  mkdir -p "$AA" "$JL"; cp -r "$R/data" "$AA/"; [ -d "$R/licenses" ] && cp -r "$R/licenses" "$AA/"
  cp "$R/libsekrecomp.so" "$JL/"
  echo "recompiler: $(head -1 "$R/data/VERSION") ($(du -k "$R/libsekrecomp.so" | cut -f1) KB)"
else
  echo "recompiler: none ($R): the APK runs the JIT unless a PC-built library is next to the exe"
fi
G8=${SEK_GEN8_DRIVER:-downloads/turnip-gen8/Turnip_Gen8_V39_Patched.zip}
[ "$(sha256sum "$G8" | cut -c1-16)" = bd457b30f195cf93 ] || { echo "Gen8 driver $G8 missing or not the pinned build (bd457b30...)" >&2; exit 1; }
mkdir -p "$A/drivers/turnip-gen8-v39p"; unzip -q -o "$G8" meta.json libvulkan_freedreno.so -d "$A/drivers/turnip-gen8-v39p"
printf 'Turnip Gen8 V39-Patched (StevenMXZ, release v39), a build of Mesa Turnip, the Vulkan driver for Adreno GPUs.\nMesa is under the MIT licence (https://docs.mesa3d.org/license.html). Used unmodified, for Adreno 8xx.\n' > "$A/drivers/turnip-gen8-v39p/NOTICE.txt"
echo "8xx driver: turnip-gen8-v39p ($(du -k "$A/drivers/turnip-gen8-v39p/libvulkan_freedreno.so" | cut -f1) KB)"
cp tools/steamstub/patterns.txt "$A/patterns.txt"   # the single pattern catalogue (the stub's table is generated from it)
# our engine levers (same format; features = their [engine] ini keys): one catalogue in the app, found|missing per feature
[ -f tools/steamstub/patterns_engine.txt ] && { printf '\n' >> "$A/patterns.txt"; cat tools/steamstub/patterns_engine.txt >> "$A/patterns.txt"; echo "+ patterns_engine.txt"; }
echo "$(grep -c '^[a-z]' "$A/patterns.txt") patterns"
( cd "$A" && find . -name '*.dll' -o -name pipes.skp -o -name pipes_low.skp | sed 's|^\./||' | sort | while read -r f; do echo "$(sha256sum "$f" | cut -d' ' -f1) $f"; done ) > "$A/manifest.txt"
sed 's/^\(........\)[0-9a-f]* /\1 /' "$A/manifest.txt"
