# GTR2 class list 0.1.1 (experimental)

Shows every class (`GameData\SIM_*.gdb`) at once on the car class page, in groups. Click the class name to open the list, click a class
to select it, click outside or right-click to close it. The arrows work as before.
**Status: works in GTR2 (2026-12-27): six classes picked from the list in one session, no crash. No race was driven in that session.**
0.1.0 crashed on the car page: its draw hook left out the four pointers the game passes (method `+0x18` pops 16 bytes).

Loaded by GTR2's own plugin loader: copy `GTR2ClassList.dll` to `Plugins\`; delete it to remove it. Only the readable `GTR2.exe`
(Steam / "Digital"); it stays off if code bytes differ. Changes nothing on disk except its log, `Plugins\class_list_log.txt`.
Groups and clearer names: tables `g_rule` and `g_clearer` in `class_list.c`.

## Addresses (base `0x400000`, read from the program; the plugin works with them in the game)
- Class selector `Options_SpinboxGDB`: method table `0x690584`; classes `+0x348` (count `0x60D710`, item n `0x4075E0`), index `+0x358`, last `+0x35C`.
- An arrow (`0x4A32A0`) changes the index, then calls `0x4A3170(1)` (use this class) and method `+0xB8` (show its name). The list does the same.
- Menu manager `*(0x94E624)`: mouse `+0x58`/`+0x5C` in 800 x 600 units; input `0x4E6900`, hit test `0x4E4BA0`, drawing `0x4E6DA0`.
- Text `0x4E6450`, text size `0x4E6390`, screen size `0x4E2880`.
- Hooked: seven methods of the selector, and the calls at `0x4E6E7C` (after the page is drawn) and `0x4E696A` (hit test).

## Test (`build.bat`, output in `%TEMP%\gtr2-classlist`)
`test_list.exe <test dll> <GTR2.exe> <GameData> <drawing.txt> [part parts]` maps the real program without starting it and clicks every class.
