<p align="center">
  <img src="docs/images/banner.png" alt="ALBW PC Recomp" width="900">
</p>

<p align="center">
  <a href="https://github.com/LinkFarore/ALBW-PC-Recomp/releases/latest"><img src="https://img.shields.io/github/v/release/LinkFarore/ALBW-PC-Recomp?label=download&color=4cc38a" alt="Latest release"></a>
  <a href="https://github.com/LinkFarore/ALBW-PC-Recomp/releases"><img src="https://img.shields.io/github/downloads/LinkFarore/ALBW-PC-Recomp/total?color=ecc45c" alt="Downloads"></a>
  <img src="https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20x64-6f42c1" alt="Windows and Linux x64">
  <img src="https://img.shields.io/badge/graphics-Vulkan-ac162c" alt="Vulkan">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-lightgrey" alt="GPL-3.0"></a>
</p>

**ALBW PC Recomp** is a native PC version of *The Legend of Zelda: A Link Between
Worlds*. The 3DS game's code has been **statically recompiled** into C++, so the game
itself runs as a Windows or Linux program: no emulator in the loop. It has a Vulkan
renderer, any resolution, widescreen and controllers, and it's **redesigned for one
screen**: everything the touch screen did is drawn into a single picture, from the game's
own art.

> **You need your own copy of the game.** This repository contains no game code or
> assets, and the download is the program only: the game's graphics, sound, text and
> models come from your own decrypted dump of the game, which it reads on first start.

<p align="center">
  <img src="docs/images/after-field.png" alt="Playing on PC: one widescreen picture with the HUD drawn from the game's art" width="900">
</p>

## Contents

- [3DS and PC side by side](#3ds-and-pc-side-by-side)
- [The pause menu](#the-pause-menu)
- [Features](#features)
- [Getting started](#getting-started)
- [Controls](#controls)
- [Texture packs](#texture-packs)
- [Troubleshooting](#troubleshooting)
- [Building from source](#building-from-source)
- [Credits](#credits)
- [Legal](#legal)

## 3DS and PC side by side

The left column is the game as the 3DS shows it, with both screens. The right is
the same moment on PC. Every PC shot is at 1920×1080.

<table>
  <tr>
    <th width="34%">3DS</th>
    <th width="66%">PC</th>
  </tr>
  <tr>
    <td><img src="docs/images/before-field.png" alt="The 3DS: two screens"></td>
    <td><img src="docs/images/after-field.png" alt="PC: one widescreen picture with a HUD"></td>
  </tr>
  <tr>
    <td colspan="2"><b>In the field.</b> The top screen fills a 16:9 window and shows more of
    Hyrule at the sides. The touch screen's item buttons, rupees and map become a HUD
    around the edges: the X/Y/B buttons sit where the 3DS buttons are, the minimap is
    the game's own map picture with Link on it, and the rupee counter uses the game's
    own digits. Pieces fade in and out when the game shows or hides them.</td>
  </tr>
  <tr>
    <td><img src="docs/images/before-title.jpg" alt="The 3DS title screen"></td>
    <td><img src="docs/images/after-title.jpg" alt="PC title screen"></td>
  </tr>
  <tr>
    <td colspan="2"><b>The title screen.</b> The game's "Press A" moves from the touch screen
    to a plate under the logo, showing <i>your</i> button: a key, or your controller's
    button. The A, B, X, Y, L and R icons in the game's own text work the same way
    (Xbox and Nintendo letters, or PlayStation's ✕ ○ □ △).</td>
  </tr>
  <tr>
    <td><img src="docs/images/before-files.jpg" alt="The 3DS file select"></td>
    <td><img src="docs/images/after-files.jpg" alt="PC file select"></td>
  </tr>
  <tr>
    <td colspan="2"><b>Choosing a file.</b> The file list comes up as a panel over the picture,
    with the top screen's details of the file below it. The story told over paintings
    at the title gets its words as captions.</td>
  </tr>
  <tr>
    <td><img src="docs/images/before-items.jpg" alt="The 3DS Items screen"></td>
    <td><img src="docs/images/menu-items.png" alt="PC pause menu: Items"></td>
  </tr>
  <tr>
    <td colspan="2"><b>Items.</b> On the 3DS you drag items onto X and Y on the touch screen.
    On PC, Start opens a pause menu drawn from the game's own art: pick an item and press
    X or Y to equip it. Its description is the game's own text.</td>
  </tr>
  <tr>
    <td><img src="docs/images/before-dungeon.jpg" alt="The 3DS in a dungeon"></td>
    <td><img src="docs/images/after-dungeon.jpg" alt="PC in a dungeon"></td>
  </tr>
  <tr>
    <td colspan="2"><b>In a dungeon.</b> The minimap shows the floor Link is on, drawn from the
    game's own floor pictures on the touch screen's stone panel. Rooms you haven't been to
    stay dark, and the stairs, the entrance and Link are marked, as on the 3DS.</td>
  </tr>
</table>

## The pause menu

Start opens it; L and R change pages. The game's music plays on and its menu sounds
play. Everything works with a controller, the keyboard or the mouse, and the button
prompts show your own buttons.

<table>
  <tr>
    <td width="50%"><img src="docs/images/pause-gear.jpg" alt="Gear: equipment, pendants, treasures"></td>
    <td width="50%"><img src="docs/images/pause-map.jpg" alt="Map of Hyrule"></td>
  </tr>
  <tr>
    <td align="center"><sub><b>Gear</b>: your equipment, pendants and collections, with the game's descriptions.</sub></td>
    <td align="center"><sub><b>Map</b>: Hyrule and Lorule from the game's own maps, zoomable, Link where he is, the weather vanes you've found; fly to one with Irene.</sub></td>
  </tr>
  <tr>
    <td><img src="docs/images/pause-dungeon-map.jpg" alt="Dungeon map with floors"></td>
    <td><img src="docs/images/pause-saves.jpg" alt="Quick saves"></td>
  </tr>
  <tr>
    <td align="center"><sub><b>Dungeon map</b>: every floor (up and down to change), the rooms you've seen, your keys.</sub></td>
    <td align="center"><sub><b>Saves</b>: three quick-save slots with where, when, hearts and rupees.</sub></td>
  </tr>
</table>

## Features

| | |
|---|---|
| **Native code** | All ~26,000 functions of the game recompiled ahead of time to C++. |
| **One screen** | The touch screen becomes a HUD and a pause menu drawn from the game's own art. The title, file select and the opening story fit on one screen too. Tab shows the whole touch screen beside the picture whenever you want it. |
| **Pause menu** | Items, Gear, the maps of Hyrule, Lorule and the dungeon you're in, and quick saves, with the game's sounds and music. |
| **Your buttons** | The game's button icons, in its text and on the title, show the keys or controller buttons you actually press. |
| **Widescreen** | A 16:9 view that shows more at the sides, or 16:10 to fill a Steam Deck, or the window's own shape. The 3DS's 5:3 is there too. |
| **Any resolution** | Any window size, borderless or exclusive fullscreen, 3D drawn to match your screen (up to 10× the 3DS). Laptops use their dedicated graphics card. |
| **Colour and light** | Brightness, contrast, colour and gamma, and colour-vision filters (red-, green- or blue-weak). |
| **Screen filters** | Scanlines, an LCD grid or a CRT look on the 3DS's pixels, the 3DS screen's colours, a glow, edge smoothing (FXAA), and Original 3DS sharpness (crisp 400 × 240 pixels), with presets and a before/after preview. |
| **HUD your way** | Put the hearts, energy gauge, rupees, item buttons and minimap in any corner or edge middle: presets (Port default, Classic Zelda, Minimal, 3DS-like) or profiles you save, never overlapping. Hide any of them; size and opacity for the minimap. |
| **Controllers** | Xbox, PlayStation, Switch and other controllers through SDL. Every button can be changed, and there's a Walk key, a stick dead zone and a trigger press point. |
| **No touch screen needed** | Mouse, a controller pointer on the right stick, and one-button shortcuts for everything the stylus did. |
| **Your saves** | The game's own save files: bring them from your 3DS. Each start keeps a backup, and a damaged save is put back from it by itself. |
| **Save states** | Three slots, plus quick save and load. |
| **Texture packs** | Azahar/Citra packs work as they are; dump the game's textures to make your own. |
| **Every version** | USA, Europe, Japan and Korea from one download, in every language the game has. |
| **Windows and Linux** | A Windows zip and a native Linux build (x86-64, Vulkan) from the same source. Works with [RecompLauncher](https://recomplauncher.com). |

<p align="center">
  <img src="docs/images/port-menu.png" alt="The PC menu (Esc): display, graphics, HUD, controls and more" width="700"><br>
  <sub>The PC menu (Esc, or Guide / Back+Start on a controller): display, graphics, HUD,
  texture packs, audio, controls and save states.</sub>
</p>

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

**Requirements:** Windows 10 or 11 (64-bit), or a 64-bit Linux with glibc 2.38 or newer
(Ubuntu 24.04, Fedora 39 and later), and a graphics card with Vulkan 1.1
(most cards from 2016 on).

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
