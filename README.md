<div align="center">

# // 4 PLAYERS CO-OP — GTA VI

**Turn GTA VI Story Mode into a seamless 2, 3, or 4-player co-op experience — locally or online via Parsec.**  
*Created by **[@vyksav](https://x.com/vyksav)***

<p>
  <img alt="Players" src="https://img.shields.io/badge/Players-2%20%E2%80%A2%203%20%E2%80%A2%204%20Co--op-F58C1A?style=for-the-badge">
  <img alt="Target" src="https://img.shields.io/badge/Target-GTA%20VI%201.0.2.1%20(LARP)-1F232A?style=for-the-badge">
  <img alt="Scope" src="https://img.shields.io/badge/Mode-Story%20%2F%20Offline%20Only-2EA043?style=for-the-badge">
  <img alt="PRs Welcome" src="https://img.shields.io/badge/PRs-Welcome-3B82F6?style=for-the-badge">
</p>

<p>
  <a href="#preview">Preview</a> •
  <a href="#what-is-4-players-co-op">About</a> •
  <a href="#features">Features</a> •
  <a href="#quick-installation">Install</a> •
  <a href="#play-online-with-friends-parsec">Play Online (Parsec)</a> •
  <a href="#controls">Controls</a> •
  <a href="#known-issues--beta-features">Known Issues</a> •
  <a href="#contact--community">Contact</a>
</p>

</div>

---

## Preview

<div align="center">
  <img src="docs/GTAVI-Coop-Image1.jpg" alt="4 Players Co-op Mod — In-Game Preview 1" width="90%">
  <br><br>
  <table>
    <tr>
      <td width="50%"><img src="docs/GTAVI-Coop-Image2.jpg" alt="4 Players Co-op Mod — In-Game Preview 2" width="100%"></td>
      <td width="50%"><img src="docs/GTAVI-Coop-Image3.jpg" alt="4 Players Co-op Mod — In-Game Preview 3" width="100%"></td>
    </tr>
  </table>
</div>

<div align="center">
  <a href="https://www.youtube.com/watch?v=LuQS2LR_EJQ">
    <img src="https://i.ytimg.com/vi/LuQS2LR_EJQ/hqdefault.jpg" alt="4 Players Co-op video review" width="480">
  </a>
  <br>
  <a href="https://www.youtube.com/watch?v=LuQS2LR_EJQ">Watch the review on YouTube</a>
</div>

---

## What is 4 Players Co-op?

**4 Players Co-op** is an open-source Story Mode mod for **GTA VI** (running on **ScriptHook VI** + **LARP**) that lets you roam, fight, and drive across the world **together with friends on the same screen** — without needing any online servers.

### Play with 2, 3, or 4 Players — Effortlessly
You don't need a full 4-player lobby to enjoy the mod:
- **2 Players:** Spawn `Clone 1` (`P1` + `P2`).
- **3 Players:** Spawn `Clone 1` and `Clone 2` (`P1` + `P2` + `P3`).
- **4 Players:** Spawn all 3 clones (`P1` + `P2` + `P3` + `P4`).
- **Solo Testing:** Enable `Testing` in the Co-op Menu to switch between `P1`–`P4` using a single controller.

The **Dynamic Shared Camera**, **per-player input routing**, **auto-aim**, and **overhead `P1–P4` badges** automatically scale to however many players are active.

---

## Features

| Category | What's Included |
| :--- | :--- |
| **Dynamic Shared Camera** | Automatically frames every active player smoothly, zooms out as the squad spreads out, and adapts when everyone boards the same vehicle. |
| **Per-Player Input Routing** | Mix and match **Controllers (Xbox / PlayStation)** and **Keyboard + Mouse** freely from the in-game menu. |
| **Sticky Auto-Aim & Target Switching** | Active for `P1` when Dynamic Camera is on, and always active for clones — with color-coded lock-on reticles and manual target switching (`Q/E`, `LB/RB`, `L1/R1`, or Right Stick). |
| **Weapons & Shared Pickups** | Real GTA VI weapon loadouts, direct weapon selection per clone, one-click `Copy protagonist weapons`, and ground item pickups with optional **Team** sharing. |
| **Overhead `P1–P4` Badges** | Color-coded player tags anchored directly to each character's `skel_head` bone so they stay locked above heads while running, crouching, or driving. |
| **Vehicles & Squad Safety** | Clones can drive (steering, boost, brake, smooth reverse) or ride as passengers with drive-by shooting. Friendly fire is disabled both ways (`P1 ↔ Clones`). |
| **Revive, Reunite & Break-Free** | Downed clones stay down until manually revived from the menu (`Clone X -> Revive`), auto-reunite on protagonist respawn/arrest/teleport, and can break free from grabs/animals. |
| **Controller-Friendly Overlay Menu** | Translucent dark UI navigable entirely by controller or keyboard (`F8`, `RB + D-Pad Left`, or `L3 + R3`). |

---

## Source and build

- [Source revisions and build instructions](BUILD.md)
- [LARP v1.0.0 release reconstruction](patches/larp-v1.0.0-reconstructed.patch) and [LARP development patch](patches/larp-v1.2.4-coop.patch)
- [ScriptHook VI patch](patches/scripthook-vi-coop.patch) and [MinHook patch](patches/minhook-coop.patch)
- [GPL-3.0-or-later](LICENSE) and [third-party licenses and credits](THIRD_PARTY_NOTICES.md)

## Quick Installation

> **Zero compiling required.** Just drop the release files into your existing LarpCity folder and play.
>
> **Compatibility:** This mod was developed and tested with **LarpCity v1.2.4**. Compatibility with newer versions is not guaranteed.

### Option A — Full Co-op Experience *(Recommended)*
Includes the **Dynamic Shared Camera** and **exclusive host input routing**.

1. Make sure you have a working **LarpCity v1.2.4** setup (with `game-dir.txt` configured via `configure.cmd`).
2. Download **`4PlayersCoop-v1.0-Release.zip`** from the **[Releases](../../releases)** tab.
3. Extract the ZIP directly into your **LarpCity** folder (next to `game-dir.txt` and `bin/`).
4. **Important:** Move `larp-coop.exe` into the `bin/` folder of your LarpCity installation. Leaving it in the root folder may cause a startup failure (exit code 1).
5. Double-click **`Play-Coop.cmd`** to launch GTA VI with Co-op enabled.

### Option B — Plugin Only *(Existing ScriptHook VI Setup)*
If you already run ScriptHook VI on your own LARP host:
1. Copy `runtime/shvi/plugins/story_probe.asi` into your `shvi/plugins/` directory.
2. *(Note: Dynamic Camera and exclusive protagonist device routing require `larp-coop.exe` from Option A.)*

---

## Play Online with Friends (Parsec)

Want to play with friends over the internet? You don't need any networking setup — we strongly recommend using a low-latency remote desktop tool like **[Parsec](https://parsec.app/)** (or **Moonlight + Sunshine**):

1. Launch the game on the host PC using **`Play-Coop.cmd`**.
2. Invite 1, 2, or 3 friends to your **Parsec** room.
3. In Parsec's host permissions, grant each friend access **only to the device they will play with**:
   - **Gamepad only** for controller players.
   - **Keyboard / Mouse** if one friend plays on keyboard.
4. Press **`F8`** (or **`RB + D-Pad Left`** / **`L3 + R3`**) to open the Co-op Menu:
   - Create `Clone 1` (and `Clone 2` / `Clone 3` as needed).
   - Assign each friend's controller or keyboard under **`Clone X -> Device`**.
   - Assign your own controller/keyboard under **`Protagonist -> Device`**.
   - Turn on **`Dynamic camera`**.
5. Jump in — your friends don't need to install the game or any mod files!

---

## Controls

### Co-op Menu
| Action | Keyboard | Controller |
| :--- | :--- | :--- |
| **Open / Close Menu** | `F8` | `RB + D-Pad Left` or `L3 + R3` |
| **Navigate** | `Arrow Keys` | `D-Pad` or `Left Stick` |
| **Confirm / Select** | `Enter` | `A` / `Cross` |
| **Back / Close** | `Backspace` | `B` / `Circle` |

### Gameplay
| Action | Keyboard | Controller |
| :--- | :--- | :--- |
| **Move / Drive** | `W A S D` | `Left Stick` / `RT` & `LT` |
| **Aim / Fire** | `Right Click` / `Left Click` *(or `C` / `G`)* | `LT` (`L2`) / `RT` (`R2`) |
| **Switch Auto-Aim Target** | `Q` / `E` | `LB` / `RB` (`L1` / `R1`) or `Right Stick` |
| **Cycle Weapon (Clones)** | `Tab` | `LB` / `L1` |
| **Enter / Exit Vehicle** | `F` | `Y` / `Triangle` |
| **Jump** | `Space` | `A` / `Cross` |
| **Break Free (Grabs / Animals)** | `Space` / `E` | `X` / `Square` / `B` / `Circle` |

---

## Known Issues & Beta Features

- **Appearance Borrowing (`[Beta]`):** Reusing a live street NPC (`Clone X -> Change appearance (NPC)`) can cause vehicle ejection/carjacking or ambient AI quirks. **Default Jason clones are recommended for the cleanest experience.**
- **Story Characters (`[Beta]`):** Characters shown under `Clone X -> Story Characters` depend on your current story progress. In early chapters, only registered characters appear and some (such as Lucia before her wardrobe streams in) may appear without textures.
- **Intermittent Host/Engine Crashes:** Under LARP, occasional worker-thread crashes (`0xc0000005` in the host image) can occur independently of the mod, especially with 3 active clones during heavy streaming.
- **Target Build:** Built and verified for GTA VI Xbox Series build `1.0.2.1` (PE timestamp `1794606036`) under LARP `1.2.4` + ScriptHook VI.

---

## Contributing & Bug Reports

This is a community-driven project — **anyone is welcome to report a bug, suggest a feature, or open a Pull Request!**

- **Report a Bug:** Open an issue in the **[Issues](../../issues)** tab and attach your `shvi.log` (plus `crashes.log` if the game crashed).
- **Contribute Code:** Check out **[CONTRIBUTING.md](CONTRIBUTING.md)** for repository layout, MSBuild instructions, and how to run the offline regression suite (`coop_regression.exe`).

---

## Contact & Community

Have questions, feedback, or clips of your co-op sessions? Reach out anytime:

- **X / Twitter:** [@vyksav](https://x.com/vyksav)
- **Fluxer:** `vyksav#5238`
- **GitHub:** Open an [Issue](../../issues) or [Pull Request](../../pulls)

---

<div align="center">
  <sub>
    Offline single-player story mode research project. Contains no proprietary game files.<br>
    Not affiliated with or endorsed by Rockstar Games or Take-Two Interactive.
  </sub>
</div>
