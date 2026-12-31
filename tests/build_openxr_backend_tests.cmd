@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 exit /b 1
set "XR_ROOT=%~dp0.."
set "XR_OUT=%~1"
if "%XR_OUT%"=="" set "XR_OUT=%XR_ROOT%\build\openxr-backend-test"
if not exist "%XR_OUT%" mkdir "%XR_OUT%"
set "XR_FLAGS=/nologo /std:c++17 /W3 /Od /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I"%XR_ROOT%\src" /I"%XR_ROOT%\third_party\openvr\headers" /I"%XR_ROOT%\third_party\openxr\include""
cl %XR_FLAGS% /LD "%XR_ROOT%\tests\openxr_mock_runtime.cpp" /Fe"%XR_OUT%\openxr_loader.dll" /Fo"%XR_OUT%\\"
if errorlevel 1 exit /b 1
cl %XR_FLAGS% "%XR_ROOT%\tests\openxr_backend_test.cpp" /Fe"%XR_OUT%\openxr_backend_test.exe" /Fo"%XR_OUT%\\"
if errorlevel 1 exit /b 1
"%XR_OUT%\openxr_backend_test.exe"
if errorlevel 1 exit /b 1
cl %XR_FLAGS% /Gy "%XR_ROOT%\tests\openxr_integration_test.cpp" "%XR_ROOT%\src\XrBackend.cpp" "%XR_ROOT%\src\Log.cpp" /Fe"%XR_OUT%\openxr_integration_test.exe" /Fo"%XR_OUT%\\" /link /OPT:REF
if errorlevel 1 exit /b 1
"%XR_OUT%\openxr_integration_test.exe"
if errorlevel 1 exit /b 1
if not exist "%XR_OUT%\vr" mkdir "%XR_OUT%\vr"
cl %XR_FLAGS% /LD "%XR_ROOT%\tests\openvr_mock.cpp" /Fe"%XR_OUT%\vr\openvr_api.dll" /Fo"%XR_OUT%\vr\\"
if errorlevel 1 exit /b 1
cl %XR_FLAGS% /Gy "%XR_ROOT%\tests\controller_switch_test.cpp" "%XR_ROOT%\src\XrBackend.cpp" "%XR_ROOT%\src\Log.cpp" /Fe"%XR_OUT%\vr\controller_switch_test.exe" /Fo"%XR_OUT%\vr\\" /link /OPT:REF user32.lib opengl32.lib
if errorlevel 1 exit /b 1
pushd "%XR_OUT%\vr"
.\controller_switch_test.exe
