@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
set "ROOT=%~dp0.."
set "GAME=C:\Program Files (x86)\Steam\steamapps\common\Tomb Raider I-III Remastered"
if not exist "%ROOT%\build\test\water-splash" mkdir "%ROOT%\build\test\water-splash"
pushd "%ROOT%\build\test\water-splash"
cl /nologo /std:c++17 /O2 /Gy /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I "%ROOT%\src" "%ROOT%\tools\water_splash_test.cpp" "%ROOT%\src\InlineHook.cpp" /Fe:water_splash.exe /link /OPT:REF user32.lib
if errorlevel 1 exit /b 1
set "BAD="
.\water_splash.exe "%GAME%\1\tomb1.dll" 0x0033EA90 0x880a0
if errorlevel 1 set "BAD=1"
.\water_splash.exe "%GAME%\2\tomb2.dll" 0x0037CBB0 0xb2230
if errorlevel 1 set "BAD=1"
.\water_splash.exe "%GAME%\3\tomb3.dll" 0x003D6AD0 0x101320
if errorlevel 1 set "BAD=1"
if defined BAD exit /b 1
exit /b 0
