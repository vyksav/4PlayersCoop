# 4PlayersCoop v2.1.0-legacy-test.1 for Vodka Legacy

This **experimental Windows x64 pre-release** targets GPUs without native DirectX 12 Mesh Shaders, including NVIDIA Pascal (GTX 10-series), Volta and AMD RDNA 1 (RX 5000 series). It ports the co-op host to [cgz12345/vodka-legacy v0.8.11](https://github.com/cgz12345/vodka-legacy/releases/tag/v0.8.11), commit [`30f6f9ee9aa59cc81ccf232e6c65d6b2c34ae79e`](https://github.com/cgz12345/vodka-legacy/commit/30f6f9ee9aa59cc81ccf232e6c65d6b2c34ae79e). Results on individual GPUs and drivers are still needed.

## Install and test

1. Back up your saves. Extract the official [`vodka-nomesh-v0.8.11-win64.zip`](https://github.com/cgz12345/vodka-legacy/releases/download/v0.8.11/vodka-nomesh-v0.8.11-win64.zip) into a new writable folder. Keep its graphics libraries and `shader-replace/` intact. Use a separate folder from stable 4PlayersCoop because the manifests and `runtime/shvi/` share filenames.
2. Open `vodka-launcher.exe`, select your own GTA VI Xbox Series build **1.0.2.1** (the folder containing `game_scarlett_master.exe`, PE timestamp `1794606036`) and check that plain Legacy works. With a cold cache, **Prepare Shaders** may take a while. Initial traversal can still stutter as pipelines compile. Compare a second run with the same settings. Close the game and launcher.
3. Check `4PlayersCoop-v2.1.0-legacy-test.1-Windows-x64.zip` against the release's `SHA256SUMS.txt` with `Get-FileHash`. Extract it into that same Legacy folder. You should see `Play-Coop-Legacy.cmd` and `vodka-coop-legacy.exe` beside `vodka.exe`. The co-op ZIP supplies only the add-on. Never mix host binaries, manifests or shaders across releases.
4. Double-click **Play-Coop-Legacy.cmd**. The launcher reads local `launcher-config.json` first, then the normal VODKA AppData configuration, so saves and caches can be shared. It always uses this installation's shader pack. To override the selected console use `.\Play-Coop-Legacy.cmd -SeriesS` or `-SeriesX`. For a configuration check without starting the game, run `.\Play-Coop-Legacy.cmd -Check` in PowerShell. Use `-GameDir "D:\Games\MyGame"` if needed.
5. In Story Mode open the menu with **F8** or **LB/L1 + D-pad Left**. Create a clone and assign separate controllers. Check that movement, aiming and menu input stay with the right player. Enable **Dynamic Camera**, walk apart and regroup. Enter a vehicle together, swap drivers and test steering and camera control. See [CONTROLS.md](CONTROLS.md) for more.
6. On Pascal and RDNA 1 especially, compare world rendering with plain Legacy on the same route. Look for missing streets, flickering buildings, broken shadows, crashes or performance drops. Try a warm restart before comparing frame rates.

[Report results](https://github.com/vyksav/4PlayersCoop/issues) with GPU model and VRAM, driver version, Windows version, Series S/X, resolution, cold/warm cache, steps to reproduce, and `(Get-FileHash .\vodka-coop-legacy.exe).Hash`. Include relevant lines from `runtime/logs/play-coop-*.out.log`, `*.err.log` and `runtime/shvi/shvi.log`. Remove personal paths and usernames first.

## Source and build

The [host patch](patches/vodka-legacy-v0.8.11-coop.patch) adds hosted ScriptHook startup, input isolation and camera reservation. Legacy supplies mesh emulation and shader translation. The ScriptHook VI ABI 1.8 core, plugin, configuration and NativeDB are from [4PlayersCoop v2.1.0](https://github.com/vyksav/4PlayersCoop/releases/tag/v2.1.0). The three shipped binary digests are in the Windows ZIP's `SHA256SUMS.txt` and `PROVENANCE.json`.

| Input | SHA-256 |
| --- | --- |
| [Upstream source ZIP by commit](https://codeload.github.com/cgz12345/vodka-legacy/zip/30f6f9ee9aa59cc81ccf232e6c65d6b2c34ae79e) | `c9276a9f8658dd814b602893e0f2aaeda7a29b3b1f7c45d5c1912a1de5846033` |
| Official Legacy runtime ZIP | `cb1c63a2b988ae4f874ca6267bc4fc322448228dffbcb25478d92b30e8e19329` |
| `patches/vodka-legacy-v0.8.11-coop.patch` | `62d663ac34e176926275bf984630418faa10e04ccf8253f59d7154ff4844bbd4` |
| `4PlayersCoop-v2.1.0-Corresponding-Source.zip` | `4bd66043054d1ea26b29b0b51188882f9733733757c92af1c1efeb05bbabcf31` |

Use x64 Developer PowerShell for VS 2022, MSVC v143, Windows SDK, Git, CMake 3.24+, rustup with **rustc 1.98.1** for `x86_64-pc-windows-msvc` and [standalone DXC](https://github.com/microsoft/DirectXShaderCompiler/releases) (tested x64 file version 1.10.2611.19). Keep its DLLs next to `dxc.exe`. Use a **short path** such as `C:\coop` to avoid DXC include path limits. The general [BUILD.md](BUILD.md) and packaging scripts target stable v2.1.0. Use the following commands for Legacy.

### Prepare one source tree

**Matching Corresponding Source ZIP.** Extract `4PlayersCoop-v2.1.0-legacy-test.1-Corresponding-Source.zip`, open PowerShell in its root and run the following. The patches are already applied. Verify the archive's file manifest before renaming anything. The `cc` crate uses a Rust source directory named `target`. To keep it distinct from build output, the ZIP stores it as `target-sources`. The command below restores the original name so Cargo can verify every file offline.

~~~powershell
$work = $PWD.Path
if (Test-Path source/vendor/cc-1.11.3/src/target-sources) {
    Rename-Item -LiteralPath source/vendor/cc-1.11.3/src/target-sources -NewName target -ErrorAction Stop
}
$hostSrc = "$work/source/vodka-legacy"
$env:LARP_FFX_DIR = "$work/source/fidelityfx"
$lock = '--frozen'
~~~

**Checkout.** From this repository's root, use a new work folder and the exact two source archives in the table. The v2.1.0 archive provides the patched C++ sources, including the idle overlay patch. Only its five C++ dependency trees are used. Fetch the pinned FidelityFX inputs with the upstream script.

~~~powershell
$work = $PWD.Path
$rev = '30f6f9ee9aa59cc81ccf232e6c65d6b2c34ae79e'
New-Item -ItemType Directory -Path source -ErrorAction Stop
curl.exe -fL "https://codeload.github.com/cgz12345/vodka-legacy/zip/$rev" -o legacy.zip
curl.exe -fL 'https://github.com/vyksav/4PlayersCoop/releases/download/v2.1.0/4PlayersCoop-v2.1.0-Corresponding-Source.zip' -o core.zip
if ((Get-FileHash legacy.zip).Hash -ne 'c9276a9f8658dd814b602893e0f2aaeda7a29b3b1f7c45d5c1912a1de5846033') { throw 'Legacy source mismatch' }
if ((Get-FileHash core.zip).Hash -ne '4bd66043054d1ea26b29b0b51188882f9733733757c92af1c1efeb05bbabcf31') { throw 'Core source mismatch' }
tar.exe -xf legacy.zip -C source "vodka-legacy-$rev/larp"
if ($LASTEXITCODE) { throw 'Host extraction failed' }
Move-Item -LiteralPath "source/vodka-legacy-$rev/larp" -Destination source/vodka-legacy
tar.exe -xf core.zip source/scripthook-vi source/minhook source/imgui source/zycore source/zydis
if ($LASTEXITCODE) { throw 'Core extraction failed' }
$hostSrc = "$work/source/vodka-legacy"
git -C $hostSrc --git-dir=.git --work-tree=. -c core.autocrlf=false apply --no-index "$work/patches/vodka-legacy-v0.8.11-coop.patch"
if ($LASTEXITCODE) { throw 'Patch failed' }
$env:LARP_FFX_DIR = "$work/source/fidelityfx"
powershell -NoProfile -ExecutionPolicy Bypass -File "$hostSrc/tools/fetch-ffx.ps1" -Dest $env:LARP_FFX_DIR
if ($LASTEXITCODE) { throw 'FidelityFX download failed' }
$lock = '--locked'
~~~

### Compile the host and co-op components

~~~powershell
$env:DXC = 'C:\dxc\bin\x64\dxc.exe'  # adjust to your standalone DXC
$env:LARP_COMMIT = 'v0.8.11-coop-exp.1'
$env:RUSTFLAGS = "--remap-path-prefix=$env:USERPROFILE=/build -C link-arg=/PDBALTPATH:%_PDB%"
Push-Location $hostSrc
try {
    cargo +1.98.1 build $lock --release -p larp --bin larp --target x86_64-pc-windows-msvc
    if ($LASTEXITCODE) { throw 'Host build failed' }
    Copy-Item target/x86_64-pc-windows-msvc/release/larp.exe "$work/vodka-coop-legacy.exe"
    foreach ($filter in 'gameinput::', 'fov::') {
        cargo +1.98.1 test $lock -p larp-hle --lib $filter
        if ($LASTEXITCODE) { throw $filter }
    }
} finally { Pop-Location }

$deps = foreach ($lib in 'minhook','imgui','zycore','zydis') {
    "-DFETCHCONTENT_SOURCE_DIR_$($lib.ToUpperInvariant())=$work/source/$lib"
}
cmake -S probe -B plugin -G 'Visual Studio 17 2022' -A x64 -T v143 -DCMAKE_SYSTEM_VERSION=10.0.22621.0 "-DSHVI_SOURCE_DIR=$work/source/scripthook-vi" -DLARP_BUILD_SHVI_CAMERA_CORE=ON -DFETCHCONTENT_FULLY_DISCONNECTED=ON @deps
if ($LASTEXITCODE) { throw 'Configure failed' }
cmake --build plugin --config Release --target larp_camera_core story_probe coop_regression
if ($LASTEXITCODE) { throw 'Plugin build failed' }
ctest --test-dir plugin -C Release -R '^coop_regression$' --no-tests=error --output-on-failure
~~~

The C++ outputs are `plugin/shvi/Release/shvi_core.dll` and `plugin/Release/story_probe.asi`. For a local build, copy those to `runtime/shvi/` and `runtime/shvi/plugins/` respectively and generate matching binary hashes in both manifests before testing. Compiler versions, paths and timestamps may change the hashes. Keep the official Legacy runtime's shader pack. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for licenses and credits.
