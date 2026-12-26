// ChaosMode: a new random effect every round, the same one on every player's PC.
//
// The game is deterministic lockstep, so everything here that changes the match runs inside the game's own logic
// (turn start, damage, explosions) and takes its random numbers from the game's synchronised generator.
// Addresses: see CLAUDE.md and decomp/README.md.
#include <windows.h>
#include <intrin.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "wormsloader.h"
#include "effects.h"

static const WL_Api* api;
static bool* s_on;
static int* s_change;
static bool *s_explain, *s_wanted[kEffects];

static const WL_ModInfo kInfo = {
    "ChaosMode", "1.0.0", "WormsLoader",
    "A new random effect every round: low gravity, tornado winds, giant worms, one weapon for everyone and more. "
    "The lobby host's setting decides, and everyone in the lobby needs the mod.",
    false, "WormsClanWars",
};

static const struct { const char *name, *what; } kText[] = {
    {"Low gravity", "worms and shots fall much slower"},
    {"Invincibility", "only falling off the map can kill"},
    {"Forced weapon", "everyone gets the same random weapon"},
    {"Super damage", "all damage x1.5"},
    {"Super explosions", "explosions are twice as big"},
    {"Big worms", "every worm is twice as big"},
    {"Tornado", "wind three times stronger than normal"},
    {"Pinball", "explosions throw worms 3x as hard"},
    {"Damage roulette", "every hit does between 0x and 3x damage"},
    {"Opposite day", "explosions heal"},
    {"Vampire", "you gain the health you take from enemies"},
    {"Crate rain", "9 crates drop on the map"},
    {"Open arsenal", "every weapon is unlocked"},
    {"Glass legs", "fall damage x3"},
    {"Moon boots", "jump 3x as high and far"},
    {"Ice rink", "worms slide around"},
    {"Bouncy castle", "worms bounce, no fall damage"},
    {"Swap meet", "you trade places with a random worm"},
    {"Glued boots", "no walking, only jumps and tools"},
    {"Homesick", "after your turn you go back to where you started"},
    {"Double tap", "every shot fires twice"},
    {"Shotgun wedding", "three weaker shots at once"},
    {"Boomerang wind", "the wind turns while your shot flies"},
    {"Short fuse", "grenades explode after 1 second"},
    {"Sticky situation", "grenades stick to what they touch"},
    {"Rubber ammo", "rockets bounce once before exploding"},
    {"Butterfingers", "1 in 5 shots drops at your feet"},
    {"Minefield", "25 mines, most of them duds"},
    {"Barrel party", "10 oil drums rain down"},
    {"Rising tide", "the water rises every turn"},
    {"Solid ground", "explosions don't destroy land"},
    {"Swiss cheese", "craters are twice as big"},
    {"Hot potato", "touch a worm to pass the bomb, 4 rounds to go"},
    {"Volatile worms", "dying worms blow up like a holy grenade"},
    {"Shared pain", "a team splits all damage"},
    {"Robin Hood", "each turn the healthiest gives the weakest 20 HP"},
    {"Bounty", "hurt the marked worm to heal yourself"},
    {"Fog of war", "you only see the area around the worm"},
    {"Mirror world", "left and right are swapped"},
    {"Blind aim", "no crosshair, no power bar"},
    {"Panic turn", "15 seconds per turn, no retreat time"},
    {"Mystery", "a hidden effect, find out which one"},
};
static_assert(sizeof kText / sizeof *kText == kEffects, "one line per effect, in the order of the enum");

// Categories of the settings page.
static constexpr struct { const char* title; Effects effects; } kGroups[] = {
    {"Worms and movement", bit(LowGravity) | bit(BigWorms) | bit(MoonBoots) | bit(IceRink) | bit(BouncyCastle) | bit(GlassLegs)
        | bit(GluedBoots) | bit(SwapMeet) | bit(Homesick)},
    {"Weapons and shots", bit(ForcedWeapon) | bit(OpenArsenal) | bit(DoubleTap) | bit(ShotgunWedding) | bit(Boomerang) | bit(ShortFuse)
        | bit(Sticky) | bit(RubberAmmo) | bit(Butterfingers)},
    {"Damage and health", bit(Invincible) | bit(SuperDamage) | bit(Roulette) | bit(OppositeDay) | bit(Vampire) | bit(SharedPain)
        | bit(RobinHood) | bit(Bounty) | bit(HotPotato)},
    {"Explosions and land", bit(SuperExplosions) | bit(Pinball) | bit(SwissCheese) | bit(SolidGround) | bit(VolatileWorms)},
    {"Map and weather", bit(Tornado) | bit(RisingTide) | bit(CrateRain) | bit(Minefield) | bit(BarrelParty)},
    {"Handicaps and surprises", bit(FogOfWar) | bit(MirrorWorld) | bit(BlindAim) | bit(PanicTurn) | bit(Mystery)},
};
constexpr Effects grouped() { Effects e = 0; for (auto& g : kGroups) e ^= g.effects; return e; }
static_assert(grouped() == kAll, "every effect belongs to exactly one category");

// ---- the host's settings ---------------------------------------------------------------
// They travel as one lobby value, "on change explain effects", and are read once at the first turn of a match.
struct Settings { int on = 0, every_turn = 0, explain = 0; Effects effects = 0; };
static Settings s_set;

static const char* my_settings() {
    static char text[40];
    Effects e = 0;
    for (int i = 0; i < kEffects; i++) if (*s_wanted[i]) e |= bit(i);
    snprintf(text, sizeof text, "%d %d %d %llx", *s_on, *s_change, *s_explain, e);
    return text;
}
static Settings read_settings(const char* text) { // from another player: anything unreadable means off
    Settings s;
    if (sscanf_s(text, "%d %d %d %llx", &s.on, &s.every_turn, &s.explain, &s.effects) != 4) return Settings();
    s.effects &= kAll;
    return s;
}

// ---- game memory --------------------------------------------------------------------
template <class T> static T& at(unsigned va) { return *(T*)(uintptr_t)va; }
template <class T> static T& at(void* p, unsigned off) { return *(T*)((BYTE*)p + off); }

static BYTE* turn_stats() { return at<BYTE*>(0x194f6b0); }
static int worm_count() { return at<int>(at<BYTE*>(0x195081c), 0x20); }
static BYTE* worm(int i) { return at<BYTE*>(at<BYTE*>(0x195081c), 0x2c + 4 * i); }
static int health(BYTE* w) { return at<int>(w, 0x38) ^ at<int>(0xed66a4); }
static bool alive(BYTE* w) { return w && at<WORD>(w, 0x2c) != 0xffff && health(w) > 0; }
static BYTE* active_worm() {
    unsigned i = at<unsigned>(turn_stats(), 0x3c);
    return i < (unsigned)worm_count() ? worm(i) : nullptr;
}
static float& gravity() { return at<float>(0x195cf74 + 0x12cc * at<int>(0x1970648)); }
static int team_count() { int n = at<int>(0x195b340); return n < 4 ? n : 4; } // the ammo tables hold 4 teams

// The game's synchronised random generator, 0 <= x < 1. Only call it from game logic.
static float rnd() {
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
static int flags(int id) { return at<int>(0xd37738 + 20 * id + 16); } // 1 = weapon, 2 = utility, 0 = unused slot
static const char* weapon_name(int id) { return at<const char*>(0xd37738 + 20 * id); }

typedef int(__stdcall* Get_t)(void* logic, int team, int id);
typedef void(__stdcall* Set_t)(void* logic, int team, int id, int value);
static int get_ammo(int t, int id) { return ((Get_t)0x8a3fe0)(at<void*>(0x1950770), t, id) & 0xff; }
static int get_delay(int t, int id) { return ((Get_t)0x8a3d10)(at<void*>(0x1950770), t, id) & 0xff; }
static void set_ammo(int t, int id, int v) { ((Set_t)0x8a3e10)(at<void*>(0x1950770), t, id, v); }
static void set_delay(int t, int id, int v) { ((Set_t)0x8a3b40)(at<void*>(0x1950770), t, id, v); }

// False for weapons the game doesn't allow in a cave (air strikes etc.) when the map is one.
static bool usable_here(int id) {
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

// ---- state --------------------------------------------------------------------------
static bool s_ready;   // all hooks are in place
static bool s_active;  // Chaos Mode is on for this match, fixed at its first turn
static bool s_started; // the first turn of this match has begun
static Rounds s_rounds;
static int s_weapon;   // forced weapon
static float s_wind;
static float s_gravity, *s_gravity_at;         // the match's own value while LowGravity is active, and its place: one per match round
static BYTE s_ammo[4][kWeapons], s_delay[4][kWeapons]; // before ForcedWeapon / OpenArsenal
static float s_size[16];                       // the worms' own scale while BigWorms is active
static unsigned s_big;                         // bit per worm that is enlarged

static bool is(Effect e) { return s_active && s_rounds.effect == e; }

// ---- worms: position, speed, stats ------------------------------------------------------
struct Vec { float x, y; };
static BYTE* body(BYTE* w) { return at<BYTE*>(0x194f6c8) + at<WORD>(w, 0x2c) * 0xa4 + 0xa01f0; } // also for payloads
static Vec& pos(BYTE* w) { return at<Vec>(body(w), 0x50); }
static Vec& speed(BYTE* w) { return at<Vec>(body(w), 0x58); }
static Vec& half_box(BYTE* w) { return at<Vec>(body(w), 0x14); }
static float feet(BYTE* w) { return pos(w).y - half_box(w).y; }

static void set_speed(BYTE* w, float x, float y) {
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

static void teleport(BYTE* w, float x, float feet_y) {
    ((void(__stdcall*)(BYTE*, int, float, float))0x7d6600)(w, 1, x, feet_y);
}

static BYTE* random_worm(BYTE* except, unsigned skip = 0) { // skip = bit per worm
    BYTE* pool[16]; int n = 0;
    for (int i = 0; i < worm_count() && i < 16; i++)
        if (alive(worm(i)) && worm(i) != except && !(skip >> i & 1)) pool[n++] = worm(i);
    return n ? pool[Rounds::draw(n, rnd)] : nullptr;
}

static float& stat(BYTE* w, int id) { return at<float>(at<BYTE*>(0x1950828), 0x368 + 4 * (16 * id + at<int>(w, 0x1bc))); }

// ---- state of the single effects ----------------------------------------------------------
static float s_saved[16][4];             // MoonBoots: jump values, IceRink: friction values
static unsigned s_changed;               // bit per worm in s_saved
static BYTE* s_home; static Vec s_home_pos;      // Homesick
static BYTE* s_flying;                   // Boomerang: the payload that turned the wind
static struct { BYTE* p; int wait; } s_rubber[16]; // RubberAmmo: payloads that still bounce; wait > 0 = ticks until armed
static BYTE* s_marked;                   // Bounty: target
constexpr int kBombRounds = 4;
static BYTE* s_bomb; static int s_bomb_end; // HotPotato: holder, and the round in which it blows up. Outlives the effect
static unsigned s_touching;              // HotPotato: worms in contact with the holder
static BYTE* s_explode;                  // blows up in the next tick
static Vec s_last_speed[16], s_bounce[16]; // BouncyCastle: speed before this tick, and the bounce due in this tick
static unsigned s_swapped;               // SwapMeet: worms that have already changed places
static int s_launched;                   // payloads launched so far
static int s_watch_mines; static BYTE s_mine_state[32]; // Minefield: ticks left to log what its mines do
static BYTE *s_duds, s_duds_was; // Minefield: its mines stay mostly duds for the rest of the match
static const char kDeathBlast[] = "Gadget NullGadget Payload WormDeathBlast";
static const char kHolyBlast[] = "Gadget NullGadget Payload HolyHandGrenadeRound";
static char s_death_story[64] = "Gadget NullGadget Payload WormDeathBlast"; // read by the game at every worm death
constexpr float kBlast = 2.f;
static float s_blast_distance = 1;
static bool s_glued, s_solid; // is(GluedBoots), is(SolidGround) as plain flags for the naked hooks
static int s_walk_channel = -1;
static BYTE& dud_mines() { return at<BYTE>(0x195cf38 + 0x12cc * at<int>(0x1970648)); }

// An explosion of the given story at a worm, built the way the game does it for a dying worm (0x7e0f30).
static void explode(BYTE* w, const char* story) {
    BYTE* ctx = at<BYTE*>(0xf24b8c);
    int turn = at<int>(turn_stats(), 0x2c), id;
    if (turn == -1) turn = at<int>(at<BYTE*>(0x194f6ac), 0x28);
    at<int>(ctx, 4) = turn;
    __asm {
        pushad
        mov ebx, ctx
        mov edi, [ebx + 8]
        push turn
        mov eax, 0x9659e0
        call eax
        mov ecx, w
        mov edx, [ecx]
        push ebx
        call dword ptr [edx + 0x54]
        push dword ptr [ebx + 8]
        mov eax, story
        mov edx, 0x966050
        call edx
        mov esi, [ebx + 8]
        mov dword ptr [ebx + 4], -1
        mov eax, [esi + 0x180c]
        mov id, eax
        mov dword ptr [esi + 0x180c], -1
        popad
    }
    ((void(__stdcall*)(void*, Vec*, int, const char*, int, int))0x8c27d0)(at<void*>(0x1950750), &pos(w), id, "BlastLargeFX", 1, 0);
    ((void(__stdcall*)(void*, int))0x965f10)(at<void*>(ctx, 8), id);
}

static void scale_moves(bool on) {
    bool moon = s_rounds.effect == MoonBoots;
    for (int i = 0; i < worm_count() && i < 16; i++) {
        BYTE* w = worm(i);
        if (!w || (!on && !(s_changed >> i & 1))) continue;
        // Jumps: 3 times the height and distance need sqrt(3) times the speed. Ice: Friction, SlidingFriction, SlidingDrag.
        float* v[4] = {&at<float>(w, 0x3b8), &at<float>(w, 0x3bc), &at<float>(w, 0x3c0), &at<float>(w, 0x3c4)};
        if (!moon) { v[0] = &stat(w, 28); v[1] = &stat(w, 59); v[2] = &stat(w, 60); v[3] = nullptr; }
        for (int k = 0; k < 4; k++) {
            if (!v[k]) continue;
            if (on) { s_saved[i][k] = *v[k]; *v[k] *= moon ? 1.7320508f : .08f; }
            else *v[k] = s_saved[i][k];
        }
        if (on) s_changed |= 1u << i;
    }
    if (!on) s_changed = 0;
}

static void lay_mines() {
    BYTE* w = active_worm();
    if (!alive(w)) w = random_worm(nullptr);
    if (!w) return;
    if (!s_duds) { s_duds = &dud_mines(); s_duds_was = *s_duds; *s_duds = 1; }
    int before = s_launched;
    // A mine arms 4 seconds after it appears and goes off at once if a worm is near, so it needs some distance.
    auto near_worm = [](float x, float y) {
        for (int i = 0; i < worm_count(); i++) {
            if (!alive(worm(i))) continue;
            float dx = pos(worm(i)).x - x, dy = pos(worm(i)).y - y;
            if (dx * dx + dy * dy < 60 * 60) return true;
        }
        return false;
    };
    for (int tries = 0; tries < 100 && s_launched - before < 25; tries++) {
        // The game's search for a free spot tries places with a real body, so lend it the worm's and put that back.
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
        if (spot[0] <= 0 || near_worm(spot[0], spot[1])) continue;
        int had = s_launched;
        ((void(__stdcall*)(void*, int, int, float*, int))0x937e70)(at<void*>(0xf33c10), 25, 19, spot, 0); // Mine, kPayload_Mine
        if (s_launched == had) break; // the game holds 32 mines at most
    }
    api->log("[ChaosMode] %d mines", s_launched - before);
    memset(s_mine_state, 0xff, sizeof s_mine_state);
    s_watch_mines = 600;
}

// Logs every state change of a mine in the first 20 seconds of a minefield.
static void watch_mines() {
    if (!s_watch_mines) return;
    s_watch_mines--;
    BYTE** mines = at<BYTE**>(at<BYTE*>(0xf33c10), 0x24 + 12 * 19 + 4);
    for (int i = 0; i < 32; i++) {
        BYTE* m = mines[i];
        bool there = at<BYTE>(m, 0x5c) & 1;
        BYTE now = there ? at<BYTE>(m, 0x100) : 0xff; // 1 armed, 2 fuse burning, 4 not armed yet, 5 dud
        if (now == s_mine_state[i]) continue;
        float nearest = 1e9f;
        for (int k = 0; there && k < worm_count(); k++) {
            if (!alive(worm(k))) continue;
            float dx = pos(worm(k)).x - pos(m).x, dy = pos(worm(k)).y - pos(m).y;
            if (dx * dx + dy * dy < nearest) nearest = dx * dx + dy * dy;
        }
        api->log("[ChaosMode] mine %d: state %d -> %d, dud %d, nearest worm %.0f", i, (signed char)s_mine_state[i], (signed char)now,
                 at<BYTE>(m, 0x114) & 1, there ? sqrtf(nearest) : -1.f);
        s_mine_state[i] = now;
    }
}

static void raise_water(float by) {
    void* water = at<void*>(0x19507c4);
    if (!water) return;
    __asm {
        pushad
        mov edi, water
        push by
        mov eax, 0x81c310
        call eax
        popad
    }
}

static bool touch(BYTE* a, BYTE* b) {
    float dx = pos(a).x - pos(b).x, dy = pos(a).y - pos(b).y;
    float w = half_box(a).x + half_box(b).x + 1, h = half_box(a).y + half_box(b).y + 1;
    return dx < w && -dx < w && dy < h && -dy < h;
}
static unsigned touching(BYTE* holder) {
    unsigned bits = 0;
    for (int i = 0; i < worm_count() && i < 16; i++)
        if (worm(i) != holder && alive(worm(i)) && touch(worm(i), holder)) bits |= 1u << i;
    return bits;
}

static void robin_hood() {
    BYTE *rich = nullptr, *poor = nullptr;
    for (int i = 0; i < worm_count(); i++) {
        BYTE* w = worm(i);
        if (!alive(w)) continue;
        if (!rich || health(w) > health(rich)) rich = w;
        if (!poor || health(w) < health(poor)) poor = w;
    }
    if (!rich || health(rich) == health(poor)) return;
    int give = health(rich) > 20 ? 20 : health(rich) - 1;
    auto set = [](BYTE* w, int hp) { ((void(__fastcall*)(BYTE*, void*, int))0x7d4a10)(w, nullptr, hp); };
    int r = health(rich) - give, p = health(poor) + give;
    set(rich, r);
    set(poor, p);
}

// ---- effects that change the match state ----------------------------------------------
static void save_weapons() {
    for (int t = 0; t < team_count(); t++)
        for (int id = 1; id < kWeapons; id++) { s_ammo[t][id] = (BYTE)get_ammo(t, id); s_delay[t][id] = (BYTE)get_delay(t, id); }
}

static void give_one(int t, int id) {
    int have = get_ammo(t, id);
    if (have < 9) set_ammo(t, id, have + 1); // 9 = the game's maximum, 0xff = infinite
}

// Takes back the copies nobody used and puts the unlock delays back, one turn further on.
// shortcut: a copy found in a crate is also taken back when the player still had the gift, track crates if it matters.
static void restore_weapons() {
    for (int t = 0; t < team_count(); t++)
        for (int id = 1; id < kWeapons; id++) {
            if (!flags(id)) continue;
            int d = s_delay[t][id];
            set_delay(t, id, d == 0 || d == 0xff ? d : d - 1);
            bool gift = s_rounds.effect == ForcedWeapon ? id == s_weapon : flags(id) == 1 && !s_ammo[t][id];
            if (gift && get_ammo(t, id) > s_ammo[t][id]) set_ammo(t, id, s_ammo[t][id]);
        }
}

// Unlock delays run down every turn, so the locks are renewed at each turn start.
static void lock_other_weapons() {
    for (int t = 0; t < team_count(); t++)
        for (int id = 1; id < kWeapons; id++)
            if (flags(id) == 1 || id == kLightningStrike) set_delay(t, id, id == s_weapon ? 0 : 9);
}

static void force_weapon() {
    int pool[kWeapons], n = 0;
    for (int id = 1; id < kWeapons; id++)
        if (flags(id) == 1 && usable_here(id)) pool[n++] = id;
    s_weapon = pool[Rounds::draw(n, rnd)];
    save_weapons();
    for (int t = 0; t < team_count(); t++) give_one(t, s_weapon);
}

static void open_arsenal() {
    save_weapons();
    for (int t = 0; t < team_count(); t++)
        for (int id = 1; id < kWeapons; id++) {
            if (!flags(id)) continue;
            set_delay(t, id, 0);
            if (flags(id) == 1 && !s_ammo[t][id]) give_one(t, id);
        }
}

// Stat 0 = WormScale (the model follows it every frame), 15/16 = collision box, which only changes when set.
// Would a body where the worm is now overlap land or another object?
static bool blocked(BYTE* w) {
    return ((char(__stdcall*)(void*, int, int, int))0x953450)(at<void*>(0x194f6c8), at<WORD>(w, 0x2c), at<int>(0xf2f700), 0x7bbff) != 0;
}

static void set_worm_size(BYTE* w, float scale) {
    float* stats = &at<float>(at<BYTE*>(0x1950828), 0x368) + at<int>(w, 0x1bc);
    float box[2] = {stats[15 * 16] * scale, stats[16 * 16] * scale}, floor = feet(w), x = pos(w).x;
    float* dims = box;
    void* handle = w + 0x2c;
    // Refresh the body the way the game does it, keeping its on/off state: switched off, a worm never moves again.
    unsigned refresh = at<BYTE>(body(w), 0x70) & 0x20 ? 0x95a3a0 : 0x95a300;
    stats[0] = scale;
    __asm {
        push ebx
        push esi
        push edi
        mov eax, dims
        push handle
        mov ecx, 0x95ab60
        call ecx
        mov eax, handle
        mov ecx, refresh
        call ecx
        pop edi
        pop esi
        pop ebx
    }
    // Keep the feet where they are; on a slope the wider body needs to go up a little to come free.
    for (int up = 0; up <= 12; up++) {
        teleport(w, x, floor + up);
        if (!blocked(w)) return;
    }
    teleport(w, x, floor);
}
static void set_big(bool big) {
    for (int i = 0; i < worm_count() && i < 16; i++) {
        BYTE* w = worm(i);
        if (!w || at<WORD>(w, 0x2c) == 0xffff || !health(w)) continue;
        if (big) {
            s_size[i] = at<float>(at<BYTE*>(0x1950828), 0x368 + 4 * at<int>(w, 0x1bc));
            s_big |= 1u << i;
            set_worm_size(w, s_size[i] * 2);
        } else if (s_big >> i & 1) {
            set_worm_size(w, s_size[i]);
        }
    }
    if (!big) s_big = 0;
}

static void drop(const int* types, int kinds, int count) {
    typedef void(__stdcall * Spawn_t)(void* payloads, const int* type, int count);
    for (int i = 0; i < count; i++) ((Spawn_t)0x938390)(at<void*>(0xf33c10), &types[i % kinds], 1);
}

static void end_effect() {
    switch (s_rounds.effect) {
    case LowGravity: *s_gravity_at = s_gravity; s_gravity_at = nullptr; break;
    case ForcedWeapon: case OpenArsenal: restore_weapons(); break;
    case BigWorms: set_big(false); break;
    case MoonBoots: case IceRink: scale_moves(false); break;
    case VolatileWorms: strcpy_s(s_death_story, kDeathBlast); break;
    }
}

static void begin_effect() {
    static const int kCrates[] = {0, 1, 2}, kBarrel[] = {5}; // health, weapon, utility
    s_marked = nullptr;
    s_swapped = 0;
    switch (s_rounds.effect) {
    case LowGravity: s_gravity_at = &gravity(); s_gravity = *s_gravity_at; *s_gravity_at *= .35f; break;
    case ForcedWeapon: force_weapon(); break;
    case OpenArsenal: open_arsenal(); break;
    case BigWorms: set_big(true); break;
    case CrateRain: drop(kCrates, 3, 9); break;
    case BarrelParty: drop(kBarrel, 1, 10); break;
    case MoonBoots: case IceRink: scale_moves(true); break;
    case Minefield: lay_mines(); break;
    case HotPotato:
        s_bomb = random_worm(nullptr);
        s_bomb_end = s_rounds.number + kBombRounds;
        if (s_bomb) s_touching = touching(s_bomb);
        break;
    case Bounty: s_marked = random_worm(nullptr); break;
    case VolatileWorms: strcpy_s(s_death_story, kHolyBlast); break;
    case Tornado: s_wind = rnd() < .5f ? -3.f : 3.f; break; // the game's own maximum is 1
    }
}

static void update_label(bool match) {
    char text[300] = "Chaos Mode";
    int n = 10, shown = s_rounds.hidden ? Mystery : s_rounds.effect;
    if (s_started && shown != None) {
        const char* name = shown == Mystery ? "???" : kText[shown].name;
        n += shown == ForcedWeapon ? snprintf(text + n, sizeof text - n, "\n%s: %s", name, weapon_name(s_weapon))
                                   : snprintf(text + n, sizeof text - n, "\n%s", name);
        if (s_set.explain) n += snprintf(text + n, sizeof text - n, " - %s", kText[shown].what);
    }
    if (alive(s_bomb)) {
        int left = s_bomb_end - s_rounds.number;
        snprintf(text + n, sizeof text - n, "\nThe bomb explodes in %d round%s", left, left == 1 ? "" : "s");
    }
    api->set_label("ChaosMode", text, match ? .68f : .98f); // in a match the timer and the wind are below it
}

// Runs at the start of every turn, after the game has picked the wind and before the team gets control.
static void __cdecl on_turn() {
    if (!s_started) {
        s_started = true;
        const char* v = api->host_value("chaos", nullptr);
        s_set = read_settings(v ? v : my_settings()); // null = not in a lobby
        s_active = s_ready && s_set.on;
        s_rounds = Rounds();
        api->log("[ChaosMode] match started, chaos %s, new effect every %s, effects %llx", s_active ? "on" : "off",
                 s_set.every_turn ? "turn" : "round", s_set.effects);
    }
    if (!s_active) return;
    BYTE* ts = turn_stats();
    if (alive(s_home)) teleport(s_home, s_home_pos.x, s_home_pos.y);
    s_home = s_flying = nullptr; // the game has just picked new wind
    memset(s_rubber, 0, sizeof s_rubber);
    unsigned team = at<unsigned>(ts, 0x38);
    Rounds next = s_rounds;
    bool fresh = next.turn(team, rnd, s_set.effects & ~(alive(s_bomb) ? bit(HotPotato) : 0), s_set.every_turn != 0); // one bomb at a time
#ifdef CHAOS_TEST // test build: a new effect every turn, all of them in order, starting at CHAOS_TEST
    static int test = CHAOS_TEST;
    fresh = true;
    { next.effect = test++ % Mystery; next.hidden = false; }
#endif
    if (s_bomb && next.number >= s_bomb_end) { s_explode = s_bomb; s_bomb = nullptr; }
    if (fresh) {
        end_effect();
        s_rounds = next;
        begin_effect();
        api->log("[ChaosMode] round %d: %s%s %s", s_rounds.number, s_rounds.effect == None ? "no effect" : kText[s_rounds.effect].name, s_rounds.hidden ? " (mystery)" : "",
                 s_rounds.effect == ForcedWeapon ? weapon_name(s_weapon) : "");
    } else {
        s_rounds = next;
    }
    float& wind = at<float>(ts, 0x48);
    BYTE* me = active_worm();
    if (is(Tornado)) wind = s_wind;
    if (is(Boomerang)) wind = wind < 0 ? -1.f : 1.f; // weak wind would hide the effect
    if (is(RisingTide)) raise_water(12);
    if (is(RobinHood)) robin_hood();
    if (is(SwapMeet) && alive(me)) {
        // Everyone changes places once before a worm, and with it a place, comes up again.
        BYTE* other = random_worm(me, s_swapped);
        if (!other) { s_swapped = 0; other = random_worm(me); }
        if (other) {
            int mine = -1, theirs = -1;
            for (int i = 0; i < worm_count() && i < 16; i++) { if (worm(i) == me) mine = i; if (worm(i) == other) theirs = i; }
            if (mine >= 0) s_swapped |= 1u << mine | 1u << theirs;
            api->log("[ChaosMode] swap: worm %d at %.0f %.0f with worm %d at %.0f %.0f", mine, pos(me).x, pos(me).y, theirs, pos(other).x, pos(other).y);
            Vec a = {pos(me).x, feet(me)}, b = {pos(other).x, feet(other)};
            teleport(me, b.x, b.y);
            teleport(other, a.x, a.y);
        }
    }
    if (is(Homesick) && alive(me)) { s_home = me; s_home_pos = {pos(me).x, feet(me)}; }
    if (is(ForcedWeapon)) {
        lock_other_weapons();
        unsigned i = at<unsigned>(ts, 0x3c);
        if (i < (unsigned)worm_count()) ((void(__stdcall*)(void*, int))0x7da080)(worm(i), s_weapon); // Worm::SetEquip
    }
    s_walk_channel = ((int(__cdecl*)(const char*))0x9e7250)("WalkLeftRight"); // the game fills this table after the mods load
    s_glued = is(GluedBoots);
    s_solid = is(SolidGround);
    s_blast_distance = is(SuperExplosions) ? 1 / kBlast : 1;
#ifdef CHAOS_TEST
    api->log("[Chaos] team %u worm %u wind %.2f gravity %.3f", team, at<unsigned>(ts, 0x3c), at<float>(ts, 0x48), gravity());
    for (int i = 0; i < worm_count(); i++) {
        if (!worm(i) || at<WORD>(worm(i), 0x2c) == 0xffff) continue;
        BYTE* w = worm(i);
        float* stats = &at<float>(at<BYTE*>(0x1950828), 0x368) + at<int>(w, 0x1bc);
        api->log("[Chaos]   worm %d team %d hp %d max %d weapon %d pos %.1f %.1f scale %.2f box %.2f %.2f shape %.2f %.2f", i, at<int>(w, 0x48),
                 health(w), at<int>(w, 0x3c), at<int>(w, 0x1c4), pos(w).x, pos(w).y,
                 stats[0], stats[15 * 16], stats[16 * 16], half_box(w).x, half_box(w).y);
    }
    for (int t = 0; t < team_count(); t++) {
        char line[900]; int n = 0;
        for (int id = 1; id < kWeapons; id++)
            if (flags(id)) n += snprintf(line + n, sizeof line - n, "%d:%d/%d ", id, get_ammo(t, id), get_delay(t, id));
        api->log("[Chaos]   team %d ammo/delay %s", t, line);
    }
#endif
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

// ---- effects on damage and explosions ---------------------------------------------------
// StoryReader::Get reads every damage and blast value by name; the return address tells which use it is.
typedef int(__fastcall* StoryGet_t)(void* reader, void* edx, const char* name, float* out);
static StoryGet_t o_story_get;

static int __fastcall h_story_get(void* reader, void* edx, const char* name, float* out) {
    int r = o_story_get(reader, edx, name, out);
    if (!s_active || r < 0) return r;
    unsigned from = (unsigned)(uintptr_t)_ReturnAddress();
#ifdef CHAOS_TEST
    float was = *out;
#endif
    switch (from) {
    case 0x8c2953: case 0x953afd: case 0x953d4d:  // Exp-Range: the explosion, and the two loops over what it hits
    case 0x8c2b0e: case 0x8c2b72:                 // Land-Gouge-Radius, Push-Range-Max
        if (from == 0x8c2b0e && is(SolidGround)) *out = 0; // the game cuts twice, the second cut has no hook but skips radius 0
        if (from == 0x8c2b0e && is(SwissCheese)) *out *= 2;
        if (is(SuperExplosions)) *out *= kBlast;
        break;
    case 0x7d91c3: case 0x7d91d9: // Push-Delta-x, -y on a worm
        if (is(Pinball)) *out *= 3;
        break;
    case 0x7d905b: // Shock-Damage: blasts
        if (is(ShotgunWedding)) *out *= .5f;
        // fall through
    case 0x7e07d3: case 0x7e0558: // Damage-Health, Damage-Fire
        if (is(SuperDamage)) *out *= 1.5f;
        if (is(Roulette) && *out > 0) *out *= rnd() * 3;
        break;
    case 0x7e06c2: // Damage-Fall
        if (is(GlassLegs)) *out *= 3;
        if (is(SuperDamage)) *out *= 1.5f;
        if (is(Roulette) && *out > 0) *out *= rnd() * 3;
        break;
    default: return r;
    }
#ifdef CHAOS_TEST
    if (was != *out) api->log("[Chaos] %s %.2f -> %.2f (%x)", name, was, *out, from);
#endif
    return r;
}

// Worm::ShockDamage, called through the Worm vtable: out[0] = damage of a blast. It drops anything below zero, so negate the result.
typedef int(__fastcall* Shock_t)(BYTE* w, void* edx, void* story, float* out);
static int __fastcall h_shock(BYTE* w, void* edx, void* story, float* out) {
    int r = ((Shock_t)0x7d9010)(w, edx, story, out);
    if (is(OppositeDay)) out[0] = -out[0];
    return r;
}

// Blast damage falls off with the distance to the centre ([esp+0x30] here): a bigger blast must count it as closer.
static void* o_blast_distance;

static __declspec(naked) void h_blast_distance() {
    __asm {
        fld dword ptr [esp + 0x30]
        fmul s_blast_distance
        fstp dword ptr [esp + 0x30]
        jmp o_blast_distance
    }
}

// Worm::TakeDamage(damage, shock): records damage (negative = heal), subtracted from the health after the turn.
typedef void(__fastcall* TakeDamage_t)(BYTE* w, void* edx, int damage, int shock);
static TakeDamage_t o_take_damage;
static void __fastcall h_take_damage(BYTE* w, void* edx, int damage, int shock) {
    if (is(SharedPain) && damage > 0) {
        BYTE* mates[16]; int n = 0;
        for (int i = 0; i < worm_count() && n < 16; i++)
            if (worm(i) != w && alive(worm(i)) && at<int>(worm(i), 0x48) == at<int>(w, 0x48)) mates[n++] = worm(i);
        int part = damage / (n + 1);
        for (int i = 0; i < n && part; i++) o_take_damage(mates[i], nullptr, part, 0);
        damage -= part * n;
    }
    int before = at<int>(w, 0x40) + at<int>(w, 0x44);
    o_take_damage(w, edx, damage, shock);
    if (!(is(Vampire) || (is(Bounty) && w == s_marked)) || damage <= 0) return;
    int taken = at<int>(w, 0x40) + at<int>(w, 0x44) - before, left = health(w) - before;
    if (taken > left) taken = left; // no extra health for hitting harder than needed
    BYTE* attacker = active_worm();
    if (taken > 0 && attacker && health(attacker) > 0 && at<int>(attacker, 0x48) != at<int>(w, 0x48))
        o_take_damage(attacker, nullptr, -taken, 0);
}

// Worms, barrels, mines: subtracts the recorded damage from the health. Drowning and falling off the map set the health directly.
typedef void(__fastcall* ApplyDamage_t)(BYTE* w);
static ApplyDamage_t o_apply_damage;
static void __fastcall h_apply_damage(BYTE* w) {
    int hp = health(w);
    if (at<unsigned>(w, 0) != 0xdf5e14) return o_apply_damage(w); // vtable of Worm
    if (is(Invincible) && hp > 0 && at<int>(w, 0x40) + at<int>(w, 0x44) >= hp) {
        at<int>(w, 0x40) = hp - 1;
        at<int>(w, 0x44) = 0;
    }
#ifdef CHAOS_TEST
    if (at<int>(w, 0x40) || at<int>(w, 0x44)) api->log("[Chaos] apply: hp %d, pending %d + %d", hp, at<int>(w, 0x40), at<int>(w, 0x44));
#endif
    o_apply_damage(w);
}

// ---- effects on shots -----------------------------------------------------------------------
static bool simulating() { return at<BYTE>(0x1950810) != 0; } // the game's trajectory previews and replays

// Every gadget launches its payload here. Drop +0x30 = speed.
typedef void(__stdcall* Shoot_t)(void* payloads, BYTE* drop);
static Shoot_t o_shoot;
static void __stdcall h_shoot(void* payloads, BYTE* drop) {
    // 0x93d38c = the fragments of a cluster weapon: they are not shots
    if (!s_active || simulating() || (unsigned)(uintptr_t)_ReturnAddress() == 0x93d38c) return o_shoot(payloads, drop);
    Vec& v = at<Vec>(drop, 0x30);
    const Vec aimed = v;
    if (is(Butterfingers) && rnd() < .2f) { v.x *= .06f; v.y *= .06f; }
    if (is(Boomerang) && !s_flying) at<float>(turn_stats(), 0x48) *= -1;
    int before = s_launched;
    o_shoot(payloads, drop);
    BYTE& steered = at<BYTE>(drop, 0x62); // the player controls the last shot with this set: keep it the real one
    const BYTE was = steered;
    steered = 0;
    if (is(DoubleTap)) { v.x *= .9f; v.y *= .9f; o_shoot(payloads, drop); }
    if (is(ShotgunWedding))
        for (int side = -1; side <= 1; side += 2) { // about 9 degrees up and down
            v = {aimed.x - aimed.y * .15f * side, aimed.y + aimed.x * .15f * side};
            o_shoot(payloads, drop);
        }
    v = aimed;
    steered = was;
    if (is(DoubleTap) || is(ShotgunWedding)) {
        static int last;
        BYTE* w = active_worm();
        int id = w ? at<int>(w, 0x1c4) : 0, shots = s_launched - before;
        if (id < 0 || id >= kWeapons) id = 0;
        if (last != id * 8 + shots) api->log("[ChaosMode] %s: %d shots", weapon_name(id), shots); // once, not for every flame
        last = id * 8 + shots;
    }
}

// Every payload type has a fixed number of objects, made once. Most weapons have a single one, which a second shot
// would take away from the first: make 3.
typedef void(__stdcall* MakePool_t)(void* payloads, int type, unsigned count, int recycle, const char* name);
static MakePool_t o_make_pool;
static void __stdcall h_make_pool(void* payloads, int type, unsigned count, int recycle, const char* name) {
    static bool logged;
    if (!logged) api->log("[ChaosMode] payload pools enlarged");
    logged = true;
    o_make_pool(payloads, type, count == 1 && (recycle & 1) ? 3 : count, recycle, name);
}

// Payload::Launch. Flags +0x5c: 1 in play, 8 explodes on impact, 0x10 sticks.
typedef void(__fastcall* Launch_t)(BYTE* p, void* edx, BYTE* drop);
static Launch_t o_launch, o_launch_grenade;
static void __fastcall h_launch(BYTE* p, void* edx, BYTE* drop) {
    o_launch(p, edx, drop);
    if (!simulating()) s_launched++;
    if (!s_active || simulating()) return;
    if (is(Boomerang) && !s_flying) s_flying = p;
    if (is(RubberAmmo) && (at<BYTE>(p, 0x5c) & 8))
        for (auto& r : s_rubber)
            if (!r.p) { r = {p, 0}; at<BYTE>(p, 0x5c) &= ~8; break; }
}

// Grenades. Drop +0x50 = fuse in ms, -1 = none.
static void __fastcall h_launch_grenade(BYTE* p, void* edx, BYTE* drop) {
    int fuse = at<int>(drop, 0x50);
    if (is(ShortFuse) && fuse > 1000) at<int>(drop, 0x50) = 1000;
    o_launch_grenade(p, edx, drop);
    at<int>(drop, 0x50) = fuse;
    if (is(Sticky)) at<BYTE>(p, 0x5c) |= 0x10;
}

// Payload hits something. Contact +8 = surface normal.
static Launch_t o_impact;
static void __fastcall h_impact(BYTE* p, void* edx, BYTE* contact) {
    Vec v = {}, n = at<Vec>(contact, 8);
    decltype(&s_rubber[0]) hit = nullptr;
    if (is(RubberAmmo)) for (auto& r : s_rubber) if (r.p == p) hit = &r;
    if (hit) v = speed(p);
    o_impact(p, edx, contact);
    float dot = v.x * n.x + v.y * n.y;
    if (!hit || hit->wait || !(at<BYTE>(p, 0x5c) & 1) || n.x * n.x + n.y * n.y < .5f || !dot) return;
    set_speed(p, (v.x - 2 * dot * n.x) * .8f, (v.y - 2 * dot * n.y) * .8f);
    hit->wait = 8; // it touches the ground for a few more ticks, arm it after that
}

// A worm lands: fall damage, and "hurt" for the active worm, which ends its turn. Bounces instead.
typedef void(__stdcall* Land_t)(BYTE* w, float impact);
static Land_t o_land;
static void __stdcall h_land(BYTE* w, float impact) {
    if (!is(BouncyCastle)) return o_land(w, impact);
    float height = at<float>(w, 0x388) - pos(w).y; // from the highest point
    if (height < 15) return; // about two worms high; also what ends the bouncing
    for (int i = 0; i < worm_count() && i < 16; i++)
        if (worm(i) == w) s_bounce[i] = {s_last_speed[i].x, .7f * ((float(__stdcall*)(float))0x7d3e10)(height)}; // impact speed
}

static void bounce(BYTE* w, Vec v) {
    teleport(w, pos(w).x, feet(w) + 1); // off the ground
    __asm {
        pushad
        mov eax, w
        push 0x10 // falling. The game's push (0x7e0050) would take the control away from the worm
        mov edx, 0x7d6ac0
        call edx
        popad
    }
    set_speed(w, v.x, v.y);
}

// ---- every logic tick -------------------------------------------------------------------------
typedef void(__stdcall* Tick_t)(void* worms, int key);
static Tick_t o_tick;
static void __stdcall h_tick(void* worms, int key) {
    o_tick(worms, key);
    if (!s_active || simulating() || !turn_stats()) return;
    if (BYTE* w = s_explode) { s_explode = nullptr; if (alive(w)) explode(w, kHolyBlast); }
    if (s_flying && !(at<BYTE>(s_flying, 0x5c) & 1)) { s_flying = nullptr; at<float>(turn_stats(), 0x48) *= -1; }
    for (auto& r : s_rubber)
        if (r.p && (!(at<BYTE>(r.p, 0x5c) & 1) || (r.wait && !--r.wait))) {
            if (at<BYTE>(r.p, 0x5c) & 1) at<BYTE>(r.p, 0x5c) |= 8;
            r.p = nullptr;
            r.wait = 0;
        }
    if (!alive(s_bomb)) s_bomb = nullptr;
    if (s_bomb) {
        unsigned now = touching(s_bomb), fresh = now & ~s_touching;
        s_touching = now;
        for (int i = 0; i < 16; i++)
            if (fresh >> i & 1) { s_bomb = worm(i); s_touching = touching(s_bomb); break; }
    }
    for (int i = 0; i < worm_count() && i < 16; i++) {
        BYTE* w = worm(i);
        Vec up = s_bounce[i];
        s_bounce[i] = s_last_speed[i] = {};
        if (!alive(w)) continue;
        if (up.y > 0) bounce(w, up);
        s_last_speed[i] = speed(w);
    }
    watch_mines();
}

// ---- walking, input, turn time, land, mines -------------------------------------------------------
// Worm starts walking (esi = worm, +0x1b0 = walking speed).
static void* o_walk;
static __declspec(naked) void h_walk() {
    __asm {
        call o_walk
        cmp s_glued, 0
        je done
        mov dword ptr [esi + 0x1b0], 0
    done:
        ret
    }
}

// Value of an input event, the same on every PC. eax = event pointer; event +0x14 = channel.
static float __cdecl input_factor(BYTE** event) {
    return is(MirrorWorld) && *event && at<int>(*event, 0x14) == s_walk_channel ? -1.f : 1.f;
}
static void* o_input;
static __declspec(naked) void h_input() {
    __asm {
        push eax
        call o_input
        call input_factor
        add esp, 4
        fmulp st(1), st
        ret
    }
}

// Two callers set the time of a turn and of the retreat.
typedef void(__stdcall* SetTime_t)(int ms);
static SetTime_t o_set_time;
static void __stdcall h_set_time(int ms) {
    unsigned from = (unsigned)(uintptr_t)_ReturnAddress();
    if (is(PanicTurn) && from == 0x888a77 && ms > 15000) ms = 15000;
    if (is(PanicTurn) && from == 0x88846c) ms = 100;
    o_set_time(ms);
}

// Cuts a crater: eax = land, stack x, y, radius; al = nothing was removed.
static void* o_carve;
static __declspec(naked) void h_carve() {
    __asm {
        cmp s_solid, 0
        jne solid
        jmp o_carve
    solid:
        mov al, 1
        ret 12
    }
}

typedef int(__cdecl* DudChance_t)();
static DudChance_t o_dud_chance;
static int __cdecl h_dud_chance() { return s_active && s_duds ? 85 : o_dud_chance(); }

// HUD power bar and crosshair: +5 = wanted, +6 = current visibility.
typedef void(__fastcall* Hud_t)(BYTE* hud, void* edx, int arg);
static Hud_t o_power_bar, o_reticle;
static void blind(Hud_t draw, BYTE* hud, int arg) {
    BYTE wanted = at<BYTE>(hud, 5);
    if (is(BlindAim)) at<WORD>(hud, 5) = 0;
    draw(hud, nullptr, arg);
    if (is(BlindAim)) at<BYTE>(hud, 5) = wanted;
}
static void __fastcall h_power_bar(BYTE* hud, void*, int arg) { blind(o_power_bar, hud, arg); }
static void __fastcall h_reticle(BYTE* hud, void*, int arg) { blind(o_reticle, hud, arg); }

// ---- drawing ------------------------------------------------------------------------------------
static Vec to_screen(float x, float y) {
    float world[3] = {x, y, 0}, hud[3] = {}, *point = world, *result = hud;
    __asm {
        pushad
        push result
        push point
        xor eax, eax // the game's own camera
        mov edx, 0xb5ec20
        call edx
        add esp, 8
        popad
    }
    return {hud[0], hud[1]};
}

static void mark(const char* key, BYTE* w, const char* text) {
    if (!w) return api->set_marker(key, 0, 0, "");
    Vec c = to_screen(pos(w).x, pos(w).y + half_box(w).y * 5);
    api->set_marker(key, c.x, c.y, text);
}

static void draw_extras(bool match) {
    static bool drawn;
    BYTE* me = match && is(FogOfWar) ? active_worm() : nullptr;
    BYTE* target = match && is(Bounty) && !s_rounds.hidden && alive(s_marked) ? s_marked : nullptr;
    BYTE* bomb = match && alive(s_bomb) ? s_bomb : nullptr;
    if (!alive(me)) me = nullptr;
    if (!me && !target && !bomb && !drawn) return;
    drawn = me || target || bomb;
    mark("ChaosMode.bounty", target, "BOUNTY");
    mark("ChaosMode.bomb", bomb, "BOMB");
    if (me) {
        Vec c = to_screen(pos(me).x, pos(me).y), edge = to_screen(pos(me).x + 60, pos(me).y);
        api->set_spotlight("ChaosMode", c.x, c.y, edge.x > c.x ? edge.x - c.x : c.x - edge.x);
    } else {
        api->set_spotlight("ChaosMode", 0, 0, 0);
    }
}

// ---- end of a match --------------------------------------------------------------------------
// Runs when the game deletes its worms: a rematch follows so quickly that on_frame never sees the gap.
static void __cdecl match_over() {
    if (!s_started) return;
    // The match rules outlive the match, everything else is rebuilt for the next one.
    if (s_gravity_at) *s_gravity_at = s_gravity;
    if (s_duds) *s_duds = s_duds_was;
    strcpy_s(s_death_story, kDeathBlast);
    s_gravity_at = nullptr;
    s_duds = nullptr;
    s_home = s_flying = s_marked = s_bomb = s_explode = nullptr;
    memset(s_rubber, 0, sizeof s_rubber);
    s_changed = s_big = s_touching = s_swapped = 0;
    s_watch_mines = 0;
    memset(s_bounce, 0, sizeof s_bounce);
    s_blast_distance = 1;
    s_started = s_active = s_glued = s_solid = false;
    s_rounds = Rounds();
    api->log("[ChaosMode] match over");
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

// -------------------------------------------------------------------------------------
static void on_frame(void*) {
    bool match = turn_stats() && at<void*>(0x195081c);
    draw_extras(match);
#ifdef CHAOS_TEST
    static int was = -1;
    int now = (turn_stats() ? 1 : 0) + (at<void*>(0x195081c) ? 2 : 0);
    if (now != was) api->log("[Chaos] turn stats %d, worms %d", now & 1, now >> 1);
    was = now;
#endif
    if (!match) {
        match_over();
        s_set = read_settings(api->host_value("chaos", my_settings()));
    }
    if (match && s_started ? s_active : s_set.on != 0) update_label(match); else api->set_label("ChaosMode", "", 1);
}

extern "C" __declspec(dllexport) const WL_ModInfo* WL_GetModInfo() { return &kInfo; }

extern "C" __declspec(dllexport) void WL_ModInit(const WL_Api* a) {
    api = a;
    if (api->version < 3) { api->log("[ChaosMode] needs WormsLoader 1.3.0"); return; }
    static const char* const kChange[] = {"Every round", "Every turn"};
    s_on = api->setting_bool("enabled", "Chaos Mode\nonline, the host's settings count for all", true);
    s_explain = api->setting_bool("explain", "Explanations\nsay what the effect does, next to its name", true);
    s_change = api->setting_enum("change", "New effect\nA round is over once every team had a turn.", 0, kChange, 2);
    for (auto& g : kGroups) {
        api->setting_group(g.title);
        for (int i = 0; i < kEffects; i++) {
            if (!(g.effects & bit(i))) continue;
            char id[40], label[120];
            snprintf(id, sizeof id, "effect_%s", kText[i].name);
            for (char* c = id; *c; c++) *c = *c == ' ' ? '_' : (char)tolower(*c);
            snprintf(label, sizeof label, "%s\n%s", kText[i].name, kText[i].what);
            s_wanted[i] = api->setting_bool(id, label, true);
        }
    }
    int bad = api->hook(api->exe(0x968210), (void*)h_pick_wind, &o_pick_wind);
    bad |= api->hook(api->exe(0x960b30), (void*)h_story_get, (void**)&o_story_get);
    bad |= api->hook(api->exe(0x9539ee), (void*)h_blast_distance, &o_blast_distance);
    bad |= api->hook(api->exe(0x7de3a0), (void*)h_take_damage, (void**)&o_take_damage);
    bad |= api->hook(api->exe(0x957f50), (void*)h_apply_damage, (void**)&o_apply_damage);
    const struct { unsigned va; void* detour; void** original; } hooks[] = {
        {0x936f10, (void*)h_shoot, (void**)&o_shoot},
        {0x9394b0, (void*)h_make_pool, (void**)&o_make_pool},
        {0x7dea80, (void*)h_land, (void**)&o_land},
        {0x93e130, (void*)h_launch, (void**)&o_launch},
        {0x8d3630, (void*)h_launch_grenade, (void**)&o_launch_grenade},
        {0x93d570, (void*)h_impact, (void**)&o_impact},
        {0x7d3650, (void*)h_tick, (void**)&o_tick},
        {0x7d23db, (void*)h_worms_gone, &o_worms_gone},
        {0x7d6db0, (void*)h_walk, &o_walk},
        {0x9af560, (void*)h_input, &o_input},
        {0x885290, (void*)h_set_time, (void**)&o_set_time},
        {0x7968a0, (void*)h_carve, &o_carve},
        {0x9c83a0, (void*)h_dud_chance, (void**)&o_dud_chance},
        {0x8981d0, (void*)h_power_bar, (void**)&o_power_bar},
        {0x895fb0, (void*)h_reticle, (void**)&o_reticle},
    };
    for (auto& h : hooks) bad |= api->hook(api->exe(h.va), h.detour, h.original);
    const char* story = s_death_story;
    bad |= api->patch(api->exe(0x7e0f83), &story, 4); // the story text of the worm death blast
    void* shock = (void*)h_shock;
    bad |= api->patch(api->exe(0xdf5e70), &shock, 4); // ShockDamage slot of the Worm vtable; CustomItems hooks the function itself
    if (bad) { api->log("[ChaosMode] hook failed, mod off"); return; }
    s_ready = true;
    api->on_frame(on_frame, nullptr);
}
