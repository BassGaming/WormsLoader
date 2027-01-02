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
    WeaponRoulette, Recoil, Cluster, Magnet, PortalShot,
    Recall, Tethered, ExplosiveSteps,
    LightningStorm, Meteors, Lava, HealingZone, KingOfHill,
    Zombies, SuddenScare, HealthSwap, FriendlyFire, Pacifist,
    BodySwap, DoubleTrouble, Vote, Jinx,
    Mystery, kEffects, None = -1
};

typedef unsigned long long Effects; // one bit per Effect
constexpr Effects bit(int e) { return e < 0 ? 0 : 1ull << e; }
static_assert(kEffects <= 64, "Effects has 64 bits");
constexpr Effects kAll = ~0ull >> (64 - kEffects);
constexpr Effects kMeta = bit(DoubleTrouble) | bit(Vote) | bit(Jinx) | bit(Mystery); // these pick other effects
constexpr Effects kNotForOne = bit(HotPotato) | bit(Zombies) | bit(SuddenScare) | bit(Invincible); // useless or broken as a jinx for a single turn

// Double trouble never combines two of the same line: they undo each other or change the same values.
constexpr Effects kClash[] = {
    bit(ForcedWeapon) | bit(OpenArsenal) | bit(WeaponRoulette),
    bit(MoonBoots) | bit(IceRink),
    bit(Tornado) | bit(Boomerang),
    bit(SolidGround) | bit(SwissCheese),
    bit(DoubleTap) | bit(ShotgunWedding),
    bit(BouncyCastle) | bit(GlassLegs),
    bit(GluedBoots) | bit(MirrorWorld),
    bit(SwapMeet) | bit(BodySwap) | bit(Homesick),
    bit(Invincible) | bit(OppositeDay) | bit(SuddenScare) | bit(HealthSwap) | bit(PortalShot) | bit(RobinHood) | bit(Vampire),
};
constexpr Effects clashing(int e) { Effects c = bit(e); for (Effects k : kClash) if (k & bit(e)) c |= k; return c; }

struct Rounds {
    int effect = None;     // the effect of this round, None if the host switched every effect off
    Effects on = 0;        // what is really active: the hidden effect of a mystery, both of double trouble, nothing during a vote
    int target = -1;       // the only team it counts for (chosen by a jinx), -1 = everyone
    bool reached = false;  // the target had its turn
    int options[3] = {None, None, None}, count = 0; // Vote, Jinx: what can be picked for the next round
    int choice = -1, choice_target = -1;            // what was picked so far
    unsigned had_turn = 0; // bit per team, since the round started
    int number = 0;        // rounds started; a round is one turn for every team

    // Call at the start of every turn. rnd() returns 0 <= x < 1 and must give the same numbers on every PC.
    // teams = bit per team still alive. Returns true when a new effect starts: every round, or every turn.
    template <class Rnd> bool turn(unsigned team, Rnd rnd, Effects enabled, bool every_turn, unsigned teams = 0xf) {
        unsigned t = 1u << (team & 31);
        // Teams take turns in a fixed order, so a team coming up again means everyone still alive had a turn.
        bool round = !number || (had_turn & t);
        if (round) { had_turn = 0; number++; }
        had_turn |= t;
        if (!round && !every_turn) return false;
        if (every_turn && target >= 0 && !reached && (teams >> target & 1)) { // a jinx waits for its victim
            reached = target == (int)team;
            return false;
        }
        const Effects last = on | bit(effect);
        const bool jinx = effect == Jinx;
        target = -1;
        if ((jinx || effect == Vote) && count) {
            effect = options[choice >= 0 && choice < count ? choice : draw(count, rnd)];
            on = bit(effect);
            if (jinx) {
                target = choice_target;
                if (target < 0 || target > 31 || !(teams >> target & 1)) { // nobody chosen, or dead by now
                    int list[32], n = 0;
                    for (int i = 0; i < 32; i++) if (teams >> i & 1) list[n++] = i;
                    target = n ? list[draw(n, rnd)] : -1;
                }
                reached = target == (int)team;
            }
            count = 0;
        } else {
            start(enabled, last, rnd);
        }
        choice = choice_target = -1;
        return true;
    }

    template <class Rnd> void start(Effects enabled, Effects last, Rnd rnd) {
        const Effects every = kAll & ~kMeta, plain = enabled & every ? enabled & every : every;
        effect = pick(enabled, last, rnd);
        on = 0;
        count = 0;
        if (effect == Vote || effect == Jinx) {
            const Effects fit = effect == Jinx ? ~kNotForOne : ~0ull;
            Effects pool = plain & fit ? plain & fit : every & fit;
            for (; count < 3 && pool; count++) {
                options[count] = pick(pool, 0, rnd);
                pool &= ~bit(options[count]);
            }
        } else if (effect == DoubleTrouble) {
            int first = pick(plain, last, rnd);
            Effects rest = ~clashing(first);
            on = bit(first) | bit(pick(plain & rest ? plain & rest : every & rest, last, rnd));
        } else {
            on = effect == Mystery ? bit(pick(plain, last, rnd)) : bit(effect);
        }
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
