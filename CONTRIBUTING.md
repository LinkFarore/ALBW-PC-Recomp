# Contributing

Thanks for helping! A few ground rules keep the project healthy and legal.

## Never share game data

Don't commit, attach or upload anything from the game: the dump (`.3ds`, `.cci`),
`code.bin`, RomFS files, the generated C++ (`work/generated`), compiled game objects,
save states or screenshots of copyrighted material beyond what's needed to show a bug.
Pull requests that contain any of it are closed. `.gitignore` covers the usual paths.

## Reporting bugs

Use the bug report form. The most useful things are `albw.log` from the game's folder
(after a crash it says where; `albw.previous.log` if the game was started again since),
your graphics card and driver, and where in the game it happened. "Run self-test.bat"
plays through the main features by itself and writes `selftest/report.html`; attach it
if you can.

## Code

- C++20, the style of the surrounding code (4 spaces, 120 columns, `clang-format`-like).
- `runtime/albw/` is the PC frontend (window, menu, input, layout); `runtime/gpu/` the
  graphics backends; `runtime/ctr/` the 3DS system layer adapted from TriAevum (keep
  its file names; mark local changes `ALBW`); `tools/` the preparation and recompiler.
- Don't edit headers the generated code includes (`oot3d_native_a32_memory.h`,
  `oot3d_native_whole_aot_runtime.h`, `oot3d_aot_architectural_state.h`, `recomp/*`):
  that needs a full regeneration and a two-hour rebuild.
- Azahar changes go in `patches/` against the pinned commit.
- Test with the self-test (`albw --selftest`) and by playing; say what you checked in
  the pull request.

## Licence

By contributing you agree that your work is licensed under the GPL-3.0-or-later, like
the rest of the project.
