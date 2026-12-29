#pragma once
#include <algorithm>
#include <cstdlib>

constexpr int kMinOutage = 10, kMaxOutage = 600;

// The outage limit in use, given one more player's setting. Text from other players is untrusted; "" = not known yet.
inline int longer_outage(int limit, const char* theirs) {
    int v = atoi(theirs);
    return v < kMinOutage ? limit : std::max(limit, std::min(v, kMaxOutage));
}

// Where this second's limit starts. It never shrinks while a match may still be waiting for someone: a player who
// lost their connection can't see the others' settings any more.
inline int base_outage(int limit, int mine, double silence) { return silence > limit ? mine : std::max(limit, mine); }
