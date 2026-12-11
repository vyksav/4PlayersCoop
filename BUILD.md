# Building 4PlayersCoop for Windows x64

## Source and binary provenance

The [v1.0.0 download](https://github.com/vyksav/4PlayersCoop/releases/tag/v1.0.0) and the development build use two revisions of the LARP changes. Choose the patch for the build you want to audit. The ScriptHook VI and MinHook patches below are shared by both builds.

- **`larp-coop.exe`** is based on [LarpCity v1.2.4](https://github.com/larpcity/larp/releases/tag/v1.2.4), upstream branch `release/v1.2.4`, commit [`00af3db58c7dd218888584cac1f94c7232286f49`](https://github.com/larpcity/larp/commit/00af3db58c7dd218888584cac1f94c7232286f49). The [v1.0.0 reconstructed patch](patches/larp-v1.0.0-reconstructed.patch) contains the hosted ScriptHook startup and the historical GameInput changes. The [development patch](patches/larp-v1.2.4-coop.patch) includes the later device-routing and mouse changes. Both patches apply to the upstream commit above. Review the host and input changes independently when porting to a different LARP fork. Funk LARP compatibility is unverified.
- **`shvi_core.dll`** is based on [`modpapi/scripthook-vi` 0.1.0](https://github.com/modpapi/scripthook-vi/commit/78032d49a1e67941f370962707bb324670f82ca1), commit `78032d49a1e67941f370962707bb324670f82ca1`. The [ScriptHook VI patch](patches/scripthook-vi-coop.patch) contains the Story Mode tick change, the camera-only profile used for the historical core, and the modified `trainer.hpp` required by the plugin. The separate [MinHook patch](patches/minhook-coop.patch) applies the historical trampoline change. The later `VI_COOP_REQUEST_PED_OWNER` bridge was excluded from the patched core.
- **`story_probe.asi`** is built from `probe/` using the patched ScriptHook VI SDK and trainer. The rebuilt ASI differs from the historical file only in the COFF and PE debug-directory timestamps.

See the [project license](LICENSE) and [third-party licenses and credits](THIRD_PARTY_NOTICES.md).

## Requirements

- Windows x64 and Git. Use a Visual Studio Developer PowerShell with Desktop development with C++ installed, including MSVC and MASM. The checked toolset is VS 2022 v143, MSVC `19.42.34435` (toolset directory `14.42.34433`), Windows SDK `10.0.22621.0`, and CMake `3.29.5`. CMake `3.24` is the declared minimum.
- Rust `1.98.1` with the `x86_64-pc-windows-msvc` target. The upstream `Cargo.lock` fixes registry dependencies. DXC is required for the LARP shader build. The local SDK supplied DXC file version `1.6.2112.16`. Set `DXC` to the exact executable to use.
- Python `3.11` or newer for packaging. The builds need no game installation. To use the result at runtime, start with a separately obtained LarpCity installation and its documented prerequisites.

## Obtain the source

For a packaged build, extract its source ZIP. The `4PlayersCoop-v1.0.0-Reconstructed-Source.zip` archive contains the historical LARP reconstruction. A `4PlayersCoop-<version>-Corresponding-Source.zip` archive contains the source for its matching Windows ZIP. Both formats include the prepatched trees and locked Cargo sources. In PowerShell, change to the extracted root, set `$work = (Get-Location).Path` and continue with [Compile](#compile).

When building from a repository checkout, run the following from the checkout root to make a clean source stage. Set `$larpPatch` to `larp-v1.0.0-reconstructed.patch` and use a fresh `$work` directory for the historical build. Each fetch selects one exact commit. The SDK and its dependencies can also be obtained from GitHub source archives at these commits.

```powershell
$work = Join-Path (Get-Location).Path 'probe/build/release-work'
$patches = (Resolve-Path patches).Path
$larpPatch = 'larp-v1.2.4-coop.patch'
New-Item -ItemType Directory -Path "$work/source" -Force | Out-Null

function Get-PinnedSource($name, $repository, $commit) {
    $path = "$work/source/$name"
    git init -q $path
    if ($LASTEXITCODE) { throw "Cannot initialize $name" }
    git -C $path fetch --depth 1 "https://github.com/$repository.git" $commit
    if ($LASTEXITCODE) { throw "Cannot fetch $name at $commit" }
    git -C $path -c core.autocrlf=false checkout --detach FETCH_HEAD
    if ($LASTEXITCODE -or (git -C $path rev-parse HEAD) -ne $commit) {
        throw "Cannot check out $name at $commit"
    }
}

Get-PinnedSource larp larpcity/larp 00af3db58c7dd218888584cac1f94c7232286f49
Get-PinnedSource scripthook-vi modpapi/scripthook-vi 78032d49a1e67941f370962707bb324670f82ca1
Get-PinnedSource minhook TsudaKageyu/minhook c3fcafdc10146beb5919319d0683e44e3c30d537
Get-PinnedSource imgui ocornut/imgui c1aaac65e896a45f81f47a4d68f9959e0f86c859
Get-PinnedSource zycore zyantific/zycore-c 0b2432ced0884fd152b471d97ecf0258ff4d859f
Get-PinnedSource zydis zyantific/zydis a2278f1d254e492f6a6b39f6cb5d1f5d515659dc

$patchFiles = @{
    'larp' = $larpPatch
    'scripthook-vi' = 'scripthook-vi-coop.patch'
    'minhook' = 'minhook-coop.patch'
}
foreach ($name in $patchFiles.Keys) {
    $patch = Join-Path $patches $patchFiles[$name]
    git -C "$work/source/$name" apply --check $patch
    if ($LASTEXITCODE) { throw "Patch check failed for $name" }
    git -C "$work/source/$name" apply $patch
    if ($LASTEXITCODE) { throw "Patch application failed for $name" }
}

Push-Location "$work/source/larp"
try {
    cargo +1.98.1 vendor --locked --versioned-dirs "$work/source/vendor"
    if ($LASTEXITCODE) { throw 'Cargo vendoring failed' }
} finally { Pop-Location }
```

## Compile

Use the same `$work` from the previous section. For LARP, Cargo reads the vendored source configuration from the stage. Set `DXC` to your installed SDK's compiler path. The example uses the free drive letter `Z:` to give LARP a build path without the developer's username. Upstream embeds Cargo's manifest directory even when compiler diagnostic paths are remapped. The Release build writes `larp.exe`, which the packager places at `bin/larp-coop.exe`.

```powershell
$env:DXC = 'C:/Program Files (x86)/Windows Kits/10/bin/10.0.22621.0/x64/dxc.exe'
New-Item -ItemType Directory -Path "$work/.cargo" -Force | Out-Null
@'
[source.crates-io]
replace-with = "vendored-sources"

[source.vendored-sources]
directory = "source/vendor"
'@ | Set-Content -Encoding Ascii "$work/.cargo/config.toml"
if (Test-Path -LiteralPath 'Z:\') { throw 'Choose an unused drive letter for the build' }
subst.exe Z: $work
if ($LASTEXITCODE) { throw 'Cannot map the build directory' }
Push-Location 'Z:\source\larp'
try {
    $env:CARGO_HOME = 'Z:\empty-cargo-home'
    $env:CARGO_TARGET_DIR = 'Z:\rust'
    $env:CARGO_ENCODED_RUSTFLAGS = @(
        '--remap-path-prefix=Z:\=/build/4playerscoop/',
        '--remap-path-prefix=Z:/=/build/4playerscoop/',
        "--remap-path-prefix=$work=/build/4playerscoop",
        "--remap-path-prefix=$($work.Replace('\','/'))=/build/4playerscoop"
    ) -join [char]31
    cargo +1.98.1 build --locked --offline --release -p larp --target x86_64-pc-windows-msvc
    if ($LASTEXITCODE) { throw 'LARP build failed' }
} finally {
    Pop-Location
    Remove-Item Env:CARGO_HOME, Env:CARGO_TARGET_DIR, Env:CARGO_ENCODED_RUSTFLAGS
    subst.exe Z: /d
}
```

The ScriptHook and MinHook patches already contain the changes that the original co-op CMake helper generated. Build the patched core in its own source tree and point the plugin build at that same SDK. Keep `LARP_BUILD_SHVI_CAMERA_CORE=OFF` in the plugin configuration so it uses the patched headers without reapplying the generator.

```powershell
$vs = @('-G', 'Visual Studio 17 2022', '-A', 'x64', '-DCMAKE_SYSTEM_VERSION=10.0.22621.0')
cmake -S "$work/source/scripthook-vi" -B "$work/core" @vs `
    "-DFETCHCONTENT_SOURCE_DIR_MINHOOK=$work/source/minhook" `
    "-DFETCHCONTENT_SOURCE_DIR_IMGUI=$work/source/imgui" `
    "-DFETCHCONTENT_SOURCE_DIR_ZYCORE=$work/source/zycore" `
    "-DFETCHCONTENT_SOURCE_DIR_ZYDIS=$work/source/zydis"
if ($LASTEXITCODE) { throw 'ScriptHook VI configuration failed' }
cmake --build "$work/core" --config Release --target shvi_core
if ($LASTEXITCODE) { throw 'ScriptHook VI build failed' }

cmake -S probe -B "$work/plugin" @vs "-DSHVI_SOURCE_DIR=$work/source/scripthook-vi" `
    '-DLARP_BUILD_SHVI_CAMERA_CORE=OFF'
if ($LASTEXITCODE) { throw 'Plugin configuration failed' }
cmake --build "$work/plugin" --config Release --target story_probe
if ($LASTEXITCODE) { throw 'Plugin build failed' }
```

| Output | Local path under `$work` |
| --- | --- |
| `larp-coop.exe` | `rust/x86_64-pc-windows-msvc/release/larp.exe` |
| `shvi_core.dll` | `core/Release/shvi_core.dll` |
| `story_probe.asi` | `plugin/Release/story_probe.asi` |

## Package and verify

Run the packager from the project root after building all three targets. Use the intended new version label for a release. For a local build, use a label such as `issue2-local`.

```powershell
python scripts/package-release.py --work $work --version issue2-local
Get-FileHash -Algorithm SHA256 "$work/dist/*.zip"
```

The Windows ZIP contains the three build outputs, launchers, configuration, NativeDB table and licenses. The matching source ZIP contains the project sources, patches, prepared upstream trees and vendored Cargo sources. The packager writes `SHA256SUMS.txt` inside both ZIPs for the same three binaries. When publishing a new release, attach both ZIPs and link the exact `Corresponding-Source.zip` asset next to the Windows ZIP in the release notes. GitHub's automatic source archives contain the project repository only. The source ZIP has the patched upstream and vendored build inputs.

To compare against a downloaded ZIP, extract it into a separate empty directory and use `Get-FileHash -Algorithm SHA256` on the three extracted files. In v1.0.0, `larp-coop.exe` is at the ZIP root. The full v1.0.0 ZIP should first match the [digest published by GitHub](https://github.com/vyksav/4PlayersCoop/releases/expanded_assets/v1.0.0).

| Historical v1.0.0 file | SHA-256 |
| --- | --- |
| `4PlayersCoop-v1.0-Release.zip` | `b5e856f71f276f67bab1482add2f449691a02cd49becbb84961dd038f38576bf` |
| `larp-coop.exe` | `04df3d5bceac72f7c957271fb5ce970e9ecd7b9487bb47be8c52573112b1d629` |
| `runtime/shvi/shvi_core.dll` | `2a5fa4d788fbab4b884bf088165e31cb47d9650f8bd072e1940874227b4a2559` |
| `runtime/shvi/plugins/story_probe.asi` | `88f6a250c45107bcbbda4b9d673e55c683b670576e7c414109216feff1d9ad07` |

An equal SHA-256 verifies byte identity. Differences can come from source changes, compiler and linker versions, timestamps and build paths. Use the patches, recorded toolchain and the hashes for the specific release when auditing a build.

The historical LARP patch was reconstructed from the recorded source edits and build steps that produced the locally preserved copy of the released EXE. A later repository status recorded the same four modified or added Rust files. The patch applies to the pinned base and successfully built with `cargo +1.98.1 build --locked --offline --release -p larp`. The rebuilt EXE's SHA-256 was `11e399e8c69cba9ce3ba884e72986782f9c94aa36019a1c526d6efbc3b98bc7f`. It differs from the published hash, so byte-for-byte reproducibility remains unverified.

For the rebuilt core and plugin, a byte comparison against v1.0.0 found identical executable code. The core's differences were limited to the COFF and PE debug-directory timestamps and two MSVC anonymous-namespace identifiers in RTTI names. The ASI's differences were limited to the two timestamps. Neither rebuild has the raw v1.0.0 SHA-256.

For the verification above, the COFF `TimeDateStamp` and each debug-directory `TimeDateStamp` were zeroed in memory. For the core only, the eight lowercase hexadecimal digits in MSVC RTTI identifiers of the form `?A0x........@shvi@@` were also replaced with zeros. The normalized SHA-256 matched between the historical file and the rebuild in both cases.

| File | Normalized SHA-256 |
| --- | --- |
| `shvi_core.dll` | `e6357bc7d0fab4f64a3ca154a57db3e6740fa7ed7e9deb212a2e0230d5b3d1ac` |
| `story_probe.asi` | `6dae9cdf8709fa981e68b5590718c1f33bd719b1d9681731ed5e87d59d85d098` |
