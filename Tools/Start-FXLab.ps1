# Run from an editor build of Splatfall. Use -Suite for the automated regression pass.
[CmdletBinding()]
param(
    [ValidatePattern('^[a-zA-Z0-9_]+$')][string]$Skill = 'fireball',
    [ValidateRange(1,3)][int]$Rank = 3,
    [ValidateRange(1,3)][int]$Board = 1,
    [ValidateSet('Hybrid','Splat','Painted','Unreal','Studio')][string]$Look = 'Hybrid',
    [ValidateSet('Board','Fire','Ice','Holy')][string]$Field = 'Board',
    [ValidateSet('Skill','Solo','Area')][string]$Formation = 'Skill',
    [switch]$Profile, [switch]$Record, [switch]$Suite, [switch]$AllLooks, [switch]$Capture, [switch]$Headless,
    [string]$EngineRoot = "$HOME\Epic Games\UE_5.9",
    [int]$TimeoutSeconds = 900
)
$ErrorActionPreference = 'Stop'
if ($AllLooks) {
    $Suite = $true
    $Look = 'Hybrid'
}
if ($Record -and ($Suite -or $Capture)) { throw 'Record one cast at a time, without -Suite or -Capture.' }
if (($Capture -or $Record) -and $Headless) { throw 'Screenshots require a rendering device. Omit -Headless.' }
$root = Split-Path -Parent $PSScriptRoot
$project = Join-Path $root 'Splatfall.uproject'
$exe = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
if (!(Test-Path $exe)) { throw 'Pass -EngineRoot with the path to UE_5.9.' }
if (!(Test-Path "$root\Binaries\Win64\UnrealEditor-Splatfall.dll")) { throw 'Build SplatfallEditor Development first.' }
$logs = New-Item -ItemType Directory -Force -Path "$root\Saved\Logs"
$log = Join-Path $logs.FullName ("FXLab-" + [guid]::NewGuid().ToString('N') + ".log")
$options = @(('"'+$project+'"'), '/Engine/Maps/Entry', '-game', '-FXLab', "-FXSkill=$Skill", "-FXRank=$Rank", '-windowed', '-ResX=1600', '-ResY=900', ('-abslog="' + $log + '"'))
$options += @("-FXBoard=$Board", "-FXField=$([array]::IndexOf(@('board','fire','ice','holy'),$Field.ToLowerInvariant()))", "-FXFormation=$([array]::IndexOf(@('skill','solo','area'),$Formation.ToLowerInvariant()))")
$options += "-FXLook=$Look"
if ($Suite -or $Headless -or $Record) { $options += '-NoSound' }
if ($Profile) { $options += @('-ExecCmds="stat unit"', '-trace=cpu,gpu,frame,bookmark', ('-tracefile="' + $log.Replace('.log','.utrace') + '"')) }
if ($Record) { $options += '-FXRecord' }
if ($Capture) { $options += '-FXCapture' }
if ($Suite -or $Headless -or $Record) { $options += @('-ExitAfterPreview','-unattended','-UseFixedTimeStep','-FPS=30') }
if ($Suite) { $options += '-FXSuite' }
if ($AllLooks) { $options += '-FXAllLooks' }
if ($Headless) { $options += @('-NullRHI','-NoShaderCompile') }
Write-Host "Splatfall FX Lab log: $log"
$window = @{}
if ($Suite -or $Headless -or $Record) {
    $window.WindowStyle = 'Hidden'
    if (!$Headless) { $options += '-RenderOffscreen' }
}
$startUtc = [DateTime]::UtcNow
$process = Start-Process @window -FilePath $exe -ArgumentList $options -WorkingDirectory $root -PassThru
if (!$Suite -and !$Headless -and !$Record) { return }
if (!$process.WaitForExit(1000 * $TimeoutSeconds)) {
    $process.Kill()
    throw "FX Lab exceeded the timeout. Inspect $log"
}
$report = Get-Content -LiteralPath $log -Raw
if ($process.ExitCode -ne 0 -or $report -match 'Fatal error|Ensure condition failed|Missing /Game/Splatfall/VFX/') { throw "FX Lab failed. Inspect $log" }
if ($report -match 'FXLab unknown skill') { throw "Unknown skill. Inspect $log" }
if ($Suite -and $report -notmatch 'FXLab suite complete casts=[1-9][0-9]* failures=0\b') { throw "Incomplete or failing suite. Inspect $log" }
if ($report -notmatch 'FXLab \w+ rank=\d+ hits=') { throw "No completed casts. Inspect $log" }
$results = foreach ($m in [regex]::Matches($report, 'FXLab (\w+) rank=(\d+) hits=(\d+)/(\d+) peakSplats=(\d+) avgMs=([\d.]+) maxMs=([\d.]+) look=(\w+) packages=(\d+)')) {
    [pscustomobject]@{Look=$m.Groups[8].Value;StudioPackages=$m.Groups[9].Value;Skill=$m.Groups[1].Value;Rank=$m.Groups[2].Value;Hits=$m.Groups[3].Value;Expected=$m.Groups[4].Value;PeakSplats=$m.Groups[5].Value;MeanFrameMs=$m.Groups[6].Value;WorstFrameMs=$m.Groups[7].Value}
}
if (!$results -or @($results | Where-Object { $_.Hits -ne $_.Expected }).Count) { throw "Unexpected callback count. Inspect $log" }
$results | Export-Csv -LiteralPath $log.Replace('.log','.csv') -NoTypeInformation
if ($Capture -or $Record) {
    $images = @(Get-ChildItem "$root\Saved\Screenshots" -Recurse -Filter '*.png' | Where-Object { $_.LastWriteTimeUtc -ge $startUtc -and $_.Length -gt 0 })
    if ($Capture) {
        foreach ($row in $results) {
            $pattern = "Lab_$($row.Skill)_R$($row.Rank)_*.png"
            if (!($images.Name -like $pattern)) { throw "No screenshot for $pattern" }
        }
    } elseif (@($images | Where-Object Name -like 'FX_*.png').Count -lt 2) { throw 'Recording produced fewer than two frames.' }
}
Select-String -LiteralPath $log -Pattern 'FXLab .*rank=|FXLab suite complete' | ForEach-Object { $_.Line }
