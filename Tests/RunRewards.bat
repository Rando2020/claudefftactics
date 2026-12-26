@echo off
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /EHsc /std:c++17 /FoIntermediate\ /Fe:Intermediate\ActionRewards.exe Tests\ActionRewards.cpp Source\Splatfall\Core\SFCore.cpp
if errorlevel 1 exit /b 1
Intermediate\ActionRewards.exe
