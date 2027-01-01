#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""collect.py TREE APP FTLC [MODULE..]: puts a program and all that it needs of this computer's system into a directory.

That is what it is linked with, and what SDL and Mesa open by name. Of what is only linked and never called, such as 150 MB of
LLVM that Mesa has for computers without a GPU, a stand-in takes the place: a small library with the same names.
"""
import os, re, shutil, subprocess, sys, glob

tree, app, ftlc, modules = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
lib = '/usr/lib/x86_64-linux-gnu/'
kept = ['libSDL2-2.0.so.0', 'libEGL_mesa.so.0', 'libgbm.so.1', 'gbm/dri_gbm.so'] + [os.path.basename(p) for p in glob.glob(lib + 'libgallium-*.so')]
never = '''libpulse.so.0 libX11.so.6 libXext.so.6 libXcursor.so.1 libXi.so.6 libXfixes.so.3 libXrandr.so.2 libXss.so.1 libX11-xcb.so.1 libxcb.so.1
    libxcb-randr.so.0 libxcb-xfixes.so.0 libxcb-shm.so.0 libxcb-dri3.so.0 libxcb-present.so.0 libxcb-sync.so.1 libwayland-egl.so.1 libwayland-client.so.0
    libwayland-cursor.so.0 libwayland-server.so.0 libxkbcommon.so.0 libdecor-0.so.0'''.split()

def out(*a): return subprocess.run(a, capture_output=True, text=True).stdout
def needed(p): return re.findall(r'\(NEEDED\).*\[(.*)\]', out('readelf', '-dW', p))
def symbols(p, undefined):
    found = {}
    for l in out('readelf', '-W', '--dyn-syms', p).splitlines():
        f = l.split()
        if len(f) > 7 and (f[6] == 'UND') == undefined: found[f[7].split('@')[0]] = (f[3], f[2])
    return found
never += [n for k in kept for n in needed(lib + k) if re.match(r'libLLVM|libz3', n)]

asked = {}
for k in kept: asked.update(symbols(os.path.realpath(lib + k), True))
fake = os.path.join(tree, '..', 'stand-ins'); os.makedirs(fake, exist_ok=True)
for n in never:
    if not os.path.exists(lib + n) or os.path.exists(f'{fake}/{n}'): continue
    have, mark = symbols(os.path.realpath(lib + n), False), '__attribute__((visibility("default"))) '
    c = ['void abort(void); long write(int, const void*, unsigned long);',
         'static void die(const char* s) { unsigned long n = 0; while (s[n]) n++; write(2, s, n); write(2, " is only a stand-in\\n", 20); abort(); }', mark + 'int stand_in;']
    for s in sorted(set(have) & set(asked)):
        if not re.match(r'^\w+$', s): continue
        c.append(mark + (f'long {s}[{max(1, int(have[s][1], 0) // 8 + 1)}] = {{0}};' if have[s][0] == 'OBJECT' else
                         f'long {s}(void) {{ return 1; }}' if re.match(r'LLVM(IsMultithreaded|LinkIn|Initialize)', s) else f'void {s}(void) {{ die("{s}"); }}'))
    open(f'{fake}/stand-in.c', 'w').write('\n'.join(c) + '\n')
    subprocess.run([ftlc, '-w', '-Os', '-shared', '-fvisibility=hidden', '-Wl,-soname,' + n, f'{fake}/stand-in.c', '-o', f'{fake}/{n}'], check=True)
    os.remove(f'{fake}/stand-in.c')

def place(n): return f'{fake}/{n}' if os.path.exists(f'{fake}/{n}') else lib + n if os.path.exists(lib + n) else None
todo, seen = kept + ['libGLESv2.so.2', 'libEGL.so.1', 'libdrm.so.2', 'libudev.so.1'] + needed(app), set()
os.makedirs(tree + lib + 'gbm', exist_ok=True)
while todo:
    n = todo.pop()
    if n in seen or n.startswith('ld-linux'): continue
    seen.add(n); p = place(n)
    if not p: sys.exit(f'collect.py: there is no {n}')
    shutil.copy(os.path.realpath(p), tree + lib + n); todo += needed(os.path.realpath(p))
os.makedirs(tree + '/usr/lib64', exist_ok=True); shutil.copy('/lib64/ld-linux-x86-64.so.2', tree + '/usr/lib64/')
vendor = '/usr/share/glvnd/egl_vendor.d/'; os.makedirs(tree + vendor, exist_ok=True); shutil.copy(vendor + '50_mesa.json', tree + vendor)
for a, b in (('lib', 'usr/lib'), ('lib64', 'usr/lib64'), ('bin', 'usr/bin')):
    if not os.path.lexists(f'{tree}/{a}'): os.symlink(b, f'{tree}/{a}')
for d in 'usr/bin m dev proc sys tmp etc'.split(): os.makedirs(f'{tree}/{d}', exist_ok=True)
shutil.copy(app, tree + '/usr/bin/app')
# The drivers, each after those it needs
with open(tree + '/modules.txt', 'w') as f:
    done = set()
    for m in modules:
        for l in out('/sbin/modprobe', '-S', os.uname().release, '--show-depends', m).splitlines():
            p = l.split()
            if p[0] != 'insmod' or p[1] in done: continue
            done.add(p[1]); n = '/m/' + os.path.basename(p[1]).split('.ko')[0]
            tool = {'.zst': ['zstd', '-qdc'], '.xz': ['xz', '-dc'], '.gz': ['gzip', '-dc']}.get(os.path.splitext(p[1])[1], ['cat'])
            open(tree + n, 'wb').write(subprocess.run(tool + [p[1]], capture_output=True).stdout); f.write(n + '\n')
print(f'{len(seen)} libraries, {len(done)} drivers, {sum(os.path.getsize(os.path.join(d, x)) for d, _, fs in os.walk(tree) for x in fs if not os.path.islink(os.path.join(d, x))) / 1e6:.0f} MB')
