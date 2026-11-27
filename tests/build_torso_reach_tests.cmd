@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
set "ROOT=%~dp0.."
if not exist "%ROOT%\build\test\torso-reach" mkdir "%ROOT%\build\test\torso-reach"
pushd "%ROOT%\build\test\torso-reach"
cl /nologo /O2 /std:c++17 /EHsc /I "%ROOT%\src" "%ROOT%\tests\torso_reach_tests.cpp" /Fe:math.exe
if errorlevel 1 goto failed
math.exe
if errorlevel 1 goto failed
cl /nologo /std:c++17 /Od /Gy /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I "%ROOT%\src" /I "%ROOT%\third_party\openvr\headers" "%ROOT%\tests\torso_reach_integration_test.cpp" "%ROOT%\src\InlineHook.cpp" "%ROOT%\src\Log.cpp" /Fe:production.exe /link /OPT:REF user32.lib
if errorlevel 1 goto failed
production.exe
set RC=%ERRORLEVEL%
popd
exit /b %RC%
:failed
popd
exit /b 1
