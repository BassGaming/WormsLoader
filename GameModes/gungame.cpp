// Gun Game: every team has one weapon at a time. Hurt an enemy to get the next one, first through the list wins.
#include "game.h"
#include "hud.h"
#include "options.h"
#include "rules.h"

enum { StepOn, Length, Same, AtEnd, StepBack, Tools, Loot }; // order of the settings in init()
enum { OnHit, OnKill, OnTurn };
enum { Win, Stay, StartOver };
static Options s_set;

constexpr int kLongest = 20;
static int s_list[4][kLongest], s_step[4];
static int s_team, s_enemies;  // on turn, and how many enemy worms were alive when the turn began
static bool s_hit, s_own, s_scored;
static int s_winner;

static void init() {
    static const char* const kOn[] = {"Hurting an enemy", "Killing an enemy", "Every turn"};
    static const char* const kList[] = {"The same for everyone", "Every player gets their own"};
    static const char* const kEnd[] = {"You win the match", "You keep the last weapon", "You start over with a new list"};
    api->setting_group("Climbing the list");
    s_set.pick("gun_step", "Next weapon after\npoisoning an enemy counts as hurting", OnHit, kOn);
    s_set.number("gun_length", "Weapons in the list\nthe first is always the Bazooka", 10, 3, kLongest);
    s_set.pick("gun_list", "List of weapons\nrandom in every match, from weak to strong", 0, kList);
    s_set.pick("gun_end", "After the last weapon", Win, kEnd);
    s_set.flag("gun_back", "Step back\nhurt only your own team and you lose one step", true);
    api->setting_group("Other items");
    s_set.flag("gun_tools", "Tools\nNinja Rope, Jet Pack and other utilities stay", true);
    s_set.flag("gun_loot", "Weapons from crates\noff: they are gone at your next turn", false);
}
static const char* settings() { static char text[80]; s_set.write(text, sizeof text); return text; }

static void new_list(int team) {
    make_ladder(s_list[team], s_set[Length], [](int id) { return flags(id) == 1 && at<void*>(0x19b7290 + 4 * id) && usable_here(id); }, rnd);
}

static bool start(const char* text) {
    if (!s_set.read(text)) return false;
    memset(s_step, 0, sizeof s_step);
    s_winner = s_team = -1;
    read_team_names();
    for (int t = 0; t < team_count(); t++) {
        if (t && s_set[Same] == 0) memcpy(s_list[t], s_list[0], sizeof *s_list); else new_list(t);
        for (int id = 1; id < kWeapons; id++)
            if (flags(id) == 1 || id == kLightningStrike || (flags(id) && !s_set[Tools] && id != 37 && id != 38)) set_ammo(t, id, 0); // Skip Go and Surrender stay
    }
    for (int i = 0; i < s_set[Length]; i++) api->log("[GunGame] %d: %s", i + 1, weapon_name(s_list[0][i]));
    return true;
}

static int living_enemies(int team) {
    int n = 0;
    const unsigned allies = allies_of(team);
    for (int i = 0; i < worm_count(); i++) if (alive(worm(i)) && !(allies >> team_of(worm(i)) & 1)) n++;
    return n;
}

// Once the damage of a turn is taken off: one step forward or back.
static void score() {
    if (s_scored || s_team < 0) return;
    const bool kill = living_enemies(s_team) < s_enemies; // also drowned ones
    const int on = s_set[StepOn];
    int& step = s_step[s_team];
    if (kill || (s_hit && on == OnHit) || on == OnTurn) {
        s_scored = true;
        if (++step < s_set[Length]) return;
        if (s_set[AtEnd] == Win) { s_winner = s_team; api->log("[GunGame] team %d is through the list", s_team); }
        if (s_set[AtEnd] == StartOver) { new_list(s_team); step = 0; } else step--;
    } else if (s_own && !s_hit && s_set[StepBack] && step) {
        s_scored = true;
        step--;
    }
}

static void turn() {
    score(); // a turn nobody could die in
    s_team = at<int>(turn_stats(), 0x38);
    if (s_team < 0 || s_team >= 4) { s_team = -1; return; }
    s_hit = s_own = s_scored = false;
    s_enemies = living_enemies(s_team);
    const int mine = s_list[s_team][s_step[s_team]];
    for (int id = 1; id < kWeapons; id++) {
        if (flags(id) != 1) continue;
        bool listed = false;
        for (int i = 0; i < s_set[Length]; i++) listed |= s_list[s_team][i] == id;
        if (id == mine) set_ammo(s_team, id, 0xff); // without end: a gun with several shots needs them
        else if (!s_set[Loot] || (listed && get_ammo(s_team, id) == 0xff)) set_ammo(s_team, id, 0);
        if (id == mine || s_set[Loot]) set_delay(s_team, id, 0);
    }
    if (BYTE* me = active_worm()) equip(me, mine);
}

static void hurt(BYTE* w) {
    if (s_team < 0) return;
    bool& seen = allies_of(s_team) >> team_of(w) & 1 ? s_own : s_hit;
    if (!seen) api->log("[GunGame] team %d, %s: hit %s", s_team, weapon_name(s_list[s_team][s_step[s_team]]), &seen == &s_hit ? "an enemy" : "its own side");
    seen = true;
}

static void deaths() {
    score();
    if (s_winner < 0) return;
    const unsigned winners = allies_of(s_winner);
    for (int i = 0; i < worm_count(); i++) if (alive(worm(i)) && !(winners >> team_of(worm(i)) & 1)) set_health(worm(i), 0);
}

static void over() { s_team = s_winner = -1; }

static void frame(bool match, const char* chosen) {
    if (chosen || !match || s_team < 0) return api->set_label("GameModes", "Gun Game\nHurt an enemy to get the next weapon", .98f);
    Hud hud;
    const unsigned living = living_teams();
    for (int t = 0; t < team_count(); t++)
        if (living >> t & 1) {
            char step[16];
            snprintf(step, sizeof step, "%d/%d", s_step[t] + 1, s_set[Length]);
            hud.row(team_name(t), team_rgb(t), t == s_team);
            hud.chip(kHudGold, t == s_team, step, "%s", weapon_name(s_list[t][s_step[t]]));
            if (t == s_team && s_step[t] + 1 < s_set[Length]) hud.chip(kHudPlain, false, "", "next: %s", weapon_name(s_list[t][s_step[t] + 1]));
        }
    hud.show();
}

const Mode gun_mode = {
    "gun", "Gun Game",
    "Everyone starts with the Bazooka. Hurt an enemy and your next turn brings the next, stronger weapon. "
    "The order is different in every match. The first through the whole list wins.",
    init, settings, start, turn, over, frame, nullptr, deaths, nullptr, hurt,
};
