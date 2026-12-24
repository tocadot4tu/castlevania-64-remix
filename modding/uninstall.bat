@echo off
rem Restores the original zlib.dll. Mod folders in mods\ are left in place (they do nothing without the host).
setlocal
set "GAME=%~dp0.."
if not exist "%GAME%\zlib_orig.dll" ( echo Nothing to uninstall. & exit /b 0 )
copy /y "%GAME%\zlib_orig.dll" "%GAME%\zlib.dll" >nul || exit /b 1
del "%GAME%\zlib_orig.dll"
echo Original zlib.dll restored.
