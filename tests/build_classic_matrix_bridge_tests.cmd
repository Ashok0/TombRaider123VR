@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
set "ROOT=%~dp0.."
set "OUT=%ROOT%\build\classic-matrix-bridge-tests"
if not exist "%OUT%" mkdir "%OUT%"
ml64 /nologo /c /Fo"%OUT%\bridge.obj" "%ROOT%\src\ClassicItemMatrixBridge.asm"
if errorlevel 1 exit /b 1
ml64 /nologo /c /Fo"%OUT%\probe.obj" "%ROOT%\tests\classic_matrix_bridge_probe.asm"
if errorlevel 1 exit /b 1
cl /nologo /O2 /EHsc "%ROOT%\tests\classic_matrix_bridge_test.cpp" "%OUT%\bridge.obj" "%OUT%\probe.obj" /Fe"%OUT%\test.exe" /Fo"%OUT%\test.obj"
if errorlevel 1 exit /b 1
"%OUT%\test.exe"
exit /b %ERRORLEVEL%
