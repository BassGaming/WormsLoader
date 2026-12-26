// Round rules of Chaos Mode, without any game access so test/chaostest.cpp can check them.
#pragma once

enum Effect {
    LowGravity, Invincible, ForcedWeapon, SuperDamage, SuperExplosions, BigWorms, Tornado, Pinball,
    Roulette, OppositeDay, Vampire, CrateRain, OpenArsenal, GlassLegs,
    MoonBoots, IceRink, BouncyCastle, SwapMeet, GluedBoots, Homesick,
    DoubleTap, ShotgunWedding, Boomerang, ShortFuse, Sticky, RubberAmmo, Butterfingers,
    Minefield, BarrelParty, RisingTide, SolidGround, SwissCheese,
    HotPotato, VolatileWorms, SharedPain, RobinHood, Bounty,
    FogOfWar, MirrorWorld, BlindAim, PanicTurn,
    Mystery, kEffects, None = -1
};

typedef unsigned long long Effects; // one bit per Effect
constexpr Effects bit(int e) { return e < 0 ? 0 : 1ull << e; }
constexpr Effects kAll = bit(kEffects) - 1;

struct Rounds {
    int effect = None;     // what is active, None if the host switched every effect off
    bool hidden = false;   // Mystery round: the screen shows ???
    unsigned had_turn = 0; // bit per team, since the round started
    int number = 0;        // rounds started; a round is one turn for every team

    // Call at the start of every turn. rnd() returns 0 <= x < 1 and must give the same numbers on every PC.
    // Returns true when a new effect starts: every round, or every turn.
    template <class Rnd> bool turn(unsigned team, Rnd rnd, Effects enabled, bool every_turn) {
        unsigned t = 1u << (team & 31);
        // Teams take turns in a fixed order, so a team coming up again means everyone still alive had a turn.
        bool round = !number || (had_turn & t);
        if (round) { had_turn = 0; number++; }
        had_turn |= t;
        if (!round && !every_turn) return false;
        Effects last = bit(effect) | (hidden ? bit(Mystery) : 0);
        effect = pick(enabled, last, rnd);
        hidden = effect == Mystery;
        if (hidden) effect = pick(enabled & ~bit(Mystery) ? enabled & ~bit(Mystery) : kAll & ~bit(Mystery), last, rnd);
        return true;
    }

    // Never the same twice in a row, unless nothing else is enabled.
    template <class Rnd> static int pick(Effects from, Effects last, Rnd rnd) {
        if (from & ~last) from &= ~last;
        int list[kEffects], n = 0;
        for (int e = 0; e < kEffects; e++) if (from & bit(e)) list[n++] = e;
        return n ? list[draw(n, rnd)] : None;
    }

    template <class Rnd> static int draw(int n, Rnd rnd) {
        int i = (int)(rnd() * n);
        return i < n ? i : n - 1;
    }
};
