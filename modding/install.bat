@echo off
rem Installs the CV64 mod host and mods from modding\out into the game folder (one level up).
rem An existing mods\<name>\mod.ini in the game folder is kept, so your settings survive updates.
setlocal
set "ROOT=%~dp0"
set "GAME=%ROOT%.."
if not exist "%ROOT%out\zlib.dll" ( echo Run build.bat first. & exit /b 1 )
if not exist "%GAME%\zlib_orig.dll" (
    copy /y "%GAME%\zlib.dll" "%GAME%\zlib_orig.dll" >nul || exit /b 1
    echo Original zlib.dll saved as zlib_orig.dll
)
copy /y "%ROOT%out\zlib.dll" "%GAME%\zlib.dll" >nul || exit /b 1
copy /y "%ROOT%out\Castlevania64_Launcher.exe" "%GAME%\" >nul || exit /b 1
for /d %%M in ("%ROOT%out\mods\*") do (
    if not exist "%GAME%\mods\%%~nxM" mkdir "%GAME%\mods\%%~nxM"
    copy /y "%%M\%%~nxM.dll" "%GAME%\mods\%%~nxM\" >nul || exit /b 1
    if exist "%ROOT%mods\%%~nxM\*.dat" copy /y "%ROOT%mods\%%~nxM\*.dat" "%GAME%\mods\%%~nxM\" >nul
    if exist "%ROOT%mods\%%~nxM\icones" xcopy /y /i /q "%ROOT%mods\%%~nxM\icones" "%GAME%\mods\%%~nxM\icones" >nul
    if not exist "%GAME%\mods\%%~nxM\mod.ini" copy /y "%%M\mod.ini" "%GAME%\mods\%%~nxM\" >nul
)
echo Mod host and mods installed.
