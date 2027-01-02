// Who plays with whom, without any game access so test/chaostest.cpp can check it.
#pragma once

enum TeamKind { TeamsLobby, TeamsAlone, TeamsTwo, kTeamKinds };

// Side of the player in this slot of the lobby. most = how many sides the match type allows.
inline int team_side(int kind, int slot, int picked, int most) {
    if (kind == TeamsAlone) return slot % most;
    if (kind == TeamsTwo) return slot % 2;
    return picked;
}
