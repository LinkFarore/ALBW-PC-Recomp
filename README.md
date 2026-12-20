<p align="center">
  <img src="docs/images/banner.png" alt="ALBW PC Recomp" width="900">
</p>

<p align="center">
  <a href="https://github.com/LinkFarore/ALBW-PC-Recomp/releases/latest"><img src="https://img.shields.io/github/v/release/LinkFarore/ALBW-PC-Recomp?label=download&color=4cc38a" alt="Latest release"></a>
  <a href="https://github.com/LinkFarore/ALBW-PC-Recomp/releases"><img src="https://img.shields.io/github/downloads/LinkFarore/ALBW-PC-Recomp/total?color=ecc45c" alt="Downloads"></a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-6f42c1" alt="Windows 10/11 x64">
  <img src="https://img.shields.io/badge/graphics-Vulkan-ac162c" alt="Vulkan">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-lightgrey" alt="GPL-3.0"></a>
</p>

**ALBW PC Recomp** is a native PC version of *The Legend of Zelda: A Link Between
Worlds*, made by **statically recompiling** the 3DS game's code into C++ and running it
on PC. There's no emulator in the loop: the game itself runs as a Windows program, with
a Vulkan renderer, any resolution, controllers, and a layout redesigned for **one
screen**.

> **You need your own copy of the game.** This repository contains no game code or
> assets, and the download is the program only: the game's graphics, sound, text and
> models come from your own decrypted dump of the game, which it reads on first start.

<p align="center">
  <img src="docs/images/after-field.png" alt="Playing on PC: widescreen, single-screen HUD" width="900">
</p>

## Contents

- [Features](#features)
- [One screen instead of two](#one-screen-instead-of-two)
- [Getting started](#getting-started)
- [Controls](#controls)
- [Texture packs](#texture-packs)
- [Troubleshooting](#troubleshooting)
- [Building from source](#building-from-source)
- [Credits](#credits)
- [Legal](#legal)

## Features

| | |
|---|---|
| **Native code** | All ~26,000 functions of the game recompiled ahead of time to C++. |
| **One screen** | The top screen fills the window; the touch screen's buttons, rupees and map become a HUD drawn from the game's own art, and its menus slide in beside the picture. |
| **Picture** | Brightness, contrast, colour and gamma, colour-vision filters and FXAA. |
| **Pause menu** | Start opens Items, Gear, the maps of Hyrule, Lorule and the dungeon you're in, and quick saves on one screen, with the game's own sounds and its music playing on. |
| **Widescreen** | A 16:9 3D view (or 16:10, or the window's own shape) that fills the screen: at 16:9 you see more of Hyrule at the sides instead of black bars. |
| **Any resolution** | Window any size, borderless or exclusive fullscreen, 3D drawn to match your screen (up to 10× the 3DS). |
| **Controllers** | Xbox, PlayStation and other controllers through SDL; every button rebindable. |
| **Windows and Linux** | A Windows zip and a native Linux build (x86-64, Vulkan) from the same source. |
| **No touch screen needed** | Mouse, a controller pointer on the right stick, and one-button shortcuts for everything the stylus did. |
| **In-game menu** | Display, graphics, HUD, texture packs, audio, controls and save states. |
| **Texture packs** | Azahar/Citra packs work as they are; dump the game's textures to make your own. |
| **Save states** | Three slots, plus quick save/load. |
| **Your saves** | Uses the game's own save files: bring them from your 3DS. A damaged save is put back from a backup by itself. |
| **RecompLauncher** | Set up and started from [RecompLauncher](https://recomplauncher.com) with your dump. |

## One screen instead of two

<table>
  <tr>
    <th>3DS (two screens)</th>
    <th>PC</th>
  </tr>
  <tr>
    <td><img src="docs/images/before-field.png" alt="The 3DS layout: two screens stacked"></td>
    <td><img src="docs/images/after-field.png" alt="The PC layout: one widescreen picture with a HUD"></td>
  </tr>
  <tr>
    <td colspan="2" align="center"><sub>The same moment. The X/Y/B buttons, rupees and map come from the touch screen.</sub></td>
  </tr>
  <tr>
    <td><img src="docs/images/menu-items.png" alt="The Items menu beside the picture"></td>
    <td><img src="docs/images/port-menu.png" alt="The port's settings menu"></td>
  </tr>
  <tr>
    <td align="center"><sub>Menus that live on the touch screen slide in beside the picture.</sub></td>
    <td align="center"><sub>The in-game menu (Esc, or Guide / Back+Start on a controller).</sub></td>
  </tr>
</table>

## Getting started

1. **Download** the latest release from the [Releases page](https://github.com/LinkFarore/ALBW-PC-Recomp/releases/latest) (the `windows-x64.zip`, or the `linux-x64.tar.gz`) and unpack it anywhere.
2. **Add your dump**: copy your decrypted *A Link Between Worlds* `.3ds`, `.cci` or
   `.cia` into the same folder (or the folder above it). Any region works: USA, Europe,
   Japan or Korea.
3. **Start `albw.exe`** (`./albw` on Linux). The first start takes a few seconds to prepare the game from
   your dump; the dump stays where it is and is read in place.
4. *(Optional)* **Bring your saves**: put all four of `Save_0.bin`, `Save_1.bin`, `Save_2.bin` and
   `SaveCommon.bin` from your 3DS (backed up with Checkpoint or JKSM) in the `save`
   folder. Without `SaveCommon.bin` the game starts fresh. Each start keeps a copy of
   the `save` folder in `save-backups`.

**Requirements:** Windows 10 or 11 (64-bit) and a graphics card with Vulkan 1.1 (most
cards from 2016 on).

**Versions and languages:** the program works out which version your dump is and uses
that. The USA version has English, French and Spanish; the European version English,
French, German, Italian and Spanish (Esc → Game → *Game language*). The Japanese and
Korean versions are in their own language. Saves work across versions.

**Updating:** from 0.9.1 on, the game checks for a new release when it starts and tells
you when there is one. Press **Esc → About → Download and install**, then **Restart
now**. Only the program's files are replaced; your saves, settings, save states and
texture packs stay as they are. (Coming from 0.9.0, download 0.9.1 once by hand and
unzip it over your old folder.)

## Controls

Every control can be changed in the menu's **Controls** page.

| 3DS | Keyboard | Controller |
|---|---|---|
| Circle Pad | W A S D | Left stick |
| Walk (hold) | Left Shift | (tilt the stick less) |
| D-pad | Arrow keys | D-pad |
| A / B / X / Y | K / J / I / U | A / B / Y / X |
| L / R | Q / E | LB / RB |
| Start / Select | Enter / Backspace | Start / Back |

**The touch screen, without a touch screen:**

| | Keyboard and mouse | Controller |
|---|---|---|
| Touch | Click anything drawn from the touch screen | Right stick moves a pointer, RT touches (hold to drag) |
| Items menu | 1 (or Select) | Back |
| Gear menu | 2 | |
| Irene's bell | 3, or click the bell beside the rupees | LT |
| Zoom the map | M | |
| Show the whole touch screen | Tab | Right stick click |
| Menu | Esc | Guide, or Back + Start |

F1 changes the layout · F2 enhanced colour · F5 / F8 quick save / load · F11 fullscreen

## Texture packs

Put a pack in `load/textures/00040000000EC300/` next to `albw.exe` (the menu's
**Texture packs** page opens the folder; it's the same folder whichever version you
play). Packs made for Azahar or Citra for the USA version work as they are. To make your own, turn on **Dump textures** and restart: the
game writes every texture it uses to `dump/textures/00040000000EC300/`.

## Troubleshooting

- **The game crashed.** `albw.log` next to `albw.exe` says where. If you've started the
  game again since, the crashed run's log is in the `logs` folder, named by its date and
  time (the last 10 sessions are kept). Please
  [open an issue](https://github.com/LinkFarore/ALBW-PC-Recomp/issues/new/choose) and
  attach it (Esc > About > *Copy this session's log* puts the current one on the clipboard).
- **A save file is damaged** (the game crashed while saving): the game puts it back from
  the newest good copy in `save-backups` when it starts, and says so.
- **It runs slowly on a laptop.** The game picks a dedicated graphics card when there is
  one; Esc > Graphics > *Graphics card* shows which is in use.
- **Something looks or behaves wrong.** Run **Run self-test.bat**: it plays through the
  main features by itself (on a copy of your saves) and writes `selftest/report.html`.
- **"Put your decrypted dump in..."** The game didn't find a `.3ds`, `.cci` or `.cia`
  next to it or in the folder above. It has to be decrypted: an eShop `.cia` straight
  from the 3DS is encrypted until GodMode9 decrypts it.
- **Black screen or no window.** Update your graphics driver; the game needs Vulkan.
  `albw.exe --software` uses a (slow) software renderer as a last resort.

## Building from source

The build recompiles the game's code from your dump, so it needs the dump too. See
[docs/BUILDING.md](docs/BUILDING.md) for how it works, the tools, and the Windows
cross-build.

## Credits

- **[TriAevum](https://github.com/coccofresco/TriAevum)** by coccofresco
  (GPL-3.0-or-later): the A32 → C++ recompiler, the 3DS process and service layer and
  the DSP HLE this project is built on.
- **[Azahar](https://github.com/azahar-emu/azahar)** (GPL-2.0-or-later): the PICA GPU
  core, Vulkan renderer and texture packs; also the reference during development.
- **[albw-decomp-ai](https://github.com/7akeem0/albw-decomp-ai)** (MIT): the function
  table and names.
- **[albw-decomp](https://github.com/rickfay/albw-decomp)** by rickfay (GPL-3.0): the
  Ghidra project.
- **[SDL2](https://www.libsdl.org/)** (zlib), **[Dear ImGui](https://github.com/ocornut/imgui)**
  (MIT), **Roboto** (Apache-2.0).

Full notices: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Contributions are
welcome: see [CONTRIBUTING.md](CONTRIBUTING.md).

## Legal

ALBW PC Recomp is a fan project, not affiliated with or endorsed by Nintendo. *The
Legend of Zelda* and *A Link Between Worlds* are trademarks of Nintendo. This repository
contains no game code, data or assets, and none may be added to it. You must own the
game and use your own dump. The project's own code is licensed under the
[GPL-3.0-or-later](LICENSE).
