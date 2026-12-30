@echo off
rem %1 test name (tests\%1.cpp), %2 root (. or build\either-hand\old), %3 label
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
set O=build\either-hand\out\%3-%1
if not exist %O% mkdir %O%
cl /nologo /std:c++17 /Od /Zi /Fd%O%\t.pdb /Gy /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I%2\src /Ithird_party\openvr\headers %2\tests\%1.cpp %2\src\InlineHook.cpp %2\src\Log.cpp build\either-hand\stubs.cpp /Fe%O%\t.exe /Fo%O%\ /link /DEBUG /INCREMENTAL:NO /OPT:REF user32.lib && %O%\t.exe "C:\Program Files (x86)\Steam\steamapps\common\Tomb Raider I-III Remastered"
