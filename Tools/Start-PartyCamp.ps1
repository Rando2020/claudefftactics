# Open the current editor build directly at camp. Pass -Test for offscreen validation.
[CmdletBinding()]
param(
    [ValidateRange(1,3)][int]$Chapter = 1,
    [switch]$Test,
    [string]$EngineRoot = "$HOME\Epic Games\UE_5.9"
)
$ErrorActionPreference = 'Stop'
$project = & "$PSScriptRoot/Resolve-PlayProject.ps1" -EngineRoot $EngineRoot
$arguments = @($project,'/Engine/Maps/Entry','-game',"-SFChapter=$Chapter",'-windowed','-ResX=1600','-ResY=900','-NoLiveCoding','-NoSplash')
if ($Test) {
    $log = Join-Path (Split-Path $project) 'Saved\Logs\CampTest.log'
    & "$EngineRoot\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" @arguments -SFCampTest -RenderOffscreen -NoSound -Unattended "-abslog=$log"
    if ($LASTEXITCODE -ne 0 -or !(Select-String -LiteralPath $log -SimpleMatch 'CampTest passed=1' -Quiet)) {
        throw "Camp test failed. See $log"
    }
} else {
    & "$EngineRoot\Engine\Binaries\Win64\UnrealEditor.exe" @arguments -SFCampPreview
}
