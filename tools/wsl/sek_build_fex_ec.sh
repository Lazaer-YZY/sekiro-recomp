#!/usr/bin/env bash
# Builds FEX's ARM64EC emulator DLL (libarm64ecfex.dll, what Wine loads as the x64 emulator on arm64) from the same FEX tree
# the recompiler links (FEX 2609.1, prepared by the rebuild tool in ~/rebuild-work/rebuild-tool/out/fex-src), so the AOT units and the
# runtime agree on the IR and the guest state layout. Our copy lives in ~/sekw/fex with this repo's patches/fex/*.patch.
# Toolchain: llvm-mingw (mstorsjo release, ucrt, ubuntu-22.04 x86_64) in ~/sekw/llvm-mingw. Same flags as FEX's CI (wine_build).
#   bash tools/wsl/sek_build_fex_ec.sh   -> ~/sekw/fex/install/usr/lib/wine/aarch64-windows/libarm64ecfex.dll
set -euo pipefail
REPO=$(cd "$(dirname "$0")/../.." && pwd)
LM_VER=${LM_VER:-20261202}
W=$HOME/sekw; mkdir -p "$W/dl"
log() { printf '[%s] %s\n' "$(date +%H:%M:%S)" "$*"; }
if [ ! -x "$W/llvm-mingw/bin/arm64ec-w64-mingw32-clang" ]; then
  f=llvm-mingw-$LM_VER-ucrt-ubuntu-22.04-x86_64.tar.xz
  [ -f "$W/dl/$f" ] || { log "download $f"; curl -fsSL --retry 3 -o "$W/dl/$f.part" "https://github.com/mstorsjo/llvm-mingw/releases/download/$LM_VER/$f"; mv "$W/dl/$f.part" "$W/dl/$f"; }
  rm -rf "$W/llvm-mingw.tmp"; mkdir -p "$W/llvm-mingw.tmp"; tar -xJf "$W/dl/$f" -C "$W/llvm-mingw.tmp" --strip-components=1
  rm -rf "$W/llvm-mingw"; mv "$W/llvm-mingw.tmp" "$W/llvm-mingw"
fi
export PATH="$W/llvm-mingw/bin:$PATH"
[ -d "$W/fex/FEXCore" ] || { log "copy the FEX tree"; rsync -a "$HOME/rebuild-work/rebuild-tool/out/fex-src/" "$W/fex/"; }
cd "$W/fex"; mkdir -p .sek-patches
for p in "$REPO"/patches/fex/*.patch; do
  [ -f "$p" ] || continue; n=$(basename "$p"); [ -f ".sek-patches/$n" ] && continue
  if patch -p1 --dry-run -s < "$p" >/dev/null 2>&1; then patch -p1 -s < "$p"; log "applied $n"; else log "$n does not apply"; exit 1; fi
  touch ".sek-patches/$n"
done
if [ ! -f build_arm64ec/build.ninja ]; then
  log "configure arm64ec"
  cmake -S . -B build_arm64ec -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=Data/CMake/toolchain_mingw.cmake \
    -DMINGW_TRIPLE=arm64ec-w64-mingw32 -DCMAKE_INSTALL_LIBDIR=/usr/lib/wine/aarch64-windows -G Ninja \
    -DENABLE_LTO=False -DENABLE_ASSERTIONS=False -DENABLE_JEMALLOC_GLIBC_ALLOC=False \
    -DBUILD_TESTING=False -DCMAKE_INSTALL_PREFIX=/usr -DTUNE_ARCH=generic -DTUNE_CPU=none -DRANGES_NATIVE=OFF > "$W/fex_configure.log" 2>&1 \
    || { tail -30 "$W/fex_configure.log"; exit 1; }
fi
log "build"
nice -n 10 cmake --build build_arm64ec -j "${JOBS:-6}" > "$W/fex_build.log" 2>&1 || { grep -m5 -B2 -A8 'error' "$W/fex_build.log" | head -60; exit 1; }
DESTDIR="$W/fex/install" cmake --build build_arm64ec -t install > /dev/null
ls -la "$W/fex/install/usr/lib/wine/aarch64-windows/"
# The emulator DLL loads before kernel32: it may import ntdll only (FEX's own WinAPI layer covers the rest). A kernel32-side
# import (GetModuleFileNameA, GetTickCount64 on 2026-12-12) stops every x64 process from starting.
imports=$("$W/llvm-mingw/bin/llvm-objdump" -p "$W/fex/install/usr/lib/wine/aarch64-windows/libarm64ecfex.dll" | sed -n 's/^ *DLL Name: //p' | sort -u | tr '\n' ' ')
[ "$imports" = "ntdll.dll " ] || { echo "libarm64ecfex.dll imports more than ntdll.dll: $imports" >&2; exit 1; }
