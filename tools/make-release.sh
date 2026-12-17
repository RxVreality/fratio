#!/bin/sh
# Packs the Steam Frame download from a built checkout (app/fratio, frame/widepanel and frame/wakefix/wakefix.so must
# be built first: app/build.sh and frame/build-tools.sh). Writes to build/release/:
#   Fratio-<version>-linux-arm64.tar.gz   everything that goes in ~/fratio, ready-built
#   Fratio-<version>-linux-arm64.tar.gz.sha256
#   install-frame.sh                       the one-line installer, pointed at this version
#   sh tools/make-release.sh 0.5.0
set -eu
V=${1:?version, like 0.5.0}
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
for f in app/fratio frame/widepanel frame/wakefix/wakefix.so; do [ -f "$f" ] || { echo "$f isn't built" >&2; exit 1; }; done
grep -q "^VERSION = \"$V\"" app/fratio.py || { echo "app/fratio.py isn't version $V" >&2; exit 1; }
grep -q "VERSION = \"$V\"" app/src/fratio.cpp || { echo "app/src/fratio.cpp isn't version $V" >&2; exit 1; }

OUT=build/release
STAGE=build/stage
rm -rf "$STAGE" "$OUT"
mkdir -p "$STAGE/fratio/app" "$OUT"
# The Frame side (~/fratio): the launch wrapper and its helpers. Not the PC-only test tools in perf/ or the DNS script.
tar -C frame -cf - --exclude=./dns --exclude=./test-helper.sh --exclude=./build_err.txt --exclude='*.before-*' \
    --exclude=./perf/ab.sh --exclude=./perf/bs.sh --exclude=./perf/ror.sh --exclude=./perf/freezedump.sh \
    --exclude=./perf/frametimes.py --exclude=./perf/vrstats.cpp --exclude=./perf/xkey.c . | tar -C "$STAGE/fratio" -xf -
# The dashboard app (~/fratio/app): no source, no notes, no screenshots.
tar -C app -cf - --exclude=./src --exclude=./third_party --exclude=./shots --exclude=./data --exclude=./build.sh \
    --exclude=./build_err.txt --exclude='*.before-*' --exclude=./fratio.vrmanifest --exclude=__pycache__ \
    --exclude=./tools . | tar -C "$STAGE/fratio/app" -xf -
cp LICENSE THIRD_PARTY_NOTICES.md "$STAGE/fratio/"
printf '%s\n' "$V" > "$STAGE/fratio/VERSION"

TAR=Fratio-$V-linux-arm64.tar.gz
tar -C "$STAGE" --owner=0 --group=0 --numeric-owner -czf "$OUT/$TAR" fratio
(cd "$OUT" && sha256sum "$TAR" > "$TAR.sha256")
sed "s/@VERSION@/$V/g" tools/install-frame.sh > "$OUT/install-frame.sh"
echo "packed $OUT/$TAR ($(du -k "$OUT/$TAR" | cut -f1) KB)"
