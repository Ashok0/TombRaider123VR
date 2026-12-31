@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
if not exist build\bangs\t mkdir build\bangs\t
cl /nologo /std:c++17 /O2 /Gy /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /Isrc tests\bang_physics_test.cpp src\GL.cpp /Febuild\bangs\t\bangs.exe /Fobuild\bangs\t\ /link /OPT:REF user32.lib gdi32.lib opengl32.lib || exit /b 1
build\bangs\t\bangs.exe "PDB\tomb123.exe" build\bangs\meshes.bin build\bangs\poses.bin
