// Internal to WormsLoader.dll (mods use include/wormsloader.h).
#pragma once
#include <windows.h>
#include <atomic>
#include <string>
#include <vector>
#include "wormsloader.h"

// Bump with every loader release: players on an older version are offered the update.
inline const char* const kLoaderName = "WormsLoader";
inline const char* const kLoaderVersion = "1.5.0";

// ---- supported games (no ASLR, image base 0x400000) ---------------------------------
// One entry per game build. The exe file name picks the game, PE timestamp + image size pick the build;
// everything game-specific the loader itself touches lives here. To support another game, add an entry
// and make the code that reads these addresses cope with that game's layout.
struct Game {
    const char* id;         // WL_ModInfo.game / WL_Api.game, = exe name without ".exe"
    const char* build;      // shown in the menu; part of the mod-set hash
    DWORD timestamp, image_size;
    // Screen stack: depth at screen_depth, entries (8 bytes) at screen_stack + 8*i, i = 1..depth.
    // entry[0] -> screen object, screen hash at object+8. Hash = djb2-xor of the screen name.
    DWORD screen_depth, screen_stack;
    // Per-player cursor slots: float x, y in GUI space. Bounds: floats min x, min y, max x, max y.
    DWORD cursor_slot0, cursor_stride, cursor_bounds;
    int cursor_slots;
    // Bundles (assets.cpp): resource manager pointer, GUID of its bundle service, XString ctor,
    // and the game bundle whose load/unload mod bundles follow.
    DWORD resource_mgr, bundle_svc_guid, xstring_ctor;
    const char* bundle_anchor;
    DWORD fs_open; // file system Open (vtable 0xe055cc slot 5): stdcall(fs, path, mode, IXStream**) -> HRESULT
    DWORD server_request; // ServerAccess::Request, stdcall 8 args (matchfix.cpp)
    DWORD match_worms;    // pointer that is only set while a match runs (WormMan)
};
// shortcut: Clan Wars cursor slot count/start guessed from the two seen in use (0x195aab0, 0x195b0a8);
// find the array base if a player's cursor is missed.
inline const Game kGames[] = {
    {"WormsClanWars", "01.83.31.37", 1403709881, 0x1730000, 0x194f560, 0x1956b50, 0x195aab0 - 3 * 0x5f8, 0x5f8, 0x195b0c0, 5,
     0x1947a10, 0xca91b0, 0x556ac0, "/Weapons.bdl", 0x57d590, 0xa3a0a0, 0x195081c},
};
constexpr int kCursorSlotsMax = 8;

// ---- settings & hotkeys -----------------------------------------------------------
enum class SettingType { Bool, Int, Float, Enum };
struct Setting {
    std::string id, label;
    SettingType type;
    union Value { bool b; int i; float f; } value, def; // def = "Reset to defaults"
    float fmin = 0, fmax = 0;
    int imin = 0, imax = 0;
    std::vector<std::string> options;
    std::string help, group; // group "" = above the categories
    int mode = -1;           // index into g_modes: shown on that game mode's page, not on the mod's
};
struct Hotkey {
    std::string id, label;
    int vk = 0;
    WL_HotkeyFn fn = nullptr;
    void* user = nullptr;
    int mode = -1; // like Setting::mode
};
struct Mod {
    std::string name, version, author, description, dir, error;
    bool client_only = false;
    std::string group; // category of the settings registered next
    int mode = -1;     // game mode of the settings and hotkeys registered next
    std::vector<Setting*> settings; // pointers stay stable: values are handed to mods
    std::vector<Hotkey> hotkeys;
    HMODULE module = nullptr;
};

struct GameMode {
    Mod* mod;
    std::string id, title, text;
    bool on = false; // picked by this player; at most one of all
};

extern std::vector<Mod*> g_mods;
extern std::vector<GameMode*> g_modes; // pointers stay stable, like settings
extern const Game* g_game; // null = unknown game or build: no mods load
extern bool g_known_build; // == (g_game != nullptr)
extern std::string g_game_dir;
extern std::string g_modset;      // human-readable "name@version;..." of net-affecting mods
extern std::string g_modlist;     // all loaded mods: "name@version@file hash@n|c;..." (c = client-only), sent to the lobby
extern unsigned g_modset_hash;    // 0 = no net-affecting mods loaded

void loader_late_init(); // ui hooks + mod loading, once, outside the loader lock
void wl_log(const char* fmt, ...);
double wl_time();
// Keeps the logs of the last 10 sessions: WormsLoader.log -> WormsLoader.1.log (newest) ... WormsLoader.10.log.
inline void log_rotate(const std::string& dir) {
    auto move = [&](const std::string& from, int to) {
        return MoveFileExA((dir + from).c_str(), (dir + "WormsLoader." + std::to_string(to) + ".log").c_str(), MOVEFILE_REPLACE_EXISTING);
    };
    if (!move("WormsLoader.log", 0)) return; // none yet, or in use by a running game: leave the old ones alone
    for (int i = 9; i >= 0; i--) move("WormsLoader." + std::to_string(i) + ".log", i + 1);
}
inline unsigned djb2x(const char* s) { // the game's own name hash (exe 0x9c0410)
    unsigned h = 5381;
    while (*s) h = (h * 33) ^ (unsigned)(int)(signed char)*s++;
    return h;
}
inline unsigned fnv1a(const std::string& s) {
    unsigned h = 2166136261u;
    for (unsigned char c : s) h = (h ^ c) * 16777619u;
    return h;
}

// config.cpp
void config_load(Mod* m);
void config_save(Mod* m);
std::string loader_ini(const char* key, const char* def);
void loader_ini_set(const char* key, const std::string& v);

// api.cpp
extern const WL_Api g_api;
extern Mod* g_init_mod; // mod currently inside WL_ModEarlyInit/WL_ModInit
void api_run_frame();
void api_dispatch_hotkey(int vk);
bool api_filter_send(WL_SteamID to, const void* d, unsigned n, int type);
bool api_filter_recv(WL_SteamID from, const void* d, unsigned n);
bool api_filter_steam_callback(int id, void* data);

// net.cpp
void net_install();              // after steam_api.dll is loaded
extern std::string g_net_status; // shown in the Mods menu
extern std::string g_block_reason; // non-empty = current lobby refused (mod-set mismatch)
double net_last_recv();
void net_lobby_tick(); // game thread, every frame
const char* net_host_value(const char* key, const char* mine);
std::string key_name(int vk); // ui.cpp
void net_publish(const char* key, const char* value);
const char* net_player_value(const char* key, int player);

// modset.cpp: comparing mod lists between players
struct ModDiff { std::string mod, need, has; }; // need empty = the host lacks it, has empty = the player lacks it, equal = other file
std::vector<ModDiff> modset_diff(const std::string& host, const std::string& player); // lists as in g_modlist or g_modset
std::string moddiff_text(const ModDiff& d);
struct LobbyMember {
    enum State { Ok, Unknown, Mismatch };
    std::string name, loader, mods; // loader empty = no WormsLoader or one older than 1.2.0
    bool host = false, me = false;
    State state = Ok;
    std::vector<ModDiff> diffs; // can be non-empty while Ok: same versions, different file
};
extern std::vector<LobbyMember> g_lobby; // empty = not in a lobby
struct Refusal { bool show = false, vanilla_host = false; std::vector<ModDiff> diffs; };
extern Refusal g_refusal; // why the last lobby was refused; the overlay shows it until dismissed

// assets.cpp
void assets_init();  // at the exe entry point, after the mod DLLs are loaded
void assets_frame(); // game thread, every frame

// matchfix.cpp
void matchfix_init(); // at the exe entry point, after the mod DLLs are loaded

// updater.cpp
struct UpdateFile { std::string path, asset, sha256; };
struct Update { // one outdated mod, a new one, or the loader itself
    enum State { Available, Busy, Done, Failed }; // Done = on disk, active after a restart
    std::string name, version; // version = the new one
    bool fresh = false;        // not installed yet: offered for download
    std::string description;   // fresh only
    std::vector<UpdateFile> files;
    std::string error; // read only while state == Failed
    std::atomic<int> state{Available};
};
void updater_init();                          // checks for updates in the background, after the mods are loaded
const std::vector<Update*>& updater_list();   // outdated and new components; empty until the check is done
bool version_newer(const std::string& a, const std::string& b); // a > b
#ifndef WL_NEXUS // the Nexus Mods build has no auto-updater: it only tells the player what is out of date
void updater_start(Update* u);                // download + install in the background
#endif

// ui.cpp
void ui_install();
void dinput_wrap(void* idirectinput8);
bool ui_on_screen(const char* name);
void ui_press_key(int vk);
void ui_set_label(const char* mod, const char* text, float bottom);
void ui_set_marker(const char* mod, float x, float y, const char* text);
void ui_set_spotlight(const char* mod, float x, float y, float radius);
void ui_set_cards(const char* mod, const char* title, const char* text, const WL_Card* cards, int count, float left);
void ui_set_hud(const char* mod, const WL_HudRow* rows, int count);
