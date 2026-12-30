#!/bin/sh
# Tests Fratio's controller support on a real Linux kernel with pretend controllers (made with uinput): a gamepad, one
# laid out like Xbox and 8BitDo pads over Bluetooth (right stick on Z and RZ), and a PlayStation-style touchpad. Fratio must find them and turn what they do into the tab's actions.
# Run it on the Frame (or any Linux with /dev/uinput open to you) while no game runs; nobody needs the headset:
#   sh tests/pad_test.sh            (from the app folder, after build.sh)
APPDIR=$(cd "$(dirname "$0")/.." && pwd)
if pgrep -f '[S]teamLaunch AppId=' >/dev/null 2>&1; then
  echo "A game is running: not now (the pretend controllers would reach it)."
  exit 2
fi
[ -w /dev/uinput ] || { echo "Can't make pretend controllers here (/dev/uinput isn't open to this user)."; exit 2; }
T=$(mktemp -d /tmp/fratio-pads.XXXXXX)
trap 'rm -rf "$T"' EXIT
fails=0
ok() { echo "ok    $1"; }
bad() { echo "FAIL  $1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }

"$APPDIR/fratio" --pads 9 > "$T/out.txt" 2>&1 &
FP=$!
python3 -I - <<'EOF'
import fcntl, os, struct, time
UI_SET_EVBIT, UI_SET_KEYBIT, UI_SET_ABSBIT, UI_SET_PROPBIT = 0x40045564, 0x40045565, 0x40045567, 0x4004556E
UI_DEV_CREATE, UI_DEV_DESTROY = 0x5501, 0x5502
EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ, ABS_GAS, ABS_BRAKE, ABS_HAT0X, ABS_HAT0Y = 0, 1, 2, 3, 4, 5, 9, 10, 0x10, 0x11
ABS_MT_SLOT, ABS_MT_POSITION_X, ABS_MT_POSITION_Y, ABS_MT_TRACKING_ID = 0x2F, 0x35, 0x36, 0x39
BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_SELECT, BTN_START = 0x130, 0x131, 0x133, 0x134, 0x136, 0x137, 0x13A, 0x13B
BTN_LEFT, BTN_TOOL_FINGER, BTN_TOUCH, BTN_TOOL_DOUBLETAP = 0x110, 0x145, 0x14A, 0x14D
EVENT = struct.Struct("llHHi")

def make(name, keys, axes, props=()):
    fd = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
    for ev in (EV_KEY, EV_ABS):
        fcntl.ioctl(fd, UI_SET_EVBIT, ev)
    for k in keys:
        fcntl.ioctl(fd, UI_SET_KEYBIT, k)
    for p in props:
        fcntl.ioctl(fd, UI_SET_PROPBIT, p)
    amax, amin = [0] * 64, [0] * 64
    for code, (lo, hi) in axes.items():
        fcntl.ioctl(fd, UI_SET_ABSBIT, code)
        amin[code], amax[code] = lo, hi
    os.write(fd, struct.pack("<80s4Hi256i", name.encode(), 0x03, 0x1209, 0xF7A0, 1, 0, *amax, *amin, *([0] * 128)))
    fcntl.ioctl(fd, UI_DEV_CREATE)
    return fd

def emit(fd, events):
    os.write(fd, b"".join(EVENT.pack(0, 0, t, c, v) for t, c, v in events + [(EV_SYN, 0, 0)]))
    time.sleep(0.12)

S = (-32768, 32767)
pad = make("Fratio Test Pad", (BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_SELECT, BTN_START),
           {ABS_X: S, ABS_Y: S, ABS_RX: S, ABS_RY: S, ABS_HAT0X: (-1, 1), ABS_HAT0Y: (-1, 1)})
blue = make("Fratio Test Bluetooth Pad", (BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_SELECT, BTN_START),
            {ABS_X: S, ABS_Y: S, ABS_Z: S, ABS_RZ: S, ABS_GAS: (0, 1023), ABS_BRAKE: (0, 1023), ABS_HAT0X: (-1, 1), ABS_HAT0Y: (-1, 1)})
touch = make("Fratio Test Pad Touchpad", (BTN_LEFT, BTN_TOOL_FINGER, BTN_TOUCH, BTN_TOOL_DOUBLETAP),
             {ABS_X: (0, 1919), ABS_Y: (0, 1079), ABS_MT_SLOT: (0, 1), ABS_MT_TRACKING_ID: (0, 65535),
              ABS_MT_POSITION_X: (0, 1919), ABS_MT_POSITION_Y: (0, 1079)}, props=(0, 2))
time.sleep(3.0)   # Fratio looks for new controllers every 2 s
emit(pad, [(EV_ABS, ABS_HAT0Y, 1)]); emit(pad, [(EV_ABS, ABS_HAT0Y, 0)])            # down
emit(pad, [(EV_KEY, BTN_SOUTH, 1)]); emit(pad, [(EV_KEY, BTN_SOUTH, 0)])            # press
emit(pad, [(EV_KEY, BTN_EAST, 1)]); emit(pad, [(EV_KEY, BTN_EAST, 0)])              # back
emit(pad, [(EV_KEY, BTN_TR, 1)]); emit(pad, [(EV_KEY, BTN_TR, 0)])                  # page down
emit(pad, [(EV_ABS, ABS_Y, -30000)]); emit(pad, [(EV_ABS, ABS_Y, 0)])               # up
emit(pad, [(EV_ABS, ABS_RY, 32767)]); time.sleep(0.3); emit(pad, [(EV_ABS, ABS_RY, 0)])   # scroll down
emit(blue, [(EV_ABS, ABS_RZ, -32768)]); time.sleep(0.3); emit(blue, [(EV_ABS, ABS_RZ, 0)])   # its right stick: scroll up
f = lambda s, i, x, y: [(EV_ABS, ABS_MT_SLOT, s), (EV_ABS, ABS_MT_TRACKING_ID, i), (EV_ABS, ABS_MT_POSITION_X, x), (EV_ABS, ABS_MT_POSITION_Y, y)]
emit(touch, f(0, 7, 900, 500) + [(EV_KEY, BTN_TOUCH, 1), (EV_KEY, BTN_TOOL_FINGER, 1)])
emit(touch, [(EV_ABS, ABS_MT_POSITION_X, 1000)])                                    # cursor right
emit(touch, [(EV_KEY, BTN_LEFT, 1)]); emit(touch, [(EV_KEY, BTN_LEFT, 0)])          # click
emit(touch, f(1, 8, 1300, 500) + [(EV_KEY, BTN_TOOL_FINGER, 0), (EV_KEY, BTN_TOOL_DOUBLETAP, 1)])
emit(touch, [(EV_ABS, ABS_MT_SLOT, 0), (EV_ABS, ABS_MT_POSITION_Y, 300), (EV_ABS, ABS_MT_SLOT, 1), (EV_ABS, ABS_MT_POSITION_Y, 300)])  # two fingers up
emit(touch, [(EV_ABS, ABS_MT_SLOT, 0), (EV_ABS, ABS_MT_TRACKING_ID, -1), (EV_ABS, ABS_MT_SLOT, 1), (EV_ABS, ABS_MT_TRACKING_ID, -1),
             (EV_KEY, BTN_TOUCH, 0), (EV_KEY, BTN_TOOL_DOUBLETAP, 0)])
time.sleep(0.5)
for fd in (pad, blue, touch):
    fcntl.ioctl(fd, UI_DEV_DESTROY)
    os.close(fd)
EOF
wait $FP
echo "--- what Fratio saw"
cat "$T/out.txt"
echo "---"
O="$T/out.txt"
check "found the pretend gamepad" "grep -q '^controller: gamepad Fratio Test Pad (' $O"
check "found the pretend Bluetooth gamepad" "grep -q '^controller: gamepad Fratio Test Bluetooth Pad (' $O"
check "its right stick: scrolls up" "grep -qE '^scroll 0 -[1-9]' $O"
check "found the pretend touchpad" "grep -q '^controller: touchpad Fratio Test Pad Touchpad (' $O"
check "d-pad down, A, B, right bumper, stick up, in that order" \
  "[ \"\$(grep -E '^(down|press|back|page down|up)\$' $O | tr '\n' ,)\" = 'down,press,back,page down,up,' ]"
check "right stick: scrolls down" "grep -E '^scroll 0 [0-9]+' $O | grep -qv '^scroll 0 0\$'"
check "one finger: the cursor moves right" "grep -qE '^cursor 1[0-9][0-9] 0\$' $O"
check "pad pressed in: click down, then up" "grep -q '^click down\$' $O && grep -q '^click up\$' $O"
check "two fingers up: scrolls (the list follows them)" "grep -qE '^scroll 0 [3-9][0-9][0-9]\$' $O"
check "the pretend controllers went away cleanly" "grep -q '^controller gone: Fratio Test Pad\$' $O"
grep -E '^controller: ' "$O" | grep -v 'Fratio Test ' | sed 's/^/also connected (fine): /'
echo
[ $fails -eq 0 ] && echo "ALL PASSED" || echo "$fails FAILED"
exit $fails
