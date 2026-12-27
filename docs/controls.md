# Touch-screen controls without a touch screen

An audit of everything *A Link Between Worlds* does on the touch screen, and how each
one is reached in the port. Positions are touch-screen pixels (320×240), measured on
the USA version under the Windows build (Lorule Castle with the end-game saves, Link's
house with an early save).

## The field touch screen

The game has two field layouts (lower-screen mode at scene `+0x80` → `+0x176`):

| | Mode 12 (before Irene's bell) | Mode 13 (with the bell) |
|---|---|---|
| Bottom bar | Gear (2–157), Items (162–318) | Bell (2–58), Gear (60–185), Items (190–318) |
| X / Y slots | a dark ring only while an item is on that button, no gold rim | gold-rimmed rings, empty or not |
| Left column | zoom (+), pins | zoom (+), Maiamai map, pins |

Mode 12 isn't "before the tabs" as first noted: the tabs are there, the bell isn't.

## Every touch control

| Control | Where (x, y) | Button | Pointer / mouse |
|---|---|---|---|
| Items menu | tab, 253 226 | **Select** (the game's own), or the Items shortcut (1) | yes |
| Gear menu | tab, 123 226 | Gear shortcut (2) | yes |
| Close Items / Gear | "Close" bar, same row | B (the game's own), or the same shortcut again | yes |
| Assign items to X / Y | Items grid | the game's own: cursor + X / Y | drag works too |
| Irene's bell | 16 226 (mode 13) | Bell shortcut (3 key, LT) | yes, and the bell piece beside the rupees in the field |
| Choose a weather vane | the map after the bell | the game's own: L/R arrows + A, B cancels | yes |
| Zoom the map (+ / −) | 25 18 | Map-zoom shortcut (M) | yes |
| Scroll the zoomed map | edge arrows, or drag | — | yes |
| Maiamai map | 25 76 | — | yes |
| Pins | 22 137: drag onto the map; touch a pin to recolour/remove | — | yes (hold RT to drag) |
| Hyrule / Lorule map | 247 178 | — | yes |
| Pause | the port's pause menu (Items, Gear, Map, Saves) | Start (setting off: the game's own Continue / Quit) | yes |
| File select, title | both screens | the game's own: d-pad + A | yes |
| Renaming a file | software keyboard | a Windows text box | — |

Shortcut taps are pressed for 4 frames and released for 3. The tab spots work in both
modes, and in the Items and Gear menus they fall on the Close bar, so a second press
closes the menu. The bell shortcut only fires in mode 13 (in mode 12 that spot is the
Gear tab); the zoom shortcut only in the field.

## The controller pointer

- The right stick moves a pointer over the touch screen (5 px/frame at full tilt,
  scaled by tilt). In the single-screen layout's field view, moving it brings the whole
  touch screen up beside the picture; after 4 s untouched the pointer goes away and so
  does the touch screen it brought up (unless the game has opened a menu meanwhile).
- Touch (RT) touches at the pointer; held, it drags. The first press only shows the
  pointer.
- The pointer is drawn by the compositor (`AddPointer` in `albw_layout.cpp`): a white
  disc with a dark centre, gold while touching.

## HUD fix found by the audit

In mode 12 the X/Y slots have no gold rim, so the HUD's rim detector never showed
them: an early-game lamp or bow on X/Y was missing from the diamond. `MeasureHud` now
also shows a slot whose inside varies like an icon does (luma s.d. > 20; the wood
behind is ~4, an icon ~55).

## Code

`runtime/albw/albw_touch.{h,cpp}` (spots, shortcuts, pointer), `albw_input.{h,cpp}`
(actions and bindings), `albw_main.cpp` (`handleInput`). Control mode can drive it:
`act ACTION N` holds a bound action for N frames, `rstick X Y N [tap]` the right stick.

## The pause menu (`albw_pause.*`)

On by default since 0.9.6 (Esc > Game > "Start opens the port's pause menu"; `--pause-menu` forces it
on for a run). The port's own UI, drawn from the game's data and art, not from taps on the touch screen
or crops of it. Start opens it in the field; L/R change page; B, Start or Esc close it. Pages: Items (X/Y
put an item on that button), Gear, Map (zoom ZL/ZR/X/wheel, pan stick/pad, Y switch world, A find Link;
the bell button or a click on a vane chooses a weather vane, the pad moves between vanes, A or a second
click flies there with Irene), Saves (A save, X load, both ask first; Settings; Quit to title). The mouse picks tabs, items and slots.
