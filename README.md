# KRAMPUS

![Krampus kicks a bucket of rust. Kick Rust. All My Pointers Undergo SMT. KRAMPUS reads your C, your C++ and your assembly.](krampus-tweet.png)

**K**ick<br>
**R**ust.<br>
**A**ll<br>
**M**y<br>
**P**ointers<br>
**U**ndergo<br>
**S**MT.

A plugin for the [FTLC](https://ftlc.sh) compiler that looks for memory trouble in C, C++ and assembly while your program compiles. It warns at the line of your source and costs nothing at run time. With `--prove`, an SMT solver tries to prove that the memory each function takes is bounded, and you get a warning where it can't.

KRAMPUS reads your source and the assembly made from it. For programs that are already compiled, whole packages, kernels, or assembly in general (faster, shorter, the same or not), use [SANTA](https://github.com/chadbrewbaker/santa): `santa safe` has the same checks.

## What it finds

| | In C and C++ | In assembly (x86-64 and AArch64) |
|---|---|---|
| Copies without a limit: `gets`, `strcpy`, `strcat`, `sprintf` .. | yes | yes |
| Stack whose size is computed while it runs: `alloca` | yes | yes |
| Recursion, also by way of other functions | yes | with `--all` |
| Large structs passed by value | yes | |
| Stack pointer not restored, or stack that grows in a loop | | yes |
| Reads and writes below the stack pointer | | yes |
| More than 64 KB of stack in one function | | yes |
| Results nobody looks at: `fclose`, `write`, `rename`, libuv .. | yes | yes |
| `malloc` used before it is checked | | yes |
| System calls whose error code nobody looks at | | yes |
| Calls into the kernel, by name (Linux and macOS) | | yes |
| Memory that isn't proved bounded | | with `--prove` |

## Example: Lean loses data on a full disk

KRAMPUS on [leanprover/lean4 at `06736177e9d43ae9f1e5669e3cafe737ab182569`](https://github.com/leanprover/lean4/tree/06736177e9d43ae9f1e5669e3cafe737ab182569) (master, 28 December 2026):

```
runtime/io.cpp:109: warning: result lost: fclose() in lean::io_handle_finalizer()
    | fclose(static_cast<FILE *>(h));
    fclose() is the last thing it does. If it returns nothing itself, nobody sees whether that failed. If the disk is full, the end of the file is missing and nobody is told.

runtime/io.cpp:1689: warning: result lost: fflush() in lean::exit_without_finalization()
    | fflush(stdout);
    Nobody looks at the result of fflush().
```

The first loses data in practice, and the second pointed us to another loss like it. With the nightly of 27 December, on Linux, where `/dev/full` is a disk that is always full:

| | Lean says | The data |
|---|---|---|
| `IO.FS.writeFile "/dev/full" "hello"` | no error | lost |
| `IO.FS.writeBinFile "/dev/full" "hello".toUTF8` | no error | lost |
| `lean file.lean > /dev/full` | exit code 0 | lost |
| `writeFile` with 100,000 bytes | no space left on device | |
| `h.putStr "hello"`, then `h.flush` | no space left on device | |

- **`writeFile` and `writeBinFile`** leave the end of the data in a buffer. It reaches the disk in the `fclose` at `io.cpp:109`, whose error is thrown away. The fix is `h.flush` as the last line of both, in `src/Init/System/IO.lean`.
- **The output of `lean`** is written at the end, when the program exits. `io.cpp:1689` is the way out for when something still runs, and ignores the error. The usual way out is a plain `exit`, which doesn't report it either. The fix is to call `fflush(stdout)` before both, look at what it returns, and exit with an error.

Two more ignored results of file calls there do no harm: the `lseek` at `library/module.cpp:575` (the read after it is checked) and the `uv_fs_unlink` at `runtime/io.cpp:1380` (a temporary file may stay behind).

## Real bugs it found in GCC, zsh and Rust

| | Commit | Warnings | Real bugs |
|---|---|---:|---:|
| GCC | [`c0d4da96be7d9d643b5a33cc4e624d871294fa9a`](https://github.com/gcc-mirror/gcc/tree/c0d4da96be7d9d643b5a33cc4e624d871294fa9a) (27 December 2026) | 681 | 1 |
| zsh | [`9f2a94f1a97441a55382926b33c4ffc47bb68d7a`](https://github.com/zsh-users/zsh/tree/9f2a94f1a97441a55382926b33c4ffc47bb68d7a) (21 December 2026) | 226 | 2 |
| Rust's standard library | [`4b55fe199cfe9c710555a5af7f2a49491ad38254`](https://github.com/rust-lang/rust/tree/4b55fe199cfe9c710555a5af7f2a49491ad38254) (1.90 nightly, 1 August 2025) | 3 | 0 |

The warnings are from a Mac. We saw each bug happen on Linux.

**GCC: `gcov` loses its report on a full disk and returns 0.** `gcc/gcov.cc:2163`

```
gcov.cc:2163: warning: result lost: fclose() in generate_results()
    | fclose (gcov_file);
```

The lines before it ask `ferror` for an error, but what is still in the buffer is only written in this `fclose`. With `gcov` built from that commit, a report of 221 bytes became an empty file, with exit code 0. The fix is to look at what `fclose` returns as well.

KRAMPUS names the same mistake there for the report of `-fdiagnostics-format=sarif-file` (`diagnostics/output-file.h:54`) and for `-fdump-ada-spec` (`c-family/c-ada-spec.cc:3632`). We saw those two lose data with GCC 14, as well as `-fstack-usage` and `-fdump-tree-..`, but did not try them with that commit.

**zsh: `typeset -p > file` on a full disk loses the data and returns 0.** `Src/exec.c:4364`

```
exec.c:4114: warning: result lost: fflush() in execcmd_exec()
    | fflush(xtrerr);
    Also at exec.c:4364.
```

So do `set`, `alias`, `pwd` and other builtins whose output is redirected. `fflush(stdout)` fails, nobody looks, and the lines after it clear the error. Bash says "write error" and returns 1.

**zsh: `USERNAME=somebody` in a shell of root ignores that `initgroups` failed.** `Src/params.c:4655`

```
params.c:4655: warning: result lost: initgroups() in usernamesetfn()
    | initgroups(x, pswd->pw_gid);
```

The user changes, but the groups of root stay, without a word. We made `initgroups` fail to see it: that seldom happens by itself.

**Rust: none.** The three warnings are ignored results of `sigaction` and `sigaltstack` in the handler for stack overflows, and do no harm that we know of.

Not read yet: the copies without a limit (285 in GCC, 151 in zsh), and GCC's 255 stacks of a computed size. FTLC at `17864652475cad8da4daf2b5b71571fd75eecd27` has 268 warnings, 230 of them recursion, and no real bug that we found. For the one in Lean, see the example above.

## Build

```sh
git clone https://github.com/chadbrewbaker/krampus
cd krampus
sh build.sh
```

FTLC compiles its plugins into itself, so there has to be a build. `build.sh` clones [FTLC's source](https://github.com/rysana-os/ftlc) into `build/ftlc`, gets the `ftlc` of the same release to build it with, and makes `build/ftlc-plugins`, which you use like `ftlc`. It installs nothing: all of it stays in `build/`. It works on Apple silicon and x86-64 Linux. After a change to KRAMPUS, run it again.

To put KRAMPUS into an FTLC source folder of your own, next to other plugins, link this folder as `plugins/krampus`, add these lines to `plugins/ftlc_plugins.inc`, and run `sh plugins/build.sh`, or `sh plugins/krampus/build_mac.sh` on Apple silicon:

```cpp
#include "krampus/safe.cpp"
#include "krampus/asm.cpp"
```

## Run it on Lean 4

`examples/lean4.sh` checks the C++ of Lean 4: its runtime, kernel and library. It doesn't build Lean and changes nothing there. You need the headers of GMP, libuv and OpenSSL (`brew install gmp libuv openssl@3`, or `apt install libgmp-dev libuv1-dev libssl-dev`).

```sh
git clone --depth 1 --branch v4.37.1 https://github.com/leanprover/lean4 build/lean4

FTLC=build/ftlc-plugins sh examples/lean4.sh build/lean4     # the C++, by FTLC
sh examples/lean4.sh build/lean4                             # the assembly, by your own compiler
sh examples/lean4.sh build/lean4 --prove                     # and what z3 can prove about it
```

On x86-64 Linux with two cores, with v4.37.1:

| | Files | Time | Result |
|---|---:|---:|---|
| FTLC | 76 of 79 | 4 s | 52 warnings: 5 `alloca` of a computed size, 10 results nobody looks at, 37 recursions |
| Assembly, by g++ | 78 of 79 | 1.5 min | 20 warnings: the same 5, and results nobody looks at |
| `--prove`, by g++ | 78 of 79 | 3 min | 556 of 1,264 uses of memory proved bounded |

On a Mac Studio with macOS 26, a checkout of Lean 4.38.0 gave 73 of 79 files with FTLC, with the same 5 `alloca` and 35 recursions (before FTLC mode looked at results). With Apple's compiler it was all 79 files. An older KRAMPUS found 17 warnings there, but passed over some files. We read them: the `fclose` is the bug in the example above, and the others do no harm.

FTLC 0.4.28 doesn't compile three of the files on Linux yet, or six on macOS, and Ubuntu's libuv is too old for one. The script says which.

```
library/ir_interpreter.cpp:662:61: warning: `alloca` takes stack of a size that is computed while it runs [-Wplugin-safe]
 662 │                     object ** args = static_cast<object **>(LEAN_ALLOCA(expr_pap_args(e).size() * sizeof(object *))); // NOLINT
     │                                                             ^^^^^^^^^^^
```

## Run it on the newest zsh, GCC, FTLC or Rust

`examples/master.sh` gets the newest source from GitHub, builds it so that the assembly stays, and runs KRAMPUS on that. All of it goes into `build/master`. FTLC is checked as C++, by itself. On Apple silicon, GCC is built as a compiler for bare ARM, as its own source has none for Macs.

```sh
JOBS=16 sh examples/master.sh zsh  --game --art zsh.train.txt
JOBS=16 sh examples/master.sh ftlc --game --art ftlc.train.txt
JOBS=16 sh examples/master.sh rust --game --art rust.train.txt      # the standard library, by rustup's nightly
JOBS=16 sh examples/master.sh gcc  --game --art gcc.train.txt       # the longest, and 15 GB
```

## C and C++

Compile `on.cpp` along with your program. That turns the checks on for all of it:

```sh
build/ftlc-plugins coal.c on.cpp -o coal
```

```
coal.c:6:5: warning: `strcpy` does not know how large the target is: use snprintf or memcpy with a length (here 16 bytes) [-Wplugin-safe]
  6 │     strcpy(name, argv[0]);
    │     ^^^^^^
```

It also warns when a call like `fclose(f);` stands alone, so that nobody can see whether it failed. Write `(void)fclose(f);` if that is on purpose. A call inside a macro is not seen here, but in the assembly it is.

## Assembly

From C++, `__import` checks an assembly file and, on x86-64, builds it into the program:

```cpp
extern "C" void sack(void *);
__import("sack.s");
```

The semicolon belongs there. If the assembly calls library functions, include their headers in the C++ file, or FTLC doesn't know them.

| Environment | |
|---|---|
| `KRAMPUS=lint` | only check, don't build the assembly in |
| `KRAMPUS=all` | also list what is usual in C, such as recursion |
| `KRAMPUS=prove` | also warn where memory isn't proved bounded (needs `z3`) |
| `FTLC_NOCACHE=1` | use it with any of them, or FTLC may answer from its cache |

It is also a command of its own. That needs only a C++20 compiler, no FTLC:

```sh
c++ -std=c++20 -O2 asm_main.cpp -o krampus
cc -S -O2 -g1 mine.c && ./krampus mine.s
```

```
sack.s:9: error: stack pointer not restored in sack()
    | ret
    Leaves with the stack pointer 8 bytes below where it was.
    Fix: give back exactly what was taken, on every way out.

sack.s:6: warning: result lost: fclose() in sack()
    | call  fclose
    ...
    Fix: check the result (nothing to do if the caller gets it).
```

With `-g1` it names the line of your C file. `--all` lists what is usual in C too, `--tsv` writes one line for each finding.

### The night train

`--game` shows the same findings with Santa's train, and `--art FILE` writes them all into a file:

```sh
./krampus --game mine.s
build/ftlc-plugins coal.c on.cpp -o coal 2>&1 | ./krampus --game --log -      # what FTLC says, too
sh examples/lean4.sh build/lean4 --game --art lean4.train.txt
```

```
      ( )  o
   (   )
    o ||     ____   _______  _______  _______  _______  _______
    __||____| [] | |       ||       ||       ||       ||       |
   |  SANTA  2026| |       ||       ||       ||       ||       |
   |_____________|=|_______||_______||_______||_______||_______|
   <(o)-(o)-(o)-(o)-(o)-(o)--(o)-(o)--(o)-(o)--(o)-(o)--(o)-(o)-

     (\         /)
      \\_ ,,, _//
      (  \ | /  )
      <  (@ @)  >         "I snuck 20 dark elves aboard."
       \  \_/  /
      __)  U  (__
     /  |#####|  \__,-~~-.
    /_/ |#####| \_\ ( SACK )
        d     b     `-..-'
         KRAMPUS

                              /#\
                             <@.@>
                              ]#[
runtime/io.cpp:108: warning: result lost: fclose() in
lean::io_handle_finalizer()
fclose() is the last thing it does. If it returns nothing
itself, nobody sees whether that failed. If the disk is full,
the end of the file is missing and nobody is told.
Fix: check the result (nothing to do if the caller gets it).
```

## All My Pointers Undergo SMT

`--prove` turns each function's assembly into formulas and asks [z3](https://github.com/Z3Prover/z3) for an input that breaks the bound. If there is none, the bound is proved for every input. What it asks:

- **Stack** of a computed size stays under 256 KB, and the size never goes below zero. Change the limit with `--stack BYTES`.
- **Heap**: each `malloc`, `calloc`, `realloc` or `new` asks for 16 MB at most (`--heap BYTES`), and a loop that allocates also frees.
- **Recursion** counts as not proved.

It finds the limit that somebody forgot. This one stops `n` at 1,000, but not below zero:

```c
void hole(int n) { if (n > 1000) return; char *b = __builtin_alloca(n); use(b); }
```

```
hole.c:3: warning: memory not proved bounded in hole()
    | void hole(int n) { if (n > 1000) return; char *b = __builtin_alloca(n); use(b); }
    Cannot prove that its stack is bounded: nothing here keeps it at 262,144 bytes or less; a size below zero moves the stack pointer up instead, out of its frame (by 1,073,741,784).
    Fix: check the size against a limit first, below zero too.
```

With `unsigned n`, it is proved.

- "Not proved" doesn't mean wrong. Each function is looked at by itself: a limit that only the caller knows isn't seen.
- Compile with `-O2`. At `-O0` everything goes through memory, and almost nothing can be proved.
- It is about how much memory is taken, not about what is read or written there.
- Assembly for Windows on x86-64 (gcc of mingw-w64, clang) is read with its calling convention: sizes in `rcx`, `rdx`, `r8` and `r9`, `rsi` and `rdi` kept by a call, `___chkstk_ms` before a large frame or an `alloca`, and no red zone. It is known by `.seh_proc` or `.scl` in the text.
- We tried it on 2,460 random C functions, each from six or eight compiler settings, and ran the functions as well. Of 16,200 answers, 8,594 were "proved", and none of those was wrong.
- For plain frames over 64 KB there is a warning without `--prove`.
- The plugin has the same as `KRAMPUS=prove`, with the limits in `KRAMPUS_STACK` and `KRAMPUS_HEAP`. `KRAMPUS_SOLVER` sets another solver command.

## Tests

```sh
python3 test_asm.py                                              # the command
FTLC_PLUGINS=build/ftlc-plugins python3 test_asm.py    # and __import
FTLC_PLUGINS=build/ftlc-plugins python3 test_safe.py
```

## Good to know

- A warning is a place to look at, not proof of a bug. Kernel entry code and coroutines change the stack on purpose.
- It doesn't see arrays that are overrun, or memory used after it was freed: use a sanitizer for those.
- FTLC's plugin interface is experimental and may change.
- The checks come from `santa safe` in SANTA, which does the same on compiled programs. `rules.inc` and `syscalls.inc` are generated by SANTA: don't edit them. The system call names come from the Linux and XNU sources, at the commits named in the file.

AI-assisted (Claude), human review required.

## License

[MIT](LICENSE)
