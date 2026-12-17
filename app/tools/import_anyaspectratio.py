#!/usr/bin/env python3
"""Add the games AnyAspectRatio has fixes for to Fratio's game book (games.json), as "untested".

AnyAspectRatio (TLin-Y, https://github.com/TLin-Y/AnyAspectRatio-Decky, MIT) keeps a catalog of hand-made
aspect-ratio fixes: for each game, the zip, its checksum, the files it puts in the game folder, the DLLs Proton must
load and where the fix keeps its resolution. Fratio doesn't ship those fixes: an entry made here points at the zip
in the author's repository, pinned to one commit, and the app downloads it when someone picks a shape (the same
way AnyAspectRatio's own plugin does) and checks it against the checksum.

    python import_anyaspectratio.py <catalog.json> <frame_verified.json | all> <mods-commit> [games.json]

With a game list, only the games on it are added; with "all" (since 2026-12-15, so most games
just work), every game in the catalog is, and Fratio shows each one only when it's installed on the Frame. Games that
already have a hand-written entry are left alone. Entries made earlier by this script are replaced, so running it
again picks up new fixes and new versions. Fixes that need manual steps, a launcher swap, mirrored copies, a
download from another site, or offline-only play are skipped.
"""
import json
import os
import sys
import urllib.parse

MODS_REPO = "TLin-Y/SteamAnyAspectRatioMods"
SKIP_KEYS = ("manual", "launcher_replacement", "mirror_destinations", "offline_only", "backup_file")
FROM = "AnyAspectRatio catalog"

# The catalog's display tags that tell a person something to do, in plain words.
TAG_HINTS = {
    "fullscreen": "Set the game to full screen in its own settings.",
    "set-window-mode": "Set the game's window mode in its own settings.",
    "new-res-in-game-menu": "Pick the new wide resolution in the game's own settings.",
    "select-3840x2160-in-game": "Pick 3840x2160 in the game's own settings.",
    "back-up-save-file-first": "Back up your save first.",
    "must-read-readme": "Read the fix's notes first (Details).",
}

# Licences checked by hand (2026-12-12) for fixes whose README names one; TLin-Y's own fixes are MIT.
LICENCE_BY_AUTHOR = {"TLin-Y": "MIT", "Lyall": "MIT", "p1xel8ted": "GPL-3.0", "m.vico": "CC BY-NC-ND 4.0"}


def clean_name(n):
    """The catalog names fixes ("Game - Custom Aspect Ratio"); the game's name is the part before the dash."""
    for tail in (" - Custom Aspect Ratio", " - Ultrawide Fix", " - Aspect Ratio Fix", " - Widescreen", " - FOV Crop", " Ultrawide Fix", " Fix"):
        if n.endswith(tail):
            return n[: -len(tail)]
    return n.rsplit(" - ", 1)[0] if " - " in n else n


def main(argv):
    if len(argv) < 4:
        print(__doc__)
        return 2
    cat = json.load(open(argv[1], encoding="utf-8"))
    fv = None if argv[2] == "all" else json.load(open(argv[2], encoding="utf-8"))
    pin = argv[3]
    book_path = argv[4] if len(argv) > 4 else os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "games.json")
    book = json.load(open(book_path, encoding="utf-8"))

    verified = None if fv is None else {str(g["appid"]): g for g in fv.get("all", [])}
    hand = {str(e["appid"]) for e in book["games"] if e.get("from") != FROM}
    kept = [e for e in book["games"] if e.get("from") != FROM]
    added, skipped = [], []
    for m in cat["mods"]:
        appid = str(m["steam_app_id"])
        if (verified is not None and appid not in verified) or appid in hand:
            continue
        src = m.get("source", {})
        if src.get("kind") != "archive" or any(k in m for k in SKIP_KEYS):
            skipped.append("%s (%s)" % (m["name"], "needs steps Fratio can't do"))
            continue
        credits = m.get("credits") or cat.get("default_credits") or [{"name": "TLin-Y"}]
        author = credits[0]["name"]
        page = "https://github.com/%s/tree/%s/%s" % (MODS_REPO, pin, urllib.parse.quote(src["path"].rsplit("/", 1)[0]))
        hints = [TAG_HINTS[t] for t in m.get("display_tags", []) if t in TAG_HINTS]
        if not m.get("ini_resolution"):
            hints.append("Not wide? Pick the widest size in the game's settings.")
        fix = {
            "name": m["name"],
            "author": author,
            "licence": LICENCE_BY_AUTHOR.get(author, "see the fix's page"),
            "page": page,
            "download": "https://raw.githubusercontent.com/%s/%s/%s" % (MODS_REPO, pin, urllib.parse.quote(src["path"])),
            "sha256": src["sha256"],
            "destination": src.get("destination", ""),
            "files": m["files"],
            "executable": m.get("executable", ""),
            "executable_alternatives": m.get("executable_alternatives", []),
            "ini_file": m.get("ini_file", ""),
            "ini_resolution": m.get("ini_resolution", []),
            "wine_dll_overrides": m.get("wine_dll_overrides", []),
            "catalog_id": m["id"],
        }
        name = verified[appid]["game"] if verified else clean_name(m["name"])
        added.append({
            "appid": int(appid),
            "name": name,
            "method": "fix",
            "from": FROM,
            "sizes": {"16:10": "untested", "21:9": "untested", "32:9": "untested"},
            "note": " ".join(["Adds a small fix so the game draws the shape you pick."] + hints),
            "fix": fix,
            "credits": "Aspect-ratio fix by %s (%s), from AnyAspectRatio by TLin-Y." % (author, fix["licence"]),
        })
    book["games"] = kept + sorted(added, key=lambda e: e["name"].lower())
    book.setdefault("sources", {})["anyaspectratio"] = {
        "catalog": "https://github.com/TLin-Y/AnyAspectRatio-Decky (defaults/catalog.json), MIT",
        "mods": "https://github.com/%s at commit %s" % (MODS_REPO, pin),
        "thanks": "TLin-Y and the fix authors credited per game. Support: https://ko-fi.com/lin66961",
    }
    tmp = book_path + ".new"
    with open(tmp, "w", encoding="utf-8", newline="\n") as f:
        json.dump(book, f, indent=2, ensure_ascii=False)
        f.write("\n")
    os.replace(tmp, book_path)
    print("added %d games from AnyAspectRatio (untested): %s" % (len(added), ", ".join(e["name"] for e in added)))
    if skipped:
        print("skipped: " + "; ".join(skipped))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
