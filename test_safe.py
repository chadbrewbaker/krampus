"""plugins/krampus/safe.cpp. AI-assisted (Claude), human review required.

    FTLC_PLUGINS=./ftlc-plugins python3 plugins/krampus/test_safe.py          (built with #include "krampus/safe.cpp" in ftlc_plugins.inc)
"""
import os
import re
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FTLC = os.path.abspath(os.environ.get('FTLC_PLUGINS', os.path.join(HERE, '..', '..', 'ftlc-plugins')))
BAD = """#include <stdio.h>
#include <string.h>
struct Big { char x[40000]; };
int even(int n);
int odd(int n) { return n ? even(n - 1) : 0; }
int even(int n) { return n ? odd(n - 1) : 1; }
int fact(int n) { return n ? n * fact(n - 1) : 1; }
int big(struct Big b) { return b.x[3]; }
int main(int c, char **v) {
    char b[64]; static struct Big g;
    strcpy(b, v[0]);
    sprintf(b + 1, "%d", c);
    char *t = (char *)__builtin_alloca(c * 100);
    strcat(t, b);
    return odd(c) + big(g) + fact(c);
}
"""
WANT = {(8, 'b'), (11, 'strcpy'), (12, 'sprintf'), (13, '__builtin_alloca'), (14, 'strcat'), (4, 'even'), (7, 'fact')}
GOOD = """#include <stdio.h>
#include <string.h>
int sum(const char *p, int n) { int s = 0; for (int i = 0; i < n; i++) s += p[i]; return s; }
int main(int c, char **v) { char b[64]; snprintf(b, sizeof b, "%s", v[0]); memcpy(b, "abc", 4); return sum(b, c) & 0; }
"""


LOST = """#include <stdio.h>
#include <unistd.h>
#define SHUT(f) (void)fclose(f)
/* fclose(x); */
int keep(FILE *f) { return fclose(f); }
int main(int c, char **v) {
    FILE *f = fopen(v[0], "r"); // it's here
    char b[8];
    if (!f) return 1;
    fread(b, 1, 8, f);
    if (c > 1) write(1, "a;b)", 4);
    else
        /* why */ rename("a",
               "b");
    (void)ftruncate(0, 3);
    switch (c) { case 9: fflush(f); }
    int r = c > 5 ? fclose(f) : fflush(f);
    if (fseek(f, 0, 0)) return 2;
    SHUT(f);
    return r & 0;
}
"""


def warnings(d, name, text, objects=False):
    with open(os.path.join(d, name), 'w') as f:
        f.write(text)
    src = [name, os.path.join(HERE, 'on.cpp')]
    if objects:
        for k, s in enumerate(src):
            subprocess.run([FTLC, '-c', s, '-o', f'{k}.o'], cwd=d, check=True, capture_output=True)
        src = ['0.o', '1.o']
    r = subprocess.run([FTLC, *src, '-o', 'out'], cwd=d, capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    return {(int(a), b) for a, b in re.findall(name.replace('.', r'\.') + r':(\d+):\d+: warning: [^`\n]*`([^`]+)`.*\[-Wplugin-safe\]', r.stderr)}, r.stderr


with tempfile.TemporaryDirectory() as d:
    for lang in ('c', 'cpp'):
        for objects in (False, True):
            got, err = warnings(d, 'bad.' + lang, BAD, objects)
            assert got == WANT, (lang, objects, got ^ WANT, err)
        assert '(here 64 bytes)' in err and '`even` can reach itself by `odd`' in err, err
        got, err = warnings(d, 'lost.' + lang, LOST if lang == 'c' else LOST.replace(' fflush(f); }', ' ::fflush(f); }').replace('    fread', '    std::fread'), objects)
        assert got == {(10, 'fread'), (11, 'write'), (13, 'rename'), (16, 'fflush')} and 'A full disk' in err, err
        assert warnings(d, 'good.' + lang, GOOD)[0] == set()
print('ok')
