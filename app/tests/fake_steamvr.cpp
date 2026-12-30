// A stand-in for SteamVR's client library (vrclient.so), so the real fratio program can run on a build machine with no
// headset: OpenVR's own loader finds it through VR_OVERRIDE, as it finds the real one. tests/update_test.sh builds and
// drives it. (The idea is from UTMTFTM's tests, the same author's.)
//
// FAKE_STEAMVR is a folder the test and the program talk through:
//   apps     SteamVR's list of apps: there while Fratio is on it, holding 1 or 0 for whether it starts with SteamVR
//   click    the test writes "x y" (on the tab's 1920x1080 page): the laser points there and its trigger is pulled
//   type     what the test types on SteamVR's keyboard, sent letter by letter; the keyboard stays up until Fratio
//            hides it. With a file "buffered" there too, no letters are sent and its own Done is pressed right after
//   quit     the test makes it: SteamVR is closing
//   tab.png  the tab's newest picture (only when there's no GPU, so Fratio hands over plain pictures)
//   log      what Fratio asked for, one line each
//
// The interfaces are C++ classes with hundreds of methods and few matter here, so each is a vtable where every slot
// returns zero (no error, false, nothing), with just the needed ones filled in. Slots come from the compiler, so they
// follow the header.
#include <openvr.h>

#include <cairo.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <string>
#include <vector>

namespace {

std::string at(const char* name) {
  const char* d = getenv("FAKE_STEAMVR");
  return std::string(d ? d : "/nowhere") + "/" + name;
}
void say(const std::string& s) {
  std::ofstream(at("log"), std::ios::app) << getpid() << " " << s << "\n";
}

void* zero() { return nullptr; }
struct Interface {
  void** vtable;
  void* table[256];
  Interface() : vtable(table) {
    for (void*& f : table) f = (void*)zero;
  }
};
template <class R, class C, class... A>
size_t slotOf(R (C::*f)(A...)) {   // a pointer to a virtual method holds its place in the vtable (x86 adds 1)
  struct { uintptr_t ptr; ptrdiff_t adj; } raw;
  static_assert(sizeof f == sizeof raw, "unexpected member pointer");
  memcpy(&raw, &f, sizeof raw);
  return (raw.ptr & ~(uintptr_t)1) / sizeof(void*);
}
#define FILL(iface, cls, method, fn) iface.table[slotOf(&vr::cls::method)] = (void*)fn

Interface g_system, g_overlay, g_apps, g_other;
std::deque<vr::VREvent_t> g_events;

// ---- the list of apps
bool appInstalled(void*, const char*) { return access(at("apps").c_str(), F_OK) == 0; }
bool appAuto(void*, const char*) {
  std::string v;
  std::ifstream(at("apps")) >> v;
  return v == "1";
}
vr::EVRApplicationError appSetAuto(void*, const char* key, bool on) {
  if (!appInstalled(nullptr, key)) return vr::VRApplicationError_UnknownApplication;
  std::ofstream(at("apps")) << (on ? "1" : "0");
  say(std::string("SetApplicationAutoLaunch ") + key + (on ? " on" : " off"));
  return vr::VRApplicationError_None;
}
vr::EVRApplicationError appAdd(void*, const char* path, bool) {
  if (access(path, R_OK) != 0) return vr::VRApplicationError_NoManifest;
  if (!appInstalled(nullptr, "")) std::ofstream(at("apps")) << "0";
  return vr::VRApplicationError_None;
}
vr::EVRApplicationError appRemove(void*, const char*) {
  unlink(at("apps").c_str());
  return vr::VRApplicationError_None;
}
const char* appErrorName(void*, vr::EVRApplicationError e) { return e ? "an error" : "VRApplicationError_None"; }

// ---- the tab
vr::EVROverlayError overlayCreate(void*, const char* key, const char*, vr::VROverlayHandle_t* main, vr::VROverlayHandle_t* thumb) {
  *main = 1;
  *thumb = 2;
  say(std::string("CreateDashboardOverlay ") + key);
  return vr::VROverlayError_None;
}
bool overlayVisible(void*, vr::VROverlayHandle_t) { return true; }
void overlayShow(void*, const char* key) { say(std::string("ShowDashboard ") + key); }
const char* overlayErrorName(void*, vr::EVROverlayError e) { return e ? "an error" : "VROverlayError_None"; }
bool overlayEvent(void*, vr::VROverlayHandle_t, vr::VREvent_t* out, uint32_t) {
  double x, y;
  std::ifstream f(at("click"));
  if (f >> x >> y) {
    unlink(at("click").c_str());
    for (auto type : {vr::VREvent_MouseMove, vr::VREvent_MouseButtonDown, vr::VREvent_MouseButtonUp}) {
      vr::VREvent_t e{};
      e.eventType = type;
      e.data.mouse.x = (float)x;
      e.data.mouse.y = (float)(1080 - y);   // SteamVR counts from the bottom
      g_events.push_back(e);
    }
  }
  if (g_events.empty()) return false;
  *out = g_events.front();
  g_events.pop_front();
  return true;
}
vr::EVROverlayError overlayRaw(void*, vr::VROverlayHandle_t h, void* px, uint32_t w, uint32_t hgt, uint32_t) {
  if (h != 1) return vr::VROverlayError_None;
  cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, (int)w, (int)hgt);
  auto* in = (const uint8_t*)px;
  auto* out = cairo_image_surface_get_data(s);
  for (uint32_t y = 0; y < hgt; y++)
    for (uint32_t x = 0; x < w; x++, in += 4) {
      uint32_t p = (uint32_t)in[0] << 16 | (uint32_t)in[1] << 8 | in[2];
      memcpy(out + (size_t)y * cairo_image_surface_get_stride(s) + x * 4, &p, 4);
    }
  cairo_surface_mark_dirty(s);
  cairo_surface_write_to_png(s, at("tab.new").c_str());
  rename(at("tab.new").c_str(), at("tab.png").c_str());
  cairo_surface_destroy(s);
  return vr::VROverlayError_None;
}

// ---- the keyboard
std::string g_typed;
void keyboardEvent(vr::EVREventType type, const std::string& in = "") {
  vr::VREvent_t e{};
  e.eventType = type;
  memcpy(e.data.keyboard.cNewInput, in.data(), std::min(in.size(), sizeof e.data.keyboard.cNewInput));
  g_events.push_back(e);
}
void keyboardHide(void*) {
  say("HideKeyboard");
  keyboardEvent(vr::VREvent_KeyboardClosed);
}
vr::EVROverlayError keyboardShow(void*, vr::VROverlayHandle_t, vr::EGamepadTextInputMode, vr::EGamepadTextInputLineMode, uint32_t flags,
                                 const char*, uint32_t, const char* before, uint64_t) {
  say(std::string("ShowKeyboardForOverlay ") + before);
  std::ifstream f(at("type"));
  if (!std::getline(f, g_typed)) return vr::VROverlayError_KeyboardAlreadyInUse;
  if ((flags & vr::KeyboardFlag_Minimal) && access(at("buffered").c_str(), F_OK) != 0) {
    for (char c : g_typed) keyboardEvent(vr::VREvent_KeyboardCharInput, std::string(1, c));
    return vr::VROverlayError_None;
  }
  keyboardEvent(vr::VREvent_KeyboardDone);
  keyboardEvent(vr::VREvent_KeyboardClosed);
  return vr::VROverlayError_None;
}
uint32_t keyboardText(void*, char* out, uint32_t n) {
  snprintf(out, n, "%s", g_typed.c_str());
  return (uint32_t)g_typed.size() + 1;
}

bool systemEvent(void*, vr::VREvent_t* out, uint32_t) {
  if (unlink(at("quit").c_str()) != 0) return false;
  *out = vr::VREvent_t{};
  out->eventType = vr::VREvent_Quit;
  return true;
}

class ClientCore {   // the order SteamVR's loader calls them in
 public:
  virtual vr::EVRInitError Init(vr::EVRApplicationType type, const char*) {
    say("Init " + std::to_string((int)type));
    FILL(g_system, IVRSystem, PollNextEvent, systemEvent);
    FILL(g_apps, IVRApplications, IsApplicationInstalled, appInstalled);
    FILL(g_apps, IVRApplications, GetApplicationAutoLaunch, appAuto);
    FILL(g_apps, IVRApplications, SetApplicationAutoLaunch, appSetAuto);
    FILL(g_apps, IVRApplications, AddApplicationManifest, appAdd);
    FILL(g_apps, IVRApplications, RemoveApplicationManifest, appRemove);
    FILL(g_apps, IVRApplications, GetApplicationsErrorNameFromEnum, appErrorName);
    FILL(g_overlay, IVROverlay, CreateDashboardOverlay, overlayCreate);
    FILL(g_overlay, IVROverlay, IsOverlayVisible, overlayVisible);
    FILL(g_overlay, IVROverlay, ShowDashboard, overlayShow);
    FILL(g_overlay, IVROverlay, PollNextOverlayEvent, overlayEvent);
    FILL(g_overlay, IVROverlay, ShowKeyboardForOverlay, keyboardShow);
    FILL(g_overlay, IVROverlay, GetKeyboardText, keyboardText);
    FILL(g_overlay, IVROverlay, HideKeyboard, keyboardHide);
    FILL(g_overlay, IVROverlay, SetOverlayRaw, overlayRaw);
    FILL(g_overlay, IVROverlay, GetOverlayErrorNameFromEnum, overlayErrorName);
    return vr::VRInitError_None;
  }
  virtual void Cleanup() { say("Cleanup"); }
  virtual vr::EVRInitError IsInterfaceVersionValid(const char*) { return vr::VRInitError_None; }
  virtual void* GetGenericInterface(const char* name, vr::EVRInitError* err) {
    if (err) *err = vr::VRInitError_None;
    if (!strncmp(name, "IVRSystem_", 10)) return &g_system;
    if (!strncmp(name, "IVROverlay_", 11)) return &g_overlay;
    if (!strncmp(name, "IVRApplications_", 16)) return &g_apps;
    return &g_other;
  }
  virtual bool BIsHmdPresent() { return true; }
  virtual const char* GetEnglishStringForHmdError(vr::EVRInitError) { return "an error from the pretend SteamVR"; }
  virtual const char* GetIDForVRInitError(vr::EVRInitError) { return "VRInitError_Pretend"; }
} g_core;

}  // namespace

extern "C" __attribute__((visibility("default"))) void* VRClientCoreFactory(const char* name, int* code) {
  if (!strcmp(name, "IVRClientCore_003")) return &g_core;
  if (code) *code = vr::VRInitError_Init_InterfaceNotFound;
  return nullptr;
}
