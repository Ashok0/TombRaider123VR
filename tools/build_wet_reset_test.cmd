@echo off
rem Builds and runs wet_reset_test.cpp. Unused parts of the mod stay unresolved.
setlocal
for /f "delims=" %%i in ('dir /b /s "C:\Program Files\Microsoft Visual Studio\vcvars64.bat"') do set VC=%%i
call "%VC%" >nul
cd /d "%~dp0.."
if not exist build\wet-reset mkdir build\wet-reset
cl /nologo /std:c++17 /Od /Gy /EHsc /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Ithird_party\openvr\headers /Ithird_party\openxr\include /Ithird_party /Isrc tools\wet_reset_test.cpp src\GL.cpp /Febuild\wet-reset\t.exe /Fobuild\wet-reset\ /link /OPT:REF /FORCE:UNRESOLVED /INCREMENTAL:NO opengl32.lib user32.lib gdi32.lib > build\wet-reset\build.log
build\wet-reset\t.exe
