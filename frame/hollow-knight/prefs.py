"""Read or set Hollow Knight's Unity screen settings (resolution, fullscreen mode) on the Frame.

    python3 prefs.py show <native|proton> <prefix-or-config-dir>
    python3 prefs.py set  <native|proton> <prefix-or-config-dir> <W> <H>

native: ~/.config/unity3d/Team Cherry/Hollow Knight/prefs (XML)
proton: <compatdata>/367520/pfx/user.reg, key [Software\\Team Cherry\\Hollow Knight]
Only keys that are already there are changed (a game that never ran picks the screen's own size, which the Steam
resolution override already makes WxH). Fullscreen mode 1 = borderless full screen.
"""
import re, sys

KEYS = ('Screenmanager Resolution Width', 'Screenmanager Resolution Height', 'Screenmanager Fullscreen mode',
        'Screenmanager Is Fullscreen mode')


def native(path, want):
    try:
        s = open(path, encoding='utf-8').read()
    except FileNotFoundError:
        print('no prefs file yet:', path)
        return
    out = []
    for k in KEYS:
        m = re.search(r'<pref name="%s" type="int">(-?\d+)</pref>' % re.escape(k), s)
        if m:
            out.append('%s = %s' % (k, m.group(1)))
            if want and k in want:
                s = s[:m.start(1)] + str(want[k]) + s[m.end(1):]
    print('\n'.join(out) or 'no screen keys in prefs')
    if want:
        open(path, 'w', encoding='utf-8').write(s)
        print('set', want)


def proton(path, want):
    s = open(path, encoding='utf-8', errors='surrogateescape').read()
    sec = s.find('[Software\\\\Team Cherry\\\\Hollow Knight]')
    if sec < 0:
        print('no Hollow Knight key in', path)
        return
    end = s.find('\n[', sec + 1)
    end = len(s) if end < 0 else end
    body = s[sec:end]
    out = []
    for k in KEYS:
        m = re.search(r'"%s_h\d+"=dword:([0-9a-f]{8})' % re.escape(k), body)
        if m:
            out.append('%s = %d' % (k, int(m.group(1), 16)))
            if want and k in want:
                body = body[:m.start(1)] + '%08x' % want[k] + body[m.end(1):]
    print('\n'.join(out) or 'no screen keys in registry')
    if want:
        open(path, 'w', encoding='utf-8', errors='surrogateescape').write(s[:sec] + body + s[end:])
        print('set', want)


if __name__ == '__main__':
    cmd, kind, path = sys.argv[1:4]
    want = None
    if cmd == 'set':
        w, h = int(sys.argv[4]), int(sys.argv[5])
        want = {KEYS[0]: w, KEYS[1]: h, KEYS[2]: 1, KEYS[3]: 1}
    (native if kind == 'native' else proton)(path, want)
