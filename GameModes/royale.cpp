// Battle Royale: a small kit without end to its basic weapons, crates for the rest, and a storm that closes in.
// The rules of the storm are in rules.h, its picture in art.h.
#include <cstdio>
#include "art.h"
#include "game.h"
#include "hud.h"
#include "options.h"
#include "rules.h"

static RoundCount s_rounds;
static Storm s_storm;
static Circle s_from;      // display only: the circle before the storm moved
static bool s_from_calm;   // it stood along the edges of the map
static Circle s_edge;      // where it stands in the quiet rounds: this far around a rectangle
static Vec s_edge_box;     // and half the size of that
static double s_moved;     // and when it did
static WORD* s_endless;    // the match settings "unlimited rope swings" and "unlimited teleport gun shots", one byte each
static WORD s_endless_was;
constexpr double kMove = 4; // seconds the storm takes to close in on screen; the rules use the new circle at once

enum { Safe, Every, Steps, First, More, Most, Start, Tools, CratesStart = Tools + 4, Crates, Utilities, Medkits }; // order of the settings in init()
static const struct { int weapon, count; const char *id, *label; } kTools[] = {
    {33, 4, "royale_rope", "Ninja Ropes\nas many swings as you like with each"}, {63, 1, "royale_gun", "Teleport Guns\nas many shots as you like with each"},
    {35, 1, "royale_jet", "Jet Packs"}, {44, 1, "royale_select", "Worm Selects"},
};
constexpr int kToolCount = sizeof kTools / sizeof *kTools;
static_assert(CratesStart == Tools + kToolCount, "one setting per tool");
static Options s_set;

static void init() {
    static const char* const kStart[] = {"Unlimited Bazookas and Grenades", "Only the Prod", "The match's own weapons and tools"};
    static const char* const kCount[] = {"None", "1", "2", "3", "4", "5", "Unlimited"};
    api->setting_group("The storm");
    s_set.number("royale_safe", "Rounds without storm\na round is over once every team had a turn", 3, 1, 10);
    s_set.number("royale_every", "Rounds until it closes in again", 2, 1, 5);
    s_set.number("royale_steps", "Steps to the smallest circle", 6, 3, 12);
    s_set.number("royale_first", "Damage of the first storm", 5, 1, 50);
    s_set.number("royale_more", "More damage with every step", 5, 0, 25);
    s_set.number("royale_most", "Most damage per turn", 30, 5, 100);
    api->setting_group("What every team starts with");
    s_set.pick("royale_start", "Weapons", 0, kStart);
    for (auto& t : kTools) s_set.pick(t.id, t.label, t.count, kCount);
    api->setting_group("Crates");
    s_set.number("royale_crates_start", "Crates per player at the start", 3, 0, 6);
    s_set.number("royale_crates", "Crates per living player every round", 1, 0, 4);
    s_set.flag("royale_utilities", "Utility crates\nropes, jet packs and other tools", true);
    s_set.flag("royale_medkits", "Health crates", true);
}
static const char* settings() { static char text[80]; s_set.write(text, sizeof text); return text; }

static int kit(int id) { // what a team starts with
    for (int i = 0; i < kToolCount; i++) if (id == kTools[i].weapon) return s_set[Tools + i] == 6 ? 0xff : s_set[Tools + i];
    return id == 31 || (id == 1 || id == 3) && !s_set[Start] ? 0xff : 0; // Prod, Bazooka, Grenade
}

static bool start(const char* text) {
    if (!s_set.read(text)) return false;
    s_rounds = {}; s_storm = {};
    if (s_set[Start] != 2) {
        s_endless = &at<WORD>(0x195cf3a + 0x12cc * at<int>(0x1970648));
        s_endless_was = *s_endless;
        *s_endless = 0x0101;
    }
    for (int t = 0; t < team_count() && s_set[Start] != 2; t++)
        for (int id = 1; id < kWeapons; id++) {
            if (!flags(id) || id == 37 || id == 38) continue; // Skip Go and Surrender stay
            set_ammo(t, id, kit(id));
            set_delay(t, id, 0); // what you find you can use
        }
    return true;
}

static StormSpeed storm_speed() { return {s_set[Safe], s_set[Every], s_set[Steps], s_set[First], s_set[More], s_set[Most]}; }

static void on_turn() {
    const unsigned living = living_teams(), team = at<unsigned>(turn_stats(), 0x38);
    if (s_set[Start] != 2 && team < 4) // a crate with a weapon that has no end may have turned it into a number
        for (int id = 1; id < kWeapons; id++) if (kit(id) == 0xff && get_ammo(team, id) != 0xff) set_ammo(team, id, 0xff);
    if (!s_rounds.turn(team, living)) return;
    BYTE* land = at<BYTE*>(0x1950854);
    int teams = 0;
    for (unsigned t = living; t; t &= t - 1) teams++;
    const Storm was = s_storm;
    s_storm.round(s_rounds.number, at<float>(land, 0x10e0), at<float>(land, 0x10e4), [](float& x, float& y) { Vec v; bool ok = random_spot(v); x = v.x; y = v.y; return ok; },
                  storm_speed());
    if (was.now.r != s_storm.now.r || was.next.r != s_storm.next.r) { // a step: the circles only ever shrink
        // Hurts nobody there, so it only has to look right. The bottom stays open: no clouds under water.
        const float w = at<float>(land, 0x10e0), h = at<float>(land, 0x10e4), gap = 15, under = 200, r = 60;
        s_edge = {w / 2, (h + gap - under) / 2, r};
        s_edge_box = {w / 2 + gap - r, (h + gap + under) / 2 - r};
        s_from_calm = !was.damage;
        s_from = s_from_calm ? s_edge : was.now;
        s_moved = api->time();
    }
    const int loot[] = {1, 1, s_set[Utilities] ? 2 : 1, 1, s_set[Medkits] ? 0 : 1}; // weapon, weapon, utility, weapon, health
    const int each = s_set[s_rounds.number == 1 ? CratesStart : Crates];
    if (each) drop(loot, 5, (s_rounds.number == 1 ? 2 : 1) + each * teams);
    const Circle &a = s_storm.now, &b = s_storm.next;
    api->log("[Royale] round %d: safe %.0f %.0f r %.0f, next %.0f %.0f r %.0f, damage %d", s_rounds.number, a.x, a.y, a.r, b.x, b.y, b.r, s_storm.damage);
}

static void turn_end() {
    for (int i = 0; i < worm_count(); i++) {
        BYTE* w = worm(i);
        if (s_storm.damage && alive(w) && !inside(s_storm.now, pos(w).x, pos(w).y))
            take_health(w, s_storm.damage);
    }
}

static void over() {
    if (s_endless) *s_endless = s_endless_was;
    s_endless = nullptr;
}

static void frame(bool match, const char* chosen) {
    if (chosen || !match) return api->set_label("GameModes", "Battle Royale\nLoot crates and stay out of the storm", .98f);
    const int wait = Storm::wait(s_rounds.number, storm_speed());
    Hud hud;
    hud.row("Storm", kHudStorm);
    if (!s_storm.damage || s_storm.next.r < s_storm.now.r) hud.chip(kHudStorm, wait == 1, "", wait == 1 ? "closes in next round" : "closes in after %d rounds", wait - 1);
    if (s_storm.damage) hud.chip(kHudBad, true, "", "-%d health per turn outside", s_storm.damage);
    hud.show();
}

static void draw(Art& art) {
    if (!s_rounds.number) return;
    float t = (float)fmin((api->time() - s_moved) / kMove, 1.);
    const Circle &a = s_from, &b = s_storm.damage ? s_storm.now : s_edge;
    const float k = t * t * (3 - 2 * t);
    const Circle now = {a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.r + (b.r - a.r) * k};
    const float box = (s_from_calm ? 1 - k : 0) + (s_storm.damage ? 0 : k);
    art.storm(now, s_storm.next, s_storm.next.r < s_storm.now.r ? t : 0, s_edge_box.x * box, s_edge_box.y * box); // the last circle stays where it is
}

const Mode royale_mode = {
    "royale", "Battle Royale",
    "You start with Bazookas and Grenades without end, some ropes and a few tools. Find crates for more. After a few quiet rounds the "
    "storm closes in on the golden circle, step by step, and worms caught in it lose health at the end of every turn.",
    init, settings, start, on_turn, over, frame, turn_end, nullptr, draw,
};
