// GameModes: picks the game mode of a match. The loader draws the menu (WL_Api::game_mode), this file tells the
// lobby what the host picked, sets up the teams and passes the match's events to the mode that is played.
// Addresses: see CLAUDE.md and decomp/README.md.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <intrin.h>
#include <string>
#include <windows.h>
#include "game.h"
#include "teams.h"

const WL_Api* api;

static const WL_ModInfo kInfo = {
    "GameModes", "1.0.0", "BassGaming",
    "New ways to play. Pick one under Game modes on the main menu; one mode at a time. "
    "Online the lobby host's choice counts, and everyone in the lobby needs this mod.",
    false, "WormsClanWars",
};

static const Mode* const kModes[] = {&chaos_mode, &royale_mode, &king_mode, &gun_mode, &draft_mode, &vote_mode};
constexpr int kModeCount = sizeof kModes / sizeof *kModes;
static const bool* s_chosen[kModeCount];
static int* s_teams[kModeCount];

// ---- the host's choice ------------------------------------------------------------------
// One lobby value, "<mode id> <teams> <the mode's settings>" or "none". The loader's menu reads the id from it.
struct Choice { const Mode* mode; int teams; const char* settings; };

static const char* my_choice() {
    static char text[700];
    for (int i = 0; i < kModeCount; i++) {
        if (!*s_chosen[i]) continue;
        snprintf(text, sizeof text, "%s %d %s", kModes[i]->id, *s_teams[i], kModes[i]->settings());
        return text;
    }
    return "none";
}

// publish: also send my own choice, if I am the host. Not during a match: it must not change then.
static Choice choice(bool publish) {
    static char text[700];
    const char* v = api->host_value("mode", publish ? my_choice() : nullptr);
    strncpy_s(text, v ? v : my_choice(), _TRUNCATE); // null = not in a lobby
    for (const Mode* m : kModes) {
        size_t n = strlen(m->id);
        if (strncmp(text, m->id, n) || text[n] != ' ') continue;
        char* rest;
        long teams = strtol(text + n + 1, &rest, 10);
        if (*rest != ' ' || teams < 0 || teams >= kTeamKinds) break; // from another player: anything unreadable means no mode
        return {m, (int)teams, rest + 1};
    }
    return {nullptr, TeamsLobby, ""};
}

// ---- teams ------------------------------------------------------------------------------
// Right before a match every PC counts the alliances of the lobby's slots and builds the match from them.
typedef void(__cdecl* CountAlliances_t)();
static CountAlliances_t o_count_alliances;
static void __cdecl h_count_alliances() {
    int type = at<int>(0x194f5d0);
    // 0x9ef0a6 = not from a lobby or the local match setup. Types 3 and 4 are clan matches: the clans are the teams.
    if (_ReturnAddress() != (void*)0x9ef0a6 && type != 3 && type != 4) {
        Choice c = choice(false);
        int n = at<BYTE>(0x1958020), most = at<int>(0x194f5e0) == 1 ? 2 : 4; // 1 = a match type that only has two sides
        for (int i = 0; c.mode && i < n && n <= 4; i++) {
            BYTE& alliance = at<BYTE>(0x1958058 + 0xf8 * i);
            int to = team_side(c.teams, i, alliance, most);
            if (to != alliance) api->log("[GameModes] player %d: side %d -> %d", i + 1, alliance + 1, to + 1);
            alliance = (BYTE)to;
        }
    }
    o_count_alliances();
}

// ---- the match ----------------------------------------------------------------------------
static bool s_started;      // the first turn of this match has begun
static const Mode* s_mode;  // played in this match, fixed at its first turn; null = a normal match

static bool s_turn_over, s_held; // s_held: a mode holds the hot seat

static void __cdecl on_turn() {
    s_turn_over = s_held = false;
    if (!s_started) {
        s_started = true;
        Choice c = choice(false);
        s_mode = c.mode && c.mode->start(c.settings) ? c.mode : nullptr;
        api->log("[GameModes] match started: %s", s_mode ? s_mode->id : "normal");
    }
    if (s_mode) s_mode->turn();
    s_held = s_mode && s_mode->hold; // until the first tick of the hot seat decides
}

// BaseTurnStats::PickWind(stats, direction), edi = strength. The other caller is a mission script function.
static void* o_pick_wind;
static __declspec(naked) void h_pick_wind() {
    __asm {
        cmp dword ptr [esp], 0x889dcd
        je turn_start
        jmp o_pick_wind
    turn_start:
        push dword ptr [esp + 8]
        push dword ptr [esp + 8]
        call o_pick_wind
        pushad
        call on_turn
        popad
        ret 8
    }
}

typedef void(__stdcall* TurnEnd_t)(void* turn_logic);
static TurnEnd_t o_turn_end;
static void __stdcall h_turn_end(void* turn_logic) {
    o_turn_end(turn_logic);
    if (!s_mode || !s_mode->turn_end || s_turn_over || simulating()) return;
    s_turn_over = true;
    s_mode->turn_end();
}

// After the damage of a turn is taken off, the game asks for one dying worm after the other until there is none left.
typedef int(__stdcall* NextDying_t)(void* worms);
static NextDying_t o_next_dying;
static int __stdcall h_next_dying(void* worms) {
    if (s_mode && s_mode->deaths && !simulating()) s_mode->deaths();
    return o_next_dying(worms);
}

void mode_hurt(BYTE* worm) { if (s_mode && s_mode->hurt && !simulating()) s_mode->hurt(worm); }

// The hot seat: the countdown before every turn, ended by the clock or by the first key of the player.
// 0x8892b0: its tick, esi = TurnLogic. Without it neither the clock runs nor the turn starts.
static BOOL __cdecl hold_turn() {
    s_held = s_mode && s_mode->hold && !simulating() && s_mode->hold();
    if (s_held) at<BYTE>(turn_stats(), 0x54) = 0; // no "start now" left over
    return s_held;
}
static void* o_hot_seat;
static __declspec(naked) void h_hot_seat() {
    __asm {
        pushad
        call hold_turn
        test eax, eax
        popad
        jne held
        jmp o_hot_seat
    held:
        ret
    }
}
// Walking, jumping, fuses and weapon keys of the worm on turn. Its tools are still off during the hot seat.
typedef void(__fastcall* WormInput_t)(BYTE* worm);
static WormInput_t o_worm_input;
static void __fastcall h_worm_input(BYTE* worm) {
    if (s_held) return;
    o_worm_input(worm);
    walk_input(worm);
}

// Runs when the game deletes its worms: a rematch follows so quickly that on_frame never sees the gap.
static void __cdecl match_over() {
    if (!s_started) return;
    if (s_mode) s_mode->over();
    s_started = s_held = false;
    s_mode = nullptr;
    api->log("[GameModes] match over");
}
static void* o_worms_gone;
static __declspec(naked) void h_worms_gone() {
    __asm {
        pushfd
        pushad
        call match_over
        popad
        popfd
        jmp o_worms_gone
    }
}

static void draw(Art& art) { if (s_mode && s_mode->draw) s_mode->draw(art); }

static void on_frame(void*) {
    scene_frame();
    static const Mode* shown;
    bool match = at<void*>(0x194f6b0) && at<void*>(0x195081c);
    if (!match) match_over();
    Choice c = {s_mode, 0, nullptr};
    if (!s_started) c = choice(!match);
    if (shown && shown != c.mode) shown->frame(false, nullptr);
    api->set_label("GameModes", "", 1); // the mode puts one of them back: the label in the menus, the strip in a match
    api->set_hud("GameModes", nullptr, 0);
    shown = c.mode;
    if (shown) shown->frame(match, c.settings);
}

extern "C" __declspec(dllexport) const WL_ModInfo* WL_GetModInfo() { return &kInfo; }

extern "C" __declspec(dllexport) void WL_ModInit(const WL_Api* a) {
    api = a;
    if (api->version < 5) { api->log("[GameModes] needs WormsLoader 1.5.0"); return; }
    int bad = api->hook(api->exe(0x968210), (void*)h_pick_wind, &o_pick_wind);
    bad |= api->hook(api->exe(0x7d23db), (void*)h_worms_gone, &o_worms_gone);
    bad |= api->hook(api->exe(0x9eb480), (void*)h_count_alliances, (void**)&o_count_alliances);
    bad |= api->hook(api->exe(0x8875f0), (void*)h_turn_end, (void**)&o_turn_end);
    bad |= api->hook(api->exe(0x7cf240), (void*)h_next_dying, (void**)&o_next_dying);
    bad |= api->hook(api->exe(0x8892b0), (void*)h_hot_seat, &o_hot_seat);
    bad |= api->hook(api->exe(0x7de500), (void*)h_worm_input, (void**)&o_worm_input);
    if (bad) { api->log("[GameModes] hook failed, mod off"); return; }
    // Chaos Mode used to be a mod of its own: take over its settings and hotkeys, once.
    char game[MAX_PATH];
    GetModuleFileNameA(nullptr, game, MAX_PATH);
    std::string mods(game);
    mods.resize(mods.find_last_of('\\') + 1);
    mods += "Mods\\";
    CopyFileA((mods + "ChaosMode\\settings.ini").c_str(), (mods + "GameModes\\settings.ini").c_str(), TRUE);
    // Then delete it. Only its own files: with anything else in it the folder stays.
    if (GetFileAttributesA((mods + "ChaosMode").c_str()) != INVALID_FILE_ATTRIBUTES && !GetModuleHandleA("ChaosMode.dll")) {
        for (const char* file : {"ChaosMode.dll", "ChaosMode.dll.wl_old", "settings.ini"}) DeleteFileA((mods + "ChaosMode\\" + file).c_str());
        api->log("[GameModes] old ChaosMode folder: %s", RemoveDirectoryA((mods + "ChaosMode").c_str()) ? "deleted" : "not empty, left there");
    }
    static const char* const kTeams[] = {"As picked in the lobby", "Everyone for themselves", "Two teams: 1 + 3 against 2 + 4"};
    static_assert(sizeof kTeams / sizeof *kTeams == kTeamKinds, "one text per kind");
    for (int i = 0; i < kModeCount; i++) {
        s_chosen[i] = api->game_mode(kModes[i]->id, kModes[i]->title, kModes[i]->text);
        char id[60];
        snprintf(id, sizeof id, "%s_teams", kModes[i]->id);
        s_teams[i] = api->setting_enum(id, "Teams\nset up when the match starts; the numbers are the order in the lobby", TeamsLobby, kTeams, kTeamKinds);
        kModes[i]->init();
    }
    scene_init(draw);
    api->on_frame(on_frame, nullptr);
}
