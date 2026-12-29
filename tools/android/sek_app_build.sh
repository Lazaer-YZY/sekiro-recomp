#!/usr/bin/env bash
# Builds the port's app base: Winlator-Ludashi (GPL-3) at a pinned upstream commit plus patches/ludashi/*.patch, in the work copy
# out/app/ludashi (2026-12-12). The upstream checkout lives in downloads/winlator-ludashi/src (cloned once).
#   bash tools/android/sek_app_build.sh            -> out/app/ludashi/app/build/outputs/apk/debug/*.apk
#   SEK_APP_WORK=out/app/second bash tools/android/sek_app_build.sh   another work copy (each user of the tree has their
#        own, since every build resets its work copy to upstream + patches). Our pieces go into assets/sek/ (sek_app_assets.sh).
#   SEK_EXTRA_PATCHES="a.patch b.patch"   applied after patches/ludashi/*.patch (uncommitted test patches, e.g. our hooks)
#   SEK_APP_MENU=0                        leaves out our Menu sources (patches/ludashi/menu/java; copied by default: patch 0006 calls them)
#   SEK_APP_CONTROLS=0|1                  our Controls sources (patches/ludashi/controls/java; default: copied once 0009 exists)
#   SEK_PATCH_REV=<git rev>               takes patches/ludashi (the patches, the Menu's and Controls' sources) from that commit
#                                         instead of the working tree (a release: no uncommitted edits)
#   SEK_VERSION=<name>                    a release: versionName <name>, assets/sek/release.txt (the launcher's release behaviour:
#                                         the stub's log off); GRADLE_TASK=assembleRelease needs LUDASHI_KEYSTORE_PATH/_STORE_PASSWORD
#   SEK_SECOND_HIDE=0                     the Menu leaves out "Hide HUD on main screen" (assets/sek/no_second_hide): a build whose
#                                         stub cannot hide (0.2.1 without our 8069681 stub, 2026-12-22)
#   SEK_TEST_BUILD=1                      with SEK_VERSION: a named test build, no release.txt (stub log not forced off), test_build.txt
#   SEK_VERSION_CODE=<n>                  versionCode (raise it per release: 0.1.2 = 102, ...; 0.1.1 shipped with upstream's 67)
# One Gradle build at a time on this PC (memory): out/app/.gradle.lock (a folder; owner + deadline inside). A build waits for
# it up to SEK_BUILD_WAIT_MIN (default 30) minutes, then exits 3. A lock past its deadline (a build is cut off at 25 min) is stale
# and taken over, with a note.
# Gradle's preBuild fetches Proton 11.0-7 ARM64EC, the component tools and a Freedreno zip, each pinned by SHA-256 in upstream's
# build.gradle. The imagefs is fetched from a branch head without a hash: we pin it here (IMAGEFS_SHA256) and stop if it differs.
# Toolchain: C:\dev\jdk17, the shared SDK (AGP adds NDK 29.0.14206865), glslc from that NDK on PATH (upstream only looks in the
# NDK's linux-x86_64 folder).
set -euo pipefail
export MSYS_NO_PATHCONV=1
cd "$(dirname "$0")/../.."
UPSTREAM=https://github.com/StevenMXZ/Winlator-Ludashi.git
COMMIT=3c19563f7c2ed1674d1008f41f9ce7f754fc75be
IMAGEFS_SHA256=7838756e6a05c91afff68f4bf12aa2780f815877753f8dd354e203e99b9caf8a
SRC=downloads/winlator-ludashi/src; W=${SEK_APP_WORK:-out/app/ludashi}
EXTRA=${SEK_EXTRA_PATCHES:-}
PD=patches/ludashi
if [ -n "${SEK_PATCH_REV:-}" ]; then
  PX=out/app/patches_rev; rm -rf "$PX"; mkdir -p "$PX"
  git archive "$SEK_PATCH_REV" patches/ludashi | tar -x -C "$PX"; PD=$PX/patches/ludashi
  echo "patches from $(git rev-parse --short "$SEK_PATCH_REV")"
fi
for p in $EXTRA; do [ -f "$p" ] || { echo "SEK_EXTRA_PATCHES: $p not found" >&2; exit 2; }; done
LOCK=out/app/.gradle.lock; mkdir -p out/app
lock_take() {
  local t0 now dl
  t0=$(date +%s)
  while ! mkdir "$LOCK" 2>/dev/null; do
    now=$(date +%s); dl=$(sed -n 's/^deadline_epoch=//p' "$LOCK/info" 2>/dev/null)
    if [ -n "$dl" ] && [ "$now" -gt "$dl" ]; then
      echo "build lock past its deadline ($(cat "$LOCK/info" 2>/dev/null | tr '\n' ' ')): taken over" >&2
      rm -rf "$LOCK"; continue
    fi
    [ $((now - t0)) -ge $(( ${SEK_BUILD_WAIT_MIN:-30} * 60 )) ] && { echo "build lock held: $(cat "$LOCK/info" 2>/dev/null | tr '\n' ' ')" >&2; exit 3; }
    sleep 10
  done
  printf 'work=%s\npid=%s\nstart=%s\ndeadline_epoch=%s\n' "$W" "$$" "$(date '+%F %T')" $(( $(date +%s) + 1800 )) > "$LOCK/info"
  trap 'rm -rf "$LOCK"' EXIT
}
lock_take
[ -d "$SRC/.git" ] || git clone -q "$UPSTREAM" "$SRC"
git -C "$SRC" cat-file -e "$COMMIT^{commit}" 2>/dev/null || git -C "$SRC" fetch -q origin "$COMMIT"
# core.autocrlf=true in the work copy, whatever this PC's Git is set to: some upstream files have Windows line ends, and 27 of the 51 patches
# apply only with it (checked 2026-12-28 with a global "false": 27 fail without this line, none with it, and the sources come out the same).
[ -d "$W/.git" ] || { mkdir -p "$(dirname "$W")"; git clone -q --shared --no-checkout -c core.autocrlf=true "$SRC" "$W"; }
git -C "$W" config core.autocrlf true
git -C "$W" checkout -q --force "$COMMIT"
git -C "$W" checkout -q -- .   # tracked files back to upstream; untracked downloads and build outputs stay
git -C "$W" submodule -q update --init --recursive   # adrenotools (+ linkernsbypass), pinned by the superproject
git -C "$W" submodule -q foreach --recursive git checkout -q -- .
# Files our patches create are untracked, so the checkout above keeps them: remove them before re-applying.
# A patch taken out since the last build leaves its files behind (2026-12-25: 0072's SekWake.java and cpp/sekwake stayed in a
# work copy): every build lists the files its patches created in $W/.sek_created, and the next build removes those too, by exact name.
[ -f "$W/.sek_created" ] && while read -r f; do case $f in ""|/*|*..*) continue ;; esac; rm -f "$W/$f"; done < "$W/.sek_created"
for p in $PD/*.patch $EXTRA; do { grep -A1 '^--- /dev/null' "$p" || true; } | sed -n 's|^+++ b/||p' | while read -r f; do rm -f "$W/$f"; done; done
for p in $PD/*.patch $EXTRA; do { grep -A1 '^--- /dev/null' "$p" || true; } | sed -n 's|^+++ b/||p'; done > "$W/.sek_created"
for p in $PD/*.patch $EXTRA; do git -C "$W" apply --whitespace=nowarn "$(cygpath -w "$(cd "$(dirname "$p")" && pwd)/$(basename "$p")")"; echo "applied $(basename "$p")"; done
# Upstream files that leave the work copy (patches/ludashi/remove.txt, exact names; the checkout above brings them back at each build)
[ -f "$PD/remove.txt" ] && { n=0; while read -r f; do f=${f%$'\r'}; case $f in ""|"#"*|/*|*..*) continue ;; esac; rm -f "$W/$f"; n=$((n + 1)); done < "$PD/remove.txt"; echo "removed $n upstream files (remove.txt)"; }
# our Menu sources (raw Java in $PD/menu/java, package com.sekirorecomp.menu) once the hook patch uses them:
# Copied by default since patch 0006 calls the Menu (SEK_APP_MENU=0 leaves them out, for a tree without 0006).
rm -rf "$W/app/src/main/java/com/sekirorecomp/menu"
if [ "${SEK_APP_MENU:-1}" = 1 ] && [ -d $PD/menu/java ]; then cp -r $PD/menu/java/. "$W/app/src/main/java/"; echo "copied the Menu sources"; fi
# our Controls sources (raw Java in $PD/controls/java, package com.sekirorecomp.controls): copied when the
# hook patch (0009-sek-controls-hooks.patch) exists, or with SEK_APP_CONTROLS=1; SEK_APP_CONTROLS=0 leaves them out.
rm -rf "$W/app/src/main/java/com/sekirorecomp/controls"
ctl_default=0; ls $PD/0009-sek-controls-hooks.patch >/dev/null 2>&1 && ctl_default=1
if [ "${SEK_APP_CONTROLS:-$ctl_default}" = 1 ] && [ -d $PD/controls/java ]; then cp -r $PD/controls/java/. "$W/app/src/main/java/"; echo "copied the Controls sources"; fi
# our second-screen sources (raw Java in $PD/secondscreen/java, package com.sekirorecomp.secondscreen): copied when the
# hook patch (0030-sek-second-screen-hooks.patch) exists; SEK_APP_SECOND=0 leaves them out.
rm -rf "$W/app/src/main/java/com/sekirorecomp/secondscreen"
sec_default=0; ls $PD/0030-sek-second-screen-hooks.patch >/dev/null 2>&1 && sec_default=1
if [ "${SEK_APP_SECOND:-$sec_default}" = 1 ] && [ -d $PD/secondscreen/java ]; then cp -r $PD/secondscreen/java/. "$W/app/src/main/java/"; echo "copied the second-screen sources"; fi
A=$W/app/src/main/assets/imagefs.tar.zst
[ -f "$A" ] || [ ! -f "$SRC/app/src/main/assets/imagefs.tar.zst" ] || cp "$SRC/app/src/main/assets/imagefs.tar.zst" "$A"
P=$W/app/src/main/assets/proton-11.0-7-arm64ec.tar.zst
[ -f "$P" ] || [ ! -f "$SRC/app/src/main/assets/proton-11.0-7-arm64ec.tar.zst" ] || cp "$SRC/app/src/main/assets/proton-11.0-7-arm64ec.tar.zst" "$P"
check_imagefs() { local h; h=$(sha256sum "$A" | cut -d' ' -f1); [ "$h" = "$IMAGEFS_SHA256" ] || { echo "imagefs SHA-256 $h is not the pinned $IMAGEFS_SHA256: check what changed upstream before using it" >&2; exit 1; }; }
[ ! -f "$A" ] || check_imagefs
SEK_APP_WORK="$W" bash tools/android/sek_app_assets.sh
if [ -n "${SEK_VERSION:-}" ]; then
  sed -i "s/versionName \".*\"/versionName \"$SEK_VERSION\"/" "$W/app/build.gradle"
  [ -n "${SEK_VERSION_CODE:-}" ] && sed -i "s/versionCode [0-9]*/versionCode $SEK_VERSION_CODE/" "$W/app/build.gradle"
  # SEK_TEST_BUILD=1: a named TEST build (e.g. 0.2.3-test1, never released): versionName and versionCode as given,
  # but no release.txt (the launcher's release behaviour, the stub's log forced off, stays out: tests read the stub log);
  # the same provenance goes to assets/sek/test_build.txt
  RT=release.txt; [ "${SEK_TEST_BUILD:-0}" = 1 ] && RT=test_build.txt
  printf 'version=%s\npatches=%s\n' "$SEK_VERSION" "$(git rev-parse --short "${SEK_PATCH_REV:-HEAD}")" > "$W/app/src/main/assets/sek/$RT"
  # each part's hash: the pieces of assets/sek (manifest.txt) and the on-phone recompiler
  { while read -r h n; do [ -n "$n" ] && echo "part.$n=${h:0:16}"; done < "$W/app/src/main/assets/sek/manifest.txt"
    RS=$W/app/src/main/jniLibs/arm64-v8a/libsekrecomp.so; [ -f "$RS" ] && echo "part.libsekrecomp.so=$(sha256sum < "$RS" | cut -c1-16)"
  } >> "$W/app/src/main/assets/sek/$RT"
  echo "release $SEK_VERSION: $(grep -c "versionName \"$SEK_VERSION\"" "$W/app/build.gradle") versionName line"
fi
rm -f "$W/app/src/main/assets/sek/no_second_hide"
[ "${SEK_SECOND_HIDE:-1}" = 0 ] && { : > "$W/app/src/main/assets/sek/no_second_hide"; echo "Menu: no Hide HUD row (SEK_SECOND_HIDE=0)"; }
printf 'sdk.dir=C\\:\\\\dev\\\\android-sdk\n' > "$W/local.properties"
export JAVA_HOME=C:/dev/jdk17 ANDROID_HOME=C:/dev/android-sdk
# glslangValidator (upstream's CMake calls it by that name): the official Khronos glslang 16.7.0 Windows build, whose program is now
# called glslang.exe, copied under the old name.
G=downloads/glslang-16.7.0; GZ=$G/glslang-16.7.0-windows-x86_64-release.zip
GSHA=33ac52645145fe2f31f4d7bd451d9b5b8843a38d43efb8945aab49cc9fe28ae1
if [ ! -x out/app/bin/glslangValidator.exe ]; then
  [ -f "$GZ" ] || { mkdir -p "$G"; gh release download 16.7.0 -R KhronosGroup/glslang -p "$(basename "$GZ")" -D "$G"; }
  [ "$(sha256sum "$GZ" | cut -d' ' -f1)" = "$GSHA" ] || { echo "glslang zip hash mismatch" >&2; exit 1; }
  rm -rf "$G/x"; mkdir -p "$G/x" out/app/bin; unzip -q -o "$GZ" -d "$G/x"; cp "$G/x/bin/glslang.exe" out/app/bin/glslangValidator.exe
fi
export PATH="$PWD/out/app/bin:/c/dev/android-sdk/ndk/29.0.14206865/shader-tools/windows-x86_64:$PATH"
mkdir -p out/logs; LOG=out/logs/app_build${SEK_APP_WORK:+_$(basename "$W")}.log
# No test-only stub key (test_nodeath, any test_*) may reach a player: a release refuses to build when our sources
# set one, and refuses the APK afterwards when its dex or text assets carry a test_ name upstream does not; a test build only warns.
REL=0; [ -n "${SEK_VERSION:-}" ] && [ "${SEK_TEST_BUILD:-0}" != 1 ] && REL=1
TK=tools/release/check_no_test_keys.sh
TKX=$(mktemp -d); for x in $EXTRA; do cp "$x" "$TKX/"; done; tk1=0; bash $TK src "$PD" || tk1=$?; tk2=0; bash $TK src "$TKX" || tk2=$?; rm -rf "${TKX:?}"
if [ $tk1 != 0 ] || [ $tk2 != 0 ]; then
  [ $REL = 1 ] && { echo "release build stopped: a test_ key in the sources (above)" >&2; exit 1; }; echo "WARNING (test build): test_ key in the sources (above)"; fi
WW=${W//\//\\}   # relative, backslashes: cmd /c cannot take the quoted absolute path (spaces)
cmd /c "$WW\\gradlew.bat -p $WW --no-daemon ${GRADLE_TASK:-assembleDebug}" > "$LOG" 2>&1 || { grep -E "What went wrong|error:|CMake Error|FAILED" -A3 "$LOG" | head -30; exit 1; }
check_imagefs
ls -la "$W"/app/build/outputs/apk/*/*.apk
for a in "$W"/app/build/outputs/apk/*/*.apk; do
  bash $TK apk "$a" || { [ $REL = 1 ] && { echo "release APK refused: a test_ name in it (above); do not sign or publish it" >&2; exit 1; }; echo "WARNING (test build): test_ name in $a"; }
done
