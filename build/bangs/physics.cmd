@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
if not exist build\bangs\p mkdir build\bangs\p
cl /nologo /std:c++17 /permissive- /EHsc /W3 /MT /O2 /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I src tests\physics_selftest.cpp build\bangs\stub.cpp src\GL.cpp src\InlineHook.cpp src\Log.cpp /Fe:build\bangs\p\p.exe /Fobuild\bangs\p\ /link opengl32.lib user32.lib gdi32.lib || exit /b 1
build\bangs\p\p.exe %1
