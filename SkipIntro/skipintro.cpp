// SkipIntro: skips the Team17 legal screen, the startup movies and the "press any key" title screen,
// and keeps the game silent until the main menu.
#include <windows.h>
#include <string.h>
#include "wormsloader.h"

static const WL_Api* api;
static bool* s_title;
static bool* s_mute;

static const WL_ModInfo kInfo = {
    "SkipIntro", "1.1.0", "WormsLoader",
    "Skips the Team17 legal screen, the intro movies and the \"press any key\" title screen when the game starts. "
    "Also mutes the game until the main menu: before that it ignores your volume settings and plays at full volume. "
    "Changes take effect on the next launch.",
    true, "WormsClanWars", // client-only: startup only
};

extern "C" __declspec(dllexport) const WL_ModInfo* WL_GetModInfo() { return &kInfo; }

// ---- startup mute ---------------------------------------------------------------
// Silences the last link of FMOD's mixer, the inputs of its sound card unit: everything the game plays goes through
// it except the intro movies (skipped by default): those keep their sound. (Muting FMOD's master channel group does nothing, the game's sound events bypass it.) The player's volume
// settings stay as they are, and nothing outlives the process (Windows would remember a mute in its volume mixer).
static bool s_startup_over; // set once, never cleared: after this the game is never muted again
static int(__stdcall* o_update)(void*);
static int(__stdcall* get_system)(void* event_system, void** system);
static int(__stdcall* get_head)(void* system, void** dsp);
static int(__stdcall* get_input)(void* dsp, int i, void** input, void** connection);
static int(__stdcall* get_input_count)(void* dsp, int* count);
static int(__stdcall* set_mix)(void* connection, float volume);

// However the player gets past the title (own key press, this mod, an invite), it ends the mute.
static void watch_startup() {
    static double start, title_seen;
    if (s_startup_over) return;
    double now = api->time();
    if (!start) start = now;
    const char* why = nullptr;
    if (!*s_mute) why = "switched off";
    else if (api->on_screen("ScreenMain")) why = "main menu";
    else if (api->on_screen("ScreenTitle")) title_seen = now;
    else if (title_seen && now - title_seen > 2) why = "title screen gone";
    else if (!title_seen && now - start > 180) why = "no title screen after 180 s";
    if (!why) return;
    s_startup_over = true;
    api->log("[SkipIntro] startup over: %s", why);
}

static bool set_silent(void* event_system, bool silent) {
    void *system = nullptr, *head = nullptr;
    int n = 0;
    if (get_system(event_system, &system) || !system || get_head(system, &head) || !head || get_input_count(head, &n)) return false;
    bool ok = true;
    for (int i = 0; i < n; i++) {
        void *input = nullptr, *connection = nullptr;
        ok &= !get_input(head, i, &input, &connection) && connection && !set_mix(connection, silent ? 0.f : 1.f);
    }
    return ok;
}

// Called by the game all the time. The check runs here and not in on_frame, so whatever mutes also unmutes, even
// without the overlay. Muting is repeated on every call in case FMOD rebuilds its mixer; unmuting is repeated until
// FMOD accepts it.
static int __stdcall h_update(void* event_system) {
    static bool muted, done;
    if (done) return o_update(event_system);
    watch_startup();
    if (s_startup_over) {
        done = !muted || set_silent(event_system, false);
        if (done && muted) api->log("[SkipIntro] unmuted");
        return o_update(event_system);
    }
    if (!muted) api->log("[SkipIntro] muting");
    muted = true; // even if a call failed: unmute in any case
    set_silent(event_system, true);
    return o_update(event_system);
}

extern "C" __declspec(dllexport) void WL_ModEarlyInit(const WL_Api* a) {
    api = a;
    s_mute = api->setting_bool("mute", "Mute the game until the main menu", true);
    if (!*s_mute) return;
    HMODULE ev = GetModuleHandleA("fmod_event.dll"), ex = GetModuleHandleA("fmodex.dll");
    void* update = ev ? (void*)GetProcAddress(ev, "?update@EventSystem@FMOD@@QAG?AW4FMOD_RESULT@@XZ") : nullptr;
    get_system = ev ? (decltype(get_system))GetProcAddress(ev, "FMOD_EventSystem_GetSystemObject") : nullptr;
    if (ex) {
        get_head = (decltype(get_head))GetProcAddress(ex, "FMOD_System_GetDSPHead");
        get_input = (decltype(get_input))GetProcAddress(ex, "FMOD_DSP_GetInput");
        get_input_count = (decltype(get_input_count))GetProcAddress(ex, "FMOD_DSP_GetNumInputs");
        set_mix = (decltype(set_mix))GetProcAddress(ex, "FMOD_DSPConnection_SetMix");
    }
    if (!update || !get_system || !get_head || !get_input || !get_input_count || !set_mix || api->hook(update, (void*)h_update, (void**)&o_update))
        api->log("[SkipIntro] cannot hook FMOD, the startup is not muted");
}

// The title screen waits for a key; press Enter for the player while it is up. Retried because the screen
// ignores input while it fades in.
static void on_frame(void*) {
    static double next;
    if (!*s_title || !api->on_screen("ScreenTitle") || api->time() < next) return;
    next = api->time() + 0.5;
    api->press_key(0x0D); // VK_RETURN
    api->log("[SkipIntro] title screen: pressed Enter");
}

extern "C" __declspec(dllexport) void WL_ModInit(const WL_Api* a) {
    api = a;
    bool* legal = api->setting_bool("legal", "Skip the Team17 legal screen", true);
    bool* movies = api->setting_bool("movies", "Skip the intro movies", true);
    s_title = api->setting_bool("title", "Skip the \"press any key\" title screen", true);
    api->on_frame(on_frame, nullptr);
    // GameFlow Init_LegalScreen (0x9d2b10) shows ScreenLegal until now + 5000 ms ("add eax, 0x1388" at 0x9d2bb3).
    // A 0 ms timeout ends it on the next update.
    static const unsigned char kAdd5000[5] = {0x05, 0x88, 0x13, 0x00, 0x00}, kAdd0[5] = {0x05, 0, 0, 0, 0};
    if (*legal && !memcmp(api->exe(0x9d2bb3), kAdd5000, 5) && !api->patch(api->exe(0x9d2bb3), kAdd0, 5))
        api->log("[SkipIntro] legal screen timeout = 0");
    if (!*movies) return;
    // 0x9c8680 is what the option parser calls for "/NOMOVIES": it sets the game property ShowMovies = 0.
    // It needs the property store (pointer at 0x1959154), which exists once the game has parsed its options.
    if (!*(void**)api->exe(0x1959154)) { api->log("[SkipIntro] property store not ready, movies not skipped"); return; }
    ((void(__cdecl*)())api->exe(0x9c8680))();
    api->log("[SkipIntro] ShowMovies = 0");
}
