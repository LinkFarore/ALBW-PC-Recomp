"""Python client for the line-protocol harnesses (tools/ref and the native port).

    from harness import Ref
    with Ref() as g:
        g.frames(600); g.press('a'); g.shot('title.png')
"""
from __future__ import annotations

import os
import subprocess
from pathlib import Path

WORK = Path(os.environ.get("ALBW_WORK", "/root/work/albw"))
CORE = Path(os.environ.get(
    "ALBW_REF_CORE", "/root/work/ext/azahar/build-lr/bin/Release/azahar_libretro.so"))
ROM = Path(os.environ.get("ALBW_ROM", WORK / "rom/albw-usa.cci"))
SAVE_SUBDIR = ("Azahar/sdmc/Nintendo 3DS/00000000000000000000000000000000/"
               "00000000000000000000000000000000/title/00040000/000ec300/data/00000001")


class HarnessError(RuntimeError):
    pass


class Session:
    def __init__(self, argv: list[str], cwd: Path, verbose: bool = False,
                 stderr_path: str | Path | None = None):
        err = None if verbose else subprocess.DEVNULL
        if stderr_path is not None:
            err = open(stderr_path, "w")
        self.p = subprocess.Popen(argv, cwd=cwd, stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=err,
                                  text=True, bufsize=1)
        first = self._reply()
        if not first[-1].startswith("ok"):
            raise HarnessError(first)

    def _reply(self) -> list[str]:
        lines = []
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise HarnessError("harness exited: " + "".join(lines))
            line = line.rstrip("\n")
            lines.append(line)
            if line.startswith("ok") or line.startswith("err"):
                return lines

    def cmd(self, text: str) -> list[str]:
        self.p.stdin.write(text + "\n")
        self.p.stdin.flush()
        out = self._reply()
        if out[-1].startswith("err"):
            raise HarnessError(f"{text!r}: {out[-1]}")
        return out

    # --- convenience -----------------------------------------------------
    def frames(self, n: int):
        self.cmd(f"frames {n}")

    def hold(self, *keys: str):
        self.cmd("hold " + " ".join(keys))

    def release(self):
        self.cmd("release")

    def press(self, *keys: str, frames: int = 6, after: int = 20):
        self.hold(*keys)
        self.frames(frames)
        self.release()
        self.frames(after)

    def tap(self, x: int, y: int, frames: int = 6, after: int = 20):
        self.cmd(f"touch {x} {y}")
        self.frames(frames)
        self.cmd("untouch")
        self.frames(after)

    def stick(self, x: int, y: int):
        self.cmd(f"stick {x} {y}")

    def read(self, addr: int, n: int) -> bytes:
        return bytes.fromhex(self.cmd(f"read {addr:x} {n}")[0])

    def u32(self, addr: int) -> int:
        return int.from_bytes(self.read(addr, 4), "little")

    def write(self, addr: int, data: bytes):
        self.cmd(f"write {addr:x} {data.hex()}")

    def regs(self) -> list[int]:
        return [int(x, 16) for x in self.cmd("regs")[0].split()]

    def shot(self, path: str | Path):
        path = Path(path)
        ppm = path.with_suffix(".ppm")
        self.cmd(f"shot {ppm.resolve()}")
        if path.suffix.lower() == ".png":
            from PIL import Image
            Image.open(ppm).save(path)
            ppm.unlink()
        return path

    def save_state(self, path):
        self.cmd(f"save {Path(path).resolve()}")

    def load_state(self, path):
        self.cmd(f"load {Path(path).resolve()}")

    def close(self):
        try:
            self.cmd("quit")
        except Exception:
            pass
        self.p.wait(timeout=30)

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


class Ref(Session):
    """The original game in Azahar (reference)."""

    def __init__(self, run_dir: str | Path | None = None, saves: str | Path | None = None,
                 verbose: bool = False):
        run_dir = Path(run_dir or WORK / "refrun")
        (run_dir / "sys").mkdir(parents=True, exist_ok=True)
        save_root = run_dir / "save"
        if saves is not None:
            dst = save_root / SAVE_SUBDIR
            dst.mkdir(parents=True, exist_ok=True)
            for f in Path(saves).iterdir():
                if f.is_file():
                    (dst / f.name).write_bytes(f.read_bytes())
        argv = [str(WORK / "ref"), str(CORE), str(ROM),
                "--system", "sys", "--save", "save"]
        if verbose:
            argv.append("--verbose")
        super().__init__(argv, run_dir, verbose)


class Native(Session):
    """The recompiled port (albw-headless --control)."""

    def __init__(self, run_dir: str | Path | None = None, saves: str | Path | None = None,
                 binary: str | Path | None = None, verbose: bool = False,
                 extra: list[str] | None = None):
        run_dir = Path(run_dir or WORK / "nativectl")
        save_dir = run_dir / "save"
        save_dir.mkdir(parents=True, exist_ok=True)
        if saves is not None:
            for f in Path(saves).iterdir():
                if f.is_file():
                    (save_dir / f.name).write_bytes(f.read_bytes())
        binary = Path(binary or os.environ.get(
            "ALBW_NATIVE", WORK / "build-rt/albw-headless"))
        argv = [str(binary), str(WORK / "extract/process_manifest.json"),
                str(WORK / "extract/code.bin"), "--save", "save", "--control"] + (extra or [])
        super().__init__(argv, run_dir, verbose, stderr_path=run_dir / "stderr.log")

    def threads(self) -> str:
        return "\n".join(self.cmd("threads")[:-1])


class Game(Session):
    """The windowed port (albw --control), e.g. under xvfb-run for the Vulkan path."""

    def __init__(self, run_dir: str | Path | None = None, saves: str | Path | None = None,
                 binary: str | Path | None = None, extra: list[str] | None = None,
                 xvfb: bool = True):
        run_dir = Path(run_dir or WORK / "gamectl")
        save_dir = run_dir / "save"
        save_dir.mkdir(parents=True, exist_ok=True)
        if saves is not None:
            for f in Path(saves).iterdir():
                if f.is_file():
                    (save_dir / f.name).write_bytes(f.read_bytes())
        binary = Path(binary or os.environ.get("ALBW_GAME", WORK / "build-rt/albw"))
        argv = [str(binary), "--data", str(WORK / "extract"), "--save", "save",
                "--control"] + (extra or [])
        if xvfb:
            argv = ["xvfb-run", "-a", "-s", "-screen 0 1280x1024x24"] + argv
        super().__init__(argv, run_dir, False, stderr_path=run_dir / "stderr.log")
