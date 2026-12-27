@echo off
setlocal
cd /d "%~dp0"
set "PATH=C:\msys64\mingw32\bin;%PATH%"
set "OUT=%TEMP%\gtr2-classlist"
if not exist "%OUT%" mkdir "%OUT%"
set "FLAGS=-O2 -s -static -static-libgcc -Wall -Wextra -Werror -std=gnu11 -fno-strict-aliasing"
gcc -shared %FLAGS% -Wl,--kill-at -o "%OUT%\GTR2ClassList.dll" class_list.c || exit /b 1
gcc -shared %FLAGS% -DCL_TEST -Wl,--kill-at -o "%OUT%\GTR2ClassList_test.dll" class_list.c || exit /b 1
windres -I "%OUT%" setup.rc -o "%OUT%\setup_res.o" || exit /b 1
gcc %FLAGS% -o "%OUT%\GTR2ClassListSetup.exe" setup.c "%OUT%\setup_res.o" -lole32 || exit /b 1
gcc %FLAGS% -o "%OUT%\test_list.exe" tests\test_list.c || exit /b 1
echo built %OUT%
