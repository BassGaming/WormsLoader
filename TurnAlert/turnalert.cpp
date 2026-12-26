// TurnAlert: flashes the taskbar button when your turn starts in an online match and the game is in the background.
#include <windows.h>
#include "wormsloader.h"

static const WL_Api* api;
static bool* s_on;

static const WL_ModInfo kInfo = {
    "TurnAlert", "1.0.0", "WormsLoader",
    "Flashes the game's taskbar button when your turn starts in an online match while you are in another window.",
    true, "WormsClanWars", // client-only: only reads the game state
};

// True if the team whose turn it is belongs to a player on this PC (not a CPU team) in an online match.
// Same test as the game's own code at 0x888dae, see CLAUDE.md.
static bool my_turn() {
    __try {
        if (!*(BYTE*)api->exe(0x195b2b4)) return false; // MatchSpec::GetIsNetworkGame
        BYTE* round = *(BYTE**)api->exe(0x194f6b0);
        unsigned team = round ? *(unsigned*)(round + 0x38) : ~0u;
        if (team >= *(unsigned*)api->exe(0x195b340)) return false;
        const char* cpu = *(const char**)api->exe(0x195b344 + team * 0x24c); // XString, length at -8, empty = human
        if (cpu && *(const int*)(cpu - 8)) return false;
        for (int i = 0; i < 7; i++) {
            BYTE* player = (BYTE*)api->exe(0x19710b0 + i * 0x50);
            if (*(unsigned*)(player + 0x14) != team) continue;
            BYTE* gamer = *(BYTE**)(player + 0x24);
            return !gamer || *(int*)(gamer + 0x30); // non-zero = signed in on this PC
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return false;
}

static BOOL CALLBACK find_window(HWND h, LPARAM out) {
    DWORD pid;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    *(HWND*)out = h;
    return FALSE;
}

// Runs once at the start of every turn (the "hot seat" countdown).
typedef void(__stdcall* TurnStart_t)(void* turn_logic);
static TurnStart_t o_turn_start;
static void __stdcall h_turn_start(void* turn_logic) {
    o_turn_start(turn_logic);
    if (!*s_on || !my_turn()) return;
    HWND w = nullptr;
    EnumWindows(find_window, (LPARAM)&w);
    if (!w || GetForegroundWindow() == w) return;
    FLASHWINFO f = {sizeof f, w, FLASHW_TRAY | FLASHW_TIMERNOFG, 0, 0}; // until the player comes back
    FlashWindowEx(&f);
    api->log("[TurnAlert] your turn, flashing the taskbar");
}

extern "C" __declspec(dllexport) const WL_ModInfo* WL_GetModInfo() { return &kInfo; }

extern "C" __declspec(dllexport) void WL_ModInit(const WL_Api* a) {
    api = a;
    s_on = api->setting_bool("enabled", "Flash the taskbar when it's my turn", true);
    if (api->hook(api->exe(0x889b20), (void*)h_turn_start, (void**)&o_turn_start)) api->log("[TurnAlert] hook failed");
}
