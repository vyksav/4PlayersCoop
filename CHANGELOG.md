# Changelog

All notable changes to 4PlayersCoop are documented here, following [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

### Added

- Optional **P2-P4 Classic Walk** setting for walking at full stick deflection while keeping explicit sprint controls. While enabled, sprinting uses a longer movement target to prevent repeated slowing. The option defaults to off and persists in `coop.ini`.

## [2.1.0]

Stable release for VODKA v0.7.3. Includes the gameplay changes tested in v2.0.3-beta and v2.0.4.

### Added

- Drive-by shooting, weapon cycling and shared-vehicle rumble for P2–P4 drivers, plus assisted aiming for P1 passengers.
- Controller shortcut for Dynamic Camera and six menu shortcut presets. P2–P4 keep previous weapons when receiving new ones.

### Fixed

- Improved coasting, braking, reboarding, on-foot turns and targeting. Drivers retain camera control while P1 aims or uses the 2D phone.
- Reduced repeated aiming tasks and prevented stale cleanup after seat changes to lower crash risk.

## [2.0.4]

Beta for VODKA v0.7.3. The stable release at the time was v2.0.2.

### Fixed

- P2–P4 retain camera control while driving, including when P1 carries a throwable. P1 can still aim from a passenger seat.
- Releasing the accelerator keeps the car on course. Braking uses vehicle speed to avoid switching into reverse too early.
- Reduced a recurring crash risk during co-op combat by avoiding repeated aim tasks on foot and in vehicles. Changing seats now discards pending aim cleanup from the previous seat.

## [2.0.3-beta]

> **Pre-release testing build:** Community preview toward `v2.1.0`. `v2.0.2` was the stable release during testing.

### Added

- **Controller Dynamic Camera toggle (`LB/L1 + R3`)**: toggle Dynamic Camera directly from any controller without opening the Co-op Menu.
- **Configurable Menu shortcut (`Menu shortcut` in F8 menu / `menu_shortcut` in `coop.ini`)**: six presets (`LB/L1 + D-pad Left` [new default, avoids GTA VI focus meter `L3+R3` and VISE's `RB/R1 + D-pad Left`], `RB/R1 + D-pad Left`, `LB/L1 + D-pad Down`, `RB/R1 + R3`, `L3 + R3`, and `Keyboard (F8)`).
- **Driver drive-by shooting for P2–P4**: hold `LB/L1` (or `RMB` on keyboard) to aim with the auto-aim reticle, press `RB/R1` or `B/Circle` while aiming (or `LMB`/`G` on keyboard) to fire with real finite ammunition & reload tracking when Infinite Ammo is off, and press `X/Square` (`Tab` on keyboard) to cycle firearms.
- **Persistent multi-weapon clone arsenal**: granting additional weapons/loadouts to P2–P4 from the menu now accumulates them instead of erasing the previous weapon.
- **Assisted auto-aim for P1 passenger**: when a clone (P2–P4) drives a shared vehicle, P1 uses the same auto-aim + reticle system as P2–P4 (while keeping throwables like C4 native and preserving P1's weapon wheel when holding `LB/L1` or `Tab`), keeping camera control with the driver.
- **Shared-vehicle driver rumble (`vodka-v0.7.3-coop.patch`)**: mirrors native vehicle vibration (`motor_targets`) to the clone driver's controller (XInput or PlayStation HID) while driving a shared vehicle with P1.

### Fixed

- **Re-boarding shared vehicle bug (`v2.0.2`)**: fixed P2–P4 getting placed in the back seat (or conflicting with `exclusiveDriver`) when exiting the driver seat with P1 as passenger and re-boarding the empty driver seat.
- **Driver camera control when P1 opens the phone in a shared vehicle**: cuts native look routing so P2's right stick no longer moves P1's 3D phone, and adds right-stick/mouse orbit + Look Behind (`R3`) directly to the phone chase camera.
- **Auto-aim accuracy on prone, crouching, and seated targets**: resolves real torso bones for all human NPCs (and head bone `SKEL_Head` for targets seated inside vehicles), excludes occupants of the shooter's own vehicle, and prioritizes nearby on-foot pedestrians over passing traffic.
- **P2–P4 on-foot reversal responsiveness**: tightened walk-task refresh to `35 ms` with direct straight-walk heading on sharp reversals (`> 1.2 rad`).

### Known limitations (beta)

- While P1 sits as a passenger and a clone drives, GTA VI's native passenger camera may still zoom slightly at low speeds, and P1 does not play the lean-out arm animation while native drive-by controls are suppressed.

## [2.0.2]

### Added

- **2D Phone Overlay in Dynamic Camera (`coop_phone_bridge.inl`)**: captures GTA VI's live `512×1024` cellphone render target in D3D12 and renders it as a crisp 2D picture-in-picture overlay (with 2×2 RGSS supersampling, rounded bezel, and UNORM + HDR/scRGB support) in the bottom-right corner while Dynamic Camera stays active, plus automatic fallback to pausing Dynamic Camera if no capture arrives.
- **In-vehicle 2D phone chase view**: when P1 opens the phone inside a shared vehicle in `2D Overlay` mode, holds the vehicle's chase camera pose (with render-frame velocity extrapolation) and displays the 2D phone overlay so the driver can keep driving without GTA VI switching to first-person phone view.
- **Menu setting `Phone (Dynamic Cam)`**: persisted in `coop.ini` (`phone_camera_mode`) with `2D Overlay` (default), `Pause Camera`, and `Off` modes.

### Fixed

- **P2–P4 breaking into parked cars**: secondary players now unlock locked parked vehicles (`GET_VEHICLE_DOOR_LOCK_STATUS` / `SET_VEHICLE_DOORS_LOCKED`) and remove the driver-side window (`REMOVE_VEHICLE_WINDOW`) when entering unoccupied locked cars instead of failing to open them.
- **P2–P4 boarding P1's vehicle**: prioritizes an available passenger seat in the protagonist's vehicle within 10 m unless another car is right next to the clone (< 3 m).
- **Morality / crime penalties in PvP**: disables wanted-level escalation on the shared player relationship group (`SET_RELATIONSHIP_GROUP_AFFECTS_WANTED_LEVEL`), omits P1 as bullet owner on assisted shots targeting allied clones with Friendly Fire enabled, and suppresses crime triggers during close-range clone combat (`SUPPRESS_CRIME_THIS_FRAME`).

## [2.0.1]

### Fixed

- **DX12 overlay FPS drop (`shvi-idle-overlay.patch`)**: decoupled the ScriptHook VI overlay command-allocator ring from the swap-chain buffer count (using a 6-slot ring), eliminating multi-millisecond `WaitFence` GPU stalls on `Present()` when HUD bars and player tags are active (~7–9.5 ms/frame down to ~0.1–0.3 ms/frame).
- **Dynamic Camera smoothness**: synchronized camera `dt` with `GET_FRAME_TIME()` (with microsecond wall-clock fallback), tightened player tracking while keeping zoom smooth, reset stale camera poses after exiting shared vehicles or large teleports, and replaced the 6-second idle-cam poke with a balanced 20-second pulse that suppresses orbit jitter.
- **P2–P4 vehicle driving**: switched full-throttle driving to GTA VI's straight full-throttle temp action (`34`, matching P1 top speed without overwriting steering), switched foot braking to `24` (leaving handbrake `6` strictly for handbrake input), converted `SET_VEHICLE_STEER_BIAS` to speed-attenuated radians with rate-limited turn-in and fast centering for both keyboard and controllers, fixed reverse double-steering and 0 ms speed-measurement glitches, and kept stationary/coasting temp actions alive so ambient traffic AI cannot hijack the wheel.
- **P2–P4 on-foot movement**: added smooth analog walk-speed mapping (`0.25`–`2.0` + `3.0` sprint) with smoothed pace ramping and tighter navmesh lookahead (`4.5 m`) so clones move freely around walls and tight spaces.
- **Driver camera in Testing mode**: kept driver camera routing aligned with the active Testing device while preserving P1 free-aim camera control from passenger seats.

## [2.0.0]

> **Compatibility note:** `v2.0.0` migrates 4PlayersCoop from LarpCity 1.2.4 to **VODKA v0.7.3** (`x86-64-v3`). It is not compatible with LARP v1.2.4; LARP users should stay on [v1.1.0](https://github.com/vyksav/4PlayersCoop/releases/tag/v1.1.0).

### Added

- Full migration to **VODKA v0.7.3** (`skuza-oss/vodka` `bd9b7c28`) with an `x86-64-v3` fat-LTO co-op host (`vodka-coop.exe`) and updated `Play-Coop.cmd` / `scripts/launch-coop.ps1` supporting both portable and installed VODKA configurations (`launcher-config.json`).
- Simultaneous **XInput + native PlayStation HID** (DualShock 4 / DualSense) controller routing with stable slot retention across reconnects and isolated motor targets.
- **Idle overlay optimization** (`shvi-idle-overlay.patch`) for ScriptHook VI core, skipping unnecessary DX12 overlay passes when nothing is drawn.
- **Driver-owned vehicle camera control**: whichever player (P1–P4) drives the vehicle moves the vehicle camera (`Right Stick` / `R3` or `Mouse` / `C`), while P1 retains aim camera control when free-aiming from a passenger seat.
- **Pause isolation**: only P1 (on P1's assigned device) and Keyboard (`Esc` / `P`, even when assigned to another player) can open the pause menu; P2–P4 controllers cannot pause the game.
- **Passenger seat hold & voluntary wheel shuffle**: passengers remain in their seat when the driver exits and can move voluntarily to a vacant driver seat from the front passenger seat by pressing accelerate (`W` or `RT`/`R2`).
- **P2–P4 NPC carjacking**: boarding a vehicle driven by an NPC targets the driver seat and pulls the NPC out just like P1, while ally-driven or ally-reserved vehicles always place teammates in free passenger seats.
- **Story Characters skin swapping**: direct 64-bit ModelKey spawning for Jason and Lucia (with accurate protagonist default labels and in-place spawning) plus async PersChar + ModelKey fallback for unlocked story characters.
- `F6` shortcut for Dynamic Camera (`Shift+F6` preserves VODKA's cursor lock) and live movement while the Co-op Menu is open.
- Automated Rust unit tests (`gameinput::`, `first_person_fov::`) integrated into the release build alongside all CTest suites (`shvi_tests`, `trainer_logic`, `overlay_warp_*`, `coop_regression`).

### Changed

- Clones now spawn directly in formation during creation instead of teleporting after spawn, avoiding a game-thread stall on VODKA.
- VODKA's custom first-person FOV scene hook is reserved for ScriptHook VI in co-op mode so Dynamic Camera installs cleanly on startup.
- Paired Windows x64 and Corresponding Source packaging (`scripts/upstream.json`, `prepare.py`, `stage.py`, `build.py`, `bundles.py`, `package-release.py`) now targets VODKA v0.7.3 with consolidated patches, vendored Rust dependencies, and updated third-party notices (`VODKA`, `libdeflate`, `Opus`).

### Fixed

- Fixed a VODKA deadlock/crash when borrowing an NPC's appearance (`Change appearance (NPC) [Beta]`) by skipping the blocking task-teardown path in `SET_ENTITY_COORDS_NO_OFFSET` (`keepTasks=true`) and transforming the clone in-place at its own position.
- Fixed the NPC appearance picker (`Beta`) missing nearby NPCs past ped pool index 128, double-confirming on controller open, or dropping fast keyboard taps, and increased scan radius to 35 m.
- Fixed inverted Jason/Lucia model-key constants so Story Characters labels and spawns match the active protagonist.
- Fixed P1 displacing a clone driver or taking over the wheel automatically when a clone driver exits a shared vehicle.
- Fixed P2–P4 boarding NPC-driven vehicles as passengers instead of carjacking the NPC driver.

## [1.1.0]

### Added

- Configurable health bars for P1–P4 on the side HUD, overhead or both. Bars can be hidden independently of player tags.
- Ammo Display with total ammunition, reload, unarmed and empty states. Optional Infinite Ammo gives P2–P4 unlimited reserve while retaining reloads.
- Persistent Friendly Fire and manual or automatic P2–P4 revival settings. Manual revival is the default.
- Q/E target switching for keyboard and mouse players in P2–P4, on foot and as passengers.
- Solo Dynamic Camera and single-device Testing through the standard launcher.
- Paired Windows x64 and Corresponding Source packaging with pinned dependencies, automated regression checks, file inventories, checksums and shared build provenance.

### Changed

- Dynamic Camera starts with the first clone and restores the original camera after the last removal. Manual overrides apply during the current session.
- The Mod Menu has a new visual design with compact headings and separators that group player controls, display settings, gameplay options and secondary features. Player numbers stay consistent across creation, removal, revival, Testing, tags and targeting.
- Downed clones leave the active team. Their bodies remain available for revival or removal while present. After P1 respawns, team reunion, revival and camera recovery happen in stages.
- The launcher verifies the host, ScriptHook core and plugin as a matched set using co-op ABI 1.8 and package hashes.

### Fixed

- Restored keyboard access at startup and for P1 with a controller selected. Assigning keyboard and mouse to a clone now excludes P1 immediately, including after creation and shortcut changes.
- Device shortcuts respect reservations and save assignments. Disappeared actors release devices while pending spawns and revivable bodies keep theirs.
- Creation now guards against duplicate late spawns, allows retries after confirmed failures and isolates unresolved requests to their original slot.
- Removal immediately excludes departing clones from play and indicators, waits for a valid script context and supports retries and late confirmation. Cleanup diagnostics include timing and ownership information.
- Borrowed NPCs regain their original behavior and relationships. Story character removal checks identity. Appearance changes track the outgoing actor until cleanup completes.
- Player tags stay visible while the menu is open. Overlay fallback keeps the menu usable when possible and releases input if rendering stops.
- Auto-aim tracks crouching teammates, skips animals and ranks eligible teammates and NPCs consistently. Directional switching no longer skips NPCs or repeats while the stick is held. Friendly Fire targeting handles crowded areas and standard-camera interactions.
- P1 releases aim on equipment changes and retries unconfirmed aim poses. On-foot firing works independently of the pose and uses the weapon muzzle when available.
- Clone firing now checks native ammunition consumption before applying assisted damage, including the last round. It guards against duplicate hits and ammo deductions, blocks empty or unreadable stock with Infinite Ammo off and avoids refills on equip retries.

## [1.0.0]

See the [original release notes](https://github.com/vyksav/4PlayersCoop/releases/tag/v1.0.0).
