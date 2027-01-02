// Protect the King: one worm of every team wears the crown. When it dies, its whole team dies.
#include <cstdio>
#include "art.h"
#include "game.h"
#include "hud.h"
#include "options.h"

static BYTE* s_king[4];
static struct { Vec at; double died; } s_crown[4]; // display only: where it was last, when it fell (0 = still worn)

enum { Who, Extra, Death }; // order of the settings in init()
static Options s_set;
static bool s_fallen[4]; // the king's death has been dealt with

static void init() {
    static const char* const kWho[] = {"A random worm", "The worm with the most health", "The worm with the least health"};
    static const char* const kDeath[] = {"The whole team dies", "The team is left with 1 health each"};
    s_set.pick("king_who", "Who wears the crown", 0, kWho);
    s_set.number("king_extra", "Extra health for the king", 0, 0, 200);
    s_set.pick("king_death", "When the king dies", 0, kDeath);
}
static const char* settings() { static char text[40]; s_set.write(text, sizeof text); return text; }

static bool start(const char* text) {
    if (!s_set.read(text)) return false;
    memset(s_fallen, 0, sizeof s_fallen);
    memset(s_king, 0, sizeof s_king);
    memset(s_crown, 0, sizeof s_crown);
    read_team_names();
    for (int t = 0; t < team_count(); t++) {
        BYTE* team[16]; int n = 0;
        for (int i = 0; i < worm_count() && n < 16; i++) if (alive(worm(i)) && team_of(worm(i)) == t) team[n++] = worm(i);
        if (!n) continue;
        const int k = (int)(rnd() * n);
        BYTE* king = team[k < n ? k : n - 1];
        for (int i = 0; i < n && s_set[Who]; i++) if (s_set[Who] == 1 ? health(team[i]) > health(king) : health(team[i]) < health(king)) king = team[i];
        s_king[t] = king;
        if (s_set[Extra]) set_health(king, health(king) + s_set[Extra]);
        api->log("[King] team %d: worm %d", t, index_of(s_king[t]));
    }
    return true;
}
static void on_turn() {}
static void over() { memset(s_king, 0, sizeof s_king); } // the worms are being deleted

// Also right for a king who drowned in the middle of a turn: the game looks for dying worms at the end of every turn.
static void deaths() {
    bool fell[4] = {};
    for (int t = 0; t < 4; t++) if (s_king[t] && !alive(s_king[t]) && !s_fallen[t]) fell[t] = true;
    for (int i = 0; i < worm_count(); i++) {
        BYTE* w = worm(i);
        const int t = w ? team_of(w) : -1;
        if (t < 0 || t >= 4 || !fell[t] || !alive(w)) continue;
        api->log("[King] team %d lost its king: worm %d", t, i);
        set_health(w, s_set[Death]); // 0 or 1
    }
    for (int t = 0; t < 4; t++) s_fallen[t] |= fell[t];
}

static void frame(bool match, const char* chosen) {
    if (chosen || !match) return api->set_label("GameModes", "Protect the King\nWhen a king dies, the whole team dies", .98f);
    Hud hud;
    hud.row("Kings", kHudGold);
    for (int t = 0; t < 4; t++) if (s_king[t]) hud.chip(team_rgb(t), alive(s_king[t]), alive(s_king[t]) ? health(s_king[t]) : 0, team_name(t));
    hud.show();
}

static void draw(Art& art) {
    for (int t = 0; t < 4; t++) {
        BYTE* w = s_king[t];
        if (!w) continue;
        auto& c = s_crown[t];
        const unsigned colour = team_colour(t);
        if (alive(w)) {
            c.at = pos(w); c.died = 0;
            art.crown(c.at.x, c.at.y + 9 + .8f * sinf((float)fmod(api->time(), 3600) * 2.2f + t), .088f, colour); // above the name tag
            continue;
        }
        if (!c.died) c.died = api->time();
        const float s = (float)(api->time() - c.died); // it hops off, tumbles and fades
        if (s < 1.6f) art.crown(c.at.x + 14 * s, c.at.y + 9 + 45 * s - 70 * s * s, .088f, colour, -4 * s, fminf(1, (1.6f - s) * 2));
    }
}

const Mode king_mode = {
    "king", "Protect the King",
    "One worm of every team wears a crown. When the king dies, the whole team dies with it. Hide yours, hunt theirs.",
    init, settings, start, on_turn, over, frame, nullptr, deaths, draw,
};
