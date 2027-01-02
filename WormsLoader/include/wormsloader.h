// WormsLoader mod API. This is the ONLY header a mod includes.
// A mod is a 32-bit DLL at <game>\Mods\<Name>\<Name>.dll exporting:
//   extern "C" __declspec(dllexport) const WL_ModInfo* WL_GetModInfo();
//   extern "C" __declspec(dllexport) void WL_ModInit(const WL_Api* api);
// Optional, for mods that must act before the game reads its options or opens its window:
//   extern "C" __declspec(dllexport) void WL_ModEarlyInit(const WL_Api* api);
// WL_ModEarlyInit runs at the exe entry point, before the game's code; game globals are not set up yet.
// WL_ModInit runs later (at SteamAPI_Init). A setting's pointer already holds the saved value when returned.
#pragma once
#include <stdbool.h>

#define WL_API_VERSION 5 // 2: WL_ModInfo.game, game(), on_screen(), press_key(). 3: host_value(), set_label(), set_marker(), set_spotlight(), setting_group(). 4: publish(), player_value(), hotkey_name(). 5: game_mode()

typedef unsigned long long WL_SteamID;

typedef struct WL_ModInfo {
    const char* name;        // must equal the folder/DLL name
    const char* version;     // part of the mod-set hash: bump it whenever gameplay/netcode behaviour changes
    const char* author;
    const char* description; // shown in the Mods menu
    bool client_only;        // true = cannot affect other players (UI only); excluded from the mod-set hash
    const char* game;        // game id the mod is made for (see WL_Api.game), "*" = any game. Other games skip it.
} WL_ModInfo;

typedef void (*WL_HotkeyFn)(void* user);
typedef void (*WL_FrameFn)(void* user);
// Return false to drop the packet.
typedef bool (*WL_SendFilter)(WL_SteamID to, const void* data, unsigned size, int send_type, void* user);
typedef bool (*WL_RecvFilter)(WL_SteamID from, const void* data, unsigned size, void* user);
// Return false to hide this Steam callback from the game.
typedef bool (*WL_SteamCallbackFilter)(int callback_id, void* data, void* user);

typedef struct WL_Card {
    const char *title, *text;
    const char* tag;  // small line under the title, "" = none
    const char* key;  // the key that picks it, "" = none
    unsigned colour;  // 0xRRGGBB
    int votes;        // dots on the card
    bool marked;      // drawn as picked
} WL_Card;

typedef struct WL_HudChip {
    const char *text, *badge; // badge: short text at the chip's end, e.g. rounds left, "" = none
    unsigned colour;          // 0xRRGGBB, 0 = only text without a chip
    bool lit;                 // counts right now; the others are dimmed
} WL_HudChip;
typedef struct WL_HudRow {
    const char* name; unsigned colour; // the plate at the row's start
    bool marked;                       // e.g. the team on turn
    const WL_HudChip* chips; int count;
} WL_HudRow;

typedef struct WL_Api {
    int version; // WL_API_VERSION

    // --- general ---------------------------------------------------------------
    // MinHook: creates and enables the hook. Returns 0 on success.
    int (*hook)(void* target, void* detour, void** original);
    // Byte patch with VirtualProtect. Returns 0 on success.
    int (*patch)(void* address, const void* bytes, unsigned size);
    // The exe has no ASLR and the loader only runs on the known build, so a VA from
    // Ghidra/the RE notes is a valid pointer. Exists so mods document "this is an exe VA".
    void* (*exe)(unsigned va);
    void (*log)(const char* fmt, ...); // -> <game>\WormsLoader.log
    double (*time)(void);              // seconds, monotonic

    // --- settings & hotkeys (call ONLY inside WL_ModEarlyInit / WL_ModInit) -------------------------
    // Return a pointer to the live value. The loader draws the widget in the Mods menu
    // and persists it to Mods\<Name>\settings.ini.
    // Text after a line break in the label is shown dimmed as an explanation (since version 3).
    bool*  (*setting_bool)(const char* id, const char* label, bool def);
    int*   (*setting_int)(const char* id, const char* label, int def, int min, int max);
    float* (*setting_float)(const char* id, const char* label, float def, float min, float max);
    int*   (*setting_enum)(const char* id, const char* label, int def, const char* const* options, int count);
    // default_vk: a Windows virtual-key code (0 = unbound). Rebindable in the Mods menu.
    void   (*hotkey)(const char* id, const char* label, int default_vk, WL_HotkeyFn fn, void* user);

    // --- runtime ---------------------------------------------------------------
    void (*on_frame)(WL_FrameFn fn, void* user); // every rendered frame, right after it is presented, game thread
    // Game network traffic (Steam P2P or relay, mods don't see the difference).
    void (*on_send)(WL_SendFilter fn, void* user);
    void (*on_recv)(WL_RecvFilter fn, void* user);
    // Steam callbacks the game registered (e.g. 103 SteamServersDisconnected).
    void (*on_steam_callback)(WL_SteamCallbackFilter fn, void* user);
    // Seconds since the last game packet was received from anyone (huge if never).
    double (*seconds_since_net_recv)(void);

    // --- since version 2 ---------------------------------------------------------
    const char* (*game)(void);             // detected game id, e.g. "WormsClanWars"
    bool (*on_screen)(const char* name);   // true while the top GUI screen is `name`, e.g. "ScreenTitle"
    void (*press_key)(int vk);             // posts a key press (Windows VK code) to the game window; menus react

    // --- since version 3 (check api->version >= 3 before calling) ------------------
    // A setting the lobby host decides for everyone. In a lobby the host publishes `mine` under `key` and everyone
    // gets the host's value ("" until it arrives). Outside a lobby it returns `mine`. mine = NULL only reads:
    // use that once a match runs, so a host changing the setting mid-match can't desync it.
    // The result is valid until the next call.
    const char* (*host_value)(const char* key, const char* mine);
    // Text in the bottom right corner of the screen, "" = none. The first line is drawn larger. Mods share the corner.
    // bottom: where the label's lower edge sits, 0 = top of the screen, 1 = bottom (the match HUD starts at about 0.7).
    void (*set_label)(const char* mod, const char* text, float bottom);
    // Positions in the game's GUI space: 1024 x 576, centre 0,0, y up. Both stay until changed.
    void (*set_marker)(const char* mod, float x, float y, const char* text); // text centred above a point, "" = none
    void (*set_spotlight)(const char* mod, float x, float y, float radius);  // black outside the circle, radius 0 = off
    // Every setting registered after this call goes under this category of the mod's page. The page folds it and adds
    // all on / all off buttons for its checkboxes. Call it like setting_*, only while the mod starts.
    void (*setting_group)(const char* title);

    // --- since version 4 (check api->version >= 4 before calling) ------------------
    // Small values between the players of a Steam lobby, also during a match. They arrive after a moment and at a
    // different time on every PC, so never change the match with them directly. Text from other players is untrusted.
    void (*publish)(const char* key, const char* value);      // my value; does nothing outside a lobby
    const char* (*player_value)(const char* key, int player); // of the other players, player = 0, 1, ...: "" = none, NULL = no such player. Valid until the next call.
    const char* (*hotkey_name)(const char* mod, const char* id); // the key the player has set for a mod's hotkey, e.g. "R". Valid until the next call.

    // --- since version 5 (check api->version >= 5 before calling) ------------------
    // Adds a game mode to the "Game modes" menu (main menu button). Call it like setting_*, only while the mod starts:
    // every setting and hotkey registered after it belongs to the mode and is shown on its page. id: unique, no spaces.
    // Returns the live choice of this player. The loader keeps at most one mode of all mods chosen, saves it, and
    // locks the menu during a match and for lobby members who aren't the host.
    // The mod publishes the choice itself: host_value("mode", "<id> ..."), "none" without one. The menu reads the id from there.
    const bool* (*game_mode)(const char* id, const char* title, const char* text);
    // A row of cards to choose from, in the upper half of the screen. Display only, everyone sees them; use hotkeys to pick.
    // left: time left, 1 = all .. 0 = none. Stays until changed, count 0 = off.
    void (*set_cards)(const char* mod, const char* title, const char* text, const WL_Card* cards, int count, float left);
    // Small rows of coloured chips at the top left, to see at a glance who has what. Stays until changed, count 0 = off.
    void (*set_hud)(const char* mod, const WL_HudRow* rows, int count);
} WL_Api;
