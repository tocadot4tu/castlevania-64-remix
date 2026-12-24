@echo off
rem Builds the CV64 mod host (proxy zlib.dll) and every mod in mods\<name>\<name>.cpp into modding\out
setlocal
set "VSDIR=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "ROOT=%~dp0"
set "OUT=%ROOT%out"
if not exist "%OUT%\obj" mkdir "%OUT%\obj"

set CFLAGS=/nologo /O2 /MT /EHsc /W3 /std:c++17 /DNDEBUG /utf-8

cl %CFLAGS% /Fo"%OUT%\obj\\" "%ROOT%host\cv64_modhost.cpp" /LD /Fe"%OUT%\zlib.dll" /link /IMPLIB:"%OUT%\obj\zlib_proxy.lib" || exit /b 1

for /d %%M in ("%ROOT%mods\*") do (
    if not exist "%OUT%\mods\%%~nxM" mkdir "%OUT%\mods\%%~nxM"
    cl %CFLAGS% /Fo"%OUT%\obj\\" "%%M\%%~nxM.cpp" /LD /Fe"%OUT%\mods\%%~nxM\%%~nxM.dll" /link /IMPLIB:"%OUT%\obj\%%~nxM.lib" || exit /b 1
    copy /y "%%M\mod.ini" "%OUT%\mods\%%~nxM\mod.ini" >nul
)

"%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:anycpu /codepage:65001 /win32icon:"%ROOT%..\assets\castlevania64_remix.ico" /out:"%OUT%\Castlevania64_Launcher.exe" "%ROOT%launcher\launcher.cs" || exit /b 1

echo BUILD OK
