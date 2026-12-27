# 4PlayersCoop v2.1.0 controls

[Back to the setup guide](README.md) · [Device assignments](#device-assignments) · [Vehicles](#vehicles) · [Testing](#testing) · [Fallback shortcuts](#fallback-shortcuts)

P1 is the native Story Mode protagonist. P2, P3 and P4 are co-op characters with their own controls. PlayStation labels assume the standard button layout exposed via VODKA's native DualShock 4 / DualSense HID reader or XInput.

## Host & camera shortcuts (VODKA v0.7.3)

- **F8**: open or close the 4PlayersCoop menu.
- **F6**, **Ctrl+6**, or **LB/L1 + R3** toggle Dynamic Camera. It starts automatically when the first clone spawns.
- **Shift+F6**: toggle VODKA's cursor lock.
- **F10**: open VODKA's in-game settings (graphics, controls, vehicle auto-centering).
- **Pause (`Esc` / `P` / `Start` / `Options`)**: only **P1** (on P1's assigned device) and **Keyboard** (`Esc` or `P`, regardless of which player owns the keyboard) can pause the game. P2–P4 controllers cannot trigger pause.
- VODKA's custom first-person FOV override is automatically inactive while 4PlayersCoop is loaded.

## Mod Menu

| Action | Keyboard | Xbox | PlayStation |
| --- | --- | --- | --- |
| Open or close | F8 | LB + D-pad Left (default) | L1 + D-pad Left (default) |
| Move up or down | Up / Down arrows | D-pad | D-pad |
| Select or change a setting | Enter | A | Cross |
| Back or close at root | Backspace | B | Circle |
| Browse highlighted NPCs (Beta picker) | Left / Right arrows | D-pad Left / Right | D-pad Left / Right |

**Menu shortcut** saves your selection in `coop.ini`. It offers LB/L1 + D-pad Left, RB/R1 + D-pad Left, LB/L1 + D-pad Down, RB/R1 + R3, L3 + R3, and Keyboard (F8). F8 works with every preset.

Movement stays live while the Co-op menu is open. Use the arrow keys or D-pad for navigation and WASD or the left stick for movement. Close the menu to restore buttons shared with navigation. **Testing** can temporarily transfer P1's controls.

## Device assignments

1. Connect controllers (Xbox / XInput and/or native USB/Bluetooth DualShock 4 / DualSense) and launch with `Play-Coop.cmd`. Avoid exposing a virtual Xbox copy of the same PlayStation controller alongside native HID.
2. In Story Mode, open **F8 → P1 → Device** to pick P1's device (for example, `Controller 1` or `Keyboard`). **Automatic** picks an available controller or falls back to the keyboard.
3. Open **P2 → Create P2**, then **P2 → Device**. Repeat for P3 and P4 as needed. Choose explicit devices for predictable seating (for example, with one DualShock 4 and a keyboard, assign `Keyboard` to P1 and `Controller 1` to P2, or vice versa).
4. To free a clone's device, select **Unassigned** or choose another device. **Automatic** lets the mod pick an unassigned device. Live controllers keep their logical slot even if another controller disconnects.

Assignments are saved to `coop-input.cfg` inside your VODKA `data` directory. A pending creation or revivable body can reserve a device. Wait for removal to finish or select **Retry removal** when offered. If a slot says **Waiting for task**, let the original request finish. **Restart required** means that slot cannot safely retry in this session.

## P1 Native Controls

With the standard camera, P1 uses the game prompts and VODKA's `bindings.ini` layout (editable live via `F10 → Controls`). These are the common defaults:

| Action | Keyboard and mouse | Xbox | PlayStation |
| --- | --- | --- | --- |
| Move / look | W A S D / mouse | Left / right stick | Left / right stick |
| Sprint / jump | Shift / Space | A / X | Cross / Square |
| Aim / fire | Right / left mouse button | LT / RT | L2 / R2 |
| Weapon wheel / reload | Tab / R | LB / B | L1 / Circle |
| Cover / interact | Q / E | RB / D-pad Right | R1 / D-pad Right |
| Enter or exit vehicle | F | Y | Triangle |
| Pause game | Esc or P | Start / Menu | Options |

## P1 Dynamic Camera Controls

Toggle **Dynamic camera** in the menu or with **F6**, **Ctrl+6** or **LB/L1 + R3**. On foot, with a supported weapon, P1 gains co-op auto-aim. Movement stays on W A S D or the left stick.

| Action | Keyboard and mouse | Xbox | PlayStation |
| --- | --- | --- | --- |
| Hold aim / fire | Right / left mouse button | LT / RT | L2 / R2 |
| Previous / next target while aiming | Q / E | LB / RB | L1 / R1 |
| Directional switch | Q / E | Flick right stick | Flick right stick |

## P2–P4 Keyboard & Mouse

| Action | Input |
| --- | --- |
| Move | W A S D |
| Walk / sprint | Hold Left Alt / Left Shift while moving |
| Jump | Space |
| Aim / fire | Right / left mouse button, or C / G respectively |
| Previous / next target | Hold right mouse button or C, then tap Q / E |
| Cycle weapon | Tab |
| Interact with a nearby pickup | E outside aim, with pickups enabled |
| Break free during a close attack | Space or E |
| Enter, carjack NPC, or exit vehicle | F |
| Pause game (host fallback) | Esc or P |

## P2–P4 Controller

Enable **P2-P4 Classic Walk** in the co-op menu to walk at a fixed pace even at full stick deflection.
Hold **L3** or **A / Cross** to sprint. This also makes keyboard movement walk by default (hold **Shift** to sprint).
The setting persists in `coop.ini` (`classic_walk = on`). Turn it off to restore analog pace.
P1 and driving controls are unchanged.

| Action | Xbox | PlayStation |
| --- | --- | --- |
| Move / adjust pace | Left stick | Left stick |
| Sprint while moving | A or L3 | Cross or L3 |
| Jump | X | Square |
| Aim / fire | LT / RT | L2 / R2 |
| Switch targets while aiming | Flick right stick | Flick right stick |
| Cycle weapon | LB | L1 |
| Interact / pick up | B | Circle |
| Break free during a close attack | X or B | Square or Circle |
| Enter, carjack NPC, or exit vehicle | Y | Triangle |

### Auto-aim and Q/E

Aim to acquire an eligible human target. The lock stays on that target while valid. With **Friendly Fire** enabled, teammates are eligible too. Animals are excluded from co-op auto-aim.

Tap **Q** for the previous target or **E** for the next. Release the key before switching again. On a controller, flick the right stick left or right and return it to center between switches. P1 uses the shoulder buttons to switch targets in Dynamic Camera on foot. As a passenger, use Q/E, the D-pad or a right-stick flick. For P2–P4, LB/L1 cycles weapons on foot and as a passenger.

P2–P4 can switch on foot or as passengers with either camera. During a close attack, breaking free takes priority over switching with E. Release Ctrl before using keyboard aim or target switching.

## Vehicles

- **Entering & NPC carjacking**:
  - **P1** follows the game's native driving prompts. Near an ally-driven car, press `F`, `Y` or `Triangle` to enter a free passenger seat without displacing your teammate.
  - **P2–P4** press `F`, `Y` or `Triangle` near a vehicle. If the car is empty or driven by an **NPC**, P2–P4 take the driver seat (pulling the NPC driver out just like P1). If **P1 or another teammate** is driving or boarding the driver seat, P2–P4 take a free passenger seat.
- **Seat hold & voluntary wheel shuffle**:
  - When the driver exits a vehicle, passengers stay seated in their own seat instead of automatically taking over the wheel.
  - From the **front passenger seat**, if the driver seat is empty, press your accelerate control (`W` on keyboard without `Ctrl`, or `RT` / `R2` on gamepad without aiming) to move across to the wheel.
- **Driver camera control**:
  - Whoever is driving the vehicle (P1, P2, P3 or P4) controls the vehicle camera (`Right Stick` / `R3` on controller, or `Mouse` / `C` on keyboard/mouse).
  - When a teammate is driving, P1 can aim and fire from a passenger seat using co-op auto-aim. Use Q/E, the D-pad or a right-stick flick to switch targets. The driver keeps the camera.
  - When P1 opens the phone in **2D Overlay**, the driver can orbit the shared-vehicle camera with the right stick. R3 looks behind.

| P2–P4 driver action | Keyboard | Xbox | PlayStation |
| --- | --- | --- | --- |
| Steer | A / D | Left stick | Left stick |
| Accelerate | W | RT | R2 |
| Brake, then reverse at low speed | S | LT | L2 |
| Handbrake | Space | A or RB | Cross or R1 |
| Strong acceleration on a straight | W with Left Shift | Press RT fully | Press R2 fully |
| Move vehicle camera / look behind | Mouse / C | Right stick / R3 | Right stick / R3 |
| Aim while driving | Hold right mouse button | Hold LB | Hold L1 |
| Fire while driving | Left mouse button or G | LB + RB or B | L1 + R1 or Circle |
| Cycle weapons while driving | Tab | X | Square |

While the driver aims, use the right stick or D-pad to switch targets. A / Cross still applies the handbrake. P1 can use their own right stick or mouse while holding the weapon wheel open.

As a passenger, use your normal aim, fire, target switching and weapon cycling inputs.

## Testing

With the co-op host active, assign P1 a device and create at least one teammate. Open **Testing** and select **Control P2** (or another active player) or **Cycle next character**. Use the D-pad to navigate while the left stick moves the selected player. Select **Control P1** to return. This temporary handoff leaves saved assignments intact.

## Fallback shortcuts

**F8**, **F6**, and **Ctrl+6** are normal shortcuts. The following Ctrl combinations are enabled only when the menu system is unavailable. Simply closing the menu does not enable them.

| Shortcut | Action |
| --- | --- |
| Ctrl+0 | Cycle control when Testing is available |
| Ctrl+1 | Request creation in the first available slot |
| Ctrl+2 | Reunite the team |
| Ctrl+3 | Retry a failed removal, otherwise remove the highest-numbered active clone |
| Ctrl+7 / 8 / 9 | Cycle and save an available device for active P2 / P3 / P4 respectively, outside demo mode |
| Ctrl+Q / E / R | Request experimental NPC appearance borrowing (Beta) for P2 / P3 / P4 respectively, on foot |

## Known limitations

Clones implement a focused subset of native actions. Host remapping for P1 does not redefine the plugin's clone shortcuts. Device assignment, driver camera routing, pause isolation and live Testing depend on `vodka-coop.exe`. If **Dynamic camera unavailable** appears, P1 retains native controls. See [known issues](README.md#known-issues--limitations) for gameplay and compatibility limits.
