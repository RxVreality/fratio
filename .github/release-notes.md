0.6.0 adds two things: Hades no longer needs patching by hand, and Fratio's tab in the dashboard can be used with a gamepad.

**Hades:** when you pick a wider shape for it (16:10, 21:9 or 32:9), Fratio now downloads AnyAspectRatio's Hades fix by TLin-Y, checks it against the catalog's checksum and puts it in. Picking 16:9 takes it out again. 0.5.0 couldn't do Hades at all without a hand patch. It now runs in Steam's own gamescope like the other games, rather than in a second gamescope nested inside it. If you patched Hades with Hephaistos yourself, Fratio asks you to run Steam's Verify integrity of game files first, so the fix goes onto the original game. On my Frame it starts and renders 2560x720 with the fix. I haven't played through a run on it yet.

**Controllers:** with the tab open, a DualSense, DualShock 4, Xbox controller or other gamepad moves a highlight around it: d-pad or left stick to move, A to press, B to close a panel, bumpers to page. The DualSense and DualShock 4 touchpad works as a cursor, and so does the right trackpad on the 2026 Steam Controller. Fratio reads controllers only while its tab is open, and Steam keeps them. I've only tried it by hand with a DualSense, so the Xbox controller and the Steam Controller are covered by tests only.

**Install or update:** turn on Developer Mode (Steam > Settings > System), close your game, open Konsole from the **+** on the dashboard's bottom bar, and run:

```sh
curl -fsSL https://github.com/RxVreality/fratio/releases/latest/download/install-frame.sh | sh
```

It installs into `~/fratio` without sudo and keeps your picks when you update. It leaves your games alone until you pick a shape for one. The README covers the details, the games I've tried and how to remove it.

Most games are still marked untested, so reports help a lot. The Report button in the tab sends how a game looked and ran to the [community board](https://fratio-board.fratio.workers.dev/), no account needed.

`Fratio-*-linux-arm64.tar.gz` is everything the installer puts in `~/fratio`. The `.sha256` file is its checksum, which the installer checks.
