// Reconnect: keep an online match alive through a short connection loss.
//
// The game sends only unreliable Steam P2P packets and runs its own reliability layer, so lost
// packets are resent by the game itself once the link is back. What kills the match is
//   (a) Steam callbacks telling the game the connection is gone, and
//   (b) the game's own per-peer timeout (script value socket_recv_death).
// (a): the callbacks are hidden. (b): the timeout is raised to "Max outage". "Diagnose drops" logs where the
// game destroys a peer link.
#include <windows.h>
#include <map>
#include <string>
#include "wormsloader.h"
#include "outage.h"

static const WL_Api* api;
static bool* s_enabled;
static int* s_max_outage; // this player's setting
static int s_outage;       // seconds in use: the longest setting in the lobby
static bool s_publish;     // entered a lobby: tell the others our setting
static bool* s_diagnose;
static std::map<WL_SteamID, double> s_peer_recv; // last packet time per peer

static const WL_ModInfo kInfo = {
    "Reconnect", "0.4.0", "WormsLoader",
    "Keeps an online match running through a connection loss instead of dropping you to the menu.\n\n"
    "The game normally gives up on a player after about 25 seconds of silence. With this mod it waits up to "
    "'Max outage' seconds (the longest setting in the lobby counts for everyone) and ignores Steam's 'connection lost' notifications for that long; the game's own "
    "netcode resends what was lost once the link returns. If a player's game crashed, the others wait that long too.\n\n"
    "All players in the lobby need this mod (same version).",
    false, "WormsClanWars",
};

// LobbyChatUpdate_t (callback 506)
#pragma pack(push, 8)
struct LobbyChatUpdate { WL_SteamID lobby, changed, making_change; unsigned state; };
#pragma pack(pop)
enum { kMemberDisconnected = 4 };

static bool on_steam_callback(int id, void* data, void*) {
    if (id == 504) s_publish = true; // LobbyEnter
    if (!*s_enabled) return true;
    if (id == 506) {
        // When a player's Steam connection drops, Steam removes them from the lobby as
        // "disconnected" once they come back, and the host's game then destroys their peer link
        // although match packets are flowing again. Hide that while the player is still sending.
        auto* u = (LobbyChatUpdate*)data;
        auto it = s_peer_recv.find(u->changed);
        double since = it == s_peer_recv.end() ? -1 : api->time() - it->second;
        api->log("[Reconnect] lobby member %llx state change 0x%x, last packet %.1fs ago", u->changed, u->state, since);
        if (!(u->state & kMemberDisconnected) || since < 0 || since > s_outage) return true;
        api->log("[Reconnect] hid the lobby disconnect of %llx from the game", u->changed);
        return false;
    }
    // 102 SteamServerConnectFailure, 103 SteamServersDisconnected, 1203 P2PSessionConnectFail,
    // 512 LobbyKicked: Steam dropped us from the lobby. The game then ends its own session and leaves,
    // and the others see a normal leave: all our worms surrender.
    if (id != 102 && id != 103 && id != 512 && id != 1203) return true;
    double since = api->seconds_since_net_recv();
    if (since > s_outage) return true; // not in a match, or outage too long: let the game handle it
    api->log("[Reconnect] hid Steam callback %d from the game (last match packet %.1fs ago)", id, since);
    return false;
}

static bool on_recv(WL_SteamID from, const void*, unsigned, void*) {
    s_peer_recv[from] = api->time();
    return true;
}

// The game stores "drop this peer at" = now + link->recv_death (+0x8c, milliseconds) at two places, on every
// packet. Both loads (6 bytes) become a call to code that takes the larger of the game's value and ours.
static unsigned s_death_ms; // 0 = the game's own timeout
static void __declspec(naked) load_death_eax() { // replaces: mov eax, [ebx+8Ch]
    __asm {
        mov eax, [ebx + 0x8c]
        cmp eax, s_death_ms
        jae done
        mov eax, s_death_ms
    done:
        ret
    }
}
static void __declspec(naked) load_death_edx() { // replaces: mov edx, [ebx+8Ch]
    __asm {
        mov edx, [ebx + 0x8c]
        cmp edx, s_death_ms
        jae done
        mov edx, s_death_ms
    done:
        ret
    }
}
static void patch_load(unsigned va, BYTE modrm, void (*fn)()) {
    BYTE* at = (BYTE*)api->exe(va);
    const BYTE expect[6] = {0x8b, modrm, 0x8c, 0, 0, 0};
    BYTE code[6] = {0xe8, 0, 0, 0, 0, 0x90}; // call fn; nop
    *(int*)(code + 1) = (int)((BYTE*)fn - (at + 5));
    if (memcmp(at, expect, 6) || api->patch(at, code, 6)) api->log("[Reconnect] cannot patch the timeout at %08x", va);
}

// All players must wait equally long: whoever gives up first leaves the lobby, which surrenders their worms.
static void update_outage() {
    static double next;
    static int published;
    if (api->time() < next) return;
    next = api->time() + 1;
    int limit = base_outage(s_outage, *s_max_outage, api->seconds_since_net_recv());
    if (api->version >= 4) {
        if (s_publish || published != *s_max_outage) {
            api->publish("max_outage", std::to_string(*s_max_outage).c_str());
            published = *s_max_outage;
            s_publish = false;
        }
        for (int i = 0; const char* v = api->player_value("max_outage", i); i++) limit = longer_outage(limit, v);
    }
    if (limit != s_outage) api->log("[Reconnect] waiting up to %d s for a lost player", limit);
    s_outage = limit;
}
static void on_frame(void*) {
    update_outage();
    s_death_ms = *s_enabled ? s_outage * 1000u : 0;
}

// Peer link object (vtable 0xdffe58), slot 0 = scalar deleting destructor. Steam ID at +0xf0.
typedef void*(__thiscall* LinkDtor_t)(void*, unsigned);
static LinkDtor_t o_LinkDtor;
static void* __fastcall h_LinkDtor(void* self, void*, unsigned flags) {
    if (*s_diagnose) {
        WL_SteamID peer = *(WL_SteamID*)((char*)self + 0xf0);
        auto it = s_peer_recv.find(peer);
        double since = it == s_peer_recv.end() ? -1 : api->time() - it->second;
        void* frames[16];
        USHORT n = CaptureStackBackTrace(1, 16, frames, nullptr);
        char buf[16 * 11 + 1] = {};
        for (USHORT i = 0; i < n; i++) sprintf_s(buf + i * 11, 12, " %08X ", (unsigned)(uintptr_t)frames[i]);
        api->log("[Reconnect] peer link %llx destroyed, last packet from it %.1fs ago. stack:%s", peer, since, buf);
    }
    return o_LinkDtor(self, flags);
}

extern "C" __declspec(dllexport) const WL_ModInfo* WL_GetModInfo() { return &kInfo; }

extern "C" __declspec(dllexport) void WL_ModInit(const WL_Api* a) {
    api = a;
    s_enabled = api->setting_bool("enabled", "Enabled", true);
    s_max_outage = api->setting_int("max_outage_seconds", "Max outage (seconds)\nThe longest setting in the lobby counts for everyone.", 120, kMinOutage, kMaxOutage);
    s_outage = *s_max_outage;
    s_diagnose = api->setting_bool("diagnose", "Diagnose drops (log to WormsLoader.log)", true);
    api->on_steam_callback(on_steam_callback, nullptr);
    api->on_recv(on_recv, nullptr);
    api->on_frame(on_frame, nullptr);
    patch_load(0x521935, 0x93, load_death_edx); // connection established
    patch_load(0x522b78, 0x83, load_death_eax); // packet received
    api->hook(api->exe(0x523750), (void*)h_LinkDtor, (void**)&o_LinkDtor);
}
