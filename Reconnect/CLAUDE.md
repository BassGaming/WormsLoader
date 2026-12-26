# Reconnect mod

Goal: an online match survives a short connection loss instead of returning to the frontend
("Online disconnection occurred, returning to frontend", string only, no xref).

## What v0.3.0 does
- Settings: `enabled`, `max_outage_seconds` (10–600, default 120), `diagnose` (default on).
- Hides Steam callbacks 102 (SteamServerConnectFailure), 103 (SteamServersDisconnected) and 1203 (P2PSessionConnectFail) from the game while a match packet arrived within `max_outage_seconds`.
- Hides callback 506 (LobbyChatUpdate) with state Disconnected (0x4) for a player who sent a match packet within `max_outage_seconds`, and logs every 506 with its state. Test 2026-11-20: the friend lost internet ~10 s; P2P recovered, but when their Steam client logged back on, the host got a 506 and destroyed the peer link in the same millisecond (game reacts to lobby leave, stack 0x4DFA7C). Peer-side game timeout seen: 25 s without packets.
- The game sends unreliable packets with its own reliability on top, so lost packets are resent by the game once Steam P2P comes back. The mod adds no resend layer.
- `diagnose`: hooks the peer-link destructor `0x523750` and logs the call stack plus the seconds since the last packet from that peer. That pinpoints the game's own drop/timeout code.
- Raises the game's own per-peer timeout to `max_outage_seconds` (never below the game's value; live setting).

## The game's timeout (static analysis)
Peer link: `+0x54` = drop deadline in ms (clock `0x55a010`), `+0x8c` = duration, read from the script value `socket_recv_death` at `0x5202f0`. `0x5207f0` drops the link (`0x5209a0`, `kResult_SocketTimedOut`) once the deadline has passed. The deadline is set at two places, connection established (`0x521935`) and packet received (`0x522b78`); both 6-byte loads of `+0x8c` are patched to a call that returns max(game value, ours).
Side effect: if a player's game crashes, the others wait `max_outage_seconds` too. A normal leave is still immediate.

## Not verified live
The patched code was only run in a unit harness. Test with two PCs, both on this version: pull one network cable for ~60 s; the match should continue. If not, the `peer link ... destroyed ... stack:` line in `WormsLoader.log` shows which path dropped it.

## Later: rejoin after a crash/restart
Research only. The relay could log the input stream, and the deterministic lockstep replay could rebuild the state.
