#!/usr/bin/env bash
# Builds out/steamstub_ec/sek_rd_ec.dll (ARM64EC, no C runtime) with llvm-mingw in WSL (~/sekw/llvm-mingw).
#   bash tools/steamstub/sek_rd/build_ec.sh          (Git Bash, project root)
set -euo pipefail
cd "$(dirname "$0")/../../.."
mkdir -p out/steamstub_ec
W=$(wsl -d Ubuntu-24.04 -- wslpath -a "$(pwd -W)")
wsl -d Ubuntu-24.04 -- nice -n 15 bash -lc "cd '$W' && ~/sekw/llvm-mingw/bin/arm64ec-w64-mingw32-clang -O2 -Wall -Wextra -Werror=pointer-to-int-cast -Werror=int-to-pointer-cast -Werror=shorten-64-to-32 -Wno-unused-function -shared -nostartfiles \
  -Wl,--entry,DllMainCRTStartup -o out/steamstub_ec/sek_rd_ec.dll tools/steamstub/sek_rd/sek_rd_ec.c -lkernel32 \
  && ~/sekw/llvm-mingw/bin/llvm-objdump -p out/steamstub_ec/sek_rd_ec.dll | grep -E 'Magic|Machine|DLL Name|sek_rd' "
md5sum out/steamstub_ec/sek_rd_ec.dll
# the kernel call numbers in the machine code, the last one set before each call: io_setup 0, io_submit 2, io_getevents 4, openat 56, nothing else (a wrong one ends the game on a phone: S10, 2026-12-25)
N=$(wsl -d Ubuntu-24.04 -- bash -lc "cd '$W' && ~/sekw/llvm-mingw/bin/llvm-objdump -d out/steamstub_ec/sek_rd_ec.dll" | tr -d '\r' | awk '/mov[a-z]*[ \t]+[wx]8, [wx]zr/{n=0} /mov[a-z]*[ \t]+[wx]8, #.*=/{sub(/.*=/,"");n=$0} /[ \t]svc[ \t]/{print n;n="?"}' | sort -n | uniq | tr '\n' ' ')
[ "$N" = "0 2 4 56 " ] && echo "call numbers: $N" || { rm -f out/steamstub_ec/sek_rd_ec.dll; echo "WRONG call numbers: $N: library removed" >&2; exit 1; }
