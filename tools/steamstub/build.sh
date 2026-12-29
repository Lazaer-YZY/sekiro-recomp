#!/usr/bin/env bash
# Builds out/steamstub/steam_api64.dll (x86-64 Windows, no C runtime) with clang-cl + lld-link from C:/dev.
set -euo pipefail
export MSYS_NO_PATHCONV=1
cd "$(dirname "$0")/../.."
X=C:/dev/xwin; K="$X/Windows Kits/10"; V=10.0.26100
mkdir -p out/steamstub
python -I tools/steamstub/gen_ifaces.py tools/steamstub/methods.txt out/steamstub/ifaces_gen.h
python -I tools/steamstub/gen_patterns.py tools/steamstub/patterns.txt out/steamstub/patterns_gen.h
# our engine-lever patterns (sek_engine.c builds without them, every lever off)
[ -f tools/steamstub/patterns_engine.txt ] && python -I tools/steamstub/gen_patterns.py tools/steamstub/patterns_engine.txt out/steamstub/patterns_engine_gen.h
[ -f tools/steamstub/patterns_engine_main.txt ] && python -I tools/steamstub/gen_patterns.py tools/steamstub/patterns_engine_main.txt out/steamstub/patterns_engine_main_gen.h
CC=(/c/dev/llvm/bin/clang-cl.exe /nologo /O2 /GS- /Zl /W3 -Wno-unused-function -Wno-unused-const-variable -fno-builtin
  /Iout/steamstub /Itools/steamstub "/imsvc$X/VC/Tools/MSVC/$(ls "$X/VC/Tools/MSVC" | tail -1)/include"
  "/imsvc$K/Include/$V/um" "/imsvc$K/Include/$V/shared" "/imsvc$K/Include/$V/ucrt")
OBJS=(out/steamstub/steam_stub.obj)
# our engine levers (tools/steamstub/sek_engine*.c, interface sek_engine.h): built in when the header exists
if [ -f tools/steamstub/sek_engine.h ]; then
  CC+=(/DSEK_ENGINE=1)
  for c in tools/steamstub/sek_engine*.c; do
    [ -f "$c" ] || continue
    o=out/steamstub/$(basename "${c%.c}").obj; "${CC[@]}" /c "$c" "/Fo$o"; OBJS+=("$o")
  done
fi
# our second-screen reader (tools/steamstub/sek_second*.c, interface sek_second.h): built in when the header exists
if [ -f tools/steamstub/sek_second.h ]; then
  CC+=(/DSEK_SECOND=1)
  for c in tools/steamstub/sek_second*.c; do
    o=out/steamstub/$(basename "${c%.c}").obj; "${CC[@]}" /c "$c" "/Fo$o"; OBJS+=("$o")
  done
fi
# our fixes for the game's own faults (tools/steamstub/sek_fix*.c, interface sek_fix.h)
if [ -f tools/steamstub/sek_fix.h ]; then
  CC+=(/DSEK_FIX=1); python -I tools/steamstub/gen_patterns.py tools/steamstub/patterns_fix.txt out/steamstub/patterns_fix_gen.h
  for c in tools/steamstub/sek_fix*.c; do
    o=out/steamstub/$(basename "${c%.c}").obj; "${CC[@]}" /c "$c" "/Fo$o"; OBJS+=("$o")
  done
fi
# our input module (tools/steamstub/sek_input.c, interface sek_input.h): [input] pad_only, off by default
if [ -f tools/steamstub/sek_input.h ]; then
  CC+=(/DSEK_INPUT=1); o=out/steamstub/sek_input.obj; "${CC[@]}" /c tools/steamstub/sek_input.c "/Fo$o"; OBJS+=("$o")
fi
# our exit records (tools/steamstub/sek_exit.c): how the process ended, log only
if [ -f tools/steamstub/sek_exit.h ]; then
  CC+=(/DSEK_EXIT=1); [ "${EXIT_WAIT:-0}" = 1 ] && CC+=(/DSEK_EXIT_WAIT=1)   # test builds: [stub] exit_wait=1 starts our waiter
  [ "${EXIT_TEST:-0}" = 1 ] && CC+=(/DSEK_EXIT_TEST=1)   # test builds only: [stub] exit_test=N ends the game on purpose (sek_exit.c)
  o=out/steamstub/sek_exit.obj; "${CC[@]}" /c tools/steamstub/sek_exit.c "/Fo$o"; OBJS+=("$o")
fi
"${CC[@]}" /c tools/steamstub/steam_stub.c /Foout/steamstub/steam_stub.obj
/c/dev/llvm/bin/lld-link.exe /nologo /DLL /NODEFAULTLIB /ENTRY:DllMain /OUT:out/steamstub/steam_api64.dll \
  "${OBJS[@]}" "$K/Lib/$V/um/x64/kernel32.Lib"
ls -la out/steamstub/steam_api64.dll
