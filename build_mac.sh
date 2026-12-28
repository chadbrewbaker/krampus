#!/bin/sh
# AI-assisted (Claude), human review required. ftlc with the plugins of plugins/ftlc_plugins.inc, for Apple silicon: plugins/build.sh makes one whose programs run on x86-64 Linux.
# Usage: FTLC=/path/to/ftlc sh plugins/krampus/build_mac.sh [OUT]        everything else it writes goes to a temporary folder
set -e
ftlc=$(command -v "${FTLC:-ftlc}") || { echo "no ftlc: set FTLC" >&2; exit 1; }
out=${1:-$(cd "$(dirname "$0")/../.." && pwd)/ftlc-plugins}
cd "$(dirname "$0")/../.."
t=$(mktemp -d); f="-std=c++23 -O3 -w"; d="-DFTL_ARCH_A64 -DFTL_OS_MACOS"
[ -f plugins/ftlc_plugins.inc ] && cp plugins/ftlc_plugins.inc "$t" || printf '#include "krampus/safe.cpp"\n#include "krampus/asm.cpp"\n' > "$t/ftlc_plugins.inc"
mkdir "$t/gen"
"$ftlc" $f src/tools/mkembed.cpp -o "$t/mkembed" && "$t/mkembed" src "$t/gen" a64-macos
"$ftlc" $f $d -Isrc -I"$t/gen" src/tools/mkimage.cpp -o "$t/mkimage" && "$t/mkimage" "$t/gen/libimage.bin" "$t/gen/libimage_embed.cpp"
"$ftlc" $f $d -DFTLC_PLUGINS -Isrc -I"$t" -Iplugins -I"$t/gen" src/unity.cpp -o "$out"
"$out" --plugins
