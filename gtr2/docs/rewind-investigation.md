# Race Rewind for GTR2 (HQ mod pack): investigation record

2026-12-24, extended 2026-12-26 (program origin, clock, pause, phase, session). The first part is from files only;
the live runs follow in order. "OPEN" in the early tables is the state of that day: later runs and `../FINDINGS.md` count.
**Result: works in the game (0.6.0, run 7), on condition that the pack's "Digital" program is used.** The packed one is not supported.

Labels: **FACT** = read from files. **LIKELY** = read from code, not seen running. **OPEN** = needs a live test.

## Which program
| File | SHA-256 starts | State |
|---|---|---|
| the pack's other `GTR2.exe` | `deab4c12d1acfcd1` | packed, imports hidden. Not unpacked, not analysed |
| `_OPTIONS_\i-Binaries\Binary-DIGITAL\GTR2.exe` | `920e932803327540` | readable, linked 2012-11-10, LAA set, ASLR flag + relocations |
| `GTR2Dedicated.exe` | `37be4a62aa61e48d` | readable, linked 5 min after the packed one; no plugin strings found |

- FACT: Digital is the Steam `GTR2.exe` (`0d355d96975d1748`) with 39 bytes changed: LAA flag, header checksum,
  "PORSCHE"/"FERRARI"/"Porsche"/"Ferrari" replaced by x, "TestDay" -> "Race", one letter D -> d. The code
  section is identical, so all Steam addresses in the handover are valid for Digital.
- Pack's setup notes: XD and GTR2MapPlugin do not work with Digital; CrewChief does;
  menu pictures need CrewChief.
- 12 of 12 handover code addresses checked match in Digital.

## Checklist (Digital, base 0x400000; add the load offset, ASLR)
| Item | Finding |
|---|---|
| Main loop | FACT: `0x4336F0`, loop `0x433700`-`0x43390D`, a flat list of subsystem calls |
| Hook point | FACT: no hook needed, `0x51DEB0` asks each plugin object (`+0x30`) once per frame. Alternative: loop end `0x433901`, after the plugin manager calls (`0x51D6C0`, `0x51D7C0`, `0x51DEB0`, `0x51DF40`, object `0x956960`) |
| Loading a DLL | FACT: built-in loader `0x51E1C0` loads `Plugins\*.dll` and calls `GetPluginName`, `GetPluginVersion`, `GetPluginObjectInfo` |
| Heap | FACT: one private C runtime heap, handle `0xF4125C`. `GTR2.exe` does not import `VirtualAlloc`. Net.dll/MFC71, D3DX9 and Direct3D allocate elsewhere |
| Static data | FACT: `.data` `0x6E0000`-`0xF42928`; parts to leave out OPEN |
| Threads | FACT: 4 `CreateThread` sites. `0x4844A0` lobby login; `0x48ABF0` dialog window; `0x6287C0` random-number helper that waits on events; `0x620960` network worker (HotPacket) |
| Network worker offline | FACT (live 2026-12-26): the thread `0x620960` **does exist offline**, with multiplayer mode 0 (`+0x1BAB4` of the object behind `0x94D118`). What it writes offline is OPEN; it must be held during a save point. The random-number helper `0x6287C0` runs too |
| Game state | FACT: `0x944608`, set to 5 by the main loop |
| Session type | FACT: `0x944610`; name table at `0x433AB0`: 0 open practice, 1-2 practice, 3-4 qualifying, 5 warmup, **6 = race** (F1C: 7) |
| Clock | FACT (`0x59F3A0`): `0xF3A458` game clock, `0xF3A460` clock that also runs in pause, `0xF3A448` real frame time, `0xF3A450` game frame time, `0xF3A440` frame counter, `0x6EBB88` time factor |
| Race phase | FACT: `0x94467C`, setter `0x433CC0`. The plugin manager copies it into the scoring data (`0x51D80A`). Seen live: 2 = grid (paused), 4 = countdown, 5 = green, 8 = over |
| Pause and resume | FACT: byte `0x944684`; while set, the game frame time is 0. Setter `0x432900` (object `0x944608`, one argument), called from about 20 places. OPEN: whether it also silences sound |
| Sound | FACT: same class family (`beepSoundMiles` vtable `0x66C47C`, `beepStreamMiles` `0x66C4DC`). Channel table and stream state field OPEN |
| Replay | LIKELY file-based: `__new.tmp`. Recorder state `0xB697CC` (1 = recording, 2 = playback); file object at `+0x6F4` of the recorder, own C++ class. Recording skips paused frames. Flush and seek functions OPEN |
| Direct3D objects changed while racing | OPEN; device FACT: `*(*(0xF3C7F4) + 0x254C)`. Counted by RewindPoints 0.2.0 |
| Memory and time per point | OPEN. LAA gives 4 GB address space |
| Keys | FACT: owner's profile has Instant Replay on R (scan code 19). Hiding R while Ctrl+Shift is held: function OPEN |

## Live run 1 (2026-12-26, logger 0.1.0, A1-Ring, open practice, 0 opponents, about 100 s)
- Plugin loads, runs and unloads cleanly. Program loaded at `0x130000`, so addresses do move.
- Confirmed live: state 5 on track, session 0 = open practice, recorder 1 = recording / 2 = playback, game clock
  stops while paused, `0xF3A460` runs on. Instant Replay sets paused = 1 and recorder = 2 by itself.
- Practice is in phase 5 from the start, so phase 5 alone does not mean "race is green".
- Results files: Digital names open practice "Race" (the changed "TestDay" text), so the file name does not tell the session.
- Game heap 184-191 MB used, 226 MB committed, one car. Process private memory 953-970 MB: most of it is
  outside the game heap. Free address space about 2700 MB, largest piece 2037 MB.
- 565-870 frames/s; no freeze of 0.2 s or more while driving.
- Not covered: race start and end, full grid, normal pause, session 6, phase 8, heap block count (see run 2).

## Live run 2 (2026-12-26, logger 0.1.0, race, 24 cars in the results file)
- Session 6 = race confirmed. Order: phase 2 (grid, paused, clock 0), 4 at clock 1.9, 5 at 11.2 (green), 8 at 334.5 (over).
- Normal pause: paused 1, recorder stays 1. Instant Replay: paused 1, recorder 2.
- After leaving the finished race the clock jumped from 363 to 108029: stop saving at phase 8, as in F1C.
- Game heap 440 MB used / 485 MB committed at green, 444 / 493 at the end. **1.32-1.34 million blocks** (F1C: about
  0.5 million), 37 over 508 KB, largest 27.5 MB. Listing them all took 40-42 ms.
- Process private memory 1336-1403 MB, free address space at least 2254 MB, largest piece 2037 MB.
- 360-470 frames/s while racing, no freeze of 0.2 s or more. Threads 0x620960 and 0x6287C0 present throughout.
- The logger started about 50 s before the track loaded, so write tracking can be set up before the big allocations.

## Engine estimate for that size (bench outside the game, 1.323 million blocks, about 430 MB, made-up changes)
| | Per point | Notes |
|---|---|---|
| 6 helpers, full compare | 28.6 ms | |
| 6 helpers, page tracking | 8.9 ms | cost of asking Windows for changed pages not included |
| no helpers, page tracking | 29.2 ms | |

Registering all blocks plus the first copy: about 0.35-0.4 s, to be done on the grid (phase 2, paused).
Rewind about 0.1 s. Engine memory about 520 MB plus undo data: expected total about 2 GB of 4 GB.

## Live run 3 (2026-12-26, RewindPoints 0.2.0, race; other track, heap 624 MB)
- 57 points, none failed, no crash; owner: "looked and felt fine". Page tracking: 0 missed in all 9 checks.
- **Cost 43-56 ms per point**, not the 6-9 ms of the bench. The bench was too kind: the real race changes 12-20 MB and
  makes 176,000-248,000 allocations per 5 s (test: about 0.7 MB and 6,000). First copy 391 ms.
- Other frames: average 2.9 ms; the longest between two points is typically 12 ms.
- **Memory is tight:** free address space 1643 MB before the first copy, 374 MB at the lowest. The undo limit of 300 MB was
  reached after about 19 points; up to about 900,000 freed blocks held back. Keep fewer points.
- Other threads wrote nothing in three probes (100, 30, 30 ms): no static data, no heap blocks, no allocations. Three short
  samples, no proof for the whole race.
- **Direct3D: 99,489 vertex buffers created** between green and race over, one per frame (ratio 0.98-1.00 once it starts), and
  86 textures, 69 of them in the first 15 s. Free memory stays level, so the buffers are released again. Creator, lifetime and
  whether game memory still points to one at the end of a frame: OPEN. This decides whether a rewind is safe.
  GTR2.exe itself has one creation site (`0x60E97F`, function `0x60E930`); whether it is the one is not known.

## Rewind 0.3.0 (2026-12-26): addresses found for it
All FACT (read from code) unless marked.
| What | Where |
|---|---|
| Pause key | `0x59DCF0`: `0x432900`(object `0x944608`, on), then sound pause `0x5480E0` / resume `0x548100` (object `0xB6A308`). Owner: sounds stop and resume with the pause |
| Sound driver | static object `0x6FC038`, table `0x66C504`; channels `+0x48`, count `+0x4C`, 20 bytes each, sample `+0x10`; stream list `+0x18` |
| Sound, stream | stop `0x40AAA0`, channel pointer `+0x58`; stream handle `+0xC`, state `+0x4C`, set state `0x40B3E0`. Same layout as F1C |
| Replay file | recorders `*(0xB697D4)`, `*(0xB697F4)`; file object `+0x6F4` (table `0x6AE434`): file `+4`, kind `+0x14` (0 plain, 5 memory, else packed) |
| C runtime | data `0x6FA830`-`0x6FBE80` and `0xF40970`-`0xF42928`; fseek `0x63CC5D`, _lseek `0x647D82` |
| Stopwatches | `*(0xF3AE78)`, `*(0x6F9C98)` entries of 0x60 bytes, last reading `+0x30` |
| Keyboard | device `*(0x949BD0)`, read by `0x461350`; buffered key state `0x949F4C` |
| Random-number helper `0x6287C0` | only answers inside `0x6289A0`/`0x628AA0`, idle otherwise: harmless for a rewind |
| Direct3D | Present through the device (`0x613762`); D3DX only for textures, no meshes, effects or fonts |

## Live run 4 (2026-12-26, rewind 0.3.0, race on a larger track): no rewind possible
- Owner: Ctrl+Shift+R did nothing. Cause: heap 775 MB in 1.55 million blocks; the first copy took free address space from 1327 to 383 MB,
  115 MB were left 25 s after green, the 8th point failed and saving switched itself off without a message.
- Everything else worked: keyboard hook, 17 Direct3D classes, plain replay file (kind 0), 0 exceptions.
- **The vertex buffer per frame is created by GTR2.exe itself** (`0x60E97F`, return `0x60E981`), so its reference is tracked. OPEN question closed.
- 0.4.0 keeps the copy and the undo records outside the 4 GB (about 80 MB inside for the same size) and always answers the key.

## Live run 5 (2026-12-26, rewind 0.4.1): the first rewind works, points stutter
- One rewind, 39.23 s -> 32.64 s: 0 missed, 352 ms, then more than 1000 frames and 10 more points without trouble. No exceptions.
- Owner: stutters. Every point took 157-211 ms. Free address space fell to about 700 MB, where the engine stopped keeping its windows open
  and mapped them again thousands of times. Heap: 827 MB, 1.59 million blocks; about 4,300 pages (17 MB) written per point.
- 0.5.0: a point only copies those pages; sorting them in is spread over the next frames. Block lists get their full size at the start.

## Live run 6 (2026-12-26, rewind 0.5.0): 4 rewinds work, small stutter left
- Rewinds 38.94 -> 34.82 -> 29.82 s (two in a row), 55.91 -> 49.82 s and one later: 0 missed each, 350-410 ms, race finished, 0 exceptions.
- Points took 19-24 ms, the frame with the point 25-30 ms (others about 3 ms). Each copied about 245 MB for 20 MB of real change:
  at least 146 MB of the heap was never trackable (most likely reserved before the plugin starts), the rest is pages touched by the
  many small allocations.
- 0.6.0 makes the older memory trackable at the start of the race and copies touched pages ahead of the point.

## Live run 7 (2026-12-26, rewind 0.6.0): works, stutter practically gone
- `tr_adopt`: 15 of 15 regions, 148.4 MB, 0.9 s on the grid. That confirms the untracked 146 MB of run 6. Untracked now: 52 KB.
- 40 points: 3-5 ms each, whole frame 7-13 ms (run 6: 25-30, run 5: about 170). Between points the longest frame is usually 6-7 ms.
- 4 rewinds (two in a row once): 0 missed each, 0.3 s; race finished, 0 exceptions. Owner: "works better now".
- This race was smaller (417 MB, 1.2 million blocks) than runs 4-6 (725-827 MB). Open: the same on a large one.

## Main risks
1. Direct3D 9 / D3DX objects created or released between a point and a rewind. Confirmed to happen (run 3).
2. Block count (1.3 million) makes each point slower than in F1C. Larger tracks may need more memory than run 2.
3. A plugin DLL may load after the heap already holds data, so write tracking could miss memory (F1C lesson 8).

## State
0.3.0 ran out of memory (run 4); 0.4.1 rewound correctly but stuttered (run 5); 0.5.0 left a small stutter (run 6);
0.6.0 works, 7-13 ms per point frame (run 7). Open: a race with more than 700 MB heap.
