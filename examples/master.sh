#!/bin/sh
# AI-assisted (Claude), human review required. KRAMPUS on the newest source of a project: gets it from GitHub, builds it so that the assembly stays, and looks at that. All of it goes into build/master.
# Usage: sh examples/master.sh zsh|gcc|ftlc|rust [options of krampus: --game, --art FILE, --prove, --all ..]
#   zsh    needs autoconf and ncurses
#   gcc    needs GMP, MPFR and MPC, 15 GB of disk, and time. On Apple silicon: a gcc for bare ARM
#   ftlc   needs sh build.sh first: its C++, by itself
#   rust   the standard library, by the nightly of rustup: rustup toolchain install nightly --component rust-src
# JOBS: how many files at once, default 4. CC, CXX: the compilers, default cc and c++. What is there is not fetched again: for newer source, move build/master/NAME away
set -e
name=$1; case $name in zsh|gcc|ftlc|rust) shift;; *) echo "usage: $0 zsh|gcc|ftlc|rust [options of krampus]" >&2; exit 2;; esac
here=$(cd "$(dirname "$0")/.." && pwd); top=$here/build/master; log=$top/$name.log; jobs=${JOBS:-4}; CC=${CC:-cc}; CXX=${CXX:-c++}
n=$#; before=                                              # --art FILE is meant from here
for a in "$@"; do
    if [ "$before" = --art ]; then case $a in /*) ;; *) a=$PWD/$a;; esac; fi
    before=$a; set -- "$@" "$a"
done
shift "$n"
mkdir -p "$top"; cd "$top"
$CXX -std=c++20 -O2 "$here/asm_main.cpp" -o krampus
get() { [ -d "$name/.git" ] || git clone -q --depth 1 "https://github.com/$1" "$name"; echo "$name: $(git -C "$name" log -1 --format='%H, %cd')" >&2; }
failed() { grep -E '(^|[^a-z])error: |\*\*\* .*not supported|command not found|No rule' "$log" | head -5 >&2 || true; echo "$name was not built: see $log" >&2; exit 1; }
keep="-g1 -save-temps=obj -U_FORTIFY_SOURCE"               # gcc and clang leave the assembly beside the object. No _FORTIFY_SOURCE, or the lines are those of a header
case $name in
zsh)
    get zsh-users/zsh; cd zsh
    if [ ! -f krampus.built ]; then
        { ./Util/preconfig && ./configure --disable-gdbm CC="$CC" CFLAGS="-O2 $keep" && make -j"$jobs" -C Src; } > "$log" 2>&1 || failed
        touch krampus.built
    fi
    cd Src; from=.;;
gcc)
    get gcc-mirror/gcc; b=gcc-build; for_=
    case $(uname -sm) in "Darwin arm64") b=gcc-build-elf; for_="--target=aarch64-elf --without-headers";; esac      # gcc's own source makes no compiler for Apple silicon, but one that runs there, for bare ARM: the same code
    mkdir -p $b; cd $b
    if [ ! -f krampus.built ]; then
        with=
        if command -v brew >/dev/null; then with="--with-gmp=$(brew --prefix gmp) --with-mpfr=$(brew --prefix mpfr) --with-mpc=$(brew --prefix libmpc) --with-zstd=$(brew --prefix zstd)"; fi
        rm -f krampus.end
        [ -f Makefile ] || ../gcc/configure --disable-bootstrap --enable-languages=c,c++ --disable-multilib --disable-nls --disable-werror $for_ $with CC="$CC" CXX="$CXX" MAKEINFO=true > "$log" 2>&1 || failed
        (while [ ! -f krampus.end ]; do sleep 5; find . \( -name '*.i' -o -name '*.ii' -o -name '*.bc' \) -mmin +5 -delete; done) &      # they are large
        make -j"$jobs" all-gcc CFLAGS="-O2 $keep" CXXFLAGS="-O2 $keep" MAKEINFO=true >> "$log" 2>&1 || { touch krampus.end; failed; }
        touch krampus.end krampus.built
    fi
    cd gcc; from=.;;
ftlc)
    get rysana-os/ftlc; cd ftlc; f=$here/build/ftlc-plugins
    [ -x "$f" ] || { echo "$f is not there: run sh build.sh first" >&2; exit 1; }
    target=; define=; case $(uname -sm) in "Darwin arm64") target=a64-macos; define="-DFTL_ARCH_A64 -DFTL_OS_MACOS";; esac
    mkdir -p build/gen
    { "$f" -std=c++23 -O3 src/tools/mkembed.cpp -o build/mkembed && build/mkembed src build/gen $target &&
      "$f" -std=c++23 -O3 $define -Isrc -Ibuild/gen src/tools/mkimage.cpp -o build/mkimage && build/mkimage build/gen/libimage.bin build/gen/libimage_embed.cpp &&
      FTLC_NOCACHE=1 "$f" -std=c++23 -O3 $define -Isrc -Ibuild/gen src/unity.cpp "$here/on.cpp" -o build/ftlc; } > "$log" 2>&1 || grep -q Wplugin-safe "$log" || failed      # it looks first and links then, which may fail. The C++, by FTLC: no other compiler makes one for a Mac, and it lists no assembly for ARM
    sed "s,$top/ftlc/,," "$log" > ftlc.found
    case " $* " in *" --game "*) "$top/krampus" "$@" --log ftlc.found;; *" --art "*) "$top/krampus" "$@" --log ftlc.found > /dev/null; grep -A3 'Wplugin-safe' ftlc.found || true;; *) grep -A3 'Wplugin-safe' ftlc.found || true;; esac
    exit;;
rust)
    command -v rustup >/dev/null || { echo "no rustup: https://rustup.rs" >&2; exit 1; }
    t=${RUST:-nightly}; rustc=$(rustup which --toolchain "$t" rustc); host=$("$rustc" -vV | sed -n 's/^host: //p')
    [ -d "$("$rustc" --print sysroot)/lib/rustlib/src/rust/library" ] || { echo "no source: rustup toolchain install $t --component rust-src" >&2; exit 1; }
    echo "rust: $("$rustc" -vV | sed -n 's/^commit-hash: //p'), $("$rustc" -vV | sed -n 's/^commit-date: //p')" >&2
    mkdir -p rust/src; cd rust
    printf '[package]\nname = "std_asm"\nversion = "0.1.0"\nedition = "2021"\n' > Cargo.toml; echo 'fn main() {}' > src/main.rs
    RUSTC_BOOTSTRAP=1 RUSTFLAGS="--emit=asm,link -C debuginfo=line-tables-only -C codegen-units=1" rustup run "$t" cargo build --release -Zbuild-std=std,panic_abort --target "$host" > "$log" 2>&1 || failed
    from=target/$host/release/deps;;
esac
find "$from" -name '*.s' | sort > "$top/$name.files"
echo "$name: $(wc -l < "$top/$name.files" | tr -d ' ') files of assembly" >&2
tr '\n' '\0' < "$top/$name.files" | xargs -0 "$top/krampus" "$@" || [ $? = 1 ] || [ $? = 123 ]
