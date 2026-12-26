# rFactor 1 rewind: feasibility report

2026-12-26. Files only read; rFactor was not started, nothing in the game folder changed, no plugin code written.
**FACT (static)** = read from files, **LIKELY** = inferred, **OPEN** = needs the running game. Server = `rFactor Dedicated.exe`
(2015, readable); its addresses are a map only.

**Update, same day:** with the owner's OK `rFactor.exe` was replaced by the Steam program after a backup. See "Test drive 1".
Below, "active" means the 2007 program.

## Verdict
Conditional go, with the Steam program (`rFactor.orig.exe`). Two gates before any rewind code:
1. The owner drives a normal race with it, and the usual mods and RFE plugins still work.
2. The owner agrees that our plugin may search the running game's memory for its functions (nothing saved or published, no protection removed).

If either fails: no-go, or a new assessment. Keep 12 points (one minute).

## Which program
| | Active `rFactor.exe` | `rFactor.orig.exe` |
|---|---|---|
| Linked | 2007-10-05 | 2015-02-28, 3 minutes before the server |
| Linker version (FACT) | **8.0** | **9.0, same as the server** |
| Import table (FACT) | 1 entry visible per DLL (5 for KERNEL32) | all visible |
| RFE plugins | work (below) | OPEN |

All report version 1.2.5.5. The linker difference is new: byte patterns from the server fit the Steam program much better (LIKELY).

## Finding functions by pattern
- FACT (static): RFETire, RFETrack and RFEWeather do this already: `GetModuleInformation`, then a masked byte search, then `VirtualProtect`.
- FACT (static): session logs of RFETire and the ini of RFEWeather were written while the active program was in use. So both run with it.
- FACT (tested): their patterns searched in the server file: RFETrack 1 of 5 found once, RFETire 3 of 10, RFEWeather 15 of 39 (one more twice);
  the three share some. Missing ones may be client-only code or a changed compiler. **Patterns do not carry over between builds by themselves.**
  Each address needs a unique match and a second check, otherwise the plugin stays off.

## Checklist (handover section 6)
| Item | Result |
|---|---|
| Per-frame call | FACT (static, server): the main loop calls `0x4D1280` once per pass (`0x44FCD7`); it asks each plugin object `+0x30` (WantsGraphicsUpdates), as in GTR2. After Present in the client: LIKELY, OPEN |
| Method order | FACT: 28 entries in the installed plugins, matching ISI's public header: 6 basic, Startup, Shutdown, EnterRealtime, ExitRealtime, WantsTelemetry, UpdateTelemetry, WantsGraphics (12), UpdateGraphics, 6 hardware, WantsScoring (20), UpdateScoring, StartSession, EndSession, telemetry/graphics/scoring V2 (24-26), RequestCommentary |
| Session, phase, clock, on track | FACT: ScoringInfoV2 has them, but the header says about once per second: good for checks, too slow as the clock |
| Pause flag, multiplayer flag, Direct3D device | FACT: **not** in the interface |
| Pause and resume | FACT (server): flag `0x8F5DC0`, set by `0x44E7B0` (object `0x8F5DAC`), sound `0x4DBFE0`/`0x4DC000` (driver `[0xA10028]`, methods `+0x14`/`+0x18`), multiplayer check `0x4AEDA0`. Same scheme as GTR2 |
| Sound thread | **CORRECTION: `0x4DE3F0` is the voice chat server** (`voicechat.cpp`), started only if "Enable Voice Chat Server" is on (`0x67DE10`). It is 0 here, so the thread should not exist. `0x4DE2C3` starts voice chat threads too |
| Other threads | `0x572440` is LIKELY the HotPacket network worker (GTR2: `0x620960`, runs offline too). The rest is web, file transfer, a dialog. Miles, driver and plugin threads: OPEN |
| Heap | FACT (server): one `HeapCreate` (`0x5A0FDD`); the runtime then always selects the Windows heap (`0xA4EB60` = 1), so the small-block heap is unused. Size and block count: OPEN |
| Static data | Steam program: `.data` `0x777000`, size `0x404004`. Runtime data, frame timers, keyboard state to leave out: OPEN |
| Sound driver, channels, streams | OPEN; same Miles library family as GTR2 |
| Packed replay | FACT (server): zlib 1.1.3 gzip writer, its 16 KB buffer comes from the C runtime allocator (`0x5608B8`). So the packer's state LIKELY goes back with the heap and only the file position needs care. OPEN until tried |
| Plugins with own state | RFETire, RFEWeather active (above). RFETrack loaded and enabled: LIKELY active. Their memory does not go back: tyre compounds, rain or grip could be wrong after a rewind. |

## Main risks, largest first
1. The Steam program does not get on with a mod or an RFE plugin.
2. RFE plugins hold race state outside the game's heap. First tests without them, or with dry weather and no tyre change.
3. An important function has no unique pattern.
4. Heap size with large mods; the GTR2 engine handled up to 827 MB in tests outside the game.

## Next steps, owner test after each
1. Back up, switch to the Steam program, normal race with the usual mods.
2. Logging-only plugin: state, clock, threads, heap, active plugins, results of the pattern search.
3. Rewind with the 0.6.0 engine, then sound, replay, large grid.

## Test drive 1 (2026-12-26, Steam program, owner: "all worked")
- FACT (live): solo test day, Toban Short, Formula BMW, about 3 minutes, clean exit, replay and results written. **No opponents, so gate 1 is only half met.**
- FACT (live): one start before it crashed in `SteamPlugin.dll`; it did not happen again. Cause OPEN.
- FACT (live): RFETire loaded but logged "Unknown Compound"; the same tyre file gave "Dry" with the 2007 program.
  It also happened once with the 2007 program, so whether the Steam program causes it is OPEN; a second session will tell.
- FACT: the game redid its video setup with the new program; check the graphics settings after switching.

## Test drive 2 (2026-12-26, Steam program)
- FACT (live): race over 2 laps with 24 cars, Formula BMW, Mills Metropark Short: all 24 finished normally, clean exit, replay saved, no new crash logged.
  **The game and this mod work.**
- FACT (live): the RFETire log of this race is empty. Earlier races with the 2007 program have a filled one, also with the same mod. With "Unknown Compound" in drive 1: LIKELY **RFETire does not work with the Steam program.**
- FACT: `rfeweather.ini`, which RFEWeather rewrote at a session change with the 2007 program, was not touched in either drive.
  LIKELY RFEWeather does not work either. RFETrack: OPEN.
- Gate 1 is met for the game, not for the RFE plugins. For the rewind this removes a risk (no plugin state left behind),
  but the owner loses their tyre and weather functions while using this program. Owner's decision.

## Logger run 1 (0.1.0, 2026-12-26, Steam program)
Race: Formula BMW, 24 cars, 2 laps, all finished; no crash, clean exit. The owner did not pause (race time and wall time agree).
| Tier | Finding |
|---|---|
| FACT (live) | The search works in the running Steam program: all four texts once, set pause `0x460BC0`, session test `0x492051`, multiplayer check `0x492020` (mode at `+0x162E0` of `*(0xB06F20 + 4)`, 0 offline), replay name `0x43F06E`, record to memory `0x8760D0`. 10 ms |
| FACT (live) | The pause toggle pattern did not fit, so sound and clocks were not looked for. Logger 0.2.0 goes through the callers of set pause instead |
| FACT (live) | Game heap handle `0xB79730`: 22 MB in 119,000 blocks before the plugin starts, 269-272 MB in 216,000-221,000 blocks while racing (GTR2: 417-827 MB, over 1.2 million). 2,530 MB address space free, largest piece 2,045 MB |
| FACT (live) | Per-frame question on one thread only, from `0x556900` (object `0xB2AE68`), 400-620 frames/s, longest frame while racing 9 ms |
| FACT (live) | Interface: session 7 = race, phases 2, 4, 5 (green at 10.0 s), 8. Scoring comes twice per second |
| FACT (live) | Threads of the game itself offline: `0x651380` from the start (LIKELY the network worker), `0x4B6E50` from driving on (OPEN; server and GTR2 have no named match yet). Others: RaceCast 5, sound 4, input, force feedback, AMD, Steam. No voice chat thread identified |
| FACT (live) | RFETire, RFETrack, RFEWeather are loaded, but the RFETire log is empty again and `rfeweather.ini` untouched |

`0x4B6E50` must be understood before a rewind: it starts with the drive.

## Logger run 2 (still 0.1.0, 2026-12-26)
Same mod, 24 cars, 2 laps, Lienz; all finished, clean exit, no crash. 0.2.0 was not installed yet, so pause, sound and clocks are still open.
FACT (live): same addresses, thread `0x4B6E50` and heap as in run 1 (271-279 MB, 220,000 blocks, at least 2,610 MB address space free).
Race time and wall time agree from green to the finish, so there was no pause in it.

## Logger run 3 (0.2.0, 2026-12-26, with pauses)
F3 Euroseries, 24 cars, 2 laps, Lienz; all finished, clean exit, no crash. Paused twice while green (6.5 s and 41 s).
| Tier | Finding |
|---|---|
| FACT (live) | Game object `0x779A08`: 10 callers of set pause name it, none names another. Session `+0xC`, phase `+0x10`, paused `+0x14`, as in the server. Session and phase match the interface (it follows up to 0.5 s later); paused goes 1 and 0 with both pauses |
| FACT (live) | Pause toggle: set pause called at `0x49208A`. After it the two sound functions `0x5697A0` (method +0x14) and `0x5697C0` (+0x18), driver pointer `0xB3B090`. LIKELY pause and resume, by the same order as in the server; not called by us yet |
| FACT (live) | Clocks in object `0x77A920`: `+0x84` stands still during a pause (31.363 for 37 s) and follows the interface clock; `+0x8C` keeps running. So game time and real time, as in the server |
| FACT (live) | The automatic naming of the two clocks failed (no pause test right after the sum), so the log says INCOMPLETE. The stopwatch was not found either: OPEN |
| FACT (live) | The game keeps drawing and asking the per-frame question while paused (740-850 frames/s); scoring stops |
| FACT (live) | Heap 218-230 MB in 386,000-391,000 blocks, at least 2,730 MB address space free |
| FACT (server) / LIKELY (game) | Sound driver layout differs from GTR2: channels at `+0x5C`, 0x14 bytes each, count at `+0x60`, a second list at `+0x20` (class table `0x617330`, methods `0x4DA430`, `0x4DA490`). The GTR2 offsets +0x48/+0x4C/+0x18 give nonsense in the game and must not be used |
| OPEN | Thread `0x4B6E50`. Largest mods not measured; all three races used small formula cars |

## Rewind 0.3.0 written (2026-12-26, outside the game only)
| Tier | Finding |
|---|---|
| FACT (file) | Import slots, class names (570) and C runtime data are readable in the Steam program: sound driver `0x7140A4`, sound `0x714008`, stream `0x714080`, renderer `0x735264`, FILE records `0x86B980` |
| FACT (server) | Stopwatches: two lists of 0x60-byte entries, found by one pattern with exactly two matches. Replay state `0x67DF7C`: compared with 2 at 52 places (next candidate 1), and also set to 1 next to the race clock; both ways agree |
| FACT (test) | Fake game, 3,000 to 400,000 blocks: all rewinds identical, nothing leaked; about 0.11 s per rewind with 400,000 blocks |
| Negative | The engine leaves memory alone that the C runtime points to. That kept the replay's write buffer from going back and damaged the replay in the test; its pointers are now put aside during the restore |
| Negative | `DirectInput8Create` refuses a handle that is not the running program; the keyboard hook failed until it used the right one |
| LIKELY | Thread `0x4B6E50` is force feedback or input: its code lies beside the input class and it starts with the wheel driver |
| OPEN | Everything in the real game; large mods |

## Run 4: first rewinds in the game (0.3.0, 2026-12-26)
Offline race, 129 s of race time. Owner: rewind worked, small stutters.
| Tier | Finding |
|---|---|
| FACT (live) | 5 rewinds, three of them in a row down to 70 s; no exception, no failed point, tracking missed nothing, no new crash in the Windows log. Each took 185-209 ms plus 78-98 ms of checking |
| FACT (live) | State `+4` is 5 on track. Sound driver, its 32 channels and 3 streams, replay state, stopwatches (3 and 3), replay file and Direct3D device all recognised |
| FACT (live) | 531,000-538,000 blocks, 390-401 MB, at least 2,249 MB address space free: larger than the logged races |
| FACT (live) | The program runs on one processor core, so there are no helpers for copying |
| FACT (live) | A point takes 2.3-5.7 ms, its whole frame 5.7-9.5 ms while the average is 1.9-2.9 ms. The longest other frame between points is mostly 8-12 ms; in the logged races without rewind (other mods) mostly 2-5 ms |
| FACT (test) | After Windows' list of written pages is reset, the first write to each page is slow: 1.5 ms for 3,200 pages, against 0.03 ms without a reset. 0.3.0 did two resets per point, each in one frame |
| FACT (test) | 0.3.1 resets once per point, a few regions per frame, and only reads at the point. Same amount of memory, one core: point 4.1 to 2.3 ms, longest frame before it 2.9 to 0.15 ms |
| CAUTION | During run 4 about 2,200 stuck processes of a faulty test script were holding some 15 GB of memory on the test PC. The frame times of this run may be worse because of that; compare only with a clean run |
| LIKELY | These resets caused part of the stutters; how much is OPEN because of the line above. The 0.3.1 log names the work done in the longest frame, so the next race can tell |
| FACT (live) | At the start: 296 ms when driving begins (the game itself had 292-297 ms there in two logged races) and 340 ms for the first copy, 2.5 s into the race clock, still on the grid |
