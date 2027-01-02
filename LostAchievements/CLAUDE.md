# LostAchievements mod

Client-only. Unlocks the two Steam achievements that need Team17's dead servers. Off by default: `unlock` is a checkbox on the mod's page, live, and can't be undone.

| Steam id | Name | How it was earned |
|---|---|---|
| `BestClanEver` | Best. Clan. Ever. | create a clan with emblem |
| `ConfidenceBoost` | Confidence Boost | win a ranked clan match |

- Uses no exe addresses. Same Steam calls as the game (`0x518320`, see "Achievements" in `decomp/README.md`): `ISteamUserStats` v011 slots 7 SetAchievement and 10 StoreStats, plus 6 GetAchievement and 0 RequestCurrentStats.
- Runs from `on_frame`, every 5 s until Steam has loaded the player's stats and accepted StoreStats, then never again in that session. With the box still ticked, the next launch finds both unlocked and only calls StoreStats again.
- Steam's schema (`<Steam>\appcache\stats\UserGameStatsSchema_233840.bin`) has no `permission` on any achievement, so the client may set them.
- Test: tick the box; Steam shows both pop-ups and the log says `[LostAchievements] unlocked, sent to Steam`. Verified live 2027-01-02 with `ConfidenceBoost` (`BestClanEver` was already unlocked on that account).
