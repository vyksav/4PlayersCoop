# larp-amd 4.6 option names and defaults used by the AMD co-op launcher.
# SPDX-License-Identifier: GPL-3.0-or-later

function Get-AmdOptions {
    @{
        frame_rate = 'default'; stream_budget = 'default'; wave_lanes = 'default'
        darner_mouse = 'default'; fsr_fg_version = 'default'; gpu_debug = 'on'
        mesh_counts = 'default'; heap_first_lane = 'default'; audio_gain = 'default'
        audio_reverb = 'on'; byte_views = 'default'; shader_replace = 'on'
        pipeline_wait = 'full'; cpu_cores = 'fast'; compile_threads = 'max'
        leave_out = 'none'; fg_hudless = 'on'; heap_nonuniform = 'default'
        no_live_quads = 'default'; amd_leave_out = 'default'; defer_discards = 'off'
        pipeline_hold = 'all'; fg_proxy = 'on'; antilag2 = 'menu'; xess_fg = '2'
        game_taa = 'keep'; prompts = 'auto'; bindings_only = 'off'
    }
}

function Set-AmdOptions($options, $bin, [bool]$seriesS) {
    if ($options.frame_rate -notin 'default', '30', '40', '60') { throw 'Invalid AMD frame_rate in options.ini' }
    if ($options.stream_budget -notmatch '^(default|[1-9][0-9]{0,6})$') { throw 'Invalid AMD stream_budget in options.ini' }

    $vars = @{
        wave_lanes = 'HOST_MAX_WAVE'; fsr_fg_version = 'FSR_FG_VERSION'; heap_nonuniform = 'HEAP_NONUNIFORM'
        mesh_counts = 'MESH_COUNTS'; amd_leave_out = 'AMD_LEAVE_OUT'; compile_threads = 'PRELOAD_THREADS'
        audio_gain = 'DSP_GAIN'; prompts = 'PROMPTS'; pipeline_wait = 'PIPELINE_WAIT_MS'
        cpu_cores = 'CORES'; leave_out = 'LEAVE_OUT'; pipeline_hold = 'PIPELINE_HOLD'
    }
    foreach ($key in $vars.Keys) {
        $value = $options[$key]
        if ($value -notin 'default', 'auto', 'full', 'fast', 'none', 'all') {
            Set-Item -LiteralPath "Env:LARP_$($vars[$key])" -Value $value
        }
    }

    $toggles = @{
        darner_mouse = @('on', 'MNK', '1'); gpu_debug = @('on', 'D3D12_DRED', '1')
        fg_hudless = @('off', 'FG_HUDLESS', '0'); defer_discards = @('on', 'DEFER_DISCARDS', '1')
        fg_proxy = @('on', 'FSR_FG_PROXY', '1'); game_taa = @('keep', 'KEEP_GAME_TAA', '1')
        bindings_only = @('on', 'BINDINGS_ONLY', '1'); audio_reverb = @('off', 'DSP_CONVOLVE', '0')
        byte_views = @('off', 'BYTE_VIEWS', '0')
    }
    foreach ($key in $toggles.Keys) {
        $value, $name, $setting = $toggles[$key]
        if ($options[$key] -eq $value) { Set-Item -LiteralPath "Env:LARP_$name" -Value $setting }
    }
    foreach ($key in 'antilag2', 'heap_first_lane', 'no_live_quads') {
        $value = $options[$key]
        if ($value -in 'on', 'off') {
            Set-Item -LiteralPath "Env:LARP_$($key.ToUpperInvariant())" -Value $(if ($value -eq 'on') { '1' } else { '0' })
        } elseif ($key -eq 'no_live_quads' -and $value -ne 'default') {
            $env:LARP_NO_LIVE_QUADS = $value
        }
    }

    $shaderDir = Join-Path $bin 'shader-replace-coop-amd'
    if ($options.shader_replace -eq 'off') {
        $shaderDir = Join-Path $env:LARP_CACHE_DIR 'empty-shaders'
        New-Item -ItemType Directory -Force -Path $shaderDir | Out-Null
    }
    if (-not (Test-Path -LiteralPath $shaderDir -PathType Container)) {
        throw 'Missing AMD shader folder. Extract the AMD co-op test ZIP into the larp-amd 4.6 folder.'
    }
    $env:LARP_SHADER_REPLACE = $shaderDir

    $xess = Join-Path $bin 'xess'
    if ($options.xess_fg -in '2', '3', '4' -and
        (Test-Path -LiteralPath (Join-Path $xess 'libxess_fg.dll') -PathType Leaf) -and
        (Test-Path -LiteralPath (Join-Path $xess 'libxell.dll') -PathType Leaf)) {
        $env:LARP_XESS_FG = $options.xess_fg
        $env:LARP_XESS_PATH = $xess
    }

    if ($seriesS) {
        $settings = Join-Path $env:LARP_DATA_DIR '7952987A/settings.ini'
        $contents = if (Test-Path -LiteralPath $settings) { [IO.File]::ReadAllText($settings) } else { "[picture]`r`n" }
        if ($contents -notmatch '(?m)^\s*global_illumination_quality\s*=') {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $settings) | Out-Null
            $contents = $contents.TrimEnd() + "`r`nglobal_illumination_quality = medium`r`n"
            [IO.File]::WriteAllText($settings, $contents, [Text.UTF8Encoding]::new($false))
        }
    }
}
