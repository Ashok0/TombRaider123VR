@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
msbuild "C:\dev\TombRaider123VR\TombRaiderVR.vcxproj" /nologo /m /p:Configuration=Release /p:Platform=x64 /v:minimal
