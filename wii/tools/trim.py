"""Make the generated C small enough for a Wii.

    python -I trim.py <game elf> <gen folder> <out folder> [keep.txt]

The recompiler gives every label inside a function an entry of its own, in case some computed
jump lands there: over 100,000 of them, and each costs code and stops the compiler keeping
registers across it. Here only those that something can name are kept: other generated code, a
word anywhere in the program's image, or keep.txt. A jump to one left out is reported by
address when it happens (see dispatch_wii.c), and keep.txt is where it then goes.

Also gives each file only the declarations it uses, which halves the compile time.
"""
import os
import re
import struct
import sys

elf, gen, out = sys.argv[1:4]
keep = set()
if len(sys.argv) > 4 and os.path.exists(sys.argv[4]):
    for line in open(sys.argv[4]):
        line = line.split('#')[0].strip()
        if line:
            keep.add(int(line, 16))

image = open(elf, 'rb').read()
phoff, = struct.unpack_from('<I', image, 28)
offset, vaddr, _, filesz = struct.unpack_from('<4I', image, phoff + 4)
words = set(struct.unpack_from('<%dI' % (filesz // 4), image, offset))

names = sorted(n for n in os.listdir(gen) if re.fullmatch(r'diva_funcs_\d+\.c', n))
text = {n: open(os.path.join(gen, n)).read() for n in names}
imports = open(os.path.join(gen, 'diva_imports.c')).read()

THUNK = re.compile(r'^void psp_at_([0-9A-F]{8})\(void\) \{ psp_body_[0-9A-F]{8}\(0x[0-9A-F]{8}u\); \}\n', re.M)
interior = set()
used = set(keep)
for s in text.values():
    interior.update(int(a, 16) for a in THUNK.findall(s))
    body = THUNK.sub('', s)
    used.update(int(a, 16) for a in re.findall(r'psp_at_([0-9A-F]{8})\(\)', body))
    used.update(int(a, 16) for a in re.findall(r'psp_dispatch\(0x([0-9A-F]{8})u\)', body))
kept = interior & (used | words)

ENTRY = re.compile(r'    switch \(_entry\) \{\n((?:    case 0x[0-9A-F]{8}u: goto L_[0-9A-F]{8};\n)+)    default: break;\n    \}\n')
FUNC = re.compile(r'^void psp_func_([0-9A-F]{8})\(void\)', re.M)
functions = set()
for s in text.values():
    functions.update(int(a, 16) for a in FUNC.findall(s))


def entry(m):
    cases = [c for c in m.group(1).splitlines(True) if (a := int(c.split('0x')[1][:8], 16)) in kept or a in functions]
    if len(cases) == 1:
        return '    ' + cases[0].split(': ')[1]
    return '    switch (_entry) {\n' + ''.join(cases) + '    default: __builtin_unreachable();\n    }\n'


HEAD = '#include "wii_gen.h"\n'
COMMENT = re.compile(r'/\*.*?\*/', re.S)
os.makedirs(out, exist_ok=True)


def write(name, s):
    path = os.path.join(out, name)
    if os.path.exists(path) and open(path).read() == s:
        return
    open(path, 'w', newline='\n').write(s)


def finish(s):
    s = COMMENT.sub('', s).replace('#include "diva_funcs.h"\n', '')
    s = re.sub(r'\n\s*;?(?=\n)', '', s)
    calls = set(re.findall(r'\b(psp_(?:func|at|import)_[0-9A-F]{8})\(', s))
    return HEAD + ''.join('void %s(void);\n' % c for c in sorted(calls)) + s


for n in names:
    s = THUNK.sub(lambda m: m.group(0) if int(m.group(1), 16) in kept else '', text[n])
    write(n, finish(ENTRY.sub(entry, s)))
write('diva_imports.c', finish(imports))

rows = [(a, 'psp_func_%08X' % a) for a in functions] + [(a, 'psp_at_%08X' % a) for a in kept - functions]
for a in re.findall(r'^void psp_import_([0-9A-F]{8})\(void\)', imports, re.M):
    if int(a, 16) not in functions:
        rows.append((int(a, 16), 'psp_import_' + a))
rows.sort()
write('diva_table.c', HEAD + ''.join('void %s(void);\n' % f for _, f in rows) +
      'const wii_entry wii_table[] = {\n' + ''.join('{0x%08Xu,%s},\n' % r for r in rows) +
      '};\nconst uint32_t wii_table_count = %d;\n' % len(rows))

defs = set(re.findall(r'^#define (r_\w+)\s+psp_cpu\.r\[(\d+)\]', open(os.path.join(gen, 'diva_funcs.h')).read(), re.M))
write('diva_regs.h', ''.join('#define %s psp_cpu.r[%s]\n' % d for d in sorted(defs, key=lambda d: int(d[1]))))
print('%d functions, %d of %d interior entries kept' % (len(functions), len(kept), len(interior)))
