@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
set "ROOT=%~dp0.."
if not exist "%ROOT%\build\test\nov27-port" mkdir "%ROOT%\build\test\nov27-port"
pushd "%ROOT%\build\test\nov27-port"
for %%T in (standing_neck_clearance_tests jump_body_blend_test physical_turn_centering_test) do (
 cl /nologo /O2 /std:c++17 /EHsc /I "%ROOT%\src" "%ROOT%\tests\%%T.cpp" /Fe:%%T.exe
 if errorlevel 1 goto failed
 %%T.exe
 if errorlevel 1 goto failed
)
cl /nologo /O2 /std:c++17 /Gy /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I "%ROOT%\src" /I "%ROOT%\third_party\openvr\headers" "%ROOT%\tests\nov27_port_integration_test.cpp" "%ROOT%\src\InlineHook.cpp" "%ROOT%\src\Log.cpp" /Fe:production.exe /link /OPT:REF user32.lib
if errorlevel 1 goto failed
production.exe
set RC=%ERRORLEVEL%
popd
exit /b %RC%
:failed
popd
exit /b 1
