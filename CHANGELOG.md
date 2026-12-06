# Changelog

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
