#!/bin/sh
# Downloads Fratio @VERSION@ for the Steam Frame, checks the download and installs it into ~/fratio. Needs no sudo.
# Run it in Konsole on the Frame:
#   curl -fsSL https://github.com/RxVreality/fratio/releases/latest/download/install-frame.sh | sh
# Your notes and picks (~/fratio/app/data) are kept when you install a newer version over an older one.
#
# Fratio's own Update button runs this with --update (app/update.py): the same, except that the running Fratio restarts
# itself afterwards. Exit codes it knows: 101 a game is running, 102 a bad download, 103 the new version failed its test.
set -eu

VERSION=@VERSION@
BASE=https://github.com/RxVreality/fratio/releases/download/v$VERSION
FILE=Fratio-$VERSION-linux-arm64.tar.gz

[ "$(id -u)" -ne 0 ] || { echo "Run this as your normal user, without sudo." >&2; exit 1; }
[ "$(uname -m)" = aarch64 ] || { echo "This is for the Steam Frame (ARM64). This machine is $(uname -m)." >&2; exit 1; }
UPDATE=0
[ "${1:-}" != --update ] || UPDATE=1
no_game() {
  if pgrep -f '[S]teamLaunch AppId=' >/dev/null 2>&1; then
    echo "A game is running. Close it first: installing restarts Fratio, which puts the game's screen back for a moment." >&2
    exit 101
  fi
}
no_game

if [ "$UPDATE" = 1 ]; then   # next to where it goes, so the new program can be tried from there
  mkdir -p "$HOME/fratio/app/data/update"
  TMP=$(mktemp -d "$HOME/fratio/app/data/update/new.XXXXXX")
else
  TMP=$(mktemp -d)
fi
trap 'rm -rf "$TMP"' EXIT
cd "$TMP"
if [ -n "${FRATIO_TARBALL:-}" ]; then   # for testing a download that isn't on GitHub yet
  cp "$FRATIO_TARBALL" "$FILE" && cp "$FRATIO_TARBALL.sha256" "$FILE.sha256"
else
  curl -fsSLO "$BASE/$FILE"
  curl -fsSLO "$BASE/$FILE.sha256"
fi
sha256sum -c "$FILE.sha256" >/dev/null || {
  echo "The download doesn't match its checksum, so I'm not installing it. Try again." >&2
  exit 102
}
tar xzf "$FILE"
if [ "$UPDATE" = 1 ]; then
  # Nothing of the Fratio that works is touched until the new one has shown it runs here.
  fratio/app/fratio --selftest >/dev/null || { echo "Fratio $VERSION failed its self-test, so nothing was changed." >&2; exit 103; }
  no_game   # one may have started while it downloaded
fi
rm -rf fratio/app/data   # made by trying it; yours stays as it is
mkdir -p "$HOME/fratio"
# --remove-destination: an update copies over a Fratio that is running (SteamVR starts it), and writing into a
# running program fails with "Text file busy". Removing each old file first lets the running one carry on until
# setup.sh restarts it.
cp -a --remove-destination fratio/. "$HOME/fratio/"
echo "Fratio $VERSION is in ~/fratio. Setting it up:"
FRATIO_PREBUILT=1 FRATIO_UPDATE=$UPDATE sh "$HOME/fratio/setup.sh"
