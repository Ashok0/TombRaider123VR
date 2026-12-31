@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
msbuild TombRaiderVR.vcxproj /nologo /m /v:m /p:Configuration=Release /p:Platform=x64 /p:DeployToGame=false /p:OutDir=%CD%\build\jump-glide\release\ /p:IntDir=%CD%\build\jump-glide\obj\
