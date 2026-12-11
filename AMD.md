# 4PlayersCoop for larp-amd 4.6

This is a Windows x64 test build for [issue #3](https://github.com/vyksav/4PlayersCoop/issues/3). Its host is based on [`iceboerg00/larp-amd`](https://github.com/iceboerg00/larp-amd), tag [`amd-4.6`](https://github.com/iceboerg00/larp-amd/releases/tag/amd-4.6), commit [`d9a350dc94b0305226d192ade6d98bbee9133160`](https://github.com/iceboerg00/larp-amd/commit/d9a350dc94b0305226d192ade6d98bbee9133160). AMD hardware and in-game validation are pending.

## Install and test

1. Download the upstream `larp-amd-4.6.zip` from the [amd-4.6 release](https://github.com/iceboerg00/larp-amd/releases/tag/amd-4.6) and extract it into a fresh folder. Run its `configure.cmd`, or supply an absolute game folder path in `game-dir.txt`. The path must contain the supported Xbox Series `game_scarlett_master.exe` with PE timestamp `1794606036`.
2. Extract the 4PlayersCoop AMD **Windows ZIP** into that same folder, beside `game-dir.txt`, `options.ini` and `bin/`. It adds `bin/larp-coop-amd.exe`, `bin/shader-replace-coop-amd/`, and the co-op core, plugin and native table under `runtime-coop-amd/shvi/`. The upstream AMD installation supplies the graphics and input runtime libraries.
3. Double-click **`Play-Coop-AMD.cmd`** for Series X. For Series S, run `./Play-Coop-AMD.cmd -SeriesS` from PowerShell in that folder. The AMD launcher reads the AMD `options.ini` and uses separate `cache-coop-amd/` and `profile-coop-amd/` directories. If you want to test with existing saves, copy `data/7952987A/` into `profile-coop-amd/data/7952987A/` while the game is closed. The AMD launcher uses XeSS only when its runtime is already present in `bin/xess/`.
4. In Story Mode, verify that **F8** opens the co-op menu. Create a clone, assign a separate controller or keyboard to each player, and confirm that inputs stay with the assigned character. Enable **Dynamic Camera** and walk apart and back together. For the existing single-device Testing menu, start with `./Play-Coop-AMD.cmd -Demo`.
5. Check `profile-coop-amd/logs/play.log` for `AMD GPU detected` and the ScriptHook hosted-start message. Check `runtime-coop-amd/shvi/shvi.log` for plugin startup. Keep AMD options such as `wave_lanes` at their upstream defaults for the first comparison.
6. Check the two shader hashes from the issue, `a26a38d61f256901` and `b22e16a178976e1b`, for translation or dropped-draw errors. Compare image quality and performance with plain `amd-4.6` on the same GPU and driver. A fresh AMD co-op cache starts cold. Restart with the same executable and settings to check whether subsequent launches reuse it.

When reporting a result, include the GPU model, driver version, Series X or S, the AMD EXE SHA-256 and relevant log lines. Check log excerpts for personal paths before sharing them.

## Source and build

The [AMD patch](patches/larp-amd-4.6-coop.patch) ports the host startup and shared controller/keyboard routing from PR #5 onto the AMD base. It keeps AMD's renderer, pipeline and shader translator code. Two replacement shaders rename a local `matrix` variable for DXC compatibility. The Windows ZIP uses the same ScriptHook VI core and `story_probe.asi` as the tracked runtime. The AMD host uses the existing hosted-start export and the existing input page layout. The plugin and core still implement the dynamic camera together.

The upstream source ZIP downloaded for this build has SHA-256 `eff5be0e63bffb87604a8d6be0a4c16d2d97ad46b54af1f71962a892ea777b3e`. The upstream **runtime** ZIP has SHA-256 `a8f9c2b57d41147a440cc2aa4217c815f78dd9d48d56d27da0259304f5351a1b`. The AMD test package includes `SHA256SUMS.txt` for its three native binaries.

The Release x64 build and offline co-op C++ regression suite passed. The Rust GameInput suite passed 29 tests and skipped two that require a PlayStation controller. The upstream shader manifest did not match the pinned translation sources, so the build reports that the shader cache keys on the source fingerprint. Verify cache reuse on an AMD system using the restart check above.

- **From the corresponding source ZIP:** extract it and set `$work = (Get-Location).Path` in PowerShell. The AMD patch and all the build sources are already staged under `source/`.
- **From a checkout:** follow [Obtain the source](BUILD.md#obtain-the-source). Use a fresh `$work` such as `probe/build/amd-host`, set `$larpPatch` to `larp-amd-4.6-coop.patch`, and replace the `Get-PinnedSource larp ...` line with the command below. Use the same ScriptHook VI, MinHook, ImGui, Zycore and Zydis pins as `BUILD.md`.

```powershell
Get-PinnedSource larp iceboerg00/larp-amd d9a350dc94b0305226d192ade6d98bbee9133160
```

Set `$env:LARP_RELEASE_VERSION = '4PlayersCoop-amd-4.6'` and follow [Compile](BUILD.md#compile) for Release x64. The packager names the Rust output `larp-coop-amd.exe` and includes the AMD shader replacements compiled under `source/larp/target/shader-replace`.

```powershell
python scripts/package-release.py --work $work --version amd-4.6-test --amd
Get-FileHash -Algorithm SHA256 "$work/dist/*.zip"
```

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for licenses and credits. The archives include the pinned fork's GPL text and notices. The packaged inputs exclude game files and vendor runtime DLLs supplied by the upstream AMD installation.
