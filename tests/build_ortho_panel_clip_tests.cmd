@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
set "ROOT=%~dp0.."
if not exist "%ROOT%\build\ortho-panel-clip-tests" mkdir "%ROOT%\build\ortho-panel-clip-tests"
cl /nologo /std:c++17 /O2 /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I"%ROOT%\src" "%ROOT%\tests\ortho_panel_clip_test.cpp" /Fe"%ROOT%\build\ortho-panel-clip-tests\test.exe" /Fo"%ROOT%\build\ortho-panel-clip-tests\test.obj"
if errorlevel 1 exit /b 1
"%ROOT%\build\ortho-panel-clip-tests\test.exe"
exit /b %ERRORLEVEL%
