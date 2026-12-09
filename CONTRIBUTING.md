# Contributing to 4 Players Co-op Mod

Pull requests, bug reports, and feature ideas are very welcome!

## Repository Layout

- `probe/story_probe.cpp` — Main ScriptHook VI co-op plugin (clone lifecycle, input handling, auto-aim, weapons/pickups, dynamic camera bridge, overhead badges).
- `probe/coop_menu.h` — Co-op overlay menu structure, pages, and custom renderer.
- `probe/coop_input_bridge.h` / `probe/coop_input_bridge.cpp` — Shared input routing bridge between the plugin and `larp-coop.exe`.
- `probe/build/coop_regression.cpp` & `probe/build/bridge_regression.cpp` — Offline regression test suite.
- `scripts/launch-coop.ps1` & `Play-Coop.cmd` — English plug-and-play launcher.
- `runtime/shvi/` — Clean ScriptHook VI runtime (`shvi_core.dll`, native table `1794606036.json`, and compiled `plugins/story_probe.asi`).

## Building Locally (Windows / Visual Studio 2022)

1. Place the **ScriptHook VI SDK** under `external/` matching the include path in `probe/CMakeLists.txt`.
2. Build `story_probe.asi` and the regression test executable in Release x64 using CMake / MSBuild:
   ```powershell
   & "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" probe/build/story_probe.vcxproj /p:Configuration=Release /p:Platform=x64 /m /nologo
   & "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" probe/build/regression/coop_regression.vcxproj /p:Configuration=Release /p:Platform=x64 /m /nologo
   .\probe\build\regression\Release\coop_regression.exe
   ```
3. Ensure `coop_regression.exe` prints `All co-op regression checks passed.` before opening a PR.

## Pull Request Guidelines

- Keep all code, comments, UI text, and docs in **English**.
- Never commit game assets, saves (`profile/`), build artifacts (`*.obj`, `*.pdb`), or logs (`*.log`).
- Describe clearly what your PR fixes or adds and how you tested it in-game.
