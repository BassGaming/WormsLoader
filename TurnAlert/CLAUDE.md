# TurnAlert mod

Client-only. Flashes the taskbar button (until the game is focused again) when a local human team's turn starts in an online match and the game window is not in front.

| What | Address | Notes |
|---|---|---|
| Turn start | `0x889b20` stdcall(TurnLogic*), one caller (`0x889e6f`) | sets up the hot-seat countdown; script event `OnEnterHotSeat` |
| Round state | `*0x194f6b0`, current team index at `+0x38` | |
| Network game | byte `0x195b2b4` | `MatchSpec::GetIsNetworkGame` |
| Teams | count `0x195b340`, entries `0x195b344 + 0x24c*team`; first field = CPU name XString (length at -8), empty for humans | `0x9a5700` tests it |
| Players | 7 entries of 0x50 B at `0x19710b0`: team index `+0x14`, gamer `+0x24`; gamer `+0x30` != 0 = signed in on this PC | the game's own test: `0x888dae`, `0x8a9d6b` |

All from static analysis. **Not yet verified in a live match**: play online, alt-tab during the opponent's turn, check for `[TurnAlert] your turn` in `WormsLoader.log`.
