# Fratio

The Steam Frame's theater screen is always 16:9, even when a game can draw wider. Fratio is a tab in the Frame's dashboard where you pick 21:9, 32:9 or 16:10 (the Steam Deck's shape) for a flat game, and the screen grows to fit the picture the game draws.

![Fratio's tab in the Steam Frame dashboard](docs/tab.png)

I play on a 32:9 monitor on my PC and missed it as soon as I started playing flat games on the Frame itself. The Steam Deck has AnyAspectRatio for this, but on the Deck a wider picture means black bars. In a headset the screen can be any shape, so Fratio makes the screen wider instead.

It's for games running on the Frame. Games streamed from a PC already come in your monitor's shape, so Fratio leaves those alone.

[Frametop](https://github.com/Frametop/frametop) can give you a wide screen too, in a different way: it's a whole KDE desktop in the headset, so you can make an ultrawide monitor there and run a game in a window on it, setting the game's size yourself. Fratio only does games. It gets the game to draw wider and widens Steam's own theater screen to match, so theater mode and the controller work as they always do, and there's nothing else to install.

It's free, and I'm sharing it in case it's useful to someone else. I don't write code myself. Fratio is vibe-coded with Claude, and I've only tested it on my own Frame with the games listed below. There are numbers in [docs/how-it-works.md](docs/how-it-works.md) if you want them.

## In the headset

Recorded on my Frame, with the games running on the headset itself.

![Fratio's tab: picking a shape for a game, the switch for every game, and the Report form](docs/fratio-tab.webp)

**BioShock Infinite at 32:9.** It can draw ultrawide by itself, so it needs no mod.

![BioShock Infinite at 32:9 on the Steam Frame](docs/bioshock-infinite-32x9.webp)

**Hollow Knight at 32:9, modded.** It can't draw wider than 16:9 by itself. p1xel8ted's ultrawide mod lets it, and Fratio adds that mod for you when you pick 21:9 or 32:9, and takes it out again at 16:9.

![Hollow Knight at 32:9 on the Steam Frame, with p1xel8ted's ultrawide mod](docs/hollow-knight-32x9.webp)

**Hades at 32:9, modded.** It can't draw wider than 16:9 by itself either. This recording was made with [Hephaistos](https://github.com/nbusseneau/hephaistos). Fratio now adds AnyAspectRatio's Hades fix for you instead, at 16:10, 21:9 or 32:9, and takes it out again at 16:9. With that fix Hades runs in Steam's own theater screen like every other game, so Steam's performance overlay should show on it too, though I haven't checked that in the headset yet. It starts wide with the fix, but I haven't played it that way yet. If you patched Hades with Hephaistos yourself, Fratio asks you to run Steam's Verify integrity of game files first, so the fix goes onto the original game.

![Hades at 32:9 on the Steam Frame, patched with Hephaistos](docs/hades-32x9.webp)

## Install

You do this in the headset.

1. In Steam, go to **Settings > System** and turn on **Enable Developer Mode**. Konsole doesn't show up without it.
2. Close your game if one is running.
3. Open the dashboard, tap the **+** on its bottom bar and open **Konsole**.
4. Type or paste this and press Enter:

   ```sh
   curl -fsSL https://github.com/RxVreality/fratio/releases/latest/download/install-frame.sh | sh
   ```

It goes into a `fratio` folder in your home folder and doesn't ask for a password. Installing doesn't change any of your games. When it's finished, Fratio has its own tab in the dashboard and starts with SteamVR from then on. If you'd rather open it yourself, turn off **Start with SteamVR** at the top of the tab.

### Updating

When there's a newer version, Fratio's tab says so at the top. Tap it to see what's new, then **Update now**. Close your game first. Fratio downloads the new version from this page, checks it, and opens again when it's in. Your picks are kept.

Versions before 0.7.0 can't do that yet, so run the install line above once more to get there.

## Using it

Open the dashboard and go to Fratio's tab. It's also in the **+** menu.

Your games are listed A to Z, with a letter strip on the right if you have a lot of them. Each game has 16:9, 16:10, 21:9 and 32:9. Point at a shape to pick it, and the game uses it the next time it starts. Under each shape is what's known about it:

| Label | Meaning |
| --- | --- |
| tested | I've played it at that shape on my Frame |
| untested | Not tried yet, but there's a reason to think it works: PCGamingWiki says the game can draw ultrawide, its engine usually can, or there's a fix for it |
| try | Nothing is known either way |
| not yet | Known not to work for now |

**Every game** at the top sets every game marked tested or untested for a shape to it, also the ones you picked a shape for. The others stay 16:9. Pick a shape for one game after that and it keeps it, until you use **Every game** again. **Now playing** shows the size the game is drawing and what the screen did about it.

While a game runs, Fratio keeps an eye on the size it draws and shapes the screen to match. Wider shapes add to the sides, and 16:10 adds a bit to the top and bottom, so the screen only ever gets bigger. If a game ignores the size and draws 16:9 anyway, the screen stays 16:9. Theater mode, moving the screen and curving it all still work.

Picking 16:9 puts back everything Fratio changed for that game. The switch at the top right does that for all your games at once, and remembers your picks for when you turn it back on.

### With a controller

The Frame's own controllers point at the tab like everywhere else in the dashboard. A gamepad works too: a DualSense, a DualShock 4, an Xbox or 8BitDo controller or another gamepad, or the 2026 Steam Controller.

| On the controller | In the tab |
| --- | --- |
| D-pad or left stick | Moves the highlight. Up and down go game by game, and the list scrolls along. Details comes after the last game |
| A / Cross | Presses what's highlighted |
| B / Circle | Closes Report, Details, Update or the Close question |
| Bumpers | A page of games up or down |
| Right stick | Scrolls the list |
| Touchpad (DualSense, DualShock 4), right pad (Steam Controller) | Moves a cursor. Press the pad in to click. Two fingers, or the Steam Controller's left pad, scroll |

Fratio only reads controllers while its tab is open and SteamVR gives the tab the controller, and it never takes them away from Steam. With more than one panel open, Select moves the controller to the next one. Pointing with the Frame's controller again hands the tab back to it.

### What a pick changes

Only things for that one game:

- Steam's resolution setting for it.
- Its launch options. Fratio adds a small launcher in front of anything you already had there, which tells the game the size as it starts. That should work for most Unity, Unreal, Source and Godot games.
- For some games, a setting the game saved, a mod or a fix. The Hollow Knight mod comes with Fratio. Fixes from AnyAspectRatio are downloaded from their author's page when you pick a shape, and checked before they're used.

Fratio keeps a record of everything it replaces, and that's what 16:9 puts back.

Some games remember their own resolution and use that instead. Among Us does this: pick the wider size once in the game's own settings, and Fratio follows it.

### Games that crash as they start

Some games crash because of the version Steam picks for the Frame. If Fratio knows one that works better, the game's card gets a **Fix launch** button. Press it once and Fratio tells Steam to use that version, then you start the game from your library like any other. So far that's A Short Hike, which switches to its Windows version through Proton. It can still crash now and then, so if it does, start it again.

Steam downloads the other version of the game, and your saves from the first one may not show up in it. **Undo fix** puts Steam's setting back. Picking 16:9, turning Fratio off or removing it leaves the fix in place, so undo it first if you don't want it.

### Starting with SteamVR or not

**Start with SteamVR** at the top of the tab is the same switch as the one in SteamVR's own settings, so it doesn't matter which one you use. With it off, open Fratio from the **+** menu when you want it.

A game you've picked a shape for still gets it while Fratio isn't running, but in a simpler way: nothing checks what the game really draws, so one that ignores the size looks stretched. Opening Fratio fixes that, also in the middle of a game.

## Telling others how a game looks

Every game has a **Report** button. Pick how the picture looked and the performance in fps, then tap **Send**. If something went wrong, there are buttons for that too, like the game opening at the wrong size, and a few more optional questions. The report goes to the [community board](https://fratio-board.fratio.workers.dev/) with no account and no browser, and the totals show up on that game in Fratio, for example "9 of 10 say it looks right, mostly smooth".

![The Report panel](docs/report.png)

A report holds your answers and what Fratio saw: the game, the shape, the size it drew, its engine, the Proton and Fratio versions, and how long you played. Nothing personal, and no typing unless you want to add a note, which only I can read. Everything else is public as CSV and JSONL for anyone to use, with download links on the board's page. [docs/community-board.md](docs/community-board.md) has the details, including what happens to reports that look made up.

If you're offline, the report waits on the Frame and goes later.

## Games I've tried

| Game | Shape | How it went |
| --- | --- | --- |
| BioShock Infinite | 32:9 | Draws 2560x720 by itself. The health and ammo end up at the far edges. It used to freeze for 5 seconds, several times a minute, on the Frame, and a small fix that comes with Fratio stops that. |
| BioShock Infinite | 21:9 | Looked right and ran smoothly |
| Hollow Knight | 32:9 | With p1xel8ted's ultrawide mod, which Fratio adds at 21:9 or 32:9 and takes out again at 16:9. The controller, theater mode and quitting from the game's menu all fine |
| Hades | 32:9 | Played patched with [Hephaistos](https://github.com/nbusseneau/hephaistos), before Fratio added AnyAspectRatio's Hades fix. With that fix it starts and draws 2560x720, but I haven't played a run on it yet. Quitting from the game's menu put the screen back |
| A Short Hike | 32:9 | It draws 16:9 with black sides by itself, whatever the screen is. Fratio changes a few bytes of the game so it draws wide, and 16:9 puts them back. The menus stay in the middle and look good. This is its Windows version. |
| Risk of Rain 2 | 32:9 | Draws wide by itself. Smoother with Steam's frame limit off |

I haven't played anything at 16:10 yet. Hades is the first game here on a downloaded AnyAspectRatio fix: Fratio fetched it, checked it against the catalog and the game started wide, but that's as far as I've got with it. Fratio knows about 200 more games, mostly from AnyAspectRatio, and it offers shapes to any flat game you have installed. They're all marked untested until someone tries them.

## What I use

- Steam Frame, playing games installed on the headset, some on the SD card
- Proton 11.0 (ARM64)

## Troubleshooting

- **The screen didn't change.** Look at Now playing. If the game is drawing 1280x720, it ignored the size. Try picking the size in the game's own settings.
- **Black bars at the sides of a wider screen.** The game drew 16:9 inside the wider picture. Fratio should notice and go back to 16:9 for the rest of that session, and after it happens twice it keeps that game at 16:9. A Short Hike did this for me until Fratio got a fix for it, so if another game does, please send a report.
- **A game won't start.** Pick 16:9 for it to put everything back, then please [open an issue](https://github.com/RxVreality/fratio/issues/new/choose) with the game's name.
- **The tab looks stuck.** Tap **Restart** at the top of the tab. **Close** shuts Fratio down until you open it from the **+** menu, or until SteamVR starts again if **Start with SteamVR** is on.
- **Something else.** Fratio's log is `~/fratio/app/data/fratio.log`. In Konsole, `~/fratio/app/fratio --selftest` runs Fratio's own checks.

## Removing it

Close your game first, then in Konsole:

```sh
sh ~/fratio/app/uninstall.sh
```

That puts every game back to normal 16:9, closes Fratio and takes it out of SteamVR and the **+** menu. The `fratio` folder stays, with the records of what Fratio changed. To delete it too, run `rm -rf ~/fratio`.

## Building it yourself

GitHub builds the download on an ARM64 machine and runs the offline tests first ([.github/workflows/build.yml](.github/workflows/build.yml)). To make the same thing yourself on ARM64 Linux with the Pango, xcb and Vulkan headers:

```sh
sh app/build.sh && sh frame/build-tools.sh && sh tools/make-release.sh 0.8.0
```

Then copy `build/release/` to your Frame and install it from there with `FRATIO_TARBALL=Fratio-0.8.0-linux-arm64.tar.gz sh install-frame.sh`. SteamOS on my Frame came with a compiler and those headers, so it builds on the headset too.

The tests use a pretend Steam library, so nothing real is touched: `sh app/tests/sandbox_test.sh` and `sh app/tests/fix_test.sh`, on Linux. `sh app/tests/update_test.sh` runs the real program against a pretend SteamVR and lets it update itself (pack a release first; the script says how). To add a game, see [app/GAMES.md](app/GAMES.md).

## Credits

- [AnyAspectRatio](https://github.com/TLin-Y/AnyAspectRatio-Decky) by TLin-Y, which did this first on the Steam Deck, and every fix author it credits. Fratio uses its catalog of fixes. If one of them works for you, you can [thank TLin-Y](https://ko-fi.com/lin66961).
- p1xel8ted's [Hollow Knight Ultra-Wide](https://github.com/p1xel8ted/UltrawideFixes) and [BepInEx](https://github.com/BepInEx/BepInEx), included with their licenses.
- [Hephaistos](https://github.com/nbusseneau/hephaistos) by nbusseneau, which made Hades draw ultrawide first. Fratio saves the size in Hades' profiles the same way. It isn't included with Fratio.
- [SDL](https://github.com/libsdl-org/SDL), whose driver for the 2026 Steam Controller documents its report layout, as its 8BitDo driver does for theirs.
- [PCGamingWiki](https://www.pcgamingwiki.com/) for what's known about each game's ultrawide support.
- Valve's [OpenVR SDK](https://github.com/ValveSoftware/openvr).
- Written with [Claude](https://claude.com/claude-code).

The licenses for all of these are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

MIT, see [LICENSE](LICENSE).
