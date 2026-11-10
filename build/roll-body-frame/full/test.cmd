@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /O2 /Gy /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /Isrc /Ithird_party\openvr\headers tests\locomotion_selftest.cpp src\InlineHook.cpp src\Log.cpp /Febuild\roll-body-frame\full\locomotion_test.exe /Fobuild\roll-body-frame\full\ /link /OPT:REF user32.lib
if errorlevel 1 exit /b 1
build\roll-body-frame\full\locomotion_test.exe
