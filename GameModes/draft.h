// Rules of the two Perk Drafts, without any game access so test/chaostest.cpp can check them.
// Personal: a perk belongs to a team. A good one counts in its owner's turns, a bad one in the enemies' turns.
// Global: everyone votes, a perk counts for everybody (owner -1).
#pragma once
#include <initializer_list>
#include "effects.h"

constexpr Effects kGood = bit(LowGravity) | bit(SuperDamage) | bit(SuperExplosions) | bit(Pinball) | bit(Vampire) | bit(OpenArsenal)
    | bit(MoonBoots) | bit(BouncyCastle) | bit(DoubleTap) | bit(ShotgunWedding) | bit(SwissCheese) | bit(Cluster) | bit(Magnet) | bit(Sticky)
    | bit(RubberAmmo) | bit(Recall) | bit(HealingZone) | bit(Homesick) | bit(HealthSwap) | bit(FriendlyFire) | bit(Pacifist) | bit(BodySwap)
    | bit(Roulette);
constexpr Effects kBad = bit(GlassLegs) | bit(IceRink) | bit(GluedBoots) | bit(SwapMeet) | bit(Tornado) | bit(Boomerang) | bit(ShortFuse)
    | bit(Butterfingers) | bit(FogOfWar) | bit(MirrorWorld) | bit(BlindAim) | bit(PanicTurn) | bit(WeaponRoulette) | bit(ForcedWeapon)
    | bit(Recoil) | bit(Tethered) | bit(ExplosiveSteps);
// Bad perks that can also help: the vote offers them for the enemies or for yourself.
constexpr Effects kBoth = bit(WeaponRoulette) | bit(ForcedWeapon) | bit(SwapMeet) | bit(Recoil) | bit(ExplosiveSteps);
static_assert(!(kBoth & ~kBad), "only bad ones need a second side");
static_assert(!(kGood & kBad) && !((kGood | kBad) & (kMeta | kNotForOne)), "one side each, and all of them work for a single turn");

// Too strong to keep: these run out by themselves, after one or two turns of their owner (global: rounds).
constexpr Effects kOneRound = bit(BodySwap) | bit(HealthSwap) | bit(OpenArsenal) | bit(GluedBoots) | bit(ForcedWeapon) | bit(WeaponRoulette)
    | bit(Invincible) | bit(OppositeDay) | bit(PortalShot);
constexpr Effects kTwoRounds = bit(SuperDamage) | bit(SuperExplosions) | bit(DoubleTap) | bit(ShotgunWedding) | bit(Cluster) | bit(Vampire)
    | bit(HealingZone) | bit(BlindAim) | bit(FogOfWar) | bit(PanicTurn) | bit(SwapMeet) | bit(Recoil)
    | bit(Tethered) | bit(SuddenScare);
static_assert(!(kOneRound & kTwoRounds), "one limit each");
// How long a perk lasts, 0 = until the end. set: the host's limit for every perk, 0 = none.
constexpr int perk_rounds(int effect, int set, bool limits) {
    const int own = !limits ? 0 : kOneRound & bit(effect) ? 1 : kTwoRounds & bit(effect) ? 2 : 0;
    return own && (!set || own < set) ? own : set;
}

constexpr int kMostPerks = 8, kMostOptions = 8; // options: one key each, 1 to 8
enum { FreeSelf = -2, RobEnemy = -3, RemoveAny = -4 }; // options that remove a random perk: a bad one that hits me, a good one of an enemy, any (global)

constexpr int kSelf = 64; // added to an effect in the options: a perk of kBoth for the team that picks it
constexpr int effect_of(int option) { return option < 0 ? option : option & ~kSelf; }
constexpr bool hostile(int option) { return option >= 0 && !(option & kSelf) && kBad & bit(option); }

struct Perk { int effect, owner, until; bool bad; }; // until: gone when this turn of its owner begins (global: this round), 0 = never.
// Counted in the owner's turns, a bad perk hits every enemy equally often, whoever goes first.

struct Draft {
    Perk perks[4 * kMostPerks]; int n = 0; // oldest first
    int options[kMostOptions], count = 0;  // the vote: an effect or one of the above

    void drop(int i) { for (n--; i < n; i++) perks[i] = perks[i + 1]; }
    void expire(int owner, int turn) { for (int i = n; i--;) if (perks[i].owner == owner && perks[i].until && turn >= perks[i].until) drop(i); }

    // Does this perk count in this team's turn?
    bool counts(int i, int team, const unsigned (&sides)[4], bool shared) const {
        const Perk& p = perks[i];
        const bool friends = p.owner >= 0 && sides[p.owner] >> team & 1;
        return p.owner < 0 || (p.bad ? !friends : p.owner == team || (shared && friends));
    }

    // What counts in this team's turn. sides[t] = the teams on t's side as bits, t included. shared: good perks also count for allies.
    // Two perks that can't run together: the older one counts.
    Effects live(int team, const unsigned (&sides)[4], bool shared, int first = 4 * kMostPerks) const { // only the first (oldest) ones
        Effects on = 0;
        for (int i = 0; i < n && i < first; i++)
            if (counts(i, team, sides, shared) && !(clashing(perks[i].effect) & on)) on |= bit(perks[i].effect);
        return on;
    }

    // The same for one perk, a second one of the same kind left out: what the strip shows for this team.
    bool applies(int i, int team, const unsigned (&sides)[4], bool shared) const {
        return counts(i, team, sides, shared) && !(clashing(perks[i].effect) & live(team, sides, shared, i));
    }

    // Does this option remove that perk? In the personal draft they are all an enemy's: a team's own bad perks don't hurt it.
    bool removes(int option, int i, int owner, const unsigned (&sides)[4]) const {
        if (owner < 0) return option == RemoveAny;
        if (sides[owner] >> perks[i].owner & 1) return false;
        return option == (perks[i].bad ? FreeSelf : RobEnemy);
    }

    // A new vote: some perks the owner can still use, and the options to remove one if there is any. owner -1 = global.
    template <class Rnd> void offer(int owner, Effects enabled, int how_many, bool remove, const unsigned (&sides)[4], Rnd rnd) {
        Effects pool = enabled & ~kMeta, self = 0; // self: for the owner although it is a bad one
        if (owner >= 0) { pool &= kGood | kBad; self = pool & kBoth; }
        for (int i = 0; i < n; i++) {
            if (perks[i].owner != owner) continue;
            const Effects c = clashing(perks[i].effect); // my good and my bad ones never meet in one turn
            if (owner < 0) pool &= ~c;
            else if (perks[i].bad) pool &= ~(c & kBad);
            else { pool &= ~(c & kGood); self &= ~c; }
        }
        for (count = 0; count < how_many && count < kMostOptions - 2 && (pool | self); count++) {
            const int e = Rounds::pick(pool | self, 0, rnd);
            const bool mine = self & bit(e) && (!(pool & bit(e)) || rnd() < .5f);
            options[count] = mine ? e + kSelf : e;
            pool &= ~bit(e);
            self &= ~bit(e);
        }
        for (int o : {FreeSelf, RobEnemy, RemoveAny}) {
            bool any = false;
            for (int i = 0; i < n; i++) any |= removes(o, i, owner, sides);
            if (remove && any) options[count++] = o;
        }
    }

    // Carries out what was picked. Returns the effect of the perk that was removed by an option, or None.
    template <class Rnd> int take(int choice, int owner, int most, int until, const unsigned (&sides)[4], Rnd rnd) {
        const int o = choice >= 0 && choice < count ? options[choice] : None;
        count = 0;
        if (o == None) return None;
        if (o < 0) {
            int list[4 * kMostPerks], k = 0;
            for (int i = 0; i < n; i++) if (removes(o, i, owner, sides)) list[k++] = i;
            if (!k) return None;
            const int i = list[Rounds::draw(k, rnd)], effect = perks[i].effect;
            drop(i);
            return effect;
        }
        int own = 0, oldest = -1;
        for (int i = n; i--;) if (perks[i].owner == owner) { own++; oldest = i; }
        if (own >= most) drop(oldest);
        perks[n++] = {effect_of(o), owner, until, owner >= 0 && hostile(o)};
        return None;
    }
};
