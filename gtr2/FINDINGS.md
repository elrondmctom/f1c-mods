# GTR2 findings

From building the rewind plugin, 2026-12-24 to 2026-12-26. Addresses are for the readable `GTR2.exe` (Steam code, linked
2012-11-10) at base `0x400000`; the program is loaded at a moving address, so add the offset.
Numbers for each run: [docs/rewind-investigation.md](docs/rewind-investigation.md).

Tiers: **FACT (live)** seen in the running game, **FACT (static)** read from the program, **FACT (tested)** shown by a test
program, **LIKELY** inferred, **DISPROVEN** tried and wrong.

## Engine
| Tier | Finding |
|---|---|
| FACT (live) | GTR2 loads `Plugins\*.dll` itself (`0x51E1C0`) and calls each plugin object's `+0x30` method once per frame on the game thread, after Present (`0x51DEB0`). No hook is needed for per-frame code. |
| FACT (live) | State `0x944608` (5 = on track), session `0x944610` (0 open practice, 6 race), phase `0x94467C` (2 grid, 4 countdown, 5 green, 8 over), paused `0x944684`, recorder `0xB697CC` (1 recording, 2 playback), clock `0xF3A458`. |
| FACT (live) | Practice is in phase 5 from the start, so phase 5 alone does not mean a race is green. After a finished race the clock jumps to about 108000. |
| FACT (live) | Pause as the pause key does it: `0x432900` (object `0x944608`), then sound pause `0x5480E0` or resume `0x548100` (object `0xB6A308`). |
| FACT (live) | Two other game threads run during an offline race: `0x620960` (network worker) and `0x6287C0` (random-number helper). In three short probes they wrote neither static data nor heap blocks. |
| FACT (live) | Restoring static data `0x6E0000`-`0xF40970` (without C runtime data `0x6FA830`-`0x6FBE80`) plus the private C runtime heap (`0xF4125C`) rewinds a race: 9 rewinds in three races, no exceptions, two races driven to the finish. |

## Memory
| Tier | Finding |
|---|---|
| FACT (live) | A race holds 417-827 MB in 1.2-1.6 million heap blocks (F1 Challenge: about 0.5 million) and makes 190,000-270,000 allocations per 5 s. About 20 MB really change in that time. |
| FACT (live) | A second full copy inside the process does not fit: with a 775 MB heap, free address space fell from 1327 to 115 MB within 25 s of green. |
| FACT (live) | Page-file sections (`CreateFileMapping` without a file) hold the copies outside the 4 GB; only small windows are mapped. |
| DISPROVEN | Mapping those windows again and again while the game waits. With about 700 MB free it cost 157-211 ms per point. A benchmark with 3 GB free had shown 29 ms: **test with as little free address space as the game has.** |
| FACT (live) | About 148 MB of the heap in 15 regions exist before plugins start, so `MEM_WRITE_WATCH` added later never covers them. |
| FACT (live) | Such regions can be replaced in the running game: hold the heap lock, stop all other threads, copy out, release, reserve at the same address with write watch, copy back. 15 of 15 regions, 0.9 s, no exceptions. |
| FACT (tested) | The Windows heap puts `PAGE_NOACCESS` guard pages between groups of small blocks. Whoever replaces regions must carry these over. |
| FACT (tested) | A page can be gone once its last block is freed. Copy only pages on which a tracked block still lives; the first version crashed in the tests. |
| FACT (tested) | A new block that is never written does not show in the write watch. A write that changes nothing (`lock or byte, 0`) marks its pages. |

## Making a save point cheap
| Version | Method | Frame with a point |
|---|---|---|
| 0.4.1 | compare and store while the game waits | about 170 ms or more |
| 0.5.0 | copy written pages, store over the next frames | 25-30 ms |
| 0.6.0 | older memory trackable, pages copied ahead in slices | 7-13 ms (others about 3 ms) |

The 0.6.0 race was smaller (417 MB) than the others (725-827 MB), so part of the last step may come from that.
Copying ahead is exact: ask for the written pages, copy them slowly, ask again at the point and copy only those written since.

## Direct3D, sound, files
| Tier | Finding |
|---|---|
| FACT (live) | GTR2 creates one vertex buffer per frame, at a single place (`0x60E97F`). References that `GTR2.exe` gives up are held back while a point needs them. Only its own calls may be counted: D3DX, driver and overlays do not go back in time. |
| FACT (tested) | Everything held back must be let go before a device reset, or the reset fails. |
| FACT (live) | Sound classes match F1 Challenge: driver `0x6FC038`, channels `+0x48`, count `+0x4C`, streams `+0x18`. Channels are emptied after a rewind, or old sounds go on. |
| FACT (static) | Miles calls the game's file functions from its own thread. Take the Miles lock before any lock of your own, or both can wait for each other. |
| FACT (live) | The replay is a plain file here (kind 0); flush at each point, seek back at a rewind (fseek `0x63CC5D`). |
| FACT (static) | Keyboard state (`0x949F4C`) and the frame stopwatches (`*(0xF3AE78)`, `+0x30`) must keep their present values, or time jumps. |

## Open
- 0.6.0 on a race with more than 700 MB heap.
- Whether the replay file plays correctly across a rewind.
- Contents of textures and vertex buffers do not go back, so skid marks may stay.
