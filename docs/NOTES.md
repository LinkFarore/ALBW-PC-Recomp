# Engineering notes

Facts about the game and the port that later work depends on. Addresses are for ALBW
USA (`code.bin` SHA-1 `e6ab7d66…604b`).

## Code image

| Item | Value |
|---|---|
| Base | 0x00100000 |
| `.text` | 5,841,180 bytes, 0x593000 mapped |
| `.rodata` | at 0x00693000 |
| `.data` | at 0x006FF000 |
| `.bss` | 555,588 bytes |
| Compiler | armcc 4.1 b1049 (from the matching decomp) |

- **Functions:** 25,986 starts from 7akeem0/albw-decomp-ai. The recompiler builds
  26,022 functions (adding a few synthetic ones), 259k blocks and 1.34 M
  instructions. All have closed control flow.
- **Thumb:** only the armcc C runtime is Thumb, in 39 ranges covering about 4.3 KB:
  - 0x100054–0x100AC4, interleaved with ARM;
  - 0x300028–0x3010C4 (printf formatting).
  These ranges are Ghidra's TMode ranges minus three 4–6 byte false positives at
  0x3292B2, 0x610040 and 0x656348. They run on `runtime/albw/albw_thumb.cpp`, and
  ARM code calls into them with `BLX #imm` (18 targets).
- **No-return call:** 0x114D80 (panic/abort). Callers put literal pools right after
  the `BL`.
- **False entries:** 0x307A54 and 0x5FC994 are data words that look like code
  pointers.

## OS usage

- **System calls** (call sites in the code): 0x01, 03, 08, 09, 0A, 0B, 13, 14, 17,
  18, 19, 1E, 1F, 20, 21, 22, 23 (75), 24 (18), 25, 27, 28 (34), 2D, 32 (118), 35,
  37, 38, 3A, 3C.
  - TriAevum's host lacked 0x03, 0x0B, 0x13, 0x1E, 0x20, 0x24, 0x35, 0x37 and 0x3C.
    They are added in `runtime/albw/albw_svcs.cpp`.
  - Wait timeouts were added too: 0 means poll; a positive value sets a deadline,
    after which the call returns 0x09401BFE.
- **Services** referenced: APT:U, fs:USER, gsp::Gpu, dsp::DSP, cfg:u, hid:USER, ndm:u,
  ptm:u, cecd:u.
  - ptm:u and cecd:u are stubs (`albw_services.cpp`) that log each new command.

## Saves

- Plain data: `Save_0..2.bin` at 5,636 bytes each, plus `SaveCommon.bin` (512 bytes).
- Checkpoint backups from the EUR game (folder 0x00EC4) load fine in the USA version
  (checked in Azahar).
- The test saves: slots 0 and 1 are at Ganon (final boss); slot 2 (File 2, Hero mode) is in
  Lorule Castle.

## Reference harness

- `tools/ref/ref.c` with Azahar's libretro core, software renderer and default layout:
  400×480, top screen above bottom.
- The save directory is
  `save/Azahar/sdmc/Nintendo 3DS/0…0/0…0/title/00040000/000ec300/data/00000001/`.
- Speed is about 48 fps with the CPU idle and about 3 fps while a compile is running
  (2-core container).
- Booting reaches the title screen ("Press Ⓐ") by about frame 1,200.
- From the title: A → file list, A → "Start with this file?", A (Begin) → loads in.

## UI state (single-screen layout)

- `*(0x007142C8)` is the current scene object. In the game scene its +0x80 is the
  lower-screen UI object (vtable 0x006F1690); on the title and file select it's null.
- The UI object's +0x176 (u16) is the lower-screen mode: 13 field, 5 Items menu,
  1 Gear menu. +0x170 is the rupee count it shows.
- The game's heap is in the linear heap (0x14000000); the regular heap is barely used.
- Field bottom-screen pieces (pixels): rupees (258,4)-(319,26), X ring (258,44)-(319,105),
  Y ring (258,108)-(319,170), B (280,170)-(319,210), map (52,8)-(252,196).

## Performance (build machine, 2 cores)

- Software rasterizer: ~90 ms of a ~100 ms frame. Guest code at -O0: ~10 ms.
- Windows -O2 build, no rasterization (under Wine): ~7 ms per frame.

## Windows build pitfalls

- **`_Float16` on MinGW (clang 18 + GCC 13 libgcc):** Azahar's `Pica::Float<10,5>::FromRaw`
  bit-casts to `_Float16` when `__FLT16_MANT_DIG__` is defined. In the MinGW build the
  conversion gave wrong values at run time (0x381e → 0.037 instead of 0.515), zeroing
  fragment lighting in both renderers. A standalone test compiled with the same
  toolchain at -O2 was fine, so it depends on context; the patch simply skips the
  `_Float16` path on MinGW. Found by tracing identical triangles and register state
  on both platforms, then running `SwRenderer::ComputeFragmentsColors` alone.
- The linear heap is mapped as one host block on the first linear allocation (the GPU
  addresses it physically and may read across allocations).

## The menu, texture packs (Playtest 5)

- **Menu**: Dear ImGui 1.91.8 (`runtime/third_party/imgui`), SDL2 platform backend in the
  game, Vulkan backend in `albw_gpu_vulkan.cpp`. The draw data is recorded inside the
  presenter's render pass on Azahar's scheduler worker, so `Present` waits for the worker
  when the overlay drew (`WaitWorker`) before the frontend starts the next ImGui frame.
  Vulkan entry points come from Azahar's dispatcher (`IMGUI_IMPL_VULKAN_NO_PROTOTYPES`);
  the font texture is uploaded at init under `Scheduler::submit_mutex`. While paused the
  frontend calls `Gpu::Redraw` (present the last frame again).
- **Live settings**: resolution, texture filter and texture packs go through Azahar's
  `Settings::values`; `RasterizerCache::TickFrame` notices and rebuilds. Vsync: the
  present window recreates the swapchain. Async shaders and texture dumping are read at
  construction only (next start).
- **Texture packs**: Azahar's `CustomTexManager` asked the kernel for the title ID;
  `patches/azahar-custom-textures-title.patch` adds `SetProgramId`. `FileUtil::SetUserPath`
  is the program's folder, so packs are `load/textures/00040000000EC300/` and dumps
  `dump/textures/00040000000EC300/`. `FindCustomTextures` runs once (at start, or the
  first time packs are turned on); it doesn't rescan. Checked under wine: 187 textures
  dumped in Lorule Castle; four recoloured 2× replacements showed up, and turning packs
  off live restored the originals.
- **Wine in a fresh container**: wine 9.0 aborts (`free(): invalid pointer`) creating a
  prefix when `/run/user/$UID` doesn't exist. `mkdir -p /run/user/0 && chmod 700` fixes it.

- **Texture-pack crash on NVIDIA (build 6 report)**: `albw.log` showed an access violation
  in nvoglv64.dll inside the barrier recorded by `Surface(TextureRuntime&, SurfaceBase&,
  Material*)` on the scheduler worker. At 219d743a an asynchronously decoded texture is
  uploaded with `swap_and_insert` on a surface slot that may have been unregistered and
  reused since (the ASSERT that guards it is compiled out in release). Fixed upstream in
  28c6f9923; backported (`patches/azahar-custom-textures-backport.patch`, with 16811978b).
  Lavapipe under wine never hit it.
- **Crash reports**: `albw.log` (console tee through a CRT pipe; a first version with
  Win32 handles garbled the file under wine) and an unhandled-exception filter that walks
  the stack with `RtlVirtualUnwind`. Keep the unstripped exe of each build and run
  `llvm-symbolizer-18 --obj=albw-unstripped.exe 0x140000000+offset`.

## Release preparation (0.9.0)

- **Lower-screen modes, corrected**: before Irene's bell the field is mode 12 and the
  Items/Gear menus are modes **4 and 0**; after it, 13, 5 and 1. (The self-test caught
  it; the layout's context only distinguishes field from not-field, so it was right.)
- **Text** (`albw_text_patch.cpp`): US_English/*.szs are Yaz0 SARCs of MSBT files
  (15,013 messages). Only four touch-screen instructions are reworded (the lamp's
  item-get text, the Maiamai about the Maiamai Map, Ravio about the Quick Equip slider,
  the name-entry guide). The SARC is rebuilt, Yaz0-compressed again (greedy hash-chain
  matcher, slightly smaller than Nintendo's), and appended past the RomFS view:
  `RomFsPatcher::ReplaceFile` points the file's metadata entry there and the file
  service exposes `AlbwRomFsExtraSize` extra bytes, filled by the read hook.
- **Widescreen** (`albw_widescreen.cpp`): perspective cameras are objects with vtable
  0x006F6FFC; SetPerspective (0x0049840C: near, far, fovy, aspect) and the constructor
  (0x00498564) store the aspect at +0xAC and set +0x04 (projection dirty). The six
  `vldr` of 5/3 in code.bin feed these calls. The port scans the linear heap for the
  vtable after scene changes and once a second, writes 16/9 while the field is shown and
  5/3 otherwise, and the presenter draws the top screen 16:9 (`LayoutState::TopStretch`).
  Code constants can't be patched at run time to the same effect: writing the literals
  (with `hostwrite`) didn't change the view, and patching all seven crashed at the file
  select.
- **Self-test** (`albw --selftest [--soak MIN]`, `albw_selftest.cpp`): a second copy of
  the program in control mode, driven over pipes; HTML report with pictures; catches
  crashes, hangs and the exit code. Plays on a copy of the saves.
- **Crash reports**: also `abort()` and `std::terminate` (SIGABRT handler); the exe is a
  windows-subsystem program (no console; `--console` opens one); icon and version
  resource from `packaging/albw.rc.in`.
- **Shader cache**: Azahar's disk shader cache and the driver pipeline cache are on
  (`shaders/vulkan/`, next to the program).
- **Play Coins**: kept at 300 in `extdata_f000000b/gamecoin.dat` (u16 at +4) unless
  turned off, since a PC has no pedometer and Hint Ghosts cost coins.
