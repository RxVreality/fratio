Every game now really sets all your games that can do a shape, and the list shows it. A Short Hike fills the screen at 32:9 and has a fix for crashing as it starts, and controllers work better in Fratio's tab.

**Every game:** pressing a shape at the top used to skip any game you'd ever picked a shape for, while still counting it. Now it sets every game marked tested or untested for that shape, also the ones you picked yourself, and the count is what's really set. Games that aren't known to support it stay 16:9, and their card says why. Pick a shape for one game after that and it keeps it until you use Every game again.

**A Short Hike:** it draws 16:9 with black sides by itself. Fratio now changes a few bytes of the game so it fills the wider screen, and picking 16:9 puts them back. I've played it at 32:9. 21:9 and 16:10 haven't been tried yet.

**Fix launch:** the version of A Short Hike that Steam picks for the Frame often crashes as it starts. Its card now has a **Fix launch** button that switches it to its Windows version, which starts fine nearly every time. Steam downloads that version, and saves from the other one may not show up in it. I switched mine by hand before the button existed, so tell me if the button gives you trouble.

**Controllers:** Fratio now listens to a controller only while SteamVR gives it to Fratio's tab, so one press doesn't move two panels any more. With more than one panel open, press Select to move the controller to the next one. The 8BitDo SN30 Pro works over Bluetooth now, and the D-pad can reach Details. The right stick should scroll on Bluetooth Xbox and more 8BitDo controllers too, but I haven't tried those.

**Report notes:** while you type a note, the whole note shows in a big box instead of trailing off above the keyboard.

**Install or update:** on 0.7.0, close your game, tap the line at the top of Fratio's tab that says 0.8.0 is ready, then **Update now**. If you don't have Fratio yet, or have 0.6.0 or older, turn on Developer Mode (Steam > Settings > System), close your game, open Konsole from the **+** on the dashboard's bottom bar, and run:

```sh
curl -fsSL https://github.com/RxVreality/fratio/releases/latest/download/install-frame.sh | sh
```

It installs into `~/fratio` without sudo and keeps your picks when you update. It leaves your games alone until you pick a shape for one. The README covers the details, the games I've tried and how to remove it.

Most games are still marked untested, so reports help a lot. The Report button in the tab sends how a game looked and ran to the [community board](https://fratio-board.fratio.workers.dev/), no account needed.

`Fratio-*-linux-arm64.tar.gz` is everything the installer puts in `~/fratio`. The `.sha256` file is its checksum, which the installer checks.
