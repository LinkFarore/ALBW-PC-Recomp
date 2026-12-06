# A Link Between Worlds on one screen: design

The question for every scene, as for Phantom Hourglass: *how would this look if A Link
Between Worlds had been made for one screen?* Not "where does the second 3DS screen
go", but "what does the player need to see here, and how would a single-screen Zelda
show it?"

ALBW is an easier case than PH. You play it with buttons on the top screen; the touch
screen is a status board and a menu. Most of its jobs already have a single-screen
answer in *A Link to the Past*, the game it was designed after.

Status: v1 in playtest 1 (2026-10-19); **v2 HUD** built from playtest feedback
(below). Checked on native runs at Lorule Castle (File 1) and through the new-game
intro in Link's house. The other contexts still need checking.

## Playtest 1 feedback and the v2 HUD

Playtest feedback: lighting looked flat; the minimap covered the A-button prompt and looked
"lazily cropped"; hearts belong top-left as in other Zelda games; the item meter can
stay; the X/Y/B buttons and rupees looked lazily cropped; audio stuttered.

| Piece | v2 |
|---|---|
| Hearts | **Top-left**, rows growing down, keys under them. Done in the game's own layout: `Gm_MainGameSceneT.bflyt` pane positions are changed as the file is read from the RomFS (`runtime/albw/albw_romfs_patch.cpp`; the dump is untouched). Its animations are flattened to match: the 28 px shift before the energy gauge exists, the 14 px lift for two rows, the 30 px Up/Down lift, and InOut now slides up instead of down |
| A prompt | Moved by the same patch to **the bottom of a button diamond** top-right, scaled 0.72 |
| X / Y / B | The diamond's top, left and right (a controller's face buttons): the rings cropped in **ellipse masks** with soft edges and shadows, their letter badges separately; B gets a drawn gold ring to match |
| Rupees | Rounded plaque, **bottom-left** beside the energy gauge |
| Minimap | **Bottom-right** (the A prompt has moved away), the map without its parchment border, rounded, in a gold frame |
| Visibility | Each piece shows only when the touch screen shows it: a 160×120 copy of the bottom screen is read back every frame without stalling (three in flight) and checked per piece (brightness; X/Y by their gold ring, absent before items can be set). Pieces fade over 8 frames. The **rupees and minimap step aside while a message window is open** (scene +0x5B8) |
| Lighting | The flat, dark lighting seen in playtesting was a **Windows-only bug**: Azahar's `f16` conversion through `_Float16` gives wrong values in the MinGW/clang build, so light vectors came out near zero (Linux, where the comparisons ran, was fine). Fixed in `patches/azahar-mingw-cross.patch` (playtest 3). **F2** still adds an optional look (contrast S-curve, +30% colour, soft vignette); off by default |

The layout follows a context change only once it has held (6 frames for menus,
90 for "no field UI"): loads pass through other states briefly, and following
them at once flashed the touch screen over the picture (playtest 2's flicker).

The **item panel** (getting an item: "Equip it on the Touch Screen") replaces the map
in the field mode; it's recognised from the thumbnail (≥70% of the map area tan,
against ≤25% for field maps) and counts as a menu: both screens side by side.

Playtest 3's "touch screen flickering over the game" (most often on sword hits) was
async shader compilation: draws whose pipeline was still compiling were skipped, and
the render target still held the touch screen, which the game renders first into the
same buffer. Shaders compile synchronously again.

Lower-screen mode 12 is the field before the Items/Gear tabs are unlocked (the
start of the game); it counts as field.

## What the bottom screen does

Seen on the native build (field, Lorule):

| Element | Where (bottom screen, 320×240) | Job |
|---|---|---|
| Map | centre, ~200×200 parchment | where you are; weather vanes; pins; Hint Ghosts |
| Rupees | top-right | count |
| X / Y item slots | right edge, two rings | what the buttons do |
| B (sword) | bottom-right | what B does |
| Zoom (+) | top-left | map zoom |
| Hint Ghost / Hint Glasses | left, under zoom | hints (Play Coins) |
| Pins (count) | left, lower | drop map pins |
| Triforce button | bottom-right of the map | Hyrule/Lorule map toggle (to verify) |
| Bell | bottom tab, left | Irene's bell: weather-vane warp |
| Gear / Items | bottom tabs | the two menus (full bottom screen) |

The top screen holds the 3D view, hearts (bottom-left, two rows) and the energy gauge
(purple, left).

## Principles

1. **One picture.** A 16:9 image (or the chosen aspect). A raw 3DS screen is never
   shown as a box inside another one.
2. **The top screen is the game.** It fills the picture: widescreen when that's done,
   pillarboxed until then.
3. **The bottom screen becomes what it's for.** Item slots and rupees become HUD.
   The map becomes a minimap. The Items and Gear menus become pause pages.
4. **Sized by importance.** HUD at full readable size at the edges; the minimap in a
   corner; menus large.
5. **Decided from game state**, not per-scene hacks. Context comes from the game's
   own mode (menu open, event or cutscene running, map open).
6. **Input follows the picture.** Every touch-only control gets a button. The mouse
   still works on anything drawn from the bottom screen and maps back to its touch
   coordinates.

## Contexts

| Context | 3DS shows | Single screen |
|---|---|---|
| Field and dungeons | top: 3D + hearts/energy; bottom: map, items, rupees, buttons | Top screen full size. **Item cluster** (X, Y, B rings with their icons) top-right, cropped from the bottom screen at its pixel art, enlarged. **Rupees** under it. **Minimap** bottom-right: the map region cropped (parchment margin trimmed), framed, slightly transparent. Hidden during events and cutscenes; it fades with the picture. **Map peek** (held button) enlarges it over a dimmed view without pausing. |
| Items / Gear menus | bottom: the grid; top: the item's description over black (the 3D view is hidden) | v1: **both screens side by side**, as large as they fit. The description stays readable next to the grid. Later: one parchment board, as in PH. Touch targets work with the mouse. |
| Full map (zoomed, weather-vane warp with the bell) | bottom: map; top: game or info | Map page like the menus: the map large, the top screen's info panel (if any) beside it. |
| Dialogue | top: text box over 3D | Nothing extra; it's already on the main view. |
| Cutscenes | top: 3D; bottom: static or dark | Main view only. |
| Wall merging | top: 3D side view | Main view only (to verify that the bottom shows nothing needed). |
| Ravio's shop | bottom: item list (to verify) | Pause-page treatment while it's open. |
| File select and title | top: logo/3D, then the file's details; bottom: "Press A", then the file list | v1: both screens side by side. Later: one board, as in PH. |
| Hint Ghosts (Hint Glasses on) | ghosts in the 3D view; bottom: prompt (to verify) | Main view; any bottom prompt as a small overlay. |

## Controls the touch screen used to own

Done; the audit is in `docs/controls.md`. Everything is reachable three ways: the mouse
on anything drawn from the touch screen, the controller's pointer (right stick + RT,
bringing the touch screen up while it's used), and one-press shortcuts for the frequent
ones (Items, Gear, Irene's bell, map zoom). Select already opens the Items menu and B
closes it; item assignment uses the game's own cursor + X/Y.

## Implementation plan

- **Compositor in the presenter.** The Vulkan presenter already draws each 3DS screen
  as a textured quad with a source rectangle and an opacity. The single-screen layout
  is a list of such quads: the top screen, then crops of the bottom screen (item
  cluster, rupees, minimap) placed at the edges, plus frames and dimming quads.
- **Context from memory.** `runtime/albw/albw_context.cpp`: `*(0x7142C8)` is the
  scene; its +0x80 is the lower-screen UI object (vtable 0x6F1690), null on the title
  and file select; the UI object's +0x176 is the lower-screen mode (13 field, 5 Items,
  1 Gear). Field gives the HUD layout; any other mode, or no UI object, gives side by
  side (mode 12, the early field, counts as field). The scene's +0x5B8 (u8) is 1
  while a message window is up. Still to find: the zoomed map, shops.
- **Input mapping.** Buttons synthesise touches at the bottom-screen coordinates of
  the matching control, reading positions from the same layout tables as the
  compositor, so the two can't drift apart.
- **Widescreen** after that: widen the 3D projection and move the top-screen HUD
  anchors outward, as on PH.
