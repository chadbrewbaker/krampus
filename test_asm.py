"""plugins/krampus/asm.hpp and asm.cpp. AI-assisted (Claude), human review required.

    python3 plugins/krampus/test_asm.py                                   the rules, as a command (CXX: the compiler, default c++)
    FTLC_PLUGINS=./ftlc-plugins python3 plugins/krampus/test_asm.py       and __import in ftlc
"""
import os
import platform
import re
import shutil
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
X, A = '.text\n.globl f\nf:\n', '.text\n.globl f\nf:\n'
MACH = '.section __TEXT,__text\n.globl _f\n_f:\n'
WIN = '.text\n.def f; .scl 2; .type 32; .endef\n.globl f\nf:\n'                            # the calling convention of Windows
CASES = [                                                                                  # what it is, text, rules
    ('fine', X + ' pushq %rbx\n subq $16, %rsp\n movq %rdi, 8(%rsp)\n addq $16, %rsp\n popq %rbx\n ret\n', []),
    ('8 bytes left', X + ' pushq %rbx\n subq $16, %rsp\n addq $8, %rsp\n popq %rbx\n ret\n', ['balance']),
    ('one way only', X + ' subq $24, %rsp\n testl %edi, %edi\n je 1f\n addq $24, %rsp\n ret\n1: addq $16, %rsp\n ret\n', ['balance']),
    ('frame pointer', X + ' pushq %rbp\n movq %rsp, %rbp\n subq $99, %rsp\n leave\n ret\n', []),
    ('red zone', X + ' movq %rdi, -120(%rsp)\n ret\n', []),
    ('below it', X + ' movq %rdi, -136(%rsp)\n ret\n', ['below']),
    ('stack in a loop', X + '1: subq $64, %rsp\n decl %edi\n jne 1b\n movq %rbp, %rsp\n ret\n', ['grows']),
    ('pages are touched', X + ' leaq -40960(%rsp), %r11\n1: subq $4096, %rsp\n orq $0, (%rsp)\n cmpq %r11, %rsp\n jne 1b\n addq $40960, %rsp\n ret\n', []),
    ('computed', X + ' pushq %rbp\n movq %rsp, %rbp\n subq %rdi, %rsp\n movq %rbp, %rsp\n popq %rbp\n ret\n', ['dynamic']),
    ('large', X + ' subq $100000, %rsp\n addq $100000, %rsp\n ret\n', ['frame']),
    ('gets', X + ' subq $8, %rsp\n call gets@PLT\n addq $8, %rsp\n ret\n', ['gets']),
    ('to a zero', X + '1: movb (%rsi), %al\n movb %al, (%rdi)\n incq %rsi\n incq %rdi\n testb %al, %al\n jne 1b\n ret\n', ['data']),
    ('counted', X + '1: movb (%rsi), %al\n movb %al, (%rdi)\n incq %rsi\n incq %rdi\n decl %edx\n jne 1b\n ret\n', []),
    ('result lost', X + ' subq $8, %rsp\n call close_it\n call fclose\n xorl %eax, %eax\n addq $8, %rsp\n ret\n', ['ignored']),
    ('result seen', X + ' subq $8, %rsp\n call fclose\n testl %eax, %eax\n sete %al\n addq $8, %rsp\n ret\n', []),
    ('last call', X + ' movq (%rdi), %rdi\n jmp fclose@PLT\n', ['passed']),
    ('passed on', X + ' pushq %rax\n call malloc\n movq %rax, %rdi\n popq %rax\n jmp use\n', []),
    ('behind a table', X + ' movl %edi, %edi\n leaq .T(%rip), %rcx\n movslq (%rcx,%rdi,4), %rax\n addq %rcx, %rax\n notrack jmp *%rax\n.L1: ret\n.L2: subq $8, %rsp\n ret\n .section .rodata\n.T: .long .L1-.T\n .long .L2-.T\n', ['balance']),
    ('malloc not looked at', X + ' subq $8, %rsp\n movl $9, %edi\n call malloc\n movb $0, (%rax)\n addq $8, %rsp\n ret\n', ['unseen']),
    ('malloc looked at', X + ' subq $8, %rsp\n movl $9, %edi\n call malloc\n testq %rax, %rax\n je 1f\n movb $0, (%rax)\n1: addq $8, %rsp\n ret\n', []),
    ('the kernel', X + ' movl $1, %eax\n syscall\n ret\n', ['kernel:write', 'passed']),
    ('the kernel, not asked', X + ' movl $1, %eax\n syscall\n movl $87, %eax\n syscall\n testq %rax, %rax\n js 1f\n1: xorl %eax, %eax\n ret\n', ['kernel:write', 'ignored', 'kernel:unlink']),
    ('by way of the GOT', X + ' subq $8, %rsp\n callq *fclose@GOTPCREL(%rip)\n xorl %eax, %eax\n addq $8, %rsp\n ret\n', ['ignored']),
    ('the second half', X + ' subq $8, %rsp\n call fopen\n movq %rax, %rdx\n xorl %eax, %eax\n addq $8, %rsp\n ret\n', ['passed']),
    ('two tables', X + ' leaq .T(%rip), %rcx\n movslq (%rcx,%rdi,4), %rax\n addq %rcx, %rax\n jmpq *%rax\n.L1: nop\n.L2: pushq %rbx\n leaq .U(%rip), %rcx\n movslq (%rcx,%rdi,4), %rax\n addq %rcx, %rax\n jmpq *%rax\n.L3: nop\n.L4: popq %rbx\n ret\n .section .rodata\n.T: .long .L1-.T\n .long .L2-.T\n.U: .long .L3-.U\n .long .L4-.U\n', []),
    ('it cannot fail', X + ' movl $39, %eax\n syscall\n movl $60, %eax\n syscall\n', ['kernel:getpid', 'kernel:exit']),
    ('macro', '.macro enter n=16\n subq $\\n, %rsp\n.endm\n.macro out n\n.if \\n > 8\n addq $\\n, %rsp\n.else\n popq %rax\n.endif\n.endm\n' + X + ' enter 24\n out 24\n enter\n out 8\n ret\n', ['balance']),
    ('repeat', X + '.rept 3\n pushq %rax\n.endr\n addq $24, %rsp\n ret\n', []),
    ('a list on the stack', X + ' subq $24, %rsp\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n movq %rsp, %rax\n2: movq (%rax), %rax\n cmpq %rax, %rsp\n je 3f\n incl %ecx\n incl %ecx\n incl %ecx\n incl %ecx\n incl %ecx\n incl %ecx\n incl %ecx\n jmp 2b\n3: addq $24, %rsp\n ret\n', []),
    ('an assertion', X + ' cmpl $7, %edi\n jg 1f\n ret\n1: pushq %rax\n call _Z11fancy_abortPKciS0_\n.globl g\ng: subq $8, %rsp\n addq $8, %rsp\n ret\n', []),
    ('computed in a loop', X + ' pushq %rbp\n movq %rsp, %rbp\n1: movq %rsp, %rdi\n subq %rax, %rdi\n movq %rdi, %rsp\n decl %ecx\n jne 1b\n movq %rbp, %rsp\n popq %rbp\n ret\n', ['dynamic']),
    ('arm fine', A + ' stp x29, x30, [sp, #-32]!\n mov x29, sp\n str x0, [sp, #16]\n ldp x29, x30, [sp], #32\n ret\n', []),
    ('arm 16 left', A + ' stp x29, x30, [sp, #-32]!\n ldp x29, x30, [sp], #16\n ret\n', ['balance']),
    ('arm large, fixed', A + ' mov x12, #34496\n movk x12, #0x1, lsl #16\n sub sp, sp, x12\n add sp, sp, x12\n ret\n', ['frame']),
    ('arm computed', A + ' mov x9, sp\n sub sp, sp, x0\n mov sp, x9\n ret\n', ['dynamic']),
    ('arm no red zone', A + ' str x0, [sp, #-16]\n ret\n', ['below']),
    ('macOS has one', MACH + ' str x0, [sp, #-16]\n ret\n', []),
    ('arm to a zero', A + '1: ldrb w2, [x1], #1\n strb w2, [x0], #1\n cbnz w2, 1b\n ret\n', ['data']),
    ('arm kernel', A + ' mov x8, #64\n svc #0\n ret\n', ['kernel:write', 'passed']),
    ('arm kernel, not asked', A + ' mov x8, #64\n svc #0\n mov x0, #0\n ret\n', ['kernel:write', 'ignored']),
    ('macOS kernel', MACH + ' mov x16, #4\n svc #0x80\n ret ; back\n', ['kernel:write', 'passed']),
    ('macOS asks the carry', MACH + ' mov x16, #4\n svc #0x80\n b.cs 1f\n mov x0, #0\n1: ret\n', ['kernel:write']),
    ('macOS does not', MACH + ' mov x16, #4\n svc #0x80\n mov x0, #0\n ret\n', ['kernel:write', 'ignored']),
    ('macOS result lost', MACH + ' stp x29, x30, [sp, #-16]!\n bl _fclose\n mov w0, #0\n ldp x29, x30, [sp], #16\n ret\n', ['ignored']),
    ('a message with %e', MACH + ' stp x29, x30, [sp, #-16]!\n bl _fclose\n mov w0, #0\nLBB0_4: ; %execfn.exit\n ldp x29, x30, [sp], #16\n ret\n .section __TEXT,__cstring\nl_.str: .asciz "failed: %e %r"\n', ['ignored']),
    ('the red zone', X + ' movq %rdi, -8(%rsp)\n ret\n', []),
    ('Windows has no red zone', WIN + ' movq %rcx, -8(%rsp)\n ret\n', ['below']),
    ('Windows: the home of the arguments', WIN + ' movq %rcx, 8(%rsp)\n subq $40, %rsp\n addq $40, %rsp\n ret\n', []),
    ('needs cpp', '#ifdef X\n' + X + ' ret\n#endif\n', ['problem'])]


def found(rows):
    return [r[0] + (':' + re.search(r'`(\w+)`', r[3])[1] if r[0] == 'kernel' else '') for r in rows]


with tempfile.TemporaryDirectory() as d:
    exe = os.path.join(d, 'asm_main')
    subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++20', '-O1', os.path.join(HERE, 'asm_main.cpp'), '-o', exe], check=True)
    for what, text, want in CASES:
        p = os.path.join(d, 'x.s')
        with open(p, 'w') as f:
            f.write(text)
        r = subprocess.run([exe, '--all', '--tsv', p], capture_output=True, text=True)
        rows = [l.split('\t') for l in r.stdout.splitlines()]
        assert r.returncode in (0, 1) and found([x for x in rows if x[0] not in ('self', 'data-reads')]) == want, (what, r)
    with open(p, 'w') as f:                                                                  # for people
        f.write('.file 1 "io.cpp"\n.text\n.globl _ZN4lean5guardD2Ev\n_ZN4leanL19io_handle_finalizerEPv:\n .loc 1 108 1\n jmp fclose@PLT\n_ZN4lean5guardD2Ev:\n call write\n xorl %eax, %eax\n subq $8, %rsp\n ret\n')
    r = subprocess.run([exe, p], capture_output=True, text=True)
    for want in ('io.cpp:108: warning: result lost: fclose() in lean::io_handle_finalizer()\n', 'If the disk is full', 'Fix: check the result', ' error: stack pointer not restored in lean::guard::~guard()\n', '1 error, 2 warnings, 0 notes'):
        assert want in r.stdout, (want, r.stdout)
    assert r.returncode == 1 and r.stdout.index('error') < r.stdout.index('warning')
    r = subprocess.run([exe, '--game', '--art', os.path.join(d, 'art.txt'), p], capture_output=True, text=True)      # the train
    with open(os.path.join(d, 'art.txt')) as f:
        art = f.read()
    assert r.stdout == art and art.count('<@.@>') == 3 and '"I snuck 3 dark elves aboard."' in art and max(map(len, art.splitlines())) <= 65, art
    assert art.index('stack pointer not restored in\nlean::guard') < art.index('Fix: check the result') and '\n\n ' in art, art
    r = subprocess.run([exe, '--game', '--log', '-'], input='a.c:3:5: warning: `gets` has no limit: use fgets [-Wplugin-safe]\n  3 | x\nb.c:1:1: warning: other [-Wall]\n', capture_output=True, text=True)
    assert 'a.c:3: warning: gets has no limit: use fgets.' in r.stdout and '"I snuck 1 dark elf aboard."' in r.stdout and 'other' not in r.stdout, r.stdout
    with open(p, 'w') as f:                                                                  # rust's names
        f.write('.globl _RNvXs11_NtNtCscqcyc8RDWMq_5gimli4read4lineINtB6_9FileEntryNtNtCs1_4core3fmt5ErrorENtNtCs1_4core5clone5Clone5clone\n.globl _Rubbish\n.text\n_RNvNtCs68t2xpLHO2J_4core9panicking9panic_fmt:\n pushq %rax\n ret\n_RNvXs11_NtNtCscqcyc8RDWMq_5gimli4read4lineINtB6_9FileEntryNtNtCs1_4core3fmt5ErrorENtNtCs1_4core5clone5Clone5clone:\n pushq %rax\n ret\n_Rubbish:\n pushq %rax\n ret\n')
    r = subprocess.run([exe, p], capture_output=True, text=True)
    assert all(f'not restored in {w}()' in r.stdout for w in ('core::panicking::panic_fmt', 'gimli::read::line::FileEntry::clone', '_Rubbish')), r.stdout
    print(len(CASES), 'cases')
    # what z3 can prove: of the same function with a good and a bad limit, by three compilers
    GOOD, SIGNED, NONE = 'void f(unsigned n) { if (n > 1000) return; use(__builtin_alloca(n)); }', 'void f(int n) { if (n > 1000) return; use(__builtin_alloca(n)); }', 'void f(unsigned long n) { use(__builtin_alloca(n)); }'
    SWITCH = 'void f(unsigned a, unsigned n) { switch (n) { case 0: n = 5; break; case 1: n = a; break; case 2: n = 70; break; case 3: n = a & 63; break; case 4: n = 9; break; case 5: n = a & 7; break; default: n = 1; } use(malloc(n)); }'
    PROOFS = [('a limit', GOOD, 1), ('below zero', SIGNED, 0), ('no limit', NONE, 0), ('behind a table', SWITCH.replace('n = a;', 'n = a & 99;'), 1), ('behind a table, one bad', SWITCH, 0),
              ('heap', 'void f(unsigned long n) { if (n > 4096) return; use(malloc(n * 16)); }', 1), ('32 bits wrap', 'void f(unsigned n) { if (n * 4u > 4096u) return; use(malloc(4ul * n)); }', 0),
              ('calloc', 'void f(unsigned long a, unsigned long b) { if (a > 64 || b > 64) return; use(calloc(a, b)); }', 1), ('kept in a loop', 'void f(int n) { while (n--) use(malloc(16)); }', 0),
              ('given back', 'void f(int n) { while (n--) { void *p = malloc(16); use(p); free(p); } }', 1), ('deep', 'int g(int n) { return n ? g(n - 1) * n + 1 : 1; } void f(int n) { use(malloc(g(n) & 15)); }', None)]
    cc = [['gcc'], ['clang'], ['clang', '--target=aarch64-linux-gnu'], ['clang', '--target=arm64-apple-macos13'], ['aarch64-linux-gnu-gcc'],
          ['x86_64-w64-mingw32-gcc'], ['clang', '--target=x86_64-w64-mingw32'], ['clang', '--target=x86_64-pc-windows-msvc']]      # Windows: rcx rdx r8 r9, and ___chkstk_ms before the alloca
    if platform.system() == 'Darwin':
        cc = [['cc', '-arch', 'arm64'], ['cc', '-arch', 'x86_64']]
    if shutil.which('z3'):
        did = 0
        for c in cc:
            if not shutil.which(c[0]):
                continue
            for what, text, want in PROOFS:
                text = 'void *malloc(unsigned long), *calloc(unsigned long, unsigned long); void free(void *), use(void *);\n' + text
                if 'mingw' in c[-1] or 'windows' in c[-1]:                                    # where a long has 32 bits
                    text = text.replace('unsigned long', 'unsigned long long').replace('4ul', '4ull')
                with open(os.path.join(d, 'z.c'), 'w') as f:
                    f.write(text)
                subprocess.run([*c, '-O2', '-w', '-S', 'z.c', '-o', 'z.s'], cwd=d, check=True)
                r = subprocess.run([exe, '--prove', 'z.s'], cwd=d, capture_output=True, text=True)
                n, m = map(int, re.search(r'(\d+) of (\d+) uses of memory proved bounded', r.stdout).groups())
                assert m >= 1 and (want is None or (n == m) == bool(want)) and (n == m) == ('memory not proved bounded' not in r.stdout), (c, what, r.stdout)
                assert what != 'a limit' or 'in a loop' not in r.stdout, (c, r.stdout)                # the loop of a stack probe is not one of the program
                did += 1
        print(did, 'proofs')
        r = subprocess.run([exe, '--prove', 'z.s'], cwd=d, capture_output=True, text=True, env={**os.environ, 'KRAMPUS_SOLVER': 'no_such_solver'})
        assert r.returncode == 2 and 'is z3 installed?' in r.stderr, r
    ftlc = os.environ.get('FTLC_PLUGINS')
    if ftlc:
        ftlc = os.path.abspath(ftlc)
        for k, (n, says) in enumerate(((16, False), (8, True))):
            with open(os.path.join(d, 'y.s'), 'w') as f:
                f.write(CASES[1][1].replace('$8', f'${n}'))
            with open(os.path.join(d, 'y.cpp'), 'w') as f:
                f.write('__import("y.s");\nextern "C" int f(int);\nint main(int c, char**) { return c > 99 ? f(1) : 0; }\n' if k == 0 else '__import("y.s");\nint main() { return 0; }\n')
            r = subprocess.run([ftlc, 'y.cpp', '-o', 'y'], cwd=d, capture_output=True, text=True, env={**os.environ, 'FTLC_NOCACHE': '1'})
            assert ('y.s:8:2: warning: stack pointer not restored in f(). Leaves with the stack pointer 8 bytes below' in r.stderr) == says, r.stderr
            if '(x64-linux' in subprocess.run([ftlc, '--version'], capture_output=True, text=True).stdout and platform.system() == 'Linux':
                assert r.returncode == 0 and subprocess.run([os.path.join(d, 'y')]).returncode == 0, r.stderr
        print('ftlc')
