"""Lift the user's own GOG Resident Evil (1996 PC) exe, ResidentEvil.exe, to C with pcrecomp.

Usage: python tools/lift.py [game_dir]
  game_dir     default: C:/Program Files/GOG Galaxy/Games/Resident Evil

pcrecomp: this project's own patched copy in build/pcrecomp, made by tools/pcrecomp.sh from the
checkout in dev-tools/pcrecomp (PCRECOMP overrides it); the checkout is left as it is.

Writes gen/re1/pe.json, functions.json, import_stubs.c and c/*.c (git-ignored: the output is
derived from the game and is never committed or shared). Run it with a Python that has capstone
and pefile, e.g. ../re2-recomp/.venv/Scripts/python.exe tools/lift.py
"""
import hashlib
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = sys.argv[1] if len(sys.argv) > 1 else r'C:/Program Files/GOG Galaxy/Games/Resident Evil'
# The GOG build this project was checked against (docs/feasibility.md). Its last section,
# .data2, reserves 64 MB with no bytes in the file.
GOG_SIZE_OF_IMAGE = 0x49B2000
# Functions reached only through pointer tables in the game's data, which pcrecomp's scan
# misses (patches/pcrecomp-0005-lift-seeds.patch adds --seed).
SEEDS = []
# Lifted functions the host replaces (runtime/host): their lifted bodies are renamed
# sub_XXXXXXXX_lifted, so the host's function of the plain name gets every call, jump and
# dispatch-table entry. The game's task switcher swaps stacks (runtime/host/re1_task.c);
# the player's update gets the quick turn first (runtime/host/re1_features.c).
REPLACED = [0x47575C, 0x47577C, 0x47579C, 0x4757A8, 0x494D90, 0x411E00]


def find_bash():
    for c in (r'C:/Program Files/Git/bin/bash.exe', r'C:/Program Files/Git/usr/bin/bash.exe', 'bash', 'sh'):
        if os.path.isabs(c) and not os.path.isfile(c):
            continue
        return c
    return 'sh'


def main():
    exe = os.path.join(GAME, 'ResidentEvil.exe')
    data = open(exe, 'rb').read()
    pe = int.from_bytes(data[0x3C:0x40], 'little')
    size_of_image = int.from_bytes(data[pe + 0x50:pe + 0x54], 'little')
    print(f'{exe}\n  sha256 {hashlib.sha256(data).hexdigest()}  SizeOfImage {size_of_image:#x}')
    if data[:2] != b'MZ' or int.from_bytes(data[pe + 4:pe + 6], 'little') != 0x14C:
        sys.exit('Not a 32-bit Windows exe.')
    if size_of_image != GOG_SIZE_OF_IMAGE:
        sys.exit('Not the GOG build this project supports.')
    pcrecomp = subprocess.run([find_bash(), os.path.join(HERE, 'tools', 'pcrecomp.sh')],
                              check=True, capture_output=True, text=True).stdout.strip().splitlines()[-1]
    gen = os.path.join(HERE, 'gen', 're1')
    os.makedirs(gen, exist_ok=True)
    # The app's setup screen will only accept this exact exe (the build's library is made from it).
    with open(os.path.join(gen, 'exe.sha256'), 'w') as f:
        f.write(hashlib.sha256(data).hexdigest() + '\n')
    subprocess.run([sys.executable, '-m', 'tools', exe, '--all',
                    '--output', os.path.join(gen, 'c'),
                    '--pe-json', os.path.join(gen, 'pe.json'),
                    '--functions-json', os.path.join(gen, 'functions.json'),
                    '--stubs', os.path.join(gen, 'import_stubs.c')]
                   + [a for va in SEEDS for a in ('--seed', f'{va:x}')],
                   cwd=pcrecomp, check=True)
    cdir = os.path.join(gen, 'c')
    todo = {f'void sub_{va:08X}(void) {{': f'void sub_{va:08X}_lifted(void) {{' for va in REPLACED}
    for name in sorted(os.listdir(cdir)):
        if not name.endswith('.c'):
            continue
        path = os.path.join(cdir, name)
        src = open(path, 'rb').read().decode('utf-8', 'surrogateescape')
        hit = [k for k in todo if k in src]
        for k in hit:
            src = src.replace(k, todo.pop(k))
        # A body that jumps into one (0x4201F9 `jmp 47577Ch`) may have taken its blocks in as
        # its own: those jumps go to the host's instead.
        # A function's own body keeps its jumps to its own entry.
        jumps = 0
        parts = src.split('\nvoid sub_')
        for n, part in enumerate(parts):
            for va in REPLACED:
                g = f'goto L_{va:08X};'
                if n and part.startswith(f'{va:08X}_lifted(void) {{') or g not in part:
                    continue
                jumps += part.count(g)
                part = part.replace(g, f'RECOMP_ITAIL(0x{va:08X}u); return; /* the host replaces it */')
            parts[n] = part
        src = '\nvoid sub_'.join(parts)
        if hit or jumps:
            open(path, 'wb').write(src.encode('utf-8', 'surrogateescape'))
    if todo:
        sys.exit(f'not lifted, so not replaced: {", ".join(todo)}')
    print(f'replaced by the host: {", ".join(f"{va:06X}" for va in REPLACED)}')


if __name__ == '__main__':
    main()
