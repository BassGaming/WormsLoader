// The rules of Battle Royale and the count of rounds, without any game access. test/chaostest.cpp checks them.
#pragma once
#include <cmath>

// A new round starts once every living team has had a turn.
struct RoundCount {
    int number = 0;
    unsigned played = 0; // bit per team
    bool turn(unsigned team, unsigned living) { // true: this turn starts a new round
        const unsigned me = 1u << (team & 31);
        const bool fresh = !number || played & me || !(living & ~played);
        if (fresh) { number++; played = 0; }
        played |= me;
        return fresh;
    }
};

struct Circle { float x, y, r; };
inline bool inside(const Circle& c, float x, float y) { return (x - c.x) * (x - c.x) + (y - c.y) * (y - c.y) <= c.r * c.r; }

struct StormSpeed { int safe = 3, every = 2, steps = 6, first = 5, more = 5, most = 30; }; // rounds without storm, rounds from step to step, steps to the smallest circle, damage

struct Storm {
    Circle now = {}, next = {}; // the safe circle, and the one it shrinks to with the next step
    int damage = 0;             // what a worm outside loses at the end of every turn

    // Rounds until the storm moves again. Steps come at round safe + 1 and then every few rounds.
    static int wait(int number, const StormSpeed& speed) {
        return number <= speed.safe ? speed.safe + 1 - number : speed.every - (number - speed.safe - 1) % speed.every;
    }

    // Call it at the start of every round. number counts from 1. spot(x, y) finds a random place where a worm can stand, false = none found.
    template <class Spot> void round(int number, float w, float h, Spot spot, StormSpeed speed = {}) {
        static const float kSize[] = {.38f, .28f, .2f, .14f, .09f, .055f}; // part of the map's width
        const int last = speed.steps, since = number - speed.safe - 1 + speed.every, step = since / speed.every; // step 0 shows the first circle
        if (since < 0) { now = next = {w / 2, h / 2, sqrtf(w * w + h * h) / 2 + 60}; return; } // the whole map is safe
        if (number > 1 && since % speed.every) return; // between two steps
        damage = step ? speed.first + speed.more * (step - 1) : 0;
        if (damage > speed.most) damage = speed.most;
        now = step ? next : Circle{w / 2, h / 2, sqrtf(w * w + h * h) / 2 + 60};
        const float at = (step < last ? step : last - 1) * 5.f / (last - 1); // only + - * /: the same result on every CPU
        const int i = at >= 5 ? 4 : (int)at;
        next.x = now.x; next.y = now.y;
        next.r = w * (kSize[i] + (kSize[i + 1] - kSize[i]) * (at - i));
        if (step >= last) return;
        for (int i = 0; i < 30; i++) {
            float x, y;
            if (!spot(x, y) || !inside({now.x, now.y, now.r - next.r}, x, y)) continue; // the new circle lies within the old one
            if (!step && (x < next.r / 2 || x > w - next.r / 2)) continue; // not half beside the map
            next.x = x; next.y = y;
            return;
        }
    }
};

// Gun Game: the weapons one after the other. Starts with the Bazooka, then gets stronger; which one comes when is random.
template <class Usable, class Rnd> void make_ladder(int* out, int length, Usable usable, Rnd rnd) {
    static const int kTier[4][12] = { // weapon ids, weak to strong, 0 = end
        {3, 6, 7, 8, 14, 43},                          // Grenade, Shotgun, Uzi, Fire Punch, Baseball Bat, Poison Gun
        {2, 4, 11, 16, 25, 27, 28, 29, 42, 48, 64},    // Homing Missile, Cluster, Sheep, Petrol, Mine, Skunk, Mole, Dynamite, Flame Thrower, Boggy B, Poison Bomb
        {9, 15, 22, 24, 26, 30, 65, 66},               // Dragon Ball, Super Sheep, Sentry Gun, Bunker Buster, Old Lady, Air Strike, Mega Mortar, Controlled Strike
        {5, 13, 19, 20, 21, 23},                       // Banana Bomb, Holy Hand Grenade, Napalm Strike, Armageddon, Buffalo of Lies, Concrete Donkey
    };
    out[0] = 1;
    for (int i = 1; i < length; i++) {
        int pool[12], n = 0;
        // A tier with nothing left falls back to a weaker one; on a map with next to nothing allowed a weapon comes twice.
        for (int t = (i - 1) * 4 / (length - 1); t >= 0 && !n; t--)
            for (int k = 0; k < 12 && kTier[t][k]; k++) {
                bool had = false;
                for (int j = 0; j < i; j++) had |= out[j] == kTier[t][k];
                if (!had && usable(kTier[t][k])) pool[n++] = kTier[t][k];
            }
        const int pick = (int)(rnd() * n);
        out[i] = n ? pool[pick < n ? pick : n - 1] : out[i - 1];
    }
}
