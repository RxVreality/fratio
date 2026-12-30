#!/usr/bin/env python3
"""Fratio: the part that does the work. Fratio's dashboard tab (the fratio program) runs it and shows what it prints.

    fratio.py status                  every game Fratio can shape: installed? running? its shape now
    fratio.py set <appid> <shape>     16:9 puts the game back exactly as it was; 16:10 / 21:9 / 32:9 give it that screen
    fratio.py default <shape>         gives every game that can do it this shape now, the ones picked by hand too
    fratio.py sync                    the same for games installed since, or that were running then (quiet)
    fratio.py master on|off           off: every game back to normal (choices kept); on: choices put back
    fratio.py report <appid> <shape> <picture> <ran> <hud> <controls> [opened] [issue,issue or none] [note]
                                      tell the community how the game looks and runs (see ANSWERS and ISSUES for the words);
                                      it goes straight to the community board, no account needed
    fratio.py send                    send reports still waiting (the Frame was offline) to the community board
    fratio.py log [lines]             the end of the log

Two kinds of game:
  - the game book, games.json (see GAMES.md): games that need more than a screen size (a saved setting, a mod or one
    of AnyAspectRatio's fixes; its 196 fixes are all in the book, shown when the game is installed).
  - every other game installed here ("plain"): Steam's screen size for the game and Fratio's launch wrapper, which
    tells the game's engine the size as it starts (Unity, Unreal, Source, Godot). support.json says what's known about
    it (PCGamingWiki's ultrawide rating, Steam Frame Verified or Playable), which decides what's offered.
Fratio's dashboard program shapes the floating screen to whatever the game really draws, so a game that can't do a
size simply stays normal 16:9. "Every game" (fratio.py default) gives one shape to every game with reason to think it can
do it. A shape picked for one game after that is its own, until Every game is pressed again.
Everything a change replaces is written down first, under data/state/<appid>/, and 16:9 puts it back: Steam's launch
options and screen size for the game, the screen size the game saved in its own settings, and any mod files.

Output is one record per line, fields split by tabs:
    master  on|off
    default shape count total waiting   (the every-game shape, how many of the games here are at it now, and how many
                           will still get it: they were running, or are new)
    game    appid name installed running ready shape choice status credits
    size    appid shape works|untested|try|no
    community appid shape text   (everyone's reports for that shape, in one line)
    mine    appid shape text      (this Frame's last report for the game)
    ask     appid name shape minutes   (the last game played a while with no report since: the tab asks about it)
    msg     text          (what just happened, for the person)
    error   text
Only the Python standard library.
"""
try:
    import fcntl
except ImportError:   # only for running the tests on a Windows PC; the Frame always has it
    fcntl = None
import importlib.util
import json
import os
import re
import shutil
import sys
import tarfile
import time

sys.dont_write_bytecode = True   # keep the app folder clean


def env(name, default=None):
    """FRATIO_<name>, or the WIDE_<name> it was called while this was Wide Mode."""
    return os.environ.get("FRATIO_" + name, os.environ.get("WIDE_" + name, default))


HERE = os.path.dirname(os.path.abspath(__file__))
WM = env("WM", os.path.dirname(HERE))          # the Fratio folder (~/fratio)
HOME = os.path.expanduser("~")
STEAM = env("STEAM_ROOT", os.path.join(HOME, ".local/share/Steam"))
DATA = env("APP_DATA", os.path.join(HERE, "data"))
STATE = os.path.join(DATA, "state")
LOG = os.path.join(DATA, "fratio.log")
SETTINGS = os.path.join(DATA, "settings.json")
NORMAL = "16:9"
NORMAL_W, NORMAL_H = 1280, 720   # what Steam's gamescope gives a game on the Frame by default
DEFAULT_SHAPES = {NORMAL: None, "16:10": "1280x800", "21:9": "1720x720", "32:9": "2560x720"}
RUNNER = "fratio-run.sh"

out_lines = []


def emit(*fields):
    out_lines.append("\t".join(str(f).replace("\t", " ").replace("\n", " ") for f in fields))


def log(msg):
    os.makedirs(DATA, exist_ok=True)
    try:
        if os.path.getsize(LOG) > 300000:
            os.replace(LOG, LOG + ".old")
    except OSError:
        pass
    with open(LOG, "a", encoding="utf-8") as f:
        f.write("%s %s\n" % (time.strftime("%Y-%m-%d %H:%M:%S"), msg))


def load_json(path, default):
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return default


def save_json(path, obj):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".new"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(obj, f, indent=1, sort_keys=True)
    os.replace(tmp, path)


# ---------------------------------------------------------------------------------------------------------- Steam
class Steam:
    """Launch options and screen size per game, through the Steam client's own JavaScript (steam-shortcut.py).
    FRATIO_FAKE_STEAM=<file.json> keeps them in a file instead, for tests."""

    def __init__(self):
        self.fake = env("FAKE_STEAM")
        if not self.fake:
            spec = importlib.util.spec_from_file_location("steam_shortcut", os.path.join(HERE, "steam-shortcut.py"))
            self.m = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(self.m)

    def js(self, expr):
        return self.m.evaluate(expr)

    def get(self, ids):
        """{appid: {"opts": str or None, "res": str}}"""
        if not ids:
            return {}
        if self.fake:
            d = load_json(self.fake, {})
            return {i: d.get(str(i), {"opts": "", "res": "Default"}) for i in ids}
        expr = """(async()=>{const ids=%s, out={};
          await Promise.all(ids.map(id=>new Promise(r=>{let done=false;
            const h=SteamClient.Apps.RegisterForAppDetails(id,d=>{if(done)return;done=true;
              try{h.unregister()}catch(e){};out[id]={opts:d.strLaunchOptions};r()});
            setTimeout(()=>{if(!done){done=true;out[id]={opts:null};r()}},6000)})));
          for(const id of ids){out[id].res=await SteamClient.Apps.GetResolutionOverrideForApp(id)}
          return out})()""" % json.dumps(list(ids))
        got = self.js(expr) or {}
        return {i: got.get(str(i), {"opts": None, "res": None}) for i in ids}

    def app_info(self, ids):
        """{appid: {"vr_only": bool, "name": str}} from Steam's own app list. Kept in data/app_info.json: it doesn't
        change, and it's how VR-only games that no list here knows about are left out (Half-Life: Alyx, VRChat...)."""
        path = os.path.join(DATA, "app_info.json")
        known = load_json(path, {})
        missing = [i for i in ids if str(i) not in known]
        if missing:
            if self.fake:
                d = load_json(self.fake, {})
                got = {str(i): {"vr_only": bool(d.get(str(i), {}).get("vr_only")), "name": ""} for i in missing}
            else:
                try:
                    got = self.js("""JSON.stringify(Object.fromEntries(%s.map(i=>{const o=appStore.GetAppOverviewByAppID(i);
                        return [i, o ? {vr_only: !!o.vr_only, name: o.display_name || ""} : null]})))""" % json.dumps(missing))
                    got = json.loads(got) if isinstance(got, str) else (got or {})
                except Exception as e:
                    log("Steam's app list didn't answer (%s); VR-only games may show" % e)
                    got = {}
            for k, v in got.items():
                if v is not None:
                    known[k] = v
            if got:
                save_json(path, known)
        return {i: known.get(str(i), {}) for i in ids}

    def set(self, appid, res, opts):
        if self.fake:
            d = load_json(self.fake, {})
            d.setdefault(str(appid), {}).update({"opts": opts, "res": res})
            save_json(self.fake, d)
            return
        self.js("SteamClient.Apps.SetAppResolutionOverride(%d, %s)" % (appid, json.dumps(res)))
        self.js("SteamClient.Apps.SetAppLaunchOptions(%d, %s)" % (appid, json.dumps(opts)))

    def tools(self):
        """{appid: compatibility tool} for the games that have one picked in Steam (Properties, Compatibility)."""
        if self.fake:
            return {int(k): v["tool"] for k, v in load_json(self.fake, {}).items() if v.get("tool")}
        try:
            with open(os.path.join(STEAM, "config", "config.vdf"), encoding="utf-8", errors="replace") as f:
                text = f.read()
        except OSError:
            return {}
        m = re.search(r'"CompatToolMapping"\s*\{((?:[^{}]|\{[^{}]*\})*)\}', text)
        out = {}
        for appid, body in re.findall(r'"(\d+)"\s*\{([^{}]*)\}', m.group(1) if m else ""):
            name = re.search(r'"name"\s+"([^"]*)"', body)
            if name and name.group(1):
                out[int(appid)] = name.group(1)
        return out

    def set_tool(self, appid, tool):
        """Picks a game's compatibility tool ("" for Steam's own choice). True once Steam has written it down."""
        if self.fake:
            d = load_json(self.fake, {})
            d.setdefault(str(appid), {"opts": "", "res": "Default"})["tool"] = tool
            save_json(self.fake, d)
        else:
            self.js("SteamClient.Apps.SpecifyCompatTool(%d, %s)" % (appid, json.dumps(tool)))
        for _ in range(20):
            if self.tools().get(appid, "") == tool:
                return True
            time.sleep(0.5)
        return False


# ---------------------------------------------------------------------------------------------------- the library
def libraries():
    libs = []
    try:
        with open(os.path.join(STEAM, "steamapps/libraryfolders.vdf"), encoding="utf-8", errors="replace") as f:
            libs = re.findall(r'"path"\s+"([^"]*)"', f.read())
    except OSError:
        pass
    libs.append(STEAM)
    seen, res = set(), []
    for p in libs:
        p = p.replace("\\\\", "\\")
        if os.path.isdir(p) and os.path.realpath(p) not in seen:
            seen.add(os.path.realpath(p))
            res.append(p)
    return res


_installed = None


def installed_apps():
    """{appid: install} for every game in every Steam library here, from Steam's own manifests (read once)."""
    global _installed
    if _installed is not None:
        return _installed
    _installed = {}
    for lib in libraries():
        apps = os.path.join(lib, "steamapps")
        try:
            names = os.listdir(apps)
        except OSError:
            continue
        for n in names:
            m = re.match(r"appmanifest_(\d+)\.acf$", n)
            if not m or int(m.group(1)) in _installed:
                continue
            try:
                with open(os.path.join(apps, n), encoding="utf-8", errors="replace") as f:
                    text = f.read()
            except OSError:
                continue
            d = re.search(r'"installdir"\s+"([^"]*)"', text)
            if not d:
                continue
            appid = int(m.group(1))
            game = os.path.join(apps, "common", d.group(1))
            if not os.path.isdir(game):
                continue
            nm = re.search(r'"name"\s+"([^"]*)"', text)
            pfx = os.path.join(apps, "compatdata", str(appid), "pfx")
            if not os.path.isdir(pfx):
                pfx = os.path.join(STEAM, "steamapps", "compatdata", str(appid), "pfx")
            _installed[appid] = {"lib": lib, "game": game, "pfx": pfx, "installdir": d.group(1),
                                 "name": nm.group(1) if nm else d.group(1)}
    return _installed


def find_install(appid):
    return installed_apps().get(appid)


# Steam's own tools are in the library too; they're not games.
NOT_GAMES = re.compile(r"^(Proton|Steam Linux Runtime|Steamworks Common|SteamVR|Steam Audio|Steam Controller|"
                       r"Steamworks SDK|Proton EasyAntiCheat|Proton BattlEye|FEX$|Lepton \d|"
                       r"Contractors Showdown)", re.I)   # a VR game Steam doesn't mark as VR only

_cmdlines = None


def running(inst):
    """Is anything running from the game's folder? (Linux or Windows style path in its command line.)"""
    global _cmdlines
    if _cmdlines is None:
        _cmdlines = []
        me = os.getpid()
        if os.path.isdir("/proc"):
            for pid in os.listdir("/proc"):
                if not pid.isdigit() or int(pid) == me:
                    continue
                try:
                    with open("/proc/%s/cmdline" % pid, "rb") as f:
                        _cmdlines.append(f.read().decode("utf-8", "replace").lower())
                except OSError:
                    continue
    d = inst["installdir"].lower()
    needles = ("/common/%s/" % d, "\\common\\%s\\" % d, "/common/%s\x00" % d)
    return any(n in cmd for cmd in _cmdlines for n in needles)


# ------------------------------------------------------------------------------------------- the game's engine
# How each engine is told its screen size on its command line. fratio-run.sh adds these as the game starts (it finds
# the engine the same way), so a game draws the size Fratio gives it even if it saved another one.
ENGINE_NAMES = {"unity": "Unity", "unreal": "Unreal Engine", "source": "Source", "godot": "Godot"}


def engine_of(folder):
    """unity, unreal, source, godot or None, from the files in the game's folder."""
    try:
        names = os.listdir(folder)
    except OSError:
        return None
    low = {n.lower(): n for n in names}
    if "unityplayer.dll" in low or "unityplayer.so" in low or any(
            n.endswith("_Data") and os.path.isfile(os.path.join(folder, n, "globalgamemanagers")) for n in names):
        return "unity"
    if "engine" in low and any(os.path.isdir(os.path.join(folder, low["engine"], x)) for x in ("Binaries", "Config")):
        return "unreal"
    for n in names:
        if os.path.isdir(os.path.join(folder, n, "Binaries", "Win64")):
            try:
                if any(x.endswith("-Shipping.exe") for x in os.listdir(os.path.join(folder, n, "Binaries", "Win64"))):
                    return "unreal"
            except OSError:
                pass
    for f in ("bin/engine.dll", "bin/engine.so", "bin/engine_client.so", "game/bin/win64/engine2.dll"):
        if os.path.isfile(os.path.join(folder, f)):
            return "source"
    for n in names:  # Godot: game.pck next to game.exe (other engines' .pck files are sound banks)
        if n.lower().endswith(".pck") and any(n[:-4] + x in names for x in (".exe", ".x86_64", ".arm64")):
            return "godot"
    return None


# -------------------------------------------------------------------------------------- the game's saved settings
def rd(p):
    with open(p, encoding="utf-8", errors="surrogateescape", newline="") as f:
        return f.read()


def wr(p, s):
    tmp = p + ".wide-new"
    with open(tmp, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
        f.write(s)
    shutil.copymode(p, tmp)
    os.replace(tmp, p)


def reg_section(s, section):
    """Where a section is in a registry file or an .ini: (start, end), or None."""
    head = "[" + section.replace("\\", "\\\\") + "]"
    a = s.find(head)
    if a < 0:
        return None
    b = s.find("\n[", a + 1)
    return a, (len(s) if b < 0 else b)


def yaml_block(s, names):
    """Where a block is in a YAML file: (start, end) of the lines inside it, or None. names is the way down to it, one
    name per level, each matched by how it starts (a graphics card's full name can change with its driver)."""
    lo, hi, indent = 0, len(s), -1
    for name in names:
        found, pos = None, lo
        level = None   # how far this level's own lines are indented: deeper ones belong to other blocks
        for line in s[lo:hi].splitlines(True):
            text = line.strip()
            if text:
                ind = len(line) - len(line.lstrip(" "))
                if found is not None and ind <= level:
                    hi = pos
                    break
                level = ind if level is None else level
                if found is None and ind == level and ind > indent and text.startswith(name) and text.endswith(":"):
                    found = pos + len(line)
            pos += len(line)
        if found is None:
            return None
        lo, indent = found, level
    return lo, hi


def rule_span(rule, s):
    """The part of a settings file a rule is about: (start, end), or None if the file doesn't have it."""
    if rule.get("block"):
        return yaml_block(s, rule["block"])
    if rule.get("section"):   # the same name can be in other sections too (an .ini's console ones)
        return reg_section(s, rule["section"])
    return 0, len(s)


def rule_keys(rule):
    if rule["kind"] == "cfg":
        return {rule["line"]: "{w}x{h}"}
    return rule["keys"]


def key_re(kind, key):
    k = re.escape(key)
    if kind == "ini":
        return r"(?m)^(%s=)(\d+)" % k
    if kind == "kv":
        return r"(?m)^(\s*%s\s*=\s*)(\d+)" % k
    if kind == "yaml":
        return r"(?m)^( *%s: *)(\d+)" % k
    if kind == "cfg":
        return r"(?m)^(%s(?: |\s*=\s*))(\d+x\d+)" % k   # "resolution 1280x720", or "r.setres=1280x720f"
    if kind == "unityreg":
        return r'("%s_h\d+"=dword:)([0-9a-f]{8})' % k
    if kind == "unityxml":
        return r'(<pref name="%s" type="int">)(-?\d+)(?=</pref>)' % k
    raise ValueError("unknown kind of setting: %s" % kind)


def read_values(rule, path):
    """{key: value as text, or None if the game hasn't saved it}; None if there's no such file (or section)."""
    if not os.path.isfile(path):
        return None
    s = rd(path)
    span = rule_span(rule, s)
    if not span:
        return None
    s = s[span[0]:span[1]]
    vals = {}
    for k in rule_keys(rule):
        m = re.search(key_re(rule["kind"], k), s)
        if not m:
            vals[k] = None
        elif rule["kind"] == "unityreg":
            vals[k] = str(int(m.group(2), 16))
        else:
            vals[k] = m.group(2)
    return vals


def write_values(rule, path, want):
    """Sets the values that exist (a game that never saved one picks the screen it's given). A value of None removes
    the line where the format allows it (it wasn't there before Fratio). Returns a short description."""
    if not os.path.isfile(path):
        return "no file"
    s = rd(path)
    span = rule_span(rule, s)
    if not span:
        return "no section"
    lo, hi = span
    body = s[lo:hi]
    done = []
    for k, v in want.items():
        rx = key_re(rule["kind"], k)
        if v is None:
            if rule["kind"] in ("unityreg", "cfg"):
                line = r'"%s_h\d+"=dword:[0-9a-f]{8}\r?\n' % re.escape(k) if rule["kind"] == "unityreg" \
                    else r"(?m)^%s \d+x\d+.*\r?\n?" % re.escape(k)
                body, n = re.subn(line, "", body)
                if n:
                    done.append("%s removed" % k)
            continue
        if rule["kind"] == "unityreg":
            val = "%08x" % int(v)
        else:
            val = str(v)
        body, n = re.subn(rx, lambda m: m.group(1) + val, body, count=1)
        if n:
            done.append("%s=%s" % (k, v))
    s2 = s[:lo] + body + s[hi:]
    if s2 != s:
        wr(path, s2)
    return ", ".join(done) or "nothing to change"


def expand(text, ctx):
    for k, v in ctx.items():
        text = text.replace("{%s}" % k, str(v))
    return text


def guess_normal(template):
    """The value a setting has at normal 16:9 on the Frame, for a game made wide before notes were kept."""
    t = template.replace("{w}", str(NORMAL_W)).replace("{h}", str(NORMAL_H))
    return None if "{" in t else t


# --------------------------------------------------------------------------------------------------- games
class Game:
    def __init__(self, entry, shapes):
        self.e = entry
        self.id = int(entry["appid"])
        self.method = entry.get("method", "builtin")
        self.shapes = shapes
        self.inst = find_install(self.id)
        self.name = self.inst["name"] if self.inst and self.inst.get("name") else entry["name"]
        self.engine = engine_of(self.inst["game"]) if self.inst else None
        self.st = os.path.join(STATE, str(self.id))

    def ctx(self, w=None, h=None):
        c = {"wm": WM, "home": HOME, "app": HERE}
        if self.inst:
            c.update(game=self.inst["game"], pfx=self.inst["pfx"])
        if w:
            c.update(w=w, h=h)
        return c

    def size_state(self, shape):
        if shape == NORMAL:
            return "works"
        return self.e.get("sizes", {}).get(shape, "no")

    def build(self):
        """Which build of the game this is (for mods): proton or native."""
        files = self.e.get("mod", {}).get("build_files", {})
        for kind, f in files.items():
            if self.inst and os.path.isfile(os.path.join(self.inst["game"], f)):
                return kind
        return None

    def rules(self):
        b = self.build()
        return [r for r in self.e.get("screen_settings", []) if "when" not in r or r["when"] == b]

    def ready(self, shape_now):
        """None if it can be made wide here, else the reason it can't."""
        need = self.e.get("needs")
        if need and not os.path.exists(expand(need, self.ctx())):
            return self.e.get("needs_message", "Not ready on this Frame yet.")
        if self.method == "launcher" and shape_now == NORMAL and not os.path.isdir(os.path.join(self.st, "wide_files")):
            return self.e.get("needs_message", "Not ready on this Frame yet.")
        if self.method == "mod" and not self.build():
            return "This version of the game isn't one the mod knows."
        if self.method == "fix" and self.inst:
            fx = self.e["fix"]
            exes = [fx.get("executable")] + list(fx.get("executable_alternatives", []))
            if not any(e and os.path.exists(os.path.join(self.inst["game"], e)) for e in exes):
                return "This version of the game isn't one the fix knows."
        return None


def shape_of(opts, shapes):
    """The shape the launch options give a game, from Fratio's own part of them (or Wide Mode's, its old name)."""
    opts = opts or ""
    m = re.search(r"\b(?:FRATIO|WIDE)=(\d+)x(\d+)", opts) if re.search(r"(fratio|wide)-run\.sh", opts) else None
    m = m or re.search(r"wide-launch\.sh\s+(\d+)\s+(\d+)", opts)
    if not m:
        return NORMAL
    size = "%sx%s" % m.groups()
    for label, s in shapes.items():
        if s == size:
            return label
    return size


def current_shape(game, now):
    """The shape a game has now ("?" if Steam didn't say): Fratio's part of its launch options, or for a plain game
    the screen size in Steam, but only one Fratio set (a size the person picked in Steam themselves is theirs)."""
    opts = now.get("opts")
    if opts is None:
        return "?"
    if ours(opts):
        return shape_of(opts, game.shapes)
    if game.method == "plain" and os.path.isfile(os.path.join(game.st, "orig.json")):
        res = now.get("res") or "Default"
        for label, size in game.shapes.items():
            if size and size == res:
                return label
    return NORMAL


def ours(opts):
    return bool(opts) and bool(re.search(r"(fratio|wide)-run\.sh|wide-launch\.sh", opts))


def strip_ours(opts):
    """Launch options with Fratio's part taken out (for a game made wide before notes were kept)."""
    o = re.sub(r"\b(?:FRATIO|WIDE)(_NAME|_STYLE|_WAKEFIX|_FASTCORE)?=\S+\s*", "", opts or "")
    o = re.sub(r'\bWINEDLLOVERRIDES="[^"]*"\s*(?=\S*/(?:fratio|wide)-run\.sh)', "", o)
    o = re.sub(r"\S*/(?:fratio-run|wide-run|wide-launch)\.sh(\s+\d+\s+\d+)?\s*", "", o).strip()
    return "" if o == "%command%" else o


def wide_opts(game, orig_opts, w, h):
    """Launch options for a shape: Fratio's launch wrapper (it tells the game's engine the size, and loads the wake fix
    and any mod loader) around the person's own options."""
    tpl = game.e.get("launch_options")
    if tpl:
        return expand(tpl, game.ctx(w, h))
    ours_part = "FRATIO=%sx%s %s/%s" % (w, h, WM, RUNNER)
    o = (orig_opts or "").strip()
    dlls = game.e.get("fix", {}).get("wine_dll_overrides", []) if game.method == "fix" else []
    if dlls:
        # Proton loads the fix's DLL instead of its own copy (e.g. dinput8=n,b). Merged into the person's own
        # WINEDLLOVERRIDES if they set one; 16:9 puts their launch options back exactly from the notes.
        m = re.search(r'WINEDLLOVERRIDES=("([^"]*)"|(\S*))', o)
        if m:
            have = [x for x in (m.group(2) if m.group(2) is not None else m.group(3)).split(";") if x]
            names = {x.split("=")[0] for x in have}
            merged = ";".join(have + [d for d in dlls if d.split("=")[0] not in names])
            o = o[:m.start()] + 'WINEDLLOVERRIDES="%s"' % merged + o[m.end():]
        else:
            ours_part = 'WINEDLLOVERRIDES="%s" %s' % (";".join(dlls), ours_part)
    if not o:
        return ours_part + " %command%"
    if "%command%" in o:
        return o.replace("%command%", ours_part + " %command%", 1)
    return ours_part + " %command% " + o


# ------------------------------------------------------------------------------------- notes from before the app
def adopt_old_notes(game):
    """Hollow Knight, Risk of Rain 2 and BioShock were made wide by the earlier scripts, which kept their own notes
    of what was there before. Take those over (once) so 16:9 puts back the real originals, then move them aside so
    the old scripts and the app don't both own the game."""
    if os.path.isfile(os.path.join(game.st, "orig.json")):
        return
    stamp = time.strftime("%Y%m%d-%H%M%S")
    old = None
    if game.id == 367520 and os.path.isfile(os.path.join(WM, "hollow-knight/state/steam.orig")):
        old = os.path.join(WM, "hollow-knight/state")
    elif os.path.isfile(os.path.join(WM, "builtin", str(game.id), "state/steam.orig")):
        old = os.path.join(WM, "builtin", str(game.id), "state")
    if not old:
        return
    so = {}
    with open(os.path.join(old, "steam.orig"), encoding="utf-8") as f:
        for line in f:
            k, _, v = line.rstrip("\n").partition("=")
            v = v.strip()
            try:
                v = json.loads(v) if v else ""
            except ValueError:
                pass
            so[k] = v if v is not None else ""
    os.makedirs(game.st, exist_ok=True)
    orig = {"res": so.get("res") or "Default", "opts": so.get("opts") or "", "from": old}
    settings = {}
    screen = load_json(os.path.join(old, "screen.json"), {})
    prefs_path = ""
    if os.path.isfile(os.path.join(old, "prefs_path")):
        prefs_path = open(os.path.join(old, "prefs_path"), encoding="utf-8").read().strip()
    for r in game.rules():
        path = expand(r["file"], game.ctx())
        keys = list(rule_keys(r))
        if path in screen:
            wh = screen[path]
            vals = {}
            for k, t in rule_keys(r).items():
                if t == "{w}":
                    vals[k] = None if wh is None else str(wh[0])
                elif t == "{h}":
                    vals[k] = None if wh is None else str(wh[1])
                elif t == "{w}x{h}":
                    vals[k] = None if wh is None else "%dx%d" % tuple(wh)
            settings[path] = vals
        elif path == prefs_path and os.path.isfile(os.path.join(old, "prefs.orig")):
            v = read_values(r, os.path.join(old, "prefs.orig"))
            if v is not None:
                settings[path] = {k: v.get(k) for k in keys}
    save_json(os.path.join(game.st, "settings_orig.json"), settings)
    if os.path.isfile(os.path.join(old, "added.txt")):
        shutil.copy2(os.path.join(old, "added.txt"), os.path.join(game.st, "mod_added.txt"))
        if os.path.isdir(os.path.join(old, "originals")):
            shutil.copytree(os.path.join(old, "originals"), os.path.join(game.st, "mod_originals"), dirs_exist_ok=True)
    save_json(os.path.join(game.st, "orig.json"), orig)
    os.rename(old, old + ".moved-to-app." + stamp)
    log("%s: took over the notes kept by the earlier scripts (%s): Steam before %s, settings before %s"
        % (game.name, old, json.dumps(orig), json.dumps(settings)))


# ------------------------------------------------------------------------------------------------------ mods
def tar_members(path):
    with tarfile.open(path) as t:
        return [m for m in t.getmembers() if m.isfile() or m.issym()]


def mod_on(game):
    mod = game.e["mod"]
    g = game.inst["game"]
    pkg = os.path.join(HERE, mod["packages"][game.build()])
    added = os.path.join(game.st, "mod_added.txt")
    already = os.path.isfile(added)
    if not already:
        orig_dir = os.path.join(game.st, "mod_originals")
        names = []
        for m in tar_members(pkg):
            dst = os.path.join(g, m.name)
            if os.path.exists(dst):
                os.makedirs(os.path.dirname(os.path.join(orig_dir, m.name)), exist_ok=True)
                shutil.copy2(dst, os.path.join(orig_dir, m.name))
                log("%s: the mod replaces %s (original kept)" % (game.name, m.name))
            else:
                names.append(m.name)
        with open(added, "w", encoding="utf-8") as f:
            f.write("".join(n + "\n" for n in names))
    with tarfile.open(pkg) as t:
        # Already in place (a size change): only fill in anything missing, so the mod's own settings stay as they are.
        members = [m for m in t.getmembers() if not (already and os.path.lexists(os.path.join(g, m.name)))]
        t.extractall(g, members=members, filter="data")
    snap = os.path.join(game.st, "mod_snapshot.tar.gz")
    if os.path.isfile(snap):
        # The mod's own settings, logs and cache from the last time it was on.
        with tarfile.open(snap) as t:
            t.extractall(g, filter="data")
        os.remove(snap)
        log("%s: mod settings from last time put back" % game.name)
    for f in ("run_bepinex.sh",):
        p = os.path.join(g, f)
        if os.path.isfile(p):
            os.chmod(p, 0o755)
    log("%s: mod %s by %s in place (%s build)" % (game.name, mod["name"], mod["author"], game.build()))


def mod_off(game):
    mod = game.e["mod"]
    g = game.inst["game"]
    paths = [p for p in mod.get("mod_paths", []) if os.path.lexists(os.path.join(g, p))]
    if paths:
        snap = os.path.join(game.st, "mod_snapshot.tar.gz")
        with tarfile.open(snap + ".new", "w:gz") as t:
            for p in paths:
                t.add(os.path.join(g, p), arcname=p)
        os.replace(snap + ".new", snap)
    added = os.path.join(game.st, "mod_added.txt")
    if os.path.isfile(added):
        for n in open(added, encoding="utf-8").read().splitlines():
            p = os.path.join(g, n)
            if n and os.path.lexists(p) and not os.path.isdir(p):
                os.remove(p)
    for p in paths:
        full = os.path.join(g, p)
        if os.path.isdir(full) and not os.path.islink(full):
            shutil.rmtree(full)
        elif os.path.lexists(full):
            os.remove(full)
    orig_dir = os.path.join(game.st, "mod_originals")
    if os.path.isdir(orig_dir):
        shutil.copytree(orig_dir, g, dirs_exist_ok=True)
        shutil.rmtree(orig_dir)
    if os.path.isfile(added):
        os.remove(added)
    log("%s: mod taken out (its settings kept for next time)" % game.name)


# ------------------------------------------------------------------------------- a game with 16:9 written into it
# Some games make their own black sides: their code works the picture's size out as 16:9, whatever the screen is. The
# game book's "code_change" says which few bytes of the game's program file to look for and what to put there. Nothing
# is copied aside: the note keeps the bytes that were there and what the file looked like after, so 16:9 puts the same
# bytes back, and a file Steam has replaced since (an update) is never touched with an old note.
def sha(data):
    import hashlib
    return hashlib.sha256(data).hexdigest()


def code_file(game):
    import glob
    found = glob.glob(os.path.join(glob.escape(game.inst["game"]), game.e["code_change"]["file"]))
    return found[0] if len(found) == 1 else None


def code_plain(game, path):
    """The file's bytes with Fratio's own change taken back out, and whether it had one."""
    with open(path, "rb") as f:
        data = f.read()
    note = load_json(os.path.join(game.st, "code_change.json"), {})
    if note.get("after") != sha(data):
        return data, False
    at, was = note["at"], bytes.fromhex(note["was"])
    return data[:at] + was + data[at + len(was):], True


def code_bytes(template, was, w, h):
    """The new bytes: hex, @5 for the old byte number 5, {wide} for how much wider than 16:9 the shape is (a float)."""
    import struct
    out = b""
    for t in template.split():
        if t == "{wide}":
            out += struct.pack("<f", int(w) / int(h) / (16 / 9))
        elif t.startswith("@"):
            out += was[int(t[1:]):int(t[1:]) + 1]
        else:
            out += bytes.fromhex(t)
    if len(out) != len(was):
        raise RuntimeError("The game book's code change doesn't fit.")
    return out


def write_bytes(path, data):
    tmp = path + ".wide-new"
    with open(tmp, "wb") as f:
        f.write(data)
    shutil.copymode(path, tmp)
    os.replace(tmp, path)


def code_on(game, w, h):
    """Returns what it did, or raises if this version of the game doesn't have the code the book expects, once."""
    spec = game.e["code_change"]
    path = code_file(game)
    data = code_plain(game, path)[0] if path else b""
    rx = b"".join(b"." if t == "??" else re.escape(bytes.fromhex(t)) for t in spec["find"].split())
    hits = list(re.finditer(rx, data, re.S))
    if len(hits) != 1:
        raise RuntimeError("This version of %s isn't one the wide fix knows." % game.name)
    at, was = hits[0].start(), hits[0].group()
    new = data[:at] + code_bytes(spec["replace"], was, w, h) + data[at + len(was):]
    with open(path, "rb") as f:
        same = f.read() == new
    if not same:
        # The note first: if this is cut off before the file changes, the note doesn't match it and is ignored.
        os.makedirs(game.st, exist_ok=True)
        save_json(os.path.join(game.st, "code_change.json"), {"at": at, "was": was.hex(), "after": sha(new)})
        write_bytes(path, new)
    return "%s at %d %s for %sx%s" % (os.path.basename(path), at, "already changed" if same else "changed", w, h)


def code_off(game):
    path, note = code_file(game), os.path.join(game.st, "code_change.json")
    if path:
        data, ours_in = code_plain(game, path)
        if ours_in:
            write_bytes(path, data)
        log("%s: %s %s" % (game.name, os.path.basename(path), "put back" if ours_in else "has no change of Fratio's"))
    if os.path.isfile(note):
        os.remove(note)


# ------------------------------------------------------------------- downloaded fixes (AnyAspectRatio catalog)
FIX_CACHE = os.path.join(DATA, "cache")


def fix_archive(game):
    """The fix's zip, downloaded once from its author's repository and checked against the catalog's checksum.
    FRATIO_FIX_DIR=<folder> takes <sha256>.zip from that folder instead (tests, offline)."""
    import hashlib
    import urllib.request
    fx = game.e["fix"]
    want = fx["sha256"].lower()
    path = os.path.join(FIX_CACHE, want + ".zip")
    local = env("FIX_DIR")

    def ok(p):
        h = hashlib.sha256()
        with open(p, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
        return h.hexdigest() == want
    if os.path.isfile(path) and ok(path):
        return path
    os.makedirs(FIX_CACHE, exist_ok=True)
    tmp = path + ".part"
    try:
        if local:
            shutil.copyfile(os.path.join(local, want + ".zip"), tmp)
        else:
            log("%s: downloading the fix from %s" % (game.name, fx["download"]))
            req = urllib.request.Request(fx["download"], headers={"User-Agent": "Fratio"})
            with urllib.request.urlopen(req, timeout=60) as r, open(tmp, "wb") as f:
                total = 0
                for chunk in iter(lambda: r.read(1 << 20), b""):
                    total += len(chunk)
                    if total > 512 << 20:
                        raise RuntimeError("the download is far bigger than a fix should be")
                    f.write(chunk)
    except Exception as e:
        if os.path.exists(tmp):
            os.remove(tmp)
        raise RuntimeError("Couldn't download the fix for %s (%s). Is the Frame online?" % (game.name, e))
    if not ok(tmp):
        os.remove(tmp)
        raise RuntimeError("The fix for %s didn't match its checksum, so it wasn't used." % game.name)
    os.replace(tmp, path)
    return path


def fix_members(game, z):
    """{file relative to the game folder: name inside the zip}"""
    fx = game.e["fix"]
    dest = fx.get("destination", "").strip("/")
    names = set(n for n in z.namelist() if not n.endswith("/"))
    out = {}
    for rel in fx["files"]:
        if rel.startswith("/") or "\\" in rel or ".." in rel.split("/"):
            raise RuntimeError("The fix for %s wants a file outside the game's folder." % game.name)
        inner = rel[len(dest) + 1:] if dest and rel.startswith(dest + "/") else rel
        if inner in names:
            out[rel] = inner
            continue
        found = [n for n in names if n.endswith("/" + inner) and n.count("/") == inner.count("/") + 1]
        if len(found) != 1:
            raise RuntimeError("The fix for %s is missing %s." % (game.name, rel))
        out[rel] = found[0]
    return out


def fix_set_size(game, w, h):
    """Write the shape into the fix's own settings file, as the catalog says (pixels, or a ratio such as 32:9)."""
    import math
    fx = game.e["fix"]
    if not fx.get("ini_file") or not fx.get("ini_resolution"):
        return
    path = os.path.join(game.inst["game"], fx["ini_file"])
    if not os.path.isfile(path):
        return
    s = rd(path)
    for r in fx["ini_resolution"]:
        if r.get("kind") == "ratio":
            g = math.gcd(int(w), int(h))
            vals = {r["width"]: str(int(w) // g), r["height"]: str(int(h) // g)}
        else:
            vals = {r["width"]: str(w), r["height"]: str(h)}
        head = re.search(r"(?mi)^\[%s\]\s*$" % re.escape(r["section"]), s)
        if not head:
            continue
        end = re.search(r"(?m)^\[", s[head.end():])
        lo, hi = head.end(), head.end() + (end.start() if end else len(s) - head.end())
        body = s[lo:hi]
        for k, v in vals.items():
            body = re.sub(r"(?mi)^([ \t]*%s[ \t]*=[ \t]*)([^;#\r\n]*?)([ \t]*(?:[;#][^\r\n]*)?\r?)$" % re.escape(k),
                          lambda m: m.group(1) + v + m.group(3), body, count=1)
        s = s[:lo] + body + s[hi:]
    wr(path, s)
    log("%s: fix settings set to %sx%s (%s)" % (game.name, w, h, fx["ini_file"]))


def fix_on(game, w, h):
    import zipfile
    g = game.inst["game"]
    added = os.path.join(game.st, "fix_added.txt")
    if not os.path.isfile(added):
        arc = fix_archive(game)
        orig_dir = os.path.join(game.st, "fix_originals")
        with zipfile.ZipFile(arc) as z:
            members = fix_members(game, z)
            new = []
            for rel in members:
                dst = os.path.join(g, rel)
                if os.path.exists(dst):
                    os.makedirs(os.path.dirname(os.path.join(orig_dir, rel)), exist_ok=True)
                    shutil.copy2(dst, os.path.join(orig_dir, rel))
                    log("%s: the fix replaces %s (original kept)" % (game.name, rel))
                else:
                    new.append(rel)
            with open(added, "w", encoding="utf-8") as f:
                f.write("".join(n + "\n" for n in new))
            for rel, inner in members.items():
                dst = os.path.join(g, rel)
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                with z.open(inner) as src, open(dst + ".wide-new", "wb") as out:
                    shutil.copyfileobj(src, out)
                os.replace(dst + ".wide-new", dst)
        fx = game.e["fix"]
        log("%s: fix %s by %s in place" % (game.name, fx["name"], fx["author"]))
    fix_set_size(game, w, h)


def fix_off(game):
    g = game.inst["game"]
    added = os.path.join(game.st, "fix_added.txt")
    if os.path.isfile(added):
        for n in open(added, encoding="utf-8").read().splitlines():
            p = os.path.join(g, n)
            if n and os.path.isfile(p):
                os.remove(p)
                parent = os.path.dirname(p)
                while parent != g and os.path.isdir(parent) and not os.listdir(parent):
                    os.rmdir(parent)
                    parent = os.path.dirname(parent)
    orig_dir = os.path.join(game.st, "fix_originals")
    if os.path.isdir(orig_dir):
        shutil.copytree(orig_dir, g, dirs_exist_ok=True)
        shutil.rmtree(orig_dir)
    if os.path.isfile(added):
        os.remove(added)
    log("%s: fix taken out, game files as they were" % game.name)


# ----------------------------------------------------------------------------------- launcher games (Hades)
def swap_files(game, sw=None):
    sw = sw or game.e["swap"]
    o = expand(sw["originals"], game.ctx())
    skip = set(sw.get("skip", []))
    files = []
    for root, _, names in os.walk(o):
        for n in names:
            rel = os.path.relpath(os.path.join(root, n), o)
            if rel not in skip:
                files.append(rel)
    return o, files


def swap_off(game, sw=None):
    """Keep the wide game files, then put the original ones back."""
    sw = sw or game.e["swap"]
    o, files = swap_files(game, sw)
    g = game.inst["game"]
    keep = os.path.join(game.st, "wide_files")
    for rel in files:
        if os.path.isfile(os.path.join(g, rel)):
            os.makedirs(os.path.dirname(os.path.join(keep, rel)), exist_ok=True)
            shutil.copy2(os.path.join(g, rel), os.path.join(keep, rel))
    for p in sw.get("mod_paths", []):
        src = os.path.join(g, p)
        if os.path.exists(src):
            dst = os.path.join(keep, p)
            if os.path.exists(dst):
                shutil.rmtree(dst) if os.path.isdir(dst) else os.remove(dst)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.move(src, dst)
            parent = os.path.dirname(src)
            if parent != g and os.path.isdir(parent) and not os.listdir(parent):
                os.rmdir(parent)
    for rel in files:
        os.makedirs(os.path.dirname(os.path.join(g, rel)), exist_ok=True)
        shutil.copy2(os.path.join(o, rel), os.path.join(g, rel))
    log("%s: original game files back (%d files); the wide ones kept for next time" % (game.name, len(files)))


def swap_on(game):
    keep = os.path.join(game.st, "wide_files")
    g = game.inst["game"]
    if not os.path.isdir(keep):
        raise RuntimeError(game.e.get("needs_message", "the wide files aren't here"))
    shutil.copytree(keep, g, dirs_exist_ok=True)
    log("%s: wide game files back in place" % game.name)


def leave_old_launcher(game, opts):
    """Hades used to be made wide by its own launcher (wide-launch.sh: the game in a second gamescope, its files
    patched with Hephaistos). A game there is out of reach of Steam's own gamescope, so Steam's performance overlay
    never showed on it. It now takes a fix in Steam's own gamescope like other games, so the first change puts its
    original files back (the patched ones are kept in the notes) and drops the old launcher from its launch options."""
    old = game.e.get("old_launcher")
    if not old or not game.inst:
        return
    g = game.inst["game"]
    patched = [p for p in old.get("mod_paths", []) if os.path.exists(os.path.join(g, p))]
    if not patched:
        return
    o = expand(old["originals"], game.ctx())
    if not os.path.isdir(o):
        raise RuntimeError("%s still has an older wide patch (%s), and this Frame doesn't have its original files. In "
                           "Steam: %s, Properties, Installed Files, Verify integrity of game files. Then pick again."
                           % (game.name, patched[0], game.name))
    swap_off(game, old)
    log("%s: moved off its old launcher (%s): original files back, ready for the fix" % (game.name, ", ".join(patched)))


# ------------------------------------------------------------------------------------------- set one game
def set_shape(game, shape, steam, now=None):
    if not game.inst:
        raise RuntimeError("%s isn't installed on this Frame." % game.name)
    if running(game.inst):
        raise RuntimeError("%s is running. Close it first (Steam button, then Exit game), then pick again."
                           % game.name)
    if game.size_state(shape) == "no":
        raise RuntimeError("%s can't do %s yet." % (game.name, shape))
    now = now or steam.get([game.id])[game.id]
    if now.get("opts") is None:
        raise RuntimeError("Steam didn't answer about %s. Try again in a moment." % game.name)
    cur = current_shape(game, now)
    why = game.ready(cur)
    if why and shape != NORMAL:
        raise RuntimeError(why)
    adopt_old_notes(game)
    os.makedirs(game.st, exist_ok=True)
    leave_old_launcher(game, now["opts"])
    orig_file = os.path.join(game.st, "orig.json")
    sett_file = os.path.join(game.st, "settings_orig.json")
    orig = load_json(orig_file, None)

    if shape == NORMAL:
        if orig is None and not ours(now["opts"]):
            return "%s is already normal 16:9." % game.name
        if orig is None:
            orig = {"res": "Default", "opts": strip_ours(now["opts"]), "guessed": True}
            log("%s: no notes from before; normal launch options worked out as %r" % (game.name, orig["opts"]))
        if game.method == "mod":
            mod_off(game)
        elif game.method == "fix":
            fix_off(game)
        elif game.method == "launcher":
            swap_off(game)
        if game.e.get("code_change"):
            code_off(game)
        saved = load_json(sett_file, {})
        for r in game.rules():
            path = expand(r["file"], game.ctx())
            if path in saved:
                vals = saved[path]
            else:
                vals = {k: guess_normal(t) for k, t in rule_keys(r).items()}
                vals = {k: v for k, v in vals.items() if v is not None}
            log("%s: %s -> %s" % (game.name, path, write_values(r, path, vals)))
        steam.set(game.id, orig.get("res") or "Default", orig.get("opts") or "")
        after = steam.get([game.id])[game.id]
        if (after.get("opts") or "") != (orig.get("opts") or "") or (after.get("res") or "Default") != (orig.get("res") or "Default"):
            raise RuntimeError("Steam didn't take the change for %s (it says %r, %r)." % (game.name, after.get("res"), after.get("opts")))
        hist = os.path.join(game.st, "history")
        os.makedirs(hist, exist_ok=True)
        stamp = time.strftime("%Y%m%d-%H%M%S")
        for f in (orig_file, sett_file):
            if os.path.isfile(f):
                os.replace(f, os.path.join(hist, stamp + "-" + os.path.basename(f)))
        log("%s: back to normal 16:9. Steam: screen %s, launch options %r" % (game.name, after.get("res"), after.get("opts")))
        return "%s is back to normal 16:9, exactly as before." % game.name

    w, h = game.shapes[shape].split("x")
    if orig is None:
        if ours(now["opts"]):
            orig = {"res": "Default", "opts": strip_ours(now["opts"]), "guessed": True}
        else:
            orig = {"res": now.get("res") or "Default", "opts": now["opts"] or ""}
        save_json(orig_file, orig)
        log("%s: Steam before Fratio: screen %s, launch options %r" % (game.name, orig["res"], orig["opts"]))
    saved = load_json(sett_file, {})
    for r in game.rules():
        path = expand(r["file"], game.ctx())
        if path not in saved:
            vals = read_values(r, path)
            if vals is not None:
                if ours(now["opts"]):   # already wide before notes were kept: its normal values are 1280x720
                    vals = {k: (guess_normal(rule_keys(r)[k]) if v is not None else None) for k, v in vals.items()}
                saved[path] = vals
                log("%s: saved before Fratio: %s = %s" % (game.name, path, json.dumps(vals)))
    save_json(sett_file, saved)
    if game.method == "mod":
        mod_on(game)
    elif game.method == "fix":
        fix_on(game, w, h)
    elif game.method == "launcher" and cur == NORMAL:
        swap_on(game)
    if game.e.get("code_change"):
        log("%s: %s" % (game.name, code_on(game, w, h)))
    for r in game.rules():
        path = expand(r["file"], game.ctx())
        want = {k: expand(t, {"w": w, "h": h}) for k, t in rule_keys(r).items()}
        log("%s: %s -> %s" % (game.name, path, write_values(r, path, want)))
    opts = wide_opts(game, orig["opts"], w, h)
    steam.set(game.id, "%sx%s" % (w, h), opts)
    after = steam.get([game.id])[game.id]
    if after.get("opts") != opts or after.get("res") != "%sx%s" % (w, h):
        raise RuntimeError("Steam didn't take the change for %s (it says %r, %r)." % (game.name, after.get("res"), after.get("opts")))
    log("%s: now %s. Steam: screen %s, launch options %r" % (game.name, shape, after["res"], after["opts"]))
    if game.method == "plain":
        return ("%s is set to %s. Start it from your library: if the game draws %s, Fratio shapes the screen to it; "
                "if it can't, the screen stays normal 16:9." % (game.name, shape, shape))
    extra = "" if game.size_state(shape) == "works" else " %s hasn't been tried on this game yet." % shape
    return "%s is set to %s. Start it from your library to play it at %s.%s" % (game.name, shape, shape, extra)


# --------------------------------------------------------------------------------------- games that don't start
# Some games crash as they start in the version Steam picks on the Frame. The game book's "launch_fixes" says which
# compatibility tool gets them going. Only done when someone presses Fix launch: Steam downloads the game's other
# version, which can keep its saves somewhere else. It has nothing to do with the shape, so 16:9 and Fratio's switch
# leave it alone, and Undo fix puts back what was picked before.
def launch_fixes():
    book = load_json(env("GAMES", os.path.join(HERE, "games.json")), {})
    return {int(f["appid"]): f for f in book.get("launch_fixes", [])}


def launch_fix_state(g, fix, tools):
    """needed; fixed (Fratio did it, so it can undo it); or own (the person picked a Proton themselves)."""
    tool = tools.get(g.id, "")
    if tool == fix["tool"] and os.path.isfile(os.path.join(g.st, "launch_orig.json")):
        return "fixed"
    return "own" if tool == fix["tool"] or tool.lower().startswith("proton") else "needed"


def fix_launch(g, on, steam):
    fix = launch_fixes().get(g.id)
    if not fix:
        raise RuntimeError("Fratio has no launch fix for %s." % g.name)
    if running(g.inst):
        raise RuntimeError("%s is running. Close it first (Steam button, then Exit game), then try again." % g.name)
    state, note = launch_fix_state(g, fix, steam.tools()), os.path.join(g.st, "launch_orig.json")
    if on:
        if state != "needed":
            return "%s already runs through Proton." % g.name
        before = steam.tools().get(g.id, "")
        os.makedirs(g.st, exist_ok=True)
        save_json(note, {"tool": before})
        if not steam.set_tool(g.id, fix["tool"]):
            raise RuntimeError("Steam didn't take the change for %s. Try again in a moment." % g.name)
        log("%s: launch fix on, compatibility tool %r -> %r" % (g.name, before, fix["tool"]))
        return ("%s now uses its Windows version through Proton. Steam downloads it first; then start the game from "
                "your library. Saves from the other version may not show up in it." % g.name)
    if state != "fixed":
        raise RuntimeError("Fratio didn't change how %s starts, so there's nothing to undo." % g.name)
    before = load_json(note, {}).get("tool", "")
    if not steam.set_tool(g.id, before):
        raise RuntimeError("Steam didn't take the change for %s. Try again in a moment." % g.name)
    os.remove(note)
    log("%s: launch fix undone, compatibility tool back to %r" % (g.name, before))
    return "%s starts the way it did before the fix. Steam downloads that version again." % g.name


# ------------------------------------------------------------------------------------------- as a game starts
def at_start(appid, size):
    """fratio-run.sh calls this right before a game in the book starts: "launch <appid> <WxH>".
    - Saved settings marked "at_start" are written again: some games save another size when they close, or go back to
      their own, so writing them only when a shape is picked isn't enough.
    - "fills_wide" leaves a note for the fratio program: this game really draws wide, so 16:9 videos and menus with
      black sides don't mean it can't.
    - "code_change" is written again, and only a game that has it counts as filling the shape.
    Doesn't ask Steam anything or wait for Fratio's lock: a game is waiting for it."""
    m = re.fullmatch(r"([1-9]\d*)x([1-9]\d*)", size)
    if not m:
        return
    book = load_json(env("GAMES", os.path.join(HERE, "games.json")), {})
    entry = next((e for e in book.get("games", []) if int(e["appid"]) == appid), None)
    if not entry:
        return
    g = Game(entry, book.get("shapes", DEFAULT_SHAPES))
    fills = entry.get("fills_wide")
    if entry.get("code_change"):   # again at each start: a game update undoes it
        fills = False
        try:
            if g.inst:
                print("code change: %s" % code_on(g, m.group(1), m.group(2)))
                fills = True
        except (RuntimeError, OSError) as e:
            print("code change: not changed (%s)" % e)
            log("%s starts: stays 16:9 inside (%s)" % (g.name, e))
    marker = os.path.join(DATA, "fills_wide", str(appid))
    if fills:
        os.makedirs(os.path.dirname(marker), exist_ok=True)
        open(marker, "w").close()
    elif os.path.exists(marker):
        os.remove(marker)
    if not g.inst:
        return
    for r in g.rules():
        if not r.get("at_start"):
            continue
        path = expand(r["file"], g.ctx())
        want = {k: expand(t, {"w": m.group(1), "h": m.group(2)}) for k, t in rule_keys(r).items()}
        have = read_values(r, path)
        if have is None or all(v is None or v == want[k] for k, v in have.items()):
            print("saved size: %s" % ("not saved yet" if have is None else "already %s" % size))
            continue
        did = write_values(r, path, want)
        print("saved size: was %s, now %s" % (json.dumps(have), did))
        log("%s starts: it had saved %s; %s" % (g.name, json.dumps(have), did))


# ------------------------------------------------------------------------------------------------- commands
def plain_entry(appid, name, sup, engine):
    """A game the book doesn't have: which sizes to offer and why, from what's known about it.
       untested  there's reason to think it works (PCGamingWiki says so, or its engine draws wider by itself)
       try       nothing known either way: pick it to see (Fratio keeps the screen 16:9 if the game can't)
       no        known not to work
    16:10 is the Steam Deck's screen and most games were made ready for the Deck, so every game gets it."""
    sup = sup or {}
    uw, fix = sup.get("uw", ""), sup.get("fix", "")
    why = []
    if engine:
        why.append("%s: Fratio tells it the size as it starts." % ENGINE_NAMES[engine])
    if uw == "true":
        why.append("PCGamingWiki: draws ultrawide.")
        wide = "untested"
    elif uw == "limited":
        why.append("PCGamingWiki: ultrawide with some limits.")
        wide = "untested"
    elif uw == "false":
        why.append("PCGamingWiki: no ultrawide.")
        wide = "no"
    elif uw == "hackable":
        why.append("PCGamingWiki: ultrawide needs a fix%s." % (" (%s)" % fix if fix else ""))
        wide = "try"
    else:
        wide = "untested" if engine in ("unity", "source") else "try"
    if sup.get("frame") == "verified":
        why.append("Frame Verified.")
    return {"appid": appid, "name": name, "method": "plain", "note": " ".join(why),
            "sizes": {"16:10": "untested", "21:9": wide, "32:9": wide}}


def load_games():
    """The game book's games, then every other game installed here as a plain one. Steam's own tools and games known
    to be VR only are left out. The book's games not installed here are left out too (there are 200 of them)."""
    book = load_json(env("GAMES", os.path.join(HERE, "games.json")), {})
    shapes = book.get("shapes", DEFAULT_SHAPES)
    inst = installed_apps()
    games = [Game(e, shapes) for e in book.get("games", []) if int(e["appid"]) in inst]
    known = {g.id for g in games}
    support = {int(v["appid"]): v for v in
               load_json(env("SUPPORT", os.path.join(HERE, "support.json")), {}).get("games", [])}
    for appid, i in sorted(inst.items()):
        if appid in known or NOT_GAMES.match(i.get("name", "")):
            continue
        sup = support.get(appid)
        if sup and sup.get("vr") == "VR only":
            continue
        games.append(Game(plain_entry(appid, i.get("name") or (sup or {}).get("name", str(appid)), sup,
                                      engine_of(i["game"])), shapes))
    return games, shapes


def settings():
    s = load_json(SETTINGS, {})
    s.setdefault("master", True)
    s.setdefault("choices", {})     # each game's last shape, so master on puts it back
    s.setdefault("default", NORMAL)  # the shape for every game that can do it ("Every game" in the tab)
    # Games with their own pick, which the every-game shape leaves alone. Settings from before the every-game shape:
    # every game set to a shape then counts as its own pick, so nothing set up by hand is undone.
    s.setdefault("own", sorted(k for k, v in s["choices"].items() if v != NORMAL))
    s.setdefault("by_default", [])  # games that follow the every-game shape since it was last pressed
    return s


def follows(g, s):
    return str(g.id) not in s["own"]


def default_for(g, s):
    """The shape the every-game setting gives this game: the setting itself where there's reason to think the game
    can do it (tested, or untested with evidence), normal 16:9 where not (Celeste and OneShot, say, need a mod for 21:9)."""
    d = s["default"]
    return d if g.size_state(d) in ("works", "untested") else NORMAL


def waiting_for(g, s, cur):
    """Does this game still have to get the every-game shape? (It was running then, or it's new.)"""
    if not s["master"] or not follows(g, s) or cur in ("?", default_for(g, s)):
        return False
    return cur == NORMAL or str(g.id) in s["by_default"]


STEAM_CACHE = os.path.join(DATA, "steam_cache.json")


def steam_now(steam, games, fresh=False):
    """Steam's launch options and screen size for these games. Kept for a minute: the tab asks every few seconds and
    asking Steam about 60 games each time is slow. Every change Fratio makes refreshes it."""
    cache = load_json(STEAM_CACHE, {})
    ids = [g.id for g in games]
    if steam.fake:
        return steam.get(ids)
    if not fresh and time.time() - cache.get("time", 0) < 60 and all(str(i) in cache.get("apps", {}) for i in ids):
        return {i: cache["apps"][str(i)] for i in ids}
    now = steam.get(ids)
    if all(v.get("opts") is not None for v in now.values()):
        save_json(STEAM_CACHE, {"time": time.time(), "apps": {str(k): v for k, v in now.items()}})
    return now


def forget_steam_cache():
    try:
        os.remove(STEAM_CACHE)
    except OSError:
        pass


def status(games, steam, s):
    emit("master", "on" if s["master"] else "off")
    try:
        now = steam_now(steam, games)
    except Exception as e:  # Steam not reachable
        emit("error", "Steam isn't answering (%s). Is Steam running?" % e)
        now = {g.id: {"opts": None, "res": None} for g in games}
    shapes = list(games[0].shapes) if games else [NORMAL]
    curs = {g.id: current_shape(g, now.get(g.id, {"opts": None})) for g in games}
    emit("default", s["default"], sum(1 for c in curs.values() if c == s["default"]), len(games),
         sum(1 for g in games if waiting_for(g, s, curs[g.id]) and not g.ready(NORMAL)))
    send_outbox()   # reports that couldn't go yet, every 15 minutes at most
    comm = community().get("games", {})
    mine = my_reports()
    fixes = launch_fixes()
    tools = steam.tools() if fixes else {}
    for g in sorted(games, key=lambda g: g.name.lower()):
        cur = curs[g.id]
        run = running(g.inst)
        why = g.ready(cur)
        choice = s["choices"].get(str(g.id), cur if cur != "?" else NORMAL)
        note = g.e.get("note", "")
        if why:
            text = why
        elif run:
            text = ("Running now. It gets %s once it's closed." % default_for(g, s) if waiting_for(g, s, cur)
                    else "Running now. Close it to change its shape.")
        elif cur == "?":
            text = "Steam didn't say how it's set."
        elif cur == NORMAL:
            text = "Normal 16:9. " + note
        else:
            text = "Set to %s. %s" % (cur, note)
            if g.size_state(cur) == "untested":
                text += " (%s not tried on this game yet.)" % cur
            elif g.size_state(cur) == "try":
                text += " (Nothing known about %s here: if it can't, the screen stays 16:9.)" % cur
        if s["default"] != NORMAL and cur == NORMAL and follows(g, s) and not why and not run:
            if default_for(g, s) == NORMAL:
                text = ("Can't do %s yet, so it stays 16:9. " if g.size_state(s["default"]) == "no" else
                        "Every game leaves it at 16:9: not known to do %s. Pick it here to try. ") % s["default"] + note
        fix = launch_fix_state(g, fixes[g.id], tools) if g.id in fixes else None
        if fix == "needed" and not run:
            text = fixes[g.id]["note"]
        elif not s["master"] and not why:
            text = "Fratio is off: plays at normal 16:9. Picked shape: %s." % choice
        emit("game", g.id, g.name, 1, int(run), 0 if why else 1, cur, choice, text.strip(),
             g.e.get("credits", ""))
        if fix:
            emit("launchfix", g.id, fix)
        for sh in shapes:
            emit("size", g.id, sh, g.size_state(sh))
        for sh, c in comm.get(str(g.id), {}).items():
            line = community_line(c)
            if line:
                emit("community", g.id, sh, line)
        if g.id in mine:
            r = mine[g.id]
            emit("mine", g.id, r.get("shape", ""), "%s, %s (%s)" % (ANSWERS["picture"].get(r.get("picture"), "?"),
                 ANSWERS["ran"].get(r.get("ran"), "?").lower(), r.get("time", "")[:10]))
    # The last game played for 3 minutes or more in the past week, if it has no report since: the tab asks about it.
    byid = {g.id: g for g in games}
    recent = [(v["start"], k, v) for k, v in sessions().items()
              if k in byid and v["minutes"] >= 3 and time.time() - v["start"] < 7 * 86400]
    if recent:
        start, k, v = max(recent)
        r = mine.get(k)
        if not r or r.get("time", "") < time.strftime("%Y-%m-%dT%H:%M:%S", time.localtime(start)):
            cur = current_shape(byid[k], now.get(k, {"opts": None}))
            emit("ask", k, byid[k].name, cur if cur != "?" else NORMAL, round(v["minutes"]))


def apply_default(games, steam, s, press=False):
    """Give the games the every-game shape. press: it was just picked, so every game that can do it gets it, the ones
    picked by hand too (one that can't keeps what was picked for it). Otherwise only the games still waiting for it:
    installed since, or running then (the tab runs this when it opens, when a game ends and every few minutes).
    Returns (changed, names still running, names that didn't work)."""
    if not s["master"]:
        return 0, [], []
    if press:
        s["own"] = sorted(k for k in s["own"] if any(str(g.id) == k and default_for(g, s) != s["default"] for g in games))
        s["by_default"] = sorted(str(g.id) for g in games if follows(g, s))
        save_json(SETTINGS, s)   # first, so a stop halfway leaves the rest waiting
    todo = [g for g in games if follows(g, s) and not g.ready(NORMAL)]
    now = steam_now(steam, todo, fresh=True) if todo else {}
    changed, busy, failed = 0, [], []
    for g in todo:
        n = now.get(g.id, {"opts": None})
        cur, want = current_shape(g, n), default_for(g, s)
        if cur == "?":
            failed.append(g.name)
            continue
        if cur == want:
            continue
        if not waiting_for(g, s, cur):
            # Given a shape some other way (by hand, before the every-game shape): that's its own pick.
            s["own"] = sorted(set(s["own"]) | {str(g.id)})
            continue
        if running(g.inst):
            busy.append(g.name)
            continue
        try:
            set_shape(g, want, steam, n)
            s["choices"][str(g.id)] = want
            s["by_default"] = sorted(set(s["by_default"]) | {str(g.id)})
            changed += 1
        except Exception as e:   # one game's trouble (its files, a download) mustn't stop the others
            log("%s: every-game shape not set (%s)" % (g.name, e))
            failed.append(g.name)
    if changed or failed:
        forget_steam_cache()
    if changed or press:
        log("every game %s: %d changed%s%s" % (s["default"], changed, ", running: " + ", ".join(busy) if busy else "",
                                               ", not done: " + ", ".join(failed) if failed else ""))
    return changed, busy, failed


def every_text(games, steam, s, changed, busy, failed):
    """What pressing Every game did, from what Steam says now."""
    def some(names):
        return ", ".join(names) if len(names) < 4 else "%s and %d more" % (", ".join(names[:2]), len(names) - 2)
    d = s["default"]
    now = steam_now(steam, games)
    there = {g.id for g in games if current_shape(g, now.get(g.id, {"opts": None})) == d}
    at = len(there)
    text = "All %d of your games" % at if at == len(games) else "%d of your %d games" % (at, len(games))
    text += (" are " if changed or busy or failed else " were already ") + ("normal 16:9." if d == NORMAL else "set to %s." % d)
    cant = sum(1 for g in games if g.id not in there and (default_for(g, s) != d or g.ready(NORMAL)))
    if cant:
        text += " %d %sn't known to support it." % (cant, "is" if cant == 1 else "are")
    if busy:
        text += " %s will get it after closing." % some(busy)
    if failed:
        text += " It didn't work for %s: Fratio will try again." % some(failed)
    return text


# ---------------------------------------------------------------------------------------------- community reports
# Anyone can tell the community how a game looks and runs at a shape, from Fratio's tab: a few taps, and Fratio adds
# the facts it knows (nothing personal). Every report is kept on the Frame (data/reports/) and sent straight to the
# community board (community.json "report"), a public page anyone can read: no account, no browser. A report that
# can't go yet (the Frame offline, the board busy) waits in data/outbox/ and goes at the next try (status tries every
# 15 minutes at most). community.json's "games" is everyone's reports added up, shown on each game's card; "url" is
# where Fratio fetches a newer one (once a day, and soon after this Frame sends a report).
VERSION = "0.8.0"
REPORT_DIR = os.path.join(DATA, "reports")
OUTBOX = os.path.join(DATA, "outbox")   # reports not sent yet
ANSWERS = {
    "picture": {"right": "Looks right", "stayed": "Stayed 16:9", "bars": "Black bars", "stretched": "Stretched", "cut": "Cut off or zoomed in",
                "nostart": "Didn't start"},
    # frames per second: smooth 60 or more, ok 45 to 60, choppy 15 to 45, slideshow under 15. unplayable: the last button
    # before 0.7.0, which had no numbers (kept for the reports that have it)
    "ran": {"smooth": "Smooth", "ok": "OK", "choppy": "Choppy", "slideshow": "Slideshow (potato)", "unplayable": "Unplayable"},
    "hud": {"fine": "Fine", "edges": "Off at the far edges", "cut": "Cut off", "skip": "Didn't look"},
    "controls": {"yes": "Yes", "no": "No", "skip": "Didn't try"},
    "opened": {"first": "First time on this Frame", "before": "Opened before", "skip": "Didn't say"},
}
# What went wrong, any number of them (the tab's I_KEY, the board's ISSUES)
ISSUES = ("wrongsize", "ingame", "reverted", "menus", "restart", "froze")
NOTE_MAX = 240   # letters in the note
SESSIONS = os.path.join(DATA, "sessions.txt")   # written by the fratio program: appid, start, minutes, drawn size, look


def sessions():
    """Each game's last session on the Frame (the screen follower writes one line when a game ends)."""
    out = {}
    try:
        lines = open(SESSIONS, encoding="utf-8", errors="replace").read().splitlines()
    except OSError:
        return out
    for line in lines:
        f = line.split("\t")
        if len(f) >= 5 and f[0].isdigit():
            out[int(f[0])] = {"start": float(f[1] or 0), "minutes": float(f[2] or 0), "drew": f[3], "look": f[4]}
    return out


def drawn_shape(size):
    """The shape a drawn size (WxH) has, by the same words as the buttons; "" if it's none of them."""
    m = re.fullmatch(r"(\d+)x(\d+)", size or "")
    if not m or not int(m.group(2)):
        return ""
    r = int(m.group(1)) / int(m.group(2))
    near = min(((abs(r / w - 1), s) for s, w in (("16:9", 16 / 9), ("16:10", 1.6), ("21:9", 43 / 18), ("32:9", 32 / 9))))
    return near[1] if near[0] <= 0.08 else ""


def seen_playing(appid, shape):
    """What Fratio saw of this game, to back a report up: the game on screen right now (data/live.txt), else its
    newest session at that shape, else its newest session at any shape. {} if it never saw it played."""
    found = []
    try:
        live = dict(l.split("=", 1) for l in open(os.path.join(DATA, "live.txt"), encoding="utf-8", errors="replace")
                    .read().splitlines() if "=" in l)
        mins = (time.time() - float(live.get("since") or 0)) / 60
        if int(live.get("app") or 0) == appid and 1 <= mins < 1440 and drawn_size(live.get("draws")):
            look = {"2": "shaped", "3": "16:9 inside"}.get(live.get("look"), "normal")
            found.append({"minutes": mins, "drew": live["draws"], "look": look})
    except (OSError, ValueError):
        pass
    try:
        for line in reversed(open(SESSIONS, encoding="utf-8", errors="replace").read().splitlines()):
            f = line.split("\t")
            if len(f) >= 5 and f[0] == str(appid):
                found.append({"minutes": float(f[2] or 0), "drew": f[3], "look": f[4]})
    except (OSError, ValueError):
        pass
    return next((s for s in found if drawn_shape(s["drew"]) == shape), found[0] if found else {})


def drawn_size(s):
    return bool(re.fullmatch(r"[1-9]\d*x[1-9]\d*", s or ""))


def this_frame():
    """(headset, system) if this is a Steam Frame, else None: SteamVR's own name for the headset (the fratio program
    writes it to data/headset.txt as it starts) and SteamOS's VR edition. Reports only go from a Frame: a phone, a PC
    or another headset has its own screen, so what it says about a game wouldn't hold here."""
    if env("FAKE_STEAM"):
        return tuple(env("FAKE_HEADSET", "Steam Frame|steamos vr 0.0").split("|"))
    try:
        headset = open(os.path.join(DATA, "headset.txt"), encoding="utf-8").read().strip()
        rel = dict(l.rstrip("\n").replace('"', "").split("=", 1) for l in open("/etc/os-release", encoding="utf-8") if "=" in l)
    except (OSError, ValueError):
        return None
    if headset != "Steam Frame" or rel.get("ID") != "steamos" or rel.get("VARIANT_ID") != "vr":
        return None
    return headset, "steamos vr " + (re.sub(r"[^0-9.]", "", rel.get("VERSION_ID", ""))[:12] or "0")


def my_reports():
    """{appid: newest report this Frame made}"""
    out = {}
    try:
        names = sorted(os.listdir(REPORT_DIR))
    except OSError:
        return out
    for n in names:
        r = load_json(os.path.join(REPORT_DIR, n), None)
        if r:
            out[int(r["appid"])] = r
    return out


def community():
    """community.json, refreshed from its url once a day when the Frame is online (a failed fetch is fine)."""
    here = env("COMMUNITY", os.path.join(HERE, "community.json"))
    cache = os.path.join(DATA, "community.json")
    c = load_json(here, {})
    url = c.get("url")
    if url and (not env("FAKE_STEAM") or local_url(url)):
        try:
            age = time.time() - os.path.getmtime(cache)
        except OSError:
            age = 1e9
        if age > 86400:
            try:
                import urllib.request
                req = urllib.request.Request(url, headers={"User-Agent": "Fratio/" + VERSION})
                with urllib.request.urlopen(req, timeout=8) as r:
                    newer = json.loads(r.read(4 << 20).decode("utf-8"))
                if isinstance(newer.get("games"), dict):
                    save_json(cache, newer)
            except Exception as e:
                log("community list not fetched (%s)" % e)
                save_json(cache, load_json(cache, {}))   # try again tomorrow, not every few seconds
        got = load_json(cache, {})
        if isinstance(got.get("games"), dict) and got.get("built", "") >= c.get("built", ""):
            c = dict(c, games=got["games"], built=got.get("built", ""))
    return c


def local_url(url):
    return url.startswith(("http://127.0.0.1:", "http://localhost:"))   # a test's pretend board


def install_id():
    """A random id for this Frame's Fratio, made once and sent with each report, so each Frame counts once per game and
    shape on the board. It isn't linked to anything (not the Frame, Steam or the person); the board keeps only a hash."""
    path = os.path.join(DATA, "install-id")
    try:
        v = open(path, encoding="ascii").read().strip()
        if re.fullmatch(r"[0-9a-f]{32}", v):
            return v
    except OSError:
        pass
    import secrets
    v = secrets.token_hex(16)
    os.makedirs(DATA, exist_ok=True)
    with open(path, "w", encoding="ascii") as f:
        f.write(v + "\n")
    return v


def send_outbox(now=False):
    """Send the reports waiting in data/outbox/ to the community board, oldest first; every 15 minutes at most unless
    now. Returns (sent, still waiting). A report the board refuses for good is put aside in outbox/refused/."""
    try:
        names = sorted(n for n in os.listdir(OUTBOX) if n.endswith(".json"))
    except OSError:
        return 0, 0
    if not names:
        return 0, 0
    stamp = os.path.join(OUTBOX, ".tried")
    try:
        if not now and time.time() - os.path.getmtime(stamp) < 900:
            return 0, len(names)
    except OSError:
        pass
    dest = community().get("report", {})
    url = dest.get("url", "") if dest.get("kind") == "board" else ""
    if not (url.startswith("https://") or local_url(url)):
        return 0, len(names)   # no board yet: the reports wait
    open(stamp, "w").close()
    import urllib.error
    import urllib.request
    sent = 0
    for n in names:
        path = os.path.join(OUTBOX, n)
        req = urllib.request.Request(url, data=open(path, "rb").read(), method="POST",
                                     headers={"Content-Type": "application/json", "User-Agent": "Fratio/" + VERSION})
        try:
            with urllib.request.urlopen(req, timeout=8) as r:
                r.read(4096)
        except urllib.error.HTTPError as e:
            if e.code in (400, 413, 415):   # the board won't take this one (e.g. a field it doesn't know): put aside
                why = e.read(300).decode("utf-8", "replace")
                os.makedirs(os.path.join(OUTBOX, "refused"), exist_ok=True)
                os.replace(path, os.path.join(OUTBOX, "refused", n))
                log("report %s refused by the community board (%s %s)" % (n, e.code, why))
                continue
            log("reports not sent yet: the community board said %s" % e.code)
            break
        except Exception as e:   # offline, or the board didn't answer
            log("reports not sent yet (%s)" % e)
            break
        os.remove(path)
        sent += 1
        kept = load_json(os.path.join(REPORT_DIR, n), None)
        if kept is not None:
            kept["sent"] = time.strftime("%Y-%m-%dT%H:%M:%S")
            save_json(os.path.join(REPORT_DIR, n), kept)
    if sent:
        log("%d report%s sent to the community board" % (sent, "" if sent == 1 else "s"))
        try:   # fetch everyone's sums again soon, so the card shows this report
            os.utime(os.path.join(DATA, "community.json"), (0, 0))
        except OSError:
            pass
    return sent, len(names) - sent


def community_line(c):
    """One plain line from everyone's reports for a game at one shape."""
    n = c.get("reports", 0)
    if not n:
        return ""
    pic, ran = c.get("picture", {}), c.get("ran", {})
    right = pic.get("right", 0)
    best = max(ran.items(), key=lambda kv: kv[1])[0] if ran else ""
    words = {"smooth": "mostly smooth", "ok": "mostly OK", "choppy": "often choppy", "slideshow": "often a slideshow",
             "unplayable": "often unplayable"}
    text = "%d of %d say it looks right" % (right, n) if n > 1 else ("1 report: %s" % ANSWERS["picture"].get(
        max(pic.items(), key=lambda kv: kv[1])[0], "?").lower() if pic else "1 report")
    if best:
        text += ", " + words.get(best, best)
    return text


def proton_of(appid):
    """The Proton the game last ran with, from Fratio's launch wrapper's log (empty for a native Linux game)."""
    try:
        cmd = next(l for l in open("/tmp/fratio-run-%d.log" % appid, encoding="utf-8", errors="replace")
                   if l.startswith("command:"))
    except (OSError, StopIteration):
        return ""
    m = re.search(r"/common/(Proton[^/]*)/proton", cmd)
    return m.group(1) if m else "native"


def report(g, shape, answers, s, steam, issues=(), note=""):
    """Keep a report on the Frame and send it (see community.json). Returns the message for the person."""
    for k, v in answers.items():
        if v not in ANSWERS[k]:
            raise RuntimeError("Unknown answer %s for %s." % (v, k))
    for i in issues:
        if i not in ISSUES:
            raise RuntimeError("Unknown answer %s for what went wrong." % i)
    answers = dict(answers, issues=" ".join(i for i in ISSUES if i in issues))
    note = " ".join(note.split())[:NOTE_MAX].strip()
    if note:   # only sent when there is one
        answers["note"] = note
    frame = this_frame()
    if not frame or frame[0] != "Steam Frame":
        raise RuntimeError("Reports only go from a Steam Frame, and Fratio can't see one here. If this is a Frame, "
                           "press Restart at the top, then try again.")
    sess = seen_playing(g.id, shape)
    sup = {int(v["appid"]): v for v in load_json(os.path.join(HERE, "support.json"), {}).get("games", [])}.get(g.id, {})
    facts = {
        "fratio": VERSION, "game": g.name, "appid": g.id, "shape": shape, "size": g.shapes.get(shape) or "1280x720",
        "drew": sess.get("drew", ""), "screen": sess.get("look", ""), "minutes": round(sess.get("minutes", 0)),
        "engine": ENGINE_NAMES.get(g.engine, ""), "method": g.method,
        "proton": re.sub(r"[^A-Za-z0-9 .()+_-]", "", proton_of(g.id))[:48],   # the board takes these letters only
        "frame_list": sup.get("frame", ""), "fix": (g.e.get("fix") or g.e.get("mod") or {}).get("name", ""),
        "headset": frame[0], "os": frame[1],
    }
    rep = dict(facts, **answers)
    rep["time"] = time.strftime("%Y-%m-%dT%H:%M:%S")
    t = time.time()
    for ms in range(int(t * 1000) % 1000, 1000):   # two reports in one second get their own files
        name = "%s-%03d-%d.json" % (time.strftime("%Y%m%d-%H%M%S", time.localtime(t)), ms, g.id)
        if not os.path.exists(os.path.join(REPORT_DIR, name)):
            break
    save_json(os.path.join(REPORT_DIR, name), rep)
    log("report kept: %s at %s: %s" % (g.name, shape, ", ".join("%s %s" % kv for kv in answers.items() if kv[1] and kv[0] != "note")))
    save_json(os.path.join(OUTBOX, name), dict(facts, who=install_id(), **answers))   # what goes to the board
    sent, waiting = send_outbox(now=True)
    if answers["picture"] != "nostart" and not sess.get("drew"):   # the board doesn't count what nobody saw played
        return ("Thanks! Fratio hasn't seen you play %s yet, so the board won't count this one. Play it for a minute, "
                "then report it again." % g.name)
    drew = drawn_shape(sess.get("drew"))
    if answers["picture"] == "right" and drew != shape and not (shape == "16:9" and drew in ("", "16:10")):
        return ("Thanks! Fratio saw %s draw %s, not %s, so the board won't count this one. Play it at %s, then report "
                "it again." % (g.name, sess["drew"], shape, shape))
    if sent and not waiting:
        page = community().get("report", {}).get("page", "")
        where = " (%s)" % re.sub(r"^https?://|/$", "", page) if page else ""
        return "Thanks! Your report for %s is on the community board%s." % (g.name, where)
    return ("Thanks! Your report for %s is saved on this Frame. Fratio sends it to the community board as soon as "
            "it can." % g.name)


def main(argv):
    os.makedirs(DATA, exist_ok=True)
    if len(argv) >= 4 and argv[1] == "launch" and argv[2].isdigit():
        at_start(int(argv[2]), argv[3])
        return 0
    old_log = os.path.join(DATA, "wideapp.log")   # its name while this was Wide Mode
    if os.path.isfile(old_log) and not os.path.exists(LOG):
        os.replace(old_log, LOG)
    lockf = open(os.path.join(DATA, ".lock"), "w")
    if fcntl:
        fcntl.flock(lockf, fcntl.LOCK_EX)
    games, shapes = load_games()
    steam = Steam()
    s = settings()
    # Leave out games Steam says are VR only (a plain game's only screen is the headset), and use Steam's name for a
    # game whose files don't name it.
    try:
        info = steam.app_info([g.id for g in games])
    except Exception:
        info = {}
    games = [g for g in games if not (g.method == "plain" and info.get(g.id, {}).get("vr_only"))]
    for g in games:
        nm = info.get(g.id, {}).get("name")
        if nm and (g.name.startswith("appid_") or g.name == str(g.id)):
            g.name = nm
    cmd = argv[1] if len(argv) > 1 else "status"
    try:
        if cmd == "set" and len(argv) >= 4:
            g = next((g for g in games if g.id == int(argv[2])), None)
            if not g:
                raise RuntimeError("Fratio doesn't know game %s (is it installed here?)." % argv[2])
            if argv[3] not in shapes:
                raise RuntimeError("Unknown shape %s." % argv[3])
            if not s["master"]:
                raise RuntimeError("Fratio is off. Turn it on at the top first.")
            log("asked: %s -> %s" % (g.name, argv[3]))
            emit("msg", set_shape(g, argv[3], steam))
            forget_steam_cache()
            s["choices"][str(g.id)] = argv[3]
            s["by_default"] = [x for x in s["by_default"] if x != str(g.id)]
            own = set(s["own"])
            if argv[3] == default_for(g, s):
                own.discard(str(g.id))   # the same as the every-game shape: it follows that again
                s["by_default"] = sorted(set(s["by_default"]) | {str(g.id)})
            else:
                own.add(str(g.id))
            s["own"] = sorted(own)
            save_json(SETTINGS, s)
        elif cmd == "launchfix" and len(argv) >= 4 and argv[3] in ("on", "off"):
            g = next((g for g in games if g.id == int(argv[2])), None)
            if not g:
                raise RuntimeError("Fratio doesn't know game %s (is it installed here?)." % argv[2])
            log("asked: %s, launch fix %s" % (g.name, argv[3]))
            emit("msg", fix_launch(g, argv[3] == "on", steam))
        elif cmd == "default" and len(argv) >= 3:
            if argv[2] not in shapes:
                raise RuntimeError("Unknown shape %s." % argv[2])
            if not s["master"]:
                raise RuntimeError("Fratio is off. Turn it on at the top first.")
            log("asked: every game -> %s" % argv[2])
            s["default"] = argv[2]
            save_json(SETTINGS, s)
            did = apply_default(games, steam, s, press=True)
            save_json(SETTINGS, s)
            emit("msg", every_text(games, steam, s, *did))
        elif cmd == "sync":
            # Quiet: the games still waiting get the every-game shape. Prints nothing unless something changed.
            changed = apply_default(games, steam, s)[0]
            if not changed:
                return 0
            save_json(SETTINGS, s)
            emit("msg", "%d more game%s got the Every game shape, %s." % (changed, "" if changed == 1 else "s", s["default"]))
        elif cmd == "master" and len(argv) >= 3 and argv[2] in ("on", "off"):
            on = argv[2] == "on"
            log("asked: Fratio %s" % argv[2])
            now = steam_now(steam, games, fresh=True)
            done, skipped = 0, []
            for g in games:
                if now[g.id].get("opts") is None:
                    skipped.append(g.name)
                    continue
                cur = current_shape(g, now[g.id])
                if not on:
                    if cur != NORMAL:
                        s["choices"][str(g.id)] = cur
                    want = NORMAL
                else:
                    want = default_for(g, s) if follows(g, s) else s["choices"].get(str(g.id), cur)
                if want == cur or (on and g.ready(cur)):
                    continue
                try:
                    set_shape(g, want, steam, now[g.id])
                    done += 1
                except Exception as e:   # one game's trouble mustn't stop the others
                    log("%s: skipped (%s)" % (g.name, e))
                    skipped.append(g.name)
            forget_steam_cache()
            s["master"] = on
            if on:
                s["by_default"] = sorted(set(s["by_default"]) | {str(g.id) for g in games if follows(g, s)})
            save_json(SETTINGS, s)
            text = ("Fratio is on: your picked shapes are back." if on
                    else "Fratio is off: every game plays normal 16:9 again.")
            if skipped:
                text += " Not changed (close them and try again): %s." % ", ".join(skipped)
            emit("msg", text)
        elif cmd == "send":
            sent, waiting = send_outbox(now=True)
            emit("msg", "%d report%s sent, %d waiting." % (sent, "" if sent == 1 else "s", waiting))
        elif cmd == "report" and len(argv) >= 8:
            # report <appid> <shape> <picture> <ran> <hud> <controls> [opened] [issue,issue or none] [note]
            g = next((g for g in games if g.id == int(argv[2])), None)
            if not g:
                raise RuntimeError("Fratio doesn't know game %s." % argv[2])
            if argv[3] not in shapes:
                raise RuntimeError("Unknown shape %s." % argv[3])
            more = argv[8:11] + ["skip", "none", ""][len(argv[8:11]):]
            answers = dict(zip(("picture", "ran", "hud", "controls", "opened"), argv[4:8] + more[:1]))
            issues = [] if more[1] == "none" else more[1].split(",")
            emit("msg", report(g, argv[3], answers, s, steam, issues, more[2]))
        elif cmd == "log":
            n = int(argv[2]) if len(argv) > 2 else 40
            try:
                lines = open(LOG, encoding="utf-8", errors="replace").read().splitlines()[-n:]
            except OSError:
                lines = ["(nothing logged yet)"]
            for line in lines:
                emit("log", line)
            print("\n".join(out_lines))
            return 0
        elif cmd != "status":
            print(__doc__)
            return 1
    except RuntimeError as e:
        log("not done: %s" % e)
        emit("error", str(e))
    except Exception as e:  # anything unexpected: say it plainly and keep the details in the log
        log("FAILED: %r" % e)
        emit("error", "Something went wrong (%s). Details are in the log." % e)
    global _cmdlines
    _cmdlines = None   # what runs may have changed
    status(games, steam, settings())
    print("\n".join(out_lines))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
