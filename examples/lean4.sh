#!/bin/sh
# AI-assisted (Claude), human review required. KRAMPUS on the C++ of Lean 4: its runtime, its kernel and its library. Nothing of Lean is built or changed.
# Usage: sh examples/lean4.sh LEAN4 [--prove] [--all] ..        LEAN4: a checkout of leanprover/lean4. The other options go to krampus
#        FTLC=build/ftlc-plugins sh examples/lean4.sh LEAN4         with FTLC and its checks of the C++ itself
#        --game: with the train and Krampus. --art FILE: the same into a file, all of it. Both ways know these two
# Needs the headers of GMP, libuv and OpenSSL. CXX: the compiler, default c++. JOBS: how many files at once, default 4
set -e
[ -f "$1/src/include/lean/lean.h" ] || { echo "usage: $0 LEAN4 [options of krampus]" >&2; exit 2; }
src=$(cd "$1" && pwd)/src; shift
game=; before=; n=$#
for a in "$@"; do
    case $a in --game | --art) game=1;; esac
    if [ "$before" = --art ]; then case $a in /*) ;; *) a=$PWD/$a;; esac; fi
    before=$a; set -- "$@" "$a"
done
shift "$n"
here=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/krampus.XXXXXX"); trap 'rm -rf "$t"' EXIT
of() { sed -n "s/^ *set(LEAN_VERSION_$1 \([0-9]*\).*/\1/p" "$src/CMakeLists.txt" | head -1; }
mkdir -p "$t/lean" "$t/s"                                 # what cmake would write
v=$(of MAJOR).$(of MINOR).$(of PATCH)
sed "s/@LEAN_VERSION_MAJOR@/$(of MAJOR)/; s/@LEAN_VERSION_MINOR@/$(of MINOR)/; s/@LEAN_VERSION_PATCH@/$(of PATCH)/; s/@LEAN_VERSION_IS_RELEASE@/1/; s/@LEAN_VERSION_STRING@/$v/; s/@[A-Z_0-9]*@//" "$src/version.h.in" > "$t/lean/version.h"
sed 's/@LEAN_IS_STAGE0@/#define LEAN_IS_STAGE0 0/; s/@LEAN_MIMALLOC@//' "$src/config.h.in" > "$t/lean/config.h"
sed 's/@GIT_SHA1@//' "$src/githash.h.in" > "$t/githash.h"
libs=$(pkg-config --cflags gmp libuv openssl 2>/dev/null || true)
if [ -z "$libs" ] && command -v brew >/dev/null; then for p in gmp libuv openssl@3; do libs="$libs -I$(brew --prefix $p)/include"; done; fi
flags="-std=c++20 -O3 -DNDEBUG -DLEAN_MMAP -DLEAN_MULTI_THREAD -DLEAN_USE_GMP -DLEAN_EXPORTING -DLEAN_BUILD_TYPE=\"Release\" -I$t -I$src -I$src/include"
cd "$src"
files=$(find runtime kernel library util initialize -name '*.cpp' ! -name mimalloc.cpp ! -name cadical.cpp ! -name llvm.cpp | sort)      # those three need the source of other projects
export t flags here
CXX=${CXX:-c++}; export CXX
if [ -n "$FTLC" ]; then
    case $FTLC in */*) case $FTLC in /*) ;; *) FTLC=$OLDPWD/$FTLC;; esac;; esac
    command -v "$FTLC" >/dev/null || { echo "$FTLC is not there: run sh build.sh first" >&2; exit 1; }
    export FTLC FTLC_NOCACHE=1
    mkdir "$t/inc"                                        # FTLC has headers of its own for C and C++, so it gets only the three libraries from here
    printf '#include <gmp.h>\n#include <uv.h>\n#include <openssl/err.h>\n#include <openssl/evp.h>\n#include <openssl/ssl.h>\n#include <openssl/x509v3.h>\n' > "$t/libs.cpp"
    for h in $($CXX $libs -M "$t/libs.cpp" | tr -d '\\'); do
        case $h in */gmp.h | */uv.h) cp "$h" "$t/inc";; */uv/*.h | */openssl/*.h) d=$(basename "$(dirname "$h")"); mkdir -p "$t/inc/$d"; cp "$h" "$t/inc/$d";; esac
    done
    cd "$t"; good=; n=0; k=0
    for f in $files; do
        n=$((n+1))
        if "$FTLC" $flags -I"$t/inc" -c "$src/$f" > log 2>&1; then good="$good $src/$f"; k=$((k+1)); else echo "not compiled: $f: $(grep -m1 -o 'error: .*' log)" >&2; fi
    done
    echo "Lean $v: $k of $n files" >&2
    echo 'int main() {}' > main.cpp                         # KRAMPUS looks when a program is linked. This one lacks the libraries, so it is not made
    "$FTLC" $flags -I"$t/inc" "$here/on.cpp" main.cpp $good -o none 2>&1 | sed "s,$src/,," > log || true
    case " $* " in *" --game "*) ;; *) grep -A3 'Wplugin-safe' log || true; echo "$(grep -c 'Wplugin-safe' log) warnings";; esac
    if [ -n "$game" ]; then
        $CXX -std=c++20 -O2 "$here/asm_main.cpp" -o krampus
        case " $* " in *" --game "*) ./krampus "$@" --log log;; *) ./krampus "$@" --log log > /dev/null;; esac
    fi
    exit
fi
flags="$flags -w $libs"
$CXX -std=c++20 -O2 "$here/asm_main.cpp" -o "$t/krampus"
echo "$files" | xargs -P "${JOBS:-4}" -n 1 sh -c 'o=$t/s/$(echo "$1" | tr / _ | sed s/cpp$/s/); $CXX $flags -g1 -S "$1" -o "$o" 2>"$o.log" || { rm -f "$o"; echo "not compiled: $1: $(grep -m1 -o "error: .*" "$o.log")" >&2; }' _
echo "Lean $v: $(ls "$t"/s/*.s | wc -l | tr -d ' ') files" >&2
"$t/krampus" "$@" "$t"/s/*.s > "$t/out" || [ $? = 1 ]
sed '/^    (.*\/krampus\.[^/]*\/s\/.*\.s:[0-9]*)$/d' "$t/out"      # where in the assembly: that is gone when this ends
