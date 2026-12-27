"""Runs GTR2ClassListSetup.exe on made-up game folders. test_setup.py <build folder> <GTR2 folder> (the real folder is only read)."""
import ctypes, os, pathlib, shutil, subprocess, sys, tempfile
build, real = map(pathlib.Path, sys.argv[1:3])
fails = 0
def check(ok, what):
    global fails
    if not ok: fails += 1
    print('ok  ' if ok else 'FAIL', what)
def run(*a, own):
    p = subprocess.run([own / 'GTR2ClassListSetup.exe', '/quiet', *map(str, a)], capture_output=True, stdin=subprocess.DEVNULL, timeout=20)
    return p.returncode, p.stdout.decode('cp1252')
def tree(d): return {str(p.relative_to(d)): p.read_bytes() for p in d.rglob('*') if p.is_file() and p.name != 'GTR2.exe'}
def section(ini, name):
    out, on = {}, False
    for l in ini.read_text('cp1252').splitlines():
        if l.startswith('['): on = l == f'[{name}]'
        elif on and '=' in l and not l.startswith(';'): k, v = l.split('=', 1); out[k.strip()] = v.split(';')[0].strip()
    return out
with tempfile.TemporaryDirectory() as t:
    t = pathlib.Path(t); own = t / 'tool'; own.mkdir(); shutil.copy(build / 'GTR2ClassListSetup.exe', own)
    g = t / "Game & Co's"; plug = g / 'Plugins'; ini = own / 'class_list.ini'; dll = (build / 'GTR2ClassList.dll').read_bytes()
    def fresh():
        if g.exists(): shutil.rmtree(g)
        (g / 'GameData').mkdir(parents=True); shutil.copy(real / 'GTR2.exe', g)
        for f in (real / 'GameData').iterdir():
            if f.suffix.lower() == '.gdb': shutil.copy(f, g / 'GameData')
    def cls(f, name): (g / 'GameData' / f).write_bytes(f'Game Name = {name}\r\n'.encode('cp1252'))
    want = sorted(f.name for f in (real / 'GameData').iterdir() if f.suffix.lower() == '.gdb' and f.name.upper().startswith(('SIM', '24H')))
    c, o = run(own=own); check(c == 1 and not ini.exists(), 'unknown folder: stops, writes nothing')
    c, o = run(t, own=own); check(c == 1 and 'No GTR2' in o, 'wrong folder is refused')
    fresh(); before = tree(g); c, o = run(g, own=own)
    check(c == 0 and f'{len(want)} classes registered' in o, f'first run registers all {len(want)} classes')
    check(sorted(section(ini, 'Classes'), key=str.lower) == sorted(want, key=str.lower), 'every class file is in the list')
    check((plug / 'GTR2ClassList.dll').read_bytes() == dll and (plug / 'class_list.ini').read_bytes() == ini.read_bytes(), 'plugin and list are in Plugins')
    after = tree(g); check(all(after.get(k) == v for k, v in before.items()) and len(after) == len(before) + 2, 'no other file in the game changed')
    a = ini.read_bytes(); c, o = run(own=own); check(c == 0 and 'up to date' in o and 'unchanged' in o and ini.read_bytes() == a, 'second run, folder remembered: nothing to do')
    cls('SIM_NewMod.gdb', 'Super Touring 2027'); cls('SIM_Odd.gdb', 'Zzyzx'); (g / 'GameData/SIM_Caterham.gdb').unlink(); (g / 'GameData/SIM_BTCC.gdb').unlink()
    c, o = run(own=own); s = section(ini, 'Classes')
    check('2 new, 0 back again, 2 removed' in o and s['SIM_NewMod.gdb'] == 'SUPER TOURING' and s['SIM_Odd.gdb'] == 'OTHER', 'added mods found and grouped, removed ones reported')
    check('SIM_BTCC.gdb' not in s and 'SIM_BTCC.gdb' in section(ini, 'Removed'), 'removed mods leave the list')
    x = ini.read_text('cp1252').replace('SIM_Odd.gdb = OTHER', 'SIM_Odd.gdb = MY MODS | Citro\u00ebn special').replace('SIM_BTCC.gdb = TOURING CARS', 'SIM_BTCC.gdb = MY MODS'); ini.write_text(x, 'cp1252')
    c, o = run(own=own); s = section(ini, 'Classes'); check(s['SIM_Odd.gdb'] == 'MY MODS | Citro\u00ebn special', 'own group and name are kept')
    check((plug / 'class_list.ini').read_bytes() == ini.read_bytes(), 'own edits reach the game')
    bak = own / 'class_list.ini.bak'; a = bak.read_bytes(); run(own=own); check(bak.read_bytes() == a, 'a run without changes keeps the backup')
    fresh(); cls('SIM_Odd.gdb', 'Zzyzx'); check(not plug.exists(), '(game reinstalled: Plugins is gone)')
    c, o = run(own=own); s = section(ini, 'Classes')
    check(c == 0 and 'installed' in o and (plug / 'GTR2ClassList.dll').read_bytes() == dll, 'after a reinstall the plugin is back')
    check(s['SIM_Odd.gdb'].startswith('MY MODS |') and s['SIM_BTCC.gdb'] == 'MY MODS' and '2 back again' in o, 'own groups survive the reinstall, also of a class that was away')
    (plug / 'GTR2ClassList.dll').write_bytes(b'old'); h = ctypes.windll.kernel32.CreateFileW(str(plug / 'GTR2ClassList.dll'), 0x80000000, 1, None, 3, 0, None)
    cls('SIM_Late.gdb', 'Late'); a = ini.read_bytes(); c, o = run(own=own); ctypes.windll.kernel32.CloseHandle(ctypes.c_void_p(h))
    check(c == 1 and 'Close GTR2' in o and ini.read_bytes() == a and not list(plug.glob('*.new')), 'plugin in use: says so, changes nothing')
    old = real / '_backup_before_rewind_2026-12-26/GTR2.exe'
    if old.exists(): shutil.copy(old, g / 'GTR2.exe'); c, o = run(own=own); check(c == 2 and 'DIGITAL' in o, 'the other GTR2.exe (NOCD): installs, and says that the plugin stays off')
    (g / 'GTR2.exe').write_bytes(b'MZ' + b'\xff' * 500); c, o = run(own=own); check(c == 2, 'damaged GTR2.exe: no crash')
    for f in (g / 'GameData').iterdir(): f.unlink()
    a = ini.read_bytes(); c, o = run(own=own); check(c == 1 and ini.read_bytes() == a, 'no classes at all: list is kept')
    # material for test_list: many classes, with the list read by the plugin
    big = build / 'big'; shutil.rmtree(big, ignore_errors=True); (big / 'GameData').mkdir(parents=True); shutil.copy(real / 'GTR2.exe', big)
    for i in range(400): (big / 'GameData' / f'SIM_{"ST_" if i % 3 else "Odd"}{i:03}.gdb').write_text(f'Game Name = Class {i:03}\n')
    own2 = t / 'tool2'; own2.mkdir(); shutil.copy(build / 'GTR2ClassListSetup.exe', own2); c, o = run(big, own=own2); check(c == 0 and '400 classes' in o, '400 classes')
print('FAILED' if fails else 'all checks passed', f'({fails} failures)'); sys.exit(fails != 0)
