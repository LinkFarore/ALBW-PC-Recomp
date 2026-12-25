#!/usr/bin/env python3
"""Writes the game-function map that crash reports use.

    tools/make_function_map.py UNSTRIPPED_PROGRAM OUT_MAP

The recompiled game code is one C++ function per game function, named
Execute_<name>_<address> inside GeneratedWholeAot_<region>.  The released
program is stripped, so on a crash albw.log could only give host offsets
(albw.exe+0x...).  This map, made from the unstripped build and shipped next
to the program as albw-functions.map, lets the crash handler name the game
function each stack frame is in ("game function nnMain at 0x00100C90, usa").

Format (text, one entry per line, sorted by offset):
    albw-function-map 2 <offset of albw::InstallCrashHandler> <size of the code>
    <offset hex> - <region> <game address hex> <name>   a game function starts
    <offset hex> -                                       other code starts
    end <offset hex>                                     past the program's code
Numbers are hex; offsets are from the program's load address.  The first line
lets the handler check that the map belongs to the program that crashed (the
code size: SizeOfCode for Windows, the executable segment's size for Linux;
stripping changes neither); a map without its end line was cut short.
"""
import re
import subprocess
import sys

ANCHOR = '_ZN4albw19InstallCrashHandlerEv'
# GeneratedWholeAot_usa23Execute_nnMain_00100C90 (a length-prefixed name in the mangling)
GAME = re.compile(r'GeneratedWholeAot_(usa|eur|kor|jpn)(\d+)Execute_')


def tool(name):
    for candidate in (name + '-18', name):
        try:
            subprocess.run([candidate, '--version'], capture_output=True, check=True)
            return candidate
        except (OSError, subprocess.CalledProcessError):
            pass
    sys.exit(f'error: {name} not found')


def layout(program):
    """(base, code size, end of code): the address the offsets count from (the
    image base, or the lowest loaded address: 0 for a position-independent
    ELF), the size the handler checks, and the offset past the last code."""
    with open(program, 'rb') as f:
        magic = f.read(4)
    if magic[:2] == b'MZ':
        out = subprocess.run([tool('llvm-objdump'), '-p', program], capture_output=True, text=True,
                             check=True).stdout
        base = re.search(r'ImageBase\s+([0-9a-fA-F]+)', out)
        size = re.search(r'SizeOfCode\s+([0-9a-fA-F]+)', out)
        if not base or not size:
            sys.exit('error: no ImageBase or SizeOfCode in ' + program)
        heads = subprocess.run([tool('llvm-objdump'), '-h', program], capture_output=True, text=True,
                               check=True).stdout
        end = 0
        for line in heads.splitlines():
            f = line.split()
            if len(f) >= 5 and f[1] == '.text':
                end = int(f[3], 16) - int(base.group(1), 16) + int(f[2], 16)
        if not end:
            sys.exit('error: no .text section in ' + program)
        return int(base.group(1), 16), int(size.group(1), 16), end
    if magic == b'\x7fELF':
        out = subprocess.run([tool('llvm-readelf'), '-lW', program], capture_output=True, text=True,
                             check=True).stdout
        loads = [line.split() for line in out.splitlines() if line.split()[:1] == ['LOAD']]
        if not loads:
            sys.exit('error: no LOAD segment in ' + program)
        base = min(int(f[2], 16) for f in loads)
        code = [f for f in loads if 'E' in f[6:-1]]
        if len(code) != 1:
            sys.exit('error: expected one executable LOAD segment in ' + program)
        vaddr, memsz = int(code[0][2], 16), int(code[0][5], 16)
        return base, memsz, vaddr - base + memsz
    sys.exit('error: not a PE or ELF program: ' + program)


def game_function(mangled):
    """(region, address, name) for a symbol inside a game function, else None."""
    m = GAME.search(mangled)
    if not m:
        return None
    length = int(m.group(2))
    start = m.start() + len('GeneratedWholeAot_') + 3 + len(m.group(2))
    ident = mangled[start:start + length]  # Execute_<name>_<8 hex digits>
    parts = re.fullmatch(r'Execute_(.*)_([0-9A-F]{8})', ident)
    if not parts:
        return None
    return m.group(1), int(parts.group(2), 16), parts.group(1) or 'sub'


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    program, out_path = sys.argv[1], sys.argv[2]
    base, code_size, code_end = layout(program)
    nm = subprocess.run([tool('llvm-nm'), '--defined-only', program], capture_output=True, text=True,
                        check=True).stdout
    anchor = None
    entries = []  # (offset, key) where key is None for other code
    for line in nm.splitlines():
        fields = line.split()
        # Text symbols, weak and inline ones too (out-of-line copies of inline functions).
        if len(fields) != 3 or fields[1] not in ('t', 'T', 'W', 'w', 'i'):
            continue
        address = int(fields[0], 16)
        if address < base:
            continue
        offset = address - base
        if fields[2] == ANCHOR:
            anchor = offset
        entries.append((offset, game_function(fields[2])))
    if anchor is None:
        sys.exit('error: ' + ANCHOR + ' not found: is the program stripped?')
    # A game function's own symbol and its helpers share a key; aliases at one
    # address prefer the game function.
    entries.sort(key=lambda e: (e[0], e[1] is None))
    lines = [f'albw-function-map 2 {anchor:x} {code_size:x}']
    previous_offset, previous_key = None, object()
    games = 0
    for offset, key in entries:
        if offset == previous_offset:
            continue
        previous_offset = offset
        if key == previous_key:
            continue
        previous_key = key
        if key is None:
            lines.append(f'{offset:x} -')
        else:
            region, address, name = key
            lines.append(f'{offset:x} - {region} {address:08x} {name}')
            games += 1
    lines.append(f'end {max(code_end, (previous_offset or 0) + 1):x}')
    with open(out_path, 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    print(f'{out_path}: {games} game-function ranges, {len(lines) - 1} entries')


if __name__ == '__main__':
    main()
