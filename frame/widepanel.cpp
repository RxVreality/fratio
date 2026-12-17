// widepanel: look at and reshape a game's floating screen (a SteamVR overlay that gamescope owns) on the Steam Frame.
//   widepanel find <key>...              which of these overlay keys exist
//   widepanel get <key>                  bounds, width in meters, curvature, texel aspect, visible, alpha
//   widepanel aspect <key> <a>           texel aspect: 2.0 = each texel twice as wide as tall, so a 16:9 picture
//                                        shows as 32:9 (used with gamescope's stretch scaler, which squeezes a
//                                        32:9 game into the 16:9 panel; this pulls it back out)
//   widepanel width <key> <meters>       panel width in meters
//   widepanel crop <key> <vMin> <vMax>   show only that band of the picture (0..1 from the top)
//                                        (gamescope puts the bounds back every frame, so this doesn't stick)
//   widepanel reset <key>                whole picture, square texels
//   widepanel show <key>                 bring that dashboard panel up in front of the player
//   widepanel watch <key> <aspect> <pid> [command]
//        ONE SteamVR connection for a whole game session (2026-12-12: connecting anew every 2 s made SteamVR reload
//        the controller bindings 125 times a minute, suspected of BioShock's stutter). Waits up to 180 s for the
//        panel, runs <command> once when it is up, sets the texel aspect and widens the panel by it once, then checks
//        every 2 s (setting the aspect again if something resets it) until the panel is gone or <pid> ends.
//        aspect 0 = leave the panel's shape alone.
#include <openvr.h>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <unistd.h>

using namespace vr;

static VROverlayHandle_t find(const char *key) {
    VROverlayHandle_t h = k_ulOverlayHandleInvalid;
    EVROverlayError e = VROverlay()->FindOverlay(key, &h);
    if (e != VROverlayError_None) return k_ulOverlayHandleInvalid;
    return h;
}

static void show(const char *key, VROverlayHandle_t h) {
    VRTextureBounds_t b{};
    EVROverlayError e1 = VROverlay()->GetOverlayTextureBounds(h, &b);
    float w = 0, curve = 0, texel = 0;
    EVROverlayError e2 = VROverlay()->GetOverlayWidthInMeters(h, &w);
    EVROverlayError e3 = VROverlay()->GetOverlayCurvature(h, &curve);
    EVROverlayError e5 = VROverlay()->GetOverlayTexelAspect(h, &texel);
    float alpha = -1; VROverlay()->GetOverlayAlpha(h, &alpha);
    char name[256] = {0};
    VROverlay()->GetOverlayName(h, name, sizeof name);
    printf("%s (\"%s\"): bounds u %.3f..%.3f v %.3f..%.3f (err %d), width %.2f m (err %d), curvature %.2f (err %d), "
           "texel aspect %.3f (err %d), visible %d, alpha %.2f\n",
           key, name, b.uMin, b.uMax, b.vMin, b.vMax, e1, w, e2, curve, e3, texel, e5,
           VROverlay()->IsOverlayVisible(h), alpha);
}

static void stamp() {
    time_t t = time(nullptr); char s[16]; strftime(s, sizeof s, "%H:%M:%S", localtime(&t)); printf("%s ", s);
}

static bool alive(pid_t pid) { return kill(pid, 0) == 0 || errno == EPERM; }

// True when SteamVR is shutting down (it asks its apps to quit).
static bool quitAsked() {
    VREvent_t ev;
    while (VRSystem()->PollNextEvent(&ev, sizeof ev))
        if (ev.eventType == VREvent_Quit) { VRSystem()->AcknowledgeQuit_Exiting(); return true; }
    return false;
}

static int watch(const char *key, float aspect, pid_t pid, const char *onUp) {
    VROverlayHandle_t h = k_ulOverlayHandleInvalid;
    for (int n = 0;; n++) {
        if (!alive(pid)) { stamp(); printf("game ended before its panel appeared\n"); return 5; }
        if (quitAsked()) { stamp(); printf("SteamVR is closing\n"); return 6; }
        h = find(key);
        VRTextureBounds_t b{};
        if (h != k_ulOverlayHandleInvalid && VROverlay()->GetOverlayTextureBounds(h, &b) == VROverlayError_None) break;
        if (n >= 180) { stamp(); printf("panel %s never appeared\n", key); return 7; }
        sleep(1);
    }
    stamp(); printf("panel up: "); show(key, h);
    if (onUp && *onUp) { fflush(stdout); int r = system(onUp); stamp(); printf("ran on-up command (exit %d)\n", r); }
    if (aspect > 0) {
        EVROverlayError e = VROverlay()->SetOverlayTexelAspect(h, aspect);
        stamp(); printf("aspect %.4f: %s\n", aspect, VROverlay()->GetOverlayErrorNameFromEnum(e));
        float w = 0;
        if (aspect > 1 && VROverlay()->GetOverlayWidthInMeters(h, &w) == VROverlayError_None && w > 0) {
            e = VROverlay()->SetOverlayWidthInMeters(h, w * aspect);
            stamp(); printf("width %.2f -> %.2f m: %s\n", w, w * aspect, VROverlay()->GetOverlayErrorNameFromEnum(e));
        }
        stamp(); show(key, h);
    }
    for (int t = 2;; t += 2) {
        sleep(2);
        if (!alive(pid)) { stamp(); printf("game ended\n"); return 0; }
        if (quitAsked()) { stamp(); printf("SteamVR is closing\n"); return 6; }
        h = find(key);
        if (h == k_ulOverlayHandleInvalid) {
            sleep(3); h = find(key);
            if (h == k_ulOverlayHandleInvalid) { stamp(); printf("panel gone\n"); return 0; }
        }
        float a = 0;
        if (aspect > 0 && VROverlay()->GetOverlayTexelAspect(h, &a) == VROverlayError_None && fabsf(a - aspect) > 0.01f) {
            VROverlay()->SetOverlayTexelAspect(h, aspect);
            stamp(); printf("texel aspect reset to %.3f, set %.4f again\n", a, aspect);
        }
        if (t % 10 == 0 && t <= 120) { stamp(); show(key, h); }
    }
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: widepanel find|get|aspect|width|crop|reset|show|watch <key> ...\n"); return 1; }
    setvbuf(stdout, nullptr, _IOLBF, 0);
    EVRInitError ie = VRInitError_None;
    VR_Init(&ie, VRApplication_Background);
    if (ie != VRInitError_None) { fprintf(stderr, "SteamVR not reachable: %s\n", VR_GetVRInitErrorAsEnglishDescription(ie)); return 2; }
    int rc = 0;
    const char *cmd = argv[1];
    if (!strcmp(cmd, "watch")) {
        if (argc < 5) { fprintf(stderr, "usage: widepanel watch <key> <aspect> <pid> [command]\n"); rc = 1; }
        else rc = watch(argv[2], (float)atof(argv[3]), (pid_t)atoi(argv[4]), argc >= 6 ? argv[5] : nullptr);
    } else if (!strcmp(cmd, "find")) {
        for (int i = 2; i < argc; i++) {
            VROverlayHandle_t h = find(argv[i]);
            if (h != k_ulOverlayHandleInvalid) show(argv[i], h); else printf("%s: none\n", argv[i]);
        }
    } else {
        VROverlayHandle_t h = find(argv[2]);
        if (h == k_ulOverlayHandleInvalid) { printf("%s: none\n", argv[2]); rc = 3; }
        else if (!strcmp(cmd, "get")) show(argv[2], h);
        else if (!strcmp(cmd, "aspect") && argc >= 4) {
            EVROverlayError e = VROverlay()->SetOverlayTexelAspect(h, (float)atof(argv[3]));
            printf("aspect: %s\n", VROverlay()->GetOverlayErrorNameFromEnum(e));
            show(argv[2], h);
            rc = e == VROverlayError_None ? 0 : 4;
        } else if (!strcmp(cmd, "width") && argc >= 4) {
            EVROverlayError e = VROverlay()->SetOverlayWidthInMeters(h, (float)atof(argv[3]));
            printf("width: %s\n", VROverlay()->GetOverlayErrorNameFromEnum(e));
            show(argv[2], h);
            rc = e == VROverlayError_None ? 0 : 4;
        } else if (!strcmp(cmd, "crop") && argc >= 5) {
            VRTextureBounds_t b{0.f, (float)atof(argv[3]), 1.f, (float)atof(argv[4])};
            EVROverlayError e = VROverlay()->SetOverlayTextureBounds(h, &b);
            printf("crop: %s\n", VROverlay()->GetOverlayErrorNameFromEnum(e));
            show(argv[2], h);
            rc = e == VROverlayError_None ? 0 : 4;
        } else if (!strcmp(cmd, "show")) {
            VROverlay()->ShowDashboard(argv[2]);
            printf("asked the dashboard to show %s\n", argv[2]);
        } else if (!strcmp(cmd, "reset")) {
            VRTextureBounds_t b{0.f, 0.f, 1.f, 1.f};
            EVROverlayError e = VROverlay()->SetOverlayTextureBounds(h, &b);
            EVROverlayError e2 = VROverlay()->SetOverlayTexelAspect(h, 1.f);
            printf("reset: %s / %s\n", VROverlay()->GetOverlayErrorNameFromEnum(e), VROverlay()->GetOverlayErrorNameFromEnum(e2));
            show(argv[2], h);
        } else { fprintf(stderr, "unknown command\n"); rc = 1; }
    }
    VR_Shutdown();
    return rc;
}
