param([string]$EngineRoot)
$ErrorActionPreference = 'Stop'
$project = Split-Path $PSScriptRoot
$engine = Join-Path $EngineRoot 'Engine'
$descriptor = Join-Path $project 'Splatfall.uproject'
$module = 'Binaries/Win64/UnrealEditor-Splatfall.dll'
$inputs = @(Get-Item $descriptor) + @(Get-ChildItem (Join-Path $project 'Source') -Recurse -File)
$latest = ($inputs | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1).LastWriteTimeUtc
function Test-CurrentBuild($root) {
    $binary = Get-Item (Join-Path $root $module) -ErrorAction SilentlyContinue
    return $binary -and $binary.LastWriteTimeUtc -ge $latest
}
if (!(Test-CurrentBuild $project)) {
    # A separate binary can serve the live sources while an older play session holds its DLL.
    $cache = Join-Path $project 'Saved/UnifiedPlay'
    $sourceLink = Get-Item (Join-Path $cache 'Source') -ErrorAction SilentlyContinue
    $linked = $sourceLink -and $sourceLink.LinkType -eq 'Junction' -and
        ([IO.Path]::GetFullPath([string]$sourceLink.Target) -eq (Join-Path $project 'Source'))
    $cachedBinary = Join-Path $cache $module
    $receipt = Join-Path $cache 'verified.sha256'
    $verified = $false
    if ($linked -and (Test-Path $cachedBinary) -and (Test-Path $receipt)) {
        $hash = [Security.Cryptography.SHA256]::Create()
        $file = [IO.File]::OpenRead($cachedBinary)
        try {
            $actual = [BitConverter]::ToString($hash.ComputeHash($file)).Replace('-','')
            $verified = $actual -eq (Get-Content $receipt -TotalCount 1)
        } finally {
            $file.Dispose()
            $hash.Dispose()
        }
    }
    if ($linked -and ((Test-CurrentBuild $cache) -or $verified)) {
        $descriptor = Join-Path $cache 'Splatfall.uproject'
        if (!(Test-CurrentBuild $cache)) {
            Write-Host 'Playing the verified build. Newer C++ edits will appear after the next editor build.'
        }
    } else {
        & (Join-Path $engine 'Build/BatchFiles/Build.bat') SplatfallEditor Win64 Development "-Project=$descriptor" -WaitMutex | Out-Host
        if ($LASTEXITCODE) { throw "Unreal build failed. See the build output above." }
    }
}
$descriptor
