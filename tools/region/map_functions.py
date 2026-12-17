#!/usr/bin/env python3
"""Map USA code addresses to another region's code.bin.

    python3 tools/region/map_functions.py USA_CODE OTHER_CODE USA_INVENTORY OUT.json

Both code.bin files are the decompressed .code from each region's own dump.
Words are compared with branch offsets and code/data pointers masked out, so a
function that only moved still matches.  Output: the address map (anchor runs)
and every USA function start with its address in the other region, or null
when the body differs.
"""
from __future__ import annotations

import bisect
import csv
import json
import struct
import sys

BASE = 0x00100000
K = 8  # words per anchor


def words(code: bytes) -> list[int]:
    return list(struct.unpack_from(f"<{len(code) // 4}I", code, 0))


def normalise(ws: list[int]) -> list[int]:
    out = []
    for w in ws:
        if (w >> 25) & 7 == 0b101:          # B/BL/BLX imm: keep cond+opcode
            out.append(w & 0xFF000000)
        elif BASE <= w < 0x00800000:        # pointer into code/rodata/data
            out.append(1)
        elif 0x08000000 <= w < 0x10000000 and (w >> 28) == 0:
            out.append(w)
        else:
            out.append(w)
    return out


def anchors(a: list[int], b: list[int]) -> list[tuple[int, int]]:
    def grams(n):
        d: dict[tuple, int] = {}
        for i in range(len(n) - K):
            g = tuple(n[i:i + K])
            d[g] = -1 if g in d else i
        return d
    ga, gb = grams(a), grams(b)
    pairs = sorted((i, gb[g]) for g, i in ga.items() if i >= 0 and gb.get(g, -1) >= 0)
    # Longest chain increasing in both (patience sort on the second index).
    tails: list[int] = []
    tail_idx: list[int] = []
    prev = [-1] * len(pairs)
    for p, (_, j) in enumerate(pairs):
        k = bisect.bisect_left(tails, j)
        if k == len(tails):
            tails.append(j); tail_idx.append(p)
        else:
            tails[k] = j; tail_idx[k] = p
        prev[p] = tail_idx[k - 1] if k else -1
    chain = []
    p = tail_idx[-1] if tail_idx else -1
    while p >= 0:
        chain.append(pairs[p]); p = prev[p]
    return chain[::-1]


def runs(chain: list[tuple[int, int]]) -> list[tuple[int, int, int]]:
    """Collapse anchors into (usa_start_word, usa_end_word, delta_words) runs."""
    out: list[list[int]] = []
    for i, j in chain:
        d = j - i
        if out and out[-1][2] == d and i <= out[-1][1] + K:
            out[-1][1] = i + K
        else:
            out.append([i, i + K, d])
    return [tuple(r) for r in out]


def main() -> int:
    usa_path, other_path, inv_path, out_path = sys.argv[1:5]
    ua, ob = open(usa_path, "rb").read(), open(other_path, "rb").read()
    na, nb = normalise(words(ua)), normalise(words(ob))
    chain = anchors(na, nb)
    rs = runs(chain)
    starts_of_runs = [r[0] for r in rs]
    funcs = []
    with open(inv_path) as f:
        for row in csv.DictReader(f):
            e, size, name = int(row["entry"], 16), int(row["size"]), row["name"]
            i = (e - BASE) // 4
            n = max(1, size // 4)
            mapped = None
            k = bisect.bisect_right(starts_of_runs, i) - 1
            for cand in {rs[k][2] if k >= 0 else None, rs[k + 1][2] if k + 1 < len(rs) else None} - {None}:
                j = i + cand
                if 0 <= j and j + n <= len(nb) and na[i:i + n] == nb[j:j + n]:
                    mapped = BASE + j * 4 + (e & 3)
                    break
            funcs.append({"usa": e, "size": size, "name": name, "other": mapped})
    ok = sum(1 for f in funcs if f["other"] is not None)
    print(f"{len(rs)} runs, {ok}/{len(funcs)} functions matched exactly")
    json.dump({"runs": [{"usa": BASE + a * 4, "usa_end": BASE + b * 4, "delta": d * 4} for a, b, d in rs],
               "functions": funcs}, open(out_path, "w"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
