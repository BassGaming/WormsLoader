// LostAchievements: unlocks the two achievements that need Team17's dead servers (create a clan, win a ranked
// clan match), with the same Steam calls the game makes (0x518320: SetAchievement, then StoreStats).
#include <windows.h>
#include "wormsloader.h"

static const WL_Api* api;
static bool* s_unlock;
static void*(__cdecl* user_stats)(); // ISteamUserStats011

static const WL_ModInfo kInfo = {
    "LostAchievements", "1.0.0", "BassGaming",
    "Unlocks the two Steam achievements that can no longer be earned because Team17's servers are gone: "
    "\"Best. Clan. Ever.\" (create a clan) and \"Confidence Boost\" (win a ranked clan match). "
    "Does nothing until you tick the box below. All other achievements still have to be earned in the game.",
    true, "WormsClanWars", // client-only: only talks to Steam
};

extern "C" __declspec(dllexport) const WL_ModInfo* WL_GetModInfo() { return &kInfo; }

static void on_frame(void*) {
    static double next;
    static bool done;
    if (done || !*s_unlock || api->time() < next) return;
    next = api->time() + 5; // Steam refuses until it has loaded the player's stats: try again
    void* stats = user_stats();
    if (!stats) return;
    void** vt = *(void***)stats;
    auto request = (bool(__thiscall*)(void*))vt[0];
    auto get = (bool(__thiscall*)(void*, const char*, bool*))vt[6];
    auto set = (bool(__thiscall*)(void*, const char*))vt[7];
    auto store = (bool(__thiscall*)(void*))vt[10];
    bool changed = false;
    static const char* const kIds[] = {"BestClanEver", "ConfidenceBoost"};
    for (const char* id : kIds) {
        bool have = false;
        if (!get(stats, id, &have)) { request(stats); return; }
        if (have) continue;
        if (!set(stats, id)) { api->log("[LostAchievements] Steam refused %s, trying again", id); return; }
        changed = true;
    }
    // StoreStats runs on every pass, also when both are set: an earlier pass may have set them without storing.
    done = store(stats);
    api->log("[LostAchievements] %s, %s", changed ? "unlocked" : "already unlocked", done ? "sent to Steam" : "not sent, trying again");
}

extern "C" __declspec(dllexport) void WL_ModInit(const WL_Api* a) {
    api = a;
    s_unlock = api->setting_bool("unlock", "Unlock both achievements now\nThis can't be undone: they stay on your Steam account.", false);
    HMODULE steam = GetModuleHandleA("steam_api.dll");
    user_stats = steam ? (decltype(user_stats))GetProcAddress(steam, "SteamUserStats") : nullptr;
    if (user_stats) api->on_frame(on_frame, nullptr);
    else api->log("[LostAchievements] SteamUserStats not found");
}
