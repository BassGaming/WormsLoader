// FirstPerson: see the match through the eyes of the worm whose turn it is. Only changes the picture. Addresses: decomp/README.md.
#include <windows.h>
#include "view.h"
#include "wormsloader.h"

static const WL_Api* api;
static bool* s_on;
static float *s_fov, *s_ahead;

static const WL_ModInfo kInfo = {
    "FirstPerson", "0.1.2", "BassGaming",
    "See the match through the eyes of the worm whose turn it is. The view turns with the worm and follows your aim. "
    "Press V to switch between first person and the normal camera. Only changes your own picture.",
    true, "WormsClanWars", // client-only: changes the picture, not the match
};

template <class T> static T& at(DWORD va) { return *(T*)va; } // no ASLR
template <class T> static T& at(BYTE* p, int off) { return *(T*)(p + off); }

// ---- the worm -------------------------------------------------------------------------------------
static BYTE* worm_on_turn() {
    BYTE *worms = at<BYTE*>(0x195081c), *turn = at<BYTE*>(0x194f6b0);
    if (!worms || !turn || !at<BYTE*>(0x194f6c8)) return nullptr;
    const unsigned i = at<unsigned>(turn, 0x3c);
    if (i >= at<unsigned>(worms, 0x20) || i >= 16) return nullptr;
    BYTE* w = at<BYTE*>(worms, 0x2c + 4 * i);
    const bool playing = w && at<WORD>(w, 0x2c) != 0xffff && (at<int>(w, 0x38) ^ at<int>(0xed66a4)) > 0 && (at<BYTE>(w, 0x1a0) & 1);
    return playing ? w : nullptr;
}

// Where it looks: along the aim while the crosshair is up, else straight ahead. Angles in radians, yaw 0 = right, -pi = left:
// so it turns around past the scenery, towards the normal camera there is nothing.
static void look_of(BYTE* w, float* yaw, float* pitch) {
    *yaw = at<int>(w, 0x50) ? 0 : -kPi;
    *pitch = 0;
    BYTE *hud = at<BYTE*>(0x1950780), *reticle = hud ? at<BYTE*>(hud, 0xfc) : nullptr;
    if (reticle && at<BYTE>(reticle, 5)) *pitch = aim_pitch(at<float>(reticle, 0x34), at<float>(reticle, 0x38));
}

static bool __stdcall solid(float x, float y) { // is there land? Changes nothing
    BYTE* land = at<BYTE*>(0x1950854);
    if (!land) return false;
    land += 0x28;
    int hit;
    __asm {
        push esi
        push edi
        push ebx
        mov esi, land
        push y
        push x
        mov eax, 0x7973c0
        call eax
        mov hit, eax
        pop ebx
        pop edi
        pop esi
    }
    return hit != 0;
}

// ---- the finished picture --------------------------------------------------------------------------
// The game shows it on a rectangle in the world, in the plane the worms move in (z = 0), which is made for the normal camera.
// SmokeEffect: +0x84 corners, +0x60 where its smoke is on them, +0x88 the shape. From the side there is nothing to see of it: black.
static BYTE* s_turned; // the SmokeEffect whose rectangle faces our camera, null = none

static float* vertices(BYTE* set) { // to write all of them, the way the game does at 0x7827ae
    set[0xb] |= 2;
    BYTE*& data = at<BYTE*>(set, 0x2c);
    if (at<WORD>(data, 4) == 1) { at<WORD>(data, 0x1c)++; return (float*)(data + 0x20); }
    return ((float*(__cdecl*)(BYTE**, int, int, int))0x59be10)(&data, at<int>(data, 0x18), 1, 1);
}

static bool place_picture(BYTE* effect, const float* corners) {
    BYTE *set = effect ? at<BYTE*>(effect, 0x84) : nullptr, *uv = effect ? at<BYTE*>(effect, 0x60) : nullptr, *shape = effect ? at<BYTE*>(effect, 0x88) : nullptr;
    if (!set || !uv || !shape || !at<BYTE*>(shape, 0x48)) return false;
    if (!at<BYTE*>(set, 0x2c) || !at<BYTE*>(uv, 0x2c) || at<int>(at<BYTE*>(set, 0x2c), 0x18) != 48 || at<int>(at<BYTE*>(uv, 0x2c), 0x18) != 32) return false;
    memcpy(vertices(set), corners, 48);
    at<BYTE*>(shape, 0x48)[0xb] |= 2;
    return true;
}

static void turn_picture(const float* corners) {
    BYTE* effect = at<BYTE*>(0x1950874);
    if (!place_picture(effect, corners)) return;
    s_turned = effect;
    static const float no_smoke[8] = {.5f, -1, .5f, -1, .5f, -1, .5f, -1}; // the smoke is a flat picture for the normal camera
    memcpy(vertices(at<BYTE*>(effect, 0x60)), no_smoke, sizeof no_smoke);
}

static void picture_back() {
    BYTE* effect = at<BYTE*>(0x1950874);
    static const float corners[12] = {-1024, -1024, 0, -1024, 1024, 0, 2048, -1024, 0, 2048, 1024, 0}; // as at 0x7826a0
    if (s_turned && s_turned == effect && place_picture(effect, corners)) __asm { // and its smoke: edi = SmokeEffect
        mov edi, effect
        mov eax, 0x7836b0
        call eax
    }
    s_turned = nullptr;
}

// ---- the camera -----------------------------------------------------------------------------------
// The scene camera (XCamera): matrices from +0x14, frustum +0x104, position +0x120, look-at +0x12c, up +0x138, flags to +0x147.
constexpr int kState = 0x14, kStateSize = 0x148 - 0x14;
static BYTE s_game[kStateSize]; // the game's own camera while ours is in its place
static BYTE* s_camera;          // the camera that holds ours, null = none
static int s_idle;              // frames drawn since the camera update
static View s_view;
static double s_last; // time of the last first person frame

typedef int(__stdcall* Tick_t)(BYTE*, DWORD);
static Tick_t o_tick;

static void set(BYTE* camera, int slot, const float* value) { at<HRESULT(__stdcall*)(BYTE*, const float*)>(at<BYTE*>(camera, 0), slot)(camera, value); }

static void game_camera_back(BYTE* camera) {
    if (s_camera && s_camera == camera) memcpy(camera + kState, s_game, kStateSize);
    s_camera = nullptr;
}

// SmokeEffect: take the camera's values for the finished picture, once per frame. Blur and colours divide by the camera's distance
// from the worms' plane, which is 0 for ours: no blur, and the colours of the foreground.
static void __fastcall h_effect(BYTE* effect, int, BYTE* camera) {
    ((void(__fastcall*)(BYTE*, int, BYTE*))0x7821d0)(effect, 0, camera);
    if (!s_camera) return;
    if (++s_idle > 3) { game_camera_back(camera); picture_back(); return; } // no camera update any more: the match was left
    at<float>(at<BYTE*>(effect, 0x98), 0x2c) = 0; // blur per depth
    at<float>(at<BYTE*>(effect, 0xa4), 0x2c) = 1; // the depth that is sharp
    at<float>(at<BYTE*>(effect, 0xb4), 0x20) = 2; // from this depth on background, and how long it takes: never
    at<float>(at<BYTE*>(effect, 0xb4), 0x24) = 1;
}

// The game's camera update, once per frame before anything is drawn. It continues from the camera's last place, so it gets that back first.
static int __stdcall h_tick(BYTE* man, DWORD now) {
    BYTE* camera = at<BYTE*>(man, 0x20);
    game_camera_back(camera);
    s_idle = 0;
    const int result = o_tick(man, now);
    camera = at<BYTE*>(man, 0x20);
    BYTE* w = *s_on && camera ? worm_on_turn() : nullptr;
    if (!w) { s_last = 0; picture_back(); return result; }

    const BYTE* body = at<BYTE*>(0x194f6c8) + at<WORD>(w, 0x2c) * 0xa4 + 0xa01f0;
    const float *pos = (const float*)(body + 0x50), *half = (const float*)(body + 0x14);
    float yaw, pitch;
    look_of(w, &yaw, &pitch);
    const double t = api->time();
    s_view.follow(pos[0], pos[1], yaw, pitch, s_last ? (float)(t - s_last) : -1);
    s_last = t;

    // The worm's skin reaches 2.3 to 4.6 from its middle, the Heavy's most, and its box only 2. Big worms (Chaos Mode) need more room.
    const float up = half[1] * .5f, ahead = room_ahead(solid, s_view.x, s_view.y + up, cosf(s_view.yaw), *s_ahead * half[0] / 2);

    memcpy(s_game, camera + kState, kStateSize);
    static BYTE* told;
    static int lines;
    if (told != w && lines++ < 30) { // once per turn, to check the picture against
        const float *from = &at<float>(camera, 0x120), *to = &at<float>(camera, 0x12c);
        api->log("[FirstPerson] worm at %.1f %.1f, half size %.1f %.1f, yaw %.2f, pitch %.2f, eye %.1f ahead; game camera %.0f %.0f %.0f looks at %.0f %.0f %.0f", pos[0], pos[1], half[0], half[1], yaw, pitch, ahead, from[0], from[1], from[2], to[0], to[1], to[2]);
    }
    told = w;
    s_camera = camera;
    float frustum[7], eye[3], target[3];
    memcpy(frustum, camera + 0x104, sizeof frustum); // left, right, bottom, top at distance 1, near, far, orthographic
    first_person_lens(frustum, *s_fov);
    s_view.eye(up, ahead, eye, target);
    const float upright[3] = {0, 1, 0};
    set(camera, 0x2c, frustum);
    set(camera, 0x30, eye);
    set(camera, 0x34, target);
    set(camera, 0x38, upright);
    float corners[12];
    s_view.screen(eye, frustum, 1000, corners); // about as far as from the normal camera: the water's waves count on it
    turn_picture(corners);
    return result;
}

// ---- the crosshair --------------------------------------------------------------------------------
// The game draws it at the gun's place on screen + length * grow * aim direction. In first person the aim is the middle of the screen.
static void __cdecl centre_reticle(BYTE* reticle, float grow, float* out) {
    BYTE* gui = at<BYTE*>(0x194e8a4);
    const float away = at<float>(reticle, 0x20) * grow;
    out[0] = at<float>(gui, 0x1fc) / 2 - away * at<float>(reticle, 0x34);
    out[1] = at<float>(gui, 0x200) / 2 - away * at<float>(reticle, 0x38);
    out[2] = 0;
}
// Instead of World to GUI position (cdecl(world, out), eax = camera) at 0x896069; esi = HudReticle.
static __declspec(naked) void reticle_stub() {
    __asm {
        cmp s_camera, 0
        jne ours
        push 0xb5ec20
        ret
    ours:
        mov ecx, [esp + 0x24] // grow, a local of the game's function
        mov edx, [esp + 8]
        push edx
        push ecx
        push esi
        call centre_reticle
        add esp, 12
        ret
    }
}

static void on_toggle(void*) { *s_on = !*s_on; }

extern "C" __declspec(dllexport) const WL_ModInfo* WL_GetModInfo() { return &kInfo; }

extern "C" __declspec(dllexport) void WL_ModInit(const WL_Api* a) {
    api = a;
    s_on = api->setting_bool("enabled", "First person\nFrom the worm whose turn it is. Between turns the normal camera shows the match.", false);
    s_fov = api->setting_float("fov", "Field of view (degrees, top to bottom)", 70, 40, 110);
    s_ahead = api->setting_float("ahead", "Distance in front of the worm\nRaise it if your own worm or weapon is in the way.", 7, 0, 30);
    api->hotkey("toggle", "First person on / off", 'V', on_toggle, nullptr);

    void** tick = (void**)api->exe(0xdf3ebc); // BadCameraMan vtable +0x28, its only reference
    BYTE* call = (BYTE*)api->exe(0x896069);
    BYTE* effect = (BYTE*)api->exe(0x9dd6f6); // its only caller
    const int was = 0xb5ec20 - 0x89606e, rel = (int)((BYTE*)reticle_stub - (call + 5));
    const int effect_was = 0x7821d0 - 0x9dd6fb, effect_rel = (int)((BYTE*)h_effect - (effect + 5));
    if (*tick != (void*)0x8537a0 || *call != 0xe8 || memcmp(call + 1, &was, 4) || *effect != 0xe8 || memcmp(effect + 1, &effect_was, 4)) { api->log("[FirstPerson] off: the game's code is not as expected"); return; }
    o_tick = (Tick_t)*tick;
    void* mine = (void*)h_tick;
    if (api->patch(tick, &mine, sizeof mine) || api->patch(call + 1, &rel, sizeof rel) || api->patch(effect + 1, &effect_rel, sizeof effect_rel)) api->log("[FirstPerson] cannot patch the game");
}
