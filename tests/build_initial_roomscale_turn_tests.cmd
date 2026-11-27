@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
if not exist build\initial-roomscale-turn-tests mkdir build\initial-roomscale-turn-tests
cl /nologo /std:c++17 /O2 /EHsc /Isrc tests\initial_roomscale_turn_tests.cpp /Febuild\initial-roomscale-turn-tests\test.exe /Fobuild\initial-roomscale-turn-tests\test.obj
if errorlevel 1 exit /b 1
build\initial-roomscale-turn-tests\test.exe
exit /b %ERRORLEVEL%
