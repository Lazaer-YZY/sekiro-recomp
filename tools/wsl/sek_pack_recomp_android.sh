#!/usr/bin/env bash
# What the APK carries to build libsekaot.so on the phone (our notes), and the keyed lists it ships.
#   bash tools/wsl/sek_pack_recomp_android.sh keys <unwrapped exe>   tools/aot/lists/*.tsv|*.txt -> tools/aot/lists/keyed/ (addresses -> function keys,
#        with the PC twin of the phone tool, after its discovery; the lists named in tools/aot/phone/build.txt and the others alike)
#   bash tools/wsl/sek_pack_recomp_android.sh pack                    -> out/recomp-android/ (repo, git-ignored) and ~/sekw/recomp-android/:
#        libsekrecomp.so (the stripped phone tool, jniLibs/arm64-v8a), data/{build.txt, lists/, bundle/, VERSION}, licenses/
# SAME_AS=<sha256 of an older tool, 16 digits>: writes "same-libraries-as <it>" into VERSION; only for a tool proven to make the same libraries (our notes).
# Needs tools/wsl/sek_build_recomp_android.sh both (the phone tool and its PC twin). No game bytes in the package: the lists are hashes, offsets, counts.
set -euo pipefail
R="$(cd "$(dirname "$0")/../.." && pwd)"
S=${SEK_TREE:-$HOME/sekw/rebuild-tool-abi}
D=$HOME/rebuild-work/rebuild-tool/.local-deps
x86llvm=$D/llvm/x/LLVM-23.1.3-Linux-X64
ndk=$D/android/ndk/android-ndk-r29; nbin=$ndk/toolchains/llvm/prebuilt/linux-x86_64
PC=$S/out/pc-bundled/fex/Bin/bb-recomp; [ -x "$PC" ] || PC=$S/out/pc-bundled/bb-recomp
PHONE=$S/out/android-ndk/bb-recomp
HOSTP=${HOSTP:-armv8.4+rcpc-immo}
# a candidate beside the released package: BTXT=<its build.txt> PKG=<folder name under out/ and ~/sekw/> bash ... pack  (the APK takes out/recomp-android; SEK_RECOMP_DIR picks another)
BTXT=${BTXT:-$R/tools/aot/phone/build.txt}; PKG=${PKG:-recomp-android}
log() { printf '[%s] %s\n' "$(date +%H:%M:%S)" "$*"; }
args_of_build() { sed -n 's/^arg //p' "$BTXT" | tr '\n' ' '; }
case "${1:-}" in
  keys)
    exe=${2:?unwrapped exe}
    [ -x "$PC" ] || { log "no PC twin at $PC (sek_build_recomp_android.sh pc)"; exit 1; }
    W=$HOME/sekw/rekey-work; mkdir -p "$W" "$R/tools/aot/lists/keyed"
    K=()
    for f in "$R"/tools/aot/lists/*.tsv; do K+=(--sek-keys guards "$f" "$R/tools/aot/lists/keyed/$(basename "${f%.tsv}").keyed.tsv"); done
    for f in "$R"/tools/aot/lists/order_*.txt; do K+=(--sek-keys order "$f" "$R/tools/aot/lists/keyed/$(basename "${f%.txt}").keyed.txt"); done
    for f in "$R"/tools/aot/lists/hot_*.txt; do K+=(--sek-keys lines "$f" "$R/tools/aot/lists/keyed/$(basename "${f%.txt}").keyed.txt"); done  # (0019) hot units
    for f in "$R"/tools/aot/lists/*_bodies.txt; do K+=(--sek-keys lines "$f" "$R/tools/aot/lists/keyed/$(basename "${f%.txt}").keyed.txt"); done  # (0025) short bodies
    # shellcheck disable=SC2046
    "$PC" --exe "$exe" --work "$W" --host "$HOSTP" $(args_of_build | sed "s#@imports#$W/sekiro.elf.imports#g") "${K[@]}"
    # the round trip on the same exe must give the lists back (what a key cannot name is reported as dropped above)
    for f in "$R"/tools/aot/lists/keyed/*; do
      case $f in *.tsv) k=guards ;; *.bin) continue ;; */hot_*|*_bodies.*) k=lines ;; *) k=order ;; esac   # (the profile: keyed and checked by hand)
      "$PC" --exe "$exe" --work "$W" --host "$HOSTP" --sek-resolve $k "$f" "$W/back_$(basename "$f")" | grep -E "^data|^keys" || true
    done
    ;;
  pack)
    [ -x "$PHONE" ] || { log "no phone tool at $PHONE"; exit 1; }
    O=$HOME/sekw/$PKG; rm -rf "${HOME:?}/sekw/${PKG:?}"; mkdir -p "$O/data/bundle" "$O/data/lists" "$O/licenses"
    "$x86llvm/bin/llvm-strip" -o "$O/libsekrecomp.so" "$PHONE"; chmod 755 "$O/libsekrecomp.so"
    needed=$("$x86llvm/bin/llvm-readelf" -d "$O/libsekrecomp.so" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | sort | tr '\n' ' ')
    [ "$needed" = "libc.so libdl.so libm.so " ] || { log "libsekrecomp.so needs unexpected libraries: $needed"; exit 1; }
    # the link inputs (as the upstream package-android.sh makes them; the PC twin uses the same bundle for the byte check)
    nice "$nbin/bin/clang" --target=aarch64-linux-android30 -O2 -fPIC -fvisibility=hidden -fno-stack-protector -ffp-contract=off -c "$S/helpers/bbr_x87_all.c" -o "$O/data/bundle/helpers-aarch64.o"
    nice "$nbin/bin/clang" --target=aarch64-linux-android30 -shared -nostdlib -Wl,-soname,libbbcpu.so -x c /dev/null -o "$O/data/bundle/libbbcpu-stub.so"
    cp "$nbin/sysroot/usr/lib/aarch64-linux-android/30/libm.so" "$O/data/bundle/libm.so"
    cp "$(ls "$nbin"/lib/clang/*/lib/linux/libclang_rt.builtins-aarch64-android.a | head -n 1)" "$O/data/bundle/"
    cp "$BTXT" "$O/data/build.txt"
    for f in $(sed -n 's#^\(guards\|order\|profile\|hot\|inline\|bodies\) @data/lists/##p' "$BTXT"); do cp "$R/tools/aot/lists/keyed/$f" "$O/data/lists/"; done
    cp "$S/LICENSE" "$O/licenses/GPL-3.0.txt"; cp "$S/NOTICES" "$O/licenses/NOTICES.txt"; cp "$S/ADDITIONAL_TERMS.md" "$O/licenses/"
    cp "$S/helpers/NOTICE" "$O/licenses/x87-helpers-NOTICE.txt"; cp "$D/llvm/LICENSE.TXT" "$O/licenses/LLVM-Apache-2.0-with-LLVM-exception.txt"
    cp "$HOME/rebuild-work/rebuild-tool/out/fex-src/LICENSE" "$O/licenses/FEX-MIT.txt" 2>/dev/null || true
    dh=$(cd "$O/data" && find . -type f ! -name VERSION | LC_ALL=C sort | xargs sha256sum | sha256sum | cut -c1-16)
    th=$(sha256sum "$O/libsekrecomp.so" | cut -c1-16)
    ph=$(cat "$R"/patches/rebuild-tool/*.patch "$R"/patches/llvm/*.patch | sha256sum | cut -c1-16)
    { echo "tool $("$PC" --version 2>/dev/null | awk '{print $2}') sha256 $th"
      echo "compiler $(sed -n 's/^#define BBR_COMPILER_VERSION "\(.*\)".*/\1/p' "$S/src/version.h")"
      echo "patches $ph"; echo "data $dh";
      [ -z "${SAME_AS:-}" ] || echo "same-libraries-as $SAME_AS"  # (our notes: a tool proven to make the same libraries as this older one)
      echo "target aarch64-linux-android30 (NDK r29, bionic, dynamic PIE), LLVM 23.1.3 + patches/llvm/0001"; } > "$O/data/VERSION"
    mkdir -p "$R/out/$PKG"; rm -rf "${R:?}/out/${PKG:?}/"*; cp -r "$O/." "$R/out/$PKG/"
    du -ab "$O" | sort -k2 | awk '{printf "%10d  %s\n", $1, $2}'; cat "$O/data/VERSION"
    ;;
  pcbuild)
    # The phone's command on the PC twin, with the packed data: the reference library for the byte check (-> ~/sekw/aot/phone_pc_<label>/).
    # Env: JOBS (3), LABEL (j$JOBS), HOSTP, DATA (another data folder), EXTRA (more tool flags, e.g. --only-hot).
    exe=${2:?unwrapped exe}; J=${JOBS:-3}; W=$HOME/sekw/aot/phone_pc_${LABEL:-j$J}
    mkdir -p "$W"; M=$W/mem.log; : > "$M"
    ( while sleep 10; do echo "$(date +%H:%M:%S) used $(free -m | awk 'NR==2{print $3}') MB swap $(free -m | awk '/Swap/{print $3}') MB" >> "$M"; done ) & MON=$!
    t0=$SECONDS
    /usr/bin/time -v "$PC" --exe "$exe" --data "${DATA:-$HOME/sekw/recomp-android/data}" --work "$W" --host "$HOSTP" --jobs "$J" --progress --resume --no-nice ${EXTRA:-} > "$W/build.log" 2> "$W/time.txt"; rc=$?
    kill $MON
    echo "rc $rc, $((SECONDS - t0)) s, max RSS $(sed -n 's/.*Maximum resident set size (kbytes): //p' "$W/time.txt") kB, peak used $(awk '{print $3}' "$M" | sort -n | tail -1) MB"
    grep -E "^BBR-INFO|^data |memory plan|wall time|CPU time|function hashes" "$W/build.log" | sort -u
    md5sum "$W/libsekaot.so"; ls -la "$W/libsekaot.so"; du -sh "$W"
    exit $rc ;;
  *) echo "usage: $0 keys <unwrapped exe> | pack | pcbuild <unwrapped exe>"; exit 2 ;;
esac
