#!/usr/bin/env python3
"""Add up everyone's Fratio game reports into app/community.json, which Fratio shows on each game's card.

    python tools/build_community.py --board [address]   copy every report from the community board (the address in
                                                        app/community.json if none is given) into
                                                        board/data/reports.jsonl, then add them up
    python tools/build_community.py --jsonl file        add up a saved copy of the board's reports.jsonl
    python tools/build_community.py --reports folder    add up the reports one Frame kept (data/reports/*.json)
    ... [--out file]                                    write somewhere else than app/community.json (tests)

The board makes the same sums itself, live; this is the same counting in Python, so anyone can check
it or do their own with the open data. Each Frame's newest report per game and shape counts once. Only the Python
standard library.
"""
import json
import os
import sys
import time
import urllib.request

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(HERE, "community.json")
COPY = os.path.join(os.path.dirname(HERE), "board", "data", "reports.jsonl")
SHAPES = ("16:9", "16:10", "21:9", "32:9")
QUESTIONS = ("picture", "ran", "hud", "controls", "opened")


def add_up(reports):
    """{appid: {shape: {reports, picture: {answer: count}, ran, hud, controls, opened, issues}}} and {appid: the most-sent name}."""
    newest = {}
    for r in reports:
        if r and not r.get("counted", 1):
            continue   # the board holds it back: it looks made up
        if not r or not str(r.get("appid", "")).isdigit() or r.get("shape") not in SHAPES or not r.get("picture"):
            continue
        k = (r.get("who", ""), str(r["appid"]), r["shape"])
        rank = (int(r["id"]),) if "id" in r else (r.get("time", ""),)
        if k not in newest or rank > newest[k][0]:
            newest[k] = (rank, r)
    games = {}
    for (_, appid, shape), (_, r) in sorted(newest.items()):
        c = games.setdefault(appid, {}).setdefault(shape, {"reports": 0, "picture": {}, "ran": {}, "hud": {},
                                                           "controls": {}, "opened": {}, "issues": {}})
        c["reports"] += 1
        for k in QUESTIONS:
            if r.get(k) and r[k] != "skip":
                c[k][r[k]] = c[k].get(r[k], 0) + 1
        for i in (r.get("issues") or "").split():   # any number of them in one report
            c["issues"][i] = c["issues"].get(i, 0) + 1
    sent = {}
    for r in reports:
        if r and r.get("game") and str(r.get("appid", "")) in games:
            n = sent.setdefault(str(r["appid"]), {})
            n[r["game"]] = n.get(r["game"], 0) + 1
    names = {a: max(n.items(), key=lambda kv: kv[1])[0] for a, n in sent.items()}
    return games, names


def read_jsonl(path):
    out = []
    for line in open(path, encoding="utf-8"):
        line = line.strip()
        if line:
            out.append(json.loads(line))
    return out


def board_address(given):
    if given:
        return given.rstrip("/")
    c = json.load(open(os.path.join(HERE, "community.json"), encoding="utf-8"))
    page = (c.get("report") or {}).get("page", "")
    return page.rstrip("/")


def main(argv):
    global OUT
    if "--out" in argv:
        OUT = argv[argv.index("--out") + 1]
    arg = lambda flag: argv[argv.index(flag) + 1] if argv.index(flag) + 1 < len(argv) and not argv[
        argv.index(flag) + 1].startswith("--") else ""
    if "--board" in argv:
        base = board_address(arg("--board"))
        if not base:
            print("no community board address yet (app/community.json report.page): nothing to copy")
            return 0
        req = urllib.request.Request(base + "/reports.jsonl", headers={"User-Agent": "Fratio community copy"})
        with urllib.request.urlopen(req, timeout=60) as r:
            body = r.read().decode("utf-8")
        os.makedirs(os.path.dirname(COPY), exist_ok=True)
        with open(COPY + ".new", "w", encoding="utf-8", newline="\n") as f:
            f.write(body)
        os.replace(COPY + ".new", COPY)
        reports = read_jsonl(COPY)
        print("copied %d reports from %s" % (len(reports), base))
    elif "--jsonl" in argv:
        reports = read_jsonl(arg("--jsonl"))
    elif "--reports" in argv:
        d = arg("--reports")
        reports = []
        for n in sorted(os.listdir(d)):
            if n.endswith(".json"):
                r = json.load(open(os.path.join(d, n), encoding="utf-8"))
                r["who"] = "this Frame"
                reports.append(r)
    else:
        print(__doc__)
        return 2
    games, names = add_up(reports)
    book = json.load(open(OUT, encoding="utf-8")) if os.path.isfile(OUT) else {}
    if games == book.get("games") and names == book.get("names"):
        print("community.json: no change (%d games)" % len(games))
        return 0
    book.update(games=games, names=names, built=time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()))
    with open(OUT + ".new", "w", encoding="utf-8", newline="\n") as f:
        json.dump(book, f, indent=1, ensure_ascii=False, sort_keys=True)
        f.write("\n")
    os.replace(OUT + ".new", OUT)
    print("community.json: %d Frames' reports on %d games" % (
        sum(c["reports"] for g in games.values() for c in g.values()), len(games)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
