// What a game mode is. All modes live in this one DLL: an exe address can only be hooked once, and only one mode runs at a time.
#pragma once
#include <windows.h>
#include "wormsloader.h"

extern const WL_Api* api;

class Art; // art.h

struct Mode {
    const char *id, *title, *text;         // id: no spaces. text: what the player reads in the Game modes menu
    void (*init)();                        // register settings and hotkeys, place the hooks
    const char* (*settings)();             // this player's settings as one line of text; the host's go to everyone
    bool (*start)(const char* settings);   // first turn of a match, with the host's settings; false = play a normal match
    void (*turn)();                        // start of every turn, also the first: after the wind is picked, before the team gets control
    void (*over)();                        // the match has ended
    void (*frame)(bool match, const char* settings); // every frame while chosen, display only. settings: null once a match has started
    void (*turn_end)();                    // the worm on turn can't act any more; the game now waits until nothing moves, then takes recorded damage off. May be null
    void (*deaths)();                      // the game is about to look for the next worm without health to blow up. May be null
    void (*draw)(Art& art);                // draw into the 3D scene, below the HUD, display only. May be null
    void (*hurt)(BYTE* worm);              // a blast, fire, hit or poison reaches a worm, falls don't count. May be null
    bool (*hold)();                        // every tick of the countdown before a turn: true = the clock stands still and nobody can move. May be null
};
// start, turn, turn_end, deaths, hurt, hold and over run in the game's own logic, in the same order on every PC. frame and draw do not: never change the match there.

extern const Mode chaos_mode, royale_mode, king_mode, gun_mode, draft_mode, vote_mode;

void walk_input(BYTE* worm); // chaos.cpp: after the keys of the worm on turn were read, before it moves
void mode_hurt(BYTE* worm); // chaos.cpp hooks the damage and passes it on

void scene_init(void (*draw)(Art& art)); // scene.cpp: calls draw once per frame at the right moment
void scene_frame();                       // after every frame

template <class T> static T& at(unsigned va) { return *(T*)(uintptr_t)va; }
