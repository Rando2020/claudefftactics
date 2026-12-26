@echo off
setlocal
for %%I in ("%~dp0..") do set "PROJECT=%%~fI\Splatfall.uproject"
if not defined UE59_ROOT set "UE59_ROOT=%USERPROFILE%\Epic Games\UE_5.9"
set "BUILD=%UE59_ROOT%\Engine\Build\BatchFiles\Build.bat"
set "EDITOR=%UE59_ROOT%\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%PROJECT%" goto missing
if not exist "%BUILD%" goto missing
if not exist "%EDITOR%" goto missing
echo FX Lab project "%PROJECT%"
if /i "%~1"=="check" exit /b 0
call "%~dp0..\Play-Splatfall.cmd" -FXLab -FXSkill=frost -FXRank=3
exit /b %errorlevel%
:missing
echo Check the project path and set UE59_ROOT to your UE_5.9 installation.
exit /b 1
