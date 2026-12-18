# Third-party notices

## TriAevum (GPL-3.0-or-later)

https://github.com/coccofresco/TriAevum. Copyright its contributors.

Adapted files keep their original names (`oot3d_*`) so that they can be compared with
upstream. Local changes are marked `ALBW`.

- `tools/recomp/` comes from `tools/oot3d/native_a32_runtime/` (`whole_aot_*.py`) and
  `upstream/src/oot3d_pack/`. In TriAevum these originate in the author's
  "Zelda3drecomp" project.
- `runtime/recomp/` comes from `tools/oot3d/native_a32_runtime/upstream/recomp/`.
- `runtime/ctr/` comes from `tools/oot3d/native_game_runtime/`,
  `tools/oot3d/native_pica_frontend/`, `tools/three_ds/input/` and
  `tools/ctr_services/`. This includes the DSP HLE
  (`oot3d_native_a32_dsp_hle.*`, `oot3d_native_a32_dsp_memory_adapter.*`).
- `runtime/include/fast/renderer3ds/` comes from
  `runtime/three_ds_recomp/include/fast/renderer3ds/`.
- `runtime/azahar_audio/` comes from `tools/oot3d/third_party/azahar_audio/`
  (TriAevum's subset of Azahar's audio_core HLE mixer, GPL-2.0-or-later; see below and
  `runtime/azahar_audio/LICENSE.txt`), including its serialization stubs.
- `tools/process/build_process_manifest.py` comes from
  `tools/oot3d/native_a32_runtime/build_process_manifest.py`.

TriAevum's iMMERSE/MXAO module and its DLSS integration carry separate permissions.
They are **not** used here.

## albw-decomp-ai (MIT)

https://github.com/7akeem0/albw-decomp-ai, commit 10a229d. Copyright (c) 2026
albw-decomp-ai contributors. Its function table (`funcs.json`) and symbol names
(`shared/symbols.jsonl`) are fetched by `tools/prepare.py` when the game is prepared and
decide which functions the recompiler builds and what they're called in the generated
code. Its MIT licence text is in `licenses/albw-decomp-ai-MIT.txt` (shipped with
releases too). The other regions' function tables in `config/albw-<region>.functions.csv`
are that table carried over to each region's code by `tools/region/` (addresses and
names only), with the names from both projects below.

## albw-decomp (GPL-3.0)

https://github.com/rickfay/albw-decomp, commit 9703ac2. Function names from its Ghidra
project (`baserom.elf.xml`), fetched the same way.

## Azahar (GPL-2.0-or-later)

https://github.com/azahar-emu/azahar, commit 219d743a. Copyright the Citra Emulator
Project and the Azahar Emulator Project.

- **In the game:** the `video_core` library (PICA core, Vulkan and software
  rasterizers, rasterizer cache) and `citra_common`, linked from an Azahar build tree.
  The port's GPU front half (`runtime/gpu/albw_gpu_pica.cpp`), Vulkan presenter
  (`runtime/gpu/albw_gpu_vulkan.cpp`) and the ExeFS code decompressor
  (`runtime/albw/albw_rom.cpp`) are adapted from Azahar's `gpu.cpp`,
  `renderer_vulkan.cpp` and `ncch_container.cpp`.
  `patches/azahar-mingw-cross.patch` is applied for Windows builds, and
  `patches/azahar-custom-textures-title.patch` lets texture packs work without an
  emulated kernel (the title ID is given by the port).
  `patches/azahar-custom-textures-backport.patch` backports two later Azahar fixes
  (16811978b, 28c6f9923: stale asynchronous texture-pack uploads crashed on NVIDIA). Azahar
  had moved to GPL-3.0-or-later by then, so those changes are GPL-3.0-or-later.
- **For development only:** the libretro core is the reference emulator
  (`tools/ref/`, not shipped). It is built with `ENABLE_BUILTIN_KEYBLOB=OFF` and patched
  with three exported functions for memory and register access
  (`patches/azahar-libretro-reference.patch`).

Azahar's own dependencies linked into the game: Boost (BSL-1.0), fmt (MIT), xxHash
(BSD-2-Clause), Zstandard (BSD-3-Clause), Crypto++ (BSL-1.0), glslang (BSD-3-Clause and
others), SPIRV-Tools (Apache-2.0), sirit (BSD-3-Clause), Vulkan-Headers (Apache-2.0) and
VulkanMemoryAllocator (MIT).

## Dear ImGui (MIT)

https://github.com/ocornut/imgui, v1.91.8. Copyright Omar Cornut. The in-game menu.
Vendored in `runtime/third_party/imgui/` (core, SDL2 and Vulkan backends) with its
`LICENSE.txt`.

## Roboto (Apache-2.0)

Roboto Medium, Christian Robertson / Google, the copy distributed with Dear ImGui.
The menu's font, embedded in the program. `runtime/third_party/fonts/LICENSE-Roboto.txt`.

## RocknRoll One (SIL OFL 1.1)

RocknRoll One, Copyright 2020 The RocknRoll Project Authors
(https://github.com/fontworks-fonts/RocknRoll), the latin and latin-ext subsets as
packaged by Fontsource, merged into one TTF. The Text font option: the game's letters
redrawn in it, embedded in the program. `runtime/third_party/fonts/LICENSE-RocknRollOne.txt`.
Its glyphs are drawn with stb_truetype (public domain / MIT), the copy vendored with
Dear ImGui (`imstb_truetype.h`).

## Reggae One (SIL OFL 1.1)

Reggae One, Copyright 2020 The Reggae Project Authors
(https://github.com/fontworks-fonts/Reggae), the latin, latin-ext and cyrillic subsets as
packaged by Fontsource, merged into one TTF. A choice of the Text font option, embedded in
the program. `runtime/third_party/fonts/LICENSE-ReggaeOne.txt`.

## Cinzel (SIL OFL 1.1)

Cinzel Bold, Copyright 2020 The Cinzel Project Authors
(https://github.com/NDISCOVER/Cinzel). The title lettering in the banner and social
preview, drawn by `packaging/icon/make_banner.py`. `packaging/icon/fonts/OFL-Cinzel.txt`.

## lodepng (zlib) and dds-ktx (BSD-2-Clause)

Built from Azahar's `externals/` with Azahar's `core/frontend/image_interface.cpp` to
read texture packs and write texture dumps.

## SDL2 (zlib)

https://www.libsdl.org/. Window, input and audio output.

## Unicorn Engine (GPL-2.0)

https://www.unicorn-engine.org/

Used only by the development differential tester (`albw-difftest`). It is never part
of the game: its ARM build contains GPL-2.0-only files.

## nlohmann/json (MIT)

https://github.com/nlohmann/json
