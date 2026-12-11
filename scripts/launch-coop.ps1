param(
    [switch]$Intro,
    [switch]$SeriesS,
    [switch]$Demo,
    [switch]$Amd
)
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$larpDir = Join-Path $root 'LarpCity'
if ($Amd -or -not (Test-Path -LiteralPath $larpDir -PathType Container)) {
    # Allow dropping Play-Coop.cmd + scripts/ + runtime/ directly inside an existing LarpCity folder
    $larpDir = $root
}

$bin = Join-Path $larpDir 'bin'
$runtime = Join-Path $root $(if ($Amd) { 'runtime-coop-amd' } else { 'runtime' })
$shvi = Join-Path $runtime 'shvi'
$profile = Join-Path $root $(if ($Amd) { 'profile-coop-amd' } else { 'profile' })
$coopExe = Join-Path $bin $(if ($Amd) { 'larp-coop-amd.exe' } else { 'larp-coop.exe' })
if (-not $Amd -and -not (Test-Path -LiteralPath $coopExe -PathType Leaf)) {
    $coopExe = Join-Path $root 'larp-coop.exe'
}

foreach ($file in $coopExe, (Join-Path $shvi 'shvi_core.dll'), (Join-Path $shvi 'plugins\story_probe.asi')) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Missing required co-op component: $file"
    }
}

$gameFile = Join-Path $larpDir 'game-dir.txt'
if (-not (Test-Path -LiteralPath $gameFile -PathType Leaf)) {
    throw "Missing game-dir.txt in $larpDir. Run LarpCity's configure.cmd first."
}
$gameDir = (Get-Content -LiteralPath $gameFile -TotalCount 1).Trim()
$title = Join-Path $gameDir 'game_scarlett_master.exe'
if (-not (Test-Path -LiteralPath $title -PathType Leaf)) {
    throw "Game executable not found at $title. Re-run configure.cmd."
}

$ini = Join-Path $larpDir 'options.ini'
$opt = @{ frame_rate = '60'; stream_budget = 'default' }
if ($Amd) {
    . (Join-Path $PSScriptRoot 'amd-options.ps1')
    $opt = Get-AmdOptions
}
if (Test-Path -LiteralPath $ini -PathType Leaf) {
    foreach ($line in Get-Content -LiteralPath $ini) {
        $t = ($line -replace '[;#].*$', '').Trim()
        if (-not $t) { continue }
        $k, $v = $t -split '=', 2 | ForEach-Object { $_.Trim().ToLowerInvariant() }
        if ($null -eq $v -or -not $opt.ContainsKey($k)) { continue }
        $opt[$k] = $v
    }
}

Get-ChildItem env:LARP_* | ForEach-Object { Remove-Item "env:$($_.Name)" }
$env:LARP_CACHE_DIR = Join-Path $larpDir $(if ($Amd) { 'cache-coop-amd' } else { 'cache' })
$env:LARP_DATA_DIR = Join-Path $profile 'data'
if ($opt['frame_rate'] -ne 'default') { $env:LARP_FRAME_RATE = $opt['frame_rate'] }
$env:LARP_DLSS_PATH = Join-Path $bin 'dlss'
$env:LARP_FSR_PATH = Join-Path $bin 'fsr'
$env:LARP_DS_TRIGGERS = '1'
$env:LARP_PROMPTS = 'auto'
$env:LARP_NO_MODS = '1'
$env:LARP_CONTROLS = 'pad'
if ($Amd) {
    Set-AmdOptions $opt $bin $SeriesS
}
if ($Demo) {
    $env:LARP_COOP_DEMO = '1'
    $env:LARP_COOP_DEMO_REDIRECT = '0'
}
$env:VICTORY_SCRIPTHOOK = '1'
$env:VICTORY_SCRIPTHOOK_DIR = $runtime
Remove-Item -LiteralPath (Join-Path $shvi 'probe_status.txt') -ErrorAction SilentlyContinue

$logs = Join-Path $profile 'logs'
New-Item -ItemType Directory -Force $env:LARP_CACHE_DIR, $env:LARP_DATA_DIR, $logs | Out-Null
$log = Join-Path $logs 'play.log'
Set-Location -LiteralPath $profile

$args_ = @('run', "`"$title`"", '--execute')
if ($SeriesS) { $args_ += @('--console', 'series-s') }
if ($opt['stream_budget'] -ne 'default') { $args_ += @('--stream-budget', $opt['stream_budget']) }
$args_ += '--'
if (-not $Intro) { $args_ += '-skipToIIS' }

Write-Host '4 Players Co-op Mod (by @vyksav)'
Write-Host 'Open Co-op Menu in-game: F8 (Keyboard) | RB + D-Pad Left or L3 + R3 (Controller)'
Write-Host "Game: $title (Xbox Series $(if ($SeriesS) { 'S' } else { 'X' }))"
Write-Host "Log:  $log"

$p = Start-Process -FilePath $coopExe -ArgumentList $args_ -NoNewWindow -PassThru `
    -RedirectStandardOutput $log -RedirectStandardError "$log.err"
$null = $p.Handle
$p.WaitForExit()
if (Test-Path -LiteralPath "$log.err") {
    Get-Content -LiteralPath "$log.err" | Add-Content -LiteralPath $log
    Remove-Item -LiteralPath "$log.err" -ErrorAction SilentlyContinue
}
Write-Host "Exited with code $($p.ExitCode)"
exit $p.ExitCode
