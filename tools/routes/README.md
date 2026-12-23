# Route replay test

The port is deterministic: from the same save state, the same inputs give the
same frames and the same game memory. `route_check.py` uses that to catch
regressions. It replays recorded routes and compares every checkpoint with a
run from a build you trust: both 3DS screens, the window (the port's HUD and
menus), and a hash of the game's memory (its static data and the linear heap).

```
python3 tools/routes/route_check.py GAME_DIR --baseline   # once, on a build you trust
python3 tools/routes/route_check.py GAME_DIR              # after each change
```

`GAME_DIR` is a prepared game folder with `albw.exe` (run under Wine on Linux)
or `albw`, and a `states/` folder holding the save states the routes start
from. The reference goes to `GAME_DIR/route-refs` and each run's results to
`GAME_DIR/route-results`; a difference leaves the new picture and a copy with
the changed pixels in red. Both folders hold pictures of the game, so keep
them out of the repository. Routes run with the default settings (the
folder's `albw-settings.json` is set aside; `--keep-settings` uses it), and the save folder and settings
are put back as they were after each route. On a test folder, `--clear-shaders`
deletes the shader cache before each route (a large copied cache slows the
software renderer down).

## Routes

A `.route` file is a list of control-mode commands (see `albw --control`),
one per line, `#` starting a comment:

| Line | Meaning |
|---|---|
| `state NAME` | start from `GAME_DIR/states/NAME.state` (`state boot`: a fresh start) |
| `check NAME` | a checkpoint: both screens, the window, the game's memory |
| `savecheck NAME` | a checkpoint of the save files, byte for byte |
| anything else | sent to the game as it is: `follow N`, `act a 8`, `stick X Y`, `hold b`, `release`, `set hud 1`... |

Routes that need a state the folder doesn't have are skipped. In control mode
the menus' clock is the frame count, so their animations replay exactly too.

A change that's meant to alter the picture (a HUD change, say) shows up as a
difference: look at the pictures in `route-results`, and if they're right,
record the reference again with `--baseline`.
