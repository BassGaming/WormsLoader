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
    "ChaosMode", "1.1.1", "WormsLoader",
    "A new random effect every round: low gravity, tornado winds, giant worms, one weapon for everyone and more. "
    "The lobby host's setting decides, and everyone in the lobby needs the mod. Off until you turn it on.",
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
    {"Weapon roulette", "your weapon changes every 3 seconds until you fire"},
    {"Recoil", "firing throws you backwards"},
    {"Cluster everything", "every explosion drops 3 bomblets"},
    {"Magnet shells", "shots curve towards the nearest enemy"},
    {"Portal shot", "worms you hit land in a random spot, unhurt"},
    {"Recall", "press the key to jump back to where you were 5 seconds ago"},
    {"Tethered", "you can't get far away from your nearest teammate"},
    {"Explosive steps", "every jump leaves a small mine, 3 seconds"},
    {"Lightning storm", "after each turn lightning hits the highest worm"},
    {"Meteor shower", "4 meteors fall after each turn"},
    {"Floor is lava", "10 damage per turn on the lowest third of the map"},
    {"Healing zone", "end your turn in the zone for 30 HP"},
    {"King of the hill", "the highest worm gains 15 HP per turn"},
    {"Zombies", "a dead worm comes back with 1 HP"},
    {"Sudden scare", "everyone shows 1 HP, the real health comes back later"},
    {"Health swap", "hit an enemy to swap your health with theirs"},
    {"Friendly fire bonus", "hurt your own team to get a crate"},
    {"Pacifist prize", "do no damage in your turn to gain 30 HP"},
    {"Body swap", "you control a random enemy worm"},
    {"Double trouble", "two effects at once"},
    {"Vote", "everyone who isn't on turn picks the next effect"},
    {"Jinx", "the weakest team picks the next effect and who gets it"},
    {"Mystery", "a hidden effect, find out which one"},
};
static_assert(sizeof kText / sizeof *kText == kEffects, "one line per effect, in the order of the enum");

// Categories of the settings page.
static constexpr struct { const char* title; Effects effects; } kGroups[] = {
    {"Worms and movement", bit(LowGravity) | bit(BigWorms) | bit(MoonBoots) | bit(IceRink) | bit(BouncyCastle) | bit(GlassLegs)
        | bit(GluedBoots) | bit(SwapMeet) | bit(Homesick) | bit(Recall) | bit(Tethered) | bit(ExplosiveSteps)},
    {"Weapons and shots", bit(ForcedWeapon) | bit(OpenArsenal) | bit(DoubleTap) | bit(ShotgunWedding) | bit(Boomerang) | bit(ShortFuse)
        | bit(Sticky) | bit(RubberAmmo) | bit(Butterfingers) | bit(WeaponRoulette) | bit(Recoil) | bit(Magnet) | bit(PortalShot)},
    {"Damage and health", bit(Invincible) | bit(SuperDamage) | bit(Roulette) | bit(OppositeDay) | bit(Vampire) | bit(SharedPain)
        | bit(RobinHood) | bit(Bounty) | bit(HotPotato) | bit(Zombies) | bit(SuddenScare) | bit(HealthSwap) | bit(FriendlyFire) | bit(Pacifist)},
    {"Explosions and land", bit(SuperExplosions) | bit(Pinball) | bit(SwissCheese) | bit(SolidGround) | bit(VolatileWorms) | bit(Cluster)},
    {"Map and weather", bit(Tornado) | bit(RisingTide) | bit(CrateRain) | bit(Minefield) | bit(BarrelParty) | bit(LightningStorm) | bit(Meteors) | bit(Lava)
        | bit(HealingZone) | bit(KingOfHill)},
    {"Handicaps and surprises", bit(FogOfWar) | bit(MirrorWorld) | bit(BlindAim) | bit(PanicTurn) | bit(BodySwap) | bit(DoubleTrouble) | bit(Vote) | bit(Jinx) | bit(Mystery)},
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

static bool simulating() { return at<BYTE>(0x1950810) != 0; } // the game's trajectory previews and replays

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

static Effects s_live; // in force right now: a jinx only counts in its victim's turns

static bool is(Effect e) { return s_active && (s_live & bit(e)); }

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

static int index_of(BYTE* w) {
    for (int i = 0; i < worm_count() && i < 16; i++) if (worm(i) == w) return i;
    return -1;
}
static int team_of(BYTE* w) { return at<int>(w, 0x48); }
static void set_health(BYTE* w, int hp) { ((void(__fastcall*)(BYTE*, void*, int))0x7d4a10)(w, nullptr, hp); }
static BYTE* highest_worm() {
    BYTE* top = nullptr;
    for (int i = 0; i < worm_count(); i++) if (alive(worm(i)) && (!top || pos(worm(i)).y > pos(top).y)) top = worm(i);
    return top;
}
static unsigned living_teams() {
    unsigned teams = 0;
    for (int i = 0; i < worm_count(); i++) if (alive(worm(i))) teams |= 1u << (team_of(worm(i)) & 31);
    return teams;
}
static unsigned now() { return at<unsigned>(at<BYTE*>(0x194f618), 0x2c); } // match time in ms, the same on every PC
// 1 stable, 2 walking, 4 turning; + 8 jumping, 0x10 falling: the worm moves by itself, no tool or blast involved
static bool on_foot(BYTE* w) { return (at<int>(w, 0x1a8) & 7) != 0; }
static bool moves_itself(BYTE* w) { return (at<int>(w, 0x1a8) & 0x1f) != 0; }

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
static const char kGrenadeBlast[] = "Gadget NullGadget Payload GrenadeRound";
static const char kHolyBlast[] = "Gadget NullGadget Payload HolyHandGrenadeRound";
static char s_death_story[64] = "Gadget NullGadget Payload WormDeathBlast"; // read by the game at every worm death
constexpr float kBlast = 2.f;
static float s_blast_distance = 1;
static bool s_glued, s_solid; // is(GluedBoots), is(SolidGround) as plain flags for the naked hooks
static int s_walk_channel = -1;
// Single turns
static BYTE* s_turn_worm;                // whose turn it is
static bool s_turn_over, s_dealt;        // the worm can't act any more; it hurt another worm
static int s_turn_shots, s_turn_ticks;   // s_launched when the turn began; ticks since then
static Vec s_recoil;                     // Recoil: speed due in the next tick
static BYTE* s_magnet[8];                // Magnet: shots in flight
static unsigned s_portal;                // PortalShot: bit per worm to move in the next tick
constexpr int kRecallTicks = 150;        // 5 s
static Vec s_past[kRecallTicks]; static int s_past_n;
static float s_tether; static int s_pull; // Tethered: allowed distance, ticks until the next pull
static int s_last_state;                 // ExplosiveSteps
static BYTE* s_swap_hp; static bool s_swapped_hp; // HealthSwap
static bool s_crate_due, s_crate_given;  // FriendlyFire
// Whole rounds
static BYTE* s_small[24];                // bomblets and jump mines: half as big, and no bomblets of their own
static Vec s_cluster[6]; static int s_cluster_n; // Cluster: explosions that drop bomblets in the next tick
static Vec s_zone; static bool s_zoned;  // HealingZone
static int s_real_hp[16]; static unsigned s_scared; // SuddenScare
static int s_chooser;                    // Jinx: the team that decides
static char s_team[4][40];               // team names, display only
static bool s_shooting, s_spawning; static BYTE* s_spawned; // which kind of launch h_launch sees
static float s_scale = 1;                // size of the explosion being worked out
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
    bool moon = s_live & bit(MoonBoots);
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

// The game's search for a free spot tries places with a real body, so lend it a worm's and put that back.
static bool random_spot(Vec& out) {
    BYTE* w = active_worm();
    if (!alive(w)) w = random_worm(nullptr);
    if (!w) return false;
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

// Puts a payload on the map, null if the game has none left of its kind.
static BYTE* spawn(int weapon, int type, Vec where) {
    float spot[3] = {where.x, where.y, 0};
    s_spawned = nullptr;
    s_spawning = true;
    ((void(__stdcall*)(void*, int, int, float*, int))0x937e70)(at<void*>(0xf33c10), weapon, type, spot, 0);
    s_spawning = false;
    return s_spawned;
}
static void remember_small(BYTE* p) { for (auto& s : s_small) if (!s) { s = p; return; } }

static void lay_mines() {
    if (!s_duds) { s_duds = &dud_mines(); s_duds_was = *s_duds; *s_duds = 1; }
    int mines = 0;
    // A mine arms 4 seconds after it appears and goes off at once if a worm is near, so it needs some distance.
    auto near_worm = [](Vec at) {
        for (int i = 0; i < worm_count(); i++) {
            if (!alive(worm(i))) continue;
            float dx = pos(worm(i)).x - at.x, dy = pos(worm(i)).y - at.y;
            if (dx * dx + dy * dy < 60 * 60) return true;
        }
        return false;
    };
    for (int tries = 0; tries < 100 && mines < 25; tries++) {
        Vec spot;
        if (!random_spot(spot) || near_worm(spot)) continue;
        if (!spawn(25, 19, spot)) break; // Mine, kPayload_Mine; the game holds 32 at most
        mines++;
    }
    api->log("[ChaosMode] %d mines", mines);
    memset(s_mine_state, 0xff, sizeof s_mine_state);
    s_watch_mines = 600;
}

// Brings one dead worm back, the way the game does it at 0x7e098b. Only for teams still in the match.
static void raise_dead() {
    unsigned teams = living_teams();
    BYTE* pool[16]; int n = 0;
    for (int i = 0; i < worm_count() && i < 16; i++) {
        BYTE* w = worm(i);
        if (w && at<WORD>(w, 0x2c) != 0xffff && health(w) <= 0 && !(at<BYTE>(w, 0x54) & 1) && (teams >> (team_of(w) & 31) & 1)) pool[n++] = w;
    }
    Vec spot;
    if (!n || !random_spot(spot)) return api->log("[ChaosMode] zombies: %d dead worms, nobody came back", n);
    BYTE* w = pool[Rounds::draw(n, rnd)];
    void* hud = at<void*>(0x19507ac);
    __asm {
        pushad
        mov esi, w
        mov eax, 0x7d6d00 // state Resurrection
        call eax
        popad
    }
    set_health(w, 1);
    __asm {
        pushad
        mov esi, w
        push 1
        push 1
        mov eax, 0x7d6e80 // back in the match, body included
        call eax
        popad
    }
    ((void(__stdcall*)(BYTE*, int, float, float))0x7d6600)(w, 0, spot.x, spot.y);
    ((void(__fastcall*)(BYTE*, void*, int))at<void*>(at<void*>(w, 0), 0x74))(w, nullptr, 0);
    ((void(__stdcall*)(void*))0x884a80)(at<void*>(0x1914ec8));
    __asm {
        pushad
        mov eax, w
        mov edx, 0x7d6840 // can be hit again
        call edx
        mov eax, hud
        mov edx, 0x821990
        call edx
        popad
    }
    api->log("[ChaosMode] zombies: worm %d of team %d is back at %.0f %.0f", index_of(w), team_of(w), spot.x, spot.y);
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
    int r = health(rich) - give, p = health(poor) + give;
    set_health(rich, r);
    set_health(poor, p);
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
            bool gift = s_live & bit(ForcedWeapon) ? id == s_weapon : flags(id) == 1 && !s_ammo[t][id];
            if (gift && get_ammo(t, id) > s_ammo[t][id]) set_ammo(t, id, s_ammo[t][id]);
        }
}

// Unlock delays run down every turn, so the locks are renewed at each turn start.
static void lock_other_weapons() {
    for (int t = 0; t < team_count(); t++)
        for (int id = 1; id < kWeapons; id++)
            if (flags(id) == 1 || id == kLightningStrike) set_delay(t, id, id == s_weapon ? 0 : 9);
}

static void random_weapon() {
    int pool[kWeapons], n = 0;
    for (int id = 1; id < kWeapons; id++)
        if (flags(id) == 1 && usable_here(id)) pool[n++] = id;
    s_weapon = pool[Rounds::draw(n, rnd)];
}

static void force_weapon() {
    random_weapon();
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

static void end_effect(int e) {
    switch (e) {
    case LowGravity: *s_gravity_at = s_gravity; s_gravity_at = nullptr; break;
    case ForcedWeapon: case OpenArsenal: case WeaponRoulette: restore_weapons(); break;
    case BigWorms: set_big(false); break;
    case MoonBoots: case IceRink: scale_moves(false); break;
    case VolatileWorms: strcpy_s(s_death_story, kDeathBlast); break;
    case SuddenScare: // health above 1 was picked up meanwhile
        for (int i = 0; i < worm_count() && i < 16; i++)
            if (s_scared >> i & 1 && alive(worm(i))) set_health(worm(i), s_real_hp[i] + health(worm(i)) - 1);
        s_scared = 0;
        break;
    }
}

static int weakest_team() { // the last one in turn order if two are equal
    int hp[4] = {}, weakest = -1;
    for (int i = 0; i < worm_count(); i++) if (alive(worm(i)) && team_of(worm(i)) < 4) hp[team_of(worm(i))] += health(worm(i));
    for (int t = 0; t < 4; t++) if (hp[t] && (weakest < 0 || hp[t] <= hp[weakest])) weakest = t;
    return weakest;
}

static void begin_effect(int e) {
    static const int kCrates[] = {0, 1, 2}, kBarrel[] = {5}; // health, weapon, utility
    switch (e) {
    case LowGravity: s_gravity_at = &gravity(); s_gravity = *s_gravity_at; *s_gravity_at *= .35f; break;
    case ForcedWeapon: force_weapon(); break;
    case OpenArsenal: case WeaponRoulette: open_arsenal(); break;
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
    case HealingZone: s_zoned = random_spot(s_zone); break;
    case Zombies: raise_dead(); break;
    case SuddenScare:
        for (int i = 0; i < worm_count() && i < 16; i++)
            if (alive(worm(i))) { s_real_hp[i] = health(worm(i)); s_scared |= 1u << i; set_health(worm(i), 1); }
        break;
    }
}
static void for_each(Effects effects, void (*fn)(int)) {
    for (int e = 0; e < kEffects; e++) if (effects & bit(e)) fn(e);
}

// ---- what players press: recall, votes ------------------------------------------------------
// The player on turn sends it as a weapon choice with an unused id (0x48..0xff): the game's own message for a player's
// input, which every PC, also the sender, carries out in the same tick. Votes first reach that PC as Steam lobby data.
constexpr int kRecallCode = 0x48, kPickCode = 0x49; // + choice + 3 * (target team + 1)
static int s_want;                                  // to be sent, 0 = nothing
static struct { int code; unsigned when; } s_sent;  // waits for its time on this PC
static int s_command;                               // carried out in the next tick
static char s_ballot[80];                           // my vote, "" = none

static bool online() { return at<void*>(0x19db2dc) != nullptr; }
static bool controls_turn() { // is the player on turn at this PC?
    BYTE* gamer = at<BYTE*>(0x19db2f8);
    return !online() || (gamer && at<int>(gamer, 0x30));
}
static bool plays_here(int team) {
    if (!online()) return true;
    for (int i = 0; i < 7; i++) {
        BYTE* player = &at<BYTE>(0x19710b0 + i * 0x50);
        BYTE* gamer = at<BYTE*>(player, 0x24);
        if (at<int>(player, 0x14) == team && gamer) return at<int>(gamer, 0x30) != 0;
    }
    return false;
}

static bool __cdecl on_poll(int* id, bool got) {
    if (!s_active || simulating()) return got;
    if (got && *id > 0x47) { s_command = *id; got = false; } // from the player on turn
    if (s_sent.code && now() >= s_sent.when) { s_command = s_sent.code; s_sent.code = 0; }
    if (s_want && !s_sent.code) {
        if (controls_turn()) {
            int code = s_want;
            s_sent = {code, now() + 33}; // the game stamps its own message like this
            __asm {
                pushad
                push 1
                mov esi, code
                mov eax, 0x7b69c0
                call eax
                add esp, 4
                popad
            }
        }
        s_want = 0;
    }
    return got;
}
static void* o_poll;
static __declspec(naked) void h_poll() { // edi = int* id, returns al
    __asm {
        call o_poll
        movzx eax, al
        push eax
        push edi
        call on_poll
        add esp, 8
        ret
    }
}

static void press_recall(void*) { if (is(Recall) && !s_want && controls_turn()) s_want = kRecallCode; }

static int s_my_choice = -1, s_my_target = -1;
static bool choosing() { // may the player here pick something now?
    if (!s_active || !s_rounds.count) return false;
    return s_rounds.effect == Vote ? !online() || !controls_turn() : s_rounds.effect == Jinx && plays_here(s_chooser);
}
static void publish_ballot() {
    if (s_my_choice < 0) return;
    const int* o = s_rounds.options; // round and options tell an old vote from a new one
    snprintf(s_ballot, sizeof s_ballot, "%d %d %d %d %d %d", s_rounds.number, o[0], o[1], o[2], s_my_choice, s_my_target);
    api->publish("chaos_vote", s_ballot);
}
static void press_vote(void* which) {
    int i = (int)(intptr_t)which;
    if (!choosing() || i >= s_rounds.count) return;
    s_my_choice = i;
    publish_ballot();
}
static void press_target(void*) {
    if (!choosing() || s_rounds.effect != Jinx) return;
    unsigned teams = living_teams();
    for (int i = 0; i < 4; i++) if (teams >> (s_my_target = (s_my_target + 1) & 3) & 1) break;
    publish_ballot();
}

// The PC of the player on turn counts the votes and sends the result whenever it changes.
static void count_votes() {
    if (!s_active || !s_rounds.count || s_want || s_sent.code || !controls_turn()) return;
    int votes[3] = {}, target = -1;
    auto count = [&](const char* text) { // from other players
        int v[6];
        if (sscanf_s(text, "%d %d %d %d %d %d", v, v + 1, v + 2, v + 3, v + 4, v + 5) != 6) return;
        const int* o = s_rounds.options;
        if (v[0] != s_rounds.number || v[1] != o[0] || v[2] != o[1] || v[3] != o[2]) return;
        if (v[4] < 0 || v[4] >= s_rounds.count || v[5] < -1 || v[5] > 3) return;
        votes[v[4]]++;
        target = v[5];
    };
    count(s_ballot);
    for (int i = 0; const char* text = api->player_value("chaos_vote", i); i++) count(text);
    int best = s_rounds.choice; // a tie changes nothing
    for (int i = 0; i < 3; i++) if (votes[i] > (best < 0 ? 0 : votes[best])) best = i;
    if (s_rounds.effect != Jinx) target = -1;
    if (best >= 0 && votes[best] && (best != s_rounds.choice || target != s_rounds.choice_target)) s_want = kPickCode + best + 3 * (target + 1);
}

static void read_team_names() {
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
        if (name && *name) strncpy_s(s_team[t], name, _TRUNCATE); else snprintf(s_team[t], sizeof s_team[t], "team %d", t + 1);
    }
}
static const char* team_name(int t) { return t >= 0 && t < 4 ? s_team[t] : "random"; }

static void update_label(bool match) {
    static char text[900];
    int n = snprintf(text, sizeof text, "Chaos Mode");
    auto add = [&n](const char* fmt, auto... args) {
        n += snprintf(text + n, sizeof text - n, fmt, args...);
        if (n > (int)sizeof text - 1) n = sizeof text - 1;
    };
    const int shown = s_rounds.effect;
    if (s_started && shown != None) {
        add("\n%s", shown == Mystery ? "???" : kText[shown].name);
        if (shown == ForcedWeapon) add(": %s", weapon_name(s_weapon));
        if (shown == Recall) add(" [%s]", api->hotkey_name("ChaosMode", "recall"));
        if (s_set.explain) add(" - %s", kText[shown].what);
        if (shown == DoubleTrouble)
            for (int e = 0; e < kEffects; e++) {
                if (!(s_rounds.on & bit(e))) continue;
                add("\n%s", kText[e].name);
                if (e == ForcedWeapon) add(": %s", weapon_name(s_weapon));
                if (e == Recall) add(" [%s]", api->hotkey_name("ChaosMode", "recall"));
                if (s_set.explain) add(" - %s", kText[e].what);
            }
        if (s_rounds.target >= 0) add("\nOnly for %s", team_name(s_rounds.target));
        if (s_rounds.count) {
            static const char* const kKeys[] = {"vote1", "vote2", "vote3"};
            if (shown == Jinx) add("\n%s decides", team_name(s_chooser));
            for (int i = 0; i < s_rounds.count; i++) {
                add("\n");
                if (choosing()) add("[%s] ", api->hotkey_name("ChaosMode", kKeys[i]));
                add("%s%s", kText[s_rounds.options[i]].name, i == s_rounds.choice ? " <" : "");
            }
            if (choosing() && shown == Jinx) add("\n[%s] for: %s", api->hotkey_name("ChaosMode", "vote_target"), team_name(s_my_target));
            if (choosing() && s_my_choice >= 0) add("\nYour vote: %s", kText[s_rounds.options[s_my_choice]].name);
        }
    }
    if (alive(s_bomb)) {
        int left = s_bomb_end - s_rounds.number;
        add("\nThe bomb explodes in %d round%s", left, left == 1 ? "" : "s");
    }
    api->set_label("ChaosMode", text, match ? .68f : .98f); // in a match the timer and the wind are below it
}

// ---- turn start and end -----------------------------------------------------------------------
static float nearest_mate(BYTE* me, Vec* towards) {
    float best = 1e9f;
    for (int i = 0; i < worm_count(); i++) {
        BYTE* w = worm(i);
        if (w == me || !alive(w) || team_of(w) != team_of(me)) continue;
        Vec d = {pos(w).x - pos(me).x, pos(w).y - pos(me).y};
        float far_ = sqrtf(d.x * d.x + d.y * d.y);
        if (far_ < best) { best = far_; if (towards) *towards = {d.x / far_, d.y / far_}; }
    }
    return best;
}

// What the game does for the Worm Select utility, plus the held weapon.
static void take_over_enemy(BYTE* me) {
    BYTE* pool[16]; int n = 0;
    for (int i = 0; i < worm_count() && i < 16; i++) if (alive(worm(i)) && team_of(worm(i)) != team_of(me)) pool[n++] = worm(i);
    if (!n) return;
    BYTE *other = pool[Rounds::draw(n, rnd)], *worms = at<BYTE*>(0x195081c);
    at<int>(turn_stats(), 0x3c) = index_of(other);
    __asm {
        pushad
        mov eax, worms
        mov edx, 0x7d3330
        call edx
        popad
    }
    at<BYTE>(other, 0x1a0) |= 6;
    int id = at<int>(other, 0x1c4);
    ((void(__stdcall*)(void*, int))0x7da080)(other, id > 0 && id < kWeapons && flags(id) ? id : 1);
    api->log("[ChaosMode] body swap: worm %d plays worm %d", index_of(me), index_of(other));
}

static float lava_level() { // the lowest third of the map, counted from the water
    float water = at<float>(turn_stats(), 0x50), top = at<float>(at<BYTE*>(0x1950854), 0x10e4);
    if (water < 0) water = 0;
    return water + (top - water) / 3;
}

// The worm on turn can't act any more. The game now waits until nothing moves, then takes the recorded damage off.
static void turn_end() {
    BYTE *me = active_worm(), *top = highest_worm();
    auto hurt = [](BYTE* w, int damage) { ((void(__fastcall*)(BYTE*, void*, int, int))0x7de3a0)(w, nullptr, damage, 0); };
    if (is(Lava))
        for (int i = 0; i < worm_count(); i++) if (alive(worm(i)) && feet(worm(i)) < lava_level()) hurt(worm(i), 10);
    if (is(HealingZone) && s_zoned && alive(me)) {
        float dx = pos(me).x - s_zone.x, dy = pos(me).y - s_zone.y;
        if (dx * dx + dy * dy < 30 * 30) hurt(me, -30);
    }
    if (is(KingOfHill) && top) hurt(top, -15);
    if (is(LightningStorm) && top) explode(top, kGrenadeBlast); // now, so the game waits for it
    if (is(Meteors)) {
        BYTE* land = at<BYTE*>(0x1950854);
        int n = 0;
        for (int i = 0; i < 4; i++) {
            float x = rnd() * at<float>(land, 0x10e0), side = (rnd() - .5f) * 80; // from above the map, like Armageddon's
            if (BYTE* m = spawn(20, 14, {x, at<float>(land, 0x10e4) + 100 + 40 * i})) { set_speed(m, side, -200); n++; }
        }
        api->log("[ChaosMode] %d meteors", n);
    }
}
typedef void(__stdcall* TurnEnd_t)(void* turn_logic);
static TurnEnd_t o_turn_end;
static void __stdcall h_turn_end(void* turn_logic) {
    o_turn_end(turn_logic);
    if (!s_active || s_turn_over || simulating()) return;
    s_turn_over = true;
    turn_end();
}

// Runs at the start of every turn, after the game has picked the wind and before the team gets control.
static void __cdecl on_turn() {
    if (!s_started) {
        s_started = true;
        const char* v = api->host_value("chaos", nullptr);
        s_set = read_settings(v ? v : my_settings()); // null = not in a lobby
        s_active = s_ready && s_set.on;
        s_rounds = Rounds();
        if (s_active) read_team_names();
        api->log("[ChaosMode] match started, chaos %s, new effect every %s, effects %llx", s_active ? "on" : "off",
                 s_set.every_turn ? "turn" : "round", s_set.effects);
    }
    if (!s_active) return;
    BYTE* ts = turn_stats();
    if (is(Pacifist) && !s_dealt && alive(s_turn_worm)) set_health(s_turn_worm, health(s_turn_worm) + 30);
    if (alive(s_home)) teleport(s_home, s_home_pos.x, s_home_pos.y);
    s_home = s_flying = nullptr; // the game has just picked new wind
    memset(s_rubber, 0, sizeof s_rubber);
    unsigned team = at<unsigned>(ts, 0x38);
    Rounds next = s_rounds;
    bool fresh = next.turn(team, rnd, s_set.effects & ~(alive(s_bomb) ? bit(HotPotato) : 0), s_set.every_turn != 0, living_teams()); // one bomb at a time
#ifdef CHAOS_TEST // test build: a new effect every turn, all of them in order, starting at CHAOS_TEST
    static int test = CHAOS_TEST;
    if (s_rounds.effect != Vote && s_rounds.effect != Jinx) { // their choice comes first
        fresh = true;
        next.target = -1;
        next.start(bit(test++ % kEffects), 0, rnd);
    }
#endif
    if (s_bomb && next.number >= s_bomb_end) { s_explode = s_bomb; s_bomb = nullptr; }
    if (fresh || s_rounds.target >= 0) { // a jinx starts and ends with its victim's turn
        for_each(s_live, end_effect);
        s_rounds = next;
        s_live = next.target < 0 || next.target == (int)team ? next.on : 0;
        s_marked = nullptr;
        s_swapped = 0;
        s_zoned = false;
        for_each(s_live, begin_effect);
    }
    if (fresh) {
        s_ballot[0] = 0;
        s_my_choice = -1;
        s_chooser = weakest_team();
        for (s_my_target = 0; s_my_target < 3; s_my_target++) // suggest an opponent
            if (s_my_target != s_chooser && (living_teams() >> s_my_target & 1)) break;
        api->log("[ChaosMode] round %d: %s %s, effects %llx, target %d", s_rounds.number, s_rounds.effect == None ? "no effect" : kText[s_rounds.effect].name,
                 is(ForcedWeapon) ? weapon_name(s_weapon) : "", s_rounds.on, s_rounds.target);
    }
    s_rounds = next;
    float& wind = at<float>(ts, 0x48);
    BYTE* me = active_worm();
    if (is(BodySwap) && alive(me)) { take_over_enemy(me); me = active_worm(); }
    if (is(Tornado)) wind = s_wind;
    if (is(Boomerang)) wind = wind < 0 ? -1.f : 1.f; // weak wind would hide the effect
    if (is(RisingTide)) raise_water(12);
    if (is(RobinHood)) robin_hood();
    if (is(SwapMeet) && alive(me)) {
        // Everyone changes places once before a worm, and with it a place, comes up again.
        BYTE* other = random_worm(me, s_swapped);
        if (!other) { s_swapped = 0; other = random_worm(me); }
        if (other) {
            int mine = index_of(me), theirs = index_of(other);
            if (mine >= 0) s_swapped |= 1u << mine | 1u << theirs;
            api->log("[ChaosMode] swap: worm %d at %.0f %.0f with worm %d at %.0f %.0f", mine, pos(me).x, pos(me).y, theirs, pos(other).x, pos(other).y);
            Vec a = {pos(me).x, feet(me)}, b = {pos(other).x, feet(other)};
            teleport(me, b.x, b.y);
            teleport(other, a.x, a.y);
        }
    }
    if (is(Homesick) && alive(me)) { s_home = me; s_home_pos = {pos(me).x, feet(me)}; }
    if (is(WeaponRoulette)) random_weapon();
    if (is(ForcedWeapon) || is(WeaponRoulette)) {
        lock_other_weapons();
        unsigned i = at<unsigned>(ts, 0x3c);
        if (i < (unsigned)worm_count()) ((void(__stdcall*)(void*, int))0x7da080)(worm(i), s_weapon); // Worm::SetEquip
    }
    s_walk_channel = ((int(__cdecl*)(const char*))0x9e7250)("WalkLeftRight"); // the game fills this table after the mods load
    s_glued = is(GluedBoots);
    s_solid = is(SolidGround);
    s_blast_distance = is(SuperExplosions) ? 1 / kBlast : 1;
    s_turn_worm = me;
    s_turn_over = s_dealt = s_swapped_hp = s_crate_due = s_crate_given = false;
    s_turn_shots = s_launched;
    s_turn_ticks = s_past_n = s_pull = s_last_state = 0;
    s_recoil = {};
    s_portal = 0;
    s_swap_hp = nullptr;
    memset(s_magnet, 0, sizeof s_magnet);
    s_tether = alive(me) ? nearest_mate(me, nullptr) + 20 : 0; // a worm that starts far away may stay there
    if (s_tether < 120) s_tether = 120;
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
        *out *= s_scale;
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
    const unsigned from = (unsigned)(uintptr_t)_ReturnAddress();
    const bool hit = damage > 0 && (from == 0x7e0420 || from == 0x7e043a || from == 0x7e05b7 || from == 0x7e0804); // blast, fire, bullet; not a fall
    BYTE* on_turn_ = active_worm();
    if (is(PortalShot) && hit && index_of(w) >= 0) { s_portal |= 1u << index_of(w); return; }
    const bool weather = s_turn_over && (is(LightningStorm) || is(Meteors));
    if (s_active && hit && !weather && on_turn_ && w != on_turn_) {
        s_dealt = true;
        if (team_of(w) == team_of(on_turn_)) s_crate_due = true;
        else if (!s_swapped_hp) { s_swapped_hp = true; s_swap_hp = w; }
    }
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
    const int i = is(SuddenScare) ? index_of(w) : -1;
    if (i >= 0 && s_scared >> i & 1 && hp > 0) { // it only dies once the real health is gone
        s_real_hp[i] -= at<int>(w, 0x40) + at<int>(w, 0x44);
        if (s_real_hp[i] > 0) at<int>(w, 0x40) = at<int>(w, 0x44) = 0;
    }
    if (is(Invincible) && hp > 0 && at<int>(w, 0x40) + at<int>(w, 0x44) >= hp) {
        at<int>(w, 0x40) = hp - 1;
        at<int>(w, 0x44) = 0;
    }
#ifdef CHAOS_TEST
    if (at<int>(w, 0x40) || at<int>(w, 0x44)) api->log("[Chaos] apply: hp %d, pending %d + %d", hp, at<int>(w, 0x40), at<int>(w, 0x44));
#endif
    o_apply_damage(w);
}

// ExplosionMan::Explode, every explosion in the game.
typedef void(__stdcall* Explode_t)(void* man, Vec* where, int story, const char* effect, int, int);
static Explode_t o_explode;
static void __stdcall h_explode(void* man, Vec* where, int story, const char* effect, int a, int b) {
    if (!s_active || simulating()) return o_explode(man, where, story, effect, a, b);
    bool small_ = false;
    for (auto& p : s_small) { // the payload still sits where it blows up
        if (!p || at<WORD>(p, 0x2c) == 0xffff) continue;
        float dx = pos(p).x - where->x, dy = pos(p).y - where->y;
        if (dx * dx + dy * dy < 4) { small_ = true; p = nullptr; break; }
    }
    const float distance = s_blast_distance;
    if (small_) { s_scale = .5f; s_blast_distance *= 2; }
    if (is(Cluster) && !small_ && s_cluster_n < 6) s_cluster[s_cluster_n++] = *where;
    o_explode(man, where, story, effect, a, b);
    s_scale = 1;
    s_blast_distance = distance;
}

// ---- effects on shots -----------------------------------------------------------------------
// Every gadget launches its payload here. Drop +0x30 = speed.
typedef void(__stdcall* Shoot_t)(void* payloads, BYTE* drop);
static Shoot_t o_shoot;
static void __stdcall h_shoot(void* payloads, BYTE* drop) {
    // 0x93d38c = the fragments of a cluster weapon: they are not shots
    if (!s_active || simulating() || s_spawning || (unsigned)(uintptr_t)_ReturnAddress() == 0x93d38c) return o_shoot(payloads, drop);
    Vec& v = at<Vec>(drop, 0x30);
    const Vec aimed = v;
    if (is(Butterfingers) && rnd() < .2f) { v.x *= .06f; v.y *= .06f; }
    if (is(Boomerang) && !s_flying) at<float>(turn_stats(), 0x48) *= -1;
    int before = s_launched;
    float force = sqrtf(aimed.x * aimed.x + aimed.y * aimed.y);
    if (is(Recoil) && force > 10) s_recoil = {-aimed.x / force * 110, -aimed.y / force * 110};
    s_shooting = true;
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
    s_shooting = false;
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
    if (type == 21) count = 20; // air strike missiles: the bomblets of Cluster
    o_make_pool(payloads, type, count == 1 && (recycle & 1) ? 3 : count, recycle, name);
}

// Payload::Launch. Flags +0x5c: 1 in play, 8 explodes on impact, 0x10 sticks.
typedef void(__fastcall* Launch_t)(BYTE* p, void* edx, BYTE* drop);
static Launch_t o_launch, o_launch_grenade;
static void __fastcall h_launch(BYTE* p, void* edx, BYTE* drop) {
    o_launch(p, edx, drop);
    if (!simulating()) s_launched++;
    if (s_spawning) { s_spawned = p; return; }
    if (!s_active || simulating()) return;
    if (is(Magnet) && s_shooting) for (auto& m : s_magnet) if (!m) { m = p; break; }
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
    if (is(Sticky) && !s_spawning) at<BYTE>(p, 0x5c) |= 0x10;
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

static bool in_play(BYTE* p) { return at<BYTE>(p, 0x5c) & 1; }

// Turns the shot a little towards the nearest worm of another team, at the same speed. Only sqrtf: it gives the same result on every CPU.
static void attract(BYTE* p) {
    Vec v = speed(p), to = {};
    float fast = sqrtf(v.x * v.x + v.y * v.y), best = 250;
    if (fast < 20) return;
    BYTE* me = s_turn_worm;
    for (int i = 0; i < worm_count(); i++) {
        BYTE* w = worm(i);
        if (!alive(w) || !me || team_of(w) == team_of(me)) continue;
        Vec d = {pos(w).x - pos(p).x, pos(w).y - pos(p).y};
        float far_ = sqrtf(d.x * d.x + d.y * d.y);
        if (far_ > 1 && far_ < best) { best = far_; to = {d.x / far_, d.y / far_}; }
    }
    if (best >= 250) return;
    v = {v.x + to.x * fast * .08f, v.y + to.y * fast * .08f};
    float len = sqrtf(v.x * v.x + v.y * v.y);
    if (len > 1) set_speed(p, v.x * fast / len, v.y * fast / len);
}

static void run_command(int code) {
    BYTE* me = active_worm();
    if (code == kRecallCode) {
        if (!is(Recall) || s_turn_over || !alive(me) || !moves_itself(me) || s_past_n < kRecallTicks) return;
        Vec back = s_past[s_past_n % kRecallTicks]; // the oldest one
        teleport(me, back.x, back.y);
        s_past_n = 0; // the next jump back needs 5 new seconds
        return;
    }
    int choice = (code - kPickCode) % 3, target = (code - kPickCode) / 3 - 1;
    if (code < kPickCode || target > 3 || choice >= s_rounds.count) return;
    s_rounds.choice = choice;
    s_rounds.choice_target = target;
}

// The new effects' part of a tick.
static void turn_tick() {
    BYTE* me = active_worm();
    if (int code = s_command) { s_command = 0; run_command(code); }
    s_turn_ticks++;
    // What explosions and hits left to do
    for (int i = 0; i < s_cluster_n; i++)
        for (int k = -1; k <= 1; k++)
            if (BYTE* p = spawn(30, 21, {s_cluster[i].x + 3 * k, s_cluster[i].y + 6})) { remember_small(p); set_speed(p, 40 * k + (rnd() - .5f) * 30, 80 + rnd() * 30); }
    s_cluster_n = 0;
    for (auto& p : s_small) if (p && !in_play(p)) p = nullptr;
    for (int i = 0; i < worm_count() && i < 16; i++) {
        Vec spot;
        if (!(s_portal >> i & 1) || !alive(worm(i)) || !random_spot(spot)) continue;
        teleport(worm(i), spot.x, spot.y);
    }
    s_portal = 0;
    if (is(HealthSwap) && alive(s_swap_hp) && alive(me)) {
        int mine = health(me), theirs = health(s_swap_hp);
        set_health(me, theirs);
        set_health(s_swap_hp, mine);
    }
    s_swap_hp = nullptr;
    if (is(FriendlyFire) && s_crate_due && !s_crate_given) {
        s_crate_given = true;
        int type = Rounds::draw(3, rnd);
        drop(&type, 1, 1);
    }
    for (auto& m : s_magnet) if (m) { if (in_play(m)) attract(m); else m = nullptr; }
    // The worm on turn
    if (!alive(me) || me != s_turn_worm) return;
    const int state = at<int>(me, 0x1a8);
    if (s_recoil.x || s_recoil.y) {
        if (on_foot(me)) bounce(me, s_recoil);
        s_recoil = {};
    }
    if (s_turn_over) return;
    if (is(WeaponRoulette) && s_turn_ticks % 90 == 0 && on_foot(me) && s_launched == s_turn_shots
        && !at<BYTE>(turn_stats(), 0x5b) && !at<BYTE>(turn_stats(), 0x58)) { // not fired, not busy with a weapon
        random_weapon();
        lock_other_weapons();
        at<int>(me, 0x18c) = s_weapon; // the same request as a click in the weapon panel
        at<BYTE>(me, 0x188) = 1;
    }
    if (is(Recall) && moves_itself(me)) s_past[s_past_n++ % kRecallTicks] = {pos(me).x, feet(me)};
    if (is(ExplosiveSteps) && state == 8 && s_last_state != 8)
        if (BYTE* m = spawn(25, 19, {pos(me).x, feet(me) + 2})) {
            at<int>(m, 0x100) = 2; // fuse burning
            at<unsigned>(m, 0x104) = now() + 3000;
            at<BYTE>(m, 0x114) &= ~1; // no dud
            remember_small(m);
        }
    s_last_state = state;
    if (s_pull) s_pull--;
    Vec home;
    if (is(Tethered) && !s_pull && (moves_itself(me) || state == 0x1000)) {
        float far_ = nearest_mate(me, &home);
        if (far_ > s_tether && far_ < 1e8f) {
            s_pull = 10;
            if (on_foot(me)) bounce(me, {home.x * 90, home.y * 90 + 50}); else set_speed(me, home.x * 90, home.y * 90 + 20);
        }
    }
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
    turn_tick();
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
// Into the space of set_marker: 1024 x 576 with the centre at 0,0. The game's HUD space starts in the bottom left corner instead.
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
    BYTE* gui = at<BYTE*>(0x194e8a4);
    return {(hud[0] / at<float>(gui, 0x1fc) - .5f) * 1024, (hud[1] / at<float>(gui, 0x200) - .5f) * 576};
}

static void mark_at(const char* key, float x, float y, const char* text) {
    Vec c = to_screen(x, y);
    api->set_marker(key, c.x, c.y, text);
}
static void mark(const char* key, BYTE* w, const char* text) {
    if (w) mark_at(key, pos(w).x, pos(w).y + half_box(w).y * 5, text); else api->set_marker(key, 0, 0, "");
}

static void draw_extras(bool match) {
    static bool drawn;
    BYTE* me = match && is(FogOfWar) ? active_worm() : nullptr;
    const bool open = match && s_rounds.effect != Mystery;
    BYTE* target = open && is(Bounty) && alive(s_marked) ? s_marked : nullptr;
    BYTE* top = open && (is(KingOfHill) || is(LightningStorm)) ? highest_worm() : nullptr;
    BYTE* lava = open && is(Lava) ? active_worm() : nullptr;
    const bool zone = open && is(HealingZone) && s_zoned;
    if (!alive(lava)) lava = nullptr;
    BYTE* bomb = match && alive(s_bomb) ? s_bomb : nullptr;
    if (!alive(me)) me = nullptr;
    const bool any = me || target || bomb || top || lava || zone;
    if (!any && !drawn) return;
    drawn = any;
    mark("ChaosMode.top", top, is(KingOfHill) ? is(LightningStorm) ? "KING, LIGHTNING" : "KING" : "LIGHTNING");
    if (zone) mark_at("ChaosMode.zone", s_zone.x, s_zone.y + 20, "HEALING ZONE"); else mark("ChaosMode.zone", nullptr, "");
    if (lava) mark_at("ChaosMode.lava", pos(lava).x, lava_level(), "------ LAVA BELOW THIS LINE ------"); else mark("ChaosMode.lava", nullptr, "");
    mark("ChaosMode.bounty", target, "BOUNTY");
    mark("ChaosMode.bomb", bomb, "BOMB");
    if (me) {
        Vec c = to_screen(pos(me).x, pos(me).y);
        float r = to_screen(pos(me).x, pos(me).y + 60).y - c.y, x = 520 + r, y = 300 + r;
        // Seen from far away the circle waits just outside the screen: the loader's black area around it isn't endless.
        c = {c.x > x ? x : c.x < -x ? -x : c.x, c.y > y ? y : c.y < -y ? -y : c.y};
        api->set_spotlight("ChaosMode", c.x, c.y, r > 1 ? r : 1);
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
    s_home = s_flying = s_marked = s_bomb = s_explode = s_turn_worm = s_swap_hp = nullptr;
    memset(s_small, 0, sizeof s_small);
    memset(s_magnet, 0, sizeof s_magnet);
    s_live = 0;
    s_scared = s_portal = 0;
    s_cluster_n = s_want = s_command = s_sent.code = 0;
    s_zoned = false;
    s_ballot[0] = 0;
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
    static int frame;
    if (match && ++frame % 15 == 0) count_votes();
    if (!match) {
        match_over();
        s_set = read_settings(api->host_value("chaos", my_settings()));
    }
    if (match && s_started ? s_active : s_set.on != 0) update_label(match); else api->set_label("ChaosMode", "", 1);
}

extern "C" __declspec(dllexport) const WL_ModInfo* WL_GetModInfo() { return &kInfo; }

extern "C" __declspec(dllexport) void WL_ModInit(const WL_Api* a) {
    api = a;
    if (api->version < 4) { api->log("[ChaosMode] needs WormsLoader 1.4.0"); return; }
    static const char* const kChange[] = {"Every round", "Every turn"};
    s_on = api->setting_bool("enabled", "Chaos Mode\nonline, the host's settings count for all", false);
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
    api->hotkey("recall", "Recall: jump back 5 seconds", 'R', press_recall, nullptr);
    api->hotkey("vote1", "Vote / Jinx: first effect", '7', press_vote, (void*)0);
    api->hotkey("vote2", "Vote / Jinx: second effect", '8', press_vote, (void*)1);
    api->hotkey("vote3", "Vote / Jinx: third effect", '9', press_vote, (void*)2);
    api->hotkey("vote_target", "Jinx: next player", '0', press_target, nullptr);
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
        {0x7b6220, (void*)h_poll, &o_poll},
        {0x8875f0, (void*)h_turn_end, (void**)&o_turn_end},
        {0x8c27d0, (void*)h_explode, (void**)&o_explode},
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
