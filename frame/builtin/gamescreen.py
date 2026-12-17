"""The screen size a game keeps in its own settings, for games that draw wide screens by themselves (no mod).

    python3 gamescreen.py show    <appid> <gamedir> <pfx>
    python3 gamescreen.py save    <appid> <gamedir> <pfx> <statefile>    write down the current values (once)
    python3 gamescreen.py set     <appid> <gamedir> <pfx> <W> <H>        change the values that are already there
    python3 gamescreen.py restore <appid> <gamedir> <pfx> <statefile>    put the written-down values back

Only values that already exist are changed: a game that never saved a screen size picks the screen it's given, and
Steam's per-game resolution makes that WxH. On restore, a value the game saved only while Wide Mode was on is
removed, so the game goes back to picking the normal screen.

Kinds of setting:
  ini       key=value lines (Unreal Engine 3: XEngine.ini ResX / ResY)
  cfg       a console line "name WxH..." (Risk of Rain 2's config.cfg: resolution 2560x720x60)
  unityreg  Unity's Screenmanager Resolution Width / Height in a Proton prefix's user.reg
"""
import json, os, re, sys

GAMES = {
    '8870': [('ini', '{pfx}/drive_c/users/steamuser/Documents/My Games/BioShock Infinite/XGame/Config/XEngine.ini',
              'ResX', 'ResY'),
             # The options menu's own copy, which wins over XEngine.ini when the game starts.
             ('ini', '{pfx}/drive_c/users/steamuser/Documents/My Games/BioShock Infinite/XGame/Config/XUserOptions.ini',
              'ResolutionX', 'ResolutionY')],
    '632360': [('cfg', '{game}/Risk of Rain 2_Data/Config/config.cfg', 'resolution'),
               ('unityreg', '{pfx}/user.reg', 'Software\\Hopoo Games, LLC\\Risk of Rain 2')],
}
UNITY_W, UNITY_H = 'Screenmanager Resolution Width', 'Screenmanager Resolution Height'


def rd(p):
    with open(p, encoding='utf-8', errors='surrogateescape', newline='') as f:
        return f.read()


def wr(p, s):
    with open(p, 'w', encoding='utf-8', errors='surrogateescape', newline='') as f:
        f.write(s)


def reg_section(s, key):
    head = '[' + key.replace('\\', '\\\\') + ']'
    a = s.find(head)
    if a < 0:
        return None
    b = s.find('\n[', a + 1)
    return a, (len(s) if b < 0 else b)


def get(e, path):
    """(W, H) as found, or None."""
    if not os.path.isfile(path):
        return None
    s = rd(path)
    if e[0] == 'ini':
        w = re.search(r'(?m)^%s=(\d+)' % e[2], s); h = re.search(r'(?m)^%s=(\d+)' % e[3], s)
        return (int(w.group(1)), int(h.group(1))) if w and h else None
    if e[0] == 'cfg':
        m = re.search(r'(?m)^%s (\d+)x(\d+)' % e[2], s)
        return (int(m.group(1)), int(m.group(2))) if m else None
    sec = reg_section(s, e[2])
    if not sec:
        return None
    body = s[sec[0]:sec[1]]
    w = re.search(r'"%s_h\d+"=dword:([0-9a-f]{8})' % UNITY_W, body)
    h = re.search(r'"%s_h\d+"=dword:([0-9a-f]{8})' % UNITY_H, body)
    return (int(w.group(1), 16), int(h.group(1), 16)) if w and h else None


def put(e, path, wh):
    """Set (W, H) where the values exist; wh None removes them (cfg line, Unity values). Returns what it did."""
    if not os.path.isfile(path):
        return 'no file'
    s = rd(path)
    if e[0] == 'ini':
        if wh is None:
            return 'kept (no earlier value)'
        s2 = re.sub(r'(?m)^(%s=)\d+' % e[2], r'\g<1>%d' % wh[0], s)
        s2 = re.sub(r'(?m)^(%s=)\d+' % e[3], r'\g<1>%d' % wh[1], s2)
    elif e[0] == 'cfg':
        if wh is None:
            s2 = re.sub(r'(?m)^%s \d+x\d+.*\r?\n?' % e[2], '', s)
        else:
            s2 = re.sub(r'(?m)^(%s )\d+x\d+' % e[2], r'\g<1>%dx%d' % wh, s)
    else:
        sec = reg_section(s, e[2])
        if not sec:
            return 'no registry key'
        body = s[sec[0]:sec[1]]
        for k, v in ((UNITY_W, None if wh is None else wh[0]), (UNITY_H, None if wh is None else wh[1])):
            if v is None:
                body = re.sub(r'"%s_h\d+"=dword:[0-9a-f]{8}\r?\n' % k, '', body)
            else:
                body = re.sub(r'("%s_h\d+"=dword:)[0-9a-f]{8}' % k, r'\g<1>%08x' % v, body)
        s2 = s[:sec[0]] + body + s[sec[1]:]
    if s2 == s:
        return 'nothing to change'
    wr(path, s2)
    return 'removed' if wh is None else 'set %dx%d' % wh


def main():
    cmd, app, game, pfx = sys.argv[1:5]
    entries = GAMES.get(app, [])
    paths = [e[1].format(game=game, pfx=pfx) for e in entries]
    if cmd == 'show':
        for e, p in zip(entries, paths):
            v = get(e, p)
            print('%s: %s' % (p, '%dx%d' % v if v else ('no screen size saved' if os.path.isfile(p) else 'no file yet')))
        if not entries:
            print('no saved-settings rules for this game (it uses the screen it is given)')
    elif cmd == 'save':
        st = sys.argv[5]
        if os.path.isfile(st):
            print('already written down earlier, kept')
            return
        rec = {p: get(e, p) for e, p in zip(entries, paths)}
        json.dump(rec, open(st, 'w'))
        for p, v in rec.items():
            print('before: %s = %s' % (p, '%dx%d' % tuple(v) if v else 'none'))
    elif cmd == 'set':
        wh = (int(sys.argv[5]), int(sys.argv[6]))
        for e, p in zip(entries, paths):
            print('%s: %s' % (p, put(e, p, wh) if get(e, p) else 'no saved size (the game picks the screen it is given)'))
    elif cmd == 'restore':
        st = sys.argv[5]
        rec = json.load(open(st)) if os.path.isfile(st) else {}
        for e, p in zip(entries, paths):
            v = rec.get(p)
            print('%s: %s' % (p, put(e, p, tuple(v) if v else None)))


if __name__ == '__main__':
    main()
