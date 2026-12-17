#!/usr/bin/env python3
"""Find another region's address for USA data/rodata/code addresses.

    python3 tools/region/translate.py USA_CODE OTHER_CODE MAP.json ADDR [ADDR...]

Code addresses go through the code map.  Data and rodata addresses are found
through the code that refers to them: every literal-pool word in USA code equal
to the address is mapped to the other region and read there.  The answer is the
value all references agree on (offsets into a structure follow along, so
ADDR may also be a field inside a referenced object).
"""
from __future__ import annotations

import bisect
import collections
import json
import struct
import sys

BASE = 0x00100000


def main() -> int:
    usa, other = open(sys.argv[1], "rb").read(), open(sys.argv[2], "rb").read()
    m = json.load(open(sys.argv[3]))
    runs = m["runs"]
    starts = [r["usa"] for r in runs]
    uw = struct.unpack_from(f"<{len(usa) // 4}I", usa, 0)
    ow = struct.unpack_from(f"<{len(other) // 4}I", other, 0)

    def map_pos(a):
        k = bisect.bisect_right(starts, a) - 1
        if k >= 0 and a < runs[k]["usa_end"]:
            return a + runs[k]["delta"]
        return None

    # Every literal word, by value (pointer-sized words in code/rodata/data).
    refs = collections.defaultdict(list)
    for i, w in enumerate(uw):
        if BASE <= w < 0x00800000:
            refs[w].append(BASE + 4 * i)
    for arg in sys.argv[4:]:
        addr = int(arg, 16)
        direct = map_pos(addr)
        votes = collections.Counter()
        # References to the address itself, or to a nearby base it is inside.
        for base in range(addr, addr - 0x400, -4):
            for at in refs.get(base, []):
                t = map_pos(at)
                if t is None:
                    continue
                votes[ow[(t - BASE) // 4] + (addr - base)] += 1
            if votes:
                break
        best = votes.most_common(3)
        print(f"0x{addr:08X}: by position {('0x%08X' % direct) if direct else '-'}; by references "
              + ", ".join(f"0x{v:08X} x{n}" for v, n in best))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
