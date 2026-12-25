# Building ALBW PC Recomp

You need your own decrypted dump of the game to build: the build recompiles its code.
Nothing made from it may be committed or shared outside a release build.

The program can carry the code of several of the game's regions at once (USA,
European, Korean, Japanese) and uses the one that matches the player's dump. Each
region you want in a build needs that region's dump.

## How it works

1. **Intake.** The game reads a decrypted `.3ds`/`.cci` (or decrypted `.cia`) on
   first run (`runtime/albw/albw_rom.cpp`), works out its region from the product
   code, extracts `code.bin` and the icon, and writes a process manifest from that
   region's template (`config/albw-<region>.process.json`). No console keys are
   used or accepted. `tools/intake/intake.py`
   does the same for development, and also unpacks the RomFS.
2. **Recompiler** (`tools/recomp/`). It translates every ARM function in `code.bin`
   (about 26,000) into C++ with whole-program control-flow recovery. The recompiler
   comes from TriAevum (see below) and is driven by `config/albw-<region>.json`.
   - A small part of the game is left untranslated: 39 Thumb ranges of the C runtime.
     They run on the port's own Thumb interpreter (`runtime/albw/albw_thumb.cpp`).
3. **Runtime** (`runtime/`). It stands in for the 3DS:
   - the process, memory and threads, system calls and OS services (filesystem,
     graphics, input, DSP), from TriAevum with ALBW additions (`runtime/albw/`);
   - the GPU: Azahar's PICA core with its Vulkan or software rasterizer
     (`runtime/gpu/`), presented by the port's own compositor;
   - audio: TriAevum's DSP HLE over Azahar's audio_core mixer code.
4. **Presentation** (`runtime/albw/albw_layout.cpp`, `albw_main.cpp`). The window,
   input, audio output and the single-screen layout. Design notes are in
   `docs/single-screen-design.md`.

## Other regions

The function table the recompiler starts from (7akeem0/albw-decomp-ai) is for
the USA version. `tools/region/` carries it over to another region by comparing
the two programs:

1. `map_functions.py` lines the two `code.bin`s up (branch offsets and pointers
   masked out) and finds each USA function in the other region.
2. `make_region_config.py` writes `config/albw-<region>.json` and
   `config/albw-<region>.functions.csv` (addresses and names only) and lists
   anything it had to work out another way.
3. `translate.py` finds the other region's address for the few game addresses
   the port reads (`runtime/albw/albw_region.cpp`).
4. `make_process_template.py` makes `config/albw-<region>.process.json`, and
   `gen_region_tables.py` writes `runtime/albw/albw_region_tables.inc`.

Then `tools/prepare.py DUMP WORK --region <region> --suffix <region>` recompiles it.

## Tools for development

- `albw-headless`: the game without a window, on the software rasterizer, with a
  line protocol (`--control`: frames, input, memory, screenshots, savestates, WAV
  recording) shared with the reference harness.
- `tools/ref/`: a libretro frontend for Azahar used as the reference. It drives the
  original game over the same protocol.
- `tools/harness/`: Python client for both (`Ref`, `Native`, `Game`).
- `runtime/albw/difftest_main.cpp`: differential tests of recompiled functions against
  Unicorn (development only).

## Building

Linux (the release build is made this way, natively with clang 18):

```
python3 tools/prepare.py usa.cci work --region usa --suffix usa   # into work/generated
python3 tools/prepare.py eur.cci work-eur --region eur --suffix eur  # optional, likewise kor/jpn
cmake -S . -B build -G Ninja -DALBW_GENERATED_DIR=work/generated \
  -DALBW_GENERATED_DIR_EUR=work-eur/generated \
  -DAZAHAR_BUILD_DIR=/path/to/azahar/build -DALBW_AZAHAR_LIBRETRO=OFF \
  -DALBW_ENABLE_VULKAN=ON -DALBW_BUILD_GAME=ON -DALBW_SDL2_FROM_AZAHAR=ON \
  -DALBW_BUILD_DIFFTEST=OFF -DALBW_GENERATED_OPT=-O2
ninja -C build albw
```

The Azahar tree for it is a plain Linux build of the same commit with the same
patches (`-DENABLE_QT=OFF -DENABLE_LIBRETRO=OFF -DENABLE_OPENGL=OFF -DENABLE_VULKAN=ON
-DENABLE_LTO=OFF -DUSE_SYSTEM_SDL2=OFF`); only its static libraries are needed (the
list is in `CMakeLists.txt`). The program links the C++ runtime statically; it needs
the glibc of the system it was built on (2.38 on Ubuntu 24.04) or newer.

The GPU links Azahar's `video_core` from an Azahar build tree (commit 219d743a, built
with `-DENABLE_VULKAN=ON -DENABLE_LTO=OFF`). Generated code builds at `-O0` by
default; release builds use `-DALBW_GENERATED_OPT=-O2`.

Windows builds are cross-compiled from Linux with clang and MinGW-w64
(`cmake/mingw-w64-clang.cmake`). Azahar and SDL2 are built with the same toolchain;
`patches/azahar-mingw-cross.patch` is needed for Azahar. For texture packs, also apply
`patches/azahar-custom-textures-title.patch` and
`patches/azahar-custom-textures-backport.patch`, and for the Text font option
`patches/azahar-memory-textures.patch` (all four to Azahar 219d743a, in that order, with
`git apply`). Configure the port with `-DALBW_BUILD_GAME=ON -DALBW_SDL2_FROM_AZAHAR=ON` to
use the static SDL2 from the Azahar build tree.


## Releases

`tools/package_release.sh BUILD_DIR` makes `dist/ALBW-PC-Recomp-vX.Y.Z-windows-x64.zip`
from a Windows build, or `dist/ALBW-PC-Recomp-vX.Y.Z-linux-x64.tar.gz` from a Linux one
(the stripped program, README, licences, the self-test launcher), and keeps the
unstripped program next to it: crash reports in `albw.log` give `albw.exe+0x...` offsets,
which `llvm-symbolizer --obj=<unstripped exe> 0x140000000+offset` turns into function
names.

The package also carries `albw-functions.map` (`tools/make_function_map.py`, made from
the unstripped program): where each recompiled game function lies in the program. With
it, the crash handler names the game function of each stack frame and adds a line such
as `[crash] in the game's code: game function sub_003CD328 at 0x003cd328 (usa)`. Its
first line holds the offset of `albw::InstallCrashHandler` and the program's code size,
so a map from another build is noticed and left out; its last line marks the end of the
code, so a map cut short is noticed too. `ALBW_CRASH_TEST=game` (or `game:N`, the Nth call) makes the
game crash inside a call from the game's code, to check the report.
