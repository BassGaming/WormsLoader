// Checks the rules of all modes: effects.h, draft.h, teams.h and rules.h.
#include "../draft.h"
#include "../teams.h"
#include "../rules.h"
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
    // Teams: what the lobby picked stays, and never more sides than the match type has.
    CHECK(team_side(TeamsLobby, 3, 1, 4) == 1);
    CHECK(team_side(TeamsAlone, 3, 1, 4) == 3 && team_side(TeamsAlone, 3, 1, 2) == 1);
    CHECK(team_side(TeamsTwo, 0, 3, 4) == team_side(TeamsTwo, 2, 3, 4) && team_side(TeamsTwo, 1, 3, 4) == 1);
    // Rounds: every living team one turn, also when one dies.
    RoundCount rc;
    CHECK(rc.turn(0, 7) && !rc.turn(1, 7) && !rc.turn(2, 7) && rc.turn(0, 7) && rc.number == 2);
    CHECK(!rc.turn(1, 3) && rc.turn(0, 3) && rc.turn(0, 1) && rc.number == 4);
    // Battle Royale: every circle lies within the last one and shrinks to the end.
    for (int k = 0; k < 200; k++) {
        Storm s;
        auto spot = [&](float& x, float& y) { x = rnd() * 1000; y = rnd() * 500; return rnd() < .9f; };
        for (int n = 1; n < 12; n++) {
            Circle was = s.next;
            s.round(n, 1000, 500, spot, {1, 1});
            if (n > 1) CHECK(s.now.x == was.x && s.now.y == was.y && s.now.r == was.r);
            else CHECK(inside(s.now, 0, 0) && inside(s.now, 1000, 500) && !s.damage);
            CHECK(s.next.r <= s.now.r && s.next.r >= 50 && hypotf(s.next.x - s.now.x, s.next.y - s.now.y) <= s.now.r - s.next.r + .01f);
            CHECK(s.damage <= 30 && (n == 1 || s.damage >= 5));
        }
    }
    Storm stuck; // no free spot anywhere: shrinks around the middle
    stuck.round(1, 1000, 500, [](float&, float&) { return false; }, {1, 1});
    CHECK(stuck.next.x == 500 && stuck.next.y == 250);
    // Battle Royale's settings: 3 safe rounds, 3 rounds to the end, at most 12 damage.
    Storm own;
    int took[9];
    float last_r = 0;
    for (int n = 1; n < 9; n++) {
        own.round(n, 1000, 500, [&](float& x, float& y) { x = rnd() * 1000; y = rnd() * 500; return true; }, {3, 1, 3, 10, 5, 12});
        took[n] = own.damage;
        if (n < 3) CHECK(inside(own.next, 0, 0) && inside(own.next, 1000, 500));
        if (n == 5) last_r = own.next.r;
        if (n > 5) CHECK(own.next.r == last_r);
    }
    CHECK(!took[1] && !took[3] && took[4] == 10 && took[5] == 12 && took[8] == 12 && fabsf(last_r - 55) < .01f);
    // The defaults: 3 quiet rounds, a step in round 4 and then every second one, the circle to come known 2 rounds ahead.
    Storm slow;
    for (int n = 1; n < 20; n++) {
        const Storm was = slow;
        slow.round(n, 1000, 500, [&](float& x, float& y) { x = rnd() * 1000; y = rnd() * 500; return true; });
        const bool step = n >= 4 && n <= 14 && n % 2 == 0;
        if (n > 1) CHECK((slow.now.r < was.now.r) == step && (step || n > 14 || slow.damage == was.damage));
        CHECK(!slow.damage == (n < 4) && (slow.next.r < 500) == (n >= 2));
        CHECK(Storm::wait(n, {}) == (n < 4 ? 4 - n : 2 - n % 2));
    }
    CHECK(slow.now.r == slow.next.r && slow.damage == 30);
    Storm early; // fewer quiet rounds than from step to step: the circle shows at once
    early.round(1, 1000, 500, [](float&, float&) { return false; }, {1, 4});
    CHECK(early.next.r < early.now.r && !early.damage && Storm::wait(1, {1, 4}) == 1);
    early.round(2, 1000, 500, [](float&, float&) { return false; }, {1, 4});
    CHECK(early.damage == 5 && Storm::wait(2, {1, 4}) == 4);

    // Gun Game: Bazooka first, no weapon twice, another order every time, also when a map allows next to nothing.
    int a[20], b[20], different = 0;
    for (int k = 0; k < 200; k++) {
        make_ladder(a, 20, [](int) { return true; }, rnd);
        make_ladder(b, 20, [](int) { return true; }, rnd);
        CHECK(a[0] == 1);
        for (int i = 0; i < 20; i++) { different += a[i] != b[i]; for (int j = 0; j < i; j++) CHECK(a[i] != a[j]); }
        const int end = a[19];
        CHECK(end == 5 || end == 13 || end == 19 || end == 20 || end == 21 || end == 23); // the strongest come last
    }
    CHECK(different > 2000);
    make_ladder(a, 20, [](int id) { return id == 6; }, rnd);
    CHECK(a[0] == 1 && a[1] == 6 && a[19] == 6);
    make_ladder(a, 3, [](int) { return false; }, [] { return 1.f; });
    CHECK(a[1] == 1 && a[2] == 1);

    // Perk Draft: good perks for the owner, bad ones for the enemies.
    const unsigned alone[4] = {1, 2, 4, 8}, two[4] = {5, 10, 5, 10};
    Draft d;
    auto give = [&](int owner, int effect, int most = 8, int until = 0) { d.options[0] = effect; d.count = 1; return d.take(0, owner, most, until, alone, rnd); };
    give(0, SuperDamage);
    give(0, FogOfWar);
    CHECK(d.live(0, alone, true) == bit(SuperDamage) && d.live(1, alone, true) == bit(FogOfWar));
    CHECK(d.live(2, two, true) == bit(SuperDamage) && d.live(2, two, false) == 0 && d.live(1, two, true) == bit(FogOfWar));
    give(1, OpenArsenal);
    give(2, ForcedWeapon); // can't run together with the arsenal: the older one counts
    CHECK(d.live(1, alone, true) == (bit(FogOfWar) | bit(OpenArsenal)));
    CHECK(d.live(3, alone, true) == (bit(FogOfWar) | bit(ForcedWeapon)));
    // Removing: a random bad perk that hits me, or a random good one of an enemy. Only offered if there is one.
    d.offer(1, kAll, 3, true, alone, rnd);
    CHECK(d.count == 5 && d.options[3] == FreeSelf && d.options[4] == RobEnemy);
    d.offer(1, kAll, 3, false, alone, rnd);
    CHECK(d.count == 3);
    d.offer(0, kAll, 3, true, two, rnd); // team 2 is an ally: its bad perk doesn't hit me, only team 1's good one is left
    CHECK(d.count == 4 && d.options[3] == RobEnemy);
    int freed[2] = {};
    for (int i = 0; i < 200; i++) {
        Draft c = d;
        c.options[0] = FreeSelf; c.count = 1;
        const int gone = c.take(0, 1, 8, 0, alone, rnd);
        CHECK((gone == FogOfWar || gone == ForcedWeapon) && c.n == 3);
        freed[gone == FogOfWar]++;
        c = d;
        c.options[0] = RobEnemy; c.count = 1;
        CHECK(c.take(0, 1, 8, 0, alone, rnd) == SuperDamage && c.n == 3); // never my own arsenal
    }
    CHECK(freed[0] > 50 && freed[1] > 50);
    CHECK(give(1, RobEnemy) == SuperDamage && d.n == 3 && d.live(0, alone, true) == bit(ForcedWeapon));
    CHECK(d.take(5, 1, 8, 0, alone, rnd) == None && d.n == 3); // no vote open
    // One more than allowed replaces the oldest of the same owner; perks run out.
    give(0, Pinball, 2); give(0, Vampire, 2);
    CHECK(d.n == 4 && d.live(0, alone, true) == (bit(Pinball) | bit(Vampire) | bit(ForcedWeapon)));
    give(3, Magnet, 8, 5); // the host's limit
    d.expire(3, 4); d.expire(2, 9); CHECK(d.n == 5);
    d.expire(3, 5); CHECK(d.n == 4);
    // The strong ones run out. Every enemy gets a bad perk equally often, whichever team picked it.
    CHECK(perk_rounds(BodySwap, 0, true) == 1 && perk_rounds(DoubleTap, 0, true) == 2 && perk_rounds(LowGravity, 0, true) == 0);
    for (int e : {MirrorWorld, Magnet, Butterfingers}) CHECK(perk_rounds(e, 0, true) == 0);
    CHECK(perk_rounds(BodySwap, 0, false) == 0 && perk_rounds(DoubleTap, 1, true) == 1 && perk_rounds(BodySwap, 5, true) == 1 && perk_rounds(LowGravity, 5, true) == 5);
    for (int owner = 0; owner < 4; owner++)
        for (int bad = 0; bad < 2; bad++) {
            Draft x;
            const int effect = bad ? GluedBoots : BodySwap;
            int turns[4] = {}, hit[4] = {};
            for (int turn = 0; turn < 24; turn++) {
                const int t = turn % 4;
                x.expire(t, ++turns[t]);
                if (turn == 4 + owner) { x.options[0] = effect; x.count = 1; x.take(0, t, 8, turns[t] + perk_rounds(effect, 0, true), alone, rnd); }
                hit[t] += x.live(t, alone, true) != 0;
            }
            for (int t = 0; t < 4; t++) CHECK(hit[t] == (bad ? t != owner : t == owner));
        }
    // A bad perk taken for oneself: counts like a good one, and enemies can take it away.
    Draft own_goal;
    own_goal.options[0] = SwapMeet + kSelf; own_goal.count = 1;
    own_goal.take(0, 0, 8, 0, alone, rnd);
    CHECK(own_goal.live(0, alone, true) == bit(SwapMeet) && !own_goal.live(1, alone, true));
    CHECK(own_goal.removes(RobEnemy, 0, 1, alone) && !own_goal.removes(FreeSelf, 0, 1, alone));
    // The strip: a perk shows at the team it counts for, the same effect only once.
    own_goal.options[0] = SwapMeet; own_goal.count = 1;
    own_goal.take(0, 1, 8, 0, alone, rnd);
    CHECK(own_goal.applies(0, 0, alone, true) && !own_goal.applies(1, 0, alone, true));
    CHECK(!own_goal.applies(0, 1, alone, true) && !own_goal.applies(1, 1, alone, true) && own_goal.applies(1, 2, alone, true));
    int sides_seen[2] = {};
    for (int i = 0; i < 400; i++) {
        Draft y;
        y.offer(0, bit(Recoil), 3, false, alone, rnd);
        CHECK(y.count == 1 && effect_of(y.options[0]) == Recoil); // never both in one vote
        sides_seen[!hostile(y.options[0])]++;
    }
    CHECK(sides_seen[0] > 100 && sides_seen[1] > 100);
    // Many random drafts: never more than allowed, never anything the owner has or that clashes, never out of bounds.
    for (int global = 0; global < 2; global++) {
        Draft x;
        for (int i = 0; i < 20000; i++) {
            const int owner = global ? -1 : i % 4, most = 1 + i / 2500;
            if (i % 2500 == 0) x = Draft();
            x.offer(owner, kAll, 6, true, alone, rnd);
            CHECK(x.count > 0 && x.count <= kMostOptions);
            for (int k = 0; k < x.count; k++) {
                const int o = x.options[k];
                CHECK((global ? o == RemoveAny : o == FreeSelf || o == RobEnemy) || (o >= 0 && effect_of(o) < kEffects && !(bit(effect_of(o)) & kMeta)));
                if (o < 0) continue;
                if (!global) CHECK(bit(effect_of(o)) & (o & kSelf ? kBoth : kGood | kBad));
                for (int p = 0; p < x.n; p++) CHECK(x.perks[p].owner != owner || x.perks[p].effect != effect_of(o) || x.perks[p].bad != hostile(o));
                for (int q = 0; q < k; q++) CHECK(effect_of(x.options[q]) != effect_of(o));
            }
            const int had = x.n, pick = Rounds::draw(x.count, rnd), chosen = x.options[pick], gone = x.take(pick, owner, most, 0, alone, rnd);
            CHECK(chosen < 0 ? gone != None && x.n == had - 1 : gone == None);
            int own = 0;
            for (int p = 0; p < x.n; p++) own += x.perks[p].owner == owner;
            CHECK(own <= most && x.n <= 32);
            for (int t = 0; t < 4; t++) for (Effects k : kClash) CHECK(bits(x.live(t, alone, true) & k) < 2);
        }
    }
    Draft none; // nothing to pick from: no vote
    none.offer(-1, 0, 3, true, alone, rnd);
    CHECK(!none.count);
    puts("chaostest ok");
}
