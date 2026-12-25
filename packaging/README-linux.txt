ALBW PC Recomp - The Legend of Zelda: A Link Between Worlds on PC
=================================================================

A native PC version of the 3DS game, made by recompiling its code. It needs
your own copy of the game: no game files are included, and the program only
runs after it has prepared itself from your own dump.

Source code, updates and help: https://github.com/LinkFarore/ALBW-PC-Recomp
Not affiliated with Nintendo. Free software under the GPL-3.0 (LICENSE.txt).

Setting up
----------
1. Put your decrypted dump of A Link Between Worlds in this folder (or the
   folder above it): the .3ds, .cci or decrypted .cia file. USA, European,
   Japanese and Korean versions all work. The USA version has English,
   French and Spanish text, the European one also German and Italian
   (Esc > Game > Game language).
2. To keep your saves, copy Save_0.bin, Save_1.bin, Save_2.bin and
   SaveCommon.bin (from your 3DS, backed up with Checkpoint or JKSM) into a
   folder called "save" here. Without them you start fresh (all four are
   needed: without SaveCommon.bin the game starts fresh too). Each start
   keeps a copy of the save folder in "save-backups".
3. Start ./albw (double-click it, or run it from a terminal in this folder).
   The first start takes a few seconds to prepare the "data" folder from your
   dump. The dump stays where it is, and the game reads from it.

It needs a 64-bit Linux from 2023 or later (glibc 2.38: Ubuntu 24.04,
Fedora 39, Debian 13, Arch and the like) and a Vulkan driver: Mesa (AMD,
Intel) or NVIDIA's own, as most distributions install. X11 and Wayland both work. If it won't start, run it
from a terminal: the reason is printed there.

The game's messages are saved in albw.log next to the program (and printed
in the terminal), and if the game crashes, albw.log says where. If something
goes wrong, send albw.log (and log/albw_gpu_log.txt).
Starting the game again keeps the last run's log as albw.previous.log: after a
crash and a restart, that's the one to send. Keep albw-functions.map next to
the program: with it, a crash report names the part of the game that was running.

"run-self-test.sh" plays through the main features by itself (on a copy of
your saves) for about 10 minutes and opens a report: handy to check a new PC
or driver, and to attach to a bug report.

The menu
--------
Press Esc (or the controller's Guide button, or Back+Start together) for the
menu. It has:
  Game           pause, save states (3 slots), quit
  Display        layout, 3D view (5:3, 16:9, 16:10, the window's),
                 fullscreen (borderless or any display mode), window size
                 (any size), vsync, smooth scaling, enhanced look, FPS,
                 colour and light (brightness, contrast, colour, gamma,
                 colour-vision filter, FXAA)
  Graphics       3D resolution (matches your screen, or a fixed 1x-10x),
                 texture filter
  HUD            minimap on/off, size and opacity
  Texture packs  turn packs on/off, open the pack folder, dump textures
  Audio          volume, mute
  Controls       every button, rebindable (keyboard and controller)
With a controller: the d-pad or left stick moves, A selects, LB/RB change
page, B goes back to the game. Settings are saved in albw-settings.json.

Controls (all can be changed in the menu)
--------
                  Keyboard            Controller
Circle Pad        W A S D             left stick
Walk (hold)       Left Shift          (tilt the stick less)
D-pad             arrow keys          D-pad
A B X Y           K J I U             A B Y X (Xbox labels)
L R               Q E                 LB RB
Start Select      Enter Backspace     Start Back   (Select opens the Items menu)

Start opens the pause menu: Items (X or Y puts an item on that button), Gear,
the Map (zoom with ZL/ZR or the mouse wheel, Y switches world; in a dungeon,
up and down change floors) and Saves
(three quick-save slots). L and R change page; B or Start close it. To get the
game's own pause instead, turn off Esc > Game > "Start opens the port's pause
menu".

The touch screen, without a touch screen
  Touch           mouse click         right stick moves a pointer, RT touches
                                      (hold RT to drag, e.g. a pin onto the map)
  Items menu      1                   (Select also works)
  Gear menu       2
  Irene's bell    3 (or click the bell beside the rupees)   LT
  Zoom the map    M
  Show the whole touch screen   Tab   right stick click
Moving the right stick brings the touch screen up with the pointer; it goes
away again after a few seconds. Press Items or Gear again to close the menu.

F1   change layout (single screen > stacked > side by side > top only)
F2   enhanced look on/off
F5 / F8  save / load state (slot 1)
F11  fullscreen

Texture packs
-------------
Put a pack in load/textures/00040000000EC300/ (the menu's Texture packs page
has a button that opens it), whichever version you play. Packs for
Azahar/Citra, USA version, work as they are. "Dump textures" (then restart) writes the game's textures to
dump/textures/00040000000EC300/ for making packs.

In the single-screen layout the top screen is the picture while you play,
with a HUD laid out like other Zelda games: hearts top-left, the X / Y / B
buttons top-right in a diamond with the game's A-button prompt below them,
rupees bottom-left beside the energy gauge, and the map bottom-right. The
buttons, rupees and the overworld and dungeon maps are drawn from the game's own pictures
(you can click the buttons); each shows only when the touch screen shows it,
and the rupees and map step aside while a message window is open. When the game puts something on the
touch screen (the Items and Gear menus, the title and file select), both
screens are shown side by side. Tab (or the right stick click) switches
between the two views whenever you want.

Renaming a file opens your desktop's entry box for the name (zenity or
kdialog; without either, the game keeps the name it suggests).

Options (from a shortcut or the command line; they override the menu):
  --scale N            internal resolution, N times the 3DS (default 3)
  --layout stacked     start in another layout (single, stacked, side, top)
  --fullscreen
  --no-vsync
  --enhance            start with the enhanced look on
  --original-hud       keep the hearts and A prompt where the 3DS has them

Updating
--------
When a new version is out, the game says so when it starts. Download it from
the Releases page and unpack it over this folder: saves, settings, save
states and texture packs stay. (Updating from inside the game is Windows-only
for now.)

What's not there yet
--------------------
- StreetPass and other online features.
