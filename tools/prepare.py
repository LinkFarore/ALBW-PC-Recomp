#!/usr/bin/env python3
"""Prepare everything the build needs from a decrypted ALBW dump.

    python3 tools/prepare.py GAME.cci WORKDIR [--region usa|eur|kor|jpn] [--suffix S] [--shards 128]

--region picks config/albw-<region>.json (default usa).  Other regions' function
tables (config/albw-<region>.functions.csv) are mapped from the USA one by
tools/region/.  --suffix renames the generated code's symbols so several
regions can be linked into one program (the multi-region build uses the region
name).

Produces, under WORKDIR (all derived from your own dump; never commit them):
    extract/        code.bin, exheader.bin, romfs.bin, process_manifest.json
    recomp/         inventory.csv, aot_program.json, selection.json
    generated/      the generated C++ (pass to CMake as ALBW_GENERATED_DIR)

Inputs other than the dump (function table, names) come from public reverse-
engineering projects, fetched into WORKDIR/ext on first use:
    7akeem0/albw-decomp-ai  funcs.json (function starts), symbols.jsonl (names); MIT
    rickfay/albw-decomp     baserom.elf.xml (Ghidra names); GPL-3.0
Both are pinned to the commits the release builds use (PINNED below).
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools" / "recomp"))

TEXT_BASE = 0x00100000
REGION = "usa"
CFG: dict = {}


def load_region(region: str) -> None:
    """Point the recompiler (and its subprocesses) at the region's config."""
    global REGION, CFG
    REGION = region
    path = REPO / "config" / f"albw-{region}.json"
    os.environ["ALBW_RECOMP_CONFIG"] = str(path)
    CFG = json.loads(path.read_text(encoding="utf-8"))


def text_size() -> int:
    return int(CFG.get("text_size", "0x0059211C"), 16)


def run(argv: list[str]) -> None:
    print("+", " ".join(argv), flush=True)
    subprocess.run(argv, check=True)


# The exact versions the release builds were made and tested with: a newer
# function table changes the generated code.
PINNED = {
    "7akeem0/albw-decomp-ai": "10a229df1b7be1ea6f4de90f4a94423e81ae55c3",  # MIT
    "rickfay/albw-decomp": "9703ac25c5b460badb0610f2a83905c83463d1a8",  # GPL-3.0
}


def fetch(ext: Path, repo: str) -> Path:
    dst = ext / repo.split("/")[1]
    commit = PINNED[repo]
    if not dst.exists():
        dst.mkdir(parents=True)
        run(["git", "-C", str(dst), "init", "-q"])
        run(["git", "-C", str(dst), "remote", "add", "origin", f"https://github.com/{repo}.git"])
    have = subprocess.run(["git", "-C", str(dst), "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    if have != commit:
        run(["git", "-C", str(dst), "fetch", "-q", "--depth", "1", "origin", commit])
        run(["git", "-C", str(dst), "checkout", "-q", "FETCH_HEAD"])
    return dst


def extract(rom: Path, out: Path) -> None:
    run([sys.executable, str(REPO / "tools/intake/intake.py"), str(rom), str(out)])
    code = (out / "code.bin").read_bytes()
    if hashlib.sha1(code).hexdigest() != CFG["code_sha1"]:
        sys.exit(f"code.bin does not match {CFG['title']}")
    # Raw NCCH RomFS (the runtime reads files straight out of it).
    with rom.open("rb") as f:
        hdr = f.read(0x200)
        base = struct.unpack_from("<I", hdr, 0x120)[0] * 0x200
        f.seek(base)
        ncch = f.read(0x200)
        off = struct.unpack_from("<I", ncch, 0x1B0)[0] * 0x200
        size = struct.unpack_from("<I", ncch, 0x1B4)[0] * 0x200
        f.seek(base + off)
        with (out / "romfs.bin").open("wb") as o:
            left = size
            while left:
                chunk = f.read(min(left, 1 << 24))
                o.write(chunk)
                left -= len(chunk)
    sha256 = hashlib.sha256(code).hexdigest()
    run([sys.executable, str(REPO / "tools/process/build_process_manifest.py"),
         "--exheader", str(out / "exheader.bin"), "--code-bin", str(out / "code.bin"),
         "--romfs-image", str(out / "romfs.bin"), "--output", str(out / "process_manifest.json"),
         "--expected-code-sha256", sha256])


def inventory(ext: Path, out: Path) -> None:
    if REGION != "usa":
        return region_inventory(out)
    ai = fetch(ext, "7akeem0/albw-decomp-ai")
    gh = fetch(ext, "rickfay/albw-decomp")
    table = json.loads((ai / "funcs.json").read_text())
    starts = sorted(set(table["starts"]))
    text_end = TEXT_BASE + text_size()
    names: dict[int, str] = {}
    for line in (ai / "shared/symbols.jsonl").read_text().splitlines():
        j = json.loads(line)
        names[int(j["addr"], 16)] = j["name"]
    xml = (gh / "baserom.elf.xml").read_text(encoding="utf-8", errors="replace")
    for a, n in re.findall(r'<FUNCTION ENTRY_POINT="([0-9a-fA-F]+)" NAME="([^"]*)"', xml):
        a = int(a, 16)
        if not n.startswith("FUN_") and a not in names:
            names[a] = n
    # ARM functions reached only from Thumb code (BLX #imm out of the
    # interpreted C runtime) are missing from the function table.
    starts = sorted(set(starts) | thumb_blx_targets(Path(out).parent / "extract" / "code.bin"))
    with (out / "inventory.csv").open("w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["entry", "size", "name"])
        for i, s in enumerate(starts):
            e = min(starts[i + 1] if i + 1 < len(starts) else text_end, text_end)
            if e <= s:
                continue
            nm = re.sub(r"[^A-Za-z0-9_]", "_", names.get(s, ""))[:60] or f"sub_{s:08X}"
            w.writerow([f"0x{s:08X}", e - s, nm])
    (out / "boundary.csv").write_text("entry\n")


def region_inventory(out: Path) -> None:
    """Another region: function starts and names mapped from the USA table."""
    rows = list(csv.DictReader((REPO / "config" / f"albw-{REGION}.functions.csv").open()))
    names = {int(r["entry"], 16): r["name"] for r in rows}
    starts = sorted(set(names) | thumb_blx_targets(Path(out).parent / "extract" / "code.bin"))
    text_end = TEXT_BASE + text_size()
    with (out / "inventory.csv").open("w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["entry", "size", "name"])
        for i, s in enumerate(starts):
            e = min(starts[i + 1] if i + 1 < len(starts) else text_end, text_end)
            if e <= s:
                continue
            nm = re.sub(r"[^A-Za-z0-9_]", "_", names.get(s, ""))[:60] or f"sub_{s:08X}"
            w.writerow([f"0x{s:08X}", e - s, nm])
    (out / "boundary.csv").write_text("entry\n")


def thumb_blx_targets(code_path: Path) -> set[int]:
    import capstone
    import game_config
    code = code_path.read_bytes()
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    targets = set()
    for start, end in game_config.EXTERNAL_REGIONS:
        for insn in md.disasm(code[start - TEXT_BASE:end - TEXT_BASE], start):
            if insn.mnemonic == "blx" and insn.op_str.startswith("#"):
                target = int(insn.op_str[1:], 16)
                if not game_config.in_external_region(target):
                    targets.add(target)
    return targets


def program(extract_dir: Path, out: Path) -> None:
    code = (extract_dir / "code.bin").read_bytes()
    # The program cache doesn't know the region config; always rebuild it.
    for stale in (out / "aot_program.json", out / "aot_program.json.stamp.json"):
        stale.unlink(missing_ok=True)
    (out / "observed_sites.json").write_text(json.dumps({
        "format": "oot3d_whole_aot_observed_sites_v1",
        "code_sha256": hashlib.sha256(code).hexdigest(), "sites": []}))
    run([sys.executable, str(REPO / "tools/recomp/whole_aot_program.py"),
         "--code", str(extract_dir / "code.bin"), "--inventory", str(out / "inventory.csv"),
         "--boundary-audit", str(out / "boundary.csv"), "--output", str(out / "aot_program.json"),
         "--base", hex(TEXT_BASE), "--executable-size", CFG["executable_size"],
         "--observed-sites", str(out / "observed_sites.json")])
    prog = json.loads((out / "aot_program.json").read_text())
    open_cfg = [f for f in prog["functions"] if not f["closed_static_cfg"]]
    if open_cfg:
        sys.exit(f"{len(open_cfg)} functions have unresolved control flow, e.g. 0x{open_cfg[0]['entry']:08X}")


def selection(out: Path) -> None:
    import game_config
    prog = json.loads((out / "aot_program.json").read_text())
    external = set()
    for f in prog["functions"]:
        for call in f["direct_calls"]:
            target = call["target"] if isinstance(call, dict) else call[1]
            if game_config.in_external_region(target):
                external.add(target)
    sel = {
        "format": "oot3d_whole_aot_function_selection_v1",
        "source_profile": "albw-whole-program", "source_profile_sha256": "0" * 64,
        "functions": [{"entry": f["entry"], "name": f["name"], "reason": "whole-program"}
                      for f in prog["functions"]],
        "external_functions": [{"entry": e, "name": f"thumb_{e:08X}",
                                "reason": "Thumb C runtime (interpreted)"} for e in sorted(external)],
        "performance_exclusions": [], "selection_conflicts": [], "closure_groups": [],
        "selection_mode": "whole_program",
    }
    (out / "selection.json").write_text(json.dumps(sel))


def generate(extract_dir: Path, recomp: Path, out: Path, shards: int, suffix: str) -> None:
    from whole_aot_cpp import generate as gen
    gen(recomp / "aot_program.json", recomp / "selection.json", extract_dir / "code.bin", out,
        shard_count=shards, shard_strategy="stable")
    if suffix:
        rename_symbols(out, suffix)


# Symbols the generated code defines outside its own namespace, and the namespace.
RENAMES = ("ExecuteOot3dWholeAotFunction", "Oot3dWholeAotEntryPoints", "GeneratedWholeAot")


def rename_symbols(out: Path, suffix: str) -> None:
    """Give one region's generated code its own names (several regions link into one program)."""
    pattern = re.compile(r"\b(" + "|".join(RENAMES) + r")\b")
    for path in sorted(out.glob("oot3d_whole_aot_*")):
        text = path.read_text(encoding="utf-8")
        new = pattern.sub(lambda m: f"{m.group(1)}_{suffix}", text)
        if new != text:
            path.write_text(new, encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("rom", type=Path)
    ap.add_argument("work", type=Path)
    ap.add_argument("--shards", type=int, default=128)
    ap.add_argument("--region", default="usa", choices=("usa", "eur", "kor", "jpn"))
    ap.add_argument("--suffix", default="")
    args = ap.parse_args()
    load_region(args.region)
    ext, ex, rc, gen = (args.work / d for d in ("ext", "extract", "recomp", "generated"))
    for d in (ext, ex, rc):
        d.mkdir(parents=True, exist_ok=True)
    extract(args.rom, ex)
    inventory(ext, rc)
    program(ex, rc)
    selection(rc)
    generate(ex, rc, gen, args.shards, args.suffix)
    print(f"\nDone. Configure with -DALBW_GENERATED_DIR={gen.resolve()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
