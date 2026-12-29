#!/bin/bash
# DXVK built for ARM64EC from upstream source (git clone of github.com/doitsujin/dxvk, tag v<ver>, with submodules, made in WSL
# into ~/sekw/dxvk/src-<ver>: a Windows checkout has CRLF script shebangs that fail under WSL) with our llvm-mingw: the game's D3D11/DXGI calls then run as native arm64 code instead of x64 under FEX (the bundled DXVK 2.3.1
# is plain x64; ~20 % of the hottest AOT misses at the standard view were calls into it, 2026-12-12).
#   bash tools/wsl/sek_build_dxvk_ec.sh [ver]   -> ~/sekw/dxvk/ec-<ver>/{d3d11,dxgi}.dll
# Applies every committed patches/dxvk/*.patch (the shippable set). ~/sekw/dxvk/ec-<ver> is what the APK bundles by default
# (tools/android/sek_app_assets.sh): an existing one is kept unless FORCE=1 (use sek_build_dxvk_test.sh <suffix> for new builds).
# Shared WSL build lock, JOBS=2 by default.
set -euo pipefail
VER=${1:-2.7.1}
JOBS=${JOBS:-2}
W=~/sekw
mkdir -p "$W/dxvk"
[ ! -f "$W/dxvk/ec-$VER/d3d11.dll" ] || [ -n "${FORCE:-}" ] || { echo "$W/dxvk/ec-$VER exists (the APK default): FORCE=1 to rebuild it"; exit 1; }
[ -d "$W/dxvk/src-$VER/.git" ] || git -c advice.detachedHead=false -c core.autocrlf=false clone -q --depth 1 --branch "v$VER" \
  --recurse-submodules --shallow-submodules https://github.com/doitsujin/dxvk.git "$W/dxvk/src-$VER"
# our patches (patches/dxvk/*.patch), applied once to the clean clone
REPO=$(cd "$(dirname "$0")/../.." && pwd)
for p in "$REPO"/patches/dxvk/*.patch; do
  git -C "$W/dxvk/src-$VER" apply --reverse --check "$p" 2>/dev/null || git -C "$W/dxvk/src-$VER" apply "$p"
done
cat > "$W/dxvk/arm64ec.txt" <<CROSS
[binaries]
c = '$W/llvm-mingw/bin/arm64ec-w64-mingw32-clang'
cpp = '$W/llvm-mingw/bin/arm64ec-w64-mingw32-clang++'
ar = '$W/llvm-mingw/bin/arm64ec-w64-mingw32-ar'
strip = '$W/llvm-mingw/bin/arm64ec-w64-mingw32-strip'
windres = '$W/llvm-mingw/bin/arm64ec-w64-mingw32-windres'

[built-in options]
# upstream gets <algorithm> through other headers with libstdc++; llvm-mingw's libc++ does not (config.cpp, std::transform)
cpp_args = ['-include', 'algorithm']

[properties]
needs_exe_wrapper = true

[host_machine]
system = 'windows'
cpu_family = 'aarch64'
cpu = 'arm64ec'
endian = 'little'
CROSS
B=$W/dxvk/build-ec-$VER
rm -rf "$B"
cd "$W/dxvk/src-$VER"
meson setup "$B" --cross-file "$W/dxvk/arm64ec.txt" --buildtype release --prefix "$W/dxvk/ec-$VER" --bindir . --libdir . \
  -Dbuild_id=false --strip >"$B.setup.log" 2>&1 || { tail -30 "$B.setup.log"; exit 1; }
ninja -j "$JOBS" -k 0 -C "$B" install >"$B.log" 2>&1 || { grep -m20 -B2 -A6 -i "error\|failed" "$B.log"; exit 1; }
ls -l "$W/dxvk/ec-$VER"
for d in "$W/dxvk/ec-$VER"/*.dll; do
  printf '%s: machine %s, imports: ' "$(basename "$d")" "$("$W/llvm-mingw/bin/llvm-readobj" --file-headers "$d" | sed -n 's/^ *Machine: //p')"
  "$W/llvm-mingw/bin/llvm-objdump" -p "$d" | sed -n 's/^ *DLL Name: //p' | sort -u | tr '\n' ' '; echo
done
