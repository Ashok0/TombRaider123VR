@echo off
rem Builds and runs blood_gl_test.cpp. Only the decal renderer runs; the rest of
rem the mod it links against is never called, so unresolved parts are allowed.
setlocal
for /f "delims=" %%i in ('dir /b /s "C:\Program Files\Microsoft Visual Studio\vcvars64.bat"') do set VC=%%i
call "%VC%" >nul
cd /d "%~dp0.."
if not exist build\blood-gl mkdir build\blood-gl
cl /nologo /std:c++17 /O2 /Gy /EHsc /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Ithird_party\openvr\headers /Ithird_party /Isrc tools\blood_gl_test.cpp src\GL.cpp /Febuild\blood-gl\t.exe /Fobuild\blood-gl\ /link /OPT:REF /FORCE:UNRESOLVED /INCREMENTAL:NO opengl32.lib user32.lib gdi32.lib > build\blood-gl\build.log
build\blood-gl\t.exe %1
