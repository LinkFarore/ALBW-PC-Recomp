# Changelog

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
