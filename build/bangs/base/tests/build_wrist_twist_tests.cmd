@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0.."
if not exist build\wrist-check mkdir build\wrist-check
cl /nologo /std:c++17 /EHsc /O2 /W3 /DNOMINMAX /Isrc tests\wrist_twist_tests.cpp /Fobuild\wrist-check\ /Febuild\wrist-check\wrist.exe && build\wrist-check\wrist.exe
