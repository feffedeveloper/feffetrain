// FEFFE Train Mod v1.0
// GTA VI 1.0.2.1 on VODKA + ViceHook. Story Mode only. Single source file.
#include "natives.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <cwchar>

enum Mode { OFF, DRIVER, PASSENGER };
static Mode g_mode = OFF;
static volatile bool g_key[256];
static volatile bool g_reqMenu, g_up, g_down, g_enter, g_back;
static bool g_menu = false, g_unstop = false, g_speedo = true;
static int g_sel = 0;
static volatile bool g_reqLights;
static bool g_lights = false, g_wasCab = false;
static Entity g_held{};   // train kept stopped
static HMODULE g_module;
static volatile bool g_reqDrive, g_reqRide, g_reqHorn, g_reqView, g_reqDoors, g_reqHelp;
static bool g_help = false, g_doorsOpen = false, g_seated = false;
static Entity g_train{}, g_parked{};
static int g_cam = 0, g_driveView = 0, g_rideView = 0;
static float g_speed = 0, g_orbit = 0, g_lift = 0, g_dt = 0;
static const float PI = 3.14159265f;

// Key presses are latched once per physical press (no auto-repeat).
static void onKey(DWORD k, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL up) {
    if (k > 255) return;
    g_key[k] = !up;
    if (up || wasDown) return;
    if (k == VK_F6) g_reqDrive = true;
    if (k == 'G') g_reqRide = true;
    if (k == 'H') g_reqHorn = true;
    if (k == 'C') g_reqView = true;
    if (k == 'O') g_reqDoors = true;
    if (k == VK_F9) g_reqHelp = true;
    if (k == VK_F8) g_reqMenu = true;
    if (k == 'L') g_reqLights = true;
    if (k == VK_UP) g_up = true;
    if (k == VK_DOWN) g_down = true;
    if (k == VK_RETURN) g_enter = true;
    if (k == VK_BACK) g_back = true;
}

static Hash joaat(const char* s) {
    Hash h = 0;
    for (; *s; ++s) { char c = *s; if (c >= 'A' && c <= 'Z') c += 32; h += (unsigned char)c; h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; h += h << 15; return h;
}
static float dist2(Vector3 a, Vector3 b) { float x=a.x-b.x, y=a.y-b.y, z=a.z-b.z; return x*x+y*y+z*z; }

// Full 64-bit model key (the natives.h wrapper truncates it).
static uint64_t modelKey(Entity e) { return vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, e); }

// 2 = locomotive, 1 = car, 0 = not a train (keys from ViceHook menu/spawnlist.h).
static int trainKind(uint64_t k) {
    switch (k) {
        case 0x9C1EF98E53D915CFull: case 0xB93E52D4DD9036FFull: case 0x0D9CA116D9C1B64Aull:
        case 0xFC6D3606FCE5C4B4ull: case 0x36D5B35F2DB4DECFull: return 2;
        case 0x9D6CE81487AAFE39ull: case 0x64784D26585B4C19ull: case 0xDDED95FD84DEC483ull:
        case 0x2B33B0680B745963ull: return 1;
    }
    return vh::invoke<BOOL>(0x3E120E8B03F73707ull, k) ? 1 : 0;  // IS_THIS_MODEL_A_TRAIN
}

static int getTrains(Vector3 at, float range, Entity* out, int cap) {
    static Entity all[1024];
    int n = worldGetAll(VH_WORLD_VEHICLES, all, 1024), count = 0;
    if (n > 1024) n = 1024;
    for (int i = 0; i < n && count < cap; ++i)
        if (dist2(at, ENTITY::GET_ENTITY_COORDS(all[i], FALSE)) <= range * range && trainKind(modelKey(all[i])))
            out[count++] = all[i];
    return count;
}

// Driver prefers the locomotive, passenger prefers a passenger car; then the closest.
static bool findTrain(Vector3 me, bool wantCar, Entity* out) {
    Entity list[64];
    int n = getTrains(me, 100.f, list, 64), best = 0; float bestD = 0;
    for (int i = 0; i < n; ++i) {
        int kind = trainKind(modelKey(list[i]));
        int score = wantCar ? 3 - kind : kind;
        float d = dist2(me, ENTITY::GET_ENTITY_COORDS(list[i], FALSE));
        if (score > best || (score == best && d < bestD)) { best = score; bestD = d; *out = list[i]; }
    }
    return n > 0;
}

static Entity g_cars[24]; static int g_carCount = 0;
static void holdTrain(Entity t) {
    g_held = t;
    g_carCount = getTrains(ENTITY::GET_ENTITY_COORDS(t, FALSE), 60.f, g_cars, 24);
    for (int i = 0; i < g_carCount; ++i) ENTITY::SET_ENTITY_AS_MISSION_ENTITY(g_cars[i], TRUE, TRUE);
}
static void releaseTrain() { g_held = Entity{}; g_carCount = 0; }
static bool isHeld(Entity t) {
    for (int i = 0; i < g_carCount; ++i) if (g_cars[i] == t) return true;
    return t == g_held;
}

static bool makeCamera() {
    g_cam = CAM::CREATE_CAMERA(joaat("DEFAULT_SCRIPTED_CAMERA"), TRUE);
    return CAM::DOES_CAM_EXIST(g_cam);
}
static void showCamera(bool on) {
    CAM::SET_CAM_ACTIVE(g_cam, on);
    CAM::RENDER_SCRIPT_CAMS(on, TRUE, 500, TRUE, FALSE, 0);
}

static void startDrive(Ped me) {
    g_driveView = 0; g_wasCab = false;
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    if (!findTrain(at, false, &g_train)) { showNotification("FEFFE Train: no train nearby (100 m)"); return; }
    if (!makeCamera()) { showNotification("FEFFE Train: camera error"); return; }
    g_speed = isHeld(g_train) ? 0.f : ENTITY::GET_ENTITY_SPEED(g_train);
    g_orbit = g_lift = 0;
    ENTITY::SET_ENTITY_INVINCIBLE(me, TRUE);
    g_wasCab = true;   // drive() places the driver
    logLine("FEFFE: driving started");
    VEHICLE::SET_VEHICLE_ENGINE_ON(g_train, TRUE, TRUE, FALSE);
    VEHICLE::SET_TRAIN_STOPS_FOR_STATIONS(g_train, FALSE);
    releaseTrain();
    showCamera(true);
    g_mode = DRIVER; g_reqHorn = false;
    showNotification("FEFFE Train: you are driving!");
}

// The AI keeps driving: we only place the player inside a car.
static void startRide(Ped me) {
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    if (!findTrain(at, true, &g_train)) { showNotification("FEFFE Train: no train nearby (100 m)"); return; }
    if (!makeCamera()) { showNotification("FEFFE Train: camera error"); return; }
    g_seated = false;
    ENTITY::ATTACH_ENTITY_TO_ENTITY(me, g_train, 0, Vector3{0, 0, 1.0f}, Vector3{}, FALSE, FALSE, FALSE, FALSE, 2);
    logLine("FEFFE: riding as passenger");
    if (isHeld(g_train)) showNotification("FEFFE Train: this train is stopped (menu: Release Train)");
    ENTITY::SET_ENTITY_INVINCIBLE(me, TRUE);
    g_rideView = 0; g_orbit = g_lift = 0; showCamera(true);
    g_mode = PASSENGER;
    showNotification("FEFFE Train: enjoy the ride! C = camera, G = get off");
}

static void leave() {
    Ped me = PLAYER::PLAYER_PED_ID();
    showCamera(false);
    CAM::DESTROY_CAM(g_cam, FALSE);
    ENTITY::DETACH_ENTITY(me, TRUE, TRUE);
    if (ENTITY::DOES_ENTITY_EXIST(g_train)) {
        Vector3 p = ENTITY::GET_ENTITY_COORDS(g_train, FALSE);
        float h = ENTITY::GET_ENTITY_HEADING(g_train);  // radians
        p.x += cosf(h) * 4.f; p.y += sinf(h) * 4.f; p.z += 1.f;
        ENTITY::SET_ENTITY_COORDS(me, p, FALSE, FALSE, FALSE, FALSE, 0.f);
        if (g_mode == DRIVER) {
            VEHICLE::SET_TRAIN_CRUISE_SPEED(g_train, 0.f);
            VEHICLE::SET_TRAIN_SPEED(g_train, 0.f);
            VEHICLE::SET_TRAIN_STOPS_FOR_STATIONS(g_train, TRUE);
            holdTrain(g_train);
        }
    }
    ENTITY::SET_ENTITY_COLLISION(me, TRUE, TRUE, TRUE);
    ENTITY::SET_ENTITY_VISIBLE(me, TRUE);
    ENTITY::SET_ENTITY_INVINCIBLE(me, FALSE);
    g_mode = OFF;
}

static void setDoors(Entity around, bool open) {
    Entity cars[32];
    int n = getTrains(ENTITY::GET_ENTITY_COORDS(around, FALSE), 60.f, cars, 32);
    for (int i = 0; i < n; ++i) {
        int doors = VEHICLE::GET_NUMBER_OF_VEHICLE_DOORS(cars[i]);
        if (doors <= 0 || doors > 8) doors = 4;
        for (int d = 0; d < doors; ++d) {
            if (open) VEHICLE::SET_VEHICLE_DOOR_OPEN(cars[i], d, FALSE, FALSE);
            else VEHICLE::SET_VEHICLE_DOOR_SHUT(cars[i], d, FALSE);
        }
    }
    g_doorsOpen = open && n > 0;
}

static void toggleDoors(Ped me) {
    Entity t = g_train;
    if (g_mode == OFF && !findTrain(ENTITY::GET_ENTITY_COORDS(me, FALSE), true, &t)) {
        showNotification("FEFFE Train: no train nearby"); return;
    }
    if (ENTITY::GET_ENTITY_SPEED(t) > 2.f) { showNotification("FEFFE Train: slow down to use the doors"); return; }
    g_train = t;
    setDoors(t, !g_doorsOpen);
    showNotification(g_doorsOpen ? "FEFFE Train: doors opening" : "FEFFE Train: doors closed");
}

// One clean whistle per press, with a cooldown so sounds never stack.
static wchar_t g_hornPath[MAX_PATH + 32];
static void findHorn() {
    GetModuleFileNameW(g_module, g_hornPath, MAX_PATH);
    wchar_t* slash = wcsrchr(g_hornPath, L'\\');
    wcscpy(slash ? slash + 1 : g_hornPath, L"FeffeTrain_horn.wav");
}
static void horn(const VhPad& pad) {
    static bool padWasDown = false;
    static ULONGLONG ready = 0;
    bool padDown = (pad.buttons & 0x1000) != 0;
    bool pressed = g_reqHorn || (padDown && !padWasDown);
    g_reqHorn = false; padWasDown = padDown;
    if (!pressed || GetTickCount64() < ready) return;
    if (!audioPlay(g_hornPath, 1.f, FALSE)) {
        char why[128] = "FEFFE: horn failed: "; audioError(why + 20, 100); logLine(why);
    }
    ready = GetTickCount64() + 2400;
}

static float aspect() {
    RECT r{}; HWND w = GetForegroundWindow();
    if (w && GetClientRect(w, &r) && r.bottom > 0) return (float)r.right / r.bottom;
    return 16.f / 9.f;
}

// "Cab" speedometer: half dial, green progress, red needle. Title inside.
static void hud(float kmh, const char* state) {
    if (!g_speedo) return;
    const float cx = 0.865f, cy = 0.875f, r = 0.14f, a = aspect();
    auto px = [&](float g, float k) { return cx + cosf(g) * r * k / a; };
    auto py = [&](float g, float k) { return cy + sinf(g) * r * k; };
    auto arc = [&](float from, float to, float k0, float k1, uint32_t color) {
        int n = (int)((to - from) / 0.16f) + 1;
        for (int i = 0; i < n; ++i) {
            float g = from + (to - from) * i / n, e = from + (to - from) * (i + 1) / n;
            float v[8] = {px(g,k0), py(g,k0), px(g,k1), py(g,k1), px(e,k1), py(e,k1), px(e,k0), py(e,k0)};
            drawPoly(v, 4, color);
        }
    };
    float tip = PI + PI * fminf(kmh / 200.f, 1.f);
    arc(PI, 2 * PI, .975f, 1.f, 0xFFFFFF55);
    if (tip > PI) arc(PI, tip, .89f, 1.f, 0x37D67AFF);
    for (int i = 0; i <= 10; ++i) {
        float g = PI + PI * i / 10.f;
        drawLine(px(g, .79f), py(g, .79f), px(g, .855f), py(g, .855f), 0.0022f, 0xFFFFFF90);
    }
    drawLine(px(tip, .72f), py(tip, .72f), px(tip, 1.05f), py(tip, 1.05f), 0.0055f, 0xFF3B47FF);

    char s[16];
    snprintf(s, sizeof s, "%.0f", kmh);
    drawTextFont(s, cx, cy - .086f, 0.082f, 0xFFFFFFFF, 1, 2);
    drawText("KM/H", cx, cy + .002f, 0.018f, 0xFFFFFF90, 1);
    drawTextFont("FEFFE TRAIN", cx, cy + .028f, 0.022f, 0xF0C86EFF, 1, 1);
    if (state[0] == 'B') drawText("BRAKE", cx, cy + .056f, 0.015f, 0xFF3B47FF, 1);
}

static void help() {
    static const char* lines[] = {
        "FEFFE TRAIN - CONTROLS", "F6: drive / leave", "G: ride as passenger / get off",
        "W / S: throttle / brake-reverse", "Space: emergency brake", "H: horn", "C: camera",
        "Mouse / arrows: look around, wheel: zoom", "O: open / close doors", "F8: menu", "L: lights", "F9: hide this help"};
    for (int i = 0; i < 12; ++i)
        drawText(lines[i], 0.015f, 0.30f + i * 0.028f, i ? 0.019f : 0.022f, i ? 0xFFFFFFFF : 0xFFD700FF, 0);
}

// Free look: mouse rotates the camera, wheel zooms. Works from movement, not cursor position.
static float g_zoom = 1.f;
static void mouseLook() {
    static float lastX = 0, lastY = 0; static int lastWheel = 0; static ULONGLONG lastAt = 0;
    if (g_menu) return;
    RECT clip{}; CURSORINFO ci{}; ci.cbSize = sizeof ci;
    bool hidden = GetCursorInfo(&ci) && !(ci.flags & CURSOR_SHOWING);
    bool held = hidden || (GetClipCursor(&clip) && clip.right - clip.left <= 4 && clip.bottom - clip.top <= 4);
    blockGameInput(held ? VH_BLOCK_MOUSE_POINTER : VH_BLOCK_MOUSE);
    VhMouse m{}; m.size = sizeof m;
    if (!getMouseState(&m)) return;
    ULONGLONG now = GetTickCount64();
    float dx = m.x - lastX, dy = m.y - lastY; int notches = (m.wheel - lastWheel) / 120;
    bool fresh = now - lastAt > 200;
    lastX = m.x; lastY = m.y; lastAt = now;
    if (fresh) { lastWheel = m.wheel; return; }
    lastWheel += notches * 120;
    g_zoom = fmaxf(.45f, fminf(2.5f, g_zoom - notches * .12f));
    if (fabsf(dx) > .3f || fabsf(dy) > .3f) return;
    g_orbit -= dx * 3.5f;
    g_lift = fmaxf(-3.f, fminf(18.f, g_lift + dy * 16.f));
}
// Point beside/ahead of the train, computed from its heading (only camera calls that are proven here).
static Vector3 rel(Entity e, float right, float fwd, float up) {
    Vector3 p = ENTITY::GET_ENTITY_COORDS(e, FALSE);
    float h = ENTITY::GET_ENTITY_HEADING(e), c = cosf(h), sn = sinf(h);
    return Vector3{p.x + c * right - sn * fwd, p.y + sn * right + c * fwd, p.z + up};
}

static float g_camYaw = 0, g_camOrbit = 0, g_camZoom = 1, g_camLift = 0;
static void smoothCamera(bool reset) {
    float h = ENTITY::GET_ENTITY_HEADING(g_train);
    float k = reset ? 1.f : 1.f - expf(-g_dt * 5.f), turn = atan2f(sinf(h - g_camYaw), cosf(h - g_camYaw));
    g_camYaw += turn * k;
    k = reset ? 1.f : 1.f - expf(-g_dt * 12.f);
    g_camOrbit += (g_orbit - g_camOrbit) * k; g_camZoom += (g_zoom - g_camZoom) * k; g_camLift += (g_lift - g_camLift) * k;
}

static void drive(const VhPad& pad) {
    mouseLook();
    for (int k : {(int)'W', (int)'S', VK_SPACE, (int)'C', VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN}) blockGameKey(k);
    float thr = (g_key['W'] ? 1.f : 0.f) - (g_key['S'] ? 1.f : 0.f) + (pad.rightTrigger - pad.leftTrigger) / 255.f;
    bool brake = g_key[VK_SPACE] || (pad.buttons & 0x2000);
    // S brakes to a full stop and holds; release and press again to reverse.
    static bool locked = false;
    if (thr >= -0.05f) locked = false;
    if (brake) g_speed -= copysignf(fminf(fabsf(g_speed), 14.f * g_dt), g_speed);
    else if (thr < 0 && g_speed > 0) { g_speed = fmaxf(0.f, g_speed + thr * 9.f * g_dt); if (g_speed == 0) locked = true; }
    else if (!locked) g_speed += thr * 5.f * g_dt;
    g_speed = fmaxf(-11.f, fminf(55.f, g_speed));
    VEHICLE::SET_TRAIN_CRUISE_SPEED(g_train, g_speed);
    VEHICLE::SET_TRAIN_SPEED(g_train, g_speed);
    Ped me = PLAYER::PLAYER_PED_ID();
    blockGameKey('F');
    if (g_reqView) g_driveView = (g_driveView + 1) % 4;
    if (abs(pad.thumbRX) > 8000 && !g_menu) g_orbit -= pad.thumbRX / 32767.f * 1.8f * g_dt;
    if (abs(pad.thumbRY) > 8000 && !g_menu) g_lift += pad.thumbRY / 32767.f * 5.f * g_dt;
    if (!g_menu) g_orbit += ((g_key[VK_LEFT] ? 1 : 0) - (g_key[VK_RIGHT] ? 1 : 0)) * 1.8f * g_dt;
    if (!g_menu) g_lift += ((g_key[VK_UP] ? 1 : 0) - (g_key[VK_DOWN] ? 1 : 0)) * 5.f * g_dt;
    g_lift = fmaxf(-3.f, fminf(18.f, g_lift));

    static int shownView = -1;
    smoothCamera(g_wasCab);
    if (shownView != g_driveView || g_wasCab) {
        bool cab = g_driveView == 3;
        ENTITY::SET_ENTITY_VISIBLE(me, cab);
        ENTITY::ATTACH_ENTITY_TO_ENTITY(me, g_train, 0, Vector3{0, cab ? 5.f : 0.f, 1.f}, Vector3{}, FALSE, FALSE, FALSE, FALSE, 2);
        shownView = g_driveView; g_wasCab = false;
    }
    if (g_driveView == 3) {
        float o = 0.55f + g_camOrbit;
        CAM::SET_CAM_COORD(g_cam, rel(g_train, sinf(o) * 2.6f * g_camZoom, 5.f + cosf(o) * 2.6f * g_camZoom, 1.8f + g_camLift * 0.08f), FALSE);
        CAM::POINT_CAM_AT_COORD(g_cam, rel(g_train, 0.f, 5.f, 1.4f));
        CAM::SET_CAM_FOV(g_cam, 60.f);
    } else {
        Vector3 p = ENTITY::GET_ENTITY_COORDS(g_train, FALSE);
        float y = g_camYaw + g_camOrbit, fx = -sinf(y), fy = cosf(y);
        const float back[3] = {18.f, 32.f, -10.f}, up[3] = {6.f, 11.f, 3.5f};
        float ahead = g_driveView == 2 ? 60.f : 6.f, dist = back[g_driveView] * g_camZoom;
        CAM::SET_CAM_COORD(g_cam, Vector3{p.x - fx * dist, p.y - fy * dist, p.z + fmaxf(2.5f, up[g_driveView] + g_camLift)}, FALSE);
        CAM::POINT_CAM_AT_COORD(g_cam, Vector3{p.x + fx * ahead, p.y + fy * ahead, p.z + 2.f});
        CAM::SET_CAM_FOV(g_cam, 55.f + fabsf(g_speed) * 0.25f);
    }
    hud(ENTITY::GET_ENTITY_SPEED(g_train) * 3.6f, brake ? "BRAKE" : thr > 0 ? "THROTTLE" : thr < 0 ? "REVERSE / SLOW" : "COASTING");
}

// Passenger cameras: 0 = interior, 1 = cinematic, 2 = normal game camera.
static void ride() {
    blockGameKey('C');
    if (g_reqView) { g_rideView = (g_rideView + 1) % 3; showCamera(g_rideView != 2); }
    if (g_rideView != 2) {
        bool in = g_rideView == 0;
        mouseLook();
        float sn = sinf(g_orbit), cs = cosf(g_orbit), far_ = 18.f * g_zoom;
        CAM::SET_CAM_COORD(g_cam, in ? rel(g_train, 0.f, -4.f, 2.3f) : rel(g_train, sn * far_, cs * far_, fmaxf(2.f, 4.f + g_lift)), FALSE);
        CAM::POINT_CAM_AT_COORD(g_cam, in ? rel(g_train, -sn * 8.f, -4.f + cs * 8.f, 2.f - g_lift * .4f) : rel(g_train, 0.f, 0.f, 2.f));
        CAM::SET_CAM_FOV(g_cam, in ? 70.f : 45.f);
    }
    hud(ENTITY::GET_ENTITY_SPEED(g_train) * 3.6f, "PASSENGER");
}

static void toggleHold(Ped me) {
    if (g_carCount) {
        for (int i = 0; i < g_carCount; ++i) if (ENTITY::DOES_ENTITY_EXIST(g_cars[i])) VEHICLE::SET_TRAIN_CRUISE_SPEED(g_cars[i], 12.f);
        releaseTrain(); showNotification("FEFFE Train: train released"); return;
    }
    if (g_mode == DRIVER) { g_speed = 0; showNotification("FEFFE Train: stopped"); return; }
    Entity t = g_train;
    if (g_mode == OFF && !findTrain(ENTITY::GET_ENTITY_COORDS(me, FALSE), false, &t)) {
        showNotification("FEFFE Train: no train nearby"); return;
    }
    holdTrain(t); showNotification("FEFFE Train: train stopped");
}
static void keepStopped() {
    if (g_carCount == 0) return;
    for (int i = 0; i < g_carCount; ++i) {
        if (!ENTITY::DOES_ENTITY_EXIST(g_cars[i])) continue;
        VEHICLE::SET_TRAIN_CRUISE_SPEED(g_cars[i], 0.f);
        VEHICLE::SET_TRAIN_SPEED(g_cars[i], 0.f);
    }
}

static void applyUnstoppable(bool on) {
    Entity list[64];
    int n = getTrains(ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), FALSE), 100000.f, list, 64);
    for (int i = 0; i < n; ++i) {
        ENTITY::SET_ENTITY_INVINCIBLE(list[i], on);
        VEHICLE::SET_TRAIN_STOPS_FOR_STATIONS(list[i], !on);
        if (!(g_mode == DRIVER && list[i] == g_train) && !isHeld(list[i])) VEHICLE::SET_TRAIN_CRUISE_SPEED(list[i], on ? 35.f : 15.f);
    }
}

// ---------- Lights, unstoppable ----------
static bool targetTrain(Ped me, Entity* out) {
    if (g_mode != OFF) { *out = g_train; return true; }
    if (findTrain(ENTITY::GET_ENTITY_COORDS(me, FALSE), false, out)) return true;
    showNotification("FEFFE Train: no train nearby"); return false;
}
static void toggleLights(Ped me) {
    Entity t{}, cars[32];
    if (!targetTrain(me, &t)) return;
    g_lights = !g_lights;
    int n = getTrains(ENTITY::GET_ENTITY_COORDS(t, FALSE), 60.f, cars, 32);
    for (int i = 0; i < n; ++i) {
        VEHICLE::SET_VEHICLE_LIGHTS(cars[i], g_lights ? 2 : 1);
        VEHICLE::SET_VEHICLE_INTERIORLIGHT(cars[i], g_lights);
        VEHICLE::SET_VEHICLE_FULLBEAM(cars[i], g_lights);
    }
    showNotification(g_lights ? "FEFFE Train: lights on" : "FEFFE Train: lights off");
}
// Every frame: AI trains keep their speed and whatever is in front gets thrown aside.
static void unstoppable(ULONGLONG now) {
    static Entity list[64], near_[1024];
    static int n = 0;
    static ULONGLONG refresh = 0, sweep = 0;
    if (now >= refresh) {
        refresh = now + 1000;
        n = getTrains(ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), FALSE), 100000.f, list, 64);
    }
    for (int i = 0; i < n; ++i) {
        if (!ENTITY::DOES_ENTITY_EXIST(list[i]) || isHeld(list[i]) || (g_mode == DRIVER && list[i] == g_train)) continue;
        VEHICLE::SET_TRAIN_CRUISE_SPEED(list[i], 25.f);
        VEHICLE::SET_TRAIN_SPEED(list[i], 25.f);
    }
    if (now < sweep) return;
    sweep = now + 100;
    int m = worldGetAll(VH_WORLD_VEHICLES, near_, 1024);
    for (int i = 0; i < m && i < 1024; ++i) {
        if (trainKind(modelKey(near_[i]))) continue;
        Vector3 v = ENTITY::GET_ENTITY_COORDS(near_[i], FALSE);
        for (int k = 0; k < n; ++k) {
            if (!ENTITY::DOES_ENTITY_EXIST(list[k])) continue;
            if (dist2(v, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(list[k], Vector3{0.f, 14.f, 0.f})) > 11.f * 11.f) continue;
            float h = ENTITY::GET_ENTITY_HEADING(list[k]);
            ENTITY::SET_ENTITY_VELOCITY(near_[i], Vector3{cosf(h) * 18.f, sinf(h) * 18.f, 8.f});
            break;
        }
    }
}

// ---------- Menu ----------
static const int ITEMS = 8;
static void select(Ped me) {
    switch (g_sel) {
        case 0: g_menu = false; if (g_mode != OFF) leave(); startDrive(me); break;
        case 1: g_menu = false; if (g_mode != OFF) leave(); startRide(me); break;
        case 2: toggleHold(me); break;
        case 3: g_unstop = !g_unstop; applyUnstoppable(g_unstop); break;
        case 4: toggleDoors(me); break;
        case 5: toggleLights(me); break;
        case 6: g_speedo = !g_speedo; break;
        case 7: g_help = !g_help; break;
    }
}
static void quad(float l, float t, float w, float h, uint32_t c) {
    float v[8] = {l, t, l + w, t, l + w, t + h, l, t + h};
    drawPoly(v, 4, c);
}
static void ball(float x, float y, float r, float a, uint32_t c) {
    float v[20];
    for (int i = 0; i < 10; ++i) { float g = i * PI / 5; v[i*2] = x + cosf(g) * r / a; v[i*2+1] = y + sinf(g) * r; }
    drawPoly(v, 10, c);
}
static void drawMenu() {
    const float a = aspect(), x = 0.030f, y = 0.110f, w = 0.215f, row = 0.035f, pad = 0.009f;
    const float tag = y + 0.092f, title = tag + 0.028f, cat = title + 0.046f;
    const float list = cat + 0.030f, foot = list + ITEMS * row + 0.004f, end = foot + 0.060f;

    // banner: dark gradient with an amber stripe
    for (int i = 0; i < 12; ++i) {
        uint32_t c = ((uint32_t)(0x14 + i) << 24) + ((0x18 + i * 2) << 16) + ((0x22 + i * 3) << 8) + 0xFF;
        quad(x, y + i * 0.092f / 12, w, 0.092f / 12 + 0.0006f, c);
    }
    quad(x, y + 0.089f, w, 0.003f, 0xFFB020FF);
    drawTextFont("FEFFE TRAIN", x + w / 2 + 0.0016f, y + 0.026f, 0.047f, 0x000000A0, 1, 1);
    drawTextFont("FEFFE TRAIN", x + w / 2, y + 0.023f, 0.047f, 0xFFFFFFFF, 1, 1);

    quad(x, tag, w, 0.028f, 0x12070CF2);
    drawTextFont("TRAIN CONTROL", x + pad, tag + 0.006f, 0.017f, 0xFFB020FF, 0, 1);
    drawText("v1.0", x + w - 0.028f, tag + 0.007f, 0.014f, 0xFFFFFF80, 1);

    char count[16]; snprintf(count, sizeof count, "%d / %d", g_sel + 1, ITEMS);
    quad(x, title, w, 0.046f, 0x0A0A0EF8);
    drawTextFont("MAIN MENU", x + pad, title + 0.009f, 0.029f, 0xFFFFFFFF, 0, 2);
    drawText(count, x + w - 0.018f, title + 0.015f, 0.015f, 0xFFFFFFB0, 1);
    quad(x, cat, w, 0.030f, 0x121016F0);
    drawText("HOME", x + pad, cat + 0.007f, 0.015f, 0xFFFFFF70, 0);

    const char* names[ITEMS] = {"Drive a Train", "Ride a Train", g_carCount ? "Release Train" : "Stop Train",
        "Unstoppable Trains", "Doors", "Train Lights", "Speedometer", "Controls Help"};
    static const char* desc[ITEMS][2] = {
        {"Take the controls of the", "train next to you."}, {"Ride the train next to you", "as a passenger."},
        {"The train stays still until", "you release or drive it."}, {"Trains never stop: obstacles", "get thrown out of the way."},
        {"Open or close the doors when", "the train is slow."}, {"Headlights and cabin lights", "on or off."},
        {"Show or hide the km/h gauge.", ""}, {"Show or hide the key list.", ""}};
    quad(x, list, w, foot - list, 0x121016E8);
    for (int i = 0; i < ITEMS; ++i) {
        float ry = list + i * row;
        bool on = i == g_sel;
        if (on) {
            quad(x, ry, w, row, 0x8A5A0AF0);
            quad(x, ry, 0.0025f, row, 0xFFB020FF);
        }
        drawText(names[i], x + pad + 0.002f, ry + 0.007f, 0.020f, 0xFFFFFFFF, 0);
        const char* tag = i == 3 ? (g_unstop ? "ON" : "OFF") : i == 5 ? (g_lights ? "ON" : "OFF")
                        : i == 6 ? (g_speedo ? "ON" : "OFF") : i == 7 ? (g_help ? "ON" : "OFF") : ">";
        uint32_t tc = tag[0] == '>' ? (on ? 0xFFFFFFFF : 0xFFFFFF70) : tag[1] == 'F' ? 0xFF7A85FF : 0x5CF29AFF;
        drawText(tag, x + w - 0.020f, ry + 0.007f, 0.019f, tc, 1);
    }
    quad(x, foot - 0.002f, w, 0.002f, 0xFFB020FF);
    quad(x, foot, w, end - foot, 0x0A0A0EF8);
    drawText(desc[g_sel][0], x + pad, foot + 0.010f, 0.017f, 0xFFFFFFC0, 0);
    drawText(desc[g_sel][1], x + pad, foot + 0.032f, 0.017f, 0xFFFFFFC0, 0);
}

static void menuTick(Ped me, VhPad& pad) {
    static unsigned prev = 0;
    unsigned now = pad.buttons, hit = now & ~prev; prev = now;
    bool combo = (now & 0x0100) && (hit & 0x0008);   // LB + D-pad right
    if (g_reqMenu || combo) g_menu = !g_menu;
    if (g_menu) {
        for (int k : {VK_F8, VK_UP, VK_DOWN, VK_RETURN, VK_BACK}) blockGameKey(k);
        if (g_up || (hit & 0x0001)) g_sel = (g_sel + ITEMS - 1) % ITEMS;
        if (g_down || (hit & 0x0002)) g_sel = (g_sel + 1) % ITEMS;
        if (g_back || (hit & 0x2000)) g_menu = false;
        else if (g_enter || (hit & 0x1000)) select(me);
        pad = VhPad{};               // the pad belongs to the menu
        g_reqHorn = false;
    }
    g_reqMenu = g_up = g_down = g_enter = g_back = false;
}

static void scriptMain() {
    showNotification("FEFFE Train Mod v1.0 loaded (F8 = menu)");
    findHorn();
    ULONGLONG last = GetTickCount64(), scan = 0;
    for (;;) {
        ULONGLONG now = GetTickCount64();
        g_dt = fminf((now - last) / 1000.f, 0.1f); last = now;
        Ped me = PLAYER::PLAYER_PED_ID();
        VhPad pad{}; getPadState(&pad);
        menuTick(me, pad);
        keepStopped();
        if (g_unstop) unstoppable(now);
        if (g_reqLights) { g_reqLights = false; toggleLights(me); }
        if (now >= scan) {   // remember rail spots and keep trains unstoppable (every 3 s, cheap)
            scan = now + 3000;
            if (g_unstop) applyUnstoppable(true);
        }

        if (g_mode != OFF && !ENTITY::DOES_ENTITY_EXIST(g_train)) { leave(); showNotification("FEFFE Train: train lost"); }
        if (g_reqHelp) { g_reqHelp = false; g_help = !g_help; }
        if (g_reqDrive) { g_reqDrive = false; if (g_mode != OFF) leave(); else startDrive(me); }
        if (g_reqRide) { g_reqRide = false; if (g_mode == PASSENGER) leave(); else if (g_mode == OFF) startRide(me); }
        if (g_reqDoors) { g_reqDoors = false; toggleDoors(me); }

        if (g_mode != OFF) {
            blockGameKey(VK_F6); blockGameKey('G'); blockGameKey('O'); blockGameKey('H'); blockGameKey('L');
            horn(pad);
            if (g_mode == DRIVER) drive(pad); else ride();
            if (g_doorsOpen && ENTITY::GET_ENTITY_SPEED(g_train) > 3.f) setDoors(g_train, false);
        }
        if (g_menu) drawMenu();
        else if (g_help) help();
        g_reqHorn = g_reqView = false;
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE m, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_module = m; scriptRegister(m, scriptMain); keyboardHandlerRegister(onKey); }
    else if (reason == DLL_PROCESS_DETACH) { keyboardHandlerUnregister(onKey); scriptUnregister(m); }
    return TRUE;
}
