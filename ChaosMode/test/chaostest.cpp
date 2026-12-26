// Checks the round rules in effects.h: when the effect changes, no repeats, every effect comes up.
#include "../effects.h"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { printf("chaostest FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    srand(1);
    auto rnd = [] { return rand() / (RAND_MAX + 1.f); };
    Rounds r;
    CHECK(r.turn(0, rnd, kAll, false));  // first turn starts an effect
    CHECK(!r.turn(1, rnd, kAll, false));
    CHECK(!r.turn(2, rnd, kAll, false));
    CHECK(r.turn(0, rnd, kAll, false));  // everyone had a turn
    CHECK(!r.turn(2, rnd, kAll, false)); // team 1 died
    CHECK(r.turn(0, rnd, kAll, false));
    CHECK(r.turn(0, rnd, kAll, false));  // only one team left

    auto bits = [](Effects e) { int n = 0; for (; e; e &= e - 1) n++; return n; };
    int seen[kEffects] = {};
    for (int i = 0; i < 40000; i++) {
        int last = r.effect;
        const Rounds was = r;
        CHECK(r.turn(0, rnd, kAll, false));
        CHECK(r.effect >= 0 && r.effect < kEffects);
        CHECK(!(r.on & kMeta)); // what is active is always a real effect
        if (was.count) CHECK(r.effect == was.options[0] || r.effect == was.options[1] || r.effect == was.options[2]);
        else CHECK(r.effect != last && !(r.on & was.on)); // no repeats
        if (r.effect == Vote || r.effect == Jinx) {
            CHECK(!r.on && r.count == 3);
            CHECK(r.options[0] != r.options[1] && r.options[1] != r.options[2] && r.options[0] != r.options[2]);
            for (int o : r.options) CHECK(!(bit(o) & (kMeta | (r.effect == Jinx ? kNotForOne : 0))));
        } else if (r.effect == DoubleTrouble) {
            CHECK(bits(r.on) == 2);
            for (Effects k : kClash) CHECK(bits(r.on & k) < 2);
        } else {
            CHECK(bits(r.on) == 1 && !r.count);
        }
        CHECK(r.target < 0 || (r.target < 4 && was.effect == Jinx));
        seen[r.effect]++;
    }
    for (int e = 0; e < kEffects; e++) CHECK(seen[e] > 200);

    // A vote and a jinx: what was picked comes next, for the chosen team.
    Rounds v;
    v.turn(0, rnd, bit(Vote), false);
    v.choice = 2;
    int won = v.options[2];
    CHECK(!v.turn(1, rnd, bit(Vote), false) && v.count);
    CHECK(v.turn(0, rnd, bit(Vote), false) && v.effect == won && v.on == bit(won) && v.target == -1 && !v.count);
    Rounds j;
    j.turn(0, rnd, bit(Jinx), true);
    j.choice = 1; j.choice_target = 2;
    won = j.options[1];
    CHECK(j.turn(1, rnd, bit(Jinx), true, 7) && j.effect == won && j.target == 2);
    CHECK(!j.turn(2, rnd, bit(Tornado), true, 7) && j.effect == won); // a new effect every turn waits for the victim
    CHECK(j.turn(0, rnd, bit(Tornado), true, 7) && j.effect == Tornado && j.target == -1);
    j.turn(1, rnd, bit(Jinx), true, 7);
    j.choice = 0; j.choice_target = 2;
    CHECK(j.turn(0, rnd, bit(Jinx), true, 3) && (j.target == 0 || j.target == 1)); // the victim died, someone else gets it
    j.target = 1; j.reached = false;
    CHECK(j.turn(0, rnd, bit(Tornado), true, 1) && j.target == -1); // died before its turn
    // Every turn a new effect, while the rounds still count full circles.
    Rounds t;
    for (int i = 0; i < 12; i++) {
        int last = t.effect;
        CHECK(t.turn(i % 3, rnd, kAll & ~kMeta, true));
        CHECK(t.effect != last);
        CHECK(t.number == i / 3 + 1);
    }
    // Only what the host enabled.
    Rounds e;
    for (int i = 0; i < 1000; i++) {
        e.turn(0, rnd, bit(Vampire) | bit(BigWorms) | bit(Mystery), false);
        CHECK(e.on == bit(Vampire) || e.on == bit(BigWorms));
    }
    CHECK(e.turn(0, rnd, bit(Tornado), false) && e.effect == Tornado);
    CHECK(e.turn(0, rnd, bit(Tornado), false) && e.effect == Tornado); // nothing else to choose
    CHECK(e.turn(0, rnd, bit(Mystery), false) && e.effect == Mystery && bits(e.on) == 1);
    CHECK(e.turn(0, rnd, 0, false) && e.effect == None && !e.on);
    Rounds one; // a generator that returns 1.0 must not run past the end
    CHECK(one.draw(kEffects, [] { return 1.f; }) == kEffects - 1);
    puts("chaostest ok");
}
