@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
set "ROOT=%~dp0.."
if not exist "%ROOT%\build\wrist-hud-tests" mkdir "%ROOT%\build\wrist-hud-tests"
cl /nologo /std:c++17 /O2 /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I"%ROOT%\src" "%ROOT%\tests\wrist_hud_test.cpp" /Fe"%ROOT%\build\wrist-hud-tests\test.exe" /Fo"%ROOT%\build\wrist-hud-tests\test.obj"
if errorlevel 1 exit /b 1
"%ROOT%\build\wrist-hud-tests\test.exe"
exit /b %ERRORLEVEL%
