#!/usr/bin/env python3
"""Intake for a *decrypted* 3DS .cci: verify, then extract exheader, code.bin and RomFS.

No console keys are used or needed; encrypted dumps are rejected.
usage: intake.py ROM.cci OUTDIR
"""
import hashlib, json, os, struct, sys

from pyctr.type.exefs import decompress_code  # pure decompressor, needs no keys

MU = 0x200  # media unit


def sha1_file(path):
    h = hashlib.sha1()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 22), b''):
            h.update(chunk)
    return h.hexdigest()


def read_at(f, off, n):
    f.seek(off)
    return f.read(n)


def u32(b, o): return struct.unpack_from('<I', b, o)[0]
def u64(b, o): return struct.unpack_from('<Q', b, o)[0]


def extract_romfs(f, base, out_root):
    ivfc = read_at(f, base, 0x60)
    assert ivfc[:4] == b'IVFC', ivfc[:4]
    master_size = u32(ivfc, 0x08)
    l3_bs = 1 << u32(ivfc, 0x4C)
    l3 = base + ((0x60 + master_size + l3_bs - 1) // l3_bs) * l3_bs
    h = read_at(f, l3, 0x28)
    dmeta_off, dmeta_size = u32(h, 0x0C), u32(h, 0x10)
    fmeta_off, fmeta_size = u32(h, 0x1C), u32(h, 0x20)
    data_off = u32(h, 0x24)
    dmeta = read_at(f, l3 + dmeta_off, dmeta_size)
    fmeta = read_at(f, l3 + fmeta_off, fmeta_size)
    stats = {'files': 0, 'bytes': 0}

    def name_at(meta, o, base_len):
        n = u32(meta, o + base_len - 4)
        return meta[o + base_len:o + base_len + n].decode('utf-16le')

    def walk_dir(doff, path):
        os.makedirs(path, exist_ok=True)
        foff = u32(dmeta, doff + 0x0C)
        while foff != 0xFFFFFFFF:
            name = name_at(fmeta, foff, 0x20)
            doff_data, size = u64(fmeta, foff + 0x08), u64(fmeta, foff + 0x10)
            f.seek(l3 + data_off + doff_data)
            with open(os.path.join(path, name), 'wb') as o:
                left = size
                while left:
                    chunk = f.read(min(left, 1 << 22)); o.write(chunk); left -= len(chunk)
            stats['files'] += 1; stats['bytes'] += size
            foff = u32(fmeta, foff + 0x04)
        coff = u32(dmeta, doff + 0x08)
        while coff != 0xFFFFFFFF:
            walk_dir(coff, os.path.join(path, name_at(dmeta, coff, 0x18)))
            coff = u32(dmeta, coff + 0x04)

    walk_dir(0, out_root)
    return stats


def main():
    rom, outdir = sys.argv[1], sys.argv[2]
    os.makedirs(outdir, exist_ok=True)
    info = {'rom_size': os.path.getsize(rom), 'rom_sha1': sha1_file(rom)}
    f = open(rom, 'rb')
    hdr = read_at(f, 0, 0x200)
    assert hdr[0x100:0x104] == b'NCSD', 'not a CCI'
    info['media_id'] = hdr[0x108:0x110][::-1].hex()
    base = u32(hdr, 0x120) * MU
    n = read_at(f, base, 0x200)
    assert n[0x100:0x104] == b'NCCH'
    if not n[0x18F] & 4:
        sys.exit('encrypted NCCH: decrypt the dump on your own console first')
    info['program_id'] = n[0x118:0x120][::-1].hex()
    info['product_code'] = n[0x150:0x160].rstrip(b'\0').decode()

    exh = read_at(f, base + 0x200, 0x800)
    open(os.path.join(outdir, 'exheader.bin'), 'wb').write(exh)
    info['title'] = exh[0:8].rstrip(b'\0').decode()
    compressed = bool(exh[0x0D] & 1)
    info['remaster_version'] = struct.unpack_from('<H', exh, 0x0E)[0]
    info['text'] = [hex(u32(exh, 0x10)), u32(exh, 0x18)]
    info['rodata'] = [hex(u32(exh, 0x20)), u32(exh, 0x28)]
    info['data'] = [hex(u32(exh, 0x30)), u32(exh, 0x38)]
    info['bss_size'] = u32(exh, 0x3C)
    info['stack_size'] = u32(exh, 0x1C)
    deps = []
    for i in range(48):
        tid = u64(exh, 0x40 + 8 * i)
        if tid: deps.append('%016x' % tid)
    info['dependencies'] = deps

    exefs = base + u32(n, 0x1A0) * MU
    eh = read_at(f, exefs, 0x200)
    entries = {}
    for i in range(10):
        name = eh[i * 16:i * 16 + 8].rstrip(b'\0').decode()
        if name:
            entries[name] = (u32(eh, i * 16 + 8), u32(eh, i * 16 + 12))
    info['exefs'] = {k: v[1] for k, v in entries.items()}
    for name, (o, s) in entries.items():
        data = read_at(f, exefs + 0x200 + o, s)
        if name == '.code':
            if compressed:
                data = decompress_code(data)
            info['code_size'] = len(data)
            info['code_sha1'] = hashlib.sha1(data).hexdigest()
            open(os.path.join(outdir, 'code.bin'), 'wb').write(data)
        else:
            open(os.path.join(outdir, 'exefs_' + name), 'wb').write(data)

    romfs_off = u32(n, 0x1B0) * MU
    if romfs_off:
        st = extract_romfs(f, base + romfs_off, os.path.join(outdir, 'romfs'))
        info['romfs_files'] = st['files']; info['romfs_bytes'] = st['bytes']
    json.dump(info, open(os.path.join(outdir, 'intake.json'), 'w'), indent=1)
    print(json.dumps(info, indent=1))


if __name__ == '__main__':
    main()
