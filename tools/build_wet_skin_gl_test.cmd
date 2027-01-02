@echo off
rem Builds and runs wet_skin_gl_test.cpp.  Usage: build_wet_skin_gl_test.cmd "path\to\game.exe" [out.bmp]
setlocal
for /f "delims=" %%i in ('dir /b /s "C:\Program Files\Microsoft Visual Studio\vcvars64.bat"') do set VC=%%i
call "%VC%" >nul
cd /d "%~dp0.."
if not exist build\wet-skin-gl mkdir build\wet-skin-gl
cl /nologo /std:c++17 /O2 /Gy /EHsc /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Isrc tools\wet_skin_gl_test.cpp src\GL.cpp /Febuild\wet-skin-gl\t.exe /Fobuild\wet-skin-gl\ /link /OPT:REF opengl32.lib user32.lib gdi32.lib > build\wet-skin-gl\build.log || (type build\wet-skin-gl\build.log & exit /b 1)
build\wet-skin-gl\t.exe %1 %2
