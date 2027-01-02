// The small strip at the top left during a match: one row per team or topic, a coloured chip per thing it has.
// Fill it once per frame and show() it. Display only.
#pragma once
#include <cstdio>
#include "gamemodes.h"

constexpr unsigned kHudGood = 0x3d9444, kHudBad = 0xc8432f, kHudAll = 0x2f74bd, kHudGold = 0xb58320, kHudStorm = 0x7a4bbf, kHudPlain = 0; // plain: text without a chip

class Hud {
    struct Text { char name[24]; } names[8];
    WL_HudRow rows[8]; int n = 0;
    WL_HudChip chips[96]; char texts[96][120], badges[96][16]; int k = 0;
public:
    void row(const char* name, unsigned colour, bool marked = false) {
        if (n == 8) return;
        snprintf(names[n].name, sizeof names[n].name, "%s", name);
        rows[n] = {names[n].name, colour, marked, chips + k, 0};
        n++;
    }
    // badge: a number at the end of the chip, "" = none. lit: it counts right now.
    template <class... A> void chip(unsigned colour, bool lit, const char* badge, const char* format, A... args) {
        if (!n || k == 96) return;
        snprintf(texts[k], sizeof texts[k], format, args...);
        snprintf(badges[k], sizeof badges[k], "%s", badge);
        chips[k] = {texts[k], badges[k], colour, lit};
        rows[n - 1].count++;
        k++;
    }
    void chip(unsigned colour, bool lit, int badge, const char* text) { // 0 = no badge
        char b[12];
        snprintf(b, sizeof b, badge ? "%d" : "", badge);
        chip(colour, lit, b, "%s", text);
    }
    void show() { api->set_hud("GameModes", rows, n); }
};
