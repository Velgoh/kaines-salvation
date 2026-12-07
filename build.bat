@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b 1
cl /nologo /O2 /LD /EHsc /MT /std:c++20 /W4 /D_CRT_SECURE_NO_WARNINGS /Fe:KaineFullGame.asi KaineFullGame.cpp
if errorlevel 1 exit /b 1
del /q KaineFullGame.obj KaineFullGame.exp KaineFullGame.lib 2>nul
echo Build succeeded: KaineFullGame.asi
