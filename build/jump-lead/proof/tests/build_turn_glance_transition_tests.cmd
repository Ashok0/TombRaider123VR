@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
set "ROOT=%~dp0.."
set "OUT=%ROOT%\build\turn-glance-transition-tests"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /O2 /std:c++17 /EHsc /I"%ROOT%\src" "%~dp0turn_glance_transition_tests.cpp" /Fe"%OUT%\test.exe" /Fo"%OUT%\test.obj"
if errorlevel 1 exit /b 1
"%OUT%\test.exe" "%~dp0turn_glance_transition_capture.log"
exit /b %ERRORLEVEL%
