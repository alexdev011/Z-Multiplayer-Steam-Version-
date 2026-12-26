@echo off
setlocal
set "SRC=%~dp0"
set "PATH=C:\MinGW\bin;%PATH%"
set "TMPB=C:\MinGW\_zmp_tmp"

if exist "%TMPB%" rmdir /s /q "%TMPB%"
mkdir "%TMPB%" 2>nul
if not exist "%TMPB%" (
    set "TMPB=%TEMP%\z_mp_build"
    mkdir "%TEMP%\z_mp_build" 2>nul
)
cd /d "%TMPB%"

echo [1/4] Preparing resources...
if exist "%SRC%app.ico" (
    copy /y "%SRC%app.ico" "%TMPB%\app.ico" >nul
    echo 1 ICON "app.ico"> "%TMPB%\icon.rc"
    windres -O coff "%TMPB%\icon.rc" -o "%TMPB%\icon.o"
    if errorlevel 1 (
        echo Build failed: windres icon.rc
        pause
        exit /b 1
    )
    set "DLL_RES=%TMPB%\icon.o"
) else (
    set "DLL_RES="
)

echo [2/4] Building z_mp.dll...
g++ -m32 -O2 -shared "%SRC%z_mp.cpp" "%SRC%transport.cpp" "%SRC%overlay.cpp" %DLL_RES% -lws2_32 -luser32 -lgdi32 -lopengl32 -lwinmm -static-libgcc -static-libstdc++ -Wl,--kill-at -o "%TMPB%\z_mp.dll"
if errorlevel 1 (
    echo Build failed: z_mp.dll
    pause
    exit /b 1
)

if exist "C:\MinGW\bin\strip.exe" (
    strip --strip-all "%TMPB%\z_mp.dll"
)

echo [3/4] Packing single-file executable...
> "%TMPB%\embed.rc" (
    if exist "%TMPB%\app.ico" echo 1 ICON "app.ico"
    echo 100 RCDATA "z_mp.dll"
)
windres -O coff "%TMPB%\embed.rc" -o "%TMPB%\embed.o"
if errorlevel 1 (
    echo Build failed: windres embed.rc
    pause
    exit /b 1
)

gcc -m32 -O2 -mwindows "%SRC%z_launcher.c" "%TMPB%\embed.o" -luser32 -lgdi32 -lshell32 -ladvapi32 -static-libgcc -o "%SRC%Z_Multiplayer.exe"
if errorlevel 1 (
    echo Build failed: Z_Multiplayer.exe
    pause
    exit /b 1
)

if exist "C:\MinGW\bin\strip.exe" (
    strip --strip-all "%SRC%Z_Multiplayer.exe"
)

echo [4/4] Exporting release...
if exist "%SRC%release" rmdir /s /q "%SRC%release"
mkdir "%SRC%release"
copy /y "%SRC%Z_Multiplayer.exe" "%SRC%release\" >nul

rmdir /s /q "%TMPB%"

echo.
echo Done: %SRC%release\Z_Multiplayer.exe
pause
