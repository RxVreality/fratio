// Fratio: the Steam Frame's screen, shaped to the game.
//
// One program that SteamVR starts with the headset (a SteamVR dashboard app), doing two jobs:
//
//  1. The screen follower. While a flat game runs on the Frame's own gamescope (not streamed from a PC), it reads the
//     size the game really draws, and shapes the game's floating screen to it, live: 2560x720 gives a 32:9 screen,
//     1280x800 (the Steam Deck's shape) a 16:10 one, 1280x720 the normal 16:9 one. A game that can't draw a size
//     (it keeps 16:9, or draws 16:9 with black sides inside the bigger picture) simply stays normal.
//  2. A tab in the Frame's dashboard: Fratio on/off, the game you're playing and what it draws, and per game a
//     16:9 | 16:10 | 21:9 | 32:9 choice. The work behind a choice (Steam's screen size for the game, its saved settings,
//     a mod or a fix) is done by fratio.py next to this program, which keeps notes so 16:9 puts everything back.
//
// How a screen is shaped (Wide Mode v2, proven in the headset 2026-12-11, from reading Valve's gamescope):
//   gamescope draws every game into one 16:9 picture (1280x720 on the Frame) and SteamVR shows that picture as the
//   game's panel, overlay "valve.steam.desktopgame.<appid>". Fratio sets gamescope's scaler (root property
//   GAMESCOPE_NEW_SCALING_SCALER on Steam's X display) to STRETCH, so the game fills the picture squeezed, and tells
//   SteamVR each texel of the panel is (W/H)/(16/9) as wide as it is tall (SetOverlayTexelAspect), which un-squeezes
//   it. The screen only ever grows: wider shapes add to the sides (same height), taller ones add to the top and bottom
//   (same width). Everything is put back when the game ends or loses its panel.
//
//   fratio                 run (SteamVR starts it)
//   fratio --open          open Fratio's tab in the dashboard (starts Fratio if it isn't running)
//   fratio --install       register with SteamVR and start with it (install.sh); --uninstall undoes it
//   fratio --live          print what the running Fratio sees now
//   fratio --shot out.png [--details] [--report appid] [--live-text "name|line|WxH"]
//                          draw the tab to a picture, no SteamVR (tests)
//   fratio --restart       what the Restart button does, from outside (kill -USR1)
//   fratio --after PID     wait for that Fratio to be gone first, then run (the Restart button uses it, with --open)
//   fratio --layout        check that no text runs into other text or out of its box, with the longest texts there are
//                          [--layout-shots folder] also draws each page tested
//   fratio --selftest      check the sums and the black-sides test on made-up pictures
//   fratio --bench         what one redraw of the tab costs here
//   fratio --icon out.png  write Fratio's icon (install.sh)
//   fratio --version
//
// Build (on the Frame, build.sh): g++ -O2 -std=c++17 fratio.cpp vkupload.cpp -I<openvr headers> $(pkg-config
//   --cflags --libs pangocairo xcb vulkan) -L/opt/steamvr/bin/linuxarm64 -lopenvr_api -Wl,-rpath,... -lpthread
// Plain ASCII on purpose.

#include <openvr.h>
#include "overlay_upload.h"
#include <xcb/xcb.h>
#include <cairo.h>
#include <pango/pangocairo.h>

#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

static const char* VERSION = "0.5.0";
static const char* APP_KEY = "fratio.overlay";
static const char* DASH_KEY = "fratio.dashboard";
static const double LW = 1920, LH = 1080;   // the tab is laid out on a 1920x1080 page
static const int TEX_W = 1440, TEX_H = 810;  // and drawn at this size for SteamVR
static const float R169 = 16.f / 9.f;

using Clock = std::chrono::steady_clock;
static double secs(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double>(b - a).count(); }

static std::atomic<bool> g_stop{false};
static std::string g_appDir, g_data;

// ------------------------------------------------------------------------------------------------------- the log
// Same file as fratio.py's, so the tab's Details shows both. Only changes are written, never per-frame lines.
static std::mutex g_logMu;
static void logf(const char* fmt, ...) {
  char msg[1024];
  va_list a;
  va_start(a, fmt);
  vsnprintf(msg, sizeof msg, fmt, a);
  va_end(a);
  char ts[32];
  time_t t = time(nullptr);
  strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", localtime(&t));
  std::lock_guard<std::mutex> l(g_logMu);
  std::string path = g_data + "/fratio.log";
  if (FILE* f = fopen(path.c_str(), "a")) {
    fprintf(f, "%s screen: %s\n", ts, msg);
    fclose(f);
  }
  if (isatty(2)) fprintf(stderr, "%s %s\n", ts, msg);
}

static std::string readFile(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
static bool writeFile(const std::string& p, const std::string& s) {
  std::string tmp = p + ".new";
  FILE* f = fopen(tmp.c_str(), "wb");
  if (!f) return false;
  fwrite(s.data(), 1, s.size(), f);
  fclose(f);
  return rename(tmp.c_str(), p.c_str()) == 0;
}
static bool fileExists(const std::string& p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0;
}

static std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out;
  size_t a = 0;
  while (true) {
    size_t b = s.find(sep, a);
    out.push_back(s.substr(a, b == std::string::npos ? std::string::npos : b - a));
    if (b == std::string::npos) break;
    a = b + 1;
  }
  return out;
}

// Programs started from here use the system's libraries, not SteamVR's (python3, gamescopectl).
static void cleanChildEnv() {
  unsetenv("LD_PRELOAD");
  if (const char* sys = getenv("SYSTEM_LD_LIBRARY_PATH")) setenv("LD_LIBRARY_PATH", sys, 1);
  else unsetenv("LD_LIBRARY_PATH");
  if (!getenv("XDG_RUNTIME_DIR")) {
    std::string r = "/run/user/" + std::to_string(getuid());
    setenv("XDG_RUNTIME_DIR", r.c_str(), 1);
  }
}

// ----------------------------------------------------------------------------------------------- shapes and sums
// A shape's name for a drawn size: the nearest named one within 4%, else the plain numbers.
static std::string shapeName(int w, int h) {
  if (w <= 0 || h <= 0) return "?";
  struct N { const char* n; double r; };
  static const N names[] = {{"16:9", 16.0 / 9}, {"16:10", 1.6}, {"21:9", 21.0 / 9}, {"32:9", 32.0 / 9},
                            {"4:3", 4.0 / 3}, {"3:2", 1.5}, {"5:4", 1.25}, {"48:9", 48.0 / 9}, {"1:1", 1.0}};
  double r = (double)w / h, best = 1e9;
  const char* bn = nullptr;
  for (auto& n : names) {
    double d = std::fabs(r / n.r - 1);
    if (d < best) { best = d; bn = n.n; }
  }
  if (best < 0.04) return bn;
  char s[32];
  snprintf(s, sizeof s, "%.2f:1", r);
  return s;
}
// Texel aspect that turns the 16:9 picture back into the game's shape.
static float texelFor(int w, int h) { return (float)w / (float)h / R169; }
// The screen only grows: wider shapes keep the height (width grows), taller ones keep the width (height grows).
static float widthFor(float base, float texel) { return base * std::max(texel, 1.f); }
static bool isNormal(float texel) { return std::fabs(texel - 1.f) < 0.02f; }

// The black-sides test, on gamescope's own picture of what it shows (1280x720, the game stretched by Fratio).
// texel > 1: a game drawing 16:9 inside a wider picture leaves black bands left and right; texel < 1: above and below.
// Fills: there's picture in the bands (the game really draws the shape). Bars: the bands are pure black and there's
// picture right inside them. Unclear: too dark to say (a loading screen, a night scene).
enum class Seen { Unclear, Fills, Bars };
static const char* seenName(Seen s) { return s == Seen::Fills ? "fills" : s == Seen::Bars ? "black sides" : "unclear"; }
static Seen classify(const uint8_t* px, int w, int h, int stride, float texel) {
  bool wide = texel > 1;
  int len = wide ? w : h, across = wide ? h : w;
  double content = wide ? len / texel : len * texel;
  int band = (int)((len - content) / 2);
  if (band < 12) return Seen::Unclear;
  auto luma = [&](int along, int acr) {
    int x = wide ? along : acr, y = wide ? acr : along;
    uint32_t p;
    memcpy(&p, px + (size_t)y * stride + (size_t)x * 4, 4);
    int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
    return (2 * r + 5 * g + b) / 8;
  };
  long bandN = 0, bandBright = 0, innerN = 0, innerBright = 0;
  double bandSum = 0;
  int innerW = std::max(8, band / 3);
  for (int c = 4; c < across - 4; c += 2) {
    for (int a = 3; a < band - 3; a += 2) {
      for (int side = 0; side < 2; side++) {
        int along = side ? len - 1 - a : a;
        int y = luma(along, c);
        bandN++;
        bandSum += y;
        if (y > 24) bandBright++;
      }
    }
    for (int a = band + 3; a < band + 3 + innerW && a < len / 2; a += 2) {
      for (int side = 0; side < 2; side++) {
        int along = side ? len - 1 - a : a;
        innerN++;
        if (luma(along, c) > 24) innerBright++;
      }
    }
  }
  if (!bandN || !innerN) return Seen::Unclear;
  double bb = (double)bandBright / bandN, bm = bandSum / bandN, ib = (double)innerBright / innerN;
  if (bb > 0.01) return Seen::Fills;
  if (bb < 0.001 && bm < 4 && ib > 0.05) return Seen::Bars;
  return Seen::Unclear;
}

// --------------------------------------------------------------------------------------------- X (gamescope)
// Each Xwayland server gamescope runs: Steam's (its root carries GAMESCOPE_FOCUSED_APP) and the games'.
struct XDisp {
  std::string name;
  xcb_connection_t* c = nullptr;
  xcb_window_t root = 0;
  std::map<std::string, xcb_atom_t> atoms;
  Clock::time_point retryAt{};

  bool ok() const { return c && !xcb_connection_has_error(c); }
  void close() {
    if (c) xcb_disconnect(c);
    c = nullptr;
    root = 0;
    atoms.clear();
  }
  bool open() {
    if (ok()) return true;
    close();
    if (Clock::now() < retryAt) return false;
    retryAt = Clock::now() + std::chrono::seconds(5);
    std::string sock = "/tmp/.X11-unix/X" + name.substr(1);
    if (!fileExists(sock)) return false;
    int scr = 0;
    c = xcb_connect(name.c_str(), &scr);
    if (!c || xcb_connection_has_error(c)) {
      if (c) xcb_disconnect(c);
      c = nullptr;
      return false;
    }
    xcb_screen_iterator_t it = xcb_setup_roots_iterator(xcb_get_setup(c));
    for (int i = 0; i < scr && it.rem; i++) xcb_screen_next(&it);
    root = it.data ? it.data->root : 0;
    return root != 0;
  }
  xcb_atom_t atom(const char* n) {
    auto f = atoms.find(n);
    if (f != atoms.end()) return f->second;
    xcb_intern_atom_reply_t* r = xcb_intern_atom_reply(c, xcb_intern_atom(c, 0, strlen(n), n), nullptr);
    xcb_atom_t a = r ? r->atom : XCB_ATOM_NONE;
    free(r);
    atoms[n] = a;
    return a;
  }
  // First 32-bit value of a property; false if it isn't set.
  bool card(xcb_window_t w, const char* prop, uint32_t& v) {
    if (!ok()) return false;
    xcb_get_property_reply_t* r =
        xcb_get_property_reply(c, xcb_get_property(c, 0, w, atom(prop), XCB_ATOM_ANY, 0, 1), nullptr);
    bool got = r && r->format == 32 && xcb_get_property_value_length(r) >= 4;
    if (got) v = *(uint32_t*)xcb_get_property_value(r);
    free(r);
    return got;
  }
  // Every 32-bit value of a property (empty if it isn't set).
  std::vector<uint32_t> cards(xcb_window_t w, const char* prop) {
    std::vector<uint32_t> out;
    if (!ok()) return out;
    xcb_get_property_reply_t* r =
        xcb_get_property_reply(c, xcb_get_property(c, 0, w, atom(prop), XCB_ATOM_ANY, 0, 64), nullptr);
    if (r && r->format == 32) {
      int n = xcb_get_property_value_length(r) / 4;
      uint32_t* v = (uint32_t*)xcb_get_property_value(r);
      out.assign(v, v + n);
    }
    free(r);
    return out;
  }
  // Is the property there at all? (gamescope keeps GAMESCOPE_FOCUSED_APP on Steam's display even when it's empty.)
  bool has(xcb_window_t w, const char* prop) {
    if (!ok()) return false;
    xcb_get_property_reply_t* r =
        xcb_get_property_reply(c, xcb_get_property(c, 0, w, atom(prop), XCB_ATOM_ANY, 0, 1), nullptr);
    bool got = r && r->type != XCB_ATOM_NONE;
    free(r);
    return got;
  }
  void setCard(const char* prop, uint32_t v) {
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, root, atom(prop), XCB_ATOM_CARDINAL, 32, 1, &v);
    xcb_flush(c);
  }
  void remove(const char* prop) {
    xcb_delete_property(c, root, atom(prop));
    xcb_flush(c);
  }
};

struct WinFound { int w = 0, h = 0; std::string how; };

// The biggest shown window of a game: one carrying STEAM_GAME=<appid> on any display; failing that, the biggest shown
// window on a display that isn't Steam's (gamescope gives games their own).
static WinFound findGameWindow(std::vector<XDisp>& ds, int steamIdx, uint32_t appid) {
  WinFound tagged, other;
  for (size_t i = 0; i < ds.size(); i++) {
    XDisp& d = ds[i];
    if (!d.open()) continue;
    xcb_query_tree_reply_t* tr = xcb_query_tree_reply(d.c, xcb_query_tree(d.c, d.root), nullptr);
    if (!tr) { d.close(); continue; }
    int n = xcb_query_tree_children_length(tr);
    xcb_window_t* kids = xcb_query_tree_children(tr);
    std::vector<xcb_get_window_attributes_cookie_t> ac(n);
    std::vector<xcb_get_geometry_cookie_t> gc(n);
    std::vector<xcb_get_property_cookie_t> pc(n);
    xcb_atom_t sg = d.atom("STEAM_GAME");
    for (int k = 0; k < n; k++) {
      ac[k] = xcb_get_window_attributes(d.c, kids[k]);
      gc[k] = xcb_get_geometry(d.c, kids[k]);
      pc[k] = xcb_get_property(d.c, 0, kids[k], sg, XCB_ATOM_ANY, 0, 1);
    }
    for (int k = 0; k < n; k++) {
      xcb_get_window_attributes_reply_t* a = xcb_get_window_attributes_reply(d.c, ac[k], nullptr);
      xcb_get_geometry_reply_t* g = xcb_get_geometry_reply(d.c, gc[k], nullptr);
      xcb_get_property_reply_t* p = xcb_get_property_reply(d.c, pc[k], nullptr);
      if (a && g && a->map_state == XCB_MAP_STATE_VIEWABLE && a->_class == XCB_WINDOW_CLASS_INPUT_OUTPUT) {
        int w = g->width, h = g->height;
        bool mine = p && p->format == 32 && xcb_get_property_value_length(p) >= 4 &&
                    *(uint32_t*)xcb_get_property_value(p) == appid;
        if (mine && (long)w * h > (long)tagged.w * tagged.h) tagged = {w, h, d.name + " STEAM_GAME"};
        if ((int)i != steamIdx && w >= 640 && h >= 360 && (long)w * h > (long)other.w * other.h)
          other = {w, h, d.name + " biggest window"};
      }
      free(a);
      free(g);
      free(p);
    }
    free(tr);
  }
  return tagged.w ? tagged : other;
}

// Is a game being streamed to the Frame from a PC right now? (Steam's streaming client.) Fratio leaves those alone:
// a streamed game already arrives in the shape of the PC's screen.
static bool streaming() {
  DIR* d = opendir("/proc");
  if (!d) return false;
  bool found = false;
  while (dirent* e = readdir(d)) {
    if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
    std::string comm = readFile(std::string("/proc/") + e->d_name + "/comm");
    if (comm.rfind("streaming_clien", 0) == 0) { found = true; break; }
  }
  closedir(d);
  return found;
}

// A game's name from its Steam manifest, in whichever library it's installed.
static std::string steamName(uint32_t appid) {
  std::string home = getenv("HOME") ? getenv("HOME") : "";
  std::string root = home + "/.local/share/Steam";
  std::vector<std::string> libs{root};
  std::string vdf = readFile(root + "/steamapps/libraryfolders.vdf");
  size_t p = 0;
  while ((p = vdf.find("\"path\"", p)) != std::string::npos) {
    size_t a = vdf.find('"', p + 6), b = a == std::string::npos ? a : vdf.find('"', a + 1);
    if (b == std::string::npos) break;
    libs.push_back(vdf.substr(a + 1, b - a - 1));
    p = b;
  }
  for (auto& l : libs) {
    std::string m = readFile(l + "/steamapps/appmanifest_" + std::to_string(appid) + ".acf");
    size_t q = m.find("\"name\"");
    if (q == std::string::npos) continue;
    size_t a = m.find('"', q + 6), b = a == std::string::npos ? a : m.find('"', a + 1);
    if (b != std::string::npos) return m.substr(a + 1, b - a - 1);
  }
  return "";
}

// ---------------------------------------------------------------------------------------- what Fratio learned
// Per game and drawn size: "fills" (the game really draws that shape) or "inside N" (it drew 16:9 with black sides
// inside it in N sessions). Two sessions of black sides and Fratio stops looking and keeps that game normal at once.
struct Learned {
  std::map<std::string, std::string> m;
  std::string path;
  void load() {
    path = g_data + "/learned.txt";
    for (auto& line : split(readFile(path), '\n')) {
      auto sp = line.find(' ');
      if (sp != std::string::npos) m[line.substr(0, sp)] = line.substr(sp + 1);
    }
  }
  void save() {
    std::string s;
    for (auto& kv : m) s += kv.first + " " + kv.second + "\n";
    writeFile(path, s);
  }
  static std::string key(uint32_t app, int w, int h) {
    return std::to_string(app) + "/" + std::to_string(w) + "x" + std::to_string(h);
  }
  std::string get(uint32_t app, int w, int h) const {
    auto f = m.find(key(app, w, h));
    return f == m.end() ? "" : f->second;
  }
  int insideSessions(uint32_t app, int w, int h) const {
    std::string v = get(app, w, h);
    return v.rfind("inside ", 0) == 0 ? atoi(v.c_str() + 7) : 0;
  }
};

// One look at what gamescope shows, taken in the background (gamescopectl writes a picture; a second or two).
struct LookJob {
  std::thread th;
  std::atomic<bool> busy{false}, done{false};
  Seen result = Seen::Unclear;
  std::string note;
  void start(float texel) {
    if (busy) return;
    if (th.joinable()) th.join();
    busy = true;
    done = false;
    th = std::thread([this, texel] {
      std::string path = "/tmp/fratio-look-" + std::to_string(getpid()) + ".png";
      unlink(path.c_str());
      std::string cmd = "gamescopectl screenshot '" + path + "' >/dev/null 2>&1";
      int rc = system(cmd.c_str());
      Seen s = Seen::Unclear;
      std::string n;
      long last = -1;
      for (int i = 0; i < 40; i++) {  // the picture is written a moment after gamescopectl returns
        usleep(100000);
        struct stat st;
        if (stat(path.c_str(), &st) == 0 && st.st_size > 0) {
          if (st.st_size == last) break;
          last = st.st_size;
        }
      }
      cairo_surface_t* img = last > 0 ? cairo_image_surface_create_from_png(path.c_str()) : nullptr;
      if (img && cairo_surface_status(img) == CAIRO_STATUS_SUCCESS) {
        cairo_surface_flush(img);
        s = classify(cairo_image_surface_get_data(img), cairo_image_surface_get_width(img),
                     cairo_image_surface_get_height(img), cairo_image_surface_get_stride(img), texel);
        n = std::to_string(cairo_image_surface_get_width(img)) + "x" + std::to_string(cairo_image_surface_get_height(img));
      } else {
        n = "no picture (gamescopectl exit " + std::to_string(rc) + ")";
      }
      if (img) cairo_surface_destroy(img);
      unlink(path.c_str());
      result = s;
      note = n;
      done = true;
    });
  }
  bool take(Seen& s, std::string& n) {
    if (!done) return false;
    if (th.joinable()) th.join();
    s = result;
    n = note;
    done = false;
    busy = false;
    return true;
  }
  ~LookJob() {
    if (th.joinable()) th.join();
  }
};

// ------------------------------------------------------------------------------------------- the screen follower
enum class Look { None, Normal, Shaped, Inside };
static const char* SCALER = "GAMESCOPE_NEW_SCALING_SCALER";
static const uint32_t SCALER_FILL = 3, SCALER_STRETCH = 4;  // gamescope: AUTO, INTEGER, FIT, FILL, STRETCH
static const char* SCALER_NOTE = "/tmp/fratio-scaler.orig";  // the value from before, until it's put back

struct Live {  // what the tab shows under "Now playing"
  uint32_t app = 0;
  std::string name, line;
  int w = 0, h = 0;
  bool good = false, warn = false;
};

struct Engine {
  std::vector<XDisp> ds;
  int steamIdx = -1;
  bool master = true;

  uint32_t app = 0;  // the game whose screen Fratio looks after now
  std::string name;
  vr::VROverlayHandle_t panel = vr::k_ulOverlayHandleInvalid;
  float base = 0, setWidth = 0, setTexel = 1;
  float picAspect = R169;  // the panel's own picture: 1280x720 from Steam's gamescope; a game in its own gamescope
                           // (Hades' old launcher) may already have a wide one, and then there's nothing to do
  Look look = Look::None;
  float texel = 1;
  int curW = 0, curH = 0, seenW = 0, seenH = 0;
  std::string how;
  Clock::time_point seenSince{}, sizeSince{}, lastStreamCheck{}, panelMissing{}, widthFixWindow{};
  bool isStreaming = false, missing = false;
  Clock::time_point sessionStart{};
  time_t sessionWall = 0;
  int widthFixes = 0, scalerFights = 0;

  bool scalerOurs = false;
  std::string scalerOrig;  // "none" or the number

  Learned learned;
  LookJob lookJob;
  Clock::time_point nextLook{};
  int bars = 0;
  Clock::time_point firstBars{};

  Live live;
  bool liveChanged = true;

  Engine() {
    for (int i = 0; i < 4; i++) {
      XDisp d;
      d.name = ":" + std::to_string(i);
      ds.push_back(d);
    }
    learned.load();
  }

  XDisp* steam() {
    if (steamIdx >= 0 && ds[steamIdx].ok()) return &ds[steamIdx];
    steamIdx = -1;
    for (size_t i = 0; i < ds.size(); i++) {
      if (ds[i].open() && ds[i].has(ds[i].root, "GAMESCOPE_FOCUSED_APP")) {
        steamIdx = (int)i;
        logf("Steam's gamescope display is %s", ds[i].name.c_str());
        return &ds[i];
      }
    }
    return nullptr;
  }

  void setLive(const std::string& line, bool good = false, bool warn = false) {
    if (live.app != app || live.line != line || live.name != name || live.w != curW || live.h != curH ||
        live.good != good || live.warn != warn) {
      live = {app, name, line, curW, curH, good, warn};
      liveChanged = true;
      char buf[1400];
      snprintf(buf, sizeof buf, "app=%u\nname=%s\ndraws=%dx%d\nlook=%d\ntexel=%.4f\nsince=%ld\nline=%s\n", app,
               name.c_str(), curW, curH, (int)look, texel, app ? (long)sessionWall : 0L, line.c_str());
      writeFile(g_data + "/live.txt", buf);
    }
  }

  // ---- gamescope's scaler (one setting for the whole Frame, so the value from before is always kept)
  std::string scalerNow() {
    XDisp* s = steam();
    uint32_t v;
    if (s && s->card(s->root, SCALER, v)) return std::to_string(v);
    return "none";
  }
  void setScaler(uint32_t v) {
    XDisp* s = steam();
    if (!s) return;
    if (!scalerOurs) {
      // The value from before: a note left by the old per-game helper (it may be running a game right now, with the
      // stretch already on) wins over what's set now.
      std::string note = readFile(SCALER_NOTE);
      if (note.empty()) note = readFile("/tmp/wide-mode-scaler.orig");
      while (!note.empty() && (note.back() == '\n' || note.back() == ' ')) note.pop_back();
      scalerOrig = note.empty() ? scalerNow() : note;
      writeFile(SCALER_NOTE, scalerOrig + "\n");
      scalerOurs = true;
    }
    uint32_t now;
    if (!s->card(s->root, SCALER, now) || now != v) s->setCard(SCALER, v);
  }
  void restoreScaler() {
    if (!scalerOurs) return;
    XDisp* s = steam();
    if (s) {
      if (scalerOrig == "none" || scalerOrig.empty()) s->remove(SCALER);
      else s->setCard(SCALER, (uint32_t)atol(scalerOrig.c_str()));
    }
    unlink(SCALER_NOTE);
    scalerOurs = false;
    logf("scaler put back (%s)", scalerOrig.c_str());
  }
  // A run that was cut off (power, crash) left the stretch on: put back the value from before it.
  void tidy() {
    const char* oldNote = "/tmp/wide-mode-scaler.orig";  // Wide Mode's name for the same note
    std::string o = readFile(SCALER_NOTE);
    if (o.empty()) o = readFile(oldNote);
    if (o.empty()) return;
    while (!o.empty() && (o.back() == '\n' || o.back() == ' ')) o.pop_back();
    if (!steam()) return;
    unlink(oldNote);
    scalerOrig = o;
    scalerOurs = true;
    logf("a run that was cut off left gamescope's scaler changed; putting back %s", o.c_str());
    restoreScaler();
  }

  // ---- the panel
  static std::string key(uint32_t a) { return "valve.steam.desktopgame." + std::to_string(a); }
  static vr::VROverlayHandle_t findPanel(uint32_t a) {
    vr::VROverlayHandle_t h = vr::k_ulOverlayHandleInvalid;
    if (vr::VROverlay()->FindOverlay(key(a).c_str(), &h) != vr::VROverlayError_None) return vr::k_ulOverlayHandleInvalid;
    vr::VRTextureBounds_t b{};
    if (vr::VROverlay()->GetOverlayTextureBounds(h, &b) != vr::VROverlayError_None) return vr::k_ulOverlayHandleInvalid;
    return h;
  }
  void shapePanel(float t) {
    if (panel == vr::k_ulOverlayHandleInvalid || base <= 0) return;
    setTexel = t;
    setWidth = widthFor(base, t);
    vr::VROverlay()->SetOverlayTexelAspect(panel, t);
    vr::VROverlay()->SetOverlayWidthInMeters(panel, setWidth);
  }

  void startSession(uint32_t a, vr::VROverlayHandle_t h) {
    app = a;
    panel = h;
    name = steamName(a);
    if (name.empty()) name = "Game " + std::to_string(a);
    float w = 0, t = 1;
    vr::VROverlay()->GetOverlayWidthInMeters(h, &w);
    vr::VROverlay()->GetOverlayTexelAspect(h, &t);
    if (t <= 0) t = 1;
    base = w / std::max(t, 1.f);  // already shaped (Fratio restarted mid-game): its normal width
    uint32_t tw = 0, th = 0;
    picAspect = R169;
    if (vr::VROverlay()->GetOverlayTextureSize(h, &tw, &th) == vr::VROverlayError_None && tw > 0 && th > 0)
      picAspect = (float)tw / th;
    setWidth = w;
    setTexel = t;
    look = Look::None;
    texel = 1;
    curW = curH = seenW = seenH = 0;
    isStreaming = false;
    missing = false;
    widthFixes = scalerFights = 0;
    bars = 0;
    lastStreamCheck = Clock::time_point{};
    sessionStart = Clock::now();
    sessionWall = time(nullptr);
    logf("%s (%u) is on screen: panel %.2f m wide, texel aspect %.3f, picture %ux%u", name.c_str(), a, w, t, tw, th);
    setLive("Looking at what it draws...");
  }
  void endSession(bool panelStillThere) {
    if (!app) return;
    // One line for the tab's "how did it look?" and for reports: appid, start, minutes, the size drawn, the screen.
    double mins = secs(sessionStart, Clock::now()) / 60;
    if (mins >= 1 && !isStreaming) {
      const char* lk = look == Look::Shaped ? "shaped" : look == Look::Inside ? "16:9 inside" : "normal";
      if (FILE* f = fopen((g_data + "/sessions.txt").c_str(), "a")) {
        fprintf(f, "%u\t%ld\t%.1f\t%s\t%s\n", app, (long)sessionWall, mins,
                curW ? (std::to_string(curW) + "x" + std::to_string(curH)).c_str() : "", lk);
        fclose(f);
      }
    }
    if (panelStillThere && findPanel(app) != vr::k_ulOverlayHandleInvalid && look != Look::Normal) shapePanel(1.f);
    restoreScaler();
    logf("%s: done", name.c_str());
    app = 0;
    name.clear();
    panel = vr::k_ulOverlayHandleInvalid;
    look = Look::None;
    curW = curH = 0;
  }

  void apply(Look want, float t) {
    if (want == Look::Shaped) {
      setScaler(SCALER_STRETCH);
      shapePanel(t);
    } else if (want == Look::Inside) {
      setScaler(SCALER_FILL);  // zooms in on the 16:9 part in the middle, so the black sides are cut away
      shapePanel(1.f);
    } else {
      restoreScaler();
      shapePanel(1.f);
    }
    look = want;
    texel = want == Look::Shaped ? t : 1.f;
  }

  void describe() {
    std::string sz = std::to_string(curW) + "x" + std::to_string(curH);
    std::string sh = shapeName(curW, curH);
    if (look == Look::Shaped)
      setLive("Draws " + sz + ", so the screen is " + sh + ".", true);
    else if (look == Look::Inside)
      setLive("Draws 16:9 with black sides inside " + sz + ", so the screen stays 16:9.", false, true);
    else if (sh == "16:9")
      setLive("Draws " + sz + " (16:9): normal screen.");
    else
      setLive("Draws " + sz + ".");
  }

  void decide() {
    float t = (float)curW / curH / picAspect;
    Look want;
    if (isNormal(t)) want = Look::Normal;
    else if (learned.insideSessions(app, curW, curH) >= 2) want = Look::Inside;
    else want = Look::Shaped;
    if (want != look || (want == Look::Shaped && std::fabs(t - texel) > 0.005f)) {
      apply(want, t);
      logf("%s draws %dx%d (%s, %s): %s", name.c_str(), curW, curH, shapeName(curW, curH).c_str(), how.c_str(),
           want == Look::Shaped ? ("screen shaped, texel aspect " + std::to_string(t)).c_str()
           : want == Look::Inside ? "it drew 16:9 inside it before, so the screen stays 16:9"
                                  : "normal screen");
    }
    sizeSince = Clock::now();
    nextLook = sizeSince + std::chrono::seconds(4);
    bars = 0;
    describe();
  }

  // Keep what Fratio set: Steam may set the scaler again when focus changes, and theater mode may set the width.
  void reassert() {
    if (panel == vr::k_ulOverlayHandleInvalid || look == Look::None) return;
    if (look != Look::Normal) {
      XDisp* s = steam();
      uint32_t v = 0, want = look == Look::Shaped ? SCALER_STRETCH : SCALER_FILL;
      if (s && (!s->card(s->root, SCALER, v) || v != want)) {
        if (++scalerFights <= 5 || scalerFights % 100 == 0)
          logf("gamescope's scaler was changed to %u by something else (time %d); setting it again", v, scalerFights);
        s->setCard(SCALER, want);
      }
    }
    float t = 0, w = 0;
    if (vr::VROverlay()->GetOverlayTexelAspect(panel, &t) == vr::VROverlayError_None && std::fabs(t - setTexel) > 0.01f) {
      vr::VROverlay()->SetOverlayTexelAspect(panel, setTexel);
      logf("texel aspect was reset to %.3f; set %.3f again", t, setTexel);
    }
    if (vr::VROverlay()->GetOverlayWidthInMeters(panel, &w) == vr::VROverlayError_None && setWidth > 0 &&
        std::fabs(w / setWidth - 1) > 0.005f) {
      // The screen was resized (theater mode's size): take that as the new normal width.
      auto now = Clock::now();
      if (secs(widthFixWindow, now) > 60) { widthFixWindow = now; widthFixes = 0; }
      if (++widthFixes <= 6) {
        base = w;
        setWidth = widthFor(base, setTexel);
        vr::VROverlay()->SetOverlayWidthInMeters(panel, setWidth);
        logf("screen resized to %.2f m: keeping the shape, now %.2f m wide", w, setWidth);
      } else if (widthFixes == 7) {
        logf("the screen's width keeps being changed; leaving it alone for a minute");
      }
    }
  }

  // While a game is shaped and Fratio hasn't learned yet whether it really draws that shape, look every few seconds
  // in its first four minutes at that size. Black sides on and off for 30 s and more: it draws 16:9 inside, keep it
  // normal. Any picture in the sides: it fills, stop looking.
  void lookAtPicture() {
    Seen s;
    std::string note;
    if (lookJob.take(s, note)) {
      static bool saidNoPicture = false;
      if (note.rfind("no picture", 0) == 0 && !saidNoPicture) {
        saidNoPicture = true;
        logf("couldn't look at the picture: %s (%s)", note.c_str(), seenName(s));
      }
      if (look != Look::Shaped) return;
      auto now = Clock::now();
      if (s == Seen::Fills) {
        learned.m[Learned::key(app, curW, curH)] = "fills";
        learned.save();
        logf("%s: picture reaches the edges at %dx%d, it really draws %s", name.c_str(), curW, curH,
             shapeName(curW, curH).c_str());
      } else if (s == Seen::Bars) {
        if (bars++ == 0) firstBars = now;
        if (bars >= 5 && secs(firstBars, now) >= 30) {
          int n = learned.insideSessions(app, curW, curH) + 1;
          learned.m[Learned::key(app, curW, curH)] = "inside " + std::to_string(n);
          learned.save();
          logf("%s: black sides in %d looks over %.0f s: it draws 16:9 inside %dx%d (session %d)", name.c_str(), bars,
               secs(firstBars, now), curW, curH, n);
          apply(Look::Inside, 1.f);
          describe();
        }
      }
      return;
    }
    if (look != Look::Shaped || lookJob.busy) return;
    if (learned.get(app, curW, curH) == "fills") return;
    auto now = Clock::now();
    if (now < nextLook || secs(sizeSince, now) > 240) return;
    XDisp* st = steam();
    uint32_t f = 0;
    if (!st) return;
    if (st->card(st->root, "GAMESCOPE_FOCUSED_APP", f) && f != app) return;  // only while it's the one on screen
    nextLook = now + std::chrono::seconds(8);
    lookJob.start((float)curW / curH / R169);  // the part of the picture a 16:9 game drawn inside would take
  }

  void tick() {
    if (!master) {
      if (app) endSession(true);
      setLive("Fratio is off: every game has the normal 16:9 screen.");
      return;
    }
    XDisp* s = steam();
    if (!s) {
      if (app) endSession(true);
      setLive("No game on the Frame's screen.");
      return;
    }
    uint32_t focused = 0;
    s->card(s->root, "GAMESCOPE_FOCUSED_APP", focused);
    if (!focused && !app) {
      // Nothing has focus while nobody wears the headset (the game's screen isn't shown), but gamescope still lists
      // the apps that could take it: the game is one of them (769 is Steam itself).
      for (uint32_t a : s->cards(s->root, "GAMESCOPE_FOCUSABLE_APPS"))
        if (a && a != 769 && findPanel(a) != vr::k_ulOverlayHandleInvalid) { focused = a; break; }
    }
    if (focused && focused != app) {
      // A different game (or app) with its own screen came to the front. Steam's own menus have no game screen, so
      // they don't count: the game behind them keeps its shape.
      vr::VROverlayHandle_t h = findPanel(focused);
      if (h != vr::k_ulOverlayHandleInvalid) {
        endSession(true);
        startSession(focused, h);
      }
    }
    if (!app) {
      setLive("No game on the Frame's screen.");
      return;
    }
    vr::VROverlayHandle_t h = findPanel(app);
    auto now = Clock::now();
    if (h == vr::k_ulOverlayHandleInvalid) {
      if (!missing) { missing = true; panelMissing = now; }
      if (secs(panelMissing, now) > 3) endSession(false);
      return;
    }
    missing = false;
    panel = h;
    if (secs(lastStreamCheck, now) > 5) {
      lastStreamCheck = now;
      bool st = streaming();
      if (st != isStreaming) {
        isStreaming = st;
        if (st) {
          logf("%s is streamed from a PC: left alone", name.c_str());
          if (look != Look::Normal && look != Look::None) apply(Look::Normal, 1.f);
          look = Look::None;
        }
      }
    }
    if (isStreaming) {
      setLive("Streamed from a PC: it already comes in your PC screen's shape, so Fratio leaves it alone.");
      return;
    }
    WinFound wf = findGameWindow(ds, steamIdx, app);
    if (wf.w > 0) {
      if (wf.w != seenW || wf.h != seenH) {
        seenW = wf.w;
        seenH = wf.h;
        seenSince = now;
        how = wf.how;
      }
      if ((seenW != curW || seenH != curH) && secs(seenSince, now) >= 1.0) {
        curW = seenW;
        curH = seenH;
        decide();
      }
    } else if (!curW) {
      setLive("Waiting for the game's picture...");
    }
    reassert();
    lookAtPicture();
  }
};

// ------------------------------------------------------------------------------------------------ the tab's model
struct SizeOpt { std::string shape, state; };  // state: works | untested | no
struct GameRow {
  long id = 0;
  std::string name, cur, choice, text, credits;
  bool installed = false, running = false, ready = false;
  std::vector<SizeOpt> sizes;
  std::map<std::string, std::string> community;  // shape -> everyone's reports in one line
  std::string mine;                                // this Frame's last report
};
struct Model {
  bool loaded = false, master = true;
  std::string defShape = "16:9";  // "Every game": the shape for every game that can do it
  int defCount = 0;               // how many games here take it
  long askId = 0;                 // the last game played a while with no report since
  std::string askName, askShape;
  std::vector<GameRow> games;
  std::vector<std::string> log;
};

// Reads fratio.py's lines. Returns the message for the person (msg or error lines), sets isErr.
static std::string parse(const std::string& outText, Model& m, bool& isErr) {
  std::string msg;
  isErr = false;
  Model n;
  bool sawStatus = false, sawLog = false;
  for (auto& line : split(outText, '\n')) {
    auto f = split(line, '\t');
    if (f.empty()) continue;
    if (f[0] == "master" && f.size() >= 2) {
      n.master = f[1] == "on";
      sawStatus = true;
    } else if (f[0] == "default" && f.size() >= 3) {
      n.defShape = f[1];
      n.defCount = atoi(f[2].c_str());
    } else if (f[0] == "game" && f.size() >= 10) {
      GameRow g;
      g.id = atol(f[1].c_str());
      g.name = f[2];
      g.installed = f[3] == "1";
      g.running = f[4] == "1";
      g.ready = f[5] == "1";
      g.cur = f[6];
      g.choice = f[7];
      g.text = f[8];
      g.credits = f[9];
      n.games.push_back(g);
    } else if (f[0] == "size" && f.size() >= 4) {
      for (auto& g : n.games)
        if (g.id == atol(f[1].c_str())) g.sizes.push_back({f[2], f[3]});
    } else if (f[0] == "community" && f.size() >= 4) {
      for (auto& g : n.games)
        if (g.id == atol(f[1].c_str())) g.community[f[2]] = f[3];
    } else if (f[0] == "mine" && f.size() >= 4) {
      for (auto& g : n.games)
        if (g.id == atol(f[1].c_str())) g.mine = f[3];
    } else if (f[0] == "ask" && f.size() >= 4) {
      n.askId = atol(f[1].c_str());
      n.askName = f[2];
      n.askShape = f[3];
    } else if (f[0] == "msg" && f.size() >= 2) {
      msg = f[1];
    } else if (f[0] == "error" && f.size() >= 2) {
      msg = f[1];
      isErr = true;
    } else if (f[0] == "log" && f.size() >= 2) {
      sawLog = true;
      n.log.push_back(f[1]);
    }
  }
  if (sawStatus) {
    m.master = n.master;
    m.defShape = n.defShape;
    m.defCount = n.defCount;
    m.askId = n.askId;
    m.askName = n.askName;
    m.askShape = n.askShape;
    m.games = n.games;
    m.loaded = true;
  }
  if (sawLog) m.log = n.log;
  if (!sawStatus && !sawLog && msg.empty() && !outText.empty()) {
    msg = "The helper said something unexpected. Details are in the log.";
    isErr = true;
  }
  return msg;
}

static std::string shellQuote(const std::string& s) {
  std::string o = "'";
  for (char c : s) o += c == '\'' ? std::string("'\\''") : std::string(1, c);
  return o + "'";
}

static std::string runHelper(const std::string& args) {
  std::string cmd = "python3 -I " + shellQuote(g_appDir + "/fratio.py") + " " + args + " 2>>" +
                    shellQuote(g_data + "/helper-errors.txt");
  std::string out;
  FILE* p = popen(cmd.c_str(), "r");
  if (!p) return "error\tCouldn't start the helper (python3).";
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, p)) > 0) out.append(buf, n);
  int rc = pclose(p);
  if (out.empty() && rc != 0) out = "error\tThe helper stopped with an error. Details are in the log.";
  return out;
}

struct Job {
  std::mutex mu;
  std::thread th;
  std::atomic<bool> busy{false}, done{false};
  std::string result, what;
  long gameId = 0;
  void start(const std::string& args, const std::string& label, long id) {
    if (busy) return;
    if (th.joinable()) th.join();
    busy = true;
    done = false;
    what = label;
    gameId = id;
    th = std::thread([this, args] {
      std::string r = runHelper(args);
      std::lock_guard<std::mutex> l(mu);
      result = r;
      done = true;
    });
  }
  bool take(std::string& out) {
    if (!done) return false;
    std::lock_guard<std::mutex> l(mu);
    out = result;
    done = false;
    busy = false;
    if (th.joinable()) th.join();
    return true;
  }
  void finish() {
    if (th.joinable()) th.join();
  }
};

// ------------------------------------------------------------------------------------------------------ drawing
struct RGB { double r, g, b; };
static RGB hex(unsigned v) { return {((v >> 16) & 255) / 255.0, ((v >> 8) & 255) / 255.0, (v & 255) / 255.0}; }
// The look: near-black panels, thin soft borders, purple for the active choice, cyan for news.
static const RGB BG = hex(0x0c0d11), PANEL = hex(0x15161c), PANEL2 = hex(0x1b1c24), BORDER = hex(0x2c2e39),
                 TEXT = hex(0xeceef4), DIM = hex(0x9a9db0), FAINT = hex(0x5a5d6c), ACCENT = hex(0x7c6cf8),
                 ACCENT_DARK = hex(0x3a3470), CYAN = hex(0x3cc8e4), WARN = hex(0xf0a050), GOOD = hex(0x6fd39a);

static void rrect(cairo_t* cr, double x, double y, double w, double h, double r) {
  cairo_new_sub_path(cr);
  cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
  cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
  cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
  cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
  cairo_close_path(cr);
}
static void fill(cairo_t* cr, RGB c, double a = 1) { cairo_set_source_rgba(cr, c.r, c.g, c.b, a); }
static void box(cairo_t* cr, double x, double y, double w, double h, double r, RGB bg, RGB border, double bw = 2) {
  rrect(cr, x, y, w, h, r);
  fill(cr, bg);
  cairo_fill_preserve(cr);
  fill(cr, border);
  cairo_set_line_width(cr, bw);
  cairo_stroke(cr);
}
// Text with Pango. align 0 left, 1 centre, 2 right (x is the left edge, the centre or the right edge).
struct Inked { std::string s; double x, y, w, h; bool cut; };   // where a text's letters really are
struct Boxed { Inked t; double x, y, w, h; };                   // a text that must stay inside this box
static std::vector<Inked>* g_inked = nullptr;                   // the layout check collects every text drawn here
static std::vector<Boxed>* g_boxed = nullptr;
static double text(cairo_t* cr, const std::string& s, double x, double y, double px, bool bold, RGB c,
                   double maxw = -1, int align = 0, int maxLines = 1, bool mono = false) {
  PangoLayout* l = pango_cairo_create_layout(cr);
  PangoFontDescription* fd = pango_font_description_from_string(mono ? "Noto Sans Mono" : "Noto Sans");
  pango_font_description_set_absolute_size(fd, px * PANGO_SCALE);
  pango_font_description_set_weight(fd, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
  pango_layout_set_font_description(l, fd);
  if (maxw > 0) {
    pango_layout_set_width(l, (int)(maxw * PANGO_SCALE));
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    pango_layout_set_height(l, -maxLines);
  }
  pango_layout_set_text(l, s.c_str(), -1);
  int w, h;
  pango_layout_get_pixel_size(l, &w, &h);
  double dx = x;
  if (align == 1) dx = x - w / 2.0;
  if (align == 2) dx = x - w;
  if (maxw > 0 && align == 1) {
    pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
    dx = x - maxw / 2;
  }
  if (g_inked && !s.empty()) {
    PangoRectangle ink;
    pango_layout_get_pixel_extents(l, &ink, nullptr);
    double x0, y0, x1, y1;   // only the part that shows (the list and the log are clipped)
    cairo_clip_extents(cr, &x0, &y0, &x1, &y1);
    Inked t{s, std::max(x0, dx + ink.x), std::max(y0, y + ink.y), 0, 0, pango_layout_is_ellipsized(l) != 0};
    t.w = std::min(x1, dx + ink.x + ink.width) - t.x;
    t.h = std::min(y1, y + ink.y + ink.height) - t.y;
    if (t.w > 0 && t.h > 0) g_inked->push_back(t);
  }
  fill(cr, c);
  cairo_move_to(cr, dx, y);
  pango_cairo_show_layout(cr, l);
  cairo_new_path(cr);  // nothing left on the pen for the next shape (the FrameGrab stray-line trap)
  pango_font_description_free(fd);
  g_object_unref(l);
  return h;
}
static double textWidth(cairo_t* cr, const std::string& s, double px, bool bold) {
  PangoLayout* l = pango_cairo_create_layout(cr);
  PangoFontDescription* fd = pango_font_description_from_string("Noto Sans");
  pango_font_description_set_absolute_size(fd, px * PANGO_SCALE);
  pango_font_description_set_weight(fd, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
  pango_layout_set_font_description(l, fd);
  pango_layout_set_text(l, s.c_str(), -1);
  int w, h;
  pango_layout_get_pixel_size(l, &w, &h);
  pango_font_description_free(fd);
  g_object_unref(l);
  return w;
}

// A text that has to fit in a box, whatever it says: centred (or left, with a margin), in the size asked for, smaller
// if it's too long (down to 70%), and only then cut short with dots.
static void label(cairo_t* cr, const std::string& s, double x, double y, double w, double h, double px, bool bold, RGB c,
                  int align = 1, double pad = 10) {
  double room = w - 2 * pad, tw = textWidth(cr, s, px, bold);
  if (tw > room) px = std::max(px * 0.7, std::floor(px * room / tw * 2) / 2 - 0.5);
  size_t n = g_inked ? g_inked->size() : 0;
  text(cr, s, align == 1 ? x + w / 2 : x + pad, y + h / 2 - px * 0.68, px, bold, c, room, align);
  if (g_inked && g_boxed && g_inked->size() > n) g_boxed->push_back({g_inked->back(), x, y, w, h});
}

// Fratio's mark: a 16:9 screen growing into a wider one and a taller one.
static void drawMark(cairo_t* cr, double cx, double cy, double s, double alpha = 1) {
  rrect(cr, cx - s * 0.5, cy - s * 0.17, s, s * 0.34, s * 0.04);  // 32:9-ish
  fill(cr, ACCENT, alpha);
  cairo_fill(cr);
  rrect(cr, cx - s * 0.18, cy - s * 0.22, s * 0.36, s * 0.44, s * 0.03);  // taller
  fill(cr, ACCENT_DARK, alpha);
  cairo_fill(cr);
  rrect(cr, cx - s * 0.18, cy - s * 0.1, s * 0.36, s * 0.2, s * 0.025);  // 16:9 inside
  fill(cr, TEXT, 0.9 * alpha);
  cairo_fill(cr);
}

enum Kind { HIT_MASTER, HIT_SEG, HIT_DETAILS, HIT_PANEL, HIT_DEFAULT, HIT_REPORT, HIT_ASK, HIT_RSHAPE, HIT_RCHIP,
            HIT_RSEND, HIT_RCANCEL, HIT_INDEX, HIT_RESTART, HIT_CLOSE, HIT_CYES, HIT_CRESTART, HIT_CNO };

// The list of games and its alphabet strip (like an iPhone's), on the 1920x1080 page.
static const double LIST_TOP = 396, LIST_BOTTOM = 966, CARD_H = 128, CARD_GAP = 10;
static const double CARD_RIGHT = 1816;              // the cards end here, leaving room for the strip
static const double INDEX_X = 1826, INDEX_W = 90;   // the strip, right of the cards
static const char* LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ#";
static const int NLET = 27;

// The report's questions: Fratio's word for each answer (fratio.py ANSWERS) and the button's text.
static const int NQ = 4;
static const char* Q_TITLE[NQ] = {"The picture", "How it ran", "Menus and HUD", "Controller, quit"};
static const char* Q_KEY[NQ][5] = {{"right", "bars", "stretched", "cut", "nostart"},
                                    {"smooth", "ok", "choppy", "unplayable", nullptr},
                                    {"fine", "edges", "cut", "skip", nullptr},
                                    {"yes", "no", "skip", nullptr, nullptr}};
static const char* Q_TEXT[NQ][5] = {{"Looks right", "Black bars", "Stretched", "Cut off", "Didn't start"},
                                     {"Smooth", "OK", "Choppy", "Unplayable", nullptr},
                                     {"Fine", "Off the edges", "Cut off", "Didn't look", nullptr},
                                     {"Worked", "Didn't work", "Didn't try", nullptr, nullptr}};
struct Hit { Kind kind; int row, col; double x, y, w, h; };

struct UI {
  Model m;
  Job job;
  Live live;
  bool details = false;
  bool reporting = false;   // the Report panel is open
  bool closing = false;     // the "Close Fratio?" question is open
  enum Leave { STAY, QUIT, RESTART } leave = STAY;   // what the person asked for: the main loop does it
  long rId = 0;
  std::string rName, rShape;
  int rAns[NQ] = {-1, -1, -1, -1};
  int hoverKind = -1, hoverRow = -1, hoverCol = -1;
  std::string msg = "Looking for your games...";
  bool msgErr = false;
  double scroll = 0, maxScroll = 0;
  double scrollTarget = 0;  // where the list glides to (thumbstick, fling, a letter)
  bool pressed = false, dragging = false, scrubbing = false;  // trigger held; dragging the list; on the strip
  double pressY = 0, pressScroll = 0, lastDragY = 0, dragVel = 0;  // dragVel: pointer speed, page pixels a second
  Clock::time_point lastDragT{};
  double indexY = -1;  // the pointer's height on the alphabet strip (-1: not on it)
  std::vector<Hit> hits;

  static const std::vector<std::string>& shapes() {
    static std::vector<std::string> s = {"16:9", "16:10", "21:9", "32:9"};
    return s;
  }
  // A to Z like an iPhone's library: a leading "The" doesn't count, and names that don't start with a letter go
  // under # at the end.
  static std::string sortKey(const std::string& n) {
    std::string k;
    for (char c : n) k += (char)tolower((unsigned char)c);
    if (k.rfind("the ", 0) == 0) k = k.substr(4);
    return k;
  }
  static char letterOf(const std::string& n) {
    std::string k = sortKey(n);
    return !k.empty() && k[0] >= 'a' && k[0] <= 'z' ? (char)toupper(k[0]) : '#';
  }
  static int letterIndex(char c) { return c == '#' ? NLET - 1 : c - 'A'; }
  std::vector<int> installed() const {
    std::vector<int> v;
    for (size_t i = 0; i < m.games.size(); i++)
      if (m.games[i].installed) v.push_back((int)i);
    std::stable_sort(v.begin(), v.end(), [&](int a, int b) {
      int la = letterIndex(letterOf(m.games[a].name)), lb = letterIndex(letterOf(m.games[b].name));
      if (la != lb) return la < lb;
      return sortKey(m.games[a].name) < sortKey(m.games[b].name);
    });
    return v;
  }
  double clampScroll(double v) const { return std::max(0.0, std::min(maxScroll, v)); }
  // The letter under a height on the strip, and gliding the list to the first game with it (or the next letter).
  int letterAtY(double y) const {
    int i = (int)((y - LIST_TOP) / ((LIST_BOTTOM - LIST_TOP) / NLET));
    return std::max(0, std::min(NLET - 1, i));
  }
  void jumpToLetter(int li) {
    auto inst = installed();
    for (size_t i = 0; i < inst.size(); i++)
      if (letterIndex(letterOf(m.games[inst[i]].name)) >= li) {
        scrollTarget = clampScroll(i * (CARD_H + CARD_GAP));
        return;
      }
    scrollTarget = maxScroll;
  }
  std::string stateOf(const GameRow& g, const std::string& sh) const {
    for (auto& s : g.sizes)
      if (s.shape == sh) return s.state;
    return sh == "16:9" ? "works" : "no";
  }
  std::string picked(const GameRow& g) const { return m.master ? g.cur : g.choice; }
  bool segEnabled(const GameRow& g, int c) const {
    if (!m.master || !g.installed || g.running || job.busy) return false;
    const std::string& sh = shapes()[c];
    if (!g.ready && sh != "16:9") return false;
    return stateOf(g, sh) != "no";
  }

  void openReport(long id, const std::string& name, const std::string& shape) {
    reporting = true;
    rId = id;
    rName = name;
    rShape = shape.empty() || shape == "?" ? "16:9" : shape;
    for (int q = 0; q < NQ; q++) rAns[q] = -1;
  }

  bool panel() const { return details || reporting || closing; }
  void activate(const Hit& h) {
    if (closing) {
      if (h.kind == HIT_CYES) leave = QUIT;
      else if (h.kind == HIT_CRESTART) leave = RESTART;
      else if (h.kind != HIT_PANEL) closing = false;
      return;
    }
    if (details) {
      if (h.kind != HIT_PANEL) details = false;
      return;
    }
    if (reporting) {
      if (h.kind == HIT_RSHAPE) rShape = shapes()[h.col];
      else if (h.kind == HIT_RCHIP) rAns[h.row] = rAns[h.row] == h.col ? -1 : h.col;
      else if (h.kind == HIT_RCANCEL) reporting = false;
      else if (h.kind == HIT_RSEND) {
        if (rAns[0] < 0 || rAns[1] < 0) {
          msg = "Pick how the picture looked and how it ran first.";
          msgErr = true;
          return;
        }
        if (job.busy && job.what != "status") {
          msg = "One moment, still working on the last change.";
          msgErr = false;
          return;
        }
        if (job.busy) {
          std::string out;
          while (!job.take(out)) usleep(20000);
          bool e;
          parse(out, m, e);
        }
        std::string args = "report " + std::to_string(rId) + " " + rShape;
        for (int q = 0; q < NQ; q++) args += std::string(" ") + (rAns[q] >= 0 ? Q_KEY[q][rAns[q]] : "skip");
        msg = "Sending your report for " + rName + "...";
        msgErr = false;
        job.start(args, "report", rId);
        reporting = false;
      }
      return;  // anything else (the panel itself) does nothing while it's open
    }
    if (h.kind == HIT_CLOSE) {
      closing = true;
      return;
    }
    if (h.kind == HIT_RESTART) {
      leave = RESTART;
      return;
    }
    if (h.kind == HIT_ASK) {
      openReport(m.askId, m.askName, m.askShape);
      return;
    }
    if (h.kind == HIT_REPORT) {
      if (h.row < 0) {  // Now playing
        std::string sh = "16:9";
        for (auto& g : m.games)
          if (g.id == (long)live.app) sh = g.cur;
        openReport(live.app, live.name, sh);
      } else {
        auto inst = installed();
        if (h.row < (int)inst.size()) {
          const GameRow& g = m.games[inst[h.row]];
          openReport(g.id, g.name, g.cur);
        }
      }
      return;
    }
    if (h.kind == HIT_INDEX) return;  // the strip works on press and drag (main loop)
    if (job.busy && job.what != "status") {
      msg = "One moment, still working on the last change.";
      msgErr = false;
      return;
    }
    if (job.busy) {  // a background refresh: wait for it, it is quick
      std::string out;
      while (!job.take(out)) usleep(20000);
      bool e;
      parse(out, m, e);
    }
    if (h.kind == HIT_MASTER) {
      bool turnOn = !m.master;
      msg = turnOn ? "Turning Fratio on: putting your picked shapes back..."
                   : "Turning Fratio off: putting every game back to normal 16:9...";
      msgErr = false;
      job.start(std::string("master ") + (turnOn ? "on" : "off"), "master", 0);
      return;
    }
    if (h.kind == HIT_DETAILS) {
      details = true;
      job.start("log 60", "log", 0);
      return;
    }
    if (h.kind == HIT_DEFAULT) {
      const std::string& sh = shapes()[h.col];
      if (!m.master) {
        msg = "Fratio is off. Turn it on at the top first.";
        msgErr = true;
      } else if (m.defShape == sh) {
        msg = "Every game is already " + sh + ".";
        msgErr = false;
      } else {
        msg = sh == "16:9" ? "Putting every game back to normal 16:9..."
                           : "Giving " + sh + " to every game that can do it. With many games this takes a minute...";
        msgErr = false;
        job.start("default " + sh, "default", -1);
      }
      return;
    }
    if (h.kind != HIT_SEG) return;
    auto inst = installed();
    if (h.row < 0 || h.row >= (int)inst.size()) return;
    GameRow& g = m.games[inst[h.row]];
    const std::string& sh = shapes()[h.col];
    if (!m.master) {
      msg = "Fratio is off. Turn it on at the top first.";
      msgErr = true;
      return;
    }
    if (g.running) {
      msg = g.name + " is running. Its screen already follows what it draws; a new size is used when it next starts. "
            "Close it first (Steam button, then Exit game) to change it.";
      msgErr = true;
      return;
    }
    if (!segEnabled(g, h.col)) {
      msg = stateOf(g, sh) == "no" ? g.name + " can't do " + sh + " yet." : g.text;
      msgErr = true;
      return;
    }
    if (g.cur == sh) {
      msg = g.name + " is already " + sh + ".";
      msgErr = false;
      return;
    }
    msg = sh == "16:9" ? "Putting " + g.name + " back to normal 16:9..." : "Setting " + g.name + " to " + sh + "...";
    msgErr = false;
    job.start("set " + std::to_string(g.id) + " " + sh, "set", g.id);
  }

  void drawPicker(cairo_t* cr, const GameRow& g, int row, double sx, double sy, double sw, double sh, bool live_) {
    for (int c = 0; c < 4; c++) {
      const std::string& shape = shapes()[c];
      std::string state = stateOf(g, shape);
      bool en = segEnabled(g, c);
      bool sel = picked(g) == shape;
      double x = sx + c * sw;
      cairo_save(cr);
      rrect(cr, sx, sy, 4 * sw, sh, 10);
      cairo_clip(cr);
      cairo_rectangle(cr, x, sy, sw, sh);
      fill(cr, sel ? (m.master && !g.running ? ACCENT : ACCENT_DARK) : PANEL2);
      cairo_fill(cr);
      if (!panel() && hoverKind == HIT_SEG && hoverRow == row && hoverCol == c && en && !sel) {
        cairo_rectangle(cr, x, sy, sw, sh);
        fill(cr, TEXT, 0.07);
        cairo_fill(cr);
      }
      cairo_restore(cr);
      if (c > 0) {
        cairo_move_to(cr, x, sy);
        cairo_line_to(cr, x, sy + sh);
        fill(cr, BORDER);
        cairo_set_line_width(cr, 2);
        cairo_stroke(cr);
      }
      RGB lc = (en || sel) ? TEXT : FAINT;
      text(cr, shape, x + sw / 2, sy + sh * 0.14, sh * 0.36, true, lc, -1, 1);
      std::string sub = shape == "16:9" ? "normal" : state == "works" ? "tested" : state == "untested" ? "untested"
                      : state == "try" ? "try" : "not yet";
      RGB subc = sel ? TEXT : state == "untested" ? WARN : state == "no" ? FAINT : DIM;
      text(cr, sub, x + sw / 2, sy + sh * 0.6, sh * 0.22, false, (en || sel) ? subc : FAINT, -1, 1);
      if (!live_) hits.push_back({HIT_SEG, row, c, x, sy, sw, sh});
    }
    rrect(cr, sx, sy, 4 * sw, sh, 10);
    fill(cr, BORDER);
    cairo_set_line_width(cr, 2);
    cairo_stroke(cr);
  }

  void draw(cairo_t* cr) {
    hits.clear();
    fill(cr, BG);
    cairo_paint(cr);

    // Title, version tag, the shapes in one line
    drawMark(cr, 118, 88, 96);
    text(cr, "Fratio", 186, 40, 60, true, TEXT);
    double tw = textWidth(cr, "Fratio", 60, true);
    box(cr, 186 + tw + 18, 62, 92, 40, 6, PANEL2, BORDER, 1.5);
    label(cr, std::string("v") + VERSION, 186 + tw + 18, 62, 92, 40, 22, false, DIM, 1, 6);
    label(cr, "The Frame's screen, shaped to your game. 16:10 is the Steam Deck's shape.", 186, 112, 930, 46, 27, false, DIM,
          0, 0);

    // Fratio itself: start it again, or close it (SteamVR's own close button under the tab does the same)
    for (int i = 0; i < 2; i++) {
      double bx = 1136, by = 34 + i * 60, bw = 170, bh = 52;
      Kind k = i ? HIT_CLOSE : HIT_RESTART;
      bool hv = !panel() && hoverKind == k;
      box(cr, bx, by, bw, bh, 10, hv ? PANEL : PANEL2, hv ? ACCENT : BORDER, 2);
      label(cr, i ? "Close" : "Restart", bx, by, bw, bh, 25, false, TEXT);
      hits.push_back({k, 0, 0, bx, by, bw, bh});
    }

    // Master switch
    double mx = 1330, my = 34, mw = 520, mh = 112;
    bool hm = !panel() && hoverKind == HIT_MASTER;
    box(cr, mx, my, mw, mh, 12, hm ? PANEL2 : PANEL, BORDER, 2);
    text(cr, "Fratio", mx + 30, my + 18, 34, true, TEXT);
    label(cr, m.master ? "On: screens follow your games" : "Off: every game is normal", mx + 30, my + 58, 300, 40, 22,
          false, m.master ? CYAN : DIM, 0, 0);
    double px = mx + mw - 30 - 150, py = my + 28, pw = 150, ph = 56;
    rrect(cr, px, py, pw, ph, ph / 2);
    fill(cr, m.master ? ACCENT : FAINT);
    cairo_fill(cr);
    double kx = m.master ? px + pw - ph / 2 : px + ph / 2;
    cairo_arc(cr, kx, py + ph / 2, ph / 2 - 6, 0, 2 * M_PI);
    fill(cr, TEXT);
    cairo_fill(cr);
    text(cr, m.master ? "ON" : "OFF", m.master ? px + 52 : px + pw - 50, py + 10, 26, true, m.master ? TEXT : BG, -1, 1);
    hits.push_back({HIT_MASTER, 0, 0, mx, my, mw, mh});

    // Now playing: what the screen follower sees, live
    double ny = 176, nh = 156, nw = 1060;
    box(cr, 70, ny, nw, nh, 12, PANEL, live.good ? ACCENT_DARK : BORDER, 2);
    text(cr, "NOW PLAYING", 104, ny + 18, 20, true, FAINT);
    if (live.app) {
      text(cr, live.name, 104, ny + 44, 38, true, TEXT, 560);
      {
        double bx = 690, by = ny + 40, bw = 150, bh = 52;
        bool hv = !panel() && hoverKind == HIT_REPORT && hoverRow == -1;
        box(cr, bx, by, bw, bh, 10, hv ? PANEL : PANEL2, BORDER, 1.5);
        label(cr, "Report", bx, by, bw, bh, 24, false, TEXT);
        hits.push_back({HIT_REPORT, -1, 0, bx, by, bw, bh});
      }
      text(cr, live.line, 104, ny + (textWidth(cr, live.line, 23, false) > 740 ? 91 : 96), textWidth(cr, live.line, 23, false) > 740 ? 21 : 23, false, live.warn ? WARN : live.good ? CYAN : DIM, 740, 0,
           textWidth(cr, live.line, 23, false) > 740 ? 2 : 1);
      // the screen's shape now, drawn to scale
      double fw = 1, fh = 1;
      if (live.w > 0 && live.h > 0 && live.good) {
        double r = (double)live.w / live.h;
        fw = r >= R169 ? r / R169 : 1;
        fh = r >= R169 ? 1 : R169 / r;
      }
      double unitW = 110, unitH = unitW / R169, cx = 70 + nw - 150, cy = ny + nh / 2 + 6;
      double w = std::min(260.0, unitW * fw), h = std::min(120.0, unitH * fh);
      rrect(cr, cx - w / 2, cy - h / 2, w, h, 6);
      fill(cr, live.good ? ACCENT : PANEL2);
      cairo_fill(cr);
      rrect(cr, cx - unitW / 2, cy - unitH / 2, unitW, unitH, 4);
      fill(cr, TEXT, 0.12);
      cairo_fill(cr);
      if (live.w > 0)
        text(cr, live.good ? shapeName(live.w, live.h) : std::string("16:9"), cx, cy - 16, 26, true, TEXT, -1, 1);
    } else {
      text(cr, live.line.empty() ? std::string("No game on the Frame's screen.") : live.line, 104, ny + 54, 30, false,
           DIM, 980);
      text(cr, "Start a game: its screen takes the shape of what it draws.", 104, ny + 100, 23, false, FAINT, 980);
    }

    // Every game: one shape for every game with reason to think it can do it
    double ex = 1150, ew = 700;
    box(cr, ex, ny, ew, nh, 12, PANEL, m.defShape != "16:9" && m.master ? ACCENT_DARK : BORDER, 2);
    text(cr, "EVERY GAME", ex + 30, ny + 18, 20, true, FAINT);
    std::string sub = m.defShape == "16:9" ? std::string("One shape for all games that can do it.")
                                           : m.defShape + " for " + std::to_string(m.defCount) + " of your games.";
    text(cr, sub, ex + 210, ny + 16, 21, false, m.defShape == "16:9" ? DIM : CYAN, ew - 236);
    {
      double sw = 160, sh = 78, sx = ex + 30, sy = ny + 56;
      bool en = m.master && !job.busy;
      for (int c = 0; c < 4; c++) {
        const std::string& shape = shapes()[c];
        bool sel = m.defShape == shape;
        double x = sx + c * sw;
        cairo_save(cr);
        rrect(cr, sx, sy, 4 * sw, sh, 10);
        cairo_clip(cr);
        cairo_rectangle(cr, x, sy, sw, sh);
        fill(cr, sel ? (m.master ? ACCENT : ACCENT_DARK) : PANEL2);
        cairo_fill(cr);
        if (!panel() && hoverKind == HIT_DEFAULT && hoverCol == c && en && !sel) {
          cairo_rectangle(cr, x, sy, sw, sh);
          fill(cr, TEXT, 0.07);
          cairo_fill(cr);
        }
        cairo_restore(cr);
        if (c > 0) {
          cairo_move_to(cr, x, sy);
          cairo_line_to(cr, x, sy + sh);
          fill(cr, BORDER);
          cairo_set_line_width(cr, 2);
          cairo_stroke(cr);
        }
        text(cr, shape, x + sw / 2, sy + 10, 28, true, en || sel ? TEXT : FAINT, -1, 1);
        text(cr, shape == "16:9" ? "normal" : shape == "16:10" ? "Deck" : "wide", x + sw / 2, sy + 46, 18, false,
             sel ? TEXT : en ? DIM : FAINT, -1, 1);
        hits.push_back({HIT_DEFAULT, 0, c, x, sy, sw, sh});
      }
      rrect(cr, sx, sy, 4 * sw, sh, 10);
      fill(cr, BORDER);
      cairo_set_line_width(cr, 2);
      cairo_stroke(cr);
    }

    // Your games
    auto inst = installed();
    double ly = 356;
    text(cr, "YOUR GAMES", 104, ly, 20, true, FAINT);
    if (m.askId) {
      double ax = 290, ay = ly - 14, aw = 1390, ah = 46;
      bool hv = !panel() && hoverKind == HIT_ASK;
      box(cr, ax, ay, aw, ah, 10, hv ? ACCENT : ACCENT_DARK, ACCENT, 1.5);
      text(cr, "Tap here to tell others how it looked and ran at " + m.askShape + ": " + m.askName, ax + 20,
           ay + 9, 22, false, TEXT, aw - 40);
      hits.push_back({HIT_ASK, 0, 0, ax, ay, aw, ah});
    } else {
      text(cr, "A size is used the next time the game starts. If a game can't draw it, its screen stays 16:9.", 300,
           ly - 3, 22, false, FAINT, 1250);
    }
    // (try = nothing known about that size for the game; untested = there's reason to think it works)
    double top = LIST_TOP, bottom = LIST_BOTTOM, cardH = CARD_H, gap = CARD_GAP;
    double total = inst.size() * (cardH + gap);
    maxScroll = std::max(0.0, total - (bottom - top));
    scroll = clampScroll(scroll);
    scrollTarget = clampScroll(scrollTarget);
    cairo_save(cr);
    cairo_rectangle(cr, 0, top - 6, LW, bottom - top + 12);
    cairo_clip(cr);
    if (!m.loaded) text(cr, "Looking for your games...", 104, top + 20, 30, false, DIM);
    else if (inst.empty()) text(cr, "None of the games Fratio knows are installed on this Frame yet.", 104, top + 20, 30, false, DIM);
    for (size_t i = 0; i < inst.size(); i++) {
      const GameRow& g = m.games[inst[i]];
      double y = top + i * (cardH + gap) - scroll;
      if (y > bottom || y + cardH < top - 10) continue;
      bool working = job.busy && job.gameId == g.id;
      bool playing = live.app && (long)live.app == g.id;
      box(cr, 70, y, CARD_RIGHT - 70, cardH, 12, PANEL, playing ? ACCENT_DARK : BORDER, 2);
      text(cr, g.name, 104, y + 12, 30, true, TEXT, 840);
      RGB tc = g.running || !g.ready ? WARN : DIM;
      text(cr, working ? std::string("Working on it...") : g.text, 104, y + 56, 21, false, working ? CYAN : tc, 840);
      {  // what everyone said: at its shape now if anyone reported that, else the shape with most reports
        std::string sh, line;
        auto f = g.community.find(g.cur);
        if (f != g.community.end()) { sh = f->first; line = f->second; }
        else if (!g.community.empty()) { sh = g.community.begin()->first; line = g.community.begin()->second; }
        std::string c = line.empty() ? std::string() : "Community at " + sh + ": " + line + ".";
        if (!g.mine.empty()) c += (c.empty() ? "" : "   ") + std::string("You: ") + g.mine;
        if (c.empty()) c = "No reports yet. Played it? Tell the community with Report.";
        text(cr, c, 104, y + 90, 19, false, line.empty() && g.mine.empty() ? FAINT : CYAN, 840);
      }
      {
        double bx = 974, by = y + (cardH - 56) / 2, bw = 150, bh = 56;
        bool clipped = y < top - 4 || y + cardH > bottom + 4;
        bool hv = !panel() && hoverKind == HIT_REPORT && hoverRow == (int)i;
        box(cr, bx, by, bw, bh, 10, hv ? PANEL : PANEL2, BORDER, 1.5);
        label(cr, "Report", bx, by, bw, bh, 24, false, TEXT);
        if (!clipped) hits.push_back({HIT_REPORT, (int)i, 0, bx, by, bw, bh});
      }
      double sw = 158, sh = 92, sx = CARD_RIGHT - 22 - 4 * sw, sy = y + (cardH - sh) / 2;
      drawPicker(cr, g, (int)i, sx, sy, sw, sh, y < top - 4 || y + cardH > bottom + 4);
    }
    cairo_restore(cr);

    drawIndex(cr, inst);
    if (details) drawDetails(cr);
    if (reporting) drawReport(cr);
    if (closing) drawClosing(cr);

    // Bottom bar: what just happened, and Details
    text(cr, msg, 70, 1000, 26, false, msgErr ? WARN : CYAN, 1520, 0, 2);
    double dx = 1650, dy = 990, dw = 200, dh = 66;
    bool hd = hoverKind == HIT_DETAILS && !reporting && !closing;
    box(cr, dx, dy, dw, dh, 10, hd ? PANEL : PANEL2, BORDER, 2);
    label(cr, details ? "Back" : "Details", dx, dy, dw, dh, 28, false, TEXT);   // "Close" means closing Fratio
    hits.push_back({HIT_DETAILS, 0, 0, dx, dy, dw, dh});
  }

  // The alphabet strip right of the list. Letters near the pointer swell a little and slide out, a big bubble shows
  // the letter, and pressing (or dragging along it with the trigger held) glides the list there. The letter of the
  // first game in view is lit, so the strip doubles as where-am-I.
  void drawIndex(cairo_t* cr, const std::vector<int>& inst) {
    if (inst.size() < 2) return;
    bool has[NLET] = {false};
    for (int i : inst) has[letterIndex(letterOf(m.games[i].name))] = true;
    int first = std::min((int)inst.size() - 1, std::max(0, (int)(scroll / (CARD_H + CARD_GAP) + 0.3)));
    int here = letterIndex(letterOf(m.games[inst[first]].name));
    double slot = (LIST_BOTTOM - LIST_TOP) / NLET, cx = INDEX_X + INDEX_W / 2;
    bool pointing = indexY >= 0 && !panel();
    if (pointing) {  // a soft track while it's in use
      rrect(cr, INDEX_X + 6, LIST_TOP - 4, INDEX_W - 12, LIST_BOTTOM - LIST_TOP + 8, (INDEX_W - 12) / 2);
      fill(cr, PANEL2, 0.9);
      cairo_fill(cr);
    }
    for (int i = 0; i < NLET; i++) {
      double y = LIST_TOP + (i + 0.5) * slot, grow = 0;
      if (pointing) grow = std::max(0.0, 1 - std::fabs(y - indexY) / (slot * 3.2));
      double px = 21 * (1 + 0.7 * grow), dx = -22 * grow;
      RGB c = i == here ? ACCENT : has[i] ? TEXT : FAINT;
      text(cr, std::string(1, LETTERS[i]), cx + dx, y - px * 0.62, px, has[i] || i == here, c, -1, 1);
    }
    hits.push_back({HIT_INDEX, 0, 0, INDEX_X, LIST_TOP, INDEX_W, LIST_BOTTOM - LIST_TOP});
    if (pointing) {
      int li = letterAtY(indexY);
      double by = std::max(LIST_TOP + 60, std::min(LIST_BOTTOM - 60, indexY)), bx = INDEX_X - 110;
      cairo_arc(cr, bx, by, 58, 0, 2 * M_PI);
      fill(cr, has[li] ? ACCENT : PANEL2);
      cairo_fill(cr);
      cairo_arc(cr, bx, by, 58, 0, 2 * M_PI);
      fill(cr, BORDER);
      cairo_set_line_width(cr, 2);
      cairo_stroke(cr);
      text(cr, std::string(1, LETTERS[li]), bx, by - 40, 64, true, has[li] ? TEXT : DIM, -1, 1);
    }
  }

  // A panel over the page: the page under it is dimmed, so the layout check starts over with the panel's own texts.
  void dim(cairo_t* cr) {
    cairo_rectangle(cr, 0, 0, LW, LH);
    fill(cr, BG, 0.6);
    cairo_fill(cr);
    if (checkBelow) checkBelow();
  }
  std::function<void()> checkBelow;

  // "Close Fratio?": what it means, and how to get it back.
  void drawClosing(cairo_t* cr) {
    dim(cr);
    double x = 460, y = 290, w = 1000, h = 400;
    box(cr, x, y, w, h, 14, PANEL, ACCENT_DARK, 2);
    hits.insert(hits.begin(), {HIT_PANEL, -1, 0, x, y, w, h});
    text(cr, "Close Fratio?", x + 40, y + 30, 40, true, TEXT, w - 80);
    double cy = y + 104;
    cy += text(cr, live.app ? std::string("The game you're playing goes back to the normal 16:9 screen now. Your picked shapes are kept.")
                            : std::string("While it's closed, every game plays on the normal 16:9 screen. Your picked shapes are kept."),
               x + 40, cy, 25, false, TEXT, w - 80, 0, 2) + 14;
    text(cr, "To open it again: the dashboard's + menu, then Fratio. It also starts by itself the next time SteamVR starts.",
         x + 40, cy, 23, false, DIM, w - 80, 0, 2);
    const char* words[3] = {"Close Fratio", "Restart it", "Cancel"};
    Kind kinds[3] = {HIT_CYES, HIT_CRESTART, HIT_CNO};
    std::vector<Hit> mine;
    for (int i = 0; i < 3; i++) {
      double bw = 293, bx = x + 40 + i * (bw + 20), by = y + h - 106, bh = 72;
      bool hv = hoverKind == kinds[i];
      box(cr, bx, by, bw, bh, 12, i == 0 ? (hv ? ACCENT : ACCENT_DARK) : hv ? PANEL : PANEL2, i == 0 || hv ? ACCENT : BORDER, 2);
      label(cr, words[i], bx, by, bw, bh, 27, i == 0, TEXT);
      mine.push_back({kinds[i], 0, 0, bx, by, bw, bh});
    }
    hits.insert(hits.begin(), mine.begin(), mine.end());
  }

  // The Report panel: a few big buttons, and Fratio adds the facts it knows.
  void drawReport(cairo_t* cr) {
    dim(cr);
    double x = 200, y = 30, w = 1520, h = 940;
    box(cr, x, y, w, h, 14, PANEL, ACCENT_DARK, 2);
    hits.insert(hits.begin(), {HIT_PANEL, -1, 0, x, y, w, h});
    text(cr, "How does " + rName + " look and run?", x + 40, y + 26, 38, true, TEXT, w - 80);
    text(cr, "Your report goes on the public community board, so others know what to expect. No account, two taps.",
         x + 40, y + 80, 23, false, DIM, w - 80);
    std::vector<Hit> mine;
    auto chip = [&](double cx, double cy, double cw, const std::string& label, bool sel, Kind k, int row, int col) {
      bool hv = hoverKind == k && hoverRow == row && hoverCol == col;
      box(cr, cx, cy, cw, 64, 10, sel ? ACCENT : hv ? PANEL2 : BG, sel ? ACCENT : BORDER, 2);
      ::label(cr, label, cx, cy, cw, 64, 25, sel, TEXT);
      mine.push_back({k, row, col, cx, cy, cw, 64});
    };
    double cy = y + 130;
    text(cr, "Played at", x + 40, cy + 16, 25, true, TEXT);
    for (int c = 0; c < 4; c++) chip(x + 330 + c * 182, cy, 170, shapes()[c], rShape == shapes()[c], HIT_RSHAPE, 0, c);
    cy += 96;
    for (int q = 0; q < NQ; q++) {
      text(cr, Q_TITLE[q], x + 40, cy + 16, 25, true, TEXT);
      if (q >= 2) text(cr, "(if you like)", x + 40, cy + 46, 18, false, FAINT);
      for (int a = 0; a < 5 && Q_TEXT[q][a]; a++)
        chip(x + 330 + a * 228, cy, 216, Q_TEXT[q][a], rAns[q] == a, HIT_RCHIP, q, a);
      cy += 104;
    }
    text(cr, "Fratio adds what it knows: the game, the shape, the size it really drew, its engine and Proton version, and "
             "Fratio's version. Nothing personal: reports are anonymous.", x + 40, cy + 4, 20, false, FAINT, w - 80, 0, 2);
    bool ready = rAns[0] >= 0 && rAns[1] >= 0;
    double by = y + h - 100;
    box(cr, x + w - 560, by, 300, 70, 12, ready ? ACCENT : PANEL2, ready ? ACCENT : BORDER, 2);
    label(cr, "Send report", x + w - 560, by, 300, 70, 28, true, ready ? TEXT : FAINT);
    mine.push_back({HIT_RSEND, 0, 0, x + w - 560, by, 300, 70});
    box(cr, x + w - 240, by, 200, 70, 12, PANEL2, BORDER, 2);
    label(cr, "Cancel", x + w - 240, by, 200, 70, 28, false, TEXT);
    mine.push_back({HIT_RCANCEL, 0, 0, x + w - 240, by, 200, 70});
    hits.insert(hits.begin(), mine.begin(), mine.end());  // before the panel itself, so they win
  }

  void drawDetails(cairo_t* cr) {
    dim(cr);
    double x = 760, y = 24, w = 1136, h = 944;
    box(cr, x, y, w, h, 14, PANEL, BORDER, 2);
    hits.insert(hits.begin(), {HIT_PANEL, -1, 0, x, y, w, h});
    text(cr, "Details", x + 36, y + 26, 40, true, TEXT);
    text(cr, "Point anywhere outside to go back", x + w - 36, y + 40, 22, false, DIM, -1, 2);
    double cy = y + 92;
    cy += text(cr,
               "While a game plays on the Frame, Fratio reads the size it really draws and shapes its screen to "
               "match: wider shapes add to the sides, taller ones to the top and bottom. A game that only draws 16:9, "
               "or draws 16:9 with black sides, keeps the normal screen. Games streamed from a PC are left alone.",
               x + 36, cy, 22, false, DIM, w - 72, 0, 5) + 12;
    cy += text(cr,
               "A size for a game changes, for that game only: Steam's screen size for it and its launch options (Fratio's "
               "launcher tells Unity, Unreal, Source and Godot games the size as they start), and for some games their "
               "saved settings, a mod or a fix. Every game gives one size to all games with reason to think they can do "
               "it; a game's own pick wins. Everything replaced is written down first; 16:9 puts it all back exactly.",
               x + 36, cy, 22, false, DIM, w - 72, 0, 5) + 16;
    text(cr, "Thanks to", x + 36, cy, 26, true, TEXT);
    cy += 40;
    int shown = 0;
    for (auto& g : m.games) {
      if (g.credits.empty() || !g.installed || shown >= 6 || cy > y + h - 390) continue;
      cy += text(cr, g.name + ": " + g.credits, x + 36, cy, 20, false, DIM, w - 72, 0, 2) + 4;
      shown++;
    }
    cy += text(cr, "AnyAspectRatio by TLin-Y (the Steam Deck's aspect-ratio fixes) and every fix's author; PCGamingWiki "
               "for what's known about each game.", x + 36, cy, 20, false, DIM, w - 72, 0, 2) + 14;
    cy = std::min(cy, y + h - 250);   // the log always keeps room for a few lines
    text(cr, "Log", x + 36, cy, 26, true, TEXT);
    cy += 42;
    box(cr, x + 30, cy, w - 60, y + h - 30 - cy, 8, BG, BORDER, 1.5);
    cairo_save(cr);
    cairo_rectangle(cr, x + 30, cy, w - 60, y + h - 30 - cy);
    cairo_clip(cr);
    int fit = (int)((y + h - 44 - cy) / 25);
    int from = std::max(0, (int)m.log.size() - fit);
    double ly = cy + 10;
    for (size_t i = from; i < m.log.size(); i++) {
      std::string line = m.log[i];
      if (line.size() > 11 && line[4] == '-' && line[7] == '-' && line[10] == ' ') line = line.substr(11);
      text(cr, line, x + 44, ly, 17, false, DIM, w - 90, 0, 1, true);
      ly += 25;
    }
    if (m.log.empty()) text(cr, "Nothing logged yet.", x + 44, ly, 18, false, FAINT);
    cairo_restore(cr);
  }

  bool hitAt(double lx, double ly, Hit& out) const {
    for (auto& h : hits)
      if (lx >= h.x && lx < h.x + h.w && ly >= h.y && ly < h.y + h.h) {
        out = h;
        return true;
      }
    return false;
  }
};

// The page, drawn to a w x h picture (cairo's ARGB32).
static cairo_surface_t* renderPage(UI& ui, int w, int h) {
  cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
  cairo_t* cr = cairo_create(s);
  double sc = std::min(w / LW, h / LH);
  cairo_scale(cr, sc, sc);
  ui.draw(cr);
  cairo_destroy(cr);
  cairo_surface_flush(s);
  return s;
}

// SteamVR wants straight RGBA; cairo keeps premultiplied BGRA (on little-endian machines).
static std::vector<uint8_t> toRGBA(cairo_surface_t* s) {
  int w = cairo_image_surface_get_width(s), h = cairo_image_surface_get_height(s);
  int st = cairo_image_surface_get_stride(s);
  const uint8_t* d = cairo_image_surface_get_data(s);
  std::vector<uint8_t> out((size_t)w * h * 4);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      uint32_t p;
      memcpy(&p, d + (size_t)y * st + x * 4, 4);
      uint8_t a = p >> 24, r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
      if (a && a < 255) {
        r = (uint8_t)std::min(255, r * 255 / a);
        g = (uint8_t)std::min(255, g * 255 / a);
        b = (uint8_t)std::min(255, b * 255 / a);
      }
      uint8_t* o = &out[((size_t)y * w + x) * 4];
      o[0] = r;
      o[1] = g;
      o[2] = b;
      o[3] = a;
    }
  return out;
}

static cairo_surface_t* renderIcon(int S) {
  cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, S, S);
  cairo_t* cr = cairo_create(s);
  cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
  cairo_paint(cr);
  cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
  rrect(cr, S * 0.03, S * 0.03, S * 0.94, S * 0.94, S * 0.17);
  fill(cr, PANEL2);
  cairo_fill(cr);
  drawMark(cr, S / 2.0, S / 2.0, S * 0.8);
  cairo_destroy(cr);
  cairo_surface_flush(s);
  return s;
}

// ---------------------------------------------------------------------------------------------------- self-test
static int selftest() {
  int fails = 0;
  auto check = [&](bool ok, const char* what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) fails++;
  };
  check(shapeName(2560, 720) == "32:9", "2560x720 is 32:9");
  check(shapeName(1720, 720) == "21:9", "1720x720 is 21:9");
  check(shapeName(1280, 800) == "16:10", "1280x800 is 16:10");
  check(shapeName(1280, 720) == "16:9", "1280x720 is 16:9");
  check(shapeName(1024, 768) == "4:3", "1024x768 is 4:3");
  check(std::fabs(texelFor(2560, 720) - 2.0f) < 1e-4, "32:9 texel aspect 2");
  check(std::fabs(texelFor(1280, 800) - 0.9f) < 1e-4, "16:10 texel aspect 0.9");
  check(std::fabs(widthFor(2.67f, 2.0f) - 5.34f) < 1e-3, "32:9 screen twice as wide, same height");
  check(std::fabs(widthFor(2.67f, 0.9f) - 2.67f) < 1e-3, "16:10 screen same width, taller");
  check(isNormal(texelFor(1920, 1080)) && !isNormal(texelFor(1280, 800)), "1920x1080 normal, 1280x800 not");

  // Made-up pictures of what gamescope shows (1280x720, the game stretched into it).
  const int W = 1280, H = 720;
  std::vector<uint32_t> img(W * H);
  auto paint = [&](int x0, int y0, int x1, int y1, bool noise, uint32_t flat) {
    unsigned seed = 7;
    for (int y = y0; y < y1; y++)
      for (int x = x0; x < x1; x++) {
        seed = seed * 1103515245 + 12345;
        uint32_t v = noise ? (40 + (seed >> 16) % 200) : flat;
        img[y * W + x] = 0xff000000u | (v << 16) | (v << 8) | v;
      }
  };
  auto run = [&](float t) { return classify((const uint8_t*)img.data(), W, H, W * 4, t); };
  paint(0, 0, W, H, false, 0);
  paint(320, 0, 960, H, true, 0);  // a 16:9 game inside a 32:9 picture: picture only in the middle half
  check(run(2.0f) == Seen::Bars, "32:9 with black sides: black sides");
  paint(0, 0, W, H, true, 0);
  check(run(2.0f) == Seen::Fills, "32:9 drawn edge to edge: fills");
  paint(0, 0, W, H, false, 0);
  check(run(2.0f) == Seen::Unclear, "all black (loading): unclear");
  paint(0, 0, W, H, false, 12);
  paint(320, 0, 960, H, true, 0);
  check(run(2.0f) != Seen::Bars, "dark but not black sides: not black sides");
  paint(0, 0, W, H, false, 0);
  paint(0, 36, W, 684, true, 0);  // a 16:9 game inside a 16:10 picture: black above and below
  check(run(0.9f) == Seen::Bars, "16:10 with black above and below: black sides");
  paint(0, 0, W, H, true, 0);
  check(run(0.9f) == Seen::Fills, "16:10 drawn edge to edge: fills");
  check(run(1.01f) == Seen::Unclear, "nearly 16:9: too thin to judge");
  printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
  return fails;
}

// ------------------------------------------------------------------------------------------------- layout check
// Draws every page with the shortest and the longest texts there are, and checks that no text runs into another text,
// out of its box or off the page. Any button or line that can hold changing words is covered by some page here.
static int layoutCheck(const std::string& shots) {
  int fails = 0;
  auto page = [&](const std::string& name, UI& ui) {
    std::vector<Inked> all, below;
    std::vector<Boxed> boxed;
    std::vector<std::string> bad;
    auto judge = [&] {
      for (size_t i = 0; i < all.size(); i++) {
        const Inked& a = all[i];
        if (a.x < 0 || a.y < 0 || a.x + a.w > LW || a.y + a.h > LH) bad.push_back("off the page: " + a.s);
        for (size_t j = i + 1; j < all.size(); j++) {
          const Inked& b = all[j];
          double ox = std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x), oy = std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y);
          if (ox > 1 && oy > 1) bad.push_back("\"" + a.s.substr(0, 60) + "\" runs into \"" + b.s.substr(0, 60) + "\"");
        }
      }
      for (auto& b : boxed)
        if (b.t.x < b.x || b.t.y < b.y || b.t.x + b.t.w > b.x + b.w || b.t.y + b.t.h > b.y + b.h)
          bad.push_back("out of its box: " + b.t.s);
      below.swap(all);   // the last layer's texts stay for the check against the buttons
      all.clear();
      boxed.clear();
    };
    g_inked = &all;
    g_boxed = &boxed;
    ui.checkBelow = judge;
    cairo_surface_t* s = renderPage(ui, TEX_W, TEX_H);
    judge();
    g_inked = nullptr;
    g_boxed = nullptr;
    for (auto& h : ui.hits) {   // a text is either on a button or clear of it
      bool top = h.kind == HIT_DETAILS || (h.kind >= HIT_RSHAPE && h.kind <= HIT_RCANCEL) || h.kind >= HIT_CYES;
      if (h.kind == HIT_PANEL || h.kind == HIT_INDEX || (ui.panel() && !top)) continue;
      for (auto& t : below) {
        double ox = std::min(t.x + t.w, h.x + h.w) - std::max(t.x, h.x), oy = std::min(t.y + t.h, h.y + h.h) - std::max(t.y, h.y);
        if (ox > 1 && oy > 1 && (ox < t.w - 1 || oy < t.h - 1)) bad.push_back("half on a button: " + t.s.substr(0, 80));
      }
    }
    for (size_t i = 0; i < ui.hits.size(); i++)
      for (size_t j = i + 1; j < ui.hits.size(); j++) {
        const Hit &a = ui.hits[i], &b = ui.hits[j];
        if (ui.panel() || a.kind == HIT_PANEL || b.kind == HIT_PANEL) continue;
        double ox = std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x), oy = std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y);
        if (ox > 1 && oy > 1) bad.push_back("two buttons overlap (" + std::to_string(a.kind) + ", " + std::to_string(b.kind) + ")");
      }
    if (!shots.empty()) cairo_surface_write_to_png(s, (shots + "/" + name + ".png").c_str());
    cairo_surface_destroy(s);
    printf("%s  %s\n", bad.empty() ? "ok  " : "FAIL", name.c_str());
    for (auto& b : bad) printf("        %s\n", b.c_str());
    fails += !bad.empty();
  };
  const std::string LONG = "The Extraordinarily Long Adventures of Captain Wigglesworth and the Überschallgeschwindigkeit Definitive "
                           "Remastered Game of the Year Edition";
  auto fillIn = [&](UI& ui, bool lng) {
    ui.m.loaded = true;
    ui.m.defShape = lng ? "16:10" : "16:9";
    ui.m.defCount = lng ? 1888 : 0;
    for (int i = 0; i < 12; i++) {
      GameRow g;
      g.id = 100 + i;
      g.name = std::string(1, (char)('A' + i * 2)) + (lng ? " " + LONG : "");
      g.cur = g.choice = lng ? "16:10" : "16:9";
      g.installed = g.ready = true;
      g.running = lng && i == 1;
      g.text = lng ? "Set to 16:10. Unity: Fratio tells it the size as it starts. PCGamingWiki: draws ultrawide. Frame Verified. "
                     "(16:10 not tried on this game yet.) Follows Every game. And a good deal more than fits on the line." : "Normal 16:9.";
      g.credits = lng ? "Aspect-ratio fix by Somebody With A Long Name (MIT), from AnyAspectRatio by TLin-Y; mod loader BepInEx "
                        "(LGPL-2.1); ultra-wide mod by p1xel8ted (GPL-3.0); and everyone who tested it on their own machines." : "";
      for (const char* sh : {"16:9", "16:10", "21:9", "32:9"}) g.sizes.push_back({sh, i % 2 ? "untested" : "no"});
      if (lng) g.community["16:10"] = "1888 of 1999 say it looks right, often unplayable";
      if (lng) g.mine = "Cut off or zoomed in, unplayable (2026-12-16)";
      ui.m.games.push_back(g);
    }
    for (int i = 0; i < 60; i++) ui.m.log.push_back("2026-12-16 17:00:00 " + (lng ? LONG + ": " + LONG : std::string("ok")));
    ui.msg = lng ? LONG + " is running. Its screen already follows what it draws; a new size is used when it next starts. Close it "
                          "first (Steam button, then Exit game) to change it." : "Done.";
    if (lng) {
      ui.m.askId = 1; ui.m.askName = LONG; ui.m.askShape = "16:10";
      ui.live.app = 101; ui.live.name = LONG; ui.live.w = 5120; ui.live.h = 1440; ui.live.good = true;
      ui.live.line = "Draws 16:9 with black sides inside 5120x1440, so the screen stays 16:9. And then some more words, in case a line "
                     "ever grows past what is there today, which is how texts end up on top of each other.";
    }
  };
  for (int lng = 0; lng < 2; lng++) {
    std::string n = lng ? "long texts" : "short texts";
    { UI ui; fillIn(ui, lng); page(n, ui); }
    { UI ui; fillIn(ui, lng); ui.m.master = false; page(n + ", Fratio off", ui); }
    { UI ui; fillIn(ui, lng); ui.scroll = ui.scrollTarget = 333; page(n + ", scrolled", ui); }
    { UI ui; fillIn(ui, lng); ui.closing = true; page(n + ", Close Fratio", ui); }
    { UI ui; fillIn(ui, lng); ui.details = true; page(n + ", Details", ui); }
    { UI ui; fillIn(ui, lng); ui.openReport(101, ui.m.games[1].name, "16:10"); ui.rAns[0] = ui.rAns[1] = 3; page(n + ", Report", ui); }
  }
  { UI ui; page("still loading", ui); }
  { UI ui; ui.m.loaded = true; page("no games", ui); }
  printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
  return fails;
}

// --------------------------------------------------------------------------------------------------------- main
static std::string exeDir() {
  char buf[4096];
  ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
  if (n <= 0) return ".";
  buf[n] = 0;
  std::string s(buf);
  return s.substr(0, s.rfind('/'));
}

static void onSignal(int) { g_stop = true; }
static std::atomic<bool> g_again{false};
static void onAgain(int) { g_again = true; }   // fratio --restart

// A fresh copy of Fratio (the one on disk now, so an update takes over too) that waits for this one to be gone. As its
// own user service when there's systemd: if this one runs as a service, everything it started itself ends with it.
static void startAgain() {
  std::string prog = g_appDir + "/fratio", pid = std::to_string(getpid());
  pid_t c = fork();
  if (c == 0) {
    setsid();
    int nul = ::open("/dev/null", O_RDWR);
    for (int fd = 0; fd < 3; fd++) dup2(nul, fd);
    for (int fd = 3; fd < 256; fd++) close(fd);
    std::string unit = "--unit=fratio-again-" + pid;
    pid_t s = fork();
    if (s == 0) {
      execlp("systemd-run", "systemd-run", "--user", "--collect", "--quiet", unit.c_str(), prog.c_str(), "--after",
             pid.c_str(), "--open", (char*)nullptr);
      _exit(127);
    }
    int st = 1;
    if (s > 0) waitpid(s, &st, 0);
    if (st != 0) execl(prog.c_str(), prog.c_str(), "--after", pid.c_str(), "--open", (char*)nullptr);
    _exit(0);
  }
  int st = 0;
  if (c > 0) for (int i = 0; i < 30 && waitpid(c, &st, WNOHANG) == 0; i++) usleep(100000);
  logf("starting a fresh Fratio");
}

// Fratio on or off, from fratio.py's settings (on unless it says "master": false).
static bool readMaster() {
  std::string s = readFile(g_data + "/settings.json");
  size_t p = s.find("\"master\"");
  if (p == std::string::npos) return true;
  size_t v = s.find_first_not_of(" \t\r\n:", p + 8);
  return v == std::string::npos || s.compare(v, 5, "false") != 0;
}

static int registerApp(bool install) {
  vr::EVRInitError e;
  vr::VR_Init(&e, vr::VRApplication_Utility);
  if (e) {
    fprintf(stderr, "SteamVR isn't reachable: %s\n", vr::VR_GetVRInitErrorAsEnglishDescription(e));
    return 2;
  }
  std::string manifest = g_appDir + "/fratio.vrmanifest";
  auto A = vr::VRApplications();
  int rc = 0;
  if (install) {
    auto r = A->AddApplicationManifest(manifest.c_str(), false);
    auto r2 = A->SetApplicationAutoLaunch(APP_KEY, true);
    printf("SteamVR: app added (%s), starts with SteamVR (%s)\n", A->GetApplicationsErrorNameFromEnum(r),
           A->GetApplicationsErrorNameFromEnum(r2));
    logf("installed: AddApplicationManifest %d, SetApplicationAutoLaunch %d", (int)r, (int)r2);
    rc = (r == vr::VRApplicationError_None && r2 == vr::VRApplicationError_None) ? 0 : 3;
  } else {
    A->SetApplicationAutoLaunch(APP_KEY, false);
    auto r = A->RemoveApplicationManifest(manifest.c_str());
    printf("SteamVR: app removed (%s)\n", A->GetApplicationsErrorNameFromEnum(r));
    logf("uninstalled: RemoveApplicationManifest %d", (int)r);
  }
  vr::VR_Shutdown();
  return rc;
}

int main(int argc, char** argv) {
  g_appDir = exeDir();
  g_data = g_appDir + "/data";
  mkdir(g_data.c_str(), 0755);
  std::string shot, liveText;
  long shotReport = 0;
  double shotIndexY = -1, shotScroll = 0;
  bool shotDetails = false, shotClosing = false, open = false;
  long after = 0;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--version") { printf("Fratio %s\n", VERSION); return 0; }
    if (a == "--selftest") return selftest() ? 1 : 0;
    if (a == "--layout") return layoutCheck(i + 2 < argc && !strcmp(argv[i + 1], "--layout-shots") ? argv[i + 2] : "") ? 1 : 0;
    if (a == "--bench") {  // what one redraw of the tab costs on this machine (ms)
      g_appDir = exeDir();
      g_data = g_appDir + "/data";
      cleanChildEnv();
      UI ui;
      bool e;
      parse(runHelper("status"), ui.m, e);
      double tr = 0, tc = 0;
      const int N = 40;
      for (int k = 0; k < N; k++) {
        ui.scroll = (k % 20) * 37.0;
        auto t0 = Clock::now();
        cairo_surface_t* sf = renderPage(ui, TEX_W, TEX_H);
        auto t1 = Clock::now();
        auto px = toRGBA(sf);
        auto t2 = Clock::now();
        cairo_surface_destroy(sf);
        tr += secs(t0, t1);
        tc += secs(t1, t2);
      }
      printf("%zu games: draw %.1f ms, convert %.1f ms, per frame %.1f ms\n", ui.m.games.size(), tr / N * 1000,
             tc / N * 1000, (tr + tc) / N * 1000);
      return 0;
    }
    if (a == "--live") { fputs(readFile(g_data + "/live.txt").c_str(), stdout); return 0; }
    if (a == "--icon" && i + 1 < argc) {  // the picture SteamVR's app list and the + menu show (install.sh)
      cairo_surface_t* ic = renderIcon(256);
      bool ok = cairo_surface_write_to_png(ic, argv[i + 1]) == CAIRO_STATUS_SUCCESS;
      cairo_surface_destroy(ic);
      return ok ? 0 : 1;
    }
    if (a == "--restart") return system("pkill -USR1 -x -o fratio") == 0 ? 0 : 1;
    if (a == "--install") return registerApp(true);
    if (a == "--uninstall") return registerApp(false);
    if (a == "--shot" && i + 1 < argc) shot = argv[++i];
    else if (a == "--details") shotDetails = true;
    else if (a == "--closing") shotClosing = true;
    else if (a == "--after" && i + 1 < argc) after = atol(argv[++i]);
    else if (a == "--live-text" && i + 1 < argc) liveText = argv[++i];
    else if (a == "--report" && i + 1 < argc) shotReport = atol(argv[++i]);
    else if (a == "--index-y" && i + 1 < argc) shotIndexY = atof(argv[++i]);  // as if pointing at the strip there
    else if (a == "--scroll" && i + 1 < argc) shotScroll = atof(argv[++i]);
    else if (a == "--open") open = true;
  }
  cleanChildEnv();

  if (!shot.empty()) {  // one picture, no SteamVR
    UI ui;
    bool e;
    std::string m = parse(runHelper("status"), ui.m, e);
    ui.msg = m.empty() ? "Point at a size to pick it." : m;
    ui.msgErr = e;
    if (!liveText.empty()) {
      auto f = split(liveText, '|');
      ui.live.name = f[0];
      ui.live.line = f.size() > 1 ? f[1] : "";
      for (auto& g : ui.m.games)
        if (g.name == f[0]) ui.live.app = (uint32_t)g.id;
      if (!ui.live.app) ui.live.app = 1;
      if (f.size() > 2) sscanf(f[2].c_str(), "%dx%d", &ui.live.w, &ui.live.h);
      ui.live.good = ui.live.w > 0 && !isNormal(texelFor(ui.live.w, ui.live.h));
    }
    if (shotDetails) {
      parse(runHelper("log 60"), ui.m, e);
      ui.details = true;
    }
    ui.closing = shotClosing;
    ui.indexY = shotIndexY;
    ui.scroll = ui.scrollTarget = shotScroll;
    for (auto& g : ui.m.games)
      if (g.id == shotReport) {
        ui.openReport(g.id, g.name, g.cur);
        ui.rAns[0] = 0;  // as if "Looks right" was tapped
      }
    cairo_surface_t* s = renderPage(ui, TEX_W, TEX_H);
    cairo_status_t st = cairo_surface_write_to_png(s, shot.c_str());
    cairo_surface_destroy(s);
    return st == CAIRO_STATUS_SUCCESS ? 0 : 1;
  }

  if (after > 0)   // Restart: the old one puts the screen back and lets go of SteamVR first
    for (int i = 0; i < 150 && kill((pid_t)after, 0) == 0; i++) usleep(100000);

  // Already running (it starts with SteamVR): just bring its tab up, never a second copy.
  int lockfd = ::open((g_data + "/.fratio.lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
  if (lockfd >= 0 && flock(lockfd, LOCK_EX | LOCK_NB) != 0) {
    if (open) {
      vr::EVRInitError e;
      vr::VR_Init(&e, vr::VRApplication_Overlay);
      if (!e) {
        vr::VROverlay()->ShowDashboard(DASH_KEY);
        vr::VR_Shutdown();
      }
    }
    return 0;
  }

  vr::EVRInitError e;
  vr::VR_Init(&e, vr::VRApplication_Overlay);
  if (e) {
    logf("SteamVR isn't reachable: %s", vr::VR_GetVRInitErrorAsEnglishDescription(e));
    return 2;
  }
  if (vr::VRApplications()->IsApplicationInstalled(APP_KEY))
    vr::VRApplications()->IdentifyApplication(getpid(), APP_KEY);
  signal(SIGTERM, onSignal);
  signal(SIGINT, onSignal);
  signal(SIGHUP, onSignal);
  signal(SIGUSR1, onAgain);
  signal(SIGPIPE, SIG_IGN);

  auto O = vr::VROverlay();
  vr::VROverlayHandle_t dash = vr::k_ulOverlayHandleInvalid, thumb = vr::k_ulOverlayHandleInvalid;
  vr::EVROverlayError oe = O->CreateDashboardOverlay(DASH_KEY, "Fratio", &dash, &thumb);
  if (oe != vr::VROverlayError_None) {
    logf("couldn't make the dashboard tab: %s", O->GetOverlayErrorNameFromEnum(oe));
    vr::VR_Shutdown();
    return 3;
  }
  O->SetOverlayWidthInMeters(dash, 2.5f);
  O->SetOverlayInputMethod(dash, vr::VROverlayInputMethod_Mouse);
  vr::HmdVector2_t sc{(float)LW, (float)LH};
  O->SetOverlayMouseScale(dash, &sc);
  O->SetOverlayFlag(dash, vr::VROverlayFlags_SendVRSmoothScrollEvents, true);
  // SteamVR's own close button under the tab, like the one Desktop and games have (the numbers are from OpenVR 2.1's
  // header: VROverlayFlags_EnableControlBar and ...EnableControlBarClose). It sends VREvent_OverlayClosed.
  auto cb = O->SetOverlayFlag(dash, (vr::VROverlayFlags)(1 << 23), true);
  auto cc = O->SetOverlayFlag(dash, (vr::VROverlayFlags)(1 << 25), true);
  logf("SteamVR's close button under the tab: %s, %s", O->GetOverlayErrorNameFromEnum(cb), O->GetOverlayErrorNameFromEnum(cc));
  {  // which headset this is, for reports (fratio.py this_frame)
    char b[128] = "";
    vr::VRSystem()->GetStringTrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_ModelNumber_String, b, sizeof b);
    writeFile(g_data + "/headset.txt", std::string(b) + "\n");
  }
  // The tab goes to SteamVR as a GPU texture (from UTMTFTM): SetOverlayRaw hands over a block of shared memory per
  // picture that SteamVR frees on its own schedule, and at scrolling speeds they pile up and the panel freezes.
  fh::OverlayUploader uploader;
  {
    std::string gpu;
    if (uploader.init(&gpu)) logf("tab pictures go to SteamVR through the GPU: %s", gpu.substr(0, 60).c_str());
    else logf("no GPU path for the tab (%s): using SetOverlayRaw, scrolling is held to 10 pictures a second", gpu.c_str());
  }
  {
    cairo_surface_t* ic = renderIcon(128);
    auto px = toRGBA(ic);
    O->SetOverlayRaw(thumb, px.data(), 128, 128, 4);
    cairo_surface_destroy(ic);
  }

  Engine eng;
  eng.master = readMaster();
  eng.tidy();
  UI ui;
  ui.job.start("status", "status", 0);
  logf("Fratio %s running", VERSION);
  if (open) O->ShowDashboard(DASH_KEY);

  bool dirty = true, visible = false;
  auto lastTick = Clock::now() - std::chrono::seconds(1), lastStatus = Clock::now(), lastUpload = Clock::now() - std::chrono::seconds(1);
  uint32_t lastLiveApp = 0;
  auto lastFrame = Clock::now();
  auto lastSync = Clock::now() - std::chrono::seconds(580);  // the first one about 20 s after start
  while (!g_stop) {
    vr::VREvent_t ev;
    while (vr::VRSystem()->PollNextEvent(&ev, sizeof ev)) {
      if (ev.eventType == vr::VREvent_Quit) {
        vr::VRSystem()->AcknowledgeQuit_Exiting();
        g_stop = true;
      }
    }
    while (O->PollNextOverlayEvent(dash, &ev, sizeof ev)) {
      double x = ev.data.mouse.x, y = LH - ev.data.mouse.y;  // SteamVR's mouse counts y from the bottom
      Hit h;
      bool panels = ui.panel();
      bool onStrip = !panels && x >= INDEX_X && y >= LIST_TOP && y <= LIST_BOTTOM;
      bool onList = !panels && x < INDEX_X && y >= LIST_TOP - 6 && y <= LIST_BOTTOM + 6;
      auto tnow = Clock::now();
      switch (ev.eventType) {
        case vr::VREvent_MouseMove: {
          int k = -1, r = -1, c = -1;
          if (ui.hitAt(x, y, h)) { k = h.kind; r = h.row; c = h.col; }
          if (k != ui.hoverKind || r != ui.hoverRow || c != ui.hoverCol) dirty = true;
          ui.hoverKind = k; ui.hoverRow = r; ui.hoverCol = c;
          double iy = onStrip || ui.scrubbing ? std::max(LIST_TOP, std::min(LIST_BOTTOM - 1, y)) : -1;
          if (iy != ui.indexY) { ui.indexY = iy; dirty = true; }
          if (ui.scrubbing) ui.jumpToLetter(ui.letterAtY(iy));
          if (ui.pressed && !ui.scrubbing && !panels) {
            // Dragging the list like a phone: it only counts once the pointer moved a little, so a click stays a click.
            if (!ui.dragging && std::fabs(y - ui.pressY) > 14) ui.dragging = true;
            if (ui.dragging) {
              double dt = std::max(1e-3, secs(ui.lastDragT, tnow));
              ui.dragVel = 0.6 * ui.dragVel + 0.4 * ((y - ui.lastDragY) / dt);
              ui.lastDragY = y;
              ui.lastDragT = tnow;
              ui.scroll = ui.scrollTarget = ui.clampScroll(ui.pressScroll - (y - ui.pressY));
              dirty = true;
            }
          }
          break;
        }
        case vr::VREvent_MouseButtonDown:
          ui.pressed = true;
          ui.dragging = false;
          ui.pressY = ui.lastDragY = y;
          ui.pressScroll = ui.scroll;
          ui.dragVel = 0;
          ui.lastDragT = tnow;
          if (onStrip) {
            ui.scrubbing = true;
            ui.indexY = y;
            ui.jumpToLetter(ui.letterAtY(y));
            dirty = true;
          } else if (!onList) {
            ui.pressed = false;  // only the list drags
          }
          break;
        case vr::VREvent_MouseButtonUp:
          if (ui.scrubbing) {
            ui.scrubbing = false;
            ui.indexY = onStrip ? y : -1;
          } else if (ui.dragging) {
            // A fling: the list carries on a little in the direction it was moving, then glides to a stop.
            if (secs(ui.lastDragT, tnow) < 0.12) ui.scrollTarget = ui.clampScroll(ui.scroll - ui.dragVel * 0.35);
          } else if (ui.hitAt(x, y, h)) {
            ui.activate(h);
          } else if (ui.details) {
            ui.details = false;
          }
          ui.pressed = ui.dragging = false;
          dirty = true;
          break;
        case vr::VREvent_ScrollSmooth:
        case vr::VREvent_ScrollDiscrete:
          if (!panels) {
            ui.scrollTarget = ui.clampScroll(ui.scrollTarget - ev.data.scroll.ydelta * 160);
            dirty = true;
          }
          break;
        case vr::VREvent_FocusLeave:
          ui.hoverKind = -1;
          ui.indexY = -1;
          ui.pressed = ui.dragging = ui.scrubbing = false;
          dirty = true;
          break;
        case vr::VREvent_OverlayShown:
          dirty = true;
          break;
        case vr::VREvent_OverlayClosed:
          logf("closed with SteamVR's close button");
          g_stop = true;
          break;
        default: break;
      }
    }
    if (g_again) ui.leave = UI::RESTART;
    if (ui.leave != UI::STAY) {
      logf(ui.leave == UI::RESTART ? "Restart was pressed" : "Close was pressed");
      g_stop = true;
      break;
    }
    auto now = Clock::now();
    bool vis = O->IsOverlayVisible(dash);
    if (vis && !visible) {
      ui.closing = false;   // an old question isn't still there  // just opened: fresh news
      dirty = true;
      if (!ui.job.busy) { ui.job.start("status", "status", 0); lastStatus = now; }
    }
    visible = vis;

    if (secs(lastTick, now) >= 0.5) {
      lastTick = now;
      eng.master = ui.m.loaded ? ui.m.master : readMaster();
      eng.tick();
      if (eng.liveChanged) {
        eng.liveChanged = false;
        ui.live = eng.live;
        dirty = true;
        if (eng.live.app != lastLiveApp) {  // a game started or ended: its "running" changed
          lastLiveApp = eng.live.app;
          if (!ui.job.busy) { ui.job.start("status", "status", 0); lastStatus = now; }
        }
      }
    }
    std::string out;
    if (ui.job.take(out)) {
      bool err;
      std::string what = ui.job.what;
      std::string m = parse(out, ui.m, err);
      if (what == "sync") {  // quiet unless a new game got the every-game shape
        if (!m.empty()) {
          ui.msg = m;
          ui.msgErr = err;
          lastStatus = now - std::chrono::seconds(60);  // show its new shape soon
        }
      } else if (what != "status" && what != "log") {
        ui.msg = m.empty() ? "Done." : m;
        ui.msgErr = err;
      } else if (what == "status" && (ui.msg == "Looking for your games..." || err)) {
        ui.msg = err ? m : "Point at a size to pick it.";
        ui.msgErr = err;
      }
      lastStatus = now;
      dirty = true;
    }
    // Games installed since the last look get the every-game shape: soon after start, when the tab opens (at most
    // every 2 minutes) and every 10 minutes.
    if (!ui.job.busy && ui.m.loaded && ui.m.defShape != "16:9" &&
        (secs(lastSync, now) > 600 || (visible && secs(lastSync, now) > 120))) {
      ui.job.start("sync", "sync", 0);
      lastSync = now;
    }
    if (visible && !ui.job.busy && secs(lastStatus, now) > (ui.details ? 3 : 6)) {
      ui.job.start(ui.details ? "log 60" : "status", ui.details ? "log" : "status", 0);
      lastStatus = now;
    }
    // The list glides to where it's going (thumbstick, fling, a letter): fast at first, easing out at the end.
    bool moving = false;
    double dtl = std::min(0.1, secs(lastFrame, now));
    lastFrame = now;
    if (!ui.dragging && std::fabs(ui.scrollTarget - ui.scroll) > 0.5) {
      ui.scroll += (ui.scrollTarget - ui.scroll) * (1 - std::exp(-dtl * 14));
      if (std::fabs(ui.scrollTarget - ui.scroll) <= 0.5) ui.scroll = ui.scrollTarget;
      dirty = moving = true;
    }
    moving = moving || ui.dragging || ui.scrubbing;
    // Drawn only when something changed: up to 45 pictures a second while the list moves (about 6 ms of one of the
    // Frame's 8 cores each, measured), 10 otherwise, and while the tab is shut at most every 2 s.
    double gap = !visible ? 2.0 : (moving && uploader.ready()) ? 1.0 / 45 : 0.1;
    if (dirty && secs(lastUpload, now) >= gap) {
      cairo_surface_t* s = renderPage(ui, TEX_W, TEX_H);
      auto px = toRGBA(s);
      cairo_surface_destroy(s);
      if (!uploader.ready() || uploader.upload(dash, px.data(), TEX_W, TEX_H) != vr::VROverlayError_None)
        O->SetOverlayRaw(dash, px.data(), TEX_W, TEX_H, 4);
      lastUpload = now;
      dirty = false;
    }
    usleep(moving ? 8000 : visible ? 25000 : 50000);
  }
  eng.endSession(true);
  ui.job.finish();
  if (ui.leave == UI::RESTART) startAgain();
  logf("Fratio closed");
  vr::VR_Shutdown();   // Valve: before destroying textures handed to SteamVR
  uploader.shutdown();
  return 0;
}
