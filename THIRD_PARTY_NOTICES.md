# Licenses and credits

4PlayersCoop-owned code and the co-op changes authored for this project are licensed under **GPL-3.0-or-later**, at your option. See [LICENSE](LICENSE) for the GNU General Public License version 3. Upstream code and third-party material retain their original licenses and copyright notices.

## VODKA (and LARP upstream heritage)

- **Vodka Legacy v0.8.11** by cgz12345 and contributors, [commit `30f6f9ee9aa59cc81ccf232e6c65d6b2c34ae79e`](https://github.com/cgz12345/vodka-legacy/tree/30f6f9ee9aa59cc81ccf232e6c65d6b2c34ae79e), **GPL-3.0-or-later**, is the host base for [v2.1.0-legacy-test.1](LEGACY.md). Its no-mesh renderer builds on Vodka 0.8.1. See the [fork's credits](https://github.com/cgz12345/vodka-legacy/releases/tag/v0.8.11), including OldWolf, Carl, the Vodka and LARP teams, and the [LARP contributors and license](https://github.com/cgz12345/vodka-legacy/blob/30f6f9ee9aa59cc81ccf232e6c65d6b2c34ae79e/larp/README.md#credits-contributors--license). The Legacy source ZIP preserves `source/vodka-legacy/LICENSE` and the upstream README.
- **AMD FidelityFX SDK 2.4.0** frame interpolation shader sources, copyright © 2026 Advanced Micro Devices, Inc., under MIT. The Legacy source ZIP includes the [pinned SDK inputs](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/tree/7539ae8b6568ad29ed78a753404351daf3b5cca7) in `source/fidelityfx/`. Both Legacy packages include the notice in `licenses/FidelityFX-SDK-MIT.txt`.
- **VODKA v0.7.3** by skuza and contributors, based on CNF LARP, LarpCity / LARP, and VIctory. The upstream base is [skuza-oss/vodka `bd9b7c28`](https://github.com/skuza-oss/vodka/tree/bd9b7c28d36625fc541f960445a4099ea6f001ff), under **GPL-3.0-or-later**. See the [VODKA license text](licenses/VODKA-GPL-3.0.txt), the [upstream credits](https://github.com/skuza-oss/vodka/blob/bd9b7c28d36625fc541f960445a4099ea6f001ff/README.md#license-and-credits) (covering VIctory, XCL, Darner, CNF-larp, Community Enhanced larp, VI-Ultrawide, OceanDrive, GIMZZY, Tequila, DropItLikeItsHot, MiniXS, Boxon, and LarpCity contributors), and the historical [LarpCity / LARP GPL-3.0 license text](licenses/LARP-GPL-3.0.txt). [BUILD.md](BUILD.md) describes the patched host (`vodka-coop.exe`). The matching source ZIP includes the consolidated patch and prepared sources.
- **D3D12 Memory Allocator 3.3.0**, Advanced Micro Devices, Inc. and contributors, under MIT. The upstream notices also credit Microsoft DirectX Graphics Samples and AMD Vulkan Memory Allocator. See [license](licenses/D3D12MA-MIT.txt) and [notices](licenses/D3D12MA-NOTICES.txt).
- **NVIDIA Image Scaling**, NVIDIA Corporation and affiliates, under MIT. See [license](licenses/NIS-MIT.txt).
- **libdeflate 1.27**, copyright © 2016 Eric Biggers / © 2024 Google LLC, under MIT. See [license](licenses/libdeflate-1.27-MIT.txt).
- **Opus 1.5.2**, copyright © 2001–2023 Xiph.Org, Skype Limited, Octasic, Jean-Marc Valin, Timothy B. Terriberry, CSIRO, Gregory Maxwell, Mark Borgerding, Erik de Castro Lopo, Mozilla, Amazon, under BSD-3-Clause. See [license](licenses/Opus-1.5.2-BSD-3-Clause.txt).
- **Rust dependencies** are pinned by VODKA's upstream `Cargo.lock`. Examples include `iced-x86` (MIT), `mimalloc` and `libmimalloc-sys` (MIT), `opus-pure` (BSD-3-Clause), `zlib-rs` (Zlib), `fast-bcpack` (MIT OR Apache-2.0), and crates with MIT, Apache-2.0, Unicode-3.0, CC0, MIT-0 or Unlicense terms or options. The build source bundle includes the pinned crates, their manifests and license files. The binary distribution includes their notices and license texts under `licenses/rust/`, including notices for build dependencies.
- **Rust standard library**, from Rust `1.98.1`. See the [toolchain's library copyright and license notices](licenses/Rust-1.98.1-COPYRIGHT-library.html).

### Supplemental Rust notices

The registry packages omit the repository-level MIT texts. The notices below come from the commits recorded in each crate's `.cargo_vcs_info.json` and are included verbatim in both packages.

- [iced-x86 1.22.0](licenses/iced-x86-1.22.0-MIT.txt) from [icedland/iced](https://github.com/icedland/iced/blob/cae65b1e90451f22c65f580d4acc752c8a486754/LICENSE.txt).
- [valuable 0.1.1](licenses/valuable-0.1.1-MIT.txt) from [tokio-rs/valuable](https://github.com/tokio-rs/valuable/blob/9efc29b6e58cef28f6566a47aa7e142a55fead77/LICENSE).

## ScriptHook VI

- **ScriptHook VI 0.1.0**, copyright © 2026 the ScriptHook VI contributors, under GPL-3.0-or-later. The co-op core and plugin use the pinned ScriptHook VI source (`78032d49a1e67941f370962707bb324670f82ca1`), including the SDK and trainer headers, with co-op ABI 1.8 and idle overlay patches. See the [license text](licenses/ScriptHook-VI-GPL-3.0.txt) and the patches in the source ZIP.
- **MinHook 1.3.4**, copyright © 2009–2017 Tsuda Kageyu, with Hacker Disassembler Engine portions copyright © 2008–2009 Vyacheslav Patkov, under BSD-2-Clause. The modified trampoline is in the MinHook patch in that ZIP. See the [complete upstream notices](licenses/MinHook-BSD-2-Clause.txt).
- **Dear ImGui 1.93.0**, copyright © 2014–2026 Omar Cornut, under MIT. See the [license text](licenses/Dear-ImGui-MIT.txt) and [embedded stb notices](licenses/Dear-ImGui-stb-NOTICES.txt). Its default fonts include [ProggyClean](licenses/ProggyClean-MIT.txt) and [ProggyForever](licenses/ProggyForever-MIT.txt), both under MIT. See [Dear ImGui's upstream font credits](https://github.com/ocornut/imgui/blob/c1aaac65e896a45f81f47a4d68f9959e0f86c859/docs/FONTS.md#creditslicenses-for-fonts-included-in-repository).
- **Zycore 1.5.2 and Zydis 4.1.1**, Florian Bernd and Joel Höner, under MIT. These are dependencies of upstream NativeDB tools. See the [Zycore license](licenses/Zycore-MIT.txt) and [Zydis license](licenses/Zydis-MIT.txt).

## NativeDB data

`runtime/shvi/natives/1794606036.json` contains **GTA VI NativeDB from ScriptHook VI**, licensed under **CC BY 4.0** for the rights held by its contributors. It is an unmodified copy of `native_table_full.json` from ScriptHook VI `78032d49a1e67941f370962707bb324670f82ca1` shipped under its runtime filename. See the [license](licenses/NativeDB-CC-BY-4.0.txt) and the [upstream notes on attribution and data provenance](licenses/NativeDB-README.md).

The stable package uses an existing VODKA v0.7.3 installation. The Legacy test package uses the separate Vodka Legacy v0.8.11 runtime and its shader pack. Game files, game assets, and separately supplied DirectX Agility SDK, Visual C++ Redistributable, DLSS, Streamline, MFG-Unlocker, XeSS, and FSR binaries are outside both packages. GTA VI and third-party trademarks are subject to their owners' rights.

## Corresponding Source and changes

For v2.1.0-legacy-test.1 (December 2026), 4PlayersCoop adapted host startup, shared input routing and scene camera reservation to Vodka Legacy. The native core, plugin and NativeDB come from 4PlayersCoop v2.1.0. The matching Legacy source ZIP contains the modified trees, patches, vendored crates and rebuild instructions in `LEGACY.md`.

4PlayersCoop modified VODKA v0.7.3 (host, input bridge, vehicle camera routing, pause isolation, and scene camera reservation), ScriptHook VI (co-op core, trainer, ABI 1.8, and idle overlay skip), and MinHook (trampoline) for v2.0.0, December 2026. The source ZIP includes the patches and modified trees. `PROVENANCE.json` identifies the matching source archive and build date. Obtain it alongside the Windows ZIP from the same distributor at no additional charge. Preserve these notices and the GPL terms when redistributing.
