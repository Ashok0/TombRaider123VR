@echo off
rem %1 test, %2 root name, rest: src files
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
set O=%CD%\build\either-hand\out\own-%2-%1
set R=%CD%\build\either-hand\%2
if not exist %O% mkdir %O%
set F=
if not "%3"=="" set F=%F% %R%\src\%3.cpp
if not "%4"=="" set F=%F% %R%\src\%4.cpp
if not "%5"=="" set F=%F% %R%\src\%5.cpp
cl /nologo /std:c++17 /permissive- /EHsc /MT /O2 /Gy /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I%R%\src /Ithird_party\openvr\headers %R%\tests\%1.cpp %F% /Fe%O%\t.exe /Fo%O%\ /link /OPT:REF opengl32.lib user32.lib gdi32.lib || exit /b 9
cd /d %O% && t.exe
