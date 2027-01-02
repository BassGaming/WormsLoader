// A mode's settings: registered once, sent to everyone as one line of text, read back at the first turn.
#pragma once
#include <cstdio>
#include <cstdlib>
#include "gamemodes.h"

class Options {
    struct { const int* number; const bool* flag; int low, high, value; } list[16] = {};
    int n = 0;
    void add(const int* number, const bool* flag, int low, int high, int def) { list[n++] = {number, flag, low, high, def}; }
public:
    // Call these in the order of the mode's enum: it is the index for operator[].
    void number(const char* id, const char* label, int def, int low, int high) { add(api->setting_int(id, label, def, low, high), nullptr, low, high, def); }
    template <int N> void pick(const char* id, const char* label, int def, const char* const (&names)[N]) { add(api->setting_enum(id, label, def, names, N), nullptr, 0, N - 1, def); }
    void flag(const char* id, const char* label, bool def) { add(nullptr, api->setting_bool(id, label, def), 0, 1, def); }

    int operator[](int i) const { return list[i].value; } // the host's, from the last read()

    int write(char* text, int size) const { // this player's own; returns the length
        int len = 0;
        text[0] = 0;
        for (int i = 0; i < n && len < size - 12; i++) len += snprintf(text + len, size - len, "%d ", list[i].flag ? *list[i].flag : *list[i].number);
        return len;
    }
    // From another player: null = unreadable or out of range, else what follows the numbers.
    const char* read(const char* text) {
        int v[16];
        for (int i = 0; i < n; i++) {
            char* end;
            const long x = strtol(text, &end, 10);
            if (end == text || x < list[i].low || x > list[i].high) return nullptr;
            v[i] = (int)x;
            text = end;
        }
        for (int i = 0; i < n; i++) list[i].value = v[i];
        return text;
    }
};
