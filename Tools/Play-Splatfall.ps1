$gameArgs = $args
$ErrorActionPreference = 'Stop'
$engineRoot = if ($env:UE59_ROOT) { $env:UE59_ROOT } else { Join-Path $env:USERPROFILE 'Epic Games/UE_5.9' }
$descriptor = & "$PSScriptRoot/Resolve-PlayProject.ps1" -EngineRoot $engineRoot
$editor = Join-Path $engineRoot 'Engine/Binaries/Win64/UnrealEditor.exe'
& $editor $descriptor /Engine/Maps/Entry -game -windowed -ResX=1600 -ResY=900 -NoAnalytics -NoSend -NoSplash @GameArgs | Out-Host
exit $LASTEXITCODE
