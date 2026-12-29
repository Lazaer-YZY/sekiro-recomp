#!/usr/bin/env bash
# Builds out/steamstub_ec/sek_drop_ec.dll (ARM64EC, no C runtime) with llvm-mingw in WSL (~/sekw/llvm-mingw).
#   bash tools/steamstub/sek_rd/build_drop_ec.sh          (Git Bash, project root)
set -euo pipefail
cd "$(dirname "$0")/../../.."
mkdir -p out/steamstub_ec
W=$(wsl -d Ubuntu-24.04 -- wslpath -a "$(pwd -W)")
wsl -d Ubuntu-24.04 -- bash -lc "cd '$W' && ~/sekw/llvm-mingw/bin/arm64ec-w64-mingw32-clang -O2 -Wall -Wextra -Werror=pointer-to-int-cast -Werror=int-to-pointer-cast -Werror=shorten-64-to-32 -Wno-unused-function -shared -nostartfiles \
  -Wl,--entry,DllMainCRTStartup -o out/steamstub_ec/sek_drop_ec.dll tools/steamstub/sek_rd/sek_drop_ec.c -lkernel32 \
  && ~/sekw/llvm-mingw/bin/llvm-objdump -p out/steamstub_ec/sek_drop_ec.dll | grep -E 'Magic|Machine|DLL Name|sek_drop' "
md5sum out/steamstub_ec/sek_drop_ec.dll
# the kernel call numbers in the machine code: openat 56, close 57, getdents64 61, fadvise64 223, nothing else (a wrong one ends the game on a phone: S10, 2026-12-25)
N=$(wsl -d Ubuntu-24.04 -- bash -lc "cd '$W' && ~/sekw/llvm-mingw/bin/llvm-objdump -d out/steamstub_ec/sek_drop_ec.dll" | tr -d '\r' | sed -nE 's/.*mov[a-z]*[[:space:]]+[wx]8, #.*=([0-9]+).*/\1/p' | sort -n | uniq | tr '\n' ' ')
[ "$N" = "56 57 61 223 " ] && echo "call numbers: $N" || { rm -f out/steamstub_ec/sek_drop_ec.dll; echo "WRONG call numbers: $N: library removed" >&2; exit 1; }
