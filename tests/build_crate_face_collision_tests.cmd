@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
set "ROOT=%~dp0.."
if not exist "%ROOT%\build\test\crate-face-collision" mkdir "%ROOT%\build\test\crate-face-collision"
pushd "%ROOT%\build\test\crate-face-collision"
cl /nologo /std:c++17 /Od /Gy /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I "%ROOT%\src" /I "%ROOT%\third_party\openvr\headers" "%ROOT%\tests\crate_face_collision_test.cpp" "%ROOT%\src\InlineHook.cpp" "%ROOT%\src\Log.cpp" /Fe:faces.exe /link /OPT:REF user32.lib
if errorlevel 1 goto failed
faces.exe
set RC=%ERRORLEVEL%
popd
exit /b %RC%
:failed
popd
exit /b 1
