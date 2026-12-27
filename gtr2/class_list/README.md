# GTR2 class list 0.2.0 (experimental)

Shows every class (`GameData\SIM_*.gdb`) at once on the car class page, in groups. Click the class name to open the list, click a class
to select it, click outside or right-click to close it. The arrows work as before.
**Status: 0.2.0 works in GTR2 (2026-12-27): ten classes picked in one session, no crash, list written by the setup tool. Not tried in the
game: pages (needs more than about 150 classes), and a race in the same session.**
0.1.0 crashed on the car page: its draw hook left out the four pointers the game passes (method `+0x18` pops 16 bytes).

With more classes than fit (about 150) the list has pages: `Previous` and `Next` in its title line, or the mouse wheel.

## Setup tool
`GTR2ClassListSetup.exe` registers all classes and installs the plugin, which it carries inside. Keep it outside the game folder and run it
after a reinstall or after adding or removing mods. It asks for the game folder once; as arguments it takes a folder and `/quiet`.
- It writes `class_list.ini` beside itself (`.bak`: the one before) and copies it and `GTR2ClassList.dll` to `Plugins\`. Nothing else is changed.
- New classes get a group from their file name or class name (`g_rule`, `g_word` in `class_shared.h`), otherwise `OTHER`.
- To move or rename a class, edit the `class_list.ini` beside the tool (`file = GROUP | name`) and run it. Such changes are kept, also when
  the class is removed and comes back or the game is reinstalled.
- It says so if `GTR2.exe` is not the readable (Steam / "Digital") program; the plugin then stays off. It never replaces the program.
- The game itself always decides which classes exist. A class that is not registered yet is listed too, with a guessed group.

Loaded by GTR2's own plugin loader. To remove it, delete `GTR2ClassList.dll` and `class_list.ini` from `Plugins\`. Log: `Plugins\class_list_log.txt`.

## Addresses (base `0x400000`, read from the program; the plugin works with them in the game)
- Class selector `Options_SpinboxGDB`: method table `0x690584`; classes `+0x348` (count `0x60D710`, item n `0x4075E0`), index `+0x358`, last `+0x35C`.
- An arrow (`0x4A32A0`) changes the index, then calls `0x4A3170(1)` (use this class) and method `+0xB8` (show its name). The list does the same.
- Menu manager `*(0x94E624)`: mouse `+0x58`/`+0x5C` in 800 x 600 units; input `0x4E6900`, hit test `0x4E4BA0`, drawing `0x4E6DA0`.
- Text `0x4E6450`, text size `0x4E6390`, screen size `0x4E2880`.
- Hooked: nine methods of the selector, and the calls at `0x4E6E7C` (after the page is drawn) and `0x4E696A` (hit test).

## Tests (`build.bat`, output in `%TEMP%\gtr2-classlist`)
- `test_list.exe <test dll> <GTR2.exe> <GameData> <drawing.txt> [part parts]` maps the real program without starting it and clicks every class;
  0.4 s per class, so run parts side by side. Run with 123 classes, with a changed `class_list.ini`, and with 400 classes on 3 pages.
- `python tests\test_setup.py <build folder> <GTR2 folder>`: the setup tool on made-up game folders (reinstall, added and removed mods, own
  changes, plugin in use, wrong program). The real folder is only read.
