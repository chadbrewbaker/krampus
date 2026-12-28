#!/bin/sh
# AI-assisted (Claude), human review required. Gets the source of FTLC into build/ftlc and builds it with KRAMPUS in it: build/ftlc-plugins, which is used like ftlc.
# Usage: sh build.sh        needs git and curl, and installs nothing: all of it goes into build/
#        FTLC_TAG: the release to get, default the one below. FTLC: an ftlc to build with, default the binary of that release
set -e
tag=${FTLC_TAG:-0.4.28}; ftlc=
here=$(cd "$(dirname "$0")" && pwd)
case $(uname -sm) in
    "Darwin arm64") name=ftlc-a64-macos;;
    "Linux x86_64") name=ftlc-x64-linux;;
    *) echo "build.sh knows macOS on Apple silicon and Linux on x86-64, not $(uname -sm)" >&2; exit 1;;
esac
if [ -n "$FTLC" ]; then
    ftlc=$(command -v "$FTLC") || { echo "FTLC=$FTLC: no such program" >&2; exit 1; }
    case $ftlc in /*) ;; *) ftlc=$PWD/$ftlc;; esac
fi
mkdir -p "$here/build" && cd "$here/build"
[ -d ftlc/.git ] || git clone -q -c advice.detachedHead=false --depth 1 --branch "$tag" https://github.com/rysana-os/ftlc
cd ftlc
if [ "$(git describe --tags --exact-match 2>/dev/null)" != "$tag" ]; then git fetch -q --depth 1 origin tag "$tag" && git -c advice.detachedHead=false checkout -q "$tag"; fi
[ -e plugins/krampus ] || ln -s ../../.. plugins/krampus                  # this folder itself: a change here is in the next build
printf '#include "krampus/safe.cpp"\n#include "krampus/asm.cpp"\n' > plugins/ftlc_plugins.inc
if [ -z "$ftlc" ]; then                                                  # FTLC is written in its own C++, so it takes an ftlc to build one
    ftlc=$here/build/$name-$tag
    if [ ! -x "$ftlc" ]; then
        echo "getting $name $tag"
        curl -fsSL -o "$ftlc.part" "https://github.com/rysana-os/ftlc/releases/download/$tag/$name"
        sum=$(if command -v sha256sum >/dev/null; then sha256sum "$ftlc.part"; else shasum -a 256 "$ftlc.part"; fi | cut -d ' ' -f 1)
        grep -q "^$sum  $name\$" checksums.txt || { rm -f "$ftlc.part"; echo "$name $tag is not the file that checksums.txt of FTLC names: not used" >&2; exit 1; }
        chmod +x "$ftlc.part" && mv "$ftlc.part" "$ftlc"
    fi
fi
case $name in
    ftlc-a64-macos) FTLC=$ftlc sh plugins/krampus/build_mac.sh "$here/build/ftlc-plugins";;
    *) FTLC=$ftlc sh plugins/build.sh && mv ftlc-plugins ..;;
esac
echo "made build/ftlc-plugins (FTLC $tag)"
