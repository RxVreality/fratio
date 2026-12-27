Fratio can update itself from 0.7.0 on, and there's a switch in its tab to stop it from starting with SteamVR.

**Updates:** when there's a newer version, the top of Fratio's tab says so. Tap it to see what's new, then tap **Update now**. Fratio downloads the new version from GitHub, checks it and opens again when it's in. Close your game first. It looks for a new version when it starts and every 6 hours, and nothing is installed until you say so.

**Start with SteamVR:** it's at the top of the tab, next to Restart. It's the same switch as in SteamVR's settings, just easier to find. With it off, open Fratio from the **+** on the dashboard's bottom bar. A game you've picked a shape for still gets it, but Fratio isn't there to check what the game really draws.

Thanks to Meepowski on Reddit, who asked for both.

**Cairn and BioShock: Legacy Edition:** both could fall back to 16:9 after starting wide, because they save a screen size of their own. Fratio now sets that size too, each time they start. It does the same for Severed Steel, which opened in 16:9 for me once.

**Reports:** performance is now in fps: Smooth is 60 or more, OK is 45 to 60, Choppy is 15 to 45, and Slideshow (potato) is under 15. There are more buttons for what went wrong, like a game that opened at the wrong size or stayed 16:9, and a question about whether it was your first time opening it. You can add a note if the buttons don't cover it. Only I can read those. The [community board](https://fratio-board.fratio.workers.dev/) is easier to read too, with one row per game.

**Install or update:** 0.6.0 and older can't update themselves yet, so this one time you still need Konsole. Turn on Developer Mode (Steam > Settings > System), close your game, open Konsole from the **+** on the dashboard's bottom bar, and run:

```sh
curl -fsSL https://github.com/RxVreality/fratio/releases/latest/download/install-frame.sh | sh
```

It installs into `~/fratio` without sudo and keeps your picks when you update. It leaves your games alone until you pick a shape for one. The README covers the details, the games I've tried and how to remove it.

Most games are still marked untested, so reports help a lot. The Report button in the tab sends how a game looked and ran to the board, no account needed.

`Fratio-*-linux-arm64.tar.gz` is everything the installer puts in `~/fratio`. The `.sha256` file is its checksum, which the installer checks.
