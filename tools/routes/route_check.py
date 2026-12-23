#!/usr/bin/env python3
"""Route replay test: play recorded inputs and compare against a known-good run.

A route is a list of control-mode commands (see albw --control) that starts
from a save state or from boot, with checkpoints.  The port is deterministic:
the same state and the same inputs give the same frames and the same game
memory, so every checkpoint must match the reference exactly.

    route_check.py GAME_DIR --baseline     # record the reference (a build you trust)
    route_check.py GAME_DIR                # compare this build with it

GAME_DIR is a prepared game folder (albw.exe or albw, its data, `states/`).
The reference goes to GAME_DIR/route-refs and the results to
GAME_DIR/route-results: both hold pictures of the game, so they stay out of
the repository.  The save folder and albw-settings.json are put back as they
were after each route.

Route files (tools/routes/*.route), one command a line, '#' starts a comment:
    state NAME          start from GAME_DIR/states/NAME.state ("state boot": a fresh start)
    check NAME          a checkpoint: both 3DS screens, the window, and a hash of game memory
    savecheck NAME      a checkpoint of the save files (GAME_DIR/save, byte for byte)
    anything else       sent to the game as it is (frames, follow, act, stick, hold, ...)

Exit code: 0 all match, 1 a difference, 2 a route couldn't run.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
# Game memory compared at each checkpoint: the game's static data and bss
# (exheader: data at 0x6FF000, 0x289F0 bytes, then 0x87A44 of bss), read in
# 64 KiB pieces (a piece that can't be read counts as such), and the linear
# heap where the game keeps its objects (64 MiB, one read).
MEMORY = [(0x006FF000 + i * 0x10000, 0x10000) for i in range(11)] + [(0x14000000, 0x04000000)]


class Game:
    def __init__(self, game_dir: Path, log: Path):
        native = (game_dir / "albw").exists() and os.name != "nt" and not (game_dir / "albw.exe").exists()
        if os.name == "nt":
            cmd = [str(game_dir / "albw.exe")]
        elif native:
            cmd = ["./albw"]
        else:
            cmd = ["wine", "albw.exe"]
        env = dict(os.environ, WINEDEBUG="-all", BROWSER="/bin/true")
        self.proc = subprocess.Popen(cmd + ["--control"], cwd=game_dir, stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=open(log, "w"), text=True, env=env)
        self.reply()

    def reply(self) -> list[str]:
        out = []
        while True:
            line = self.proc.stdout.readline()
            if not line:
                raise RuntimeError("the game stopped: " + " | ".join(out[-3:]))
            line = line.rstrip()
            out.append(line)
            if line.startswith("ok") or line.startswith("err"):
                return out

    def send(self, command: str) -> list[str]:
        self.proc.stdin.write(command + "\n")
        self.proc.stdin.flush()
        out = self.reply()
        if out[-1].startswith("err"):
            raise RuntimeError(f"{command}: {out[-1]}")
        return out

    def close(self) -> None:
        try:
            self.proc.stdin.write("quit\n")
            self.proc.stdin.flush()
            self.proc.wait(timeout=60)
        except Exception:
            self.proc.kill()
            try:
                self.proc.wait(timeout=30)
            except Exception:
                pass


def sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read_ppm(path: Path):
    data = path.read_bytes()
    parts = data.split(b"\n", 3)
    w, h = map(int, parts[1].split())
    return w, h, parts[3]


def to_png(ppm: Path, png: Path) -> None:
    try:
        from PIL import Image
    except ImportError:
        shutil.copy(ppm, png.with_suffix(".ppm"))
        return
    Image.open(ppm).save(png)


def diff_picture(ref_png: Path, new_ppm: Path, out_png: Path) -> str:
    """The share of pixels that differ, and a picture with them in red."""
    try:
        from PIL import Image, ImageChops
    except ImportError:
        return "pictures differ (install Pillow for a diff picture)"
    a = Image.open(ref_png).convert("RGB")
    b = Image.open(new_ppm).convert("RGB")
    if a.size != b.size:
        return f"size {a.size} -> {b.size}"
    d = ImageChops.difference(a, b).convert("L").point(lambda v: 255 if v > 0 else 0)
    changed = sum(d.histogram()[255:])
    marked = Image.composite(Image.new("RGB", b.size, (255, 0, 0)), b.point(lambda v: v // 2), d)
    marked.save(out_png)
    box = d.getbbox()
    return f"{100.0 * changed / (b.size[0] * b.size[1]):.2f}% of pixels differ, in {box}"


def checkpoint(game: Game, game_dir: Path, tmp: Path) -> dict:
    top, win = tmp / "screens.ppm", tmp / "window.ppm"
    game.send(f"shot {top}")
    game.send(f"wshot {win}")
    h = hashlib.sha256()
    for addr, size in MEMORY:
        part = tmp / "memory.bin"
        try:
            game.send(f"dump {part} {addr:08X} {size}")
        except RuntimeError:
            h.update(b"unreadable %08X" % addr)
            continue
        h.update(part.read_bytes())
        part.unlink()
    return {"screens": sha(top), "window": sha(win), "memory": h.hexdigest()}


def save_hashes(game_dir: Path) -> dict:
    out = {}
    root = game_dir / "save"
    for f in sorted(root.rglob("*")) if root.exists() else []:
        if f.is_file():
            out[str(f.relative_to(root)).replace("\\", "/")] = sha(f)
    return out


def run_route(route: Path, game_dir: Path, refs: Path, results: Path, baseline: bool,
              clear_shaders: bool, keep_settings: bool = False) -> tuple[bool, list[str]]:
    name = route.stem
    ref_dir, out_dir = refs / name, results / name
    shutil.rmtree(out_dir, ignore_errors=True)
    out_dir.mkdir(parents=True)
    # A new reference is written beside the old one and replaces it only
    # when the route ran to the end.
    new_ref = refs / (name + ".new")
    if baseline:
        shutil.rmtree(new_ref, ignore_errors=True)
        new_ref.mkdir(parents=True)
    tmp = out_dir / "tmp"
    tmp.mkdir()
    reference = None
    if not baseline:
        if not (ref_dir / "reference.json").exists():
            return False, [f"{name}: no reference yet (run with --baseline on a build you trust)"]
        reference = json.loads((ref_dir / "reference.json").read_text())

    # The save folder and the settings are put back as they were after the
    # route, so a route that saves or changes a setting leaves no trace.
    backup = results / ".backup"
    shutil.rmtree(backup, ignore_errors=True)
    backup.mkdir(parents=True)
    save_dir, settings = game_dir / "save", game_dir / "albw-settings.json"
    had_save, had_settings = save_dir.exists(), settings.exists()
    if had_save:
        shutil.copytree(save_dir, backup / "save")
    if had_settings:
        shutil.copy2(settings, backup / "albw-settings.json")
        # Routes run with the default settings (a player's HUD profile or
        # minimap size would change the picture and the game's memory).
        if not keep_settings:
            settings.unlink()
    if clear_shaders:
        shutil.rmtree(game_dir / "shaders", ignore_errors=True)

    found, lines, ok = {}, [], True
    game = None
    try:
        game = Game(game_dir, out_dir / "stderr.log")
        game.send("set window 1280 720")
        for raw in route.read_text().splitlines():
            line = raw.split("#", 1)[0].strip()
            if not line:
                continue
            word, _, rest = line.partition(" ")
            if word == "state":
                if rest != "boot":
                    game.send(f"load states/{rest}.state")
            elif word == "check":
                found[rest] = checkpoint(game, game_dir, tmp)
                for kind, ppm in (("screens", tmp / "screens.ppm"), ("window", tmp / "window.ppm")):
                    if baseline:
                        to_png(ppm, new_ref / f"{rest}.{kind}.png")
                    elif reference.get(rest, {}).get(kind) != found[rest][kind]:
                        to_png(ppm, out_dir / f"{rest}.{kind}.png")
                        ref_png = ref_dir / f"{rest}.{kind}.png"
                        why = diff_picture(ref_png, ppm, out_dir / f"{rest}.{kind}.diff.png") if ref_png.exists() else "differs"
                        lines.append(f"{name} / {rest}: {kind} {why}")
                        ok = False
                if not baseline and reference.get(rest, {}).get("memory") != found[rest]["memory"]:
                    lines.append(f"{name} / {rest}: game memory differs")
                    ok = False
            elif word == "savecheck":
                found[rest] = {"saves": save_hashes(game_dir)}
                if not baseline and reference.get(rest, {}).get("saves") != found[rest]["saves"]:
                    lines.append(f"{name} / {rest}: save files differ")
                    ok = False
            else:
                game.send(line)
    except (RuntimeError, OSError) as e:
        lines.append(f"{name}: couldn't run: {e}")
        ok = False
    finally:
        if game:
            game.close()
        shutil.rmtree(save_dir, ignore_errors=True)
        if had_save:
            shutil.copytree(backup / "save", save_dir)
        if had_settings:
            shutil.copy2(backup / "albw-settings.json", settings)
        elif settings.exists():
            settings.unlink()
        shutil.rmtree(backup, ignore_errors=True)
        shutil.rmtree(tmp, ignore_errors=True)

    if baseline:
        if ok:
            (new_ref / "reference.json").write_text(json.dumps(found, indent=1))
            shutil.rmtree(ref_dir, ignore_errors=True)
            new_ref.rename(ref_dir)
            lines.append(f"{name}: reference recorded ({len(found)} checkpoints)")
        else:
            shutil.rmtree(new_ref, ignore_errors=True)
            lines.append(f"{name}: the old reference is kept")
    elif ok:
        missing = [k for k in reference if k not in found]
        if missing:
            lines.append(f"{name}: checkpoints not reached: {', '.join(missing)}")
            ok = False
        else:
            lines.append(f"{name}: all {len(found)} checkpoints match")
    return ok, lines


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("game_dir", type=Path)
    ap.add_argument("--baseline", action="store_true", help="record the reference from this build")
    ap.add_argument("--routes", type=Path, default=HERE, help="folder of .route files")
    ap.add_argument("--only", action="append", help="run only this route (by name); can repeat")
    ap.add_argument("--keep-settings", action="store_true",
                    help="run with the folder's albw-settings.json instead of the defaults")
    ap.add_argument("--clear-shaders", action="store_true",
                    help="delete GAME_DIR/shaders before each route (a test folder: a large copied cache slows "
                         "the software renderer)")
    args = ap.parse_args()
    game_dir = args.game_dir.resolve()
    refs, results = game_dir / "route-refs", game_dir / "route-results"
    routes = sorted(args.routes.glob("*.route"))
    if args.only:
        routes = [r for r in routes if r.stem in args.only]
    if not routes:
        print("no routes found")
        return 2
    all_ok, ran = True, 0
    for route in routes:
        first = next((l.split()[1] for l in route.read_text().splitlines() if l.startswith("state ")), "boot")
        if first != "boot" and not (game_dir / "states" / f"{first}.state").exists():
            print(f"{route.stem}: skipped (no states/{first}.state in this folder)")
            continue
        t0 = time.time()
        ok, lines = run_route(route, game_dir, refs, results, args.baseline, args.clear_shaders, args.keep_settings)
        ran += 1
        all_ok &= ok
        for l in lines:
            print(("  " if ok else "! ") + l)
        print(f"  ({time.time() - t0:.0f} s)")
    if ran == 0:
        return 2
    if args.baseline:
        print("REFERENCE RECORDED" if all_ok else "SOME ROUTES FAILED: no reference for them")
    else:
        print("ALL MATCH" if all_ok else "DIFFERENCES FOUND: see route-results")
    return 0 if all_ok else 1


if __name__ == "__main__":
    sys.exit(main())
