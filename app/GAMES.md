# Adding a game to Fratio

Fratio offers every game installed on the Frame (Steam's own tools and games known to be VR only aside):

- **Plain games:** any game not in the book. A size changes Steam's screen size for the game and puts Fratio's
  launch wrapper in its launch options (around the person's own). As the game starts, the wrapper finds its engine from
  its files and tells it the size on its command line: Unity `-screen-width W -screen-height H -screen-fullscreen 1`,
  Unreal `-ResX=W -ResY=H`, Source `-w W -h H`, Godot `--resolution WxH` (also loads the wake fix for 32-bit games).
  What's offered comes from `support.json` (built from scans of Steam's
  Frame Verified and Playable games, PCGamingWiki's ultrawide rating, engine and known fixes): 16:10 (the Steam
  Deck's shape) to every game; 21:9 and 32:9 as "untested" where PCGamingWiki says the game draws ultrawide or its
  engine draws wider by itself (Unity, Source), "not yet" where it says no, and "try" where nothing is known.
  While the game runs, Fratio's dashboard program shapes the screen to what it really draws, and a game that can't
  draw the size stays normal 16:9.
- **The game book, `games.json`:** games that need more than a screen size (a saved setting, a mod or a fix). One
  entry each, including every AnyAspectRatio fix. The app reads it each time, so a new entry needs no code change.
- **Every game:** one shape (in the tab) for every game with reason to think it can do it ("works" or "untested"),
  the ones picked by hand before too. One picked after that keeps its shape until Every game is pressed again. Games that
  were running, and new games, get it when Fratio next syncs (when a game ends, when the tab opens, and every
  few minutes).

Shapes: `"16:9"` is normal (nothing changed), `"16:10"` is 1280x800, `"21:9"` is 1720x720 and `"32:9"` is 2560x720
(the `shapes` block at the top).

**The rule for every game, new ones too:** it starts at its shape's own size, always 720 high: 1720x720 for 21:9 and
2560x720 for 32:9, never 1280x720 stretched. If a game goes back to a size it saved itself, give it `screen_settings`
with `at_start`, using `{w}` and `{h}`, so that size is written before every start.

| Field | What it is |
| --- | --- |
| `appid`, `name` | Steam's appid and the name shown in the app. |
| `method` | `builtin`: the game draws wide by itself (only Steam's screen size, launch options and the game's saved size change). `mod`: also copies a mod into the game's folder (see `mod`). `launcher`: the game uses its own launch options and swaps prepared files in and out (see `launch_options`, `swap`). `stretch`: like `builtin` with no saved settings. |
| `sizes` | Which shapes to offer: `"works"` (tried in the headset) or `"untested"` (offered, marked untested). Leave a shape out to show it as "not yet". |
| `tested` | Where and when each working shape was tried (for people reading the file). |
| `note` | One short line shown under the game's name. |
| `credits` | Who made it possible (shown in the app). |
| `screen_settings` | The screen size the game saves in its own files, so it starts at the new size. Each item: `kind`, `file`, and `keys` (setting name to value, using `{w}` and `{h}`). Optional `when`: `proton` or `native`, for a mod's build. Only values the game already saved are changed; 16:9 puts back exactly what was there. Optional `at_start` (true): also written each time the game starts, for a game that saves another size by itself. |
| `fills_wide` | `true` for a game known to draw its gameplay to the edges while its videos, cutscenes or menus stay 16:9: Fratio then doesn't take their black sides as a sign that it can't draw wide. |
| `code_change` | For a game whose own code holds its picture at 16:9 (A Short Hike). `file`: its program file, with `*` where a folder name can differ; `find`: the bytes to look for in hex, `??` for any byte, which must be there exactly once; `replace`: as many new bytes, where `@5` is the old byte number 5 (from 0) and `{wide}` is how much wider than 16:9 the shape is, as a 4-byte float (2 at 32:9). Checked at every start (a game update undoes it), and 16:9 puts the same bytes back. A version it doesn't recognise is left alone. |
| `mod` | For `method: mod`: `name`, `author`, `licence`, `source`, `release`, `bundled` (true if the files ship with Fratio; only when the licence allows it), `packages` (one .tar.gz per build, inside `mods/`), `build_files` (a file that tells the builds apart), `mod_paths` (everything the mod and its loader create, taken out at 16:9 and kept for next time), `includes` (other parts and their licences). |
| `fix` | For `method: fix`: a fix downloaded when someone picks a shape (never shipped with Fratio). `name`, `author`, `licence`, `page`; `download` (a URL pinned to one commit) and `sha256` (the zip must match it or it isn't used); `destination` (the folder inside the game the zip's files go to); `files` (each file it puts in the game folder; any game file it replaces is kept aside and put back at 16:9); `executable` / `executable_alternatives` (a file that shows this is the version the fix was made for); `ini_file` and `ini_resolution` (where the fix keeps its size: `kind` `pixels` gets 2560 and 720, `ratio` gets 32 and 9); `wine_dll_overrides` (DLLs Proton must load from the game folder, added to the launch options as `WINEDLLOVERRIDES`). |
| `from` | `"AnyAspectRatio catalog"` on entries made by `tools/import_anyaspectratio.py`; running it again replaces only those. |
| `needs`, `needs_message` | A path that must exist before the game can be given another shape here, and what to say if it doesn't. |
| `launch_options`, `swap` | For `method: launcher` only (none today; Hades used it until it moved to a fix). |
| `old_launcher` | A launcher's `swap` block kept after a game moved off it: the first change on a Frame that still has its patched files puts the originals back (the patched ones are kept in the notes). |

**Games that crash as they start:** `launch_fixes` (next to `games`) lists games whose version Steam picks on the
Frame doesn't start properly. The game's card gets a **Fix launch** button, which picks another compatibility tool in
Steam (**Undo fix** puts back what was picked before). Nothing happens until someone presses it: Steam downloads the
game's other version, which can keep its saves somewhere else. It's apart from the shapes, so a game doesn't need an
entry in `games`. Fields: `appid`, `name`, `tool` (Steam's name for it, like `proton_11`), `note` (the card's line until
it's fixed) and `tested`. These crashes can be random: start both versions many times before adding one.

Kinds of saved setting (`kind`):

- `ini`: `Key=123` lines (Unreal Engine 3, e.g. BioShock Infinite's `XEngine.ini`). Give the `section` when the same key
  is in more than one (BioShock: Legacy Edition's `Bioshock.ini` has it again for each console).
- `kv`: `  Key = 123` lines (Hades' `ProfileN.sjson`).
- `yaml`: `key: 123` lines inside one `block`, named level by level from the top, each by how it starts (Cairn's
  `CONFIGURATION.TXT` keeps a size per graphics card: `["videoSettingsPerGpu", "Turnip Adreno"]` is the Frame's).
- `cfg`: a console line `name WxH...` (Risk of Rain 2's `config.cfg`) or `name=WxH...` (Severed Steel's `Settings.ini`);
  use `"line": "resolution"` instead of `keys`. Anything after the size, like an `f` for fullscreen, is kept.
- `unityreg`: Unity's `Screenmanager ...` values in a Proton prefix's `user.reg`; give the registry `section`.
- `unityxml`: the same values in a native Unity game's `prefs` file.

Paths can use `{game}` (the game's folder, in whatever Steam library it is), `{pfx}` (its Proton prefix), `{home}`,
`{wm}` (the Fratio folder, `~/fratio`) and `{app}` (the app folder).

## Games from AnyAspectRatio

[AnyAspectRatio](https://github.com/TLin-Y/AnyAspectRatio-Decky) by TLin-Y keeps a catalog of hand-made
aspect-ratio fixes (theirs and other authors', each credited). `tools/import_anyaspectratio.py` adds every game from
it that is on the Steam Frame Verified list as `method: fix`, 16:10, 21:9 and 32:9
`untested`, with the fix pinned to one commit of
[SteamAnyAspectRatioMods](https://github.com/TLin-Y/SteamAnyAspectRatioMods):

    python tools/import_anyaspectratio.py <catalog.json> all <mods commit>

`catalog.json` is `defaults/catalog.json` in the AnyAspectRatio-Decky repository; the commit is the newest one on
SteamAnyAspectRatioMods' `main`. Hand-written entries are never touched. Once a game has been tried in the headset,
move it to a hand-written entry (drop `from`) and mark the shape `works`. To thank TLin-Y:
[Ko-fi](https://ko-fi.com/lin66961).

Before marking a shape `works`: try it in the headset (wide picture, controller, theater mode, quitting from the
game's own menu puts the screen back), then switch it to 16:9 and check that Steam's launch options and the game's
files are exactly as before.
