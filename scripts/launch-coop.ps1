param(
    [switch]$Intro,
    [switch]$SeriesS,
    [switch]$SeriesX,
    [switch]$Demo,
    [switch]$Check,
    [string]$GameDir
)
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$runtime = Join-Path $root 'runtime'
$shvi = Join-Path $runtime 'shvi'
$coopExe = Join-Path $root 'vodka-coop.exe'
$manifest = Join-Path $root 'SHA256SUMS.txt'
$provenancePath = Join-Path $root 'PROVENANCE.json'

if (-not (Test-Path -LiteralPath $provenancePath -PathType Leaf)) {
    throw "Missing PROVENANCE.json in $root. Extract the complete 4PlayersCoop package for your host."
}
$provenance = Get-Content -Raw -Encoding UTF8 -LiteralPath $provenancePath | ConvertFrom-Json
if ($provenance.abi -ne '1.8') { throw 'Expected co-op ABI 1.8' }
$continued = $provenance.host.name -eq 'vodka-continued'
$hostLabel = if ($continued) { "Vodka-Continued $($provenance.host.version)" } else { 'VODKA v0.7.3' }

$components = @{
    'vodka-coop.exe' = $coopExe
    'runtime/shvi/shvi_core.dll' = Join-Path $shvi 'shvi_core.dll'
    'runtime/shvi/plugins/story_probe.asi' = Join-Path $shvi 'plugins\story_probe.asi'
}
foreach ($name in $components.Keys) {
    if (-not (Test-Path -LiteralPath $components[$name] -PathType Leaf)) {
        throw "Missing component $name. Re-extract the complete 4PlayersCoop Windows ZIP."
    }
    $pattern = '^([0-9a-f]{64})  ' + [regex]::Escape($name) + '$'
    $entries = @(Select-String -LiteralPath $manifest -Pattern $pattern)
    if ($entries.Count -ne 1) { throw "Missing or ambiguous digest for $name" }
    $actual = (Get-FileHash -LiteralPath $components[$name] -Algorithm SHA256).Hash
    if ($actual -ne $entries[0].Matches[0].Groups[1].Value -or $actual -ne $provenance.binaries.$name) {
        throw "Incompatible component $name. Reinstall all three files from the same package."
    }
}

# Both hosts use the same identifier. Prefer the portable config beside the host.
$vodkaAppData = if ($env:APPDATA) { Join-Path $env:APPDATA 'app.skuza.vodka' } else { $root }
$configPath = $null
foreach ($candidate in @(
    (Join-Path $root 'launcher-config.json'),
    (Join-Path $vodkaAppData 'launcher-config.json')
)) {
    if ($candidate -and (Test-Path -LiteralPath $candidate -PathType Leaf)) {
        $configPath = $candidate
        break
    }
}
$config = if ($configPath) { Get-Content -Raw -Encoding UTF8 -LiteralPath $configPath | ConvertFrom-Json } else { $null }

$resolvedGameDir = $GameDir
if (-not $resolvedGameDir -and $config -and $config.paths -and $config.paths.gameDir) {
    $resolvedGameDir = [string]$config.paths.gameDir
}
if (-not $resolvedGameDir) {
    $gameFile = Join-Path $root 'game-dir.txt'
    if (Test-Path -LiteralPath $gameFile -PathType Leaf) {
        $resolvedGameDir = (Get-Content -Encoding UTF8 -LiteralPath $gameFile -TotalCount 1).Trim()
    }
}
if (-not $resolvedGameDir) {
    throw "Could not find your game folder. Open VODKA Launcher once to configure your game path (or pass -GameDir)."
}

$title = Join-Path $resolvedGameDir 'game_scarlett_master.exe'
if (-not (Test-Path -LiteralPath $title -PathType Leaf)) {
    throw "Game executable not found at $title. Check your game path in VODKA Launcher."
}
$pe = [IO.BinaryReader]::new([IO.File]::OpenRead($title))
try {
    $pe.BaseStream.Position = 60
    $pe.BaseStream.Position = $pe.ReadUInt32() + 8
    if ($pe.ReadUInt32() -ne 1794606036) {
        throw "Unsupported game executable timestamp. Expected GTA VI Xbox Series build 1.0.2.1 (1794606036)."
    }
} finally { $pe.Dispose() }

$dataDir = if ($config -and $config.paths -and $config.paths.dataDir) { [string]$config.paths.dataDir }
           elseif (Test-Path -LiteralPath (Join-Path $root 'data') -PathType Container) { Join-Path $root 'data' }
           else { Join-Path $vodkaAppData 'data' }
$cacheDir = if ($config -and $config.paths -and $config.paths.cacheDir) { [string]$config.paths.cacheDir }
            elseif (Test-Path -LiteralPath (Join-Path $root 'cache') -PathType Container) { Join-Path $root 'cache' }
            else { Join-Path $vodkaAppData 'cache' }
$bindingsPath = if ($config -and $config.paths -and $config.paths.bindings) { [string]$config.paths.bindings }
                else { Join-Path $root 'bindings.ini' }
$shaderReplaceDir = if ($config -and $config.paths -and $config.paths.shaderReplace) { [string]$config.paths.shaderReplace }
                    else { Join-Path $root 'shader-replace' }
if ($continued) {
    # An inherited launcher override can point at another version's shader pack.
    $shaderReplaceDir = Join-Path $root 'shader-replace'
    if (-not (Test-Path -LiteralPath (Join-Path $root 'D3D12\D3D12Core.dll') -PathType Leaf)) {
        throw 'Missing D3D12\D3D12Core.dll. Open Vodka-Continued Launcher once to install D3D12 (or run scripts\get-runtimes.ps1 -Components D3D12).'
    }
    if (-not (Get-ChildItem -LiteralPath $shaderReplaceDir -File -Filter '*.dxil' -ErrorAction SilentlyContinue)) {
        throw "Missing Vodka-Continued shader pack in $shaderReplaceDir."
    }
    if (-not $config.paths.bindings -or -not (Test-Path -LiteralPath $bindingsPath -PathType Leaf)) {
        foreach ($dir in $resolvedGameDir, $dataDir, $root) {
            $candidate = Join-Path $dir 'bindings.ini'
            if (Test-Path -LiteralPath $candidate -PathType Leaf) {
                $bindingsPath = $candidate
                break
            }
        }
    }
}

$console = if ($SeriesS) { 'series-s' }
           elseif ($SeriesX) { 'series-x' }
           elseif ($config -and $config.launch -and $config.launch.console) { [string]$config.launch.console }
           else { 'series-s' }
$skipIntro = if ($Intro) { $false }
             elseif ($config -and $config.launch -and $null -ne $config.launch.skipIntro) { [bool]$config.launch.skipIntro }
             else { $true }

Get-ChildItem Env: | Where-Object Name -Match '^(LARP_|VICTORY_SCRIPTHOOK)' |
    ForEach-Object { Remove-Item "Env:$($_.Name)" }

$env:LARP_GAME_DIR = $resolvedGameDir
$env:LARP_DATA_DIR = $dataDir
$env:LARP_CACHE_DIR = $cacheDir
if (Test-Path -LiteralPath $bindingsPath -PathType Leaf) { $env:LARP_MNK_BINDINGS = $bindingsPath }
if (Test-Path -LiteralPath $shaderReplaceDir -PathType Container) { $env:LARP_SHADER_REPLACE = $shaderReplaceDir }

foreach ($pair in @{
    LARP_DLSS_PATH = @('dlss', 'nvngx_dlss.dll')
    LARP_FSR_PATH = @('fsr', 'amd_fidelityfx_loader_dx12.dll')
    LARP_XESS_PATH = @('xess', 'libxess.dll', 'libxess_fg.dll')
    LARP_STREAMLINE_DIR = @('streamline', 'sl.interposer.dll')
}.GetEnumerator()) {
    $folder, $markers = $pair.Value
    $dir = Join-Path $root $folder
    if ($continued) {
        foreach ($candidate in $dir, (Join-Path $resolvedGameDir "bin\$folder")) {
            if ($markers | Where-Object { Test-Path -LiteralPath (Join-Path $candidate $_) -PathType Leaf }) {
                Set-Item "Env:$($pair.Key)" $candidate
                break
            }
        }
    } elseif (Test-Path -LiteralPath $dir -PathType Container) {
        Set-Item "Env:$($pair.Key)" $dir
    }
}
if ($config -and $config.launch) {
    $launch = $config.launch
    if ($launch.resolution -and $launch.resolution -ne 'default') { $env:LARP_RESOLUTION = [string]$launch.resolution }
    if ($launch.dlssPreset) { $env:LARP_DLSS_PRESET = [string]$launch.dlssPreset }
    if ($null -ne $launch.ultrawide) { $env:LARP_ULTRAWIDE = if ($launch.ultrawide) { '1' } else { '0' } }
    if ($launch.rt) { $env:LARP_RT = [string]$launch.rt }
    if ($null -ne $launch.lazyPipelines) { $env:LARP_LAZY_PIPELINES = if ($launch.lazyPipelines) { '1' } else { '0' } }
    if ($launch.prepareMode) { $env:LARP_PREPARE_MODE = [string]$launch.prepareMode }
    if ($launch.useMfgUnlocker -and $env:LARP_STREAMLINE_DIR) {
        $mfgCandidates = @()
        if ($launch.mfgUnlocker) {
            $mfgCandidates += [string]$launch.mfgUnlocker
        } else {
            $mfgCandidates += (Join-Path $root 'mfg\MFGUnlocker.dll')
            $mfgCandidates += (Join-Path $resolvedGameDir 'bin\mfg\MFGUnlocker.dll')
        }
        foreach ($mfg in $mfgCandidates) {
            if ($mfg -and (Test-Path -LiteralPath $mfg -PathType Leaf)) {
                $env:LARP_MFG_UNLOCKER = $mfg
                break
            }
        }
    }
}

$env:LARP_NO_MODS = '1'
# Keep VODKA's native PlayStation HID reader active alongside XInput for multi-controller co-op.
$env:LARP_DUALSENSE = 'auto'
$env:LARP_DS_TRIGGERS = '0'
$env:LARP_DS_HAPTICS = '0'
$env:LARP_LOG = 'info'
$env:NO_COLOR = '1'
if ($Demo) {
    $env:LARP_COOP_DEMO = '1'
    $env:LARP_COOP_DEMO_REDIRECT = '0'
}
$env:VICTORY_SCRIPTHOOK = '1'
$env:VICTORY_SCRIPTHOOK_DIR = $runtime

if ($Check) {
    $report = & $coopExe config
    $report
    if ($LASTEXITCODE -or ($report -match 'POLICY VIOLATION')) { throw 'Host configuration check failed' }
    Write-Host "$hostLabel | ABI $($provenance.abi) | SHA-256 OK for all three components"
    if ($continued) {
        Write-Host "Shaders: $shaderReplaceDir"
        Write-Host "Bindings: $env:LARP_MNK_BINDINGS"
    }
    Write-Host "Config: $(if ($configPath) { $configPath } else { 'defaults / game-dir.txt' })"
    Write-Host "Game:   $title ($console)"
    Write-Host "SHVI:   $runtime"
    exit 0
}

if (Get-Process -Name vodka,vodka-coop,vodka-launcher,vodka-continued,vodka-continued-launcher -ErrorAction SilentlyContinue) {
    throw 'Close VODKA and its launcher before starting 4PlayersCoop.'
}

Remove-Item -LiteralPath (Join-Path $shvi 'probe_status.txt') -ErrorAction SilentlyContinue
$logs = Join-Path $runtime 'logs'
New-Item -ItemType Directory -Force $dataDir, $cacheDir, $logs | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$log = Join-Path $logs "play-coop-$stamp"

$arguments = @('run', ('"' + $title + '"'), '--execute', '--console', $console)
if ($config -and $config.launch -and $config.launch.streamBudget) {
    $arguments += @('--stream-budget', [string]$config.launch.streamBudget)
}
$arguments += '--'
if ($skipIntro) { $arguments += '-skipToIIS' }

Write-Host "4PlayersCoop $($provenance.version) for $hostLabel (by @vyksav)"
Write-Host 'Open Co-op Menu in-game with F8 or LB/L1 + D-pad Left (default controller shortcut)'
Write-Host "Game:   $title ($console)"
Write-Host "Data:   $dataDir"
Write-Host "Logs:   $log.out.log / $log.err.log"

$shviLog = Join-Path $shvi 'shvi.log'
$started = Get-Date
$p = Start-Process -FilePath $coopExe -WorkingDirectory $root -ArgumentList $arguments `
    -Wait -PassThru -NoNewWindow `
    -RedirectStandardOutput "$log.out.log" -RedirectStandardError "$log.err.log"
if ((Test-Path -LiteralPath $shviLog -PathType Leaf) -and (Get-Item -LiteralPath $shviLog).LastWriteTime -ge $started) {
    Copy-Item -LiteralPath $shviLog -Destination "$log.shvi.log"
}
Write-Host "Exited with code $($p.ExitCode)"
exit $p.ExitCode
