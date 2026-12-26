# rFactor rewind 0.3.1

Ctrl+Shift+R jumps an offline race back about 5 seconds and waits paused; press again to go further back, up to about 30 seconds.
**0.3.0 ran a race in rFactor with 5 rewinds (run 4 in `../docs/rewind-feasibility.md`), with small stutters. 0.3.1 is meant to reduce them; tested outside the game only.** Only for the Steam program (linked 2015-02-28, checked by link time and size).

- `rf_rewind.c`: port of `gtr2/race_rewind/gtr2_rewind.c`. The engine (`snap_core`, `page_track`) is used from there unchanged.
- `find_code.c`: finds the game's functions in the running program. If anything needed is missing, nothing is hooked.
- Settings: optional `Plugins\rewind.ini`, as in GTR2; `PointsKept` is 6 here (every 5 s). Log: `Plugins\rewind_log.txt`.
- The rewind and the logger use the same log file: never install both.

## Differences from GTR2
| Topic | Here |
|---|---|
| Fixed places | Imports, class tables and C runtime data are read from the readable parts of the program file and checked at start |
| Direct3D device | From the game's D3DX calls, otherwise from its renderer object |
| Sound | Own offsets: channels `+0x5C`, count `+0x60`, streams `+0x20`; a stream that ended meanwhile is stopped through its class |
| Replay file | No game function used: position and length of files open for writing are kept with each point, together with the runtime's FILE records |
| R key | Hidden from the game while Ctrl+Shift is held (R can be Instant Replay) |
| Leaving the car | Ends the history; it starts again on the next drive |

## Not known yet
- Large mods: the biggest race so far had 535,000 blocks and 400 MB.
- Stopwatch and replay after a rewind: the log shows no problem; the replay itself was not checked.
- Thread `0x4B6E50` (LIKELY force feedback or input) is held during a restore; no trouble seen in run 4.
- The game's key state buffer lies outside its fixed memory ("not seen"), so it is not kept from the present. No stuck key reported.

## Tests (`build.bat`, output in `%TEMP%\rfactor-rewind`)
- `test_rewind`: a fake game with the live addresses, real replay file, mutexes, sound objects and a second thread. After every rewind the
  memory is compared and the race is played again; all must be identical.
- `test_d3d`: the real Direct3D 9 driver and DirectInput. That R is really hidden is not tested, only that input works through the hook.
- `test_loader`: the search in the readable server, in six damaged copies, in the encrypted program and in an unknown one.

---

# The logger 0.2.0 (`rewind_log.c`)

Reads game state and writes a log. It cannot rewind and changes nothing in the game. Only for the Steam program (linked 2015-02-28,
checked by link time and size); with any other program it stays off. **0.1.0 ran a full race in rFactor; 0.2.0 ran one with two pauses (run 3 in `../docs/rewind-feasibility.md`).**

### What it does
- `find_code.c` searches the running program for the functions a rewind needs. Patterns come from the readable dedicated server and are tied to
  texts that occur once ("PAUSED") or to each other. **If any cross-check fails, none of the addresses are used.** It keeps addresses and
  counts only: no code is saved, and nothing is unpacked or altered.
- Game thread: counts frames in the per-frame question "do you want graphics data?" and copies a few scoring values about once per second.
- Helper thread: writes state changes (from memory and from the interface, side by side), clocks, frame times, threads, memory, heap blocks.
- The heap is counted at start, at green, 60 s later and at the end; each count holds the game up for a moment.

Log: `Plugins\rewind_log.txt`, the one before as `rewind_log_prev.txt`. It holds no player name.

### What the next run must answer (with one pause)
- Sound driver, pause flag and clocks in the Steam program; do memory and interface agree on session, phase and clock?
- Do the sound driver fields known from GTR2 make sense here?
- Answered by run 1 (see `../docs/rewind-feasibility.md`): per-frame call, thread, heap size, threads.

### Tests (`build.bat`, output in `%TEMP%\rfactor-rewind`)
`test_loader.exe` plays the game's plugin loader. The program file is only laid out as data, never run.
- `server`: all known addresses found in the readable server, then a fake race. One search takes about 12 ms.
- `damaged 1..6`: changed code, a function present twice, a missing text, wrong objects: unclear addresses are never used.
- `closed`: Steam program as on disk (encrypted): finds nothing, stays harmless. `other`: unknown program: stays off.

These show that the search works on the server's code. Whether it fits the Steam program shows only in the game.
