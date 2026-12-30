#!/bin/sh
# Makes a folder that tries Fratio's Update button on a Steam Frame before there's a release to update to.
# Run after tools/make-release.sh. Writes build/update-test/Fratio-<version>-update-test.tar.gz, with:
#   old/   this same build, calling itself an older version
#   new/   the release files as they are, with the answer GitHub would give about them
#   try.sh installs old/ and lays out new/ for the Update button (see app/update.py). Nothing is downloaded.
#   sh tools/make-update-test.sh 0.8.0
set -eu
V=${1:?version, like 0.8.0}
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
TAR=Fratio-$V-linux-arm64.tar.gz
[ -f "build/release/$TAR" ] || { echo "build/release/$TAR isn't there: run tools/make-release.sh $V first" >&2; exit 1; }
# The version before it, written with as many letters (0.8.0: 0.7.9), so it can be swapped inside the built program.
OLD=$(python3 -I -c "
import sys
v = sys.argv[1]; d = str(int(v.replace('.', '')) - 1).zfill(len(v.replace('.', '')))
it = iter(d); print(''.join(c if c == '.' else next(it) for c in v))" "$V")

OUT=build/update-test
D=$OUT/fratio-update-test
rm -rf "$OUT"
mkdir -p "$D/old" "$D/new" "$OUT/stage"
cp "build/release/$TAR" "build/release/$TAR.sha256" build/release/install-frame.sh "$D/new/"
tar -xzf "build/release/$TAR" -C "$OUT/stage"
swap() { LC_ALL=C sed -i "s/$(printf %s "$V" | sed 's/\./\\./g')/$OLD/g" "$@"; }
swap "$OUT/stage/fratio/app/fratio" "$OUT/stage/fratio/app/fratio.py" "$OUT/stage/fratio/VERSION"
grep -q "^VERSION = \"$OLD\"" "$OUT/stage/fratio/app/fratio.py"
LC_ALL=C grep -aq "$OLD" "$OUT/stage/fratio/app/fratio"
cp build/release/install-frame.sh "$D/old/"
swap "$D/old/install-frame.sh"
tar -C "$OUT/stage" --owner=0 --group=0 --numeric-owner -czf "$D/old/Fratio-$OLD-linux-arm64.tar.gz" fratio
(cd "$D/old" && sha256sum "Fratio-$OLD-linux-arm64.tar.gz" > "Fratio-$OLD-linux-arm64.tar.gz.sha256")
rm -rf "$OUT/stage"
python3 -I - "$D/new" "$V" .github/release-notes.md <<'PYEOF'
import hashlib, json, os, sys
d, v, notes = sys.argv[1:4]
assets = [{"name": n, "digest": "sha256:" + hashlib.sha256(open(os.path.join(d, n), "rb").read()).hexdigest(),
           "browser_download_url": "https://github.com/RxVreality/fratio/releases/download/v%s/%s" % (v, n)}
          for n in sorted(os.listdir(d))]
json.dump({"tag_name": "v" + v, "draft": False, "prerelease": False, "body": open(notes, encoding="utf-8").read(),
           "assets": assets}, open(os.path.join(d, "latest.json"), "w"), indent=1)
PYEOF
cat > "$D/try.sh" <<EOF2
#!/bin/sh
# Installs this Fratio $V under the name $OLD, with $V laid out as if it had just been released. Then open Fratio's tab
# in the dashboard: within a few seconds it says that $V is ready. Update there ends with the real $V.
set -eu
cd "\$(dirname "\$(readlink -f "\$0")")"
mkdir -p "\$HOME/fratio/app/data/update-test"
cp new/* "\$HOME/fratio/app/data/update-test/"
FRATIO_TARBALL=\$PWD/old/Fratio-$OLD-linux-arm64.tar.gz sh old/install-frame.sh || {
  rm -rf "\$HOME/fratio/app/data/update-test"; exit 1; }
echo
echo "Now open Fratio's tab in the dashboard. It calls itself $OLD, and should say that $V is ready."
EOF2
tar -C "$OUT" --owner=0 --group=0 --numeric-owner -czf "$OUT/Fratio-$V-update-test.tar.gz" fratio-update-test
echo "made $OUT/Fratio-$V-update-test.tar.gz ($OLD, updating to $V)"
