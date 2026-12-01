#!/bin/sh
# rename_asm.sh IN.o OUT.o: OUT.o is IN.o with every function it defines
# renamed NAME_adx (see field_dispatch.h). Its data keeps its names.
set -e
nm --defined-only -g "$1" | awk '$2 == "T" { print $3, $3 "_adx" }' > "$2.syms"
objcopy --redefine-syms="$2.syms" "$1" "$2"
