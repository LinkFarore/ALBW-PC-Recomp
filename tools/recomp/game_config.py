"""Per-game recompiler configuration (config/<game>.json).

The translator is game-neutral; everything specific to one code image lives in
the JSON file named by the ALBW_RECOMP_CONFIG environment variable (default:
config/albw-usa.json in the repository).
"""
from __future__ import annotations

import json
import os
from pathlib import Path

_DEFAULT = Path(__file__).resolve().parents[2] / "config" / "albw-usa.json"


def _load() -> dict:
    path = Path(os.environ.get("ALBW_RECOMP_CONFIG", _DEFAULT))
    return json.loads(path.read_text(encoding="utf-8"))


_CFG = _load()


def _int(v) -> int:
    return int(v, 0) if isinstance(v, str) else int(v)


EXTERNAL_REGIONS: tuple[tuple[int, int], ...] = tuple(
    (_int(r["start"]), _int(r["end"])) for r in _CFG.get("external_regions", []))
NORETURN_CALLS: frozenset[int] = frozenset(
    _int(r["target"]) for r in _CFG.get("noreturn_calls", []))
EXCLUDED_ROOTS: frozenset[int] = frozenset(
    _int(r["entry"]) for r in _CFG.get("excluded_roots", []))
BASE: int = _int(_CFG.get("base", "0x00100000"))
EXECUTABLE_SIZE: int = _int(_CFG.get("executable_size", "0"))


def in_external_region(pc: int) -> bool:
    return any(start <= pc < end for start, end in EXTERNAL_REGIONS)
