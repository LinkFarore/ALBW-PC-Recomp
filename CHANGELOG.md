# Changelog

## Unreleased

- **Fly with Irene from the pause Map page.** The map shows the weather vanes you've
  found (the game's own icons, read from your file). With Irene's bell, press the bell
  button (LT, or 3) or click a vane: the nearest vane to Link is picked, the D-pad or
  stick moves to the next one that way, and A (or a second click) flies there. The
  menu closes and the port rings the bell and answers the game's own destination map,
  so it's the game's own flight with Irene, from anywhere she can come. Where she
  can't (dungeons, indoors, the other world), the page says so. albw.log notes each
  step of the flight (`[travel]`).

## 0.9.10 (2026-12-25)

- **Screen filters** (Esc > Filters). *Scanlines*, an *LCD grid* like the 3DS screen's,
  or a *CRT* look (an old TV's rows, its red, green and blue stripes and darker corners),
  at the strength you like; the *3DS screen's colours* (paler and slightly cool); a soft
  or strong *glow* around bright parts; and *Original 3DS sharpness*, which draws the 3D
  at the 3DS's own 400 x 240 and enlarges it with crisp, square pixels. The lines follow
  the 3DS's pixels and keep the picture as bright as before. They cover the whole
  window, HUD and menu included. One-click presets: *Original 3DS*, *Arcade CRT* and
  *Retro scanlines*. The page shows a before/after picture of the middle of the game,
  and the game behind the menu changes as you choose. All off by default; they need
  Vulkan. Edge smoothing (FXAA) moved to the same page.
- **Dungeon floor lists match the game's.** The pause Map page listed every
  floor a dungeon has; it now lists the floors the game's own map lists (the
  Swamp Palace's 2F stays hidden until its stairs are opened), and the boss's
  floor carries the game's skull.
- Fixed: the game's pictures stored transposed and padded (such as the map's
  boss skull) were cut from the wrong side of their texture.
- **Crash reports name the game's code.** albw.log now says which game
  function each crashing stack frame was in (for example "game function
  sub_003CD328 at 0x003cd328 (usa)"), from albw-functions.map shipped next to
  the program, so a crash report can be traced to the part of the game that
  was running without the developer's own build.

## 0.9.9 (2026-12-22)

- **HUD profiles** (Esc > HUD). Put the hearts, the energy gauge, the rupees, the item
  buttons and the minimap in any corner or edge middle, with a preview above the
  choices. Four ready-made profiles: *Port default*, *Classic Zelda* (energy and rupees
  top-left, hearts and buttons top-right), *Minimal* (the rupees, energy gauge and map
  show for a few seconds when they change) and *3DS-like* (hearts and energy gauge
  bottom-left, buttons bottom-right). Save your own under a name. Pieces never overlap:
  each keeps the room it needs at its largest, and a spot that's full can't be chosen.
  Pieces in the message window's way step aside while it's open. The hearts and energy
  gauge move at once, no restart needed.
- **The minimap is never drawn over another piece.** At its largest it could cover the
  A prompt under the item buttons; now it's drawn as large as the layout has room for
  (your size setting is kept for layouts with more room).
- **For developers: a route replay test** (`tools/routes/route_check.py`). Replays
  recorded inputs from a save state and checks every checkpoint's screens and game
  memory against a known-good run: the port is deterministic, so they must match exactly.
- **Dungeon maps show chests, keys and doors once you have the compass**, as the touch
  screen does: treasure chests not yet opened, keys, locked doors and the boss door, on
  the minimap and the pause menu's Map page. Each mark goes away when you open the chest
  or unlock the door. Warp points show once they're active.
- **Stairs show on rooms you haven't been in yet**, as on the touch screen (they were
  hidden until you'd seen the room).

## 0.9.8 (2026-12-21)

- **The title's "Press A" prompt is centred** under the logo, in line with the copyright
  line, and its words sit in the middle of the plate.
- **X takes items only once you have the pouch**, as in the game: before it the pause
  menu's X socket is dimmed, X says so, and only Y is offered. A save that got an item
  on X too early (as the pause menu allowed) has X emptied, with a notice, when the menu
  opens; the item stays yours.

## 0.9.7 (2026-12-20)

- **Laptops use their dedicated graphics card.** With a built-in and a dedicated card,
  the game picks the dedicated one; Esc > Graphics > *Graphics card* chooses another.
- **Damaged saves come back by themselves.** Each save file has a checksum; one that
  doesn't match (a crash while the game was saving) is put back from the newest good copy
  in `save-backups` before the game reads it, with a notice. The damaged file is kept as
  `save-backups/<name>.damaged`.
- **Hide any part of the HUD** (Esc > HUD): the hearts, the energy gauge, the rupees and
  the item buttons, each on its own. Hiding the hearts and gauge helps OLED screens.
- **A log for every session.** `albw.log` is this session's; the last 10 are kept in the
  `logs` folder. Every 30 seconds the log notes where you are. Esc > About has *Open the
  logs folder* and *Copy this session's log*. The Linux version now writes `albw.log` too,
  and notes crashes in it.
- **Controls:** a *Walk* key (Left Shift, at a speed you set), the stick's dead zone and the
  triggers' press point (Esc > Controls). The left stick now starts slow just past the dead
  zone instead of jumping to a third of its speed.
- **The mouse pointer hides** while you play with a controller, and comes back when the
  mouse moves (Esc > Controls).
- **Pause or mute in the background** (Esc > Game): the game stops, or goes quiet, while
  another window is in front.
- **The title screen and file select on one screen.** The title fills the window with the
  game's "Press A" on a plate under the logo (your own button, in the game's words). The
  file select comes up as a panel over the picture, with the top screen's file details
  still showing below it. The story told over paintings (the title left alone) gets its
  words as captions. Before, both screens sat side by side with black bars. Tab (or the
  right stick's click) still shows the whole touch screen beside the picture there.
- **Your buttons in the game's own text.** The A, B, X, Y, L and R icons in the game's
  messages show the buttons you press: your controller's (Xbox or Nintendo letters,
  PlayStation's ✕ ○ □ △, plugged in at start) or your keys; the letters themselves look as
  before. Esc > Controls > *Your buttons in the game's text* turns it off. The pause menu's
  prompts show PlayStation's marks too.
- **Dungeon maps.** Inside a dungeon, the pause menu's Map page shows its floors, drawn
  from the game's own pictures on the touch screen's stone panel, large: the rooms you
  haven't been to stay dark as the game shows them, with the stairs, the entrance, where
  Link is and the keys you hold. Up and down (or a click) change floors; Y shows the
  world outside, A goes back to Link's floor. The minimap in the corner shows Link's floor
  the same way, sharp at any size, instead of a piece of the touch screen.
- **The 3D view's shape** (Esc > Display > *3D view*): the 3DS's 5:3, 16:9 (as before), 16:10
  to fill a Steam Deck or a 16:10 monitor without bars, or *Match the window*, which follows
  the window's shape between 16:10 and 16:9 as you resize it.
- **Colour and light** (Esc > Display): brightness, contrast, colour and gamma, a
  colour-vision filter (red-, green- or blue-weak) that moves the colours you confuse into
  ones you tell apart (the HUD too), and FXAA to smooth jagged edges.
- **RecompLauncher:** the release has a `recomplauncher.json`, so RecompLauncher can set
  the game up from your dump and start it. Under RecompLauncher everything the game writes
  goes in its data folder, and the launcher installs updates instead of the game.

## 0.9.6 (2026-12-19)

- **The pause menu, rebuilt (on by default).** Start in the field opens it. 0.9.5's menu
  copied parts of the Touch Screen and tapped the screen for you; this one is drawn by the
  port from the game's own art, text and maps, reading what you have straight from the
  game. (Esc > Game > "Start opens the port's pause menu" turns it off: Start then opens
  the game's own pause, Continue / Quit.)
  - **Items:** the game's sockets and icons in a grid, the game's name and description
    for each in a parchment card, what's on X and Y beside the grid. X or Y (A for Y)
    puts an item on that button at once; an item already on the other button swaps.
  - **Gear:** equipment, pendants, accessories and treasures in sections, each with the
    game's own description, and the counts (Pieces of Heart, Maiamai, materials, rupees).
  - **Map:** the game's maps of Hyrule and Lorule, sharp and large, with Link's head
    where he is. Zoom in steps, pan with the stick or pad, switch worlds. (Dungeon floor
    maps aren't drawn yet: inside a dungeon the page shows the world outside.)
  - **Saves:** three quick-save slots with when, where, hearts and rupees; it asks
    before saving over a slot or loading. Settings, and Quit to title (the game's own
    Continue / Quit).
  - Button prompts show your own buttons: your controller's letters, or your keys.
    The game's descriptions show them too.
  - The mouse works: click a tab, an item, a slot or a prompt; the wheel zooms the map.
  - The button that closes the menu doesn't reach the game (B no longer swings the
    sword as you close it), and Esc closes the menu rather than opening Settings over it.
- **Linux:** a native Linux version (x86-64, Vulkan), from the same source, for every
  version of the game. It needs a 2023-or-later distribution (glibc 2.38). Renaming a
  file uses the desktop's own entry box (zenity or kdialog). Updating from inside the
  game stays Windows-only for now: get new versions from the Releases page.
- **The overworld minimap is drawn from the game's own map pictures**, around Link, his
  head where he is, in the game's gold-cornered frame: sharp at any size. Dungeons,
  houses and caves still show the Touch Screen's map.
- **The HUD is drawn from the game's own art:** the X, Y and B buttons, the rupee counter
  and Irene's bell are no longer pieces cut from the Touch Screen. They're the game's own
  pictures, placed the way the game's own layouts place them, and sharp at any size. Each
  item shows as what you have: rented, owned or upgraded, and bottles with what's in them.
  The B button shows the sword's tier. The rupee counter is the game's top-screen one, built
  the way the game builds it: its plate in the game's own wood colour, the digits on their
  wheels showing through the plate's windows, and the gem with its shadow.
  Clicking a button still works as before. The software renderer keeps the old HUD.
- **Pause menu sounds and music:** the menu now makes the game's own sounds (opening and
  closing, the cursor, the tabs, equipping, a "can't" for things that can't go on a button,
  saving and loading, the map's zoom and world switch), read from your dump's sound archive
  and played as the game plays them. The music that was playing carries on underneath, a
  quarter quieter, and fades back into the game's when the menu closes.
- **Fixed: the maps were upside down** (the pause menu's map and the minimap). The game's
  map pictures are stored top row first, unlike its other art.
- **Fixed: the button that closed the pause menu could reach the game** when held for more
  than a moment: Start then opened the game's own pause screen (and its silence), B swung
  the sword.
- **Self-test on a fresh install:** with no saves yet, "Run self-test.bat" started a new file and
  waited at the name box until it reported the game as stuck. It now says there's no file to
  go into yet (play until the game saves, then run it again for the in-game checks), and a name
  box during the test gets a name at once.
- **The HUD shows what the game shows, read from the game itself:** each piece (rupees,
  X, Y, B, Irene's bell) appears, fades and hides with its Touch Screen original, read
  from the game's own layouts in memory rather than guessed from the Touch Screen's
  colours. Before the bell, X and Y show only once an item is on them, as on the 3DS;
  the bell shows the game's "can't warp from here" mark where it can't be used; the HUD
  steps aside while the game dims the Touch Screen (its pause screen). The item panel that
  comes up after getting an item is found the same way.
- **Button letters follow your controller:** after you press a button on a controller, the
  HUD shows that controller's letters (on an Xbox pad the top button is Y). On the keyboard
  it shows the game's own letters, the ones its messages use.
- **Updates are checked before they're installed:** the download must match the SHA-256
  checksum GitHub lists for it, or nothing is changed. For a release without one, the
  updater says so and sends you to the Releases page. The size shown is the real one (it
  said 36 MB). Quitting during a check or a download no longer waits for the network.
- **Command-line options aren't saved any more:** starting with `--windowed`,
  `--layout`, `--scale` and the like used to write them into your settings for every
  later start. What you change in the menu during that run is still saved.
- **Original top-screen HUD** no longer puts the rupees over the hearts or the minimap
  over the A prompt: the rupees and bell go top-left, the minimap moves up.
- **Keys 1, 2 and 3** open Items, Gear and Irene's bell. They were R, G and B: R and G sit
  beside the movement keys, and B read like the game's B button. ZL and ZR (which the
  game doesn't use) have no keys by default. Settings from earlier versions switch over
  too, unless you changed any of those keys yourself; a number key you gave to something
  else stays with it.
- The right stick brings up the Touch Screen pointer only after a clear push, so a resting
  thumb or a worn stick that drifts a little no longer does. Once it's moving, it slows
  right down near the centre for placing pins.
- **Esc in the software renderer** (no menu there) asks before quitting.
- The previous run's log is kept as `albw.previous.log`, so a crash report survives
  starting the game again. A second copy of the game running at once writes its own
  log instead of mixing into the first one's.

## 0.9.5 (2026-12-18)

- **Pause menu:** Start in the field opens a menu in the style of the older Zeldas, with
  pages for **Items**, **Collection** (the Gear screen: pendants, paintings, Maiamai, Heart
  Pieces, materials), **Map** (the world, or a dungeon's floors) and **Save** (save-state
  slots, the game's own Continue / Quit). L / R move between pages; B or Start goes back.
  The game is held on the Map and Save pages. Single-screen layout.
- **Text font** (Graphics → *Text font*, next start): the game's letters redrawn sharp at
  any resolution in **RocknRoll One** or **Reggae One**, in the same places and sizes (USA
  and European versions). The Hylian script is enlarged cleanly too.
- **Irene's bell on screen:** a bell beside the rupees once you have it; clicking it opens
  the weather-vane map.
- **Dungeon minimap:** in dungeons the corner map shows the dungeon's whole map, with the
  floor list beside it (the field's crop cut off the floors and the name).
- **Widescreen after loading a save state:** a state saved with widescreen on and loaded
  after a restart came back 5:3 (black bars) until Link left the area; with widescreen
  off, the same state came back squeezed sideways. Both now come back right at once.
- **The first frame after loading a save state** showed an old picture (from wherever the
  game last was minutes before, a dialogue box included) or black with the HUD over it.
  States now hold the picture on screen when they're saved. (States saved with 0.9.4 or
  earlier still show that one frame.)
- Loading a state saved in a menu, a message or on Irene's map while in the field (or the
  other way round) now switches the layout at once, instead of showing the old layout over
  the new picture for a moment.

## 0.9.4 (2026-12-17)

- **Every version of the game works:** European (CTR-P-BZLP), Japanese (BZLJ) and Korean
  (BZLK) as well as USA. The program finds the version from your dump; there's still one
  download for everyone. The European version has five languages: English, French,
  German, Italian and Spanish (Esc → Game → *Game language*). The messages about the Touch
  Screen are reworded in all of them, Japanese and Korean too.
- **Saves work across versions**: the same `save` folder serves all four, so a USA save
  carries on in the European version (for its German or Italian text, say).
- **Decrypted .cia files** work as well as .3ds/.cci dumps. An encrypted .cia (as the
  eShop sends it) gets a message saying to decrypt it first.

## 0.9.3 (2026-12-13)

- **French and Spanish:** the USA version has both, and Esc → Game → *Game language*
  now switches to them (from the next start). The few messages about the Touch Screen
  are reworded in all three languages.
- **Folders with any name:** save states and the self-test's pictures failed in a folder
  whose path has letters outside the Windows code page (Cyrillic, Polish, Japanese...),
  and the self-test's save state and pictures failed in a folder with a space in its
  name.
- A European, Japanese or Korean dump now gets a clear message saying which version it
  is and that only the USA version works for now.
- The Items and Gear shortcuts no longer press the file select's buttons (Gear landed on
  *Erase*).
- **Moving the game's folder** after the first start no longer stops it with "RomFS image
  is missing or has changed size": the game finds the dump again and prepares its data
  anew. The same goes for a `data` folder with files missing.
- **Saves are backed up**: each start whose `save` folder changed copies it to
  `save-backups` (the newest 10 are kept). The game writes over all its save files when
  it finds one missing or damaged, without asking.
- Saves brought from a 3DS **without `SaveCommon.bin`** now get a warning before the game
  starts (it would start fresh and write over them), with *Quit* or *Start fresh*.
- Clear messages for a dump that's cut short ("the file is 7 MB, but the game in it needs
  678 MB") and for a folder the game can't write to (it used to crash).

## 0.9.2

- **Much faster in big rooms** (Hyrule Castle and the like): the game flushes its
  whole memory to the GPU every frame, and the port used to throw away and re-decode
  every texture each time. Now only memory that actually changed is refreshed.
- Widescreen looks for the game's cameras a little at a time instead of all at once,
  so there's no small hitch every second.

## 0.9.1

- **Updates from inside the game:** it checks GitHub for a new release when it starts
  (can be turned off), and Esc → About → *Download and install* updates it in place,
  leaving saves, settings, save states and texture packs alone.
- **Smoother sound:** the audio buffer grows by itself if a slow moment (a scene
  loading, a dialogue opening) would make the sound stutter, and shrinks back after.
- **albw.log works again** when the game is started from Explorer (it was empty in
  0.9.0), and now notes slow frames and sound gaps, to help find stutters.
- The self-test's window stays responsive if you click it while it runs.
- New logo and program icon.

## 0.9.0 — first public release

- The whole game, recompiled to native code, played from your own dump of the USA version.
- **Single-screen layout**: the top screen fills the window with a HUD made from the
  touch screen (X/Y/B buttons, rupees, minimap); the touch screen comes up beside the
  picture for menus. Also stacked, side by side and top-only layouts.
- **Widescreen**: the 3D view is 16:9, so you see more at the sides (on by default).
- **Touch controls without a touch screen**: mouse; a controller pointer on the right
  stick; one-button shortcuts for the Items and Gear menus, Irene's bell and map zoom.
- **In-game menu** (Esc / Guide / Back+Start): window size, fullscreen modes, 3D
  resolution that matches your screen or a fixed 1x–10x, texture filters, HUD options,
  texture packs, volume, every control rebindable, save states.
- **Texture packs** (Azahar/Citra format) and texture dumping.
- Messages that sent you to the Touch Screen are reworded for PC.
- Play Coins stay full (an option), since there's no StreetPass or pedometer on PC.
- Shader cache on disk, `albw.log` with crash reports, and a self-test
  (`Run self-test.bat`).
