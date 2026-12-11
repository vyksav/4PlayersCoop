# Licenses and credits

4PlayersCoop-owned code and the co-op changes authored for this project are licensed under **GPL-3.0-or-later**, at your option. See [LICENSE](LICENSE) for the GNU General Public License version 3. Upstream code and third-party material retain their original licenses and copyright notices.

## LARP

- **LarpCity / LARP** by its contributors, based on CNF LARP and VIctory. The upstream base is [LarpCity v1.2.4](https://github.com/larpcity/larp/tree/00af3db58c7dd218888584cac1f94c7232286f49), under GPL-3.0-or-later. See the [upstream credits](https://github.com/larpcity/larp/blob/00af3db58c7dd218888584cac1f94c7232286f49/README.md#credits-contributors--license) and [license text](licenses/LARP-GPL-3.0.txt). [BUILD.md](BUILD.md) explains how to build with the [reconstructed v1.0.0 patch](patches/larp-v1.0.0-reconstructed.patch) or the [development patch](patches/larp-v1.2.4-coop.patch).
- **D3D12 Memory Allocator 3.3.0**, Advanced Micro Devices, Inc. and contributors, under MIT. The upstream notices also credit Microsoft DirectX Graphics Samples and AMD Vulkan Memory Allocator. See [license](licenses/D3D12MA-MIT.txt) and [notices](licenses/D3D12MA-NOTICES.txt).
- **NVIDIA Image Scaling**, NVIDIA Corporation and affiliates, under MIT. See [license](licenses/NIS-MIT.txt).
- **Rust dependencies** are pinned by the upstream `Cargo.lock`. Examples include `iced-x86` (MIT), `mimalloc` and `libmimalloc-sys` (MIT), `opus-pure` (BSD-3-Clause), `zlib-rs` (Zlib), and crates with MIT, Apache-2.0, Unicode-3.0, CC0, MIT-0 or Unlicense terms or options. The build source bundle includes the pinned crates, their manifests and license files. The binary distribution includes their notices and license texts under `licenses/rust/`, including notices for build dependencies.
- **Rust standard library**, from Rust `1.98.1`. See the [toolchain's library copyright and license notices](licenses/Rust-1.98.1-COPYRIGHT-library.html).
- **AMD host variant.** The separate host builds from [iceboerg00/larp-amd `amd-4.6`](https://github.com/iceboerg00/larp-amd/tree/d9a350dc94b0305226d192ade6d98bbee9133160), under GPL-3.0-or-later. The AMD packages retain the pinned fork's license, README credits, and D3D12 Memory Allocator and NVIDIA Image Scaling notices in `licenses/larp-amd/`. See [AMD.md](AMD.md) for build details.

## ScriptHook VI

- **ScriptHook VI 0.1.0**, copyright © 2026 the ScriptHook VI contributors, under GPL-3.0-or-later. The co-op core and plugin use the [pinned `modpapi/scripthook-vi` source](https://github.com/modpapi/scripthook-vi/tree/78032d49a1e67941f370962707bb324670f82ca1), including the SDK and trainer headers. See the [license text](licenses/ScriptHook-VI-GPL-3.0.txt) and the [co-op patch](patches/scripthook-vi-coop.patch).
- **MinHook 1.3.4**, copyright © 2009–2017 Tsuda Kageyu, with Hacker Disassembler Engine portions copyright © 2008–2009 Vyacheslav Patkov, under BSD-2-Clause. The modified trampoline is in the [MinHook patch](patches/minhook-coop.patch). See the [complete upstream notices](licenses/MinHook-BSD-2-Clause.txt).
- **Dear ImGui 1.93.0**, copyright © 2014–2026 Omar Cornut, under MIT. See the [license text](licenses/Dear-ImGui-MIT.txt) and [embedded stb notices](licenses/Dear-ImGui-stb-NOTICES.txt). Its default fonts include [ProggyClean](licenses/ProggyClean-MIT.txt) and [ProggyForever](licenses/ProggyForever-MIT.txt), both under MIT. See [Dear ImGui's upstream font credits](https://github.com/ocornut/imgui/blob/c1aaac65e896a45f81f47a4d68f9959e0f86c859/docs/FONTS.md#creditslicenses-for-fonts-included-in-repository).
- **Zycore 1.5.2 and Zydis 4.1.1**, Florian Bernd and Joel Höner, under MIT. These are dependencies of upstream NativeDB tools. See the [Zycore license](licenses/Zycore-MIT.txt) and [Zydis license](licenses/Zydis-MIT.txt).

## NativeDB data

`runtime/shvi/natives/1794606036.json` contains **GTA VI NativeDB from ScriptHook VI**, licensed under **CC BY 4.0** for the rights held by its contributors. It is an unmodified copy of [`native_table_full.json`](https://github.com/modpapi/scripthook-vi/blob/78032d49a1e67941f370962707bb324670f82ca1/nativedb/db/1794606036/native_table_full.json) shipped under its runtime filename. See the [license](licenses/NativeDB-CC-BY-4.0.txt) and the [upstream notes on attribution and data provenance](licenses/NativeDB-README.md).

The mod package uses an existing LarpCity installation. Game files, game assets, and separately supplied DirectX Agility SDK, Visual C++ Redistributable, DLSS, and FSR binaries are outside this package. GTA VI and third-party trademarks are subject to their owners' rights.
