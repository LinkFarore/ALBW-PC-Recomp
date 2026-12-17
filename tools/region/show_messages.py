#!/usr/bin/env python3
"""Print messages by label from the game's text archives (development aid).

    python3 tools/region/show_messages.py ROMFS_DIR FOLDER LABEL [LABEL...]

FOLDER is a text folder such as EU_German.  Reads every *.szs there (Yaz0 SARC
of MSBT files) and prints each label's text with control codes shown as {..}.
"""
import struct
import sys
from pathlib import Path


def yaz0(d: bytes) -> bytes:
    size = struct.unpack_from(">I", d, 4)[0]
    out = bytearray()
    i = 16
    while len(out) < size:
        code = d[i]; i += 1
        for bit in range(7, -1, -1):
            if len(out) >= size:
                break
            if code & (1 << bit):
                out.append(d[i]); i += 1
            else:
                b1, b2 = d[i], d[i + 1]; i += 2
                dist = ((b1 & 0xF) << 8 | b2) + 1
                n = b1 >> 4
                if n == 0:
                    n = d[i] + 0x12; i += 1
                else:
                    n += 2
                for _ in range(n):
                    out.append(out[-dist])
    return bytes(out)


def sarc_files(d: bytes):
    data_start = struct.unpack_from("<I", d, 0x0C)[0]
    nodes = struct.unpack_from("<H", d, 0x1A)[0]
    for k in range(nodes):
        s, e = struct.unpack_from("<II", d, 0x20 + 16 * k + 8)
        yield d[data_start + s:data_start + e]


def msbt(d: bytes):
    if d[:8] != b"MsgStdBn":
        return {}
    sections = struct.unpack_from("<H", d, 0x0E)[0]
    pos = 0x20
    labels, texts = {}, []
    for _ in range(sections):
        magic, size = d[pos:pos + 4], struct.unpack_from("<I", d, pos + 4)[0]
        body = d[pos + 16:pos + 16 + size]
        if magic == b"LBL1":
            n = struct.unpack_from("<I", body, 0)[0]
            for g in range(n):
                cnt, off = struct.unpack_from("<II", body, 4 + 8 * g)
                for _ in range(cnt):
                    ln = body[off]; name = body[off + 1:off + 1 + ln].decode()
                    idx = struct.unpack_from("<I", body, off + 1 + ln)[0]
                    labels[name] = idx
                    off += 1 + ln + 4
        elif magic == b"TXT2":
            n = struct.unpack_from("<I", body, 0)[0]
            offs = list(struct.unpack_from(f"<{n}I", body, 4)) + [size]
            for t in range(n):
                texts.append(body[offs[t]:offs[t + 1]])
        pos += 16 + ((size + 15) & ~15)
    return {name: texts[i] for name, i in labels.items() if i < len(texts)}


def show(raw: bytes) -> str:
    out, i = [], 0
    while i + 1 < len(raw):
        c = struct.unpack_from("<H", raw, i)[0]; i += 2
        if c == 0x0E:
            grp, typ, ln = struct.unpack_from("<HHH", raw, i); i += 6 + ln
            out.append(f"{{{grp}:{typ}}}")
        elif c == 0:
            break
        else:
            out.append(chr(c))
    return "".join(out)


def main():
    root, folder, labels = Path(sys.argv[1]), sys.argv[2], sys.argv[3:]
    for szs in sorted((root / folder).glob("*.szs")):
        for f in sarc_files(yaz0(szs.read_bytes())):
            for name, raw in msbt(f).items():
                if name in labels:
                    print(f"[{folder}/{szs.name}] {name}: {show(raw)!r}")


if __name__ == "__main__":
    main()
