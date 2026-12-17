#!/usr/bin/env python3
"""Build config/albw-<region>.json and its function table from the USA ones.

    python3 tools/region/make_region_config.py REGION TITLE_ID TEXT_SIZE \
        USA_CODE OTHER_CODE USA_INVENTORY MAP.json

MAP.json comes from map_functions.py.  Writes config/albw-<region>.json and
config/albw-<region>.functions.csv (function starts and names, no game code),
and prints every place where the mapping needed a fallback.
"""
from __future__ import annotations

import bisect
import csv
import hashlib
import json
import struct
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools" / "region"))
from map_functions import normalise, words  # noqa: E402

BASE = 0x00100000


class AddressMap:
    def __init__(self, runs):
        self.runs = runs
        self.starts = [r["usa"] for r in runs]

    def deltas(self, addr: int) -> list[int]:
        k = bisect.bisect_right(self.starts, addr) - 1
        if k >= 0 and addr < self.runs[k]["usa_end"]:
            return [self.runs[k]["delta"]]
        out = []
        if k >= 0:
            out.append(self.runs[k]["delta"])
        if k + 1 < len(self.runs):
            out.append(self.runs[k + 1]["delta"])
        return out


def init_array(ws, text_end: int) -> list[int]:
    """The longest run of words that are offsets (from themselves) to 4-aligned
    code: armcc's init array."""
    best, run, start = (0, 0), 0, 0
    for j, w in enumerate(ws):
        a = BASE + 4 * j
        t = (a + w) & 0xFFFFFFFF
        if w and a >= text_end and BASE <= t < text_end and t % 4 == 0:
            if run == 0:
                start = j
            run += 1
            if run > best[0]:
                best = (run, start)
        else:
            run = 0
    n, j0 = best
    if n < 100:
        return []
    return [(BASE + 4 * (j0 + k) + ws[j0 + k]) & 0xFFFFFFFF for k in range(n)]


def main() -> int:
    region, title_id, text_size = sys.argv[1], sys.argv[2], int(sys.argv[3], 0)
    usa_code, other_code = open(sys.argv[4], "rb").read(), open(sys.argv[5], "rb").read()
    inv_path, map_path = sys.argv[6], sys.argv[7]
    m = json.load(open(map_path))
    amap = AddressMap(m["runs"])
    na, nb = normalise(words(usa_code)), normalise(words(other_code))
    usa_cfg = json.loads((REPO / "config" / "albw-usa.json").read_text())
    text_end_other = BASE + text_size

    notes = []
    nb_bytes = struct.pack(f"<{len(nb)}I", *nb)
    text_words = text_size // 4

    def find_global(i: int, n: int) -> list[int]:
        """Word positions in the other region where USA words [i, i+n) occur (normalised)."""
        pat = struct.pack(f"<{n}I", *na[i:i + n])
        out, at = [], nb_bytes.find(pat)
        while at >= 0 and len(out) < 3:
            if at % 4 == 0 and at // 4 < text_words:
                out.append(at // 4)
            at = nb_bytes.find(pat, at + 1)
        return out

    def map_code(addr: int, what: str, check_words: int = 2) -> int | None:
        i = (addr - BASE) // 4
        for d in amap.deltas(addr):
            j = i + d // 4
            if na[i:i + check_words] == nb[j:j + check_words]:
                return addr + d
        notes.append(f"{what} 0x{addr:08X}: no delta fits ({[hex(d) for d in amap.deltas(addr)]})")
        return None

    def thumb_norm(code: bytes, start: int, end: int) -> list[int]:
        """Halfwords of [start, end) with BL/BLX offsets and pointer literals masked."""
        hw = list(struct.unpack_from(f"<{(end - start) // 2}H", code, start - BASE))
        out = list(hw)
        i = 0
        while i < len(hw):
            a = start + 2 * i
            if a % 4 == 0 and i + 1 < len(hw):
                w = hw[i] | hw[i + 1] << 16
                if BASE <= w < 0x00800000:
                    out[i] = out[i + 1] = 1
                    i += 2
                    continue
            if hw[i] >> 11 == 0b11110 and i + 1 < len(hw) and hw[i + 1] >> 11 in (0b11111, 0b11101):
                out[i] = 0xF000
                out[i + 1] = hw[i + 1] & 0xF800
                i += 2
                continue
            i += 1
        return out

    def map_thumb(addr: int, what: str, end: int | None = None) -> int | None:
        span_end = end if end is not None else addr + 8
        want = thumb_norm(usa_code, addr, span_end)
        for d in amap.deltas(addr):
            if thumb_norm(other_code, addr + d, span_end + d) == want:
                return addr + d
        notes.append(f"{what} 0x{addr:08X}: no delta fits ({[hex(d) for d in amap.deltas(addr)]})")
        return None

    def map_thumb_pieces(s: int, e: int):
        """Map [s, e) as whole, or as a matching prefix plus the rest found nearby."""
        want = thumb_norm(usa_code, s, e)
        for d in amap.deltas(s):
            got = thumb_norm(other_code, s + d, e + d)
            if got == want:
                return [(s, e, d)]
            n = 0
            while n < len(want) and want[n] == got[n]:
                n += 1
            if n >= 4:
                cut = s + 2 * n
                rest = thumb_norm(usa_code, cut, e)
                return [(s, cut, d), (cut, e, thumb_search(cut, e))]
        return [(s, e, thumb_search(s, e))]

    def thumb_search(s: int, e: int):
        """Offset where Thumb code [s, e) sits in the other region (exact bytes first, then normalised)."""
        want = thumb_norm(usa_code, s, e)
        raw = usa_code[s - BASE:e - BASE]
        hits = []
        at = other_code.find(raw)
        while at >= 0 and len(hits) < 2:
            if at % 2 == 0:
                hits.append(at + BASE - s)
            at = other_code.find(raw, at + 1)
        if len(hits) == 1:
            return hits[0]
        # Normalised: try every halfword position near the region's neighbours' shifts.
        for d in sorted(set(amap.deltas(s)) | set(amap.deltas(e))):
            for off in range(d - 0x4000, d + 0x4000, 2):
                if thumb_norm(other_code, s + off, e + off) == want:
                    return off
        return None

    # Functions.
    exact = {f["usa"] for f in m["functions"] if f["other"] is not None}
    bl_targets = set()
    ow = words(other_code)
    for k, w in enumerate(ow[:text_size // 4]):
        if (w >> 24) & 0xF == 0xB and (w >> 28) != 0xF:
            off = w & 0xFFFFFF
            if off & 0x800000:
                off -= 1 << 24
            bl_targets.add(BASE + 4 * k + 8 + 4 * off)
    funcs = []
    fl = m["functions"]
    for idx, f in enumerate(fl):
        a = f["other"]
        if a is None:
            how = None
            if usa_code[f["usa"] - BASE:f["usa"] - BASE + 4] == b"\xff\xff\xff\xff":
                notes.append(f"function {f['name']} 0x{f['usa']:08X}: padding in USA, dropped")
                continue
            i, n = (f["usa"] - BASE) // 4, max(1, f["size"] // 4)
            # 1. Moved (library code linked in another order): the whole body, anywhere.
            hits = find_global(i, n) if n >= 3 else []
            if len(hits) == 1:
                a, how = BASE + 4 * hits[0], "moved; same body"
            # 2. Changed body, prologue where its neighbours' shift puts it.
            if a is None:
                for d in amap.deltas(f["usa"]):
                    j = i + d // 4
                    if na[i:i + 2] == nb[j:j + 2]:
                        a, how = f["usa"] + d, "body differs, prologue matches"
                        break
            # 3. The only called prologue between the mapped neighbours.
            if a is None:
                lo = next((g["other"] for g in reversed(fl[:idx]) if g["other"]), None)
                hi = next((g["other"] for g in fl[idx + 1:] if g["other"]), None)
                taken = {x for x, _, _ in funcs}
                cands = [t for t in sorted(bl_targets) if lo is not None and hi is not None and lo < t < hi
                         and (ow[(t - BASE) // 4] & 0xFFFF0000) == 0xE92D0000
                         and t not in taken and not any(g["other"] == t for g in fl)]
                if len(cands) == 1:
                    a, how = cands[0], "only called prologue between neighbours"
                else:
                    notes.append(f"function {f['name']} 0x{f['usa']:08X}: not found "
                                 f"(called prologues between neighbours: {[hex(c) for c in cands]})")
            if a is not None:
                notes.append(f"function {f['name']} 0x{f['usa']:08X} -> 0x{a:08X} ({how})")
        if a is not None:
            funcs.append((a, f["name"], f["usa"]))
    funcs.sort()
    known = {a for a, _, _ in funcs}
    # Static initialisers: the C++ start-up code calls every entry of the init
    # array (relative offsets, so no code pointer marks them).  A region can have
    # initialisers USA lacks (Korean has three).
    for t in init_array(ow, text_end_other):
        if t not in known:
            notes.append(f"static initialiser 0x{t:08X}: added")
            funcs.append((t, f"sinit_{t:08X}", 0))
            known.add(t)
    funcs.sort()
    # Called prologues in the other region that the table lacks.
    for t in sorted(bl_targets):
        if BASE <= t < text_end_other and t not in known and (ow[(t - BASE) // 4] & 0xFFFF0000) == 0xE92D0000:
            k = bisect.bisect_right([a for a, _, _ in funcs], t) - 1
            if k < 0 or funcs[k][2] in exact:
                continue  # the same call exists in USA, which builds without it
            notes.append(f"called prologue 0x{t:08X} inside {funcs[k][1] if k >= 0 else '?'}: added")
            funcs.append((t, f"sub_{t:08X}", 0))
    funcs.sort()

    def mapped(items, key, kind):
        out = []
        for r in items:
            v = int(r[key], 16)
            t = map_thumb(v, kind) if kind == "thumb" else map_code(v, kind, 1)
            if t is None:
                continue
            nr = dict(r)
            nr[key] = f"0x{t:08X}"
            out.append(nr)
        return out

    ext = []
    for r in usa_cfg["external_regions"]:
        s, e = int(r["start"], 16), int(r["end"], 16)
        for ps, pe, pd in map_thumb_pieces(s, e):
            if pd is None:
                notes.append(f"thumb piece 0x{ps:08X}-0x{pe:08X}: not found")
                continue
            if (ps, pe) != (s, e):
                notes.append(f"thumb region 0x{s:08X}-0x{e:08X}: piece 0x{ps:08X}-0x{pe:08X} -> 0x{ps + pd:08X}")
            ext.append({"start": f"0x{ps + pd:08X}", "end": f"0x{pe + pd:08X}"})
    ext.sort(key=lambda r: int(r["start"], 16))

    cfg = dict(usa_cfg)
    cfg["title"] = f"The Legend of Zelda: A Link Between Worlds ({region.upper()})"
    cfg["title_id"] = title_id
    cfg["code_sha1"] = hashlib.sha1(other_code).hexdigest()
    cfg["executable_size"] = f"0x{(text_size + 0xFFF) & ~0xFFF:08X}"
    cfg["text_size"] = f"0x{text_size:08X}"
    cfg["external_regions"] = ext
    cfg["noreturn_calls"] = mapped(usa_cfg["noreturn_calls"], "target", "noreturn")
    # Excluded roots come from data words that look like code pointers.  Such a
    # word often keeps its value in the other region (it is data, not a pointer),
    # so the original value stays excluded too unless it is a real function there.
    starts = {a for a, _, _ in funcs}
    excl = mapped(usa_cfg["excluded_roots"], "entry", "excluded")
    for r in usa_cfg["excluded_roots"]:
        if int(r["entry"], 16) not in starts and all(e["entry"] != r["entry"] for e in excl):
            excl.append(dict(r, why=r["why"] + " (same data value in this region)"))
    # Hand-checked additions (tools/region/overrides.json).
    over = json.loads((REPO / "tools" / "region" / "overrides.json").read_text()).get(region, {})
    excl += over.get("excluded_roots", [])
    cfg["excluded_roots"] = excl
    cfg["derived_from"] = "albw-usa.json via tools/region (function and region addresses mapped by code comparison)"
    (REPO / "config" / f"albw-{region}.json").write_text(json.dumps(cfg, indent=1) + "\n")
    with (REPO / "config" / f"albw-{region}.functions.csv").open("w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["entry", "name", "usa_entry"])
        for a, n, u in funcs:
            if a < text_end_other:
                w.writerow([f"0x{a:08X}", n, f"0x{u:08X}"])
    print(f"{region}: {len(funcs)} functions, {len(ext)} thumb regions")
    for n in notes:
        print("  " + n)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
