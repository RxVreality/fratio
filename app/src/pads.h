// Gamepads and touchpads for Fratio's tab, read straight from Linux (no SDL, no Steam Input), and only while the tab
// is open in the dashboard. Steam keeps reading the same controllers as always: nothing here grabs a device.
//
//   PlayStation (DualSense, DualShock 4), Xbox and other gamepads: their evdev node (/dev/input/eventN).
//   PlayStation touchpads: their own evdev node, "... Wireless Controller Touchpad".
//   The 2026 Steam Controller: its hidraw node. On the Frame it gets only hid-generic, so its buttons, sticks and pads
//   have no input device; the report layout is SDL 3.4's (SDL_hidapi_steam_triton.c, TritonMTUNoQuat_t), the same one
//   the Recalbox kit's frame_touch.py reads on this Frame.
//   8BitDo's SF30 / SN30 Pro, Pro 2 and Pro 3: their hidraw node as well as evdev. Steam (SDL) switches them to a report
//   of their own (0x04) that Linux's driver ignores, so their evdev node goes silent. Until then evdev has them.
//   Steam's own virtual gamepads (28de:11ff) are skipped: they repeat a real controller that is read already.
//
// What the tab gets is a short list of actions: a direction (d-pad, left stick), press (A / Cross), back (B / Circle),
// a page (bumpers), scrolling (right stick, two fingers on a PlayStation touchpad, the Steam Controller's left pad), and
// a cursor (one finger on a touchpad, the Steam Controller's right pad) that clicks when the pad is pressed in.
#pragma once
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace pads {

enum Act { UP, DOWN, LEFT, RIGHT, PRESS, BACK, PAGE_UP, PAGE_DOWN, SCROLL, CURSOR, CLICK_DOWN, CLICK_UP };
static const char* actName(Act a) {
  static const char* n[] = {"up", "down", "left", "right", "press", "back", "page up", "page down", "scroll", "cursor",
                            "click down", "click up"};
  return n[a];
}
struct Action { Act a; double dx = 0, dy = 0; };   // SCROLL: dy in page pixels; CURSOR: dx, dy in page pixels

// How fast things go, in the tab's 1920x1080 page.
static const double CURSOR_GAIN = 1.15;    // one swipe across a touchpad moves the cursor 1.15 page widths
static const double SCROLL_GAIN = 1.6;     // a two-finger / left-pad swipe scrolls 1.6x the distance the finger went
static const double STICK_SCROLL = 2400;   // right stick all the way: page pixels a second
static const double REPEAT_FIRST = 0.40, REPEAT_EVERY = 0.11;   // a held direction repeats like a keyboard key

// A direction held down (d-pad or stick): once at once, again after REPEAT_FIRST, then every REPEAT_EVERY.
struct Repeat {
  int dir = -1;
  double next = 0;
  void set(int d, double now, std::vector<Action>& out) {
    if (d == dir) return;
    dir = d;
    if (d >= 0) {
      out.push_back({(Act)d});
      next = now + REPEAT_FIRST;
    }
  }
  void tick(double now, std::vector<Action>& out) {
    if (dir >= 0 && now >= next) {
      out.push_back({(Act)dir});
      next = now + REPEAT_EVERY;
    }
  }
};

// The stick's direction with a little stickiness, so it doesn't flicker at the edge.
static int stickDir(double x, double y, int was) {
  double ax = std::fabs(x), ay = std::fabs(y), on = was >= 0 ? 0.35 : 0.6;
  if (std::max(ax, ay) < on) return -1;
  if (ay >= ax) return y < 0 ? UP : DOWN;
  return x < 0 ? LEFT : RIGHT;
}

// One gamepad, fed with its evdev events (Linux's gamepad layout: BTN_SOUTH is A on Xbox pads and Cross on
// PlayStation ones). Axes come as -1..1 (up and left are negative, as evdev reports them).
struct Gamepad {
  struct Axis { int min = -32768, max = 32767; double v = 0; };
  Axis lx, ly, ry;
  int scrollAxis = ABS_RY;   // the right stick's up and down: see openEvdev
  int hatx = 0, haty = 0;
  bool dpad[4] = {false, false, false, false};  // BTN_DPAD_UP, DOWN, LEFT, RIGHT
  int sdir = -1;
  Repeat rep, page;

  static double norm(const Axis& a, int value) {
    double mid = (a.min + a.max) / 2.0, half = (a.max - a.min) / 2.0;
    return half > 0 ? std::max(-1.0, std::min(1.0, (value - mid) / half)) : 0;
  }
  void key(int code, int value, double now, std::vector<Action>& out) {
    bool down = value != 0;
    switch (code) {
      case BTN_SOUTH: if (value == 1) out.push_back({PRESS}); break;
      case BTN_EAST: if (value == 1) out.push_back({BACK}); break;
      case BTN_TL: page.set(down ? PAGE_UP : -1, now, out); break;
      case BTN_TR: page.set(down ? PAGE_DOWN : -1, now, out); break;
      case BTN_DPAD_UP: dpad[0] = down; break;
      case BTN_DPAD_DOWN: dpad[1] = down; break;
      case BTN_DPAD_LEFT: dpad[2] = down; break;
      case BTN_DPAD_RIGHT: dpad[3] = down; break;
      default: break;
    }
  }
  void abs(int code, int value) {
    if (code == scrollAxis) ry.v = norm(ry, value);
    switch (code) {
      case ABS_X: lx.v = norm(lx, value); break;
      case ABS_Y: ly.v = norm(ly, value); break;
      case ABS_HAT0X: hatx = value < 0 ? -1 : value > 0 ? 1 : 0; break;
      case ABS_HAT0Y: haty = value < 0 ? -1 : value > 0 ? 1 : 0; break;
      default: break;
    }
  }
  // After each report (SYN_REPORT): the direction now held, the d-pad first.
  void sync(double now, std::vector<Action>& out) {
    int d = -1;
    if (haty < 0 || dpad[0]) d = UP;
    else if (haty > 0 || dpad[1]) d = DOWN;
    else if (hatx < 0 || dpad[2]) d = LEFT;
    else if (hatx > 0 || dpad[3]) d = RIGHT;
    sdir = stickDir(lx.v, ly.v, sdir);
    rep.set(d >= 0 ? d : sdir, now, out);
  }
  void tick(double now, double dt, std::vector<Action>& out) {
    rep.tick(now, out);
    page.tick(now, out);
    double a = std::fabs(ry.v);
    if (a > 0.2) {
      double s = std::pow((a - 0.2) / 0.8, 1.5) * STICK_SCROLL * dt;
      out.push_back({SCROLL, 0, ry.v < 0 ? -s : s});
    }
  }
};

// A PlayStation touchpad (its own evdev node, multitouch slots). One finger moves the cursor, like a laptop's
// touchpad; two fingers scroll, the content following the fingers; pressing the pad in clicks.
struct Touchpad {
  int xmin = 0, xmax = 1919, ymin = 0, ymax = 1079;
  static const int SLOTS = 2;
  int slot = 0;
  int id[SLOTS] = {-1, -1};
  double x[SLOTS] = {0, 0}, y[SLOTS] = {0, 0};
  double lx[SLOTS] = {0, 0}, ly[SLOTS] = {0, 0};
  bool had[SLOTS] = {false, false};   // the finger was there at the last report (so a move is a move, not a landing)
  int lastCount = 0;

  void abs(int code, int value) {
    switch (code) {
      case ABS_MT_SLOT: slot = value; break;
      case ABS_MT_TRACKING_ID: if (slot >= 0 && slot < SLOTS) id[slot] = value; break;
      case ABS_MT_POSITION_X: if (slot >= 0 && slot < SLOTS) x[slot] = value; break;
      case ABS_MT_POSITION_Y: if (slot >= 0 && slot < SLOTS) y[slot] = value; break;
      default: break;
    }
  }
  void key(int code, int value, std::vector<Action>& out) {
    if (code == BTN_LEFT && value != 2) out.push_back({value ? CLICK_DOWN : CLICK_UP});
  }
  void sync(std::vector<Action>& out) {
    double kx = 1920.0 * CURSOR_GAIN / std::max(1, xmax - xmin), ky = kx;   // the same speed both ways
    int count = 0;
    for (int s = 0; s < SLOTS; s++) count += id[s] >= 0;
    if (count != lastCount) {   // a finger landed or lifted: the others start over, so nothing jumps
      for (int s = 0; s < SLOTS; s++) had[s] = false;
      lastCount = count;
    }
    if (count == 1) {
      int s = id[0] >= 0 ? 0 : 1;
      if (had[s] && (x[s] != lx[s] || y[s] != ly[s])) out.push_back({CURSOR, (x[s] - lx[s]) * kx, (y[s] - ly[s]) * ky});
    } else if (count == 2 && had[0] && had[1]) {
      double dy = ((y[0] - ly[0]) + (y[1] - ly[1])) / 2;
      if (dy != 0) out.push_back({SCROLL, 0, -dy * ky * SCROLL_GAIN});
    }
    for (int s = 0; s < SLOTS; s++) {
      had[s] = id[s] >= 0;
      lx[s] = x[s];
      ly[s] = y[s];
    }
  }
};

// The 2026 Steam Controller, from its hidraw reports. Buttons as SDL's TRITON_* bits.
static const uint32_t SC_A = 0x1, SC_B = 0x2, SC_R = 0x200, SC_L = 0x80000, SC_DOWN = 0x400, SC_RIGHT = 0x800,
                      SC_LEFT = 0x1000, SC_UP = 0x2000, SC_RPAD_TOUCH = 0x200000, SC_RPAD_CLICK = 0x400000,
                      SC_LPAD_TOUCH = 0x2000000, SC_LPAD_CLICK = 0x4000000;
struct SteamState {
  uint32_t buttons = 0;
  double lx = 0, ly = 0, rx = 0, ry = 0;   // -1..1, up negative (as evdev)
  double lpx = 0, lpy = 0, rpx = 0, rpy = 0;   // the pads, 0..1 from the top left
};
// A state report -> true and the state, or false. id 0x42 (USB) / 0x45 (Bluetooth): after the id, seq u8, buttons
// u32, triggers 2 x s16, sticks 4 x s16 (y up positive), then each pad x, y s16 and pressure u16 (left, right);
// 0x47 has a u16 timestamp before the pads.
static bool parseSteam(const uint8_t* d, size_t n, SteamState& s) {
  if (n < 1 || (d[0] != 0x42 && d[0] != 0x45 && d[0] != 0x47)) return false;
  size_t pads = 18 + (d[0] == 0x47 ? 2 : 0);
  if (n < pads + 12) return false;
  auto i16 = [&](size_t o) { return (int16_t)(d[o] | d[o + 1] << 8); };
  s.buttons = (uint32_t)d[2] | (uint32_t)d[3] << 8 | (uint32_t)d[4] << 16 | (uint32_t)d[5] << 24;
  s.lx = i16(10) / 32768.0;
  s.ly = -i16(12) / 32768.0;
  s.rx = i16(14) / 32768.0;
  s.ry = -i16(16) / 32768.0;
  s.lpx = std::max(0.0, std::min(1.0, i16(pads) / 65536.0 + 0.5));
  s.lpy = std::max(0.0, std::min(1.0, -i16(pads + 2) / 65536.0 + 0.5));
  s.rpx = std::max(0.0, std::min(1.0, i16(pads + 6) / 65536.0 + 0.5));
  s.rpy = std::max(0.0, std::min(1.0, -i16(pads + 8) / 65536.0 + 0.5));
  return true;
}
struct SteamPad {
  SteamState was;
  bool have = false;
  Gamepad pad;   // its sticks and buttons work the same as a gamepad's
  void feed(const SteamState& s, double now, std::vector<Action>& out) {
    uint32_t b = s.buttons, p = have ? was.buttons : 0;
    auto pressed = [&](uint32_t bit) { return (b & bit) && !(p & bit); };
    if (pressed(SC_A)) out.push_back({PRESS});
    if (pressed(SC_B)) out.push_back({BACK});
    pad.page.set(b & SC_L ? PAGE_UP : b & SC_R ? PAGE_DOWN : -1, now, out);
    pad.dpad[0] = b & SC_UP;
    pad.dpad[1] = b & SC_DOWN;
    pad.dpad[2] = b & SC_LEFT;
    pad.dpad[3] = b & SC_RIGHT;
    pad.lx.v = s.lx;
    pad.ly.v = s.ly;
    pad.ry.v = s.ry;
    pad.sync(now, out);
    // the right pad: the cursor, pressed in to click
    if ((b & SC_RPAD_TOUCH) && have && (p & SC_RPAD_TOUCH) && (s.rpx != was.rpx || s.rpy != was.rpy))
      out.push_back({CURSOR, (s.rpx - was.rpx) * 1920 * CURSOR_GAIN, (s.rpy - was.rpy) * 1920 * CURSOR_GAIN});
    if (pressed(SC_RPAD_CLICK)) out.push_back({CLICK_DOWN});
    if (!(b & SC_RPAD_CLICK) && (p & SC_RPAD_CLICK)) out.push_back({CLICK_UP});
    // the left pad: scrolling, the content following the finger
    if ((b & SC_LPAD_TOUCH) && have && (p & SC_LPAD_TOUCH) && s.lpy != was.lpy)
      out.push_back({SCROLL, 0, -(s.lpy - was.lpy) * 1920 * SCROLL_GAIN});
    was = s;
    have = true;
  }
};

// 8BitDo pads in the format Steam switches them to: report 0x04 (SDL_hidapi_8bitdo.c). After the id: the d-pad (0 up,
// clockwise to 7, anything else let go), sticks LX LY RX RY (0..255), two triggers, 16 buttons in the order of Linux's
// gamepad buttons. Their normal report, 0x03, is left to evdev, so nothing counts twice.
static bool bitdoPad(unsigned vendor, unsigned product) {   // the ones SDL switches
  static const unsigned ids[] = {0x6000, 0x6100, 0x6001, 0x6101, 0x6002, 0x6102, 0x6003, 0x6006, 0x6009};
  if (vendor != 0x2dc8) return false;
  for (unsigned id : ids)
    if (product == id) return true;
  return false;
}
struct BitdoPad {
  uint16_t was = 0;
  bool have = false;
  Gamepad pad;
  void feed(const uint8_t* d, size_t n, double now, std::vector<Action>& out) {
    if (n < 10 || d[0] != 0x04) return;
    uint16_t b = (uint16_t)(d[8] | d[9] << 8);
    if (!have) was = b;   // what's already held isn't a press
    for (int i = 0; i < 16; i++)
      if ((b ^ was) >> i & 1) pad.key(BTN_GAMEPAD + i, b >> i & 1, now, out);
    was = b;
    have = true;
    static const int X[] = {0, 1, 1, 1, 0, -1, -1, -1}, Y[] = {-1, -1, 0, 1, 1, 1, 0, -1};
    pad.hatx = d[1] < 8 ? X[d[1]] : 0;
    pad.haty = d[1] < 8 ? Y[d[1]] : 0;
    auto stick = [](uint8_t v) { return std::max(-1.0, (v - 128) / 127.0); };
    pad.lx.v = stick(d[2]);
    pad.ly.v = stick(d[3]);
    pad.ry.v = stick(d[5]);
    pad.sync(now, out);
  }
};

// ------------------------------------------------------------------------------------------------ the devices
struct Device {
  enum Kind { GAMEPAD, TOUCHPAD, STEAM, BITDO } kind;
  std::string path, name;
  int fd = -1;
  Gamepad pad;
  Touchpad touch;
  SteamPad steam;
  BitdoPad bitdo;
};

static bool bitSet(const unsigned long* bits, int n) {
  return bits[n / (8 * sizeof(long))] >> (n % (8 * sizeof(long))) & 1;
}
static bool endsWith(const std::string& s, const std::string& t) {
  return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}
static std::string lower(std::string s) {
  for (auto& c : s) c = (char)tolower((unsigned char)c);
  return s;
}

struct Pads {
  std::vector<Device> devs;
  std::vector<std::string> said;   // what was found, for the log (only changes are logged)
  void (*logLine)(const char*) = nullptr;

  bool has(const std::string& path) const {
    for (auto& d : devs)
      if (d.path == path) return true;
    return false;
  }
  void note(const std::string& s) {
    if (logLine) logLine(s.c_str());
  }
  // What an evdev node is, if it's one of ours: a gamepad, a PlayStation touchpad, or nothing.
  static int classify(int fd, std::string& name) {
    char nm[256] = "";
    if (ioctl(fd, EVIOCGNAME(sizeof nm), nm) < 0) return -1;
    name = nm;
    struct input_id id{};
    ioctl(fd, EVIOCGID, &id);
    if (id.vendor == 0x28de && id.product == 0x11ff) return -1;   // Steam's virtual gamepad
    unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = {0}, abs[ABS_MAX / (8 * sizeof(long)) + 1] = {0};
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) < 0) return -1;
    ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs), abs);
    std::string n = lower(name);
    bool playstation = n.find("wireless controller") != std::string::npos || n.find("dualsense") != std::string::npos ||
                       n.find("dualshock") != std::string::npos || n.find("fratio test") != std::string::npos;
    if (endsWith(n, "touchpad")) {
      if (playstation && bitSet(abs, ABS_MT_POSITION_X) && bitSet(keys, BTN_LEFT)) return Device::TOUCHPAD;
      return -1;
    }
    if (endsWith(n, "motion sensors") || endsWith(n, "accelerometer")) return -1;
    if (bitSet(keys, BTN_SOUTH) && (bitSet(abs, ABS_X) || bitSet(abs, ABS_HAT0X) || bitSet(keys, BTN_DPAD_UP)))
      return Device::GAMEPAD;
    return -1;
  }
  void openEvdev(const std::string& path) {
    int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return;
    std::string name;
    int k = classify(fd, name);
    if (k < 0) {
      ::close(fd);
      return;
    }
    Device d;
    d.kind = (Device::Kind)k;
    d.path = path;
    d.name = name;
    d.fd = fd;
    auto absInfo = [&](int code, int& mn, int& mx, int* value) {
      struct input_absinfo ai{};
      if (ioctl(fd, EVIOCGABS(code), &ai) == 0 && ai.maximum > ai.minimum) {
        mn = ai.minimum;
        mx = ai.maximum;
        if (value) *value = ai.value;
        return true;
      }
      return false;
    };
    if (d.kind == Device::GAMEPAD) {
      int v = 0;
      if (absInfo(ABS_X, d.pad.lx.min, d.pad.lx.max, &v)) d.pad.lx.v = Gamepad::norm(d.pad.lx, v);
      if (absInfo(ABS_Y, d.pad.ly.min, d.pad.ly.max, &v)) d.pad.ly.v = Gamepad::norm(d.pad.ly, v);
      // Over Bluetooth, Xbox pads and most 8BitDo ones have the right stick on Z and RZ. Where there's an RY, that's the
      // stick, and Z and RZ are the triggers (PlayStation, and Xbox and 8BitDo pads with a cable or a USB receiver).
      int zmin = 0, zmax = 0;
      if (!absInfo(ABS_RY, d.pad.ry.min, d.pad.ry.max, &v) && absInfo(ABS_Z, zmin, zmax, nullptr) &&
          absInfo(ABS_RZ, d.pad.ry.min, d.pad.ry.max, &v))
        d.pad.scrollAxis = ABS_RZ;
      if (absInfo(d.pad.scrollAxis, d.pad.ry.min, d.pad.ry.max, &v)) d.pad.ry.v = Gamepad::norm(d.pad.ry, v);
    } else {
      absInfo(ABS_MT_POSITION_X, d.touch.xmin, d.touch.xmax, nullptr);
      absInfo(ABS_MT_POSITION_Y, d.touch.ymin, d.touch.ymax, nullptr);
    }
    note((d.kind == Device::GAMEPAD ? "controller: gamepad " : "controller: touchpad ") + name + " (" + path + ")");
    devs.push_back(d);
  }
  void openHidraw(const std::string& node) {
    // /sys/class/hidraw/hidrawN/device/uevent has HID_ID=0005:000028DE:00001303 and HID_NAME=...
    std::string ue = "/sys/class/hidraw/" + node + "/device/uevent";
    FILE* f = fopen(ue.c_str(), "r");
    if (!f) return;
    char line[512];
    unsigned bus = 0, vendor = 0, product = 0;
    std::string name = "Steam Controller";
    while (fgets(line, sizeof line, f)) {
      if (!strncmp(line, "HID_ID=", 7)) sscanf(line + 7, "%x:%x:%x", &bus, &vendor, &product);
      if (!strncmp(line, "HID_NAME=", 9)) {
        name = line + 9;
        while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) name.pop_back();
      }
    }
    fclose(f);
    bool steam = vendor == 0x28de && product >= 0x1302 && product <= 0x1305;
    if (!steam && !bitdoPad(vendor, product)) return;
    std::string path = "/dev/" + node;
    int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return;
    Device d;
    d.kind = steam ? Device::STEAM : Device::BITDO;
    d.path = path;
    d.name = name;
    d.fd = fd;
    note((steam ? "controller: Steam Controller " : "controller: 8BitDo's own reports ") + name + " (" + path + ")");
    devs.push_back(d);
  }
  // Looks for controllers that aren't open yet (called when the tab opens, then every 2 s while it's open).
  void scan() {
    if (DIR* dir = opendir("/dev/input")) {
      while (dirent* e = readdir(dir))
        if (!strncmp(e->d_name, "event", 5)) {
          std::string p = std::string("/dev/input/") + e->d_name;
          if (!has(p)) openEvdev(p);
        }
      closedir(dir);
    }
    if (DIR* dir = opendir("/sys/class/hidraw")) {
      while (dirent* e = readdir(dir))
        if (!strncmp(e->d_name, "hidraw", 6) && !has(std::string("/dev/") + e->d_name)) openHidraw(e->d_name);
      closedir(dir);
    }
  }
  void closeAll() {
    for (auto& d : devs) ::close(d.fd);
    devs.clear();
  }
  // Everything the controllers did since the last call. dt: seconds since the last call (the right stick scrolls by
  // time held). A controller that went away is closed.
  std::vector<Action> poll(double now, double dt) {
    std::vector<Action> out;
    for (size_t i = 0; i < devs.size();) {
      Device& d = devs[i];
      bool gone = false;
      if (d.kind == Device::STEAM || d.kind == Device::BITDO) {
        uint8_t buf[128];
        for (int k = 0; k < 64; k++) {   // it reports about 130 times a second; only changes matter
          ssize_t n = read(d.fd, buf, sizeof buf);
          if (n < 0) {
            gone = errno != EAGAIN && errno != EINTR;
            break;
          }
          SteamState s;
          if (d.kind == Device::BITDO) d.bitdo.feed(buf, (size_t)n, now, out);
          else if (parseSteam(buf, (size_t)n, s)) d.steam.feed(s, now, out);
        }
        (d.kind == Device::BITDO ? d.bitdo.pad : d.steam.pad).tick(now, dt, out);
      } else {
        struct input_event ev[64];
        for (;;) {
          ssize_t n = read(d.fd, ev, sizeof ev);
          if (n < 0) {
            gone = errno != EAGAIN && errno != EINTR;
            break;
          }
          for (size_t j = 0; j < (size_t)n / sizeof ev[0]; j++) {
            const input_event& e = ev[j];
            if (d.kind == Device::GAMEPAD) {
              if (e.type == EV_KEY) d.pad.key(e.code, e.value, now, out);
              else if (e.type == EV_ABS) d.pad.abs(e.code, e.value);
              else if (e.type == EV_SYN && e.code == SYN_REPORT) d.pad.sync(now, out);
            } else {
              if (e.type == EV_KEY) d.touch.key(e.code, e.value, out);
              else if (e.type == EV_ABS) d.touch.abs(e.code, e.value);
              else if (e.type == EV_SYN && e.code == SYN_REPORT) d.touch.sync(out);
            }
          }
          if ((size_t)n < sizeof ev) break;
        }
        if (d.kind == Device::GAMEPAD) d.pad.tick(now, dt, out);
      }
      if (gone) {
        note("controller gone: " + d.name);
        ::close(d.fd);
        devs.erase(devs.begin() + i);
      } else {
        i++;
      }
    }
    return out;
  }
};

// Whether SteamVR gives the gamepad to Fratio's tab. Several panels can be open at once (the tab, the bar under it, a
// game); SteamVR lets one of them have the gamepad, and Select moves it on. It tells an app with
// VREvent_VRInputFocusChanged (406): pid 0, or the app's own, means the app has it. Until SteamVR has said anything
// the tab listens, as it did before, so a SteamVR that never says so doesn't leave the controller dead.
struct InputFocus {
  enum { UNKNOWN, MINE, OTHER } state = UNKNOWN;
  double since = -9;
  // Returns whether it changed.
  bool changed(uint32_t pid, uint32_t me, double now) {
    auto s = pid == 0 || pid == me ? MINE : OTHER;
    if (s == state) return false;
    if (s == MINE && state == OTHER) since = now;
    state = s;
    return true;
  }
  // The press that moved the gamepad here isn't for the tab.
  bool listen(double now) const { return state != OTHER && now - since >= 0.25; }
  void closed() { state = UNKNOWN; since = -9; }
};

}  // namespace pads
