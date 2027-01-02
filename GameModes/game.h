// The game as the modes see it: worms, teams, weapons, crates. Addresses: see decomp/README.md.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <windows.h>
#include "gamemodes.h"

// ---- game memory --------------------------------------------------------------------
template <class T> inline T& at(void* p, unsigned off) { return *(T*)((BYTE*)p + off); }

inline BYTE* turn_stats() { return at<BYTE*>(0x194f6b0); }
inline int worm_count() { return at<int>(at<BYTE*>(0x195081c), 0x20); }
inline BYTE* worm(int i) { return at<BYTE*>(at<BYTE*>(0x195081c), 0x2c + 4 * i); }
inline int health(BYTE* w) { return at<int>(w, 0x38) ^ at<int>(0xed66a4); }
inline bool alive(BYTE* w) { return w && at<WORD>(w, 0x2c) != 0xffff && health(w) > 0; }
inline BYTE* active_worm() {
    unsigned i = at<unsigned>(turn_stats(), 0x3c);
    return i < (unsigned)worm_count() ? worm(i) : nullptr;
}
inline float& gravity() { return at<float>(0x195cf74 + 0x12cc * at<int>(0x1970648)); }
inline int team_count() { int n = at<int>(0x195b340); return n < 4 ? n : 4; } // the ammo tables hold 4 teams

inline bool simulating() { return at<BYTE>(0x1950810) != 0; } // the game's trajectory previews and replays

// The game's synchronised random generator, 0 <= x < 1. Only call it from game logic.
inline float rnd() {
    float r;
    __asm {
        push ebx
        push edi
        mov esi, 0x1a01350
        mov eax, 0x472e60
        call eax
        fstp r
        pop edi
        pop ebx
    }
    return r;
}

// ---- weapons ------------------------------------------------------------------------
constexpr int kWeapons = 0x47, kLightningStrike = 41;
inline int flags(int id) { return id == 46 ? 0 : at<int>(0xd37738 + 20 * id + 16); } // 1 = weapon, 2 = utility, 0 = unused slot; 46 = Hammer, cut from the game, never in the weapon panel
inline const char* weapon_name(int id) { return at<const char*>(0xd37738 + 20 * id); }

typedef int(__stdcall* Get_t)(void* logic, int team, int id);
typedef void(__stdcall* Set_t)(void* logic, int team, int id, int value);
inline int get_ammo(int t, int id) { return ((Get_t)0x8a3fe0)(at<void*>(0x1950770), t, id) & 0xff; }
inline int get_delay(int t, int id) { return ((Get_t)0x8a3d10)(at<void*>(0x1950770), t, id) & 0xff; }
inline void set_ammo(int t, int id, int v) { ((Set_t)0x8a3e10)(at<void*>(0x1950770), t, id, v); }
inline void set_delay(int t, int id, int v) { ((Set_t)0x8a3b40)(at<void*>(0x1950770), t, id, v); }

// False for weapons the game doesn't allow in a cave (air strikes etc.) when the map is one.
inline bool usable_here(int id) {
    if (!at<BYTE>(0x196fc7c)) return true;
    void* data = at<void*>(0x19b7290 + 4 * id);
    const char* key = "CanHoldInCave";
    BYTE ok = 0;
    BYTE* result = &ok;
    if (!data) return false;
    __asm {
        push result
        mov ecx, key
        mov edx, data
        mov eax, 0x53fbb0
        call eax
        add esp, 4
    }
    return ok != 0;
}

struct Vec { float x, y; };
inline BYTE* body(BYTE* w) { return at<BYTE*>(0x194f6c8) + at<WORD>(w, 0x2c) * 0xa4 + 0xa01f0; } // also for payloads
inline Vec& pos(BYTE* w) { return at<Vec>(body(w), 0x50); }
inline Vec& speed(BYTE* w) { return at<Vec>(body(w), 0x58); }
inline Vec& half_box(BYTE* w) { return at<Vec>(body(w), 0x14); }
inline float feet(BYTE* w) { return pos(w).y - half_box(w).y; }

inline void set_speed(BYTE* w, float x, float y) {
    Vec v = {x, y}, *vp = &v;
    BYTE* b = body(w);
    __asm {
        pushad
        mov ecx, b
        mov eax, vp
        mov edx, 0x46e500
        call edx
        popad
    }
}

// Moves a body (worm or payload) and tells the physics about it.
inline void place_body(BYTE* w, Vec to) {
    BYTE* phys = at<BYTE*>(0x194f6c8);
    const WORD handle = at<WORD>(w, 0x2c);
    at<Vec>(body(w), 0x50) = at<Vec>(body(w), 0x74) = to;
    __asm {
        pushad
        movzx edi, handle
        mov esi, phys
        mov eax, 0x953390
        call eax
        popad
    }
}

inline bool land_at(float x, float y) {
    BYTE* land = at<BYTE*>(0x1950854) + 0x28;
    int solid;
    __asm {
        pushad
        mov esi, land
        push y
        push x
        mov eax, 0x7973c0
        call eax
        mov solid, eax
        popad
    }
    return solid & 0xff;
}

inline void teleport(BYTE* w, float x, float feet_y) {
    ((void(__stdcall*)(BYTE*, int, float, float))0x7d6600)(w, 1, x, feet_y);
}

inline int index_of(BYTE* w) {
    for (int i = 0; i < worm_count() && i < 16; i++) if (worm(i) == w) return i;
    return -1;
}
inline unsigned team_colour(int t) { return at<unsigned>(0xee4f84 + 4 * (at<unsigned>(0x195b350 + 0x24c * t) & 3)); } // bytes r, g, b, a
inline unsigned team_rgb(int t) { const unsigned c = team_colour(t); return (c & 255) << 16 | (c & 0xff00) | (c >> 16 & 255); } // 0xRRGGBB
inline int team_of(BYTE* w) { return at<int>(w, 0x48); }
inline void set_health(BYTE* w, int hp) { ((void(__fastcall*)(BYTE*, void*, int))0x7d4a10)(w, nullptr, hp); }

// The teams on the same side as this one, itself included, as bits.
inline unsigned allies_of(int team) {
    for (int a = 0; a < 4 && a < at<int>(0x195bc74); a++) {
        unsigned side = 0;
        for (int i = 0; i < 4 && i < at<int>(0x195bc7c + 0x18 * a); i++) side |= 1u << (at<int>(0x195bc80 + 0x18 * a + 4 * i) & 31);
        if (side >> team & 1) return side;
    }
    return 1u << team;
}
inline bool is_cpu(int team) { const char* name = at<const char*>(0x195b344 + 0x24c * team); return name && ((const int*)name)[-2]; }

inline char g_team_name[4][40]; // display only
inline void read_team_names() {
    for (int t = 0; t < team_count(); t++) {
        const char *name = nullptr, **result = &name;
        __asm {
            pushad
            mov ecx, t
            push result
            mov eax, 0x9a6b10
            call eax
            add esp, 4
            popad
        }
        if (name && *name) strncpy_s(g_team_name[t], name, _TRUNCATE); else snprintf(g_team_name[t], sizeof g_team_name[t], "team %d", t + 1);
    }
}
inline const char* team_name(int t) { return t >= 0 && t < 4 ? g_team_name[t] : "random"; }

inline void equip(BYTE* w, int id) { ((void(__stdcall*)(void*, int))0x7da080)(w, id); }
inline void take_health(BYTE* w, int damage) { ((void(__fastcall*)(BYTE*, void*, int, int))0x7de3a0)(w, nullptr, damage, 0); } // when the turn is over; negative = heal

inline unsigned living_teams() {
    unsigned teams = 0;
    for (int i = 0; i < worm_count(); i++) if (alive(worm(i))) teams |= 1u << (team_of(worm(i)) & 31);
    return teams;
}

// The game's search for a free spot tries places with a real body, so lend it a worm's and put that back.
inline bool random_spot(Vec& out) {
    BYTE* w = active_worm();
    for (int i = 0; !alive(w) && i < worm_count(); i++) w = worm(i);
    if (!alive(w)) return false;
    BYTE *b = body(w), *phys = at<BYTE*>(0x194f6c8);
    Vec was = at<Vec>(b, 0x50), was2 = at<Vec>(b, 0x74);
    float spot[3] = {-1, -1, -1};
    WORD handle = at<WORD>(w, 0x2c);
    ((void(__stdcall*)(void*, float*, void*))0x7aed10)(at<void*>(0x1950854), spot, w + 0x2c);
    at<Vec>(b, 0x50) = was; at<Vec>(b, 0x74) = was2;
    __asm {
        pushad
        movzx edi, handle
        mov esi, phys
        mov eax, 0x953390
        call eax
        popad
    }
    out = {spot[0], spot[1]};
    return spot[0] > 0;
}

inline void drop(const int* types, int kinds, int count) {
    typedef void(__stdcall * Spawn_t)(void* payloads, const int* type, int count);
    for (int i = 0; i < count; i++) ((Spawn_t)0x938390)(at<void*>(0xf33c10), &types[i % kinds], 1);
}
