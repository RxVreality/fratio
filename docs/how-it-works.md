# How Fratio works

This is the detail behind the README, for anyone who wants to change Fratio or check what it does.

## The parts

- **`fratio`** (`app/src/fratio.cpp`): one program. It's a SteamVR dashboard overlay (the tab), it follows the game's screen, and it runs the checks below. SteamVR starts it with the headset, unless that's turned off.
- **`fratio.py`** (`app/fratio.py`): changes and puts back each game's settings. The tab calls it.
- **`update.py`** (`app/update.py`): looks for a newer version and installs it.
- **`fratio-run.sh`** (`frame/fratio-run.sh`): the launch wrapper Fratio puts in a game's launch options.
- **The game book** (`app/games.json`) and what's known about each game (`app/support.json`).
- **The community board**: a Cloudflare Worker and D1 database that takes reports and shows them. Its code isn't in
  this repository.

## Following the screen

Every half second, while a flat game runs on the Frame's own gamescope:

1. Fratio finds Steam's X display (the root window with `GAMESCOPE_FOCUSED_APP`) and the game that's in focus. With nobody wearing the headset nothing is in focus, so it falls back to `GAMESCOPE_FOCUSABLE_APPS`.
2. The size the game draws is the biggest visible window with `STEAM_GAME=<appid>` on displays `:0` to `:3`.
3. Once a size has held for a second, Fratio sets the game panel's texel aspect to (width / height) / (panel texture aspect, normally 16:9), switches gamescope's scaler to stretch, and makes the panel wider by the same factor when the shape is wider than 16:9. A taller shape like 16:10 keeps the width and adds height.
4. Within 2% of 16:9, everything goes back to normal.

If you change the screen's width with theater mode while a game is shaped, that becomes the new base width. Games streamed from a PC (`streaming_client` running) are left alone. The scaler setting from before is kept in `/tmp/fratio-scaler.orig`, so a run that was cut off is tidied up next time.

## Black sides

Some games accept a wider size but still draw 16:9 in the middle with black on both sides. While a game is shaped, for its first 4 minutes at a size, Fratio takes a `gamescopectl` screenshot every 8 seconds and looks at the bands outside the 16:9 middle. Pure black there with a picture just inside counts as bars. Five of those over 30 seconds or more, and that session goes back to the normal screen with the 16:9 middle shown. After two such sessions the game goes straight there next time (`data/learned.txt`). Any picture in the bands means the game really fills the shape, and that's remembered too.

A game's 16:9 videos and menus look the same as a game that can't draw wide. Games in the book marked `fills_wide` (Cairn, BioShock: Legacy Edition) skip this check.

This hasn't caught a real game yet, and I don't know whether the screenshots cause a hitch.

## What a pick changes

For a game in the book, `games.json` says what's needed: only Steam's resolution (`builtin`), a mod copied into the game folder (`mod`), or a downloaded fix (`fix`). Hades used its own launcher (`launcher`) until 0.6: a second gamescope, which kept Steam's performance overlay off it; it takes AnyAspectRatio's fix now. For any other game, Fratio changes Steam's resolution override for the game and puts the wrapper in its launch options, around whatever was there:

```
FRATIO=2560x720 ~/fratio/fratio-run.sh %command%
```

As the game starts, the wrapper looks at its files to find the engine and adds the size: Unity `-screen-width W -screen-height H -screen-fullscreen 1`, Unreal `-ResX=W -ResY=H`, Source `-w W -h H`, Godot `--resolution WxH`. `FRATIO_ENGINE_ARGS=0` in the launch options turns that off.

Some games hold their own picture at 16:9 (A Short Hike). For those the book has `code_change`: Fratio changes a few bytes in the game's program file, checks them at every start, and 16:9 puts them back. If the file isn't what it expects, it leaves it alone.

Fratio talks to Steam through the Steam client's own JavaScript (`SteamClient.Apps.SetAppResolutionOverride` and `SetAppLaunchOptions`), on the debugging port SteamOS opens for Steam on the Frame. Before changing anything it writes down what was there (`data/orig.json`, `settings_orig.json` and the `*_added.txt` lists), and 16:9 puts that back. `app/tests/sandbox_test.sh` and `app/tests/fix_test.sh` check this against a pretend Steam library: every file and Steam value must come back exactly as it was.

The sizes are 1280x800 for 16:10, 1720x720 for 21:9 and 2560x720 for 32:9.

## The wake fix

32-bit Windows games on the Frame (Proton ARM64 with FEX) could freeze for exactly 5 seconds now and then. BioShock Infinite did it several times a minute. A thread waiting to be woken by another thread sometimes missed the wake-up and only carried on when its 5-second timeout ran out. `frame/wakefix/wakefix.c` is a small library the wrapper preloads for 32-bit games, which stops the wait from being missed. There's more in the comment at the top of that file. `FRATIO_WAKEFIX=0` turns it off.

## Fast core

For CPU-bound games listed in `frame/perf/fastcore.list` (only Risk of Rain 2 so far), the wrapper keeps the game's main thread alone on the Frame's fastest core. Risk of Rain 2 went from 37 to 44 fps in one run. `FRATIO_FASTCORE=0` turns it off.

## Starting with SteamVR

The switch in the tab sets SteamVR's own auto-launch setting for Fratio (`SetApplicationAutoLaunch`). Fratio keeps no copy: it asks SteamVR every 2 seconds while the tab is open, so a change in SteamVR's settings shows up too. Installing again or updating leaves it off if it was off.

When Fratio isn't running as a game starts, the launch wrapper starts `fratio-watch.sh` for that game. It sets gamescope to stretch and gives the game's panel the shape that was picked, without looking at what the game draws. If Fratio is opened while that's going on, it stops the helper first, waits until it has put gamescope's setting back, and then follows the game itself.

## Updating

A few seconds after it starts, and every 6 hours after that, Fratio asks GitHub's API for the latest release of this repository. Nothing about the Frame or you is in that request. If GitHub can't be reached it tries again after 1, 2, 5 and 15 minutes, then every 30. A newer version gets a button in the tab, with the first paragraph of its release notes. Nothing is installed until **Update now** is pressed.

`update.py` then downloads that release's `install-frame.sh`, compares its SHA-256 with the one GitHub lists for it, and runs it with `--update`. The script downloads the build, checks its checksum, runs the new program's self-test, and only then puts the files in `~/fratio`. Fratio closes, puts the screen back, and the new version starts. It won't install while a game is running. What happened is in Fratio's log.

A release can mark older versions as ones that should update, with `<!-- fratio-min-ok: 0.7.1 | why -->` in its notes. The tab then shows the reason. `FRATIO_NO_UPDATE_CHECK=1` in Fratio's environment turns the checks off.

`app/tests/update_test.sh` does the whole thing with the real program, a pretend SteamVR and a pretend release, including downloads that are damaged or don't run. `tools/make-update-test.sh` makes a folder that does the same on a real Frame.

## Controllers in the tab

`app/src/pads.h` reads controllers straight from Linux, only while the tab is open (`IsOverlayVisible`), and closes them again when it shuts. Nothing is grabbed, so Steam keeps getting every controller as usual.

SteamVR lets one open panel have the gamepad at a time, and Select moves it on. The tab sets overlay flag `1 << 4` (named `AcceptsGamepadEvents` in old OpenVR headers) so it can be that panel, and listens to `VREvent_VRInputFocusChanged` (406) to know when it isn't. This was read from SteamVR's own dashboard code, not from documentation. If SteamVR never sends the event, the tab listens whenever it's open.

- Gamepads (DualSense, DualShock 4, Xbox and others): their evdev node, Linux's gamepad layout (`BTN_SOUTH` is A or Cross). Steam's own virtual gamepads (`28de:11ff`) are skipped, since they repeat a controller that's read already.
- PlayStation touchpads: their own evdev node, multitouch slots. One finger moves a cursor by how far it slides, like a laptop's touchpad; two fingers scroll; `BTN_LEFT` (the pad pressed in) clicks.
- The 2026 Steam Controller (`28de:1302` to `1305`): on the Frame it only gets hid-generic, so there's no input device for its buttons or pads. Fratio reads its hidraw state reports (`0x42`, `0x45`, `0x47`) with the layout from SDL's `SDL_hidapi_steam_triton.c`: the right pad is the cursor, the left pad scrolls.
- 8BitDo's SF30 / SN30 Pro, Pro 2 and Pro 3: Steam switches them to a report of their own (`0x04`) that Linux's driver ignores, so their input device goes silent. Fratio reads that report from hidraw, with the layout from SDL's `SDL_hidapi_8bitdo.c`.

The d-pad and left stick move a highlight to the nearest button that way. Up and down in the list go game by game and glide the list along. A held direction repeats after 0.4 s, then every 0.11 s. The laser takes the tab back when it moves more than 40 page pixels or its trigger is pulled, since a hand resting with the laser on the tab still sends small moves. `fratio --pads 10` prints the controllers it finds and what they do, and `app/tests/pad_test.sh` checks this on a real kernel with two pretend controllers made with uinput.

## Cost on the Frame

Measured on my Frame with `fratio --bench`:

- Drawing the whole tab takes about 6 ms of one of the Frame's 8 cores (4.6 ms drawing, 1.5 ms converting), whatever the size of the library, because only the visible cards are drawn.
- While the list scrolls it's redrawn up to 45 times a second, about 27% of one core, and only while it's moving.
- Idle, it wakes 8 times in 30 seconds, about 0.3% of one core.
- The tab goes to SteamVR as a Vulkan texture. Sending it as raw pixels froze the panel at scrolling speed.

## Reports

`fratio.py report` keeps each report in `data/reports/`, puts a copy in `data/outbox/` and sends it to the board as JSON. If that fails, it tries again later. Each Frame makes one random id (`data/install-id`, linked to nothing) so it counts once per game and shape. The board keeps only a hash of it. Reports are sent only from a Steam Frame, going by SteamVR's name for the headset and SteamOS's VR edition. The board holds back reports that look fake before they count, and anyone can download every report from its page. A note someone typed isn't in that download or on the page.
