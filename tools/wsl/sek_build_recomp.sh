#!/usr/bin/env bash
# Builds the Sekiro copy of the recompiler (~/sekw/rebuild-tool: the prepared rebuild tool, copied once, plus this
# repo's patches/rebuild-tool/*.patch) into ~/sekw/rebuild-tool/out/recomp-linux/bb-recomp. Reuses its prebuilt
# dependencies (LLVM 23.1.3, sysroot, zlib/zstd/SDL3, imgui; symlinked .local-deps) and its prepared FEX source, read-only.
# Env: JOBS (default 6).
set -euo pipefail
REPO=$(cd "$(dirname "$0")/../.." && pwd)
# SEK_TREE=<dir>: another tree (e.g. a fresh one to check that the series applies and builds from scratch); default ~/sekw/rebuild-tool.
D=$HOME/rebuild-work/rebuild-tool; S=${SEK_TREE:-$HOME/sekw/rebuild-tool}; JOBS=${JOBS:-6}
log() { printf '[%s] %s\n' "$(date +%H:%M:%S)" "$*"; }
[ -d "$S/src" ] || rsync -a --exclude out --exclude .local-deps --exclude third_party "$D/" "$S/"
cd "$S"; ln -sfn "$D/.local-deps" .local-deps
# patches: applied once each (a stamp per patch)
mkdir -p .sek-patches
for p in "$REPO"/patches/rebuild-tool/*.patch; do
  n=$(basename "$p"); [ -f ".sek-patches/$n" ] && continue
  if patch -p1 --dry-run -s < "$p" >/dev/null 2>&1; then patch -p1 -s < "$p"; log "applied $n"; elif patch -p1 -R --dry-run -s < "$p" >/dev/null 2>&1; then log "$n already in the tree"; else log "$n does not apply"; exit 1; fi
  touch ".sek-patches/$n"
done
deps=$S/.local-deps; llvm=$deps/llvm/x/LLVM-23.1.3-Linux-X64
if [ ! -f out/recomp-linux/build.ninja ]; then
  log "configure"
  cmake -S . -B out/recomp-linux -G Ninja -DBB_RECOMP_BUNDLED=ON -DFEX_SOURCE_DIR="$D/out/fex-src" \
    -DBB_RECOMP_TOOLCHAIN_FILE="$S/linux-jammy-toolchain.cmake" -DBB_SYSROOT="$deps/sysroot-jammy" -DBB_LLVM_ROOT="$llvm" \
    -DBB_RECOMP_LLVM_DIR="$llvm/lib/cmake/llvm" -DBB_RECOMP_DEPS_PREFIX="$deps/deps/prefix-jammy" \
    -DBB_RECOMP_SDL_PREFIX="$deps/sdl/prefix-linux" -DBB_RECOMP_IMGUI_DIR="$(ls -d "$deps"/imgui/imgui-* | head -1)" \
    -DBB_RECOMP_JOBS="$JOBS" -DBB_RECOMP_NASM="$(command -v nasm)" > "$HOME/sekw/configure.log" 2>&1 || { tail -30 "$HOME/sekw/configure.log"; exit 1; }
fi
log "build (-j $JOBS)"
nice -n 10 cmake --build out/recomp-linux -j "$JOBS" > "$HOME/sekw/build.log" 2>&1 || { tail -40 "$HOME/sekw/build.log"; exit 1; }
ls -la out/recomp-linux/bb-recomp
