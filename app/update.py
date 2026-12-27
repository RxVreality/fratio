#!/usr/bin/env python3
"""Fratio's updater: asks GitHub whether there's a newer Fratio, and installs it when the Update button is pressed.

The fratio program runs this (it shows what it prints, one tab-separated line):
  update.py check <this version>     newer <version> <needed 0/1> <what's new> <why it's needed>  |  newest <version>
  update.py install <this version>   installed <version>
  either can also print              error <what went wrong, for the person>

check reads the newest release's page on GitHub's API (nothing about the Frame or the person is sent) and keeps the
answer in data/update/latest.json. install takes that release's own installer (install-frame.sh), makes sure it's
byte for byte the file GitHub lists, and runs it with --update: it checks the download, tests the new Fratio before
anything is replaced, puts it in ~/fratio, and leaves restarting to the program that asked.

The first paragraph of a release's notes is what the tab shows. A release that fixes something everyone should have
can say so in its notes:
  <!-- fratio-min-ok: 0.7.1 | why, in a sentence -->      versions before 0.7.1 are told they need this one

Trying it before there's a release: data/update-test/ with a latest.json (as GitHub's API gives it) and the release's
files next to it is used instead of GitHub (tools/try_updater_on_frame.sh makes one). It's gone after the update.
Plain ASCII on purpose. Standard library only.
"""
import hashlib
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.environ.get("FRATIO_APP_DATA", os.path.join(HERE, "data"))
WORK = os.path.join(DATA, "update")
TEST = os.path.join(DATA, "update-test")
API = "https://api.github.com/repos/RxVreality/fratio/releases/latest"
FILES = "https://github.com/rxvreality/fratio/releases/download/"   # nothing else is ever downloaded and run
INSTALLER = "install-frame.sh"
GAME_RUNS = ("A game is running, and updating restarts Fratio. Close the game first (Steam button, then Exit game), "
             "then try again.")
# install-frame.sh's own exit codes, high enough not to be mistaken for one of curl's
WHY = {101: GAME_RUNS,
       102: "The download didn't match its checksum, so it wasn't installed. Try again.",
       103: "The new version didn't pass its own test on this Frame, so nothing was changed."}


def log(msg):
    try:
        with open(os.path.join(DATA, "fratio.log"), "a", encoding="utf-8") as f:
            f.write("%s update: %s\n" % (time.strftime("%Y-%m-%d %H:%M:%S"), msg))
    except OSError:
        pass


def say(*fields):
    print("\t".join(re.sub(r"\s+", " ", str(f)).strip() for f in fields))


def version_key(v):
    """Sorts versions: 0.10.0 after 0.9.1, and a test build (0.7.0-test1) before the release it's for."""
    core, _, pre = v.strip().lstrip("vV").partition("-")
    nums = [int(re.match(r"\d*", p).group() or 0) for p in core.split(".")]
    return (nums + [0, 0, 0, 0])[:4], pre == "", pre


def parse_release(r):
    """(version, what's new, versions before this need it, why) from GitHub's answer. Raises ValueError."""
    if not isinstance(r, dict) or r.get("draft") or r.get("prerelease"):
        raise ValueError("not a published release")
    version = str(r.get("tag_name", "")).strip().lstrip("vV")
    if not re.fullmatch(r"\d+(\.\d+)*(-[A-Za-z0-9.]+)?", version):
        raise ValueError("no version in it")
    body = (r.get("body") or "").replace("\r", "")
    m = re.search(r"<!--\s*fratio-min-ok:\s*([^|\s]+)\s*(?:\|(.*?))?-->", body, re.S)
    text = re.sub(r"<!--.*?(-->|\Z)", "", body, flags=re.S).strip()
    first = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", text.split("\n\n")[0])   # a link's words, not its address
    first = re.sub(r"[*`#]", "", first)
    return version, " ".join(first.split()), m.group(1).lstrip("vV") if m else "", (m.group(2) or "").strip() if m else ""


def fetch(url, path, limit):
    import urllib.request
    req = urllib.request.Request(url, headers={"User-Agent": "Fratio"})
    with urllib.request.urlopen(req, timeout=20) as r:
        data = r.read(limit + 1)
    if len(data) > limit:
        raise ValueError("much bigger than it should be")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".new", "wb") as f:
        f.write(data)
    os.replace(path + ".new", path)


def load(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def testing():
    return os.path.isfile(os.path.join(TEST, "latest.json"))


def check(mine):
    latest = os.path.join(WORK, "latest.json")
    try:
        if testing():
            os.makedirs(WORK, exist_ok=True)
            shutil.copyfile(os.path.join(TEST, "latest.json"), latest)
        else:
            fetch(API, latest, 4 << 20)
        version, new, min_ok, why = parse_release(load(latest))
    except Exception as e:   # offline, GitHub busy, or an answer that isn't a release
        log("couldn't look for a newer version (%s)" % e)
        say("error", "Couldn't reach GitHub to look for a newer version.")
        return
    if version_key(version) <= version_key(mine):
        say("newest", mine)
        return
    needed = bool(min_ok) and version_key(mine) < version_key(min_ok)
    say("newer", version, int(needed), new, why)


def game_running():
    return subprocess.run(["pgrep", "-f", "[S]teamLaunch AppId="], stdout=subprocess.DEVNULL,
                          stderr=subprocess.DEVNULL).returncode == 0


def install():
    # setup.sh and the launch options are made for ~/fratio, and that's where the installer puts it.
    if os.path.realpath(HERE) != os.path.realpath(os.path.expanduser("~/fratio/app")):
        raise RuntimeError("This Fratio isn't in ~/fratio, so it can't update itself.")
    if game_running():
        raise RuntimeError(GAME_RUNS)
    try:
        r = load(os.path.join(WORK, "latest.json"))
        version = parse_release(r)[0]
        asset = next(a for a in r.get("assets", []) if a.get("name") == INSTALLER)
    except Exception as e:
        log("no installer to get (%s)" % e)
        raise RuntimeError("That release has no Steam Frame download yet. Try again later.")
    for old in os.listdir(WORK):   # what a run that was cut off left
        p = os.path.join(WORK, old)
        if old != "latest.json":
            shutil.rmtree(p, ignore_errors=True) if os.path.isdir(p) and not os.path.islink(p) else os.remove(p)
    script = os.path.join(WORK, INSTALLER)
    env = dict(os.environ)
    try:
        if testing():
            shutil.copyfile(os.path.join(TEST, INSTALLER), script)
            env["FRATIO_TARBALL"] = os.path.join(TEST, "Fratio-%s-linux-arm64.tar.gz" % version)
        else:
            url = str(asset.get("browser_download_url", ""))
            if not url.lower().startswith(FILES):
                raise ValueError("an address that isn't Fratio's: " + url)
            fetch(url, script, 1 << 20)
    except Exception as e:
        log("the installer didn't download (%s)" % e)
        raise RuntimeError("The download didn't finish. Check the Frame's connection, then try again.")
    # Exactly the file GitHub lists, or it isn't started.
    with open(script, "rb") as f:
        got = "sha256:" + hashlib.sha256(f.read()).hexdigest()
    if str(asset.get("digest", "")).lower() != got:
        os.remove(script)
        log("the installer isn't the one GitHub lists (%s, not %s)" % (got, asset.get("digest")))
        raise RuntimeError("The download didn't match what GitHub lists, so it wasn't installed. Try again later.")
    log("installing %s" % version)
    # In a session of its own, so it finishes putting files in place even if Fratio is closed meanwhile.
    p = subprocess.Popen(["/bin/sh", script, "--update"], env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, start_new_session=True)
    try:
        out = p.communicate(timeout=300)[0]
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGTERM)
        out = p.communicate()[0]
        log("the installer took more than 5 minutes")
    for line in out.decode("utf-8", "replace").splitlines():
        log("  " + line)
    if p.returncode != 0:
        log("the installer stopped (%s)" % p.returncode)
        raise RuntimeError(WHY.get(p.returncode, "The update stopped before it finished. Try again; Details has the log."))
    log("%s is in place" % version)
    shutil.rmtree(WORK, ignore_errors=True)
    shutil.rmtree(TEST, ignore_errors=True)
    say("installed", version)


def main(argv):
    if len(argv) != 3 or argv[1] not in ("check", "install"):
        print(__doc__)
        return 2
    os.makedirs(DATA, exist_ok=True)
    try:
        check(argv[2]) if argv[1] == "check" else install()
    except RuntimeError as e:
        log("not installed: %s" % e)
        say("error", e)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
