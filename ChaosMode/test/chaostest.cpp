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

    int seen[kEffects] = {}, hidden = 0;
    for (int i = 0; i < 20000; i++) {
        int last = r.effect;
        bool was_hidden = r.hidden;
        CHECK(r.turn(0, rnd, kAll, false));
        CHECK(r.effect >= 0 && r.effect < Mystery); // a mystery round has a real effect behind it
        CHECK(r.effect != last);
        CHECK(!(r.hidden && was_hidden));
        seen[r.effect]++;
        hidden += r.hidden;
    }
    for (int e = 0; e < Mystery; e++) CHECK(seen[e] > 200);
    CHECK(hidden > 200);
    // Every turn a new effect, while the rounds still count full circles.
    Rounds t;
    for (int i = 0; i < 12; i++) {
        int last = t.effect;
        CHECK(t.turn(i % 3, rnd, kAll, true));
        CHECK(t.effect != last);
        CHECK(t.number == i / 3 + 1);
    }
    // Only what the host enabled.
    Rounds e;
    for (int i = 0; i < 1000; i++) {
        e.turn(0, rnd, bit(Vampire) | bit(BigWorms) | bit(Mystery), false);
        CHECK(e.effect == Vampire || e.effect == BigWorms);
    }
    CHECK(e.turn(0, rnd, bit(Tornado), false) && e.effect == Tornado && !e.hidden);
    CHECK(e.turn(0, rnd, bit(Tornado), false) && e.effect == Tornado); // nothing else to choose
    CHECK(e.turn(0, rnd, bit(Mystery), false) && e.hidden && e.effect != None && e.effect != Mystery);
    CHECK(e.turn(0, rnd, 0, false) && e.effect == None && !e.hidden);
    Rounds one; // a generator that returns 1.0 must not run past the end
    CHECK(one.draw(kEffects, [] { return 1.f; }) == kEffects - 1);
    puts("chaostest ok");
}
