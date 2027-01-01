@echo off
rem Builds and runs footprint_gl_test.cpp. Only the decal renderer runs; the rest of
rem the mod it links against is never called, so unresolved parts are allowed.
setlocal
for /f "delims=" %%i in ('dir /b /s "C:\Program Files\Microsoft Visual Studio\vcvars64.bat"') do set VC=%%i
call "%VC%" >nul
cd /d "%~dp0.."
if not exist build\footprints mkdir build\footprints
cl /nologo /std:c++17 /O2 /Gy /EHsc /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Ithird_party\openvr\headers /Ithird_party /Isrc tools\footprint_gl_test.cpp src\GL.cpp /Febuild\footprints\t.exe /Fobuild\footprints\ /link /OPT:REF /FORCE:UNRESOLVED /INCREMENTAL:NO opengl32.lib user32.lib gdi32.lib > build\footprints\build.log
build\footprints\t.exe %1

cl /nologo /std:c++17 /EHsc /W4 tools\footprint_tests.cpp /Febuild\footprints\u.exe /Fobuild\footprints\u.obj && build\footprints\u.exe
