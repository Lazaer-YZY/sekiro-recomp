#!/usr/bin/env bash
# LLVM 23.1.3 with bb-recomp's register unit calling convention (patches/llvm/0001-bbr-unit-cc.patch: CallingConv::BBRUnit = 128, AArch64),
# for rebuild-tool patch 0011 (--reg-cc). The source is copied from the prepared rebuild tool's tree's llvm-project-23.1.3.src (read-only there) into
# ~/sekw/llvm-cc/src and patched; libraries (AArch64 + X86, Release, no assertions, RTTI off as the release) and llc go to ~/sekw/llvm-cc/build.
# ~25 min at 5 jobs the first time.
#   bash tools/wsl/sek_build_llvm_cc.sh
#   then: SEK_TREE=~/sekw/rebuild-tool-abi SEK_LLVM_CMAKE=~/sekw/llvm-cc/build/lib/cmake/llvm SEK_DEV_DIR=out/recomp-dev-cc bash tools/wsl/sek_build_recomp_dev.sh
set -euo pipefail
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
SRC0=$HOME/rebuild-work/rebuild-tool/.local-deps/llvm/src/llvm-project-23.1.3.src
X=$HOME/rebuild-work/rebuild-tool/.local-deps/llvm/x/LLVM-23.1.3-Linux-X64
W=$HOME/sekw/llvm-cc; B=$W/build
if [ ! -d "$W/src/llvm" ]; then
  mkdir -p "$W/src"
  for d in llvm cmake third-party libc; do cp -a "$SRC0/$d" "$W/src/"; done   # (LLVM 23's configure wants libc/ beside llvm/)
  (cd "$W/src" && patch -p1 < "$REPO/patches/llvm/0001-bbr-unit-cc.patch")
fi
LK=""; [ -x "$X/bin/ld.lld" ] && LK="-DLLVM_USE_LINKER=lld"
if [ ! -f "$B/build.ninja" ]; then
  cmake -G Ninja -S "$W/src/llvm" -B "$B" -DCMAKE_BUILD_TYPE=Release -DLLVM_TARGETS_TO_BUILD="AArch64;X86" \
    -DCMAKE_C_COMPILER="$X/bin/clang" -DCMAKE_CXX_COMPILER="$X/bin/clang++" $LK \
    -DLLVM_ENABLE_PROJECTS="" -DLLVM_ENABLE_RUNTIMES="" -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF \
    -DLLVM_INCLUDE_DOCS=OFF -DLLVM_BUILD_TOOLS=OFF -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF -DLLVM_ENABLE_LIBXML2=OFF \
    -DLLVM_ENABLE_ASSERTIONS=OFF -DLLVM_ENABLE_RTTI=OFF -DLLVM_ENABLE_TERMINFO=OFF -DLLVM_ENABLE_BINDINGS=OFF > "$W/configure.log" 2>&1 \
    || { tail -30 "$W/configure.log"; exit 1; }
fi
nice -n 15 ninja -C "$B" -j "${JOBS:-5}" > "$W/build.log" 2>&1 || { grep -E "error" -A5 "$W/build.log" | head -40; exit 1; }
nice -n 15 ninja -C "$B" -j "${JOBS:-5}" llc >> "$W/build.log" 2>&1 || { tail -20 "$W/build.log"; exit 1; }
ls -la "$B/bin/llc"
