The first public version of Fratio. It shapes the Steam Frame's theater screen to the size a flat game really draws: 16:10 (the Steam Deck's shape), 21:9 or 32:9, picked per game or for every game in a tab in the dashboard.

**Install:** turn on Developer Mode (Steam > Settings > System), open Konsole from the **+** on the bottom bar, and run:

```sh
curl -fsSL https://github.com/RxVreality/fratio/releases/latest/download/install-frame.sh | sh
```

Close your game first. It installs into `~/fratio` without sudo, and doesn't change any game until you pick a shape. The README has the details, the games I've tried, and how to take it out again.

The Report button in the tab sends how a game looked and ran to the [community board](https://fratio-board.fratio.workers.dev/), no account needed. That's the quickest way to help: most games are still marked untested.

`Fratio-*-linux-arm64.tar.gz` is everything the installer puts in `~/fratio`. The `.sha256` file is its checksum, which the installer checks.
