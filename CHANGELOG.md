# Changelog

## 0.9.5 (in progress)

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
