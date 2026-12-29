# Reconnect mod

Goal: an online match survives a short connection loss instead of returning to the frontend
("Online disconnection occurred, returning to frontend", string only, no xref).

## What v0.4.0 does
- Settings: `enabled`, `max_outage_seconds` (10–600, default 120), `diagnose` (default on).
- The limit in use is the longest `max_outage_seconds` in the lobby (`publish`/`player_value` key `max_outage`, rules in `outage.h`, test `test/outagetest.cpp`). Before 0.4.0 each PC used its own: whoever gave up first left the lobby, and the others saw a normal leave. The limit never shrinks until nothing was received for that long, because a player who is offline can no longer read the others' values.
- Hides Steam callbacks 102 (SteamServerConnectFailure), 103 (SteamServersDisconnected), 512 (LobbyKicked, since 0.4.0) and 1203 (P2PSessionConnectFail) from the game while a match packet arrived within `max_outage_seconds`.
- Hides callback 506 (LobbyChatUpdate) with state Disconnected (0x4) for a player who sent a match packet within `max_outage_seconds`, and logs every 506 with its state. Test 2026-11-20: the friend lost internet ~10 s; P2P recovered, but when their Steam client logged back on, the host got a 506 and destroyed the peer link in the same millisecond (game reacts to lobby leave, stack 0x4DFA7C). Peer-side game timeout seen: 25 s without packets.
- The game sends unreliable packets with its own reliability on top, so lost packets are resent by the game once Steam P2P comes back. The mod adds no resend layer.
- `diagnose`: hooks the peer-link destructor `0x523750` and logs the call stack plus the seconds since the last packet from that peer. That pinpoints the game's own drop/timeout code.
- Raises the game's own per-peer timeout to `max_outage_seconds` (never below the game's value; live setting).

## The game's timeout (static analysis)
Peer link: `+0x54` = drop deadline in ms (clock `0x55a010`), `+0x8c` = duration, read from the script value `socket_recv_death` at `0x5202f0`. `0x5207f0` drops the link (`0x5209a0`, `kResult_SocketTimedOut`) once the deadline has passed. The deadline is set at two places, connection established (`0x521935`) and packet received (`0x522b78`); both 6-byte loads of `+0x8c` are patched to a call that returns max(game value, ours).
Side effect: if a player's game crashes, the others wait `max_outage_seconds` too. A normal leave is still immediate.

## What drops a player (static analysis)
| Path | Address | Handled |
|---|---|---|
| 506 LobbyChatUpdate with any state of `0x1e` (left 2, disconnected 4, kicked 8, banned 0x10) drops that player's link | handler `0x50a490`, test `0x50a684` | only 4 is hidden; 2 is a player who really left |
| 512 LobbyKicked removes the local player from the session and leaves the lobby, so the others get a 506 "left" | handler `0x50b310` -> `0x527dc0` | hidden |
| 1203 P2PSessionConnectFail drops the link | handler `0x50bcf0` | hidden |
| Peer timeout | `0x5207f0` | raised |
| 101 SteamShutdown (Steam itself is closed) | handler `0x509e20` | no |

The handlers of 102 and 103 are empty. The lobby owner is polled (`0x5036fa`), but a new owner only matters once the link to the session master is already dead (`0x52c2a0`). A dropped link can't be re-made: a player whose link is gone is out, and their worms surrender.

## Not verified live
The drop that led to 0.4.0 (2026-12-29, worms surrendered) was not in a log any more (before loader 1.4.1 `WormsLoader.log` was overwritten at every start), so which of the two paths it took is not known. **After a drop, get the log of BOTH players** (after a restart it is `WormsLoader.1.log`, up to 10 sessions back).
The patched code was only run in a unit harness. Test with two PCs, both on this version: pull one network cable for ~60 s; the match should continue. If not, the `peer link ... destroyed ... stack:` line in `WormsLoader.log` shows which path dropped it.

## Later: rejoin after a crash/restart
Research only. The relay could log the input stream, and the deterministic lockstep replay could rebuild the state.
