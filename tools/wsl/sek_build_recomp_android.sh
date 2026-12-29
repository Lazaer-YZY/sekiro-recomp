#!/usr/bin/env bash
# The on-phone recompiler (our notes): the lowering tree (~/sekw/rebuild-tool-abi, patches/rebuild-tool/* applied)
# built as an Android arm64 command-line program, as the upstream tool's phone build (its arm64/build.sh android: NDK r29, bionic,
# dynamic PIE needing only libc/libm/libdl, libc++ static, LLVM + LLD 23.1.3 in the process, mimalloc), but with OUR patched LLVM
# (patches/llvm/0001: CallingConv::BBRUnit, needed by --reg-dispatch). Then the PC twin: the same sources as an x86-64 bundled
# program linking the same patched LLVM and an in-process LLD 23.1.3, so a library built on the PC is byte-identical to the phone's.
#   bash tools/wsl/sek_build_recomp_android.sh [android|pc|both]   (default both)
# Outputs: ~/sekw/rebuild-tool-abi/out/android-ndk/bb-recomp (phone), ~/sekw/rebuild-tool-abi/out/pc-bundled/bb-recomp (PC twin).
# Package (what the APK carries): tools/wsl/sek_pack_recomp_android.sh.
# Dependencies, read-only from the prepared rebuild tool's tree (never written): the x86-64 LLVM 23.1.3 release (tblgen, llvm-strip), the NDK r29, the static
# zlib/zstd prefixes, mimalloc 3.6.0, the prepared FEX source. Ours: ~/sekw/xdeps (a deps root whose llvm/build-android is our patched
# Android LLVM; the rest are links to the prepared rebuild tool's deps), ~/sekw/llvm-cc/src (patched sources; lld/ and libunwind/include copied in once),
# ~/sekw/llvm-cc/build (the patched x86 LLVM; LLD added for the PC twin). First run: the Android LLVM + LLD takes ~40-60 min at 6 jobs.
# Env: JOBS (6).
set -euo pipefail
what=${1:-both}
JOBS=${JOBS:-6}
D=$HOME/rebuild-work/rebuild-tool; DD=$D/.local-deps
S=${SEK_TREE:-$HOME/sekw/rebuild-tool-abi}
W=$HOME/sekw/llvm-cc
X=$HOME/sekw/xdeps
x86llvm=$DD/llvm/x/LLVM-23.1.3-Linux-X64
log() { printf '[%s] %s\n' "$(date +%H:%M:%S)" "$*"; }
[ -d "$S/.sek-patches" ] || { log "no patched tree at $S (tools/wsl/sek_build_recomp.sh with SEK_TREE)"; exit 1; }
[ -d "$W/src/llvm" ] || { log "no patched LLVM sources at $W/src (tools/wsl/sek_build_llvm_cc.sh)"; exit 1; }
# the patched source tree gets LLD (and libunwind's headers, which LLD's CMake names) from the prepared rebuild tool's copy of the 23.1.3 sources
SRC0=$DD/llvm/src/llvm-project-23.1.3.src
[ -d "$W/src/lld" ] || cp -a "$SRC0/lld" "$W/src/"
[ -d "$W/src/libunwind/include" ] || { mkdir -p "$W/src/libunwind"; cp -a "$SRC0/libunwind/include" "$W/src/libunwind/"; }
# our deps root: links to the prepared rebuild tool's deps, our own llvm/build-android (arm64/build.sh builds it there) and patched sources
mkdir -p "$X/llvm/src" "$X/llvm/build-android"
ln -sfn "$DD/llvm/x" "$X/llvm/x"; ln -sfn "$DD/llvm/dl" "$X/llvm/dl"; ln -sfn "$DD/llvm/LICENSE.TXT" "$X/llvm/LICENSE.TXT"
ln -sfn "$W/src" "$X/llvm/src/llvm-project-23.1.3.src"
for d in android deps mimalloc; do ln -sfn "$DD/$d" "$X/$d"; done
[ -f "$DD/deps/prefix-android/lib/libz.a" ] && [ -f "$DD/deps/prefix-android/lib/libzstd.a" ] || { log "the rebuild tool's deps have no Android zlib/zstd prefix: build them in a prefix of our own first"; exit 1; }

if [ "$what" = android ] || [ "$what" = both ]; then
  # (0026) the phone gets --data, so the compiled-in default helpers folder is only text: always this one, wherever the tool
  # is built. Another text can move other parts of the file, because LLD sorts merged texts into 32 groups by their hash.
  export BB_RECOMP_HELPERS_TEXT=${BB_RECOMP_HELPERS_TEXT-/home/xuser/repo/rebuild-tool-aot/helpers}
  log "android: LLVM + LLD 23.1.3 (patched) for arm64, then bb-recomp (arm64/build.sh android, -j $JOBS)"
  (cd "$S" && BB_X86_DEPS="$X" BB_FEX_TREE="$D/out/fex-src" BB_JOBS="$JOBS" BB_RECOMP_VERSION="${BB_RECOMP_VERSION:-1.3.0-sek}" \
     nice -n 10 bash arm64/build.sh android) > "$HOME/sekw/android-build.log" 2>&1 || { tail -40 "$HOME/sekw/android-build.log"; exit 1; }
  ls -la "$S/out/android-ndk/bb-recomp"
fi

if [ "$what" = pc ] || [ "$what" = both ]; then
  # LLD 23.1.3 in the patched x86 LLVM build (only lldELF + lldCommon), then the bundled x86-64 bb-recomp linking them
  # (a standalone LLD build against the patched LLVM build: that build's precompiled headers predate the patch, so LLD cannot be added to it in place;
  # its libraries are linked into $B/lib, where bbrecomp.cmake looks for them)
  B=$W/build; BL=$W/build-lld
  # LLVM_FORCE_VC_*: the revision the phone's LLD names (arm64/build.sh android), so both write the same .comment ("Linker: LLD 23.1.3 (<repo> <rev>)");
  # without it the PC twin's libraries differed from the phone's in .comment alone (S10 run, 2026-12-13)
  vc="-DLLVM_FORCE_VC_REPOSITORY=https://github.com/llvm/llvm-project -DLLVM_FORCE_VC_REVISION=${BB_LLVM_REVISION:-0d261d1ca552c95a8f007e061c787ac7132fbcbc}"
  # (LLD's version text takes LLVM_REPOSITORY / LLVM_REVISION from llvm/Support/VCSRevision.h, which the x86 LLVM build leaves empty:
  # a shadow copy with the revision, first on LLD's include path)
  mkdir -p "$W/lld-vcs/llvm/Support"
  printf '#undef LLVM_REVISION\n#undef LLVM_REPOSITORY\n#define LLVM_REVISION R"(%s)"\n#define LLVM_REPOSITORY R"(https://github.com/llvm/llvm-project)"\n' \
    "${BB_LLVM_REVISION:-0d261d1ca552c95a8f007e061c787ac7132fbcbc}" > "$W/lld-vcs/llvm/Support/VCSRevision.h"
  vc="$vc -DCMAKE_CXX_FLAGS=-iquote$W/lld-vcs"  # (-iquote: searched before every -I for #include "...")
  if [ ! -f "$BL/lib/liblldELF.a" ] || [ "$(cat "$BL/.sek-vc" 2>/dev/null)" != "$vc" ]; then
    log "pc: LLD 23.1.3 (standalone, against the patched x86 LLVM build)"
    # shellcheck disable=SC2086
    cmake -S "$W/src/lld" -B "$BL" -G Ninja -DCMAKE_BUILD_TYPE=Release -DLLVM_DIR="$B/lib/cmake/llvm" -DLLVM_INCLUDE_TESTS=OFF -DLLD_BUILD_TOOLS=OFF $vc \
      -DCMAKE_C_COMPILER="$x86llvm/bin/clang" -DCMAKE_CXX_COMPILER="$x86llvm/bin/clang++" -DLLVM_TABLEGEN_EXE="$x86llvm/bin/llvm-tblgen" \
      > "$W/configure-lld.log" 2>&1 || { tail -30 "$W/configure-lld.log"; exit 1; }
    nice -n 10 ninja -C "$BL" -j "$JOBS" lldELF lldCommon > "$W/build-lld.log" 2>&1 || { tail -30 "$W/build-lld.log"; exit 1; }
    echo "$vc" > "$BL/.sek-vc"
  fi
  ln -sfn "$BL/lib/liblldELF.a" "$B/lib/liblldELF.a"; ln -sfn "$BL/lib/liblldCommon.a" "$B/lib/liblldCommon.a"
  O=$S/out/pc-bundled
  if [ ! -f "$O/build.ninja" ]; then
    log "pc: configure the bundled x86-64 bb-recomp"
    cmake -S "$S" -B "$O" -G Ninja -DBB_RECOMP_BUNDLED=ON -DBB_RECOMP_PLAYER=OFF -DFEX_SOURCE_DIR="$D/out/fex-src" \
      -DBB_RECOMP_LLVM_DIR="$B/lib/cmake/llvm" -DBB_RECOMP_CC="$x86llvm/bin/clang" -DBB_RECOMP_CXX="$x86llvm/bin/clang++" \
      -DCMAKE_C_COMPILER="$x86llvm/bin/clang" -DCMAKE_CXX_COMPILER="$x86llvm/bin/clang++" \
      "-DBB_RECOMP_LLD_INCLUDE=$W/src/lld/include;$BL/include" -DBB_RECOMP_DEPS_PREFIX="$DD/deps/prefix-jammy" \
      -DBB_RECOMP_VERSION="${BB_RECOMP_VERSION:-1.3.0-sek}" -DBB_RECOMP_NASM="$(command -v nasm)" -DBB_RECOMP_JOBS="$JOBS" > "$HOME/sekw/pc-bundled-configure.log" 2>&1 \
      || { tail -30 "$HOME/sekw/pc-bundled-configure.log"; exit 1; }
  fi
  log "pc: build"
  nice -n 10 cmake --build "$O" -j "$JOBS" > "$HOME/sekw/pc-bundled-build.log" 2>&1 || { grep -E 'error' "$HOME/sekw/pc-bundled-build.log" | head -20; tail -20 "$HOME/sekw/pc-bundled-build.log"; exit 1; }
  find "$O" -maxdepth 3 -name bb-recomp -type f -perm -u+x -printf '%p %s\n'
fi
log "done"
