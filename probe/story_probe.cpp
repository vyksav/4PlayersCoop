#include "trainer.hpp"
#include "coop_camera_view.h"
#include "coop_menu.h"
#include "coop_input_bridge.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

extern "C" {
__declspec(dllimport) short __stdcall GetAsyncKeyState(int vKey);
__declspec(dllimport) void* __stdcall LoadLibraryA(const char* lpLibFileName);
__declspec(dllimport) void* __stdcall GetProcAddress(void* hModule, const char* lpProcName);
__declspec(dllimport) int __stdcall SetEnvironmentVariableA(const char* name, const char* value);
__declspec(dllimport) unsigned long __stdcall GetEnvironmentVariableA(const char* name, char* value, unsigned long size);
}

struct XInputGamepad {
    std::uint16_t wButtons;
    std::uint8_t  bLeftTrigger;
    std::uint8_t  bRightTrigger;
    std::int16_t  sThumbLX;
    std::int16_t  sThumbLY;
    std::int16_t  sThumbRX;
    std::int16_t  sThumbRY;
};

struct XInputState {
    std::uint32_t dwPacketNumber;
    XInputGamepad Gamepad;
};

using XInputGetStateFn = std::uint32_t(__stdcall*)(std::uint32_t dwUserIndex, XInputState* pState);

#pragma pack(push, 1)
struct JoyCapsA {
    std::uint16_t wMid;
    std::uint16_t wPid;
    char szPname[32];
    std::uint32_t wXmin, wXmax, wYmin, wYmax, wZmin, wZmax;
    std::uint32_t wNumButtons, wPeriodMin, wPeriodMax;
    std::uint32_t wRmin, wRmax, wUmin, wUmax, wVmin, wVmax;
    std::uint32_t wCaps, wMaxAxes, wNumAxes, wMaxButtons;
    char szRegKey[32];
    char szOEMVxD[260];
};
#pragma pack(pop)

struct JoyInfoEx {
    std::uint32_t dwSize;
    std::uint32_t dwFlags;
    std::uint32_t dwXpos;
    std::uint32_t dwYpos;
    std::uint32_t dwZpos;
    std::uint32_t dwRpos;
    std::uint32_t dwUpos;
    std::uint32_t dwVpos;
    std::uint32_t dwButtons;
    std::uint32_t dwButtonNumber;
    std::uint32_t dwPOV;
    std::uint32_t dwReserved1;
    std::uint32_t dwReserved2;
};

using JoyGetNumDevsFn  = std::uint32_t(__stdcall*)();
using JoyGetPosExFn    = std::uint32_t(__stdcall*)(std::uint32_t uJoyID, JoyInfoEx* pji);
using JoyGetDevCapsAFn = std::uint32_t(__stdcall*)(std::uintptr_t uJoyID, JoyCapsA* pjc, std::uint32_t cbjc);

constexpr std::uint32_t kJoyReturnAll        = 0xFF;
constexpr std::uint16_t kXInputDpadUp        = 0x0001;
constexpr std::uint16_t kXInputDpadDown      = 0x0002;
constexpr std::uint16_t kXInputDpadLeft      = 0x0004;
constexpr std::uint16_t kXInputDpadRight     = 0x0008;
constexpr std::uint16_t kXInputStart         = 0x0010;
constexpr std::uint16_t kXInputBack          = 0x0020;
constexpr std::uint16_t kXInputLeftThumb     = 0x0040;
constexpr std::uint16_t kXInputRightThumb    = 0x0080;
constexpr std::uint16_t kXInputLeftShoulder  = 0x0100;
constexpr std::uint16_t kXInputRightShoulder = 0x0200;
constexpr std::uint16_t kXInputA             = 0x1000;
constexpr std::uint16_t kXInputB             = 0x2000;
constexpr std::uint16_t kXInputX             = 0x4000;
constexpr std::uint16_t kXInputY             = 0x8000;
constexpr std::int16_t  kXInputLeftDeadzone  = 7849;
constexpr std::int16_t  kXInputRightDeadzone = 8689;
constexpr std::uint8_t  kXInputTriggerThresh = 30;
constexpr int           kMaxClones           = 3;
constexpr int           kMaxWinMmPads        = 4;
constexpr float         kPassengerEntryRadius = 7.5f;

constexpr int kVkLButton = 0x01;
constexpr int kVkRButton = 0x02;
constexpr int kVkTab     = 0x09;
constexpr int kVkShift   = 0x10;
constexpr int kVkEscape  = 0x1B;
constexpr int kVkSpace   = 0x20;
constexpr int kVkLShift  = 0xA0;
constexpr int kVkLAlt    = 0xA4;
constexpr int kVkW       = 'W';
constexpr int kVkA       = 'A';
constexpr int kVkS       = 'S';
constexpr int kVkD       = 'D';
constexpr int kVkF       = 'F';
constexpr int kVkC       = 'C';
constexpr int kVkG       = 'G';
constexpr int kVkCtrl    = 0x11;

constexpr float kPi    = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

namespace A = shvi::nativedb::all;
using Vec3 = shvi::nativedb::Vec3;
using Ref = shvi_entity_ref;

namespace {

enum class MoveMode { Anim = 0, Direct = 1 };
enum class InputDevice : int {
    None = 0,
    Keyboard = 1,
    Pad1 = 2,   // XInput slot 1
    Pad2 = 3,   // XInput slot 2
    Pad3 = 4,   // XInput slot 3
    Joy0 = 5,   // WinMM connected pad #0 (e.g. PS4/PS5)
    Joy1 = 6,   // WinMM connected pad #1 (e.g. PS5/PS4)
    Joy2 = 7,   // WinMM connected pad #2
    Joy3 = 8,   // WinMM connected pad #3
    Pad0,       // Primary XInput pad, used by the single-controller demo
    Count
};

constexpr std::array kControllerSlots{InputDevice::Pad0, InputDevice::Pad1,
                                      InputDevice::Pad2, InputDevice::Pad3};

XInputGamepad host_gamepad(const coop_input::Snapshot::Pad& pad) {
    const auto buttons = pad.buttonsAndSticks;
    std::uint16_t mapped = 0;
    constexpr std::pair<std::uint16_t, std::uint16_t> kButtons[] = {
        {0x0001, kXInputStart}, {0x0002, kXInputBack},
        {0x0004, kXInputA}, {0x0008, kXInputB}, {0x0010, kXInputX}, {0x0020, kXInputY},
        {0x0040, kXInputDpadUp}, {0x0080, kXInputDpadDown},
        {0x0100, kXInputDpadLeft}, {0x0200, kXInputDpadRight},
        {0x0400, kXInputLeftShoulder}, {0x0800, kXInputRightShoulder},
        {0x1000, kXInputLeftThumb}, {0x2000, kXInputRightThumb}
    };
    for (const auto& [host, xinput] : kButtons) {
        if (buttons & host) mapped |= xinput;
    }
    return {mapped, static_cast<std::uint8_t>(buttons >> 16), static_cast<std::uint8_t>(buttons >> 24),
            static_cast<std::int16_t>(buttons >> 32), static_cast<std::int16_t>(buttons >> 48),
            static_cast<std::int16_t>(pad.look), static_cast<std::int16_t>(pad.look >> 16)};
}

struct WinMmPadInfo {
    bool connected = false;
    std::uint32_t joyId = 0;
    std::uint16_t vid = 0;
    std::uint16_t pid = 0;
    JoyInfoEx state{};
};

struct WinMmLoader {
    JoyGetNumDevsFn  getNumDevs = nullptr;
    JoyGetPosExFn    getPosEx = nullptr;
    JoyGetDevCapsAFn getDevCaps = nullptr;

    void init() {
        if (void* mod = LoadLibraryA("winmm.dll")) {
            getNumDevs = reinterpret_cast<JoyGetNumDevsFn>(GetProcAddress(mod, "joyGetNumDevs"));
            getPosEx   = reinterpret_cast<JoyGetPosExFn>(GetProcAddress(mod, "joyGetPosEx"));
            getDevCaps = reinterpret_cast<JoyGetDevCapsAFn>(GetProcAddress(mod, "joyGetDevCapsA"));
        }
    }

    int scan(WinMmPadInfo out[kMaxWinMmPads]) const {
        for (int i = 0; i < kMaxWinMmPads; ++i) out[i] = {};
        if (!getNumDevs || !getPosEx) return 0;
        std::uint32_t n = getNumDevs();
        if (n > 16) n = 16;
        int found = 0;
        for (std::uint32_t id = 0; id < n && found < kMaxWinMmPads; ++id) {
            JoyInfoEx ji{};
            ji.dwSize = sizeof(JoyInfoEx);
            ji.dwFlags = kJoyReturnAll;
            if (getPosEx(id, &ji) == 0) {
                WinMmPadInfo info{};
                info.connected = true;
                info.joyId = id;
                info.state = ji;
                if (getDevCaps) {
                    JoyCapsA caps{};
                    if (getDevCaps(id, &caps, sizeof(caps)) == 0) {
                        info.vid = caps.wMid;
                        info.pid = caps.wPid;
                    }
                }
                out[found++] = info;
            }
        }
        return found;
    }

    void poll_all(WinMmPadInfo pads[kMaxWinMmPads]) const {
        if (!getPosEx) return;
        for (int i = 0; i < kMaxWinMmPads; ++i) {
            if (!pads[i].connected) continue;
            JoyInfoEx ji{};
            ji.dwSize = sizeof(JoyInfoEx);
            ji.dwFlags = kJoyReturnAll;
            if (getPosEx(pads[i].joyId, &ji) == 0) {
                pads[i].state = ji;
            } else {
                pads[i].connected = false;
            }
        }
    }
};

const char* device_name(InputDevice dev, const WinMmPadInfo winmm[kMaxWinMmPads] = nullptr) {
    switch (dev) {
        case InputDevice::Keyboard: return "KB";
        case InputDevice::Pad0:     return "XPAD0";
        case InputDevice::Pad1:     return "XPAD1";
        case InputDevice::Pad2:     return "XPAD2";
        case InputDevice::Pad3:     return "XPAD3";
        case InputDevice::Joy0:
        case InputDevice::Joy1:
        case InputDevice::Joy2:
        case InputDevice::Joy3: {
            int j = static_cast<int>(dev) - static_cast<int>(InputDevice::Joy0);
            if (winmm && winmm[j].connected && winmm[j].vid == 0x054C) {
                if (winmm[j].pid == 0x0CE6 || winmm[j].pid == 0x0DF2) return "PS5";
                if (winmm[j].pid == 0x09CC || winmm[j].pid == 0x05C4) return "PS4";
            }
            static const char* kJoyNames[4] = {"JOY0", "JOY1", "JOY2", "JOY3"};
            return kJoyNames[j];
        }
        default: return "OFF";
    }
}

struct XInputLoader {
    XInputGetStateFn getState = nullptr;

    void init() {
        for (const char* dll : {"xinput1_4.dll", "xinput9_1_0.dll", "xinput1_3.dll"}) {
            if (void* mod = LoadLibraryA(dll)) {
                if (void* fn = GetProcAddress(mod, "XInputGetState")) {
                    getState = reinterpret_cast<XInputGetStateFn>(fn);
                    return;
                }
            }
        }
    }

    bool poll(std::uint32_t slot, XInputState& out) const {
        return getState && getState(slot, &out) == 0;
    }
};

struct CloneInput {
    float moveFwd = 0.0f;
    float moveRight = 0.0f;
    float aimRight = 0.0f;
    float aimUp = 0.0f;
    float throttle = 0.0f;
    float brake = 0.0f;
    float steer = 0.0f;
    bool walk = false;
    bool sprint = false;
    bool aim = false;
    bool fire = false;
    bool weaponCyclePressed = false;
    bool jumpPressed = false;
    bool vehTogglePressed = false;
    bool interactPressed = false;
    int manualSwitchDir = 0;
    bool accel = false;
    bool reverse = false;
    bool steerLeft = false;
    bool steerRight = false;
    bool handbrake = false;
    bool boost = false;
};

void reserve_menu_buttons(CloneInput& in) {
    in.sprint = in.handbrake = in.interactPressed = in.weaponCyclePressed = false;
}

// Keep the original aim and muzzle while the engine posts the ammo debit.
struct CloneRay {
    Vec3 from{}, aim{};
    int pellets = 1;
    float spread = 0;
    bool ignoreSelf = false, basic = false;
    Ref vehicle{};
    bool omitOwner = false;
};

struct PendingShot {
    std::uint32_t weapon = 0, type = 0;
    int before = -1, immediate = -1;
    bool infinite = false;
    CloneRay ray{};
    Ref target{};
    int health = -1;
    bool hitBefore = false;
};

struct DriverSpeed {
    float forward = 0.0f;
    Vec3 position{};
    std::uint64_t positionMs = 0;
    std::uint64_t stillSinceMs = 0;

    float sample(Vec3 nose, std::optional<Vec3> velocity, std::optional<Vec3> coords, std::uint64_t now);
};

struct AimWalkTask {
    Ref actor{}, target{};
    Vec3 goal{}, point{};
    std::uint32_t weapon = 0;
    std::uint64_t issuedAt = 0, retryAt = 0;
    bool walking = false, instant = false;

    void update(Ref ped, Vec3 origin, Vec3 aim, Vec3 move, Ref lock, std::uint32_t currentWeapon,
                bool instantAim, std::uint64_t now, std::uint64_t walkRefreshMs);
    bool forget(Ref ped);
    void release(Ref ped, bool canClear);
};

struct PassengerAimTask {
    Ref vehicle{}, target{};
    int seat = -2;
    Vec3 point{};
    std::uint32_t weapon = 0;
    std::uint64_t releaseAt = 0, nextUpdate = 0;
    bool issued = false;

    void update_seat(Ref car, int passengerSeat);
    void update(Ref actor, Ref lock, Vec3 aim, std::uint32_t currentWeapon,
                bool hasPedAim, bool hasCoordAim, std::uint64_t now);
    void release(Ref actor, bool canClear, std::uint64_t now);
};

struct CloneSlot {
    Ref actor{};
    std::size_t slotId = 0;
    InputDevice device = InputDevice::None;
    bool usesNpcAppearance = false;
    Ref persChar{};
    std::uint64_t customModelKey = 0;
    std::string characterName = "Default";
    std::uint32_t npcRelationship = 0;
    std::uint32_t npcDefaultRelationship = 0;
    bool npcBlockedEvents = false;
    bool wasMoving = false;
    bool wasInVeh = false;
    bool wasAiming = false;
    PassengerAimTask passengerAimTask{};
    AimWalkTask footAimTask{};
    bool meleeTaskIssued = false;
    Ref driveTaskVehicle{};
    bool armed = false;
    float lastTaskHdgRad = -10.0f;
    float lastWalkPace = 0.0f;
    float smoothedPace = 0.0f;
    std::uint64_t stopDecelUntilMs = 0;
    int lastDriveAction = -1;
    float currentSteerBias = 0.0f;
    DriverSpeed driveSpeed{};
    std::uint64_t deadSinceMs = 0;
    std::uint64_t nextReviveAttemptMs = 0;
    std::uint64_t reviveGraceUntilMs = 0;
    std::uint64_t enteredVehAtMs = 0;
    std::uint64_t lastWalkTaskMs = 0;
    std::uint64_t lastVehActionMs = 0;
    std::uint64_t lastVehToggleMs = 0;
    std::uint64_t leavePendingUntilMs = 0;
    std::uint64_t lastJumpMs = 0;
    std::uint64_t lastBreakFreeMs = 0;
    std::uint64_t lastAiLockMs = 0;
    bool underCloseAttack = false;
    bool prevDriverDpadLeft = false, prevDriverDpadRight = false;
    // Combat & weapon state
    int weaponIdx = -1; // -1 = unarmed
    std::uint32_t lastEquippedWeapon = 0;
    std::uint32_t pendingEquipWeapon = 0;
    std::uint64_t pendingEquipUntilMs = 0;
    struct ArsenalWeapon { std::uint32_t loadoutHash, weaponHash; };
    std::vector<ArsenalWeapon> arsenal;
    std::uint32_t activeLoadout = 0;
    // Post-swap position settle (prevents ambient NPC tasks from pulling a newly borrowed ped back)
    Vec3 settlePos{};
    float settleHeading = 0.0f;
    bool settleHasHeading = false;
    bool settlePosActive = false;
    std::uint64_t settlePosUntilMs = 0;
    std::uint32_t clipWeapon = 0;
    PendingShot pendingShot{};
    int shotsSinceReload = 0;
    int reloadCapacity = 0;
    std::uint64_t reloadUntilMs = 0;
    std::uint64_t lastShotMs = 0;
    std::uint64_t lastMeleeTaskMs = 0, lastDriveWeaponAttemptMs = 0;
    bool retriedAssignedSeat = false;
    bool aimStickHeld = false;
    std::uint64_t lastPickupCheckMs = 0;
    Ref lastAimLock{};
    Ref targetVeh{};
    int targetSeat = -2;
    std::uint64_t targetVehUntilMs = 0;
    // Keep a short driver reservation across a transient empty seat report.
    Ref recentDriverVeh{};
    std::uint64_t recentDriverUntilMs = 0;
    Ref assignedVeh{};
    int assignedSeat = -2;
    std::uint64_t assignedVehUntilMs = 0;
    std::uint64_t retryAssignedSeatAtMs = 0;
    bool prevPassengerAccel = false;
    bool cancelledAllyJack = false;
    bool clearedIdleAi = false;
    std::uint64_t shuffleUntilMs = 0;
};

struct ProtagonistCombatState {
    std::uint64_t freeAimUntil = 0;
    bool holdFreeAim(std::uint64_t now) const {
        return wasAiming && now < freeAimUntil;
    }
    Ref aimLock{};
    std::uint64_t lastShotMs = 0;
    bool aimStickHeld = false;
    AimWalkTask footAimTask{};
    bool wasAiming = false;
    bool passengerAim = false;
    std::uint32_t lastFirearm = 0;
    bool prevSwitchLeft = false;
    bool prevSwitchRight = false;
    bool usingKeyboard = false;
    bool targetingModeSet = false;
};

std::atomic<bool> g_reqSpawn{false};
std::atomic<bool> g_reqBring{false};
std::atomic<bool> g_reqDelete{false};
std::atomic<bool> g_reqToggleCam{false};
std::atomic<bool> g_reqToggleMenu{false};
std::atomic<bool> g_menuAvailable{false};
std::atomic<bool> g_menuOpen{false};
std::atomic<bool> g_appearancePromptOpen{false};
std::atomic<bool> g_appKeyConfirm{false};
std::atomic<bool> g_appKeyCancel{false};
std::atomic<bool> g_appKeyPrev{false};
std::atomic<bool> g_appKeyNext{false};

void clear_appearance_key_events() {
    g_appKeyConfirm.store(false);
    g_appKeyCancel.store(false);
    g_appKeyPrev.store(false);
    g_appKeyNext.store(false);
}

void publish_menu_open(bool open) {
    if (g_menuOpen.exchange(open) != open)
        SetEnvironmentVariableA("LARP_COOP_MENU_OPEN", open ? "1" : "0");
}

bool take_host_request(const char* name) {
    char value[2]{};
    return GetEnvironmentVariableA(name, value, sizeof(value)) == 1 && value[0] == '1' &&
           SetEnvironmentVariableA(name, "0") != 0;
}
shvi::ui::InputQueue g_menuInput(shvi::ui::KeyMap{{}});
std::atomic<bool> g_reqCycleDemo{false};
std::atomic<bool> g_reqCycleDev1{false};
std::atomic<bool> g_reqCycleDev2{false};
std::atomic<bool> g_reqCycleDev3{false};
std::atomic<bool> g_reqStealSkin1{false};
std::atomic<bool> g_reqStealSkin2{false};
std::atomic<bool> g_reqStealSkin3{false};
bool g_keyboardRegistered = false;

constexpr std::uint32_t kVkF8 = 0x77u;

struct CoopHotkey {
    std::uint32_t key;
    std::atomic<bool>& request;
    bool requireCtrl = true;
    std::atomic<bool> armed{false};
    bool held = false;
};
CoopHotkey g_hotkeys[]{
    {'0', g_reqCycleDemo, true},
    {'1', g_reqSpawn, true},
    {'2', g_reqBring, true},
    {'3', g_reqDelete, true},
    {'6', g_reqToggleCam, true},
    {kVkF8, g_reqToggleMenu, false},
    {'7', g_reqCycleDev1, true},
    {'8', g_reqCycleDev2, true},
    {'9', g_reqCycleDev3, true},
    {'Q', g_reqStealSkin1, true},
    {'E', g_reqStealSkin2, true},
    {'R', g_reqStealSkin3, true},
};

std::string g_statusPath;
bool g_overlayDisabled = false;
bool g_demoEnabled = false;
std::size_t g_demoTarget = 0; // Protagonist (0) or the selected clone.

template <typename Clones>
auto find_active_clone(Clones& clones, std::size_t slotId) {
    return std::find_if(clones.begin(), clones.end(), [slotId](const auto& clone) {
        return clone.slotId == slotId;
    });
}

struct ClonePreferences {
    InputDevice device = InputDevice::None;
    bool autoAssignDevice = true;
};

// Stable file values: -1 automatic, 0 unassigned, 1 keyboard, 2-5 controller.
int input_preference_value(InputDevice device, bool automatic) {
    if (automatic) return -1;
    if (device == InputDevice::Keyboard) return 1;
    const auto slot = std::find(kControllerSlots.begin(), kControllerSlots.end(), device);
    return slot == kControllerSlots.end() ? 0 : 2 + static_cast<int>(slot - kControllerSlots.begin());
}

InputDevice input_preference_device(int value) {
    if (value == 1) return InputDevice::Keyboard;
    return value >= 2 && value <= 5 ? kControllerSlots[value - 2] : InputDevice::None;
}

void read_input_preferences(InputDevice& protagonist, std::array<ClonePreferences, kMaxClones>& clones) {
    std::ifstream file(coop_input::PreferencesPath());
    std::string version;
    int main = -1;
    std::array<int, kMaxClones> devices{};
    if (!(file >> version >> main) || version != "coop-input-v1") return;
    for (int& device : devices) {
        if (!(file >> device) || device < -1 || device > 5) return;
    }
    protagonist = input_preference_device(main);
    bool used[static_cast<int>(InputDevice::Count)]{};
    used[static_cast<int>(protagonist)] = protagonist != InputDevice::None;
    for (std::size_t slot = 0; slot < clones.size(); ++slot) {
        const auto device = input_preference_device(devices[slot]);
        const auto id = static_cast<int>(device);
        if (device != InputDevice::None && used[id]) continue;
        clones[slot] = {device, devices[slot] == -1};
        used[id] = device != InputDevice::None;
    }
}

bool save_input_preferences(InputDevice protagonist, const std::array<ClonePreferences, kMaxClones>& clones) {
    auto encode = [](InputDevice device, bool automatic) {
        return std::to_string(input_preference_value(device, automatic)) + "\n";
    };
    std::string contents = "coop-input-v1\n" + encode(protagonist, protagonist == InputDevice::None);
    for (const auto& clone : clones) contents += encode(clone.device, clone.autoAssignDevice);
    return coop_input::SavePreferences(coop_input::PreferencesPath(), contents);
}

bool set_clone_preference(std::array<ClonePreferences, kMaxClones>& preferences, std::size_t slot,
                          ClonePreferences preference, InputDevice protagonist, bool persist) {
    preferences[slot] = preference;
    return !persist || save_input_preferences(protagonist, preferences);
}

std::size_t next_demo_target(std::size_t current, const std::vector<CloneSlot>& clones) {
    for (std::size_t slot = current; slot < kMaxClones; ++slot) {
        if (find_active_clone(clones, slot) != clones.end()) return slot + 1;
    }
    return 0;
}

InputDevice demo_device(std::size_t slotId, std::size_t target, InputDevice primaryPad,
                        const std::vector<CloneSlot>& clones) {
    if (slotId + 1 == target) return primaryPad;
    for (std::size_t slot = 0; slot < kMaxClones; ++slot) {
        if (slot + 1 != target && find_active_clone(clones, slot) != clones.end()) {
            return slot == slotId ? InputDevice::Keyboard : InputDevice::None;
        }
    }
    return InputDevice::None;
}

InputDevice clone_gameplay_device(const CloneSlot& clone, std::size_t testingTarget, InputDevice primary) {
    return testingTarget == clone.slotId + 1 ? primary : clone.device;
}

bool set_demo_target(std::size_t target) {
    if (target == g_demoTarget) return true;
    if (!SetEnvironmentVariableA("LARP_COOP_DEMO_REDIRECT", target ? "1" : "0")) {
        shvi::api()->log("story_probe: demo controller handoff failed");
        return false;
    }
    g_demoTarget = target;
    return true;
}

std::filesystem::path coop_ini_path() {
    const auto* dir = _wgetenv(L"VICTORY_SCRIPTHOOK_DIR");
    return std::filesystem::path(dir && *dir ? dir : L".") / "shvi" / "coop.ini";
}

// Locate the last assignment so saving can leave other keys and inline comments intact.
std::string_view coop_ini_value(std::string_view ini, std::string_view key) {
    if (ini.substr(0, 3) == "\xEF\xBB\xBF") ini.remove_prefix(3);
    constexpr std::string_view whitespace = " \t\r";
    const auto trim = [whitespace](std::string_view value) {
        const auto start = value.find_first_not_of(whitespace);
        if (start == std::string_view::npos) return value.substr(value.size());
        return value.substr(start, value.find_last_not_of(whitespace) - start + 1);
    };
    std::string_view value;
    while (!ini.empty()) {
        const auto end = ini.find('\n');
        auto line = ini.substr(0, end);
        line = line.substr(0, line.find_first_of("#;"));
        const auto equals = line.find('=');
        if (equals != std::string_view::npos && trim(line.substr(0, equals)) == key) {
            value = trim(line.substr(equals + 1));
        }
        if (end == std::string_view::npos) break;
        ini.remove_prefix(end + 1);
    }
    return value;
}

coop_health::Mode load_health_bars(const std::filesystem::path& path) {
    std::ifstream file(path);
    const std::string ini((std::istreambuf_iterator<char>(file)), {});
    return coop_health::parse(coop_ini_value(ini, "health_bars"));
}

std::string load_coop_setting(const std::filesystem::path& path, std::string_view key) {
    std::ifstream file(path);
    const std::string ini((std::istreambuf_iterator<char>(file)), {});
    return std::string(coop_ini_value(ini, key));
}

bool coop_setting_is(const std::filesystem::path& path, std::string_view key, std::string_view value) {
    return load_coop_setting(path, key) == value;
}

bool save_coop_setting(const std::filesystem::path& path, std::string_view key, std::string_view setting) {
    std::ifstream file(path);
    std::error_code error;
    if (!file && (std::filesystem::exists(path, error) || error)) return false;
    std::string ini((std::istreambuf_iterator<char>(file)), {});
    if (file.bad()) return false;
    file.close();

    const auto value = coop_ini_value(ini, key);
    if (value.data()) {
        ini.replace(value.data() - ini.data(), value.size(), setting);
    } else {
        if (!ini.empty() && ini.back() != '\n') ini += '\n';
        ini += key;
        ini += " = ";
        ini += setting;
        ini += '\n';
    }
    return coop_input::SavePreferences(path, ini);
}

void init_paths() {
    const char* dir = std::getenv("VICTORY_SCRIPTHOOK_DIR");
    std::string base = (dir && dir[0]) ? (std::string(dir) + "\\shvi\\") : std::string("shvi\\");
    g_statusPath = base + "probe_status.txt";
    if (auto* marker = std::fopen((base + "overlay.off").c_str(), "rb")) {
        g_overlayDisabled = true;
        std::fclose(marker);
    }

}

void set_status(const char* text) {
    if (g_statusPath.empty()) return;
    std::FILE* f = std::fopen(g_statusPath.c_str(), "wb");
    if (!f) return;
    std::fputs(text, f);
    std::fclose(f);
}

std::uint64_t now_ms() {
    using namespace std::chrono;
    return static_cast<std::uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

bool valid(Ref ref) { return ref.lo || ref.hi; }
bool same(Ref a, Ref b) { return a.lo == b.lo && a.hi == b.hi; }
bool finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
bool key_down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

float dist_sq(Vec3 a, Vec3 b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

float wrap_rad(float r) {
    r = std::fmod(r, kTwoPi);
    if (r < 0.0f) r += kTwoPi;
    return r;
}

float angle_diff_rad(float a, float b) {
    float d = std::fmod(a - b + kPi * 3.0f, kTwoPi) - kPi;
    return std::fabs(d);
}

Vec3 lerp_vec3(Vec3 a, Vec3 b, float t) {
    return Vec3{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

void log_pos(const char* label, Vec3 v) {
    char line[160];
    std::snprintf(line, sizeof(line), "story_probe: %s %.3f %.3f %.3f", label, v.x, v.y, v.z);
    shvi::api()->log(line);
}

bool accepts_hotkey(std::uint32_t key) {
    return key == '6' || key == kVkF8 || !g_menuAvailable.load();
}

void on_key(std::uint32_t vk, int isDown, void*) {
    if (g_menuOpen.load()) {
        shvi::ui::InputQueue::OnKey(vk, isDown, &g_menuInput);
    } else if (isDown && g_appearancePromptOpen.load()) {
        if (vk == shvi::ui::vk::Return) g_appKeyConfirm.store(true);
        else if (vk == shvi::ui::vk::Back) g_appKeyCancel.store(true);
        else if (vk == shvi::ui::vk::Left) g_appKeyPrev.store(true);
        else if (vk == shvi::ui::vk::Right) g_appKeyNext.store(true);
    }
    for (auto& hotkey : g_hotkeys) {
        if (vk != hotkey.key || !accepts_hotkey(vk)) continue;
        if (isDown) hotkey.armed.store(!hotkey.requireCtrl || key_down(kVkCtrl));
        else if (hotkey.armed.exchange(false)) hotkey.request.store(true);
        break;
    }
}

void poll_hotkeys() {
    const bool ctrl = key_down(kVkCtrl);
    for (auto& hotkey : g_hotkeys) {
        if (!accepts_hotkey(hotkey.key)) continue;
        const bool held = (!hotkey.requireCtrl || ctrl) && key_down(static_cast<int>(hotkey.key));
        if (held && !hotkey.held) hotkey.request.store(true);
        hotkey.held = held;
    }
}

struct KeyEdge {
    int vk;
    bool wasDown = false;
    bool pressed() {
        bool down = key_down(vk);
        bool edge = down && !wasDown;
        wasDown = down;
        return edge;
    }
};

Vec3 spot_in_front(Ref player, bool hasForward, float dist) {
    Vec3 pos = A::GET_ENTITY_COORDS(player, true);
    if (!finite(pos)) return pos;
    if (hasForward) {
        Vec3 fwd = A::GET_ENTITY_FORWARD_VECTOR(player);
        float len = std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y);
        if (finite(fwd) && len > 0.001f) {
            pos.x += (fwd.x / len) * dist;
            pos.y += (fwd.y / len) * dist;
            return pos;
        }
    }
    pos.x += dist;
    return pos;
}

bool build_cam_basis_3d(Vec3 camPos, Vec3 lookTarget, Vec3& outFwd, Vec3& outRight, Vec3& outUp);
constexpr auto kPublishCoopView = shvi::sdk::EngineHash("VI_COOP_SCENE_CAMERA");
constexpr auto kPublishMovingCoopView = shvi::sdk::EngineHash("VI_COOP_SCENE_CAMERA_MOVING");
constexpr auto kGetEntityVelocity = shvi::sdk::EngineHash("GET_ENTITY_VELOCITY");
constexpr auto kGetEntitySpeedVector = shvi::sdk::EngineHash("GET_ENTITY_SPEED_VECTOR");
constexpr auto kPhoneState = shvi::sdk::EngineHash("VI_COOP_PHONE_STATE");
constexpr auto kPhoneOverlayMode = shvi::sdk::EngineHash("VI_COOP_PHONE_OVERLAY_MODE");

void release_coop_view() {
    shvi::invoke<std::int32_t>(kPublishCoopView, static_cast<const CoopCameraView*>(nullptr),
                              static_cast<CoopCameraView*>(nullptr));
}

std::optional<Vec3> horizontal_vehicle_forward(Vec3 forward) {
    const float length = std::hypot(forward.x, forward.y);
    if (!std::isfinite(length) || length < 0.001f) return std::nullopt;
    return Vec3{forward.x / length, forward.y / length, 0.0f};
}

struct VehicleChasePose {
    float back, right, height, relativeYaw, lookAhead, lookAheadHeight, roll, fov;
    float orbitYaw = 0.0f, orbitPitch = 0.0f, rearYaw = 0.0f;

    void update_orbit(float x, float y, float dt, bool moving, bool lookBehind) {
        dt = clampf(dt, 0.0f, 0.1f);
        if (std::hypot(x, y) > 0.01f) {
            orbitYaw = std::remainder(orbitYaw - x * 2.4f * dt, kTwoPi);
            orbitPitch = clampf(orbitPitch - y * 1.55f * dt, -0.28f, 0.60f);
        } else if (moving && !lookBehind) {
            const float decay = std::exp(-0.85f * dt);
            orbitYaw *= decay;
            orbitPitch *= decay;
        }
        rearYaw += ((lookBehind ? kPi : 0.0f) - rearYaw) * (1.0f - std::exp(-12.0f * dt));
    }

    static std::optional<VehicleChasePose> capture(Vec3 vehicle, Vec3 forward, Vec3 camera, Vec3 rotation, float fov) {
        const auto axis = horizontal_vehicle_forward(forward);
        if (!axis || !finite(vehicle) || !finite(camera) || !finite(rotation) || !(fov >= 30.0f && fov <= 90.0f))
            return std::nullopt;
        const float dx = camera.x - vehicle.x, dy = camera.y - vehicle.y;
        const float ahead = std::hypot(dx, dy);
        // The native camera can start closing in before the phone state changes.
        if (ahead < 3.5f) return std::nullopt;
        return VehicleChasePose{-(dx * axis->x + dy * axis->y), dx * axis->y - dy * axis->x,
            camera.z - vehicle.z, wrap_rad(rotation.z - std::atan2(-axis->x, axis->y)), ahead,
            ahead * std::tan(rotation.x), rotation.y, fov};
    }

    std::optional<CoopCameraView> track(Vec3 vehicle, Vec3 forward) const {
        const auto axis = horizontal_vehicle_forward(forward);
        if (!axis || !finite(vehicle)) return std::nullopt;
        const float yawOffset = orbitYaw + rearYaw;
        const float heading = std::atan2(-axis->x, axis->y) + yawOffset;
        const float distance = std::hypot(back, right);
        const float elevation = std::atan2(height, distance);
        const float radius = std::hypot(distance, height);
        const float scale = radius * std::cos(elevation + orbitPitch) / distance;
        const Vec3 camera{vehicle.x + scale * (back * std::sin(heading) + right * std::cos(heading)),
                          vehicle.y + scale * (-back * std::cos(heading) + right * std::sin(heading)),
                          vehicle.z + radius * std::sin(elevation + orbitPitch)};
        const float yaw = heading + relativeYaw;
        const float pitch = std::atan2(lookAheadHeight, lookAhead) - orbitPitch;
        const Vec3 fwd{-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
        const Vec3 levelRight{std::cos(yaw), std::sin(yaw), 0.0f};
        const Vec3 levelUp{levelRight.y * fwd.z, -levelRight.x * fwd.z, std::cos(pitch)};
        const float cr = std::cos(roll), sr = std::sin(roll);
        return CoopCameraView{{{levelRight.x * cr - levelUp.x * sr, levelRight.y * cr - levelUp.y * sr, -levelUp.z * sr, 0.0f},
                               {fwd.x, fwd.y, fwd.z, 0.0f},
                               {levelUp.x * cr + levelRight.x * sr, levelUp.y * cr + levelRight.y * sr, levelUp.z * cr, 0.0f},
                               {camera.x, camera.y, camera.z, 1.0f}}, fov};
    }
};

// Shared camera for the story player and the clone.
struct CoopCamera {
    bool supported = false;
    bool selected = false;
    bool soloSelected = false;
    bool active = false;
    bool hasPose = false;
    bool pausedForVehicle = false;
    bool pausedForPhone = false;
    std::uint64_t nextAttemptMs = 0;
    float yawRad = 0.0f;
    float fov = 56.0f;
    float currentRadius = 6.3f;
    float currentPitch = 0.40f;
    float userPitchOffset = 0.0f;
    Vec3 camPos{0, 0, 0};
    Vec3 lookAt{0, 0, 0};
    Vec3 groupCenter{0, 0, 0};
    float groupSpread = 0.0f;
    float timeWithoutViewport = 0.0f;
    bool renderConfirmed = false;
    CoopCameraView renderedView{};


    void enable(const std::vector<Vec3>& positions, Vec3 gameplayCamPos, float gameplayFov,
                bool hasGameplayRot, Vec3 gameplayRotRad) {
        update_group(positions);
        if (hasGameplayRot && finite(gameplayRotRad)) {
            yawRad = wrap_rad(gameplayRotRad.z);
            userPitchOffset = clampf(-gameplayRotRad.x - 0.20f, -0.30f, 0.55f);
        } else {
            float dx = groupCenter.x - gameplayCamPos.x;
            float dy = groupCenter.y - gameplayCamPos.y;
            yawRad = dx * dx + dy * dy > 0.01f ? wrap_rad(std::atan2(-dx, dy)) : 0.0f;
            userPitchOffset = 0.0f;
        }
        lookAt = Vec3{groupCenter.x, groupCenter.y, groupCenter.z + 0.65f};
        float dx0 = lookAt.x - gameplayCamPos.x;
        float dy0 = lookAt.y - gameplayCamPos.y;
        float horiz0 = clampf(std::hypot(dx0, dy0), 4.5f, 34.0f);
        float vert0 = clampf(gameplayCamPos.z - lookAt.z, 1.5f, 19.5f);
        currentRadius = std::hypot(horiz0, vert0);
        currentPitch = clampf(std::atan2(vert0, horiz0), 0.10f, 1.15f);
        float fx = -std::sin(yawRad);
        float fy =  std::cos(yawRad);
        float horiz = currentRadius * std::cos(currentPitch);
        float vert  = currentRadius * std::sin(currentPitch);
        camPos = Vec3{
            lookAt.x - fx * horiz,
            lookAt.y - fy * horiz,
            lookAt.z + vert
        };
        fov = std::isfinite(gameplayFov) ? clampf(gameplayFov, 40.0f, 85.0f) : 56.0f;
        hasPose = true;
        resume();
    }

    void resume() {
        timeWithoutViewport = 0.0f;
        active = true;
        renderConfirmed = false;
    }

    void disable() {
        release_coop_view();
        active = false;
        renderConfirmed = false;
        shvi::api()->log("story_probe: coop camera released to gameplay");
    }

    void set_selected(bool enabled) {
        selected = enabled;
        nextAttemptMs = 0;
        if (!enabled) {
            hasPose = false;
            pausedForVehicle = false;
            pausedForPhone = false;
            if (active) disable();
        }
    }

    void update_clone_session(bool hadClones, bool hasClones) {
        if (hadClones == hasClones) return;
        if (hasClones) soloSelected = selected;
        set_selected(supported && (hasClones || soloSelected));
    }

    void update_group(const std::vector<Vec3>& positions) {
        if (positions.empty()) return;
        float minX = positions[0].x, maxX = positions[0].x;
        float minY = positions[0].y, maxY = positions[0].y;
        float minZ = positions[0].z, maxZ = positions[0].z;
        for (std::size_t i = 1; i < positions.size(); ++i) {
            minX = std::min(minX, positions[i].x);
            maxX = std::max(maxX, positions[i].x);
            minY = std::min(minY, positions[i].y);
            maxY = std::max(maxY, positions[i].y);
            minZ = std::min(minZ, positions[i].z);
            maxZ = std::max(maxZ, positions[i].z);
        }
        groupCenter = Vec3{(minX + maxX) * 0.5f, (minY + maxY) * 0.5f, (minZ + maxZ) * 0.5f};
        float maxD2 = 0.0f;
        for (const Vec3& p : positions) {
            maxD2 = std::max(maxD2, dist_sq(groupCenter, p));
        }
        groupSpread = std::sqrt(maxD2);
    }

    void update(const std::vector<Vec3>& positions, float dt,
                bool hasGameplayRot, Vec3 gameplayRotRad, bool lookingBehind) {
        update_group(positions);
        if (hasGameplayRot && finite(gameplayRotRad) && !lookingBehind) {
            yawRad = wrap_rad(gameplayRotRad.z);
            userPitchOffset = clampf(-gameplayRotRad.x - 0.20f, -0.30f, 0.55f);
        }

        // San Andreas Co-Op style zoom & elevation curve, orbited by the protagonist's camera
        float effSpread = clampf(groupSpread, 0.0f, 24.0f);
        float baseDist   = clampf(5.8f + effSpread * 1.45f, 5.8f, 34.0f);
        float baseHeight = clampf(2.5f + effSpread * 0.72f, 2.5f, 19.5f);
        float targetFov  = clampf(55.0f + effSpread * 0.45f, 55.0f, 68.0f);

        float targetRadius = std::hypot(baseDist, baseHeight);
        float basePitch    = std::atan2(baseHeight, baseDist);
        float targetPitch  = clampf(basePitch + userPitchOffset, 0.10f, 1.15f);

        Vec3 desiredLook{groupCenter.x, groupCenter.y, groupCenter.z + 0.65f};

        if (dist_sq(lookAt, desiredLook) > 35.0f * 35.0f) {
            lookAt = desiredLook;
            currentRadius = targetRadius;
            currentPitch = targetPitch;
            fov = targetFov;
        } else {
            float lookAlpha  = 1.0f - std::exp(-11.0f * dt);
            float zoomAlpha  = 1.0f - std::exp(-4.5f * dt);
            float pitchAlpha = 1.0f - std::exp(-12.0f * dt);
            lookAt = lerp_vec3(lookAt, desiredLook, lookAlpha);
            currentRadius = currentRadius + (targetRadius - currentRadius) * zoomAlpha;
            currentPitch  = currentPitch  + (targetPitch  - currentPitch)  * pitchAlpha;
            fov = fov + (targetFov - fov) * zoomAlpha;
        }

        float fx = -std::sin(yawRad);
        float fy =  std::cos(yawRad);
        float horiz = currentRadius * std::cos(currentPitch);
        float vert  = currentRadius * std::sin(currentPitch);
        camPos = Vec3{
            lookAt.x - fx * horiz,
            lookAt.y - fy * horiz,
            lookAt.z + vert
        };

        publish_view(dt);
    }

    void publish_view(float dt) {
        Vec3 forward, right, up;
        if (build_cam_basis_3d(camPos, lookAt, forward, right, up)) {
            const CoopCameraView view{{{right.x, right.y, right.z, 0.0f},
                                       {forward.x, forward.y, forward.z, 0.0f},
                                       {up.x, up.y, up.z, 0.0f},
                                       {camPos.x, camPos.y, camPos.z, 1.0f}}, fov};
            if (shvi::invoke<std::int32_t>(kPublishCoopView, &view, &renderedView) == kCoopViewApplied) {
                if (!renderConfirmed) shvi::api()->log("story_probe: coop gameplay viewport updated");
                renderConfirmed = true;
                timeWithoutViewport = 0.0f;
                return;
            }
        }
        // dt is capped by the script loop; a suspended or stalled frame
        // does not spend the camera's retry window.
        timeWithoutViewport += dt;
        if (timeWithoutViewport >= 1.5f) {
            shvi::api()->log("story_probe: no gameplay viewport accepted the coop view");
            disable();
            set_status("CAM COOP: esperando que vuelva la vista compartida");
        }
    }

    void get_movement_basis(float& fx, float& fy, float& rx, float& ry) const {
        const auto& forward = renderedView.pose[1];
        const float length = std::hypot(forward[0], forward[1]);
        if (length > 0.001f && std::isfinite(length)) {
            fx = forward[0] / length;
            fy = forward[1] / length;
        } else {
            fx = -std::sin(yawRad);
            fy =  std::cos(yawRad);
        }
        rx = fy;
        ry = -fx;
    }
};

// Build exact 3D camera basis from (lookTarget - camPos)
bool build_cam_basis_3d(Vec3 camPos, Vec3 lookTarget, Vec3& outFwd, Vec3& outRight, Vec3& outUp) {
    Vec3 look{lookTarget.x - camPos.x, lookTarget.y - camPos.y, lookTarget.z - camPos.z};
    float len3 = std::sqrt(look.x * look.x + look.y * look.y + look.z * look.z);
    if (len3 < 0.1f) return false;
    outFwd = Vec3{look.x / len3, look.y / len3, look.z / len3};

    float rlen = std::sqrt(outFwd.x * outFwd.x + outFwd.y * outFwd.y);
    if (rlen < 0.001f) return false;
    outRight = Vec3{outFwd.y / rlen, -outFwd.x / rlen, 0.0f};

    outUp = Vec3{
        outRight.y * outFwd.z - outRight.z * outFwd.y,
        outRight.z * outFwd.x - outRight.x * outFwd.z,
        outRight.x * outFwd.y - outRight.y * outFwd.x
    };
    return true;
}

bool get_cam_rot_basis_2d(Vec3 rotRad, float& fx, float& fy, float& rx, float& ry) {
    if (!finite(rotRad)) return false;
    float yaw = rotRad.z;
    fx = -std::sin(yaw);
    fy =  std::cos(yaw);
    rx =  fy;
    ry = -fx;
    return true;
}

void get_screen_2d_basis_from_view(Vec3 camPos, Vec3 lookTarget, Ref player, bool hasForward,
                                   float& fx, float& fy, float& rx, float& ry) {
    if (finite(camPos) && finite(lookTarget)) {
        float dx = lookTarget.x - camPos.x;
        float dy = lookTarget.y - camPos.y;
        float len = std::sqrt(dx * dx + dy * dy);
        if (len > 0.05f) {
            fx = dx / len;
            fy = dy / len;
            rx = fy;
            ry = -fx;
            return;
        }
    }
    if (hasForward) {
        Vec3 fwd = A::GET_ENTITY_FORWARD_VECTOR(player);
        float len = std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y);
        if (finite(fwd) && len > 0.001f) {
            fx = fwd.x / len;
            fy = fwd.y / len;
            rx = fy;
            ry = -fx;
            return;
        }
    }
    fx = 0.0f; fy = 1.0f; rx = 1.0f; ry = 0.0f;
}

bool is_owned_clone(Ref actor, Ref player) {
    return valid(actor) && !same(actor, player) && !same(actor, A::PLAYER_PED_ID()) && A::DOES_ENTITY_EXIST(actor);
}

// Only the serialized script loop touches this queue. World enumeration can
// still return a detached actor, including after a timeout.
enum class Cleanup { Remove, Replace, Reset };
struct Removal {
    explicit Removal(const CloneSlot& c, Cleanup kind, std::uint64_t now)
        : actor(c.actor), persChar(c.persChar), slotId(c.slotId), usesNpcAppearance(c.usesNpcAppearance),
          npcRelationship(c.npcRelationship), npcDefaultRelationship(c.npcDefaultRelationship),
          npcBlockedEvents(c.npcBlockedEvents), wasMoving(c.wasMoving), wasInVeh(c.wasInVeh),
          wasAiming(c.wasAiming), action(kind) { start(now); }

    Ref actor, persChar;
    std::size_t slotId;
    bool usesNpcAppearance;
    std::uint32_t npcRelationship, npcDefaultRelationship;
    bool npcBlockedEvents, wasMoving, wasInVeh, wasAiming;
    std::uint64_t removalDeadlineMs = 0, nextRemovalAttemptMs = 0;
    bool removalFailed = false;
    Cleanup action = Cleanup::Remove;
    std::uint64_t started = 0;
    unsigned attempts = 0, contextMisses = 0, ownerMisses = 0, faults = 0;
    bool prepared = false, claimTried = false, returned = false;
    int mission = -1, owner = -1;
    const char* reason = "queued";

    void start(std::uint64_t now) {
        started = nextRemovalAttemptMs = now;
        mission = owner = -1;
        removalDeadlineMs = now + 5000;
        removalFailed = false;
        attempts = contextMisses = ownerMisses = faults = 0;
        reason = "queued";
    }
};
std::vector<Removal> removals;

bool cleaning(std::size_t slot) {
    return find_active_clone(removals, slot) != removals.end();
}

bool detaching(Ref actor) {
    return std::any_of(removals.begin(), removals.end(),
        [actor](const Removal& r) { return same(actor, r.actor); });
}

struct RemovalSupport {
    bool context, mission, owner, claim, despawn, release;
    bool keep, tasks, secondary, relationship, defaultGroup, blocked, ambient;
};

void log_removal(const Removal& r, const char* event, std::uint64_t now) {
    char line[448];
    std::snprintf(line, sizeof(line),
        "story_probe: cleanup %s P%zu actor=%llX:%llX type=%s action=%s elapsed=%llums attempts=%u "
        "contextMisses=%u ownerMisses=%u dispatchErrors=%u mission=%d owner=%d claimTried=%d vehicle=%d moving=%d aiming=%d last=%s",
        event, r.slotId + 2, r.actor.lo, r.actor.hi,
        r.usesNpcAppearance ? "npc" : valid(r.persChar) ? "persistent" : "clone",
        r.action == Cleanup::Replace ? "replace" : r.action == Cleanup::Reset ? "reset" : "remove",
        now - r.started, r.attempts, r.contextMisses, r.ownerMisses, r.faults, r.mission, r.owner, r.claimTried,
        r.wasInVeh, r.wasMoving, r.wasAiming, r.reason);
    shvi::api()->log(line);
}

bool dispatched() {
    return shvi::api()->native_call_succeeded() != 0;
}

// Compare the original two-cell identity even if a pointer-taking native
// clears its argument. A timeout stops writes, never observation.
bool poll_removal(Removal& r, Ref player, const RemovalSupport& cap, std::uint64_t now) {
    const Ref actor = r.actor;
    const auto ok = [&](const char* failure) {
        if (dispatched()) return true;
        ++r.faults;
        r.reason = failure;
        return false;
    };
    const auto gone = [&] {
        const bool exists = A::DOES_ENTITY_EXIST(actor);
        return ok("existence-query-failed") && !exists;
    };
    const auto released = [&] {
        const bool mission = A::IS_ENTITY_A_MISSION_ENTITY(actor);
        return ok("mission-query-failed") && !mission;
    };
    if (now >= r.removalDeadlineMs) r.removalFailed = true;
    if (!valid(actor)) { r.reason = "invalid-ref"; return false; }
    if (gone()) return true;
    if (!dispatched()) return false;
    const Ref current = A::PLAYER_PED_ID();
    if (!ok("player-query-failed") || !valid(current) || same(actor, player) || same(actor, current)) {
        r.reason = "protected-or-unknown-player";
        return false;
    }
    if (r.returned && cap.mission) {
        if (released()) return true;
        if (!dispatched()) return false;
    }
    if (r.removalFailed || now < r.nextRemovalAttemptMs) return false;
    const bool persistent = valid(r.persChar);
    if (persistent && (!cap.despawn || !A::_IS_PERSISTENT_CHARACTER_VALID(r.persChar) ||
                       !same(A::_GET_PERSCHAR_PED_INDEX(r.persChar), actor))) {
        r.reason = "persistent-unavailable-or-mismatch";
        return false;
    }
    if (r.usesNpcAppearance && (!cap.release || !cap.mission)) {
        r.reason = "return-unavailable";
        return false;
    }
    if (!cap.context || !shvi::invoke<std::int32_t>(shvi_engine_hash("VI_COOP_REQUEST_PED_REMOVAL_CONTEXT"))) {
        ++r.contextMisses;
        r.reason = cap.context ? "waiting-context" : "missing-bridge";
        if (cap.context) ok("context-query-failed");
        return false;
    }
    r.mission = cap.mission ? int(A::IS_ENTITY_A_MISSION_ENTITY(actor)) : -1;
    if (cap.mission && !ok("mission-query-failed")) return false;
    r.owner = cap.owner ? int(A::DOES_ENTITY_BELONG_TO_THIS_SCRIPT(actor)) : -1;
    if (cap.owner && !ok("owner-query-failed")) return false;
    // A non-null mission context can belong to an unrelated script.
    // Do not spend a retry window or mutate that script's mission ped.
    if (!persistent && r.mission == 1 && r.owner != 1) {
        ++r.ownerMisses;
        r.reason = "waiting-mission-owner";
        return false;
    }
    r.nextRemovalAttemptMs = now + 250;
    if (!r.prepared) {
        if (cap.keep) A::SET_PED_KEEP_TASK(actor, false);
        if (cap.keep && !ok("prepare-keep-failed")) return false;
        if (cap.tasks) A::CLEAR_PED_TASKS(actor, false, false);
        if (cap.tasks && !ok("prepare-tasks-failed")) return false;
        if (cap.secondary) A::CLEAR_PED_SECONDARY_TASK(actor);
        if (cap.secondary && !ok("prepare-secondary-failed")) return false;
        if (r.usesNpcAppearance) {
            if (cap.relationship) A::SET_PED_RELATIONSHIP_GROUP_HASH(actor, r.npcRelationship);
            if (cap.relationship && !ok("prepare-relationship-failed")) return false;
            if (cap.defaultGroup) A::SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(actor, r.npcDefaultRelationship);
            if (cap.defaultGroup && !ok("prepare-defaultGroup-failed")) return false;
            if (cap.blocked) A::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(actor, r.npcBlockedEvents);
            if (cap.blocked && !ok("prepare-blocked-failed")) return false;
            if (cap.ambient) A::SET_PED_CAN_PLAY_AMBIENT_ANIMS(actor, true);
            if (cap.ambient && !ok("prepare-ambient-failed")) return false;
        }
        r.prepared = true;
    }
    // A missed context arms extra ticks in the core. Only back off
    // after an actual request, never skip a newly eligible tick.
    ++r.attempts;
    r.nextRemovalAttemptMs = now + (r.attempts == 1 ? 250 : r.attempts == 2 ? 500 : 1000);
    Ref copy = actor;
    if (r.usesNpcAppearance) {
        A::SET_ENTITY_AS_NO_LONGER_NEEDED(shvi_p2u(&copy));
        if (!ok("return-dispatch-failed")) return false;
        r.returned = true;
        r.reason = "return-requested";
        return gone() || (dispatched() && released());
    }
    if (persistent) {
        A::_FORCE_DESPAWN_PERSCHAR(r.persChar);
        if (!ok("despawn-dispatch-failed")) return false;
        r.reason = "despawn-requested";
    } else {
        // Never transfer a mission entity from another script. Only claim
        // a known, non-mission clone once after a direct attempt.
        if (r.attempts > 1 && !r.claimTried && cap.claim && r.mission == 0 && r.owner == 0) {
            r.claimTried = true;
            A::SET_ENTITY_AS_MISSION_ENTITY(actor, true, false);
            if (!ok("claim-dispatch-failed")) return false;
        }
        A::DELETE_PED(shvi_p2u(&copy));
        if (!ok("delete-dispatch-failed")) return false;
        r.reason = valid(copy) ? "delete-ref-kept" : "delete-ref-cleared";
    }
    return gone();
}

// A replacement already has a live successor. Only explicit removal frees
// preferences, and resetting queues a spawn after retiring the old identity.
template<class FreeDevice, class Create>
auto advance_cleanup(std::vector<Removal>::iterator it, Ref player, const RemovalSupport& cap,
                     std::uint64_t now, FreeDevice freeDevice, Create create) {
    const bool failed = it->removalFailed;
    const auto attempts = it->attempts;
    if (poll_removal(*it, player, cap, now)) {
        log_removal(*it, "confirmed", now);
        const auto slot = it->slotId;
        const auto action = it->action;
        const auto next = removals.erase(it);
        if (action == Cleanup::Remove) {
            freeDevice(slot);
            shvi::api()->log("story_probe: clone removal confirmed");
        } else if (action == Cleanup::Reset && !create(slot)) {
            shvi::api()->log("story_probe: reset failed to queue default appearance");
        }
        return next;
    }
    if (it->attempts != attempts) log_removal(*it, "attempt", now);
    if (!failed && it->removalFailed) {
        log_removal(*it, "timeout", now);
        set_status("Actor cleanup timed out - retry in player menu");
    }
    return std::next(it);
}

Ref find_nearest_vehicle(Vec3 pos, float maxDist) {
    std::vector<Ref> vehs(256);
    int n = shvi::world_get_all(SHVI_ENTITY_VEHICLE, vehs.data(), static_cast<int>(vehs.size()));
    Ref best{};
    float bestD2 = maxDist * maxDist;
    for (int i = 0; i < n && i < static_cast<int>(vehs.size()); ++i) {
        if (!valid(vehs[i]) || !A::DOES_ENTITY_EXIST(vehs[i])) continue;
        Vec3 vp = A::GET_ENTITY_COORDS(vehs[i], true);
        if (!finite(vp)) continue;
        float d2 = dist_sq(pos, vp);
        if (d2 < bestD2) {
            bestD2 = d2;
            best = vehs[i];
        }
    }
    return best;
}

template <typename CanUse>
Ref find_nearest_skin_source(Vec3 pos, float maxDist, const CanUse& canUse) {
    const auto count = shvi::world_get_all(SHVI_ENTITY_PED, nullptr, 0);
    if (count <= 0) return {};
    std::vector<Ref> peds(static_cast<std::size_t>(count) + 16);
    const int read = shvi::world_get_all(SHVI_ENTITY_PED, peds.data(), static_cast<int>(peds.size()));
    Ref best{};
    float bestD2 = maxDist * maxDist;
    for (int i = 0; i < read && i < static_cast<int>(peds.size()); ++i) {
        const Ref ped = peds[i];
        if (!canUse(ped)) continue;
        const Vec3 position = A::GET_ENTITY_COORDS(ped, true);
        if (!finite(position)) continue;
        const float distance = dist_sq(pos, position);
        if (distance < bestD2) {
            bestD2 = distance;
            best = ped;
        }
    }
    return best;
}

struct PendingSpawn {
    std::unique_ptr<trainer::Trainer> sample;
    std::uint64_t startMs = 0;
    std::uint64_t waitingSinceMs = 0;
    std::size_t slotId = 0;
    int retriesLeft = 3;
    bool slowReported = false;

    coop_menu::SlotState state() const {
        if (sample && sample->SpawnPinLost()) return coop_menu::SlotState::Untracked;
        if (sample && (sample->SpawnUncertain() || slowReported)) return coop_menu::SlotState::Waiting;
        return coop_menu::SlotState::Creating;
    }
    bool queueRetry() {
        if (!endedWithoutActor() || retriesLeft <= 0) return false;
        sample.reset();
        --retriesLeft;
        waitingSinceMs = 0;
        slowReported = false;
        return true;
    }
    bool endedWithoutActor() const {
        return sample && !sample->SpawnUncertain() && !sample->SpawnPending() &&
               !valid(sample->ConfirmedSpawn());
    }
};

auto next_spawn(std::vector<PendingSpawn>& queue) {
    // An uncertain or slow request still owns its slot. Other slots can
    // proceed independently because each accepts only its own task result.
    for (auto& spawn : queue) {
        if (spawn.sample && spawn.state() == coop_menu::SlotState::Creating) return queue.end();
    }
    return std::find_if(queue.begin(), queue.end(), [](const PendingSpawn& spawn) { return !spawn.sample; });
}

Vec3 spot_near_player(Ref player, bool hasForward, int cloneIdx);

// Place each clone in formation in the creation request. Teleporting a newly
// confirmed actor from the script tick can block the game thread on VODKA.
trainer::Trainer::ScriptCall clone_creation(std::size_t slot, trainer::Trainer::ScriptCall call,
                                            std::uint64_t modelOverride = 0,
                                            std::optional<Vec3> fixedPos = std::nullopt) {
    return [slot, call, modelOverride, fixedPos](std::uint32_t program, std::uint32_t offset, const std::uint64_t* args,
                        std::uint32_t count, std::uint64_t* result, std::uint32_t results) -> int {
        // Only the pinned trainer's CreatePed wrapper has this argument layout.
        if (program != 0x48391B87u || offset != 0x18247u)
            return call(program, offset, args, count, result, results);
        std::array<std::uint64_t, 13> request{};
        if (!args || count != request.size() || slot >= kMaxClones) return SHVI_E_INVALID_ARG;
        // Re-read P1 on every refused attempt rather than retaining a stale reference.
        const Ref player = A::PLAYER_PED_ID();
        if (!dispatched() || !valid(player)) return SHVI_E_NOT_READY;
        const Vec3 target = (fixedPos && finite(*fixedPos)) ? *fixedPos : spot_near_player(player, true, static_cast<int>(slot));
        if (!finite(target)) return SHVI_E_NOT_READY;
        std::copy_n(args, count, request.begin());
        if (modelOverride != 0) request[0] = modelOverride;
        request[1] = shvi_f2u(target.x) | (shvi_f2u(target.y) << 32);
        request[2] = shvi_f2u(target.z);
        return call(program, offset, request.data(), count, result, results);
    };
}

bool start_spawn(std::unique_ptr<trainer::Trainer>& sample, Ref player, std::size_t slot, const char* tag,
                 std::uint64_t modelOverride = 0, std::optional<Vec3> fixedPos = std::nullopt) {
    const auto* api = shvi::api();
    if (!SHVI_API_HAS(api, script_object_unpin) || !api->script_object_pin || !api->script_object_unpin) {
        api->log("story_probe: clone creation requires ScriptHook VI task pins");
        return false;
    }
    sample = std::make_unique<trainer::Trainer>();
    sample->SetScriptCall([] { return SHVI_API_HAS(shvi::api(), script_function_call); },
                          clone_creation(slot, shvi::script_function_call, modelOverride, fixedPos));
    sample->settings.requireSpawnTaskResult = true;
    sample->settings.showStatus = false;
    sample->Refresh();
    sample->Tick();
    auto feat = sample->Find("spawn.clone");
    if (!feat || !sample->Activate(*feat)) {
        api->log("story_probe: spawn.clone unavailable");
        sample.reset();
        return false;
    }
    log_pos(tag, A::GET_ENTITY_COORDS(player, true));
    return true;
}

constexpr std::uint32_t kPersCharPlayerJason = 0x072B3FF4u;
constexpr std::uint32_t kPersCharPlayerLucia = 0xD058819Fu;
constexpr std::uint32_t kPersCharStoryLucia  = 0x2FE5AF54u;
constexpr std::uint64_t kModelPlayerLucia    = 0x6B13B6B43F959856ull; // player_story000_00 (Lucia)
constexpr std::uint64_t kModelPlayerJason    = 0xFBF1DAE41545B75Dull; // player_story000_01 (Jason)
constexpr std::uint64_t kPersCharSpawnTimeoutMs = 3000;

struct StorySkinDef {
    std::uint32_t hash;
    const char* name;
    std::uint64_t fallbackModel;
};

constexpr StorySkinDef kStorySkins[] = {
    {kPersCharPlayerJason, "Jason",          kModelPlayerJason},
    {kPersCharPlayerLucia, "Lucia",          kModelPlayerLucia},
    {kPersCharStoryLucia,  "Lucia (Story)",  kModelPlayerLucia},
    {0x89F3B0F2u,          "Chester",        0x979140B54D3C357Bull},
    {0xBF1039AFu,          "Shanese",        0xE4D48E328CA57B92ull},
    {0xE71C90BBu,          "Vicki",          0x63073D1EE4A0783Aull},
    {0x01D27A98u,          "Wyman",          0x76596606902DA9B0ull},
    {0x0C5B75FBu,          "Nate",           0x51BB15FE764813B4ull},
    {0x025ABBB7u,          "Lori",           0x02DF496E0482EB58ull},
    {0x3A0E525Du,          "Marv",           0x514AC8CD0E5A255Bull},
    {0x0F8E1A9Bu,          "Jojo",           0ull},
    {0x05CB9F45u,          "Glasses",        0ull},
    {0x03114189u,          "Cop",            0ull},
    {0x0DAA44C8u,          "Security Guard", 0ull},
    {0x0ABDACB9u,          "Bouncer",        0ull},
    {0x0C5999DFu,          "Bartender",      0ull},
    {0x032E1164u,          "Club Dancer",    0ull},
};

bool is_bare_ambient_body_model(std::uint64_t modelKey) {
    return modelKey == 0x64C136F030398043ull || // ambient_malebody
           modelKey == 0xC9888B65009B33B7ull || // ambient_femalebody
           modelKey == 0xCE84EA910DEF056Bull || // ambient_femalebb
           modelKey == 0x358D8C4361A025E3ull;   // ambient_malexxl
}

bool is_protagonist_character_hash(std::uint32_t hash) {
    return hash == kPersCharPlayerJason || hash == kPersCharPlayerLucia;
}

const char* default_character_name_for_model(std::uint64_t modelKey) {
    if (modelKey == kModelPlayerLucia) return "Lucia";
    if (modelKey == kModelPlayerJason) return "Jason";
    return "Default";
}

const StorySkinDef* find_story_skin_def(std::uint32_t hash) {
    for (const auto& def : kStorySkins) {
        if (def.hash == hash) return &def;
    }
    return nullptr;
}

enum class CharacterSwapMode { PersChar, ModelSpawn };

struct CharacterSwapPlan {
    CharacterSwapMode mode = CharacterSwapMode::ModelSpawn;
    std::uint64_t modelKey = 0;
    std::uint64_t fallbackModelKey = 0;
    Ref persChar{};
};

// Choose how to swap a clone's character:
// - Default (0) and protagonists (Jason/Lucia) spawn an independent ped via their 64-bit ModelKey
//   so they work at any story point without stealing a mission persistent character.
// - Story NPCs try async _FORCE_SPAWN_PERSCHAR first (preserving full story outfits) and fall back
//   to spawning their resolved non-bare 64-bit ModelKey if perschar is busy, unregistered, or times out.
std::optional<CharacterSwapPlan> plan_character_swap(std::uint32_t hash, std::uint64_t protagonistModel,
                                                     bool hasPersChar, bool hasDespawnPers,
                                                     Ref persChar, bool persCharBusy,
                                                     std::uint64_t validModelKey) {
    if (hash == 0u) {
        if (protagonistModel == 0) return std::nullopt;
        return CharacterSwapPlan{CharacterSwapMode::ModelSpawn, protagonistModel, 0, {}};
    }
    const bool usableModel = validModelKey != 0 && !is_bare_ambient_body_model(validModelKey);
    const bool usablePers = hasPersChar && hasDespawnPers && valid(persChar) && !persCharBusy;
    if (is_protagonist_character_hash(hash)) {
        if (usableModel) return CharacterSwapPlan{CharacterSwapMode::ModelSpawn, validModelKey, 0, {}};
        if (usablePers) return CharacterSwapPlan{CharacterSwapMode::PersChar, 0, 0, persChar};
        return std::nullopt;
    }
    if (usablePers) {
        return CharacterSwapPlan{CharacterSwapMode::PersChar, 0, usableModel ? validModelKey : 0, persChar};
    }
    if (usableModel) {
        return CharacterSwapPlan{CharacterSwapMode::ModelSpawn, validModelKey, 0, {}};
    }
    return std::nullopt;
}

struct PendingCharacterSwap {
    std::size_t slotId = 0;
    Ref recipient{};
    std::uint32_t persCharHash = 0;
    Ref persChar{};
    std::uint64_t modelKey = 0;
    std::uint64_t fallbackModelKey = 0;
    std::string name;
    CharacterSwapMode mode = CharacterSwapMode::ModelSpawn;
    bool persCharForced = false;
    std::uint64_t startedAtMs = 0;
    std::uint64_t deadlineMs = 0;
    std::uint64_t waitingSinceMs = 0;
    Vec3 spawnPos{};
    bool hasSpawnPos = false;
    std::unique_ptr<trainer::Trainer> sample;
    int retriesLeft = 3;
    bool slowReported = false;

    bool endedWithoutActor() const {
        return sample && !sample->SpawnUncertain() && !sample->SpawnPending() &&
               !valid(sample->ConfirmedSpawn());
    }
    bool queueRetry() {
        if (!endedWithoutActor() || retriesLeft <= 0) return false;
        sample.reset();
        --retriesLeft;
        waitingSinceMs = 0;
        slowReported = false;
        return true;
    }
};

float normalize_stick(std::int16_t raw, std::int16_t deadzone) {
    float v = static_cast<float>(raw);
    float dz = static_cast<float>(deadzone);
    if (std::fabs(v) <= dz) return 0.0f;
    float sign = v > 0.0f ? 1.0f : -1.0f;
    float norm = (std::fabs(v) - dz) / (32767.0f - dz);
    return clampf(norm, 0.0f, 1.0f) * sign;
}

float normalize_u16_axis(std::uint32_t raw, float deadzone) {
    float v = (static_cast<float>(raw) - 32767.5f) / 32767.5f;
    if (std::fabs(v) <= deadzone) return 0.0f;
    float sign = v > 0.0f ? 1.0f : -1.0f;
    float norm = (std::fabs(v) - deadzone) / (1.0f - deadzone);
    return clampf(norm, 0.0f, 1.0f) * sign;
}

bool device_in_use(const std::vector<CloneSlot>& clones, InputDevice dev, int ignoreIdx = -1) {
    if (dev == InputDevice::None) return false;
    for (int i = 0; i < static_cast<int>(clones.size()); ++i) {
        if (i != ignoreIdx && clones[i].device == dev) return true;
    }
    return false;
}

bool is_device_available(InputDevice dev, const bool padConnected[4], const WinMmPadInfo winmm[kMaxWinMmPads]) {
    switch (dev) {
        case InputDevice::Pad0: return padConnected[0];
        case InputDevice::Pad1: return padConnected[1];
        case InputDevice::Pad2: return padConnected[2];
        case InputDevice::Pad3: return padConnected[3];
        case InputDevice::Joy0: return winmm[0].connected;
        case InputDevice::Joy1: return winmm[1].connected;
        case InputDevice::Joy2: return winmm[2].connected;
        case InputDevice::Joy3: return winmm[3].connected;
        case InputDevice::Keyboard:
        case InputDevice::None: return true;
        default: return false;
    }
}

InputDevice pick_default_device(const std::vector<CloneSlot>& clones, const bool padConnected[4],
                                const WinMmPadInfo winmm[kMaxWinMmPads], InputDevice primary,
                                const std::array<ClonePreferences, kMaxClones>& preferences) {
    constexpr InputDevice kPriority[] = {
        InputDevice::Pad0, InputDevice::Pad1, InputDevice::Pad2, InputDevice::Pad3,
        InputDevice::Joy0, InputDevice::Joy1, InputDevice::Joy2, InputDevice::Joy3,
        InputDevice::Keyboard
    };
    for (InputDevice dev : kPriority) {
        const bool reserved = std::any_of(preferences.begin(), preferences.end(), [dev](const ClonePreferences& preference) {
            return !preference.autoAssignDevice && preference.device == dev;
        });
        if (dev != primary && !reserved && is_device_available(dev, padConnected, winmm) && !device_in_use(clones, dev)) {
            return dev;
        }
    }
    return InputDevice::None;
}

bool can_assign_device(std::size_t slot, InputDevice device, const std::vector<CloneSlot>& clones,
                       const std::array<ClonePreferences, kMaxClones>& preferences,
                       const bool padConnected[4], const WinMmPadInfo winmm[kMaxWinMmPads], InputDevice primary) {
    if (device == InputDevice::None) return true;
    if (device == primary || !is_device_available(device, padConnected, winmm)) return false;
    for (std::size_t other = 0; other < preferences.size(); ++other) {
        if (other == slot) continue;
        const auto actor = find_active_clone(clones, other);
        if ((actor != clones.end() && actor->device == device) ||
            (!preferences[other].autoAssignDevice && preferences[other].device == device)) return false;
    }
    return true;
}

template<class CanAssign>
InputDevice cycle_device_for_clone(const CloneSlot& clone, CanAssign canAssign) {
    constexpr InputDevice kOrder[] = {
        InputDevice::Pad0, InputDevice::Pad1, InputDevice::Pad2, InputDevice::Pad3,
        InputDevice::Joy0, InputDevice::Joy1, InputDevice::Joy2, InputDevice::Joy3,
        InputDevice::Keyboard, InputDevice::None
    };
    constexpr int kCount = static_cast<int>(sizeof(kOrder) / sizeof(kOrder[0]));
    int cur = 0;
    for (int i = 0; i < kCount; ++i) {
        if (kOrder[i] == clone.device) { cur = i; break; }
    }
    for (int step = 1; step <= kCount; ++step) {
        InputDevice cand = kOrder[(cur + step) % kCount];
        if (canAssign(clone.slotId, cand)) return cand;
    }
    return clone.device;
}

struct CloneKeyboardEdges {
    bool qHeld = false, eHeld = false;

    template<class Down>
    CloneInput sample(Down down) {
        // Track physical presses even across aim, shortcut and menu transitions.
        const bool q = down('Q'), e = down('E');
        const bool previous = q && !qHeld, next = e && !eHeld;
        qHeld = q;
        eHeld = e;
        CloneInput in{};
        if (down(kVkCtrl)) return in;
        in.aim = down(kVkRButton) || down(kVkC);
        if (in.aim) in.manualSwitchDir = next ? 1 : previous ? -1 : 0;
        else in.interactPressed = next;
        return in;
    }
};

bool clone_break_free_requested(CloneInput& in, bool underAttack, bool nearby) {
    // Aiming E can escape a grab, but proximity alone must not consume a switch.
    if (underAttack && in.manualSwitchDir == 1) {
        in.manualSwitchDir = 0;
        return true;
    }
    return (underAttack && in.jumpPressed) || (in.interactPressed && (underAttack || nearby));
}

CloneInput read_device_input(InputDevice dev, const XInputState padStates[4], const bool padConnected[4],
                             const WinMmPadInfo winmm[kMaxWinMmPads],
                             bool prevJump[static_cast<int>(InputDevice::Count)],
                             bool prevVehToggle[static_cast<int>(InputDevice::Count)],
                             bool prevWeaponCycle[static_cast<int>(InputDevice::Count)],
                             bool prevInteract[static_cast<int>(InputDevice::Count)] = nullptr,
                             CloneInput keyboard = {}) {
    CloneInput in{};
    int dIdx = static_cast<int>(dev);
    bool jumpDown = false;
    bool vehDown = false;
    bool wpnDown = false;
    bool interactDown = false;

    if (dev == InputDevice::Keyboard) {
        bool w = key_down(kVkW);
        bool s = key_down(kVkS);
        bool a = key_down(kVkA);
        bool d = key_down(kVkD);
        bool sp = key_down(kVkSpace);
        bool sh = key_down(kVkLShift);
        bool al = key_down(kVkLAlt);
        bool ctrl = key_down(kVkCtrl);
        in.moveFwd    = (w ? 1.0f : 0.0f) - (s ? 1.0f : 0.0f);
        in.moveRight  = (d ? 1.0f : 0.0f) - (a ? 1.0f : 0.0f);
        in.throttle   = w ? 1.0f : 0.0f;
        in.brake      = s ? 1.0f : 0.0f;
        in.steer      = in.moveRight;
        in.walk       = al;
        in.sprint     = sh;
        in.aim        = keyboard.aim;
        in.manualSwitchDir = keyboard.manualSwitchDir;
        in.fire       = !ctrl && (key_down(kVkLButton) || key_down(kVkG));
        in.accel      = w;
        in.reverse    = s;
        in.steerLeft  = a;
        in.steerRight = d;
        in.handbrake  = sp;
        in.boost      = sh;
        jumpDown      = sp;
        vehDown       = !ctrl && key_down(kVkF);
        wpnDown       = !ctrl && key_down(kVkTab);
    } else if (dev == InputDevice::Pad0 || dev == InputDevice::Pad1 ||
               dev == InputDevice::Pad2 || dev == InputDevice::Pad3) {
        const int slot = dev == InputDevice::Pad0 ? 0 : dIdx - 1;
        if (padConnected[slot]) {
            const auto& gp = padStates[slot].Gamepad;
            float lx = normalize_stick(gp.sThumbLX, kXInputLeftDeadzone);
            float ly = normalize_stick(gp.sThumbLY, kXInputLeftDeadzone);
            float rx = normalize_stick(gp.sThumbRX, kXInputRightDeadzone);
            float ry = normalize_stick(gp.sThumbRY, kXInputRightDeadzone);
            in.moveRight  = lx;
            in.moveFwd    = ly;
            in.aimRight   = rx;
            in.aimUp      = ry;
            in.throttle   = static_cast<float>(gp.bRightTrigger) / 255.0f;
            in.brake      = static_cast<float>(gp.bLeftTrigger) / 255.0f;
            in.steer      = lx;
            in.sprint     = (gp.wButtons & (kXInputA | kXInputLeftThumb)) != 0;
            in.aim        = gp.bLeftTrigger > 80;
            in.fire       = gp.bRightTrigger > 120;
            in.accel      = gp.bRightTrigger > kXInputTriggerThresh;
            in.reverse    = gp.bLeftTrigger > kXInputTriggerThresh;
            in.steerLeft  = lx < -0.25f;
            in.steerRight = lx > 0.25f;
            in.handbrake  = (gp.wButtons & (kXInputA | kXInputRightShoulder)) != 0;
            in.boost      = gp.bRightTrigger > 225 && !in.handbrake;
            jumpDown      = (gp.wButtons & kXInputX) != 0;
            vehDown       = (gp.wButtons & kXInputY) != 0;
            wpnDown       = (gp.wButtons & kXInputLeftShoulder) != 0;
            interactDown  = (gp.wButtons & kXInputB) != 0;
        }
    } else if (dev == InputDevice::Joy0 || dev == InputDevice::Joy1 ||
               dev == InputDevice::Joy2 || dev == InputDevice::Joy3) {
        int j = dIdx - static_cast<int>(InputDevice::Joy0);
        if (winmm[j].connected) {
            const auto& ji = winmm[j].state;
            float lx = normalize_u16_axis(ji.dwXpos, 0.22f);
            float ly = -normalize_u16_axis(ji.dwYpos, 0.22f);
            float rx = normalize_u16_axis(ji.dwZpos, 0.22f);
            float ry = -normalize_u16_axis(ji.dwRpos, 0.22f);
            std::uint32_t b = ji.dwButtons;
            // Sony DS4/DualSense HID mapping: bit0=Square, bit1=Cross, bit3=Triangle, bit4=L1, bit5=R1, bit6=L2, bit7=R2, bit10=L3
            in.moveRight  = lx;
            in.moveFwd    = ly;
            in.aimRight   = rx;
            in.aimUp      = ry;
            in.throttle   = (b & (1u << 7)) ? 1.0f : 0.0f;
            in.brake      = (b & (1u << 6)) ? 1.0f : 0.0f;
            in.steer      = lx;
            in.sprint     = (b & ((1u << 1) | (1u << 10))) != 0;
            in.aim        = (b & (1u << 6)) != 0;
            in.fire       = (b & (1u << 7)) != 0;
            in.accel      = (b & (1u << 7)) != 0;
            in.reverse    = (b & (1u << 6)) != 0;
            in.steerLeft  = lx < -0.25f;
            in.steerRight = lx > 0.25f;
            in.handbrake  = (b & ((1u << 1) | (1u << 5))) != 0;
            in.boost      = in.accel && !in.handbrake;
            jumpDown      = (b & 1u) != 0;
            vehDown       = (b & (1u << 3)) != 0;
            wpnDown       = (b & (1u << 4)) != 0;
            interactDown  = (b & (1u << 2)) != 0;
        }
    }

    in.jumpPressed        = jumpDown && !prevJump[dIdx];
    in.vehTogglePressed   = vehDown && !prevVehToggle[dIdx];
    in.weaponCyclePressed = wpnDown && !prevWeaponCycle[dIdx];
    if (dev == InputDevice::Keyboard) {
        in.interactPressed = keyboard.interactPressed;
    } else if (prevInteract) {
        in.interactPressed = interactDown && !prevInteract[dIdx];
        prevInteract[dIdx] = interactDown;
    } else {
        in.interactPressed = interactDown;
    }
    prevJump[dIdx]        = jumpDown;
    prevVehToggle[dIdx]   = vehDown;
    prevWeaponCycle[dIdx] = wpnDown;
    return in;
}

std::uint32_t joaat(const char* s) {
    std::uint32_t h = 0;
    while (s && *s) {
        char c = *s++;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        h += static_cast<std::uint8_t>(c);
        h += (h << 10);
        h ^= (h >> 6);
    }
    h += (h << 3);
    h ^= (h >> 11);
    h += (h << 15);
    return h;
}

struct CloneWeaponEntry {
    std::uint32_t hash;
    const char* name;
};

// Verified GTA VI WEAPONSPEC_*_DEFAULT hashes from nativedb/db/1794606036/names/weapons.tsv
constexpr CloneWeaponEntry kKnownCloneWeapons[] = {
    {0x5875B5DCu, "Klose K17 (Pistol)"},
    {0x362C337Eu, "Girardi ES9 (Pistol)"},
    {0x63701876u, "Duke 1922 (Pistol)"},
    {0x29EB8AE0u, "Kalinga .50 (Pistol)"},
    {0xA0F6D6A7u, "Nipper .38 (Pistol)"},
    {0x63900E61u, "Mustang .357 (Revolver)"},
    {0x9B877501u, "Vom Feuer VF5 (SMG)"},
    {0x78F78BADu, "AdB PD-90 (SMG)"},
    {0x241C85A2u, "Wortham W-10 (Micro SMG)"},
    {0xF238661Cu, "Moreland 850 (Shotgun)"},
    {0xA4C51AAEu, "Super400 (Combat Shotgun)"},
    {0x62315124u, "KVGA-12 (Auto Shotgun)"},
    {0x298D4E30u, "Duke 556 (Carbine)"},
    {0x5DD5E66Du, "Kozlov KZ-59 (Assault Rifle)"},
    {0xD20C3144u, "AdB FRA (Battle Rifle)"},
    {0xD1882243u, "AdB M350 (LMG)"},
    {0x13A8DC79u, "Laird 350 (Sniper)"},
    {0xED6E6008u, "Machete"},
};

// Verified GTA VI script-used armed loadouts from nativedb/db/1794606036/names/loadouts.tsv
struct CloneLoadoutEntry {
    std::uint32_t loadoutHash;
    std::uint32_t fallbackWeaponHash;
    const char* name;
};

constexpr CloneLoadoutEntry kCloneLoadouts[] = {
    {0x0541F4BDu, 0x298D4E30u, "Jason Loadout (Rifle + Pistol)"}, // LO_BIL_FINAL_JASON
    {0xC9EF4BC7u, 0x5875B5DCu, "Suppressed Pistol (Jason)"},       // LO_AIR_FINAL_JASON_PISTOL_SUPPRESSED
    {0x80F1D872u, 0x362C337Eu, "Pistol (Paradox)"},                // LO_AG_TSS_PARADOX_PISTOL
    {0xA0C88F2Du, 0x63900E61u, "Magnum Revolver"},                 // LO_AIR_FINAL_KORDELL_MAGNUM
    {0xC0F8999Au, 0x9B877501u, "SMG (Domini)"},                    // LO_AG_TSS_DOMINI_SMG
    {0x301C9F50u, 0xA4C51AAEu, "Combat Shotgun"},                  // LO_AG_TSS_COMBAT_SHOTGUN
    {0x652D94E1u, 0xF238661Cu, "SWAT Shotgun"},                    // LO_BAN_FINAL_SWAT_SHOTGUN
    {0x93FDDD81u, 0x298D4E30u, "SWAT Rifle"},                      // LO_BAN_FINAL_SWAT_RIFLE
    {0xB3D00361u, 0x5DD5E66Du, "Assault Rifle (Lucia)"},           // LO_AIR_FINAL_LUCIA_RIFLE
    {0x2D58B65Eu, 0xD1882243u, "Heavy Weapon (Kordell)"},          // LO_AIR_FINAL_KORDELL_HEAVY
    {0x859497C4u, 0xED6E6008u, "Machete (Melee)"},                 // LO_AG_TSS_MACHETE
};

coop_shortcuts::Buttons shortcut_buttons(std::uint16_t b) {
    return {(b & kXInputLeftShoulder) != 0, (b & kXInputRightShoulder) != 0,
            (b & kXInputLeftThumb) != 0, (b & kXInputRightThumb) != 0,
            (b & kXInputDpadLeft) != 0, (b & kXInputDpadDown) != 0,
            (b & kXInputDpadRight) != 0, (b & kXInputB) != 0, (b & kXInputA) != 0};
}

coop_shortcuts::Buttons shortcut_buttons(const JoyInfoEx& ji) {
    const auto b = ji.dwButtons;
    const auto pov = ji.dwPOV;
    return {(b & (1u << 4)) != 0, (b & (1u << 5)) != 0,
            (b & (1u << 10)) != 0, (b & (1u << 11)) != 0,
            pov >= 22500 && pov <= 31500, pov >= 13500 && pov <= 22500,
            pov >= 4500 && pov <= 13500, (b & (1u << 2)) != 0, (b & (1u << 1)) != 0};
}

coop_shortcuts::Buttons device_shortcuts(InputDevice dev, const XInputState pads[4],
                                         const bool connected[4], const WinMmPadInfo winmm[kMaxWinMmPads]) {
    const auto d = static_cast<int>(dev);
    if (dev == InputDevice::Pad0 || (dev >= InputDevice::Pad1 && dev <= InputDevice::Pad3)) {
        const int slot = dev == InputDevice::Pad0 ? 0 : d - 1;
        if (connected[slot]) return shortcut_buttons(pads[slot].Gamepad.wButtons);
    }
    if (dev >= InputDevice::Joy0 && dev <= InputDevice::Joy3) {
        const int slot = d - static_cast<int>(InputDevice::Joy0);
        if (winmm[slot].connected) return shortcut_buttons(winmm[slot].state);
    }
    return {};
}

struct GamepadMenuEvents {
    bool toggleCamera = false;
    bool toggleMenu = false;
    bool up = false;
    bool down = false;
    bool left = false;
    bool right = false;
    bool select = false;
    bool back = false;
};

struct GamepadMenuPoller {
    bool prevCamera = false;
    bool prevToggle = false;
    bool prevUp = false;
    bool prevDown = false;
    bool prevLeft = false;
    bool prevRight = false;
    bool prevSelect = false;
    bool prevBack = false;
    std::uint64_t upRepeatAt = 0;
    std::uint64_t downRepeatAt = 0;

    void reset_edges() {
        prevCamera = prevToggle = prevUp = prevDown = prevLeft = prevRight = prevSelect = prevBack = true;
        upRepeatAt = downRepeatAt = 0;
    }

    GamepadMenuEvents poll(const XInputState padStates[4], const bool padConnected[4],
                           const WinMmPadInfo winmm[kMaxWinMmPads], std::uint64_t now,
                           bool dpadOnlyNav = false, coop_shortcuts::Menu shortcut = coop_shortcuts::Menu::LbLeft) {
        bool camera = false;
        bool toggle = false, up = false, down = false, left = false, right = false, select = false, back = false;
        for (int s = 0; s < 4; ++s) {
            if (!padConnected[s]) continue;
            const auto& gp = padStates[s].Gamepad;
            const std::uint16_t b = gp.wButtons;
            const float lx = normalize_stick(gp.sThumbLX, kXInputLeftDeadzone);
            const float ly = normalize_stick(gp.sThumbLY, kXInputLeftDeadzone);
            const auto buttons = shortcut_buttons(b);
            camera |= buttons.camera();
            toggle |= buttons.menu(shortcut);
            up     |= ((b & kXInputDpadUp) != 0) || (!dpadOnlyNav && ly > 0.55f);
            down   |= ((b & kXInputDpadDown) != 0) || (!dpadOnlyNav && ly < -0.55f);
            left   |= ((b & kXInputDpadLeft) != 0) || ((b & kXInputLeftShoulder) != 0) || (!dpadOnlyNav && lx < -0.55f);
            right  |= ((b & kXInputDpadRight) != 0) || ((b & kXInputRightShoulder) != 0) || (!dpadOnlyNav && lx > 0.55f);
            select |= (b & kXInputA) != 0;
            back   |= (b & kXInputB) != 0;
        }
        for (int j = 0; j < kMaxWinMmPads; ++j) {
            if (!winmm[j].connected) continue;
            const auto& ji = winmm[j].state;
            const std::uint32_t b = ji.dwButtons;
            const float lx = normalize_u16_axis(ji.dwXpos, 0.22f);
            const float ly = -normalize_u16_axis(ji.dwYpos, 0.22f);
            const std::uint32_t pov = ji.dwPOV;
            const bool povActive = pov != 0xFFFFu && pov != 65535u;
            const bool povUp    = povActive && (pov >= 31500 || pov <= 4500);
            const bool povRight = povActive && (pov >= 4500 && pov <= 13500);
            const bool povDown  = povActive && (pov >= 13500 && pov <= 22500);
            const bool povLeft  = povActive && (pov >= 22500 && pov <= 31500);
            const auto buttons = shortcut_buttons(ji);
            camera |= buttons.camera();
            toggle |= buttons.menu(shortcut);
            up     |= povUp || (!dpadOnlyNav && ly > 0.55f);
            down   |= povDown || (!dpadOnlyNav && ly < -0.55f);
            left   |= povLeft || ((b & (1u << 4)) != 0) || (!dpadOnlyNav && lx < -0.55f);
            right  |= povRight || ((b & (1u << 5)) != 0) || (!dpadOnlyNav && lx > 0.55f);
            select |= (b & (1u << 1)) != 0;
            back   |= (b & (1u << 2)) != 0;
        }

        GamepadMenuEvents ev{};
        ev.toggleCamera = camera && !prevCamera;
        ev.toggleMenu = toggle && !prevToggle;
        if (up) {
            if (!prevUp) { ev.up = true; upRepeatAt = now + 320; }
            else if (now >= upRepeatAt) { ev.up = true; upRepeatAt = now + 130; }
        } else {
            upRepeatAt = 0;
        }
        if (down) {
            if (!prevDown) { ev.down = true; downRepeatAt = now + 320; }
            else if (now >= downRepeatAt) { ev.down = true; downRepeatAt = now + 130; }
        } else {
            downRepeatAt = 0;
        }
        ev.left   = left && !prevLeft;
        ev.right  = right && !prevRight;
        ev.select = select && !prevSelect;
        ev.back   = back && !prevBack;

        prevCamera = camera;
        prevToggle = toggle;
        prevUp     = up;
        prevDown   = down;
        prevLeft   = left;
        prevRight  = right;
        prevSelect = select;
        prevBack   = back;
        return ev;
    }
};

template <typename IsDown>
bool keyboard_gameplay_active(const IsDown& isDown) {
    if (isDown(kVkCtrl)) return false;
    using namespace shvi::ui::vk;
    constexpr int keys[] = {
        kVkW, kVkA, kVkS, kVkD, kVkSpace, kVkShift, kVkF, kVkLButton, kVkRButton, kVkTab,
        'C', 'E', 'M', 'P', 'Q', 'R', 'V', Return, kVkEscape, Back, Up, Down, Left, Right,
    };
    return std::any_of(std::begin(keys), std::end(keys), isDown);
}

InputDevice protagonist_gameplay_device(InputDevice primary, bool keyboardAvailable, bool usingKeyboard) {
    if (keyboardAvailable && usingKeyboard) return InputDevice::Keyboard;
    if (!keyboardAvailable && primary == InputDevice::Keyboard) return InputDevice::None;
    return primary;
}

coop_input::Route protagonist_route(InputDevice primary, bool soloAutomatic, bool keyboardAvailable,
                                    bool usingKeyboard, bool blocked = false) {
    using coop_input::Route;
    if (blocked) return Route::Muted;
    if (soloAutomatic) return Route::Legacy;
    const auto active = protagonist_gameplay_device(primary, keyboardAvailable, usingKeyboard);
    if (active == InputDevice::Keyboard) return Route::Keyboard;
    const auto slot = std::find(kControllerSlots.begin(), kControllerSlots.end(), active);
    if (slot == kControllerSlots.end()) return Route::Muted;
    return static_cast<Route>(static_cast<std::uint32_t>(Route::Controller1) + (slot - kControllerSlots.begin()));
}

float DriverSpeed::sample(Vec3 nose, std::optional<Vec3> velocity, std::optional<Vec3> coords,
                          std::uint64_t now) {
    if (velocity) forward = velocity->x * nose.x + velocity->y * nose.y + velocity->z * nose.z;
    if (!coords) {
        stillSinceMs = 0;
        return forward;
    }

    const auto elapsed = now - positionMs;
    if (!velocity && positionMs) {
        if (elapsed < 20) return forward;
        const Vec3 delta{coords->x - position.x, coords->y - position.y, coords->z - position.z};
        if (delta.x == 0.0f && delta.y == 0.0f && delta.z == 0.0f) {
            // The script can sample the same physics frame more than once.
            // Require repeated stationary samples before allowing reverse at speed.
            if (!stillSinceMs) stillSinceMs = now;
            if (now - stillSinceMs < 120) return forward;
            forward = 0.0f;
        } else if (elapsed < 500) {
            forward = (delta.x * nose.x + delta.y * nose.y + delta.z * nose.z) *
                (1000.0f / static_cast<float>(elapsed));
        }
    }
    stillSinceMs = 0;
    position = *coords;
    positionMs = now;
    return forward;
}

float vehicle_steer_bias(float steer, float speedMps = 0.0f) {
    // SET_VEHICLE_STEER_BIAS writes radians directly to the vehicle steering component (0x74D5E091),
    // unlike internal AI helpers that multiply normalized [-1,1] by GetMaxSteerAngle() (~0.65-0.70 rad).
    // Apply a progressive curve in radians with speed-sensitive attenuation matching RAGE player driving.
    const float mag = clampf(std::fabs(steer), 0.0f, 1.0f);
    if (mag <= 0.02f) return 0.0f;
    constexpr float kMaxSteerRad = 0.68f;
    const float curved = mag * (0.45f + 0.55f * mag);
    const float absSpeed = std::fabs(speedMps);
    const float speedScale = 1.0f / (1.0f + 0.11f * std::max(0.0f, absSpeed - 5.0f));
    return -std::copysign(kMaxSteerRad * curved * speedScale, steer);
}

bool driver_released_throttle(int previousAction, int action) {
    return (previousAction == 34 && action == 9) ||
           ((previousAction == 9 || previousAction == 34) && action == 0);
}

float step_vehicle_steer(float currentBias, float targetBias, float dt, bool releasedThrottle = false) {
    // The steering native submits an absolute angle, so do not carry a
    // residual steering command into a lower-throttle task with a centered stick.
    if (releasedThrottle && targetBias == 0.0f) return 0.0f;
    const bool returning = std::fabs(targetBias) < std::fabs(currentBias) ||
                           (targetBias * currentBias < 0.0f);
    const float rate = returning ? 9.0f : 2.6f;
    const float maxDelta = rate * clampf(dt, 0.001f, 0.1f);
    const float delta = targetBias - currentBias;
    if (std::fabs(delta) <= maxDelta) return targetBias;
    return currentBias + std::copysign(maxDelta, delta);
}

coop_input::Route vehicle_camera_route(bool playerInVeh, bool p1WeaponWheelOpen, InputDevice driverDevice,
                                       bool useChase = false) {
    using coop_input::Route;
    if (useChase || !playerInVeh || p1WeaponWheelOpen || driverDevice == InputDevice::None) {
        return Route::Legacy;
    }
    if (driverDevice == InputDevice::Keyboard) return Route::Keyboard;
    const auto slot = std::find(kControllerSlots.begin(), kControllerSlots.end(), driverDevice);
    if (slot == kControllerSlots.end()) return Route::Legacy;
    return static_cast<Route>(static_cast<std::uint32_t>(Route::Controller1) + (slot - kControllerSlots.begin()));
}

bool pad_gameplay_active(InputDevice dev, const XInputState padStates[4], const bool padConnected[4]) {
    if (dev != InputDevice::Pad0 && dev != InputDevice::Pad1 &&
        dev != InputDevice::Pad2 && dev != InputDevice::Pad3) return false;
    const int slot = dev == InputDevice::Pad0 ? 0 : static_cast<int>(dev) - 1;
    if (!padConnected[slot]) return false;
    const auto& gp = padStates[slot].Gamepad;
    return gp.wButtons != 0 || gp.bLeftTrigger > 35 || gp.bRightTrigger > 35 ||
           std::abs(gp.sThumbLX) > kXInputLeftDeadzone || std::abs(gp.sThumbLY) > kXInputLeftDeadzone ||
           std::abs(gp.sThumbRX) > kXInputRightDeadzone || std::abs(gp.sThumbRY) > kXInputRightDeadzone;
}

// Additional verified weapon hashes observed in GTA VI scripts (trainer_data.inc)
constexpr std::uint32_t kExtraKnownWeaponHashes[] = {
    0x5595784Fu, 0x9C7767FEu, 0x9F8BDBF9u, 0x9B877501u, 0x298D4E30u,
    0xEBA4BBDEu, 0xD17E2826u, 0x74FBF8D2u, 0x0555971Du, 0xF238661Cu,
    0x5AAE9333u, 0x13A8DC79u, 0x25EAE03Cu, 0x59AF43D5u, 0xF591E1D5u,
};

const char* weapon_display_name(std::uint32_t hash) {
    const std::uint32_t unarmed = joaat("WEAPON_UNARMED");
    if (hash == 0 || hash == unarmed) return "Unarmed";
    for (const auto& entry : kKnownCloneWeapons) {
        if (entry.hash == hash) return entry.name;
    }
    for (const auto& lo : kCloneLoadouts) {
        if (lo.loadoutHash == hash) return lo.name;
    }
    return "Weapon";
}

bool is_firearm_weapon(std::uint32_t hash) {
    const std::uint32_t unarmed = joaat("WEAPON_UNARMED");
    return hash != 0 && hash != unarmed;
}

std::uint32_t clone_current_weapon(Ref ped, bool hasGetCurWpn, bool hasHeldWpn = false,
                                   std::uint32_t* equipped = nullptr) {
    if (!valid(ped)) return 0;
    if (hasGetCurWpn) {
        std::uint32_t w = 0;
        if (A::GET_CURRENT_PED_WEAPON(ped, shvi_p2u(&w), 0, false)) {
            if (equipped && dispatched()) *equipped = w;
            if (is_firearm_weapon(w)) return w;
        }
    }
    if (hasHeldWpn) {
        const std::uint32_t h = A::_GET_PED_CURRENT_HELD_WEAPON(ped);
        if (equipped && !*equipped && dispatched()) *equipped = h;
        if (is_firearm_weapon(h)) return h;
    }
    return 0;
}

std::uint32_t clone_effective_weapon(const CloneSlot& c, bool hasGetCurWpn, bool hasHeldWpn = false) {
    if (c.weaponIdx >= 0 && is_firearm_weapon(c.lastEquippedWeapon)) return c.lastEquippedWeapon;
    const std::uint32_t cur = clone_current_weapon(c.actor, hasGetCurWpn, hasHeldWpn);
    if (is_firearm_weapon(cur)) return cur;
    return 0;
}

void push_unique_weapon(std::vector<std::uint32_t>& list, std::uint32_t hash) {
    if (!is_firearm_weapon(hash)) return;
    if (std::find(list.begin(), list.end(), hash) == list.end()) {
        list.push_back(hash);
    }
}

std::vector<std::uint32_t> collect_ped_weapons(Ref ped, bool hasHasWeapon, bool hasGetCurWpn,
                                               bool hasBestWpn, bool hasHeldWpn = false) {
    std::vector<std::uint32_t> weapons;
    if (!valid(ped) || !A::DOES_ENTITY_EXIST(ped)) return weapons;
    push_unique_weapon(weapons, clone_current_weapon(ped, hasGetCurWpn, hasHeldWpn));
    if (hasBestWpn) {
        push_unique_weapon(weapons, A::GET_BEST_PED_WEAPON(ped, false, true));
    }
    if (hasHasWeapon) {
        for (const auto& entry : kKnownCloneWeapons) {
            if (A::HAS_PED_GOT_WEAPON(ped, entry.hash, 0, false)) {
                push_unique_weapon(weapons, entry.hash);
            }
        }
        for (const std::uint32_t hash : kExtraKnownWeaponHashes) {
            if (A::HAS_PED_GOT_WEAPON(ped, hash, 0, false)) {
                push_unique_weapon(weapons, hash);
            }
        }
    }
    return weapons;
}

void grant_ammo_to_ped(Ref ped, std::uint32_t weaponHash, bool hasSetAmmoByType, bool hasRecAmmo, bool hasRefill) {
    if (!valid(ped) || !A::DOES_ENTITY_EXIST(ped)) return;
    if (hasSetAmmoByType && hasRecAmmo && is_firearm_weapon(weaponHash)) {
        const std::uint32_t ammoType = A::_GET_AMMO_RECOMMENDED_TYPE_FOR_WEAPON(weaponHash);
        int maximum = 0;
        if (ammoType && dispatched() && A::GET_MAX_AMMO(ped, shvi_p2u(&maximum), weaponHash) &&
            dispatched() && maximum > 0)
            A::SET_PED_AMMO_BY_TYPE(ped, ammoType, maximum, 0);
    }
    if (hasRefill) A::_REFILL_AMMO_IN_CURRENT_PED_WEAPON(ped);
}

void remember_arsenal_weapon(CloneSlot& c, std::uint32_t weapon, std::uint32_t loadout = 0) {
    if (!is_firearm_weapon(weapon)) return;
    const auto entry = std::find_if(c.arsenal.begin(), c.arsenal.end(), [weapon](const auto& item) {
        return item.weaponHash == weapon;
    });
    if (entry == c.arsenal.end()) c.arsenal.push_back({loadout, weapon});
    else if (!entry->loadoutHash && loadout) entry->loadoutHash = loadout;
}

std::vector<std::uint32_t> arsenal_cycle_order(const CloneSlot& c, const std::vector<std::uint32_t>& owned) {
    std::vector<std::uint32_t> order;
    for (const auto& entry : c.arsenal) push_unique_weapon(order, entry.weaponHash);
    for (const auto weapon : owned) push_unique_weapon(order, weapon);
    return order;
}

void arm_clone(CloneSlot& c, bool hasGiveCollection, std::uint32_t loadoutHash = 0x0541F4BDu) {
    if (!valid(c.actor) || !A::DOES_ENTITY_EXIST(c.actor)) return;
    if (hasGiveCollection) {
        // Apply a verified armed loadout from GTA VI scripts (e.g. LO_BIL_FINAL_JASON).
        A::_GIVE_WEAPON_COLLECTION_TO_PED(c.actor, loadoutHash, 0x066532DDu);
        if (dispatched()) c.activeLoadout = loadoutHash;
    }
    for (const auto& entry : kCloneLoadouts) {
        if (entry.loadoutHash == loadoutHash) {
            remember_arsenal_weapon(c, entry.fallbackWeaponHash, loadoutHash);
            break;
        }
    }
    c.armed = true;
}

std::uint32_t loadout_for_weapon_group(std::uint32_t weaponHash, bool hasWpnGroup) {
    for (const auto& entry : kCloneLoadouts) {
        if (entry.fallbackWeaponHash == weaponHash) return entry.loadoutHash;
    }
    if (hasWpnGroup && is_firearm_weapon(weaponHash)) {
        const std::uint32_t grp = A::GET_WEAPONTYPE_GROUP(weaponHash);
        if (grp == joaat("GROUP_PISTOL")) return 0xC9EF4BC7u;  // LO_AIR_FINAL_JASON_PISTOL_SUPPRESSED
        if (grp == joaat("GROUP_SMG"))    return 0xC0F8999Au;  // LO_AG_TSS_DOMINI_SMG
        if (grp == joaat("GROUP_SHOTGUN"))return 0x301C9F50u;  // LO_AG_TSS_COMBAT_SHOTGUN
        if (grp == joaat("GROUP_RIFLE"))  return 0x93FDDD81u;  // LO_BAN_FINAL_SWAT_RIFLE
        if (grp == joaat("GROUP_MG"))     return 0x2D58B65Eu;  // LO_AIR_FINAL_KORDELL_HEAVY
        if (grp == joaat("GROUP_MELEE"))  return 0x859497C4u;  // LO_AG_TSS_MACHETE
    }
    return 0x0541F4BDu; // LO_BIL_FINAL_JASON
}

void set_clone_weapon(CloneSlot& c, std::uint32_t selectedHash, std::uint64_t now,
                      bool hasGiveCollection, bool hasSetWeapon, bool hasBestWpn,
                      bool hasSetAmmoByType, bool hasRecAmmo, bool hasRefill,
                      bool hasHasWeapon, bool hasGetCurWpn, bool hasHeldWpn, bool hasWpnGroup) {
    if (!valid(c.actor)) return;
    const std::uint32_t unarmed = joaat("WEAPON_UNARMED");
    if (!is_firearm_weapon(selectedHash) || selectedHash == 0xAFEF2A99u) {
        c.weaponIdx = -1;
        c.lastEquippedWeapon = 0;
        c.pendingEquipWeapon = 0;
        c.pendingEquipUntilMs = 0;
        if (hasSetWeapon) A::SET_CURRENT_PED_WEAPON(c.actor, unarmed, true, 0, false, false, 4);
        char msg[96];
        std::snprintf(msg, sizeof(msg), "%s: Unarmed", coop_menu::slot_tag(c.slotId));
        set_status(msg);
        return;
    }

    for (const auto weapon : collect_ped_weapons(c.actor, hasHasWeapon, hasGetCurWpn, hasBestWpn, hasHeldWpn)) {
        remember_arsenal_weapon(c, weapon, c.activeLoadout);
    }
    std::uint32_t fallbackWpn = selectedHash;
    const char* label = weapon_display_name(selectedHash);
    for (const auto& lo : kCloneLoadouts) {
        if (lo.loadoutHash == selectedHash) {
            arm_clone(c, hasGiveCollection, lo.loadoutHash);
            fallbackWpn = lo.fallbackWeaponHash;
            label = lo.name;
            break;
        }
    }
    remember_arsenal_weapon(c, fallbackWpn, c.activeLoadout ? c.activeLoadout : loadout_for_weapon_group(fallbackWpn, hasWpnGroup));
    c.weaponIdx = 0;
    c.lastEquippedWeapon = fallbackWpn;
    c.pendingEquipWeapon = fallbackWpn;
    c.pendingEquipUntilMs = now + 6000; // Wait up to 6s for async loadout streaming and auto-equip best weapon
    if (hasSetWeapon) A::SET_CURRENT_PED_WEAPON(c.actor, fallbackWpn, true, 0, false, false, 4);
    grant_ammo_to_ped(c.actor, fallbackWpn, hasSetAmmoByType, hasRecAmmo, hasRefill);
    char msg[96];
    std::snprintf(msg, sizeof(msg), "%s: %s", coop_menu::slot_tag(c.slotId), label);
    set_status(msg);
}

std::vector<coop_menu::WeaponChoice> build_clone_weapon_choices(const CloneSlot&, Ref,
                                                                bool, bool, bool, bool) {
    std::vector<coop_menu::WeaponChoice> choices;
    choices.push_back({joaat("WEAPON_UNARMED"), "Unarmed"});
    for (const auto& lo : kCloneLoadouts) {
        choices.push_back({lo.loadoutHash, lo.name});
    }
    return choices;
}

int copy_weapons_from_protagonist(Ref player, CloneSlot& c, std::uint64_t now,
                                  bool hasGiveCollection, bool hasHasWeapon, bool hasSetWeapon,
                                  bool hasGetCurWpn, bool hasBestWpn, bool hasHeldWpn, bool hasWpnGroup,
                                  bool hasSetAmmoByType, bool hasRecAmmo, bool hasRefill) {
    if (!valid(player) || !valid(c.actor) || !A::DOES_ENTITY_EXIST(c.actor)) return 0;
    const auto protWeapons = collect_ped_weapons(player, hasHasWeapon, hasGetCurWpn, hasBestWpn, hasHeldWpn);
    const std::uint32_t primaryWpn = !protWeapons.empty() ? protWeapons.front() : 0x5875B5DCu;
    const std::uint32_t matchingLoadout = loadout_for_weapon_group(primaryWpn, hasWpnGroup);
    for (const auto weapon : collect_ped_weapons(c.actor, hasHasWeapon, hasGetCurWpn, hasBestWpn, hasHeldWpn)) {
        remember_arsenal_weapon(c, weapon, c.activeLoadout);
    }
    arm_clone(c, hasGiveCollection, matchingLoadout);

    for (const std::uint32_t hash : protWeapons) {
        remember_arsenal_weapon(c, hash, loadout_for_weapon_group(hash, hasWpnGroup));
    }
    remember_arsenal_weapon(c, primaryWpn, matchingLoadout);
    c.lastEquippedWeapon = primaryWpn;
    c.pendingEquipWeapon = primaryWpn;
    c.pendingEquipUntilMs = now + 6000;
    if (c.weaponIdx < 0) c.weaponIdx = 0;
    if (hasSetWeapon) A::SET_CURRENT_PED_WEAPON(c.actor, primaryWpn, true, 0, false, false, 4);
    grant_ammo_to_ped(c.actor, primaryWpn, hasSetAmmoByType, hasRecAmmo, hasRefill);
    return static_cast<int>(protWeapons.size());
}

void cycle_clone_weapon(CloneSlot& c, bool hasGiveCollection,
                        bool hasHasWeapon, bool hasSetWeapon, bool hasGetCurWpn,
                        bool hasBestWpn, bool hasHeldWpn, bool driverFirearms = false, bool hasWpnGroup = false,
                        std::uint64_t now = 0) {
    if (!valid(c.actor)) return;
    if (!c.armed) arm_clone(c, hasGiveCollection);

    const std::uint32_t unarmed = joaat("WEAPON_UNARMED");
    const auto owned = collect_ped_weapons(c.actor, hasHasWeapon, hasGetCurWpn, hasBestWpn, hasHeldWpn);
    for (const auto weapon : owned) remember_arsenal_weapon(c, weapon, c.activeLoadout);
    auto choices = arsenal_cycle_order(c, owned);

    if (driverFirearms && hasWpnGroup) {
        std::vector<std::uint32_t> firearms, sidearms;
        for (const auto weapon : choices) {
            const auto group = A::GET_WEAPONTYPE_GROUP(weapon);
            if (group == joaat("GROUP_MELEE") || group == joaat("GROUP_THROWN")) continue;
            firearms.push_back(weapon);
            if (group == joaat("GROUP_PISTOL") || group == joaat("GROUP_SMG")) sidearms.push_back(weapon);
        }
        choices = sidearms.empty() ? std::move(firearms) : std::move(sidearms);
    }
    if (choices.empty()) {
        set_status("Loading clone weapons");
        return;
    }

    const auto current = c.weaponIdx >= 0 && is_firearm_weapon(c.lastEquippedWeapon) ?
        c.lastEquippedWeapon : clone_current_weapon(c.actor, hasGetCurWpn, hasHeldWpn);
    const auto it = std::find(choices.begin(), choices.end(), current);
    int next = it == choices.end() ? 0 : static_cast<int>(it - choices.begin()) + 1;
    if (next >= static_cast<int>(choices.size())) next = driverFirearms ? 0 : -1;
    c.weaponIdx = next;

    const std::uint32_t targetHash = next < 0 ? unarmed : choices[static_cast<std::size_t>(next)];
    const char* targetName = next < 0 ? "Unarmed" : weapon_display_name(targetHash);
    c.lastEquippedWeapon = next < 0 ? 0 : targetHash;
    c.pendingEquipWeapon = c.lastEquippedWeapon;
    c.pendingEquipUntilMs = 0;
    if (next >= 0 && std::find(owned.begin(), owned.end(), targetHash) == owned.end()) {
        const auto saved = std::find_if(c.arsenal.begin(), c.arsenal.end(), [targetHash](const auto& entry) {
            return entry.weaponHash == targetHash;
        });
        const auto loadout = saved != c.arsenal.end() && saved->loadoutHash ?
            saved->loadoutHash : loadout_for_weapon_group(targetHash, hasWpnGroup);
        if (c.activeLoadout != loadout) arm_clone(c, hasGiveCollection, loadout);
        c.pendingEquipUntilMs = now + 6000;
    }
    if (hasSetWeapon) A::SET_CURRENT_PED_WEAPON(c.actor, targetHash, true, 0, false, false, 4);

    char msg[96];
    std::snprintf(msg, sizeof(msg), "%s: %s", coop_menu::slot_tag(c.slotId), targetName);
    set_status(msg);
}

bool is_live_clone_target(Ref ped, const std::vector<CloneSlot>& clones) {
    return valid(ped) && std::any_of(clones.begin(), clones.end(), [ped](const CloneSlot& clone) {
        return same(ped, clone.actor) && !detaching(ped);
    });
}

bool team_aim(Ref target, Ref player, const std::vector<CloneSlot>& clones, bool enabled) {
    return enabled && valid(target) && (same(target, player) || is_live_clone_target(target, clones));
}

bool supports_player_aim(std::uint32_t weapon, bool hasGunCheck, bool hasBinocularCheck) {
    return is_firearm_weapon(weapon) && (!hasBinocularCheck || !A::_IS_WEAPON_BINOCULARS(weapon)) &&
           (!hasGunCheck || A::IS_WEAPON_A_GUN(weapon));
}

struct PlayerAimPose {
    std::optional<std::int32_t> active;
    std::uint32_t weapon = 0;
    std::uint64_t nextCheck = 0;

    void update(bool aiming, std::uint32_t current = 0, std::uint64_t now = 0, bool canCheck = false) {
        if (active && (!aiming || current != weapon)) {
            A::SET_PLAYER_SIMULATE_AIMING(*active, false);
            active.reset();
        }
        if (!aiming) return;
        if (!active) {
            active = A::GET_PLAYER_INDEX();
            weapon = current;
        } else {
            if (!canCheck || now < nextCheck) return;
            nextCheck = now + 400;
            if (A::IS_PLAYER_FREE_AIMING(*active)) return;
        }
        // Equipment changes and the initial draw can consume the first aim request.
        A::SET_PLAYER_SIMULATE_AIMING(*active, true);
        nextCheck = now + 400;
    }
};

bool seated_firearm_fallback(std::uint32_t current) {
    return !current || current == joaat("WEAPON_UNARMED") || current == 0xAFEF2A99u;
}

std::uint32_t resolve_passenger_firearm(Ref player, std::uint32_t current, std::uint32_t remembered,
                                       bool hasVehicleWeapon, bool hasBestWeapon, bool hasGunCheck = false) {
    const auto firearm = [hasGunCheck](std::uint32_t weapon) {
        return supports_player_aim(weapon, hasGunCheck, false);
    };
    if (!seated_firearm_fallback(current)) return firearm(current) ? current : 0;
    std::uint32_t vehicleWeapon = 0;
    if (hasVehicleWeapon && A::GET_CURRENT_PED_VEHICLE_WEAPON(player, shvi_p2u(&vehicleWeapon)) &&
        dispatched() && firearm(vehicleWeapon)) return vehicleWeapon;
    if (hasBestWeapon) {
        const auto best = A::GET_BEST_PED_WEAPON(player, false, true);
        if (dispatched() && firearm(best)) return best;
    }
    return firearm(remembered) ? remembered : 0;
}

// Corroborated by the control action table in build 1794606036.
constexpr std::uint32_t kCinematicCamControl = 0x620A6C5Eu;
constexpr std::uint32_t kInspectZoomControl = 0x53296B75u;
constexpr std::uint32_t kPassengerCombatControls[]{
    0xF84FA74Fu, 0x406ADFAEu, 0x07CE1E61u, // AIM, ACCURATE_AIM, ATTACK
    0xF8982F00u, 0x26A18F47u, 0xB3F388BCu, // INTERACT_LOCKON and variants
    0xD7CAFCEFu, 0xF4330038u, 0xEE2804D0u, 0x27AD4433u, // VEH_AIM/ATTACK, VEH_PASSENGER_AIM/ATTACK
    0x5572F386u, 0x1D71D7AAu, // VEH_CAR_ATTACK, VEH_FLY_ATTACK (leave VEH_GUN_LR/UD enabled for driver look)
    0x7ABC6A66u, 0xA5BDCD3Cu, 0x430593AAu, 0x6BE9C207u, 0x8A7B8833u, // SNIPER_ZOOM variants
};
constexpr std::uint32_t kOpenWeaponWheel = 0xAC4BD4F1u; // INPUT_OPEN_WHEEL_MENU

bool target_in_vehicle(Ref target, Ref targetVehicle, bool hasInVehicle) {
    return valid(targetVehicle) || (hasInVehicle && A::IS_PED_IN_ANY_VEHICLE(target, false, false, true));
}

bool is_combat_candidate(Ref target, Ref self, Ref player, const std::vector<CloneSlot>& clones,
                         bool friendlyFireEnabled, bool humansOnly) {
    if (!valid(target) || same(target, self) || detaching(target)) return false;
    if (same(target, player) && !friendlyFireEnabled) return false;
    for (const auto& clone : clones) {
        if (same(target, clone.actor) && !friendlyFireEnabled) return false;
    }
    return A::DOES_ENTITY_EXIST(target) && (!humansOnly || A::IS_PED_HUMAN(target));
}

void resolve_aim_direction(Ref self, float stickRight, float stickUp,
                           float camFx, float camFy, float camRx, float camRy,
                           bool hasForward, float& outDx, float& outDy) {
    if (std::hypot(stickRight, stickUp) > 0.25f) {
        float dx = camFx * stickUp + camRx * stickRight;
        float dy = camFy * stickUp + camRy * stickRight;
        const float len = std::hypot(dx, dy);
        if (len > 0.001f) {
            outDx = dx / len;
            outDy = dy / len;
            return;
        }
    }
    if (hasForward && valid(self)) {
        const Vec3 fwd = A::GET_ENTITY_FORWARD_VECTOR(self);
        if (finite(fwd)) {
            const float len = std::hypot(fwd.x, fwd.y);
            if (len > 0.001f) {
                outDx = fwd.x / len;
                outDy = fwd.y / len;
                return;
            }
        }
    }
    outDx = camFx;
    outDy = camFy;
}

bool is_valid_combat_target(Ref target, Ref self, Vec3 selfPos, float maxRange,
                            Ref player, const std::vector<CloneSlot>& clones, bool hasIsDead,
                            bool friendlyFireEnabled, bool humansOnly = true, Ref selfVehicle = {}) {
    if (!is_combat_candidate(target, self, player, clones, friendlyFireEnabled, humansOnly)) return false;
    if (hasIsDead && A::IS_ENTITY_DEAD(target)) return false;
    const Vec3 tp = A::GET_ENTITY_COORDS(target, true);
    if (!finite(tp)) return false;
    const float d = std::hypot(tp.x - selfPos.x, tp.y - selfPos.y);
    return d >= 0.4f && d <= maxRange &&
        (!valid(selfVehicle) || !same(A::GET_VEHICLE_PED_IS_USING(target, false), selfVehicle));
}

std::vector<Ref> combat_candidates(Ref player, const std::vector<CloneSlot>& clones, bool friendlyFireEnabled) {
    std::vector<Ref> peds(128);
    const int count = shvi::world_get_all(SHVI_ENTITY_PED, peds.data(), static_cast<int>(peds.size()));
    peds.resize(std::clamp(count, 0, static_cast<int>(peds.size())));
    if (friendlyFireEnabled) {
        const auto include = [&](Ref actor) {
            if (std::none_of(peds.begin(), peds.end(), [actor](Ref ped) { return same(ped, actor); })) {
                peds.push_back(actor);
            }
        };
        include(player);
        for (const auto& clone : clones) include(clone.actor);
    }
    return peds;
}

Ref find_combat_target(Ref self, Vec3 selfPos, float aimDx, float aimDy, float maxRange,
                       Ref player, const std::vector<CloneSlot>& clones, bool hasIsDead,
                       bool friendlyFireEnabled, Ref excludeTarget = {}, bool humansOnly = true, Ref selfVehicle = {},
                       bool hasInVehicle = false) {
    Ref best{};
    float bestScore = 1e9f;
    for (const Ref p : combat_candidates(player, clones, friendlyFireEnabled)) {
        if (same(p, excludeTarget) || !is_combat_candidate(p, self, player, clones, friendlyFireEnabled, humansOnly)) continue;
        if (hasIsDead && A::IS_ENTITY_DEAD(p)) continue;
        Vec3 tp = A::GET_ENTITY_COORDS(p, true);
        if (!finite(tp)) continue;
        float ox = tp.x - selfPos.x;
        float oy = tp.y - selfPos.y;
        float d = std::hypot(ox, oy);
        if (d < 0.4f || d > maxRange) continue;
        float dot = clampf((ox * aimDx + oy * aimDy) / d, -1.0f, 1.0f);
        float angDeg = std::acos(dot) * (180.0f / kPi);
        // 50-degree forward cone at range, 360-degree close-range threat lock within 6m
        if (angDeg > 50.0f && d > 6.0f) continue;
        const Ref targetVehicle = valid(selfVehicle) ? A::GET_VEHICLE_PED_IS_USING(p, false) : Ref{};
        if (valid(targetVehicle) && same(targetVehicle, selfVehicle)) continue;
        const bool occupant = valid(selfVehicle) && target_in_vehicle(p, targetVehicle, hasInVehicle);
        const float score = angDeg * 1.25f + (d + (occupant ? 12.0f : 0.0f)) * 1.15f;
        if (score < bestScore) {
            bestScore = score;
            best = p;
        }
    }
    return best;
}

Ref switch_aim_target_directional(Ref currentLock, int dir, Ref self, Vec3 selfPos,
                                  float camRx, float camRy, float maxRange,
                                  Ref player, const std::vector<CloneSlot>& clones, bool hasIsDead,
                                  bool friendlyFireEnabled, bool humansOnly = true, Ref selfVehicle = {},
                                  bool hasScreenCoord = false, bool hasInVehicle = false) {
    struct Candidate { float x; Ref ped; bool occupant; };
    std::vector<Candidate> candidates;
    for (const Ref p : combat_candidates(player, clones, friendlyFireEnabled)) {
        if (!is_combat_candidate(p, self, player, clones, friendlyFireEnabled, humansOnly)) continue;
        if (hasIsDead && A::IS_ENTITY_DEAD(p)) continue;
        const Vec3 tp = A::GET_ENTITY_COORDS(p, true);
        if (!finite(tp)) continue;
        const float ox = tp.x - selfPos.x;
        const float oy = tp.y - selfPos.y;
        const float d = std::hypot(ox, oy);
        if (d < 0.4f || d > maxRange) continue;
        const Ref targetVehicle = valid(selfVehicle) ? A::GET_VEHICLE_PED_IS_USING(p, false) : Ref{};
        if (valid(targetVehicle) && same(targetVehicle, selfVehicle)) continue;
        const bool occupant = valid(selfVehicle) && target_in_vehicle(p, targetVehicle, hasInVehicle);
        float screenX = ox * camRx + oy * camRy;
        if (hasScreenCoord) {
            float screenY = 0.0f;
            const Vec3 point{tp.x, tp.y, tp.z + 0.25f};
            if (!A::GET_SCREEN_COORD_FROM_WORLD_COORD(point, shvi_p2u(&screenX), shvi_p2u(&screenY)) ||
                !dispatched() || !(screenX >= 0.02f && screenX <= 0.98f && screenY >= 0.02f && screenY <= 0.98f)) continue;
        }
        candidates.push_back({screenX, p, occupant});
    }
    if (candidates.empty()) return {};
    // Keep vehicle occupants reachable when there is no alternative pedestrian.
    const auto pedestrians = std::count_if(candidates.begin(), candidates.end(), [](const Candidate& p) { return !p.occupant; });
    if (pedestrians >= 2) {
        candidates.erase(std::remove_if(candidates.begin(), candidates.end(), [](const Candidate& p) {
            return p.occupant;
        }), candidates.end());
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        if (a.x != b.x) return a.x < b.x;
        return a.ped.lo != b.ped.lo ? a.ped.lo < b.ped.lo : a.ped.hi < b.ped.hi;
    });
    const auto current = std::find_if(candidates.begin(), candidates.end(), [&](const Candidate& p) {
        return same(currentLock, p.ped);
    });
    if (current == candidates.end()) {
        const auto onFoot = [](const Candidate& p) { return !p.occupant; };
        if (dir >= 0) {
            const auto first = std::find_if(candidates.begin(), candidates.end(), onFoot);
            return first != candidates.end() ? first->ped : candidates.front().ped;
        }
        const auto last = std::find_if(candidates.rbegin(), candidates.rend(), onFoot);
        return last != candidates.rend() ? last->ped : candidates.back().ped;
    }
    const auto count = static_cast<int>(candidates.size());
    const auto index = static_cast<int>(current - candidates.begin());
    return candidates[(index + (dir >= 0 ? 1 : -1) + count) % count].ped;
}

Ref update_aim_lock(Ref& currentLock, bool& stickHeld, Ref self, Vec3 selfPos,
                    float stickRight, float stickUp, float camFx, float camFy, float camRx, float camRy,
                    float maxRange, Ref player, const std::vector<CloneSlot>& clones,
                    bool hasForward, bool hasIsDead, bool friendlyFireEnabled, bool humansOnly,
                    float& outAimDx, float& outAimDy, int manualSwitchDir = 0, Ref selfVehicle = {},
                    bool hasScreenCoord = false, bool hasInVehicle = false) {
    resolve_aim_direction(self, stickRight, stickUp, camFx, camFy, camRx, camRy, hasForward, outAimDx, outAimDy);
    const bool lockValid = is_valid_combat_target(
        currentLock, self, selfPos, maxRange + 4.0f, player, clones, hasIsDead, friendlyFireEnabled, humansOnly, selfVehicle);
    const float magnitude = std::hypot(stickRight, stickUp);
    if (magnitude < 0.4f) stickHeld = false;
    const bool flick = magnitude > 0.72f && !stickHeld;
    if (flick) stickHeld = true;
    const int switchDir = manualSwitchDir ? manualSwitchDir :
        flick && std::fabs(stickRight) >= 0.55f ? (stickRight >= 0.0f ? 1 : -1) : 0;
    if (valid(selfVehicle) && switchDir) {
        const Ref switched = switch_aim_target_directional(lockValid ? currentLock : Ref{}, switchDir,
            self, selfPos, camRx, camRy, maxRange, player, clones, hasIsDead, friendlyFireEnabled,
            humansOnly, selfVehicle, hasScreenCoord, hasInVehicle);
        if (valid(switched) || lockValid) {
            if (valid(switched)) currentLock = switched;
            return currentLock;
        }
    }
    if (!lockValid) {
        currentLock = find_combat_target(
            self, selfPos, outAimDx, outAimDy, maxRange, player, clones, hasIsDead, friendlyFireEnabled, {}, humansOnly, selfVehicle, hasInVehicle);
        return currentLock;
    }
    if (manualSwitchDir != 0) {
        const Ref switched = switch_aim_target_directional(
            currentLock, manualSwitchDir, self, selfPos, camRx, camRy, maxRange, player, clones,
            hasIsDead, friendlyFireEnabled, humansOnly, selfVehicle);
        if (valid(switched)) {
            currentLock = switched;
        }
        return currentLock;
    }
    // Allow flicking the right stick left/right to switch to another target
    if (flick) {
        const Ref switched = std::fabs(stickRight) >= 0.55f
            ? switch_aim_target_directional(currentLock, stickRight >= 0.0f ? 1 : -1,
                                            self, selfPos, camRx, camRy, maxRange, player, clones,
                                            hasIsDead, friendlyFireEnabled, humansOnly, selfVehicle)
            : find_combat_target(self, selfPos, outAimDx, outAimDy, maxRange, player, clones,
                                 hasIsDead, friendlyFireEnabled, currentLock, humansOnly, selfVehicle, hasInVehicle);
        if (valid(switched)) {
            currentLock = switched;
        }
    }
    return currentLock;
}

// Share one pose sample across shooters, tasks and reticles. Never retain a
// skeleton index across ticks: borrowing an appearance can change the rig.
struct PedAimFrame {
    bool bones;
    bool hasHumanPed = false;
    bool hasInVehicle = false;
    struct Sample { Ref actor; Vec3 point; };
    std::array<Sample, kMaxClones + 1> samples{};
    std::size_t count = 0;

    Vec3 resolve(Ref target) {
        for (std::size_t i = 0; i < count; ++i)
            if (same(samples[i].actor, target)) return samples[i].point;
        const Vec3 base = A::GET_ENTITY_COORDS(target, true);
        if (!finite(base)) return base;
        const bool human = !hasHumanPed || A::IS_PED_HUMAN(target);
        Vec3 point{base.x, base.y, base.z + (human ? 0.25f : 0.0f)};
        if (bones && human) {
            static const std::int32_t torsoBones[]{
                static_cast<std::int32_t>(joaat("skel_spine2")),
                static_cast<std::int32_t>(joaat("skel_spine3")),
                static_cast<std::int32_t>(joaat("skel_pelvis")),
            };
            const auto bone_point = [&](std::int32_t name) -> std::optional<Vec3> {
                const auto index = A::GET_ENTITY_BONE_INDEX_BY_NAME(target, name);
                if (!dispatched() || index < 0) return {};
                const Vec3 p = A::GET_WORLD_POSITION_OF_ENTITY_BONE(target, index);
                if (!dispatched() || !finite(p) || dist_sq(p, base) >= 4.0f ||
                    (p.x == 0 && p.y == 0 && p.z == 0)) return {};
                return p;
            };
            const bool seated = hasInVehicle && A::IS_PED_IN_ANY_VEHICLE(target, false, false, true);
            static const auto head = static_cast<std::int32_t>(joaat("skel_head"));
            const auto headPoint = seated ? bone_point(head) : std::nullopt;
            if (headPoint) {
                point = *headPoint;
            } else {
                for (const auto name : torsoBones) {
                    const auto torso = bone_point(name);
                    if (!torso) continue;
                    point = *torso;
                    if (seated) point.z += 0.26f;
                    break;
                }
            }
        }
        if (count < samples.size()) samples[count++] = {target, point};
        return point;
    }
};

bool aim_task_moved(Vec3 point, Vec3 previous, bool teammate) {
    const float dz = std::fabs(point.z - previous.z);
    // Refresh a posture change without restarting the task for every walking bob.
    return (teammate && dz > 0.15f) ||
        std::fabs(point.x - previous.x) + std::fabs(point.y - previous.y) + dz > 1.0f;
}

bool AimWalkTask::forget(Ref ped) {
    return same(std::exchange(actor, {}), ped) && valid(ped);
}

void AimWalkTask::release(Ref ped, bool canClear) {
    if (forget(ped) && canClear) A::CLEAR_PED_TASKS(ped, false, false);
}

void AimWalkTask::update(Ref ped, Vec3 origin, Vec3 aim, Vec3 move, Ref lock, std::uint32_t currentWeapon,
                         bool instantAim, std::uint64_t now, std::uint64_t walkRefreshMs) {
    if (!finite(origin) || !finite(aim)) return;
    if (valid(actor) && !same(actor, ped)) *this = {};
    if (now < retryAt) return;

    const float length = std::hypot(move.x, move.y);
    const bool moving = length * length > 0.08f;
    const Vec3 aimOffset{aim.x - origin.x, aim.y - origin.y, aim.z - origin.z};
    const float aimLength = std::max(0.1f, std::hypot(aimOffset.x, aimOffset.y));
    const Vec3 go = moving ? Vec3{origin.x + move.x / length * 3.0f, origin.y + move.y / length * 3.0f, origin.z}
                           : Vec3{origin.x + aimOffset.x / aimLength * 20.0f, origin.y + aimOffset.y / aimLength * 20.0f, origin.z};
    const Vec3 aimSample = valid(lock) || moving ? aim : aimOffset;
    const bool goalMoved = moving && std::fabs(go.x - goal.x) + std::fabs(go.y - goal.y) > 1.0f;
    if (valid(actor) && same(target, lock) && walking == moving && weapon == currentWeapon && instant == instantAim &&
        !goalMoved && !aim_task_moved(aimSample, point, instantAim && valid(lock)) &&
        (!moving || now - issuedAt < walkRefreshMs)) return;

    // Aim, reticles and firing still use the current target each tick. Only the
    // engine task is coalesced when input or a moving target changes every frame.
    retryAt = now + 125;
    A::TASK_GO_TO_COORD_WHILE_AIMING_AT_COORD(ped, go, aim, moving ? 1.0f : 0.0f, 0.5f, 0,
                                            instantAim ? 1 : 0, 0, Ref{});
    if (!dispatched()) return;
    actor = ped;
    target = lock;
    goal = go;
    point = aimSample;
    walking = moving;
    instant = instantAim;
    weapon = currentWeapon;
    issuedAt = now;
}

void PassengerAimTask::update_seat(Ref car, int passengerSeat) {
    if (same(vehicle, car) && seat == passengerSeat) return;
    *this = {};
    vehicle = car;
    seat = passengerSeat;
}

void PassengerAimTask::update(Ref actor, Ref lock, Vec3 aim, std::uint32_t currentWeapon,
                              bool hasPedAim, bool hasCoordAim, std::uint64_t now) {
    if (seat < 0 || !valid(vehicle) || !finite(aim)) return;
    const Ref tracked = hasPedAim ? lock : Ref{};
    if (!valid(tracked) && !hasCoordAim) return;
    releaseAt = now + 160;
    if (now < nextUpdate) return;
    // The ped task tracks its target on its own. A coordinate task only needs
    // replacing when its world-space point has actually moved.
    if (issued && weapon == currentWeapon && same(target, tracked) &&
        (valid(tracked) || dist_sq(aim, point) <= 4.0f)) return;
    nextUpdate = now + 200;
    if (valid(tracked)) A::TASK_VEHICLE_AIM_AT_PED(actor, tracked);
    else A::TASK_VEHICLE_AIM_AT_COORD(actor, aim);
    if (!dispatched()) return;
    target = tracked;
    point = aim;
    weapon = currentWeapon;
    issued = true;
}

void PassengerAimTask::release(Ref actor, bool canClear, std::uint64_t now) {
    if (!issued || now < releaseAt) return;
    issued = false;
    if (canClear) A::CLEAR_PED_TASKS(actor, false, false);
}

struct PlayerShotOrigin {
    bool weaponEntity;
    bool bones;
    enum class Source { Unknown, Muzzle, Weapon, Hand, Fallback };
    Source last = Source::Unknown;

    Vec3 resolve(Ref actor) {
        const Vec3 base = A::GET_ENTITY_COORDS(actor, true);
        const auto use = [&](Source source, Vec3 point) {
            if (last != source) {
                last = source;
                shvi::api()->log(source == Source::Muzzle ? "story_probe: P1 origin: muzzle" :
                                 source == Source::Weapon ? "story_probe: P1 origin: weapon entity" :
                                 source == Source::Hand ? "story_probe: P1 origin: right hand" :
                                                         "story_probe: P1 origin: attachment unavailable");
            }
            return point;
        };
        const auto nearby = [&](Vec3 pos) {
            return finite(pos) && dist_sq(pos, base) < 6.25f && dist_sq(pos, base) > 0.001f;
        };
        const auto bone = [&](Ref entity, const char* name) -> std::optional<Vec3> {
            if (!bones) return {};
            const auto index = A::GET_ENTITY_BONE_INDEX_BY_NAME(entity, static_cast<std::int32_t>(joaat(name)));
            if (index < 0) return {};
            const auto point = A::GET_WORLD_POSITION_OF_ENTITY_BONE(entity, index);
            if (!nearby(point)) return {};
            return point;
        };
        if (weaponEntity) {
            const auto weapon = A::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(actor, 0);
            if (valid(weapon) && !same(actor, weapon) && A::DOES_ENTITY_EXIST(weapon)) {
                if (auto muzzle = bone(weapon, "gun_muzzle")) return use(Source::Muzzle, *muzzle);
                const auto point = A::GET_ENTITY_COORDS(weapon, true);
                if (nearby(point)) return use(Source::Weapon, point);
            }
        }
        if (auto hand = bone(actor, "skel_r_hand")) return use(Source::Hand, *hand);
        return use(Source::Fallback, {base.x, base.y, base.z + 0.55f});
    }
};

float vehicle_ray_start(Ref vehicle, Vec3 from, Vec3 aimPos, float length) {
    const float fallback = std::min(1.05f, length * 0.35f);
    const auto model = A::GET_ENTITY_MODEL(vehicle);
    if (!model || !dispatched()) return fallback;
    Vec3 lower{}, upper{};
    A::GET_MODEL_DIMENSIONS(model, shvi_p2u(&lower), shvi_p2u(&upper));
    if (!dispatched() || !finite(lower) || !finite(upper) ||
        lower.x >= upper.x || lower.y >= upper.y || lower.z >= upper.z) return fallback;
    const Vec3 start = A::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS(vehicle, from);
    if (!dispatched() || !finite(start)) return fallback;
    const Vec3 end = A::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS(vehicle, aimPos);
    if (!dispatched() || !finite(end)) return fallback;
    if (start.x < lower.x || start.x > upper.x || start.y < lower.y || start.y > upper.y ||
        start.z < lower.z || start.z > upper.z) return 0.0f;

    const auto edge = [](float at, float toward, float min, float max) {
        const float direction = toward - at;
        if (std::abs(direction) < 0.001f) return 1.0f;
        return ((direction > 0.0f ? max : min) - at) / direction;
    };
    const float exit = std::min({edge(start.x, end.x, lower.x, upper.x),
                                 edge(start.y, end.y, lower.y, upper.y),
                                 edge(start.z, end.z, lower.z, upper.z)});
    // Keep a close target in the segment even when their pose overlaps the bounds.
    return std::min(exit * length + 0.10f, length * 0.85f);
}

void emit_bullet_ray(Ref shooter, std::uint32_t weaponHash, Vec3 from, Vec3 aimPos,
                     bool hasShootIgnore, bool hasShootBullet, bool attached = false, bool omitOwner = false, Ref vehicle = {}) {
    // Extend ray 1.5m through the target center so it reliably connects with small or moving peds
    float dx = aimPos.x - from.x, dy = aimPos.y - from.y, dz = aimPos.z - from.z;
    float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    Vec3 to = aimPos;
    if (len > 0.05f) {
        const float ux = dx / len, uy = dy / len, uz = dz / len;
        // Clamp start offset proportionally to distance so close-range animals (e.g. dogs <1m) are never skipped
        const float startOff = valid(vehicle) ? vehicle_ray_start(vehicle, from, aimPos, len) :
            attached ? 0.0f : std::min(0.55f, len * 0.25f);
        from = Vec3{from.x + ux * startOff, from.y + uy * startOff, from.z + uz * startOff};
        const float beyond = valid(vehicle) ? 0.0f : 1.5f;
        to = Vec3{aimPos.x + ux * beyond, aimPos.y + uy * beyond, aimPos.z + uz * beyond};
    }
    const Ref owner = omitOwner ? Ref{} : shooter;
    if (hasShootIgnore) {
        A::SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY(
            from, to, 35, true, weaponHash, owner, true, 250.0f, false, valid(vehicle) ? vehicle : shooter, valid(vehicle) ? shooter : Ref{});
    } else if (hasShootBullet) {
        A::SHOOT_SINGLE_BULLET_BETWEEN_COORDS(
            from, to, 35, true, weaponHash, owner, false, 250.0f, false);
    }
}

void fire_assisted_bullet(PlayerShotOrigin& origin, Ref shooter, std::uint32_t weaponHash, Vec3 aimPos,
                          std::uint64_t& lastShotMs, std::uint64_t now,
                          bool hasWpnGroup, bool hasShootIgnore, bool hasShootBullet, bool omitOwner = false,
                          Ref vehicle = {}) {
    if ((!hasShootIgnore && !hasShootBullet) || !valid(shooter) || !is_firearm_weapon(weaponHash)) return;
    std::uint64_t intervalMs = 220;
    int pellets = 1;
    float spread = 0.0f;
    if (hasWpnGroup) {
        const std::uint32_t grp = A::GET_WEAPONTYPE_GROUP(weaponHash);
        if (grp == joaat("GROUP_SMG")) { intervalMs = 95; }
        else if (grp == joaat("GROUP_MG")) { intervalMs = 105; }
        else if (grp == joaat("GROUP_RIFLE")) { intervalMs = 135; }
        else if (grp == joaat("GROUP_SHOTGUN")) { intervalMs = 800; pellets = 5; spread = 0.04f; }
        else if (grp == joaat("GROUP_SNIPER")) { intervalMs = 1100; }
        else if (grp == joaat("GROUP_PISTOL")) { intervalMs = 260; }
    }
    if (now - lastShotMs < intervalMs) return;
    lastShotMs = now;

    const Vec3 from = origin.resolve(shooter);
    if (!finite(from)) return;
    for (int i = 0; i < pellets; ++i) {
        Vec3 to = aimPos;
        if (spread > 0.0f) {
            float dist = std::hypot(aimPos.x - from.x, aimPos.y - from.y);
            float r = spread * dist;
            to.x += r * (static_cast<float>(std::rand() % 200) / 100.0f - 1.0f);
            to.y += r * (static_cast<float>(std::rand() % 200) / 100.0f - 1.0f);
            to.z += r * 0.5f * (static_cast<float>(std::rand() % 200) / 100.0f - 1.0f);
        }
        emit_bullet_ray(shooter, weaponHash, from, to, hasShootIgnore, hasShootBullet,
                        origin.last != PlayerShotOrigin::Source::Fallback, omitOwner, vehicle);
    }
}

bool try_clone_ground_pickup(CloneSlot& c, Vec3 cpos, Ref player, Vec3 ppos,
                             std::vector<CloneSlot>& clones, bool shareWithTeam, std::uint64_t now,
                             bool hasPickupObjExist, bool hasIsAttached, bool hasDeleteObj,
                             bool hasSetMission, bool hasSetVisible, bool hasSetHealth,
                             bool hasGiveWpnCol, bool hasSetAmmoByType, bool hasRecAmmo, bool hasRefill,
                             bool& outScheduleWeaponSync) {
    if (!hasPickupObjExist || !valid(c.actor) || !finite(cpos)) return false;
    if (now - c.lastPickupCheckMs < 250) return false;
    c.lastPickupCheckMs = now;

    std::array<Ref, 128> objects{};
    const int n = shvi::world_get_all(SHVI_ENTITY_OBJECT, objects.data(), static_cast<int>(objects.size()));
    Ref bestObj{};
    float bestDist = 1.85f;
    for (int i = 0; i < n && i < static_cast<int>(objects.size()); ++i) {
        const Ref obj = objects[i];
        if (!valid(obj) || !A::DOES_ENTITY_EXIST(obj) || !A::DOES_PICKUP_OBJECT_EXIST(obj)) continue;
        if (hasIsAttached && A::IS_ENTITY_ATTACHED(obj)) continue;
        const Vec3 op = A::GET_ENTITY_COORDS(obj, true);
        if (!finite(op)) continue;
        const float dz = std::fabs(op.z - cpos.z);
        if (dz > 1.8f) continue;
        const float dc = std::hypot(op.x - cpos.x, op.y - cpos.y);
        if (dc > bestDist) continue;
        if (finite(ppos)) {
            const float dp = std::hypot(op.x - ppos.x, op.y - ppos.y);
            if (dp < 1.35f && dp < dc) continue; // Protagonist is already picking this up
        }
        bestDist = dc;
        bestObj = obj;
    }
    if (!valid(bestObj)) return false;

    if (shareWithTeam && valid(player) && finite(ppos)) {
        // Move the pickup to the protagonist so the game natively awards money/health/ammo/weapons to the team
        A::SET_ENTITY_COORDS(bestObj, ppos, false, false, false, false, -1.0f);
        for (auto& ally : clones) {
            if (!valid(ally.actor) || !A::DOES_ENTITY_EXIST(ally.actor)) continue;
            if (hasSetHealth) A::SET_ENTITY_HEALTH(ally.actor, 200, Ref{}, false, false);
            grant_ammo_to_ped(ally.actor, ally.lastEquippedWeapon, hasSetAmmoByType, hasRecAmmo, hasRefill);
        }
        outScheduleWeaponSync = true;
        char msg[96];
        std::snprintf(msg, sizeof(msg), "%s picked up an item (shared with team)", coop_menu::slot_tag(c.slotId));
        set_status(msg);
        return true;
    }

    // Clone-only mode: grant health/ammo to this clone and consume the pickup object
    if (hasSetHealth) A::SET_ENTITY_HEALTH(c.actor, 200, Ref{}, false, false);
    if (!c.armed && hasGiveWpnCol) arm_clone(c, hasGiveWpnCol);
    grant_ammo_to_ped(c.actor, c.lastEquippedWeapon, hasSetAmmoByType, hasRecAmmo, hasRefill);

    if (hasSetMission) A::SET_ENTITY_AS_MISSION_ENTITY(bestObj, true, true);
    if (hasDeleteObj) {
        Ref toDelete = bestObj;
        A::DELETE_OBJECT(shvi_p2u(&toDelete));
    } else {
        if (hasSetVisible) A::SET_ENTITY_VISIBLE(bestObj, false);
        A::SET_ENTITY_COORDS(bestObj, Vec3{cpos.x, cpos.y, cpos.z - 50.0f}, false, false, false, false, -1.0f);
    }

    char msg[96];
    std::snprintf(msg, sizeof(msg), "%s picked up an item", coop_menu::slot_tag(c.slotId));
    set_status(msg);
    return true;
}

struct AmmoNatives {
    bool read = false;
    bool write = false;
    bool reloadState = false;
    bool trigger = false;
    bool current = false;
    bool held = false;
    bool shooting = false;
    bool damageSource = false;
};

struct AmmoSample {
    std::uint32_t type = 0;
    int total = -1;
};

int ammo_stock(Ref actor, std::uint32_t type) {
    const int total = A::GET_PED_AMMO_BY_TYPE(actor, type);
    return dispatched() && total >= 0 ? total : -1;
}

AmmoSample read_ammo(Ref actor, std::uint32_t weapon) {
    const auto type = A::GET_PED_AMMO_TYPE_FROM_WEAPON(actor, weapon);
    if (!dispatched() || !type) return {};
    const int total = ammo_stock(actor, type);
    if (total < 0) return {};
    return {type, total};
}

Vec3 clone_ray_origin(Ref actor, bool hasWpnEnt) {
    Vec3 from = A::GET_ENTITY_COORDS(actor, true);
    from.z += 0.45f;
    if (hasWpnEnt) {
        Ref gun = A::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(actor, 0);
        if (valid(gun) && A::DOES_ENTITY_EXIST(gun)) {
            Vec3 gp = A::GET_ENTITY_COORDS(gun, true);
            if (finite(gp)) from = gp;
        }
    }
    return from;
}

bool emit_clone_ray(Ref actor, std::uint32_t weaponHash, const CloneRay& ray) {
    const auto& [from, aimPos, pellets, spread, hasShootIgnore, hasShootBullet, vehicle, omitOwner] = ray;
    bool emitted = false;
    for (int i = 0; i < pellets; ++i) {
        Vec3 to = aimPos;
        if (spread > 0.0f) {
            float dist = std::hypot(aimPos.x - from.x, aimPos.y - from.y);
            float r = spread * dist;
            to.x += r * (static_cast<float>(std::rand() % 200) / 100.0f - 1.0f);
            to.y += r * (static_cast<float>(std::rand() % 200) / 100.0f - 1.0f);
            to.z += r * 0.5f * (static_cast<float>(std::rand() % 200) / 100.0f - 1.0f);
        }
        emit_bullet_ray(actor, weaponHash, from, to, hasShootIgnore, hasShootBullet, false, omitOwner, vehicle);
        emitted |= dispatched();
    }
    return emitted;
}

bool native_hit(Ref actor, const PendingShot& shot) {
    if (!valid(shot.target)) return false;
    if (!A::DOES_ENTITY_EXIST(shot.target)) return true;
    if (shot.health < 0) return false;
    // Damage attribution can stay set after an earlier shot. An old flag
    // alone must not suppress every subsequent shot from this clone.
    const bool hit = A::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(shot.target, actor, true, true);
    if (!dispatched()) return true;
    if (!hit || !shot.hitBefore) return hit;
    const int health = A::GET_ENTITY_HEALTH(shot.target);
    return !dispatched() || health < shot.health;
}

void observe_clone_shot(CloneSlot& c, AmmoNatives ammo, bool infinite, std::uint64_t now) {
    const auto shot = c.pendingShot;
    if (!shot.type) return;
    c.pendingShot = {};
    if (shot.infinite != infinite) return;
    const int next = ammo_stock(c.actor, shot.type);
    const char* outcome = "unconfirmed";
    if (infinite) {
        if (ammo.write && next >= 0 && next < shot.before)
            A::SET_PED_AMMO_BY_TYPE(c.actor, shot.type, shot.before, 0);
        outcome = "infinite";
    } else if (next == shot.before - 1 && next >= 0) {
        // Consume the pending request before dispatch. One native debit
        // authorizes one original volley, including the last round at zero.
        if (valid(shot.ray.vehicle) && c.reloadCapacity && c.clipWeapon == shot.weapon) ++c.shotsSinceReload;
        if (native_hit(c.actor, shot)) {
            outcome = "suppressed";
        } else if (emit_clone_ray(c.actor, shot.weapon, shot.ray)) {
            outcome = "assisted";
            // Some hosts may debit the assisted ray too. Only restore a
            // second debit observed synchronously across this exact volley.
            if (ammo.write && next > 0) {
                const int after = ammo_stock(c.actor, shot.type);
                if (after >= 0 && after < next)
                    A::SET_PED_AMMO_BY_TYPE(c.actor, shot.type, next, 0);
            }
        }
    } else if ((next == shot.before || next < 0) && now - c.lastShotMs < 250) {
        // Most debits arrive later than the next tick. Expiry only cancels
        // an unconfirmed request, never grants a shot or deducts stock.
        c.pendingShot = shot;
        return;
    }
    char line[200];
    std::snprintf(line, sizeof(line),
        "story_probe: ammo %s weapon=%08X before=%d immediate=%d next=%d damage=%s delay=%llu",
        coop_menu::slot_tag(c.slotId), shot.weapon, shot.before, shot.immediate, next, outcome,
        static_cast<unsigned long long>(now - c.lastShotMs));
    shvi::api()->log(line);
}

void fire_clone_weapon(CloneSlot& c, std::uint32_t weaponHash, Vec3 aimPos, std::uint64_t now,
                       bool hasWpnGroup, bool hasMaxClip, bool hasReload, bool hasWpnEnt,
                       bool hasShootIgnore, bool hasShootBullet, AmmoNatives ammo, bool infinite, Ref target = {},
                       Ref vehicle = {}, bool omitOwner = false) {
    const bool vehicleShot = valid(vehicle);
    if (c.pendingShot.type || !weaponHash || now < c.reloadUntilMs || !finite(aimPos)) return;
    if ((!hasShootIgnore && !hasShootBullet) || (!infinite && (!ammo.read || !ammo.trigger))) return;

    std::uint64_t intervalMs = 250;
    int pellets = 1;
    float spread = 0.0f;
    if (hasWpnGroup) {
        const std::uint32_t grp = A::GET_WEAPONTYPE_GROUP(weaponHash);
        if (grp == joaat("GROUP_SMG")) { intervalMs = 90; }
        else if (grp == joaat("GROUP_MG")) { intervalMs = 100; }
        else if (grp == joaat("GROUP_RIFLE")) { intervalMs = 130; }
        else if (grp == joaat("GROUP_SHOTGUN")) { intervalMs = 850; pellets = 6; spread = 0.05f; }
        else if (grp == joaat("GROUP_SNIPER")) { intervalMs = 1200; }
        else if (grp == joaat("GROUP_PISTOL")) { intervalMs = 300; }
    }
    if (now - c.lastShotMs < intervalMs) return;

    if (ammo.reloadState && A::IS_PED_RELOADING(c.actor) && dispatched()) {
        c.shotsSinceReload = 0;
        return;
    }
    // The menu selection may still be streaming. Sample the weapon the HUD
    // sees rather than charging a cached loadout or a previously held SMG.
    std::uint32_t equipped = 0;
    clone_current_weapon(c.actor, ammo.current, ammo.held, &equipped);
    if (vehicleShot && seated_firearm_fallback(equipped) && c.weaponIdx >= 0 && is_firearm_weapon(c.lastEquippedWeapon)) {
        equipped = c.lastEquippedWeapon;
    }
    if (!is_firearm_weapon(equipped) || equipped == 0xAFEF2A99u) return;
    weaponHash = equipped;
    const auto before = ammo.read ? read_ammo(c.actor, weaponHash) : AmmoSample{};
    if (!infinite && before.total <= 0) return;
    if (vehicleShot || infinite) {
        // The assisted rays do not expose an inventory UID. Preserve the existing
        // reload cadence only with a real capacity. Never use it as a HUD count.
        if (weaponHash != c.clipWeapon) {
            c.clipWeapon = weaponHash;
            c.shotsSinceReload = 0;
            c.reloadCapacity = 0;
        }
        if (hasMaxClip && !c.reloadCapacity) {
            const int capacity = A::GET_MAX_AMMO_IN_CLIP(c.actor, weaponHash);
            if (dispatched() && capacity > 0) c.reloadCapacity = capacity;
        }
        if (c.reloadCapacity && c.shotsSinceReload >= c.reloadCapacity) {
            if (hasReload) A::MAKE_PED_RELOAD(c.actor);
            c.reloadUntilMs = now + 1800;
            c.shotsSinceReload = 0;
            return;
        }
    }
    if (!infinite) {
        // Let the native trigger debit the active inventory, then fill in a
        // missed projectile only after observing that debit.
        PendingShot shot{weaponHash, before.type, before.total};
        shot.ray = {clone_ray_origin(c.actor, hasWpnEnt), aimPos, pellets, spread,
                    hasShootIgnore, hasShootBullet, vehicle, omitOwner};
        shot.target = target;
        if (valid(target) && ammo.damageSource) {
            shot.health = A::GET_ENTITY_HEALTH(target);
            if (!dispatched()) return;
            shot.hitBefore = A::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(target, c.actor, true, true);
            if (!dispatched()) return;
        }
        A::_SHOOT_TRIGGER_AT_COORDS(c.actor, aimPos, true, 0.f, 0, 0.f);
        c.lastShotMs = now;
        if (!dispatched()) {
            shvi::api()->log("story_probe: ammo trigger dispatch failed");
            return;
        }
        shot.immediate = ammo_stock(c.actor, before.type);
        c.pendingShot = shot;
        return;
    }

    const CloneRay ray{clone_ray_origin(c.actor, hasWpnEnt), aimPos, pellets, spread,
                       hasShootIgnore, hasShootBullet, vehicle, omitOwner};
    if (!emit_clone_ray(c.actor, weaponHash, ray)) return;
    if (c.reloadCapacity) ++c.shotsSinceReload;
    c.lastShotMs = now;
    // Restore only an actual debit. Never grant a stockpile, touch P1 or
    // enable the engine's infinite-clip flag (which disables reloads).
    if (before.type) {
        const int after = ammo_stock(c.actor, before.type);
        c.pendingShot = {weaponHash, before.type, before.total, after, true};
        if (ammo.write && after >= 0 && after < before.total)
            A::SET_PED_AMMO_BY_TYPE(c.actor, before.type, before.total, 0);
    }
}

class CoopDamageRules {
public:
    explicit CoopDamageRules(bool supported) : supported_(supported) {}

    void Apply(Ref actor, std::uint32_t group, bool friendlyFireEnabled) {
        if (!supported_ || !valid(actor)) return;
        if (!friendlyFireEnabled && group == 0) return;
        const auto it = Find(actor);
        const bool sameGroup = it != blocked_.end() && it->group == group;
        if (it != blocked_.end() && (friendlyFireEnabled || it->group != group)) {
            Restore(it);
        }
        if (friendlyFireEnabled || !A::DOES_ENTITY_EXIST(actor)) return;
        A::SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP(actor, false, group);
        if (!sameGroup) blocked_.push_back({actor, group});
    }

    void ApplyProtagonist(Ref actor, std::uint32_t group, bool friendlyFireEnabled) {
        if (!same(protagonist_, actor)) Release(protagonist_);
        protagonist_ = actor;
        Apply(actor, group, friendlyFireEnabled);
    }

    void Release(Ref actor) {
        const auto it = Find(actor);
        if (it != blocked_.end()) Restore(it);
    }

private:
    struct Block {
        Ref actor;
        std::uint32_t group;
    };
    using BlockIterator = std::vector<Block>::iterator;

    BlockIterator Find(Ref actor) {
        return std::find_if(blocked_.begin(), blocked_.end(),
            [actor](const Block& block) { return same(block.actor, actor); });
    }

    void Restore(BlockIterator it) {
        if (A::DOES_ENTITY_EXIST(it->actor)) {
            A::SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP(it->actor, true, it->group);
        }
        blocked_.erase(it);
    }

    bool supported_;
    Ref protagonist_{};
    std::vector<Block> blocked_;
};

constexpr int kDriverSeat = -1;

struct VehicleEntryLockActions {
    bool unlock;
    bool breakWindow;
};

constexpr VehicleEntryLockActions vehicle_entry_lock_actions(int lockStatus, int seat, bool npcDriverInSeat) {
    return {lockStatus != 0 && lockStatus != 1,
            seat == kDriverSeat && !npcDriverInSeat && (lockStatus == 7 || lockStatus == 2)};
}
constexpr int kFrontPassengerSeat = 0;
constexpr int kVehicleEntryTimeoutMs = 8000;

void clear_clone_veh_target(CloneSlot& c) {
    c.targetVeh = {};
    c.targetSeat = -2;
    c.targetVehUntilMs = 0;
}

bool seat_clone(CloneSlot& clone, Ref vehicle, int seat, std::uint64_t now) {
    A::SET_PED_INTO_VEHICLE(clone.actor, vehicle, seat);
    if (!dispatched()) return false;
    clone.footAimTask.forget(clone.actor);
    clone.meleeTaskIssued = false;
    clone.passengerAimTask = {};
    clone.assignedVeh = vehicle;
    clone.assignedSeat = seat;
    clone.assignedVehUntilMs = now + 1800;
    clone.retryAssignedSeatAtMs = now + 200;
    clone.retriedAssignedSeat = false;
    return true;
}

bool assigned_seat_retry_due(const CloneSlot& clone, std::uint64_t now) {
    return clone.usesNpcAppearance && !clone.retriedAssignedSeat && valid(clone.assignedVeh) &&
        now >= clone.retryAssignedSeatAtMs && now < clone.assignedVehUntilMs && now >= clone.leavePendingUntilMs;
}

bool retry_assigned_seat(CloneSlot& clone, int seat) {
    clone.retriedAssignedSeat = true;
    A::SET_PED_INTO_VEHICLE(clone.actor, clone.assignedVeh, seat);
    if (!dispatched()) return false;
    clone.footAimTask.forget(clone.actor);
    clone.meleeTaskIssued = false;
    clone.assignedSeat = seat;
    return true;
}

bool prefer_protagonist_vehicle(float playerDistanceSq, std::optional<float> otherDistanceSq) {
    return playerDistanceSq <= 10.0f * 10.0f &&
        (!otherDistanceSq || *otherDistanceSq > 3.0f * 3.0f);
}

struct PlayerIndicators {
    struct Slot {
        Ref actor{};
        bool inVehicle = false;
        coop_health::Gauge gauge{};
        std::string ammo;
        bool empty = false;
        bool unlimited = false;
        std::uint64_t reloadUntil = 0;
        std::uint32_t reloadWeapon = 0;
    };
    std::array<Slot, 4> slots{};

    void refresh(Ref player, bool inVehicle, const std::vector<CloneSlot>& clones,
                 const std::vector<bool>& vehicles, bool readHealth, float dt) {
        std::array<Slot, 4> active{};
        for (std::size_t i = 0; i < clones.size(); ++i) {
            const auto& c = clones[i];
            if (c.slotId >= 3 || detaching(c.actor) || !valid(c.actor) || !A::DOES_ENTITY_EXIST(c.actor)) continue;
            active[c.slotId + 1] = {c.actor, i < vehicles.size() && vehicles[i]};
            active[c.slotId + 1].reloadUntil = c.reloadUntilMs;
            active[c.slotId + 1].reloadWeapon = c.clipWeapon;
            active[0] = {player, inVehicle};
        }
        for (std::size_t i = 0; i < slots.size(); ++i) {
            auto& slot = active[i];
            if (!readHealth || !valid(slot.actor)) continue;
            slot.gauge = slots[i].gauge;
            const int current = A::GET_ENTITY_HEALTH(slot.actor);
            const int maximum = A::GET_ENTITY_MAX_HEALTH(slot.actor, false);
            slot.gauge.update(current, maximum, dt, !same(slot.actor, slots[i].actor));
        }
        slots = std::move(active);
    }

    void sample_ammo(std::uint32_t equippedP1, bool deadP1, bool infinite, AmmoNatives natives,
                     bool current, bool held, bool gunCheck, std::uint64_t now,
                     const std::vector<CloneSlot>* clones = nullptr) {
        for (std::size_t i = 0; i < slots.size(); ++i) {
            auto& slot = slots[i];
            if (!valid(slot.actor) || (!i && deadP1)) continue;
            std::uint32_t weapon = i ? 0 : equippedP1;
            if (i) {
                clone_current_weapon(slot.actor, current, held, &weapon);
                if (clones && slot.inVehicle && seated_firearm_fallback(weapon)) {
                    const auto clone = std::find_if(clones->begin(), clones->end(),
                        [&](const CloneSlot& c) { return same(slot.actor, c.actor); });
                    if (clone != clones->end() && clone->weaponIdx >= 0) weapon = clone->lastEquippedWeapon;
                }
            }
            if (!weapon) continue;
            if (weapon == joaat("WEAPON_UNARMED") || weapon == 0xAFEF2A99u) {
                slot.ammo = "UNARMED";
                continue;
            }
            if (gunCheck && (!A::IS_WEAPON_A_GUN(weapon) || !dispatched())) continue;
            slot.unlimited = i && infinite;
            if (!slot.unlimited) {
                if (!natives.read) continue;
                const auto sample = read_ammo(slot.actor, weapon);
                if (sample.total < 0) continue;
                slot.empty = sample.total == 0;
                slot.ammo = slot.empty ? "OUT OF AMMO" : std::to_string(sample.total);
            }
            if (!slot.empty && ((slot.reloadWeapon == weapon && now < slot.reloadUntil) ||
                                (natives.reloadState && A::IS_PED_RELOADING(slot.actor))))
                slot.ammo = "RELOAD " + slot.ammo;
        }
    }
};

constexpr std::array<shvi::ui::Color, 4> kPlayerColors{{
    {90, 235, 255, 245}, {95, 245, 130, 245}, {255, 185, 70, 245}, {245, 110, 235, 245}
}};

shvi::ui::Color health_color(float fraction) {
    const auto mix = [](int a, int b, float t) { return static_cast<std::uint8_t>(a + (b - a) * t); };
    const float low = std::min(1.f, fraction * 2);
    const float high = std::max(0.f, fraction * 2 - 1);
    return {mix(255, 86, high), mix(75, 222, low), mix(72, 122, high), 255};
}

void append_health_bar(shvi::ui::DrawList& out, const coop_health::Gauge& gauge,
                       float x, float y, float w, float h) {
    using Cmd = shvi::ui::DrawCmd;
    out.push_back({Cmd::Rect, x, y, w, h, {54, 55, 62, 245}, {}});
    if (gauge.fill > 0)
        out.push_back({Cmd::Rect, x, y, w * gauge.fill, h, health_color(gauge.fill), {}});
}

void append_health_hud(shvi::ui::DrawList& out, const PlayerIndicators& players, bool showHealth = true) {
    using namespace shvi::ui;
    // Right safe margin, below the game's upper-right counters.
    constexpr float width = .130f;
    constexpr float left = 1.f - .030f - width;
    float y = .275f;
    for (std::size_t i = 0; i < players.slots.size(); ++i) {
        const auto& slot = players.slots[i];
        const auto& gauge = slot.gauge;
        const bool bar = showHealth && gauge.maximum;
        const bool ammo = !slot.ammo.empty() || slot.unlimited;
        if (!bar && !ammo) continue;
        const float height = bar && ammo ? .044f : .026f;
        out.push_back({DrawCmd::Rect, left, y, width, height, {13, 14, 18, 195}, {}});
        out.push_back({DrawCmd::Text, left + .006f, y + .004f, 0, 0, kPlayerColors[i],
                       coop_menu::kPlayerTags[i], .25f, font::Bold, Align::Left});
        if (bar) {
            char percent[8];
            std::snprintf(percent, sizeof(percent), "%d%%", static_cast<int>(std::round(gauge.fraction * 100)));
            append_health_bar(out, gauge, left + .027f, y + .010f, .065f, .006f);
            out.push_back({DrawCmd::Text, left + width - .006f, y + .004f, 0, 0, {242, 243, 247, 255},
                           percent, .24f, font::Bold, Align::Right});
        }
        if (ammo) {
            const float top = y + (bar ? .022f : .004f);
            const Color ink = slot.empty ? Color{255, 75, 72, 255} : Color{242, 243, 247, 255};
            if (!slot.ammo.empty())
                out.push_back({DrawCmd::Text, left + width - (slot.unlimited ? .025f : .006f),
                               top, 0, 0, ink, slot.ammo, .23f, font::Bold, Align::Right});
            // Draw the infinity glyph even on overlay fonts limited to ASCII.
            if (slot.unlimited) {
                constexpr const char* glyph[] = { "011000110", "100101001", "100010001", "100101001", "011000110" };
                for (int r = 0; r < 5; ++r)
                    for (int x = 0; x < 9; ++x)
                        if (glyph[r][x] == '1')
                            out.push_back({DrawCmd::Rect, left + width - .020f + x * .0015f,
                                           top + .002f + r * .0025f, .0016f, .0026f, ink, {}});
            }
        }
        y += height + .003f;
    }
}

void append_badge(shvi::ui::DrawList& reticles, float sx, float sy, shvi::ui::Color accent,
                  const char* label, const coop_health::Gauge& gauge, coop_health::Mode healthBars) {
    using Cmd = shvi::ui::DrawCmd;
    const std::size_t len = std::strlen(label);
    const float badgeW = std::max(0.024f, 0.012f + static_cast<float>(len) * 0.0056f);
    constexpr float badgeH = 0.022f;
    const float bx = sx - badgeW * 0.5f;
    const bool bar = coop_health::overhead(healthBars) && gauge.maximum;
    const float by = std::max(0.f, sy - badgeH - (bar ? .012f : .004f));
    // Translucent dark pill + colored top accent + centered label + downward head pointer
    reticles.push_back({Cmd::Rect, bx, by, badgeW, badgeH, {12, 14, 18, 195}, {}});
    reticles.push_back({Cmd::Rect, bx, by, badgeW, 0.0024f, accent, {}});
    if (bar) {
        reticles.push_back({Cmd::Rect, bx, by + badgeH, badgeW, .008f, {12, 14, 18, 215}, {}});
        append_health_bar(reticles, gauge, bx + .001f, by + badgeH + .001f, badgeW - .002f, .005f);
    }
    reticles.push_back({Cmd::Rect, sx - .0012f, by + badgeH + (bar ? .008f : 0.f), .0024f, .0045f, accent, {}});
    Cmd txt{};
    txt.kind = Cmd::Text;
    txt.x = sx;
    txt.y = by + 0.0040f;
    txt.scale = 0.24f;
    txt.font = shvi::ui::font::Bold;
    txt.color = accent;
    txt.align = shvi::ui::Align::Center;
    txt.text = label;
    reticles.push_back(std::move(txt));
}

bool ped_is_dead(Ref actor, bool hasIsDead, bool hasPedDead) {
    return (hasIsDead && A::IS_ENTITY_DEAD(actor)) ||
        (hasPedDead && A::IS_PED_DEAD_OR_DYING(actor, true));
}

void move_dead_clones(std::vector<CloneSlot>& clones, std::vector<CloneSlot>& corpses,
                      std::uint64_t now, bool hasIsDead, bool hasPedDead) {
    for (auto it = clones.begin(); it != clones.end();) {
        if (!A::DOES_ENTITY_EXIST(it->actor) || !ped_is_dead(it->actor, hasIsDead, hasPedDead)) {
            ++it;
            continue;
        }
        it->deadSinceMs = now;
        it->nextReviveAttemptMs = 0;
        corpses.push_back(std::move(*it));
        it = clones.erase(it);
    }
}

template<class Erase, class FreeDevice>
void prune_missing_clones(Ref player, std::vector<CloneSlot>& clones, std::vector<CloneSlot>& corpses,
                          const std::vector<PendingSpawn>& pending, Erase erase, FreeDevice freeDevice) {
    for (auto* slots : {&clones, &corpses}) {
        for (auto it = slots->begin(); it != slots->end();) {
            if (!same(it->actor, player) && (A::DOES_ENTITY_EXIST(it->actor) || !dispatched())) {
                ++it;
                continue;
            }
            const auto slot = it->slotId;
            it = erase(*slots, it);
            if (find_active_clone(clones, slot) == clones.end() &&
                find_active_clone(corpses, slot) == corpses.end() &&
                find_active_clone(pending, slot) == pending.end()) freeDevice(slot);
        }
    }
}

constexpr std::uint64_t kAutoReviveDelayMs = 5000;

// Respawning may resume script ticks before the destination has finished loading.
// Keep the game camera during the transition and separate reunion from overdue revives.
struct RespawnRecovery {
    enum class Step { Normal, Waiting, Reunite };
    bool pending = false;
    bool havePosition = false;
    Vec3 previous{};
    std::uint64_t readyAt = 0, reviveAt = 0, cameraAt = 0;

    Step update(bool available, Vec3 position, bool gameplay, std::uint64_t now) {
        if (!available || !finite(position)) {
            pending = true;
            havePosition = false;
            readyAt = 0;
            return Step::Waiting;
        }
        if (havePosition && dist_sq(position, previous) > 35.0f * 35.0f) {
            pending = true;
            readyAt = 0;
        }
        previous = position;
        havePosition = true;
        if (!pending) return Step::Normal;
        if (!gameplay) {
            readyAt = 0;
            return Step::Waiting;
        }
        if (!readyAt) readyAt = now + 1500;
        if (now < readyAt) return Step::Waiting;
        pending = false;
        reviveAt = now + 1000;
        cameraAt = now + 3000;
        return Step::Reunite;
    }
};

bool auto_revive_due(const CloneSlot& corpse, bool enabled, std::uint64_t now) {
    return enabled && !detaching(corpse.actor) &&
        now >= corpse.deadSinceMs + kAutoReviveDelayMs && now >= corpse.nextReviveAttemptMs;
}

bool seat_occupied(Ref vehicle, int seat, Ref except = {}) {
    const Ref occupant = A::GET_PED_IN_VEHICLE_SEAT(vehicle, seat);
    return valid(occupant) && !same(occupant, except) && A::DOES_ENTITY_EXIST(occupant);
}

// The title can report an actor as in the vehicle before assigning a seat.
// Only redirect an unseated rider when a teammate actually owns the wheel.
bool unseated_rider(Ref vehicle, Ref actor, Ref player, const std::vector<CloneSlot>& clones) {
    const Ref driver = A::GET_PED_IN_VEHICLE_SEAT(vehicle, kDriverSeat);
    if (!valid(driver) || same(driver, actor)) return false;
    if (!same(driver, player) && std::none_of(clones.begin(), clones.end(),
        [&](const CloneSlot& c) { return same(c.actor, driver); })) return false;
    const int count = std::clamp(A::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(vehicle), 0, 16);
    for (int seat = 0; seat < count; ++seat) {
        const Ref occupant = A::GET_PED_IN_VEHICLE_SEAT(vehicle, seat);
        if (!dispatched() || same(occupant, actor)) return false;
    }
    return count > 0;
}

bool seat_free(Ref vehicle, int seat, bool hasSeatFree) {
    return !seat_occupied(vehicle, seat) && (!hasSeatFree || A::IS_VEHICLE_SEAT_FREE(vehicle, seat));
}

std::optional<int> occupied_passenger_seat(Ref vehicle, Ref actor, bool hasMaxPass, int cached) {
    if (cached >= 0) {
        const Ref occupant = A::GET_PED_IN_VEHICLE_SEAT(vehicle, cached);
        if (!dispatched()) return std::nullopt;
        if (same(occupant, actor)) return cached;
    }
    const int count = hasMaxPass ? std::clamp(A::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(vehicle), 0, 16) : 1;
    if (hasMaxPass && !dispatched()) return std::nullopt;
    for (int seat = 0; seat < count; ++seat) {
        if (seat == cached) continue;
        const Ref occupant = A::GET_PED_IN_VEHICLE_SEAT(vehicle, seat);
        if (!dispatched()) return std::nullopt;
        if (same(occupant, actor)) return seat;
    }
    return -2;
}

struct VehicleApproach {
    Ref vehicle{};
    int seat = -2;
};

VehicleApproach get_vehicle_approach(Ref actor, bool hasEntering) {
    if (hasEntering) {
        const Ref vehicle = A::GET_VEHICLE_PED_IS_ENTERING(actor, false);
        if (valid(vehicle) && A::DOES_ENTITY_EXIST(vehicle)) {
            return {vehicle, std::max(kDriverSeat, A::GET_SEAT_PED_IS_TRYING_TO_ENTER(actor))};
        }
    }
    return {};
}

bool seat_reserved(Ref vehicle, int seat, const VehicleApproach& playerApproach,
                   const std::vector<CloneSlot>& clones, Ref actor, std::uint64_t now) {
    if (same(playerApproach.vehicle, vehicle) && playerApproach.seat == seat) return true;
    for (const auto& clone : clones) {
        if (same(clone.actor, actor)) continue;
        if (same(clone.targetVeh, vehicle) && clone.targetSeat == seat && now < clone.targetVehUntilMs) return true;
        if (same(clone.assignedVeh, vehicle) && clone.assignedSeat == seat && now < clone.assignedVehUntilMs) return true;
        if (seat == kDriverSeat && same(clone.recentDriverVeh, vehicle) && now < clone.recentDriverUntilMs)
            return true;
    }
    return false;
}

std::optional<int> free_passenger_seat(Ref vehicle, bool hasSeatFree,
                                       const VehicleApproach& playerApproach,
                                       const std::vector<CloneSlot>& clones, Ref actor, std::uint64_t now) {
    const int count = std::clamp(A::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(vehicle), 0, 16);
    for (int seat = 0; seat < count; ++seat) {
        if (seat_free(vehicle, seat, hasSeatFree) &&
            !seat_reserved(vehicle, seat, playerApproach, clones, actor, now)) return seat;
    }
    return std::nullopt;
}

bool is_ally_ped(Ref ped, Ref player, const std::vector<CloneSlot>& clones, Ref self = {}) {
    if (!valid(ped) || same(ped, self)) return false;
    if (valid(player) && same(ped, player)) return true;
    return std::any_of(clones.begin(), clones.end(),
                       [ped](const CloneSlot& c) { return same(c.actor, ped); });
}

bool driver_seat_can_carjack_npc(Ref vehicle, Ref player, const std::vector<CloneSlot>& clones, Ref actor) {
    const Ref wheel = A::GET_PED_IN_VEHICLE_SEAT(vehicle, kDriverSeat);
    return valid(wheel) && !same(wheel, actor) && !is_ally_ped(wheel, player, clones, actor);
}

std::optional<int> choose_vehicle_seat(Ref vehicle, bool hasSeatFree,
                                       const VehicleApproach& playerApproach, Ref player,
                                       const std::vector<CloneSlot>& clones, Ref actor, std::uint64_t now,
                                       bool allowCarjack = true, bool ownsDriverGuard = false) {
    // An empty wheel guarded for this actor can be occupied directly even if
    // the engine reports its exclusive reservation as unavailable.
    if (!seat_reserved(vehicle, kDriverSeat, playerApproach, clones, actor, now) &&
        (seat_free(vehicle, kDriverSeat, hasSeatFree && !ownsDriverGuard) ||
         (allowCarjack && driver_seat_can_carjack_npc(vehicle, player, clones, actor)))) {
        return kDriverSeat;
    }
    return free_passenger_seat(vehicle, hasSeatFree, playerApproach, clones, actor, now);
}

// Only a new routed input edge can start a passenger task. Vehicle approach,
// jacking and seat changes can end it, never trigger another entry.
constexpr std::uint64_t kPassengerFallbackDelayMs = 650;

constexpr int kDriveTaskDurationMs = 1500;
constexpr std::uint64_t kDriveTaskRefreshMs = 550;

bool refresh_driver_task(int previousAction, int action, std::uint64_t last, std::uint64_t now) {
    return action != previousAction || now - last >= kDriveTaskRefreshMs;
}

struct PassengerBoarding {
    VehicleApproach reserved{};
    Ref driver{};
    std::uint64_t started = 0, deadline = 0;
    bool fallbackUsed = false;
    bool observedEntry = false;

    bool pending() const { return valid(reserved.vehicle); }

    bool begin(bool requested, Ref car, int seat, Ref wheel, std::uint64_t now) {
        if (!requested || pending() || !valid(car) || seat < 0 || !valid(wheel)) return false;
        reserved = {car, seat};
        driver = wheel;
        started = now;
        fallbackUsed = observedEntry = false;
        deadline = now + kVehicleEntryTimeoutMs;
        return true;
    }

    enum class Result { Idle, Waiting, FallbackSeat, Seated, Cancel, Ended };

    Result observe(std::uint64_t now, Ref currentCar, bool seated, bool driverPresent, bool jacking, bool approaching = false) {
        if (!pending()) return Result::Idle;
        if (valid(currentCar) && !same(currentCar, reserved.vehicle)) {
            *this = {};
            return Result::Ended;
        }
        if (seated || jacking || !driverPresent || now >= deadline) {
            *this = {};
            if (seated) return Result::Seated;
            return valid(currentCar) ? Result::Ended : Result::Cancel;
        }
        observedEntry |= approaching;
        if (!observedEntry && !fallbackUsed && !valid(currentCar) && now - started >= kPassengerFallbackDelayMs) {
            fallbackUsed = true;
            return Result::FallbackSeat;
        }
        return Result::Waiting;
    }
};

// Verify the driver's identity after the old ejection delay without reseating anyone.
struct PassengerWatch {
    Ref car{}, driver{};
    int seat = -2;
    std::uint64_t startedAt = 0;
    std::uint64_t checkAt = 0;
    bool driverLostLogged = false;
};

// Protect a clone driver's wheel from protagonist takeover without leaving
// permanent exclusive-driver state on any vehicle or touching unrelated cars.
struct ExclusiveDriverGuard {
    struct Entry {
        Ref vehicle{};
        Ref driver{};
    };

    bool supported = false;
    std::vector<Entry> active;

    explicit ExclusiveDriverGuard(bool available = false) : supported(available) {}

    bool active_for(Ref vehicle, Ref driver) const {
        return std::any_of(active.begin(), active.end(), [&](const Entry& e) {
            return same(e.vehicle, vehicle) && same(e.driver, driver);
        });
    }

    Ref driver_for(Ref vehicle) const {
        if (!valid(vehicle)) return {};
        const auto it = std::find_if(active.begin(), active.end(), [&](const Entry& e) {
            return same(e.vehicle, vehicle);
        });
        return it != active.end() ? it->driver : Ref{};
    }

    bool claim_driver(Ref vehicle, Ref driver) {
        if (!supported || !valid(vehicle) || !valid(driver)) return false;
        const auto it = std::find_if(active.begin(), active.end(), [&](const Entry& e) {
            return same(e.vehicle, vehicle);
        });
        if (it != active.end() && same(it->driver, driver)) return true;
        if (!A::DOES_ENTITY_EXIST(vehicle) || !dispatched() ||
            !A::DOES_ENTITY_EXIST(driver) || !dispatched()) {
            if (it != active.end() && release_vehicle(it->vehicle)) active.erase(it);
            return false;
        }
        A::SET_VEHICLE_EXCLUSIVE_DRIVER(vehicle, driver, 0);
        if (dispatched()) {
            if (it != active.end()) it->driver = driver;
            else active.push_back({vehicle, driver});
            log("story_probe: exclusive driver acquired");
            return true;
        }
        // Retain the previous driver until a replacement or release succeeds.
        log("story_probe: exclusive driver acquire failed");
        return false;
    }

    void sync(const std::vector<Entry>& desired) {
        if (!supported) {
            active.clear();
            return;
        }
        for (auto it = active.begin(); it != active.end();) {
            const bool stillDesired = std::any_of(desired.begin(), desired.end(), [&](const Entry& d) {
                return same(d.vehicle, it->vehicle);
            });
            if (stillDesired) {
                ++it;
                continue;
            }
            if (release_vehicle(it->vehicle)) it = active.erase(it);
            else ++it;
        }
        for (const auto& d : desired) {
            claim_driver(d.vehicle, d.driver);
        }
    }

    void release_driver(Ref driver) {
        if (!supported || !valid(driver)) return;
        for (auto it = active.begin(); it != active.end();) {
            if (!same(it->driver, driver)) {
                ++it;
                continue;
            }
            if (release_vehicle(it->vehicle)) it = active.erase(it);
            else ++it;
        }
    }

    bool release_for_vehicle(Ref vehicle) {
        if (!supported || !valid(vehicle)) return true;
        const auto it = std::find_if(active.begin(), active.end(), [&](const Entry& e) {
            return same(e.vehicle, vehicle);
        });
        if (it == active.end()) return true;
        if (release_vehicle(it->vehicle)) {
            active.erase(it);
            return true;
        }
        return false;
    }

    void release_all() { sync({}); }

private:
    static void log(const char* msg) {
        if (const auto* a = shvi::api(); a && a->log) a->log(msg);
    }

    static bool release_vehicle(Ref vehicle) {
        if (!valid(vehicle)) return true;
        const bool exists = A::DOES_ENTITY_EXIST(vehicle);
        if (!dispatched()) return false;
        if (!exists) return true;
        A::SET_VEHICLE_EXCLUSIVE_DRIVER(vehicle, Ref{}, 0);
        const bool released = dispatched();
        log(released ? "story_probe: exclusive driver released"
                     : "story_probe: exclusive driver release failed");
        return released;
    }
};

// Keep the wheel reserved while P1 stays seated as a passenger even after
// the clone driver steps out, so P1 never shoves the departing driver or
// auto-shuffles into the vacant driver seat. Transfer to another clone
// boarding the wheel; release once P1 exits or the held clone is no longer live.
void retain_passenger_driver_guard(bool playerInVeh, Ref playerVehicle, Ref wheelOccupant, Ref player,
                                   const std::vector<CloneSlot>& clones, std::uint64_t now,
                                   const ExclusiveDriverGuard& guard,
                                   std::vector<ExclusiveDriverGuard::Entry>& desired) {
    if (!playerInVeh || !valid(playerVehicle) || same(wheelOccupant, player)) return;
    const bool alreadyProtected = std::any_of(desired.begin(), desired.end(), [&](const ExclusiveDriverGuard::Entry& e) {
        return same(e.vehicle, playerVehicle);
    });
    if (alreadyProtected) return;
    for (const auto& clone : clones) {
        if (!valid(clone.actor)) continue;
        const bool boardingWheel =
            (same(clone.targetVeh, playerVehicle) && clone.targetSeat == kDriverSeat && now < clone.targetVehUntilMs) ||
            (same(clone.assignedVeh, playerVehicle) && clone.assignedSeat == kDriverSeat && now < clone.assignedVehUntilMs);
        if (boardingWheel) {
            desired.push_back({playerVehicle, clone.actor});
            return;
        }
    }
    const Ref holder = guard.driver_for(playerVehicle);
    if (!valid(holder)) return;
    const bool liveHolder = std::any_of(clones.begin(), clones.end(), [&](const CloneSlot& clone) {
        if (!same(clone.actor, holder)) return false;
        // A holder who chose a passenger seat no longer reserves the wheel.
        return !(same(clone.assignedVeh, playerVehicle) && clone.assignedSeat >= 0 && now < clone.assignedVehUntilMs);
    });
    if (liveHolder) {
        desired.push_back({playerVehicle, holder});
    }
}

bool read_protagonist_accel(InputDevice dev, bool keyboardAvailable,
                            const XInputState padStates[4], const bool padConnected[4],
                            const WinMmPadInfo winmm[kMaxWinMmPads],
                            bool ctrlDown, bool wDown) {
    if (dev == InputDevice::Keyboard || (dev == InputDevice::None && keyboardAvailable)) {
        return !ctrlDown && wDown;
    }
    if (dev == InputDevice::Pad0 || dev == InputDevice::Pad1 ||
        dev == InputDevice::Pad2 || dev == InputDevice::Pad3) {
        const int slot = dev == InputDevice::Pad0 ? 0 : static_cast<int>(dev) - 1;
        if (!padConnected[slot]) return false;
        const auto& gp = padStates[slot].Gamepad;
        return gp.bLeftTrigger <= 60 && gp.bRightTrigger > kXInputTriggerThresh;
    }
    if (dev == InputDevice::Joy0 || dev == InputDevice::Joy1 ||
        dev == InputDevice::Joy2 || dev == InputDevice::Joy3) {
        const int j = static_cast<int>(dev) - static_cast<int>(InputDevice::Joy0);
        if (!winmm[j].connected) return false;
        const std::uint32_t b = winmm[j].state.dwButtons;
        return (b & (1u << 6)) == 0 && (b & (1u << 7)) != 0;
    }
    return false;
}

bool should_shuffle_to_driver(bool inFrontPassenger, bool driverSeatOpen, bool accelDown,
                              bool& prevAccel, std::uint64_t now, std::uint64_t cooldownUntil) {
    const bool rising = accelDown && !prevAccel;
    prevAccel = accelDown;
    return inFrontPassenger && driverSeatOpen && rising && now >= cooldownUntil;
}

// Pass keepTasks=true (arg 3 / bit 0x10) so SET_ENTITY_COORDS(_NO_OFFSET) skips the synchronous
// task-teardown wait at 0x141C97B40 -> 0x144A3B4BE (build 1794606036), which deadlocks
// the script and main threads on VODKA when borrowing an NPC or teleporting a ped.
void teleport_ped_safe(Ref ped, const Vec3& pos) {
    A::SET_ENTITY_COORDS(ped, pos, true, false, false, false, -1.0f);
}

void teleport_ped_safe_exact(Ref ped, const Vec3& pos, bool hasNoOffset) {
    if (hasNoOffset) {
        A::SET_ENTITY_COORDS_NO_OFFSET(ped, pos, true, false, false, -1.0f);
    } else {
        teleport_ped_safe(ped, pos);
    }
}

struct PassengerEntry {
    bool redirecting = false;
    Ref nearest{};
    std::uint64_t checkAgainMs = 0;

    void redirect(bool enabled) {
        if (enabled != redirecting &&
            SetEnvironmentVariableA("LARP_COOP_PASSENGER_REDIRECT", enabled ? "1" : "0")) {
            redirecting = enabled;
        }
    }

    bool take_request() const {
        return take_host_request("LARP_COOP_PASSENGER_REQUEST");
    }

    Ref nearby_vehicle(Vec3 pos, std::uint64_t now, bool refresh) {
        if (refresh || now >= checkAgainMs) {
            nearest = find_nearest_vehicle(pos, kPassengerEntryRadius);
            checkAgainMs = now + 100;
        }
        return nearest;
    }
};

// Discard per-session input and targeting state even when the game needs
// more time to remove the last entity. Preserve a user-selected solo camera.
void restore_solo(Ref player, bool clearTasks, PlayerAimPose& pose, ProtagonistCombatState& combat,
                  PassengerEntry& passenger, CoopCamera& camera, PlayerIndicators& indicators,
                  shvi::ui::DrawList& reticles) {
    passenger.redirect(false);
    passenger.take_request();
    passenger.nearest = {};
    passenger.checkAgainMs = 0;
    pose.update(false);
    combat.footAimTask.release(player, clearTasks);
    combat = {};
    indicators = {};
    reticles.clear();
    if (g_demoTarget) set_demo_target(0);
    camera.update_clone_session(true, false);
}

constexpr float movement_lookahead(bool classic, bool sprint) {
    return classic && sprint ? 9.0f : 4.5f;
}

float desired_walk_pace(float inputMag, bool sprint, bool walk) {
    if (sprint) return 3.0f;
    if (walk) return 1.0f;
    return clampf(0.25f + clampf(inputMag, 0.0f, 1.0f) * 1.75f, 0.25f, 2.0f);
}

bool refresh_walk_task(const CloneSlot& clone, float heading, float pace, std::uint64_t now) {
    if (!clone.wasMoving || clone.lastTaskHdgRad < 0.0f) return true;
    const auto elapsed = now - clone.lastWalkTaskMs;
    const float turn = angle_diff_rad(heading, clone.lastTaskHdgRad);
    return turn > 0.22f || (elapsed >= 35 && (turn > 0.10f ||
        std::fabs(pace - clone.lastWalkPace) > 0.25f)) || elapsed >= 340;
}

Vec3 spot_near_player(Ref player, bool hasForward, int cloneIdx) {
    Vec3 pos = A::GET_ENTITY_COORDS(player, true);
    if (!dispatched()) return Vec3{NAN, NAN, NAN};
    if (!finite(pos)) return pos;
    float fx = 1.0f, fy = 0.0f;
    if (hasForward) {
        Vec3 fwd = A::GET_ENTITY_FORWARD_VECTOR(player);
        float len = std::hypot(fwd.x, fwd.y);
        if (finite(fwd) && len > 0.001f) {
            fx = fwd.x / len;
            fy = fwd.y / len;
        }
    }
    float rx = fy, ry = -fx;
    float side = (cloneIdx == 0) ? 0.0f : ((cloneIdx == 1) ? 1.6f : -1.6f);
    pos.x += fx * 2.5f + rx * side;
    pos.y += fy * 2.5f + ry * side;
    return pos;
}

void update_hud_ready(const std::vector<CloneSlot>& clones,
                      bool camOn, const WinMmPadInfo winmm[kMaxWinMmPads]) {
    char buf[180];
    std::string devices;
    for (std::size_t slot = 0; slot < kMaxClones; ++slot) {
        if (!devices.empty()) devices += "  ";
        const auto clone = find_active_clone(clones, slot);
        char tag[32];
        const char* label = "Not created";
        if (clone != clones.end()) {
            if (g_demoTarget == slot + 1) {
                label = "Main input";
            } else {
                const auto device = g_demoEnabled && !g_menuAvailable.load()
                    ? demo_device(slot, g_demoTarget, InputDevice::None, clones) : clone->device;
                label = device_name(device, winmm);
            }
        }
        std::snprintf(tag, sizeof(tag), "%s: %s", coop_menu::slot_tag(slot), label);
        devices += tag;
    }
    std::snprintf(buf, sizeof(buf), "%s | %s", camOn ? "Dynamic camera" : "Co-op", devices.c_str());
    set_status(buf);
}

// Older ScriptHook builds expose only the drawing natives. The current core also
// reports whether it actually submitted a frame, including after an overlay fault.
bool menu_can_draw(coop_menu::Menu& menu, bool hasOverlayStatus) {
    if (!hasOverlayStatus || shvi::invoke<std::int32_t>(shvi_engine_hash("VI_COOP_OVERLAY_READY"))) return true;
    menu.SetOpen(false);
    publish_menu_open(false);
    while (g_menuInput.Pop() != shvi::ui::Action::None) {}
    return false;
}

void run(void*) {
    auto api = shvi::api();
    init_paths();
    const auto coopIni = coop_ini_path();
    auto healthBars = load_health_bars(coopIni);
    auto menuShortcut = coop_shortcuts::parse(load_coop_setting(coopIni, coop_shortcuts::setting));
    auto phoneCameraMode = coop_phone::parse(load_coop_setting(coopIni, coop_phone::setting));
    bool ammoDisplay = !coop_setting_is(coopIni, "ammo_display", "off");
    bool classicWalk = coop_setting_is(coopIni, "classic_walk", "on");
    bool infiniteAmmo = coop_setting_is(coopIni, "infinite_ammo", "on");
    PlayerIndicators indicators;
    auto loggedMode = healthBars;
    int loggedPlayers = -1;
    shvi::ui::DrawList reticles;
    reticles.reserve(64);
    bool friendlyFireEnabled = coop_setting_is(coopIni, "friendly_fire", "on");
    bool autoReviveClones = coop_setting_is(coopIni, "clone_revive", "auto");
    set_status("Waiting for Story Mode...");

    const auto has = [api](const char* name) { return api->native_exists(shvi_engine_hash(name)) != 0; };
    const bool hasEntityHealth = has("GET_ENTITY_HEALTH");
    const bool healthAvailable = hasEntityHealth && has("GET_ENTITY_MAX_HEALTH");
    const bool hasPhoneState = api->native_exists(kPhoneState);
    const bool hasPhoneOverlayMode = api->native_exists(kPhoneOverlayMode);
    const bool hasPhoneTask = has("IS_PED_RUNNING_MOBILE_PHONE_TASK");
    const bool hasVehicleLockStatus = has("GET_VEHICLE_DOOR_LOCK_STATUS");
    const bool hasSetVehicleLock = has("SET_VEHICLE_DOORS_LOCKED");
    const bool hasRemoveVehicleWindow = has("REMOVE_VEHICLE_WINDOW");
    const bool hasRelAffectsWanted = has("SET_RELATIONSHIP_GROUP_AFFECTS_WANTED_LEVEL");
    const bool hasSuppressCrime = has("SUPPRESS_CRIME_THIS_FRAME");
    const bool hasMeleeTarget = has("GET_MELEE_TARGET_FOR_PED");
    const bool hasPedInCombat = has("IS_PED_IN_COMBAT");
    const bool menuAvailable = !g_overlayDisabled && has("UI_DRAW_RECT") && has("UI_DRAW_TEXT");
    const bool hasOverlayStatus = has("VI_COOP_OVERLAY_READY");
    g_menuAvailable.store(menuAvailable);
    coop_menu::Menu menu;
    shvi::vi::EngineBackend menuRenderer;
    const auto requestPedOwner = shvi_engine_hash("VI_COOP_REQUEST_PED_OWNER");
    const bool canWaitForPedOwner = api->native_exists(requestPedOwner);
    api->log(menuAvailable ? "story_probe: F8 opens the Co-op menu" :
                             "story_probe: in-game menu requires the ScriptHook overlay");
    for (const auto name : {"PLAYER_PED_ID", "GET_ENTITY_COORDS", "SET_ENTITY_COORDS",
            "GET_ENTITY_MODEL", "DOES_ENTITY_EXIST", "GET_PLAYER_INDEX", "IS_PLAYER_PLAYING",
            "DELETE_PED"}) {
        if (!has(name)) {
            api->log("story_probe: missing native");
            api->log(name);
            set_status("ERROR: falta native en ScriptHook");
            return;
        }
    }

    const bool hasFrameTime     = has("GET_FRAME_TIME");
    const bool hasForward       = has("GET_ENTITY_FORWARD_VECTOR");
    const bool hasEntityVelocity = api->native_exists(kGetEntityVelocity);
    const bool hasEntitySpeedVector = api->native_exists(kGetEntitySpeedVector);
    const bool hasMovingCamera = api->native_exists(kPublishMovingCoopView);
    const bool hasCamCoord      = has("GET_GAMEPLAY_CAM_COORD");
    const bool hasCamFov        = has("GET_GAMEPLAY_CAM_FOV");
    const bool hasCamRot        = has("GET_GAMEPLAY_CAM_ROT");
    const bool hasFinalCamCoord = has("GET_FINAL_RENDERED_CAM_COORD");
    const bool hasFinalCamRot   = has("GET_FINAL_RENDERED_CAM_ROT");
    const bool hasGameplayView  = has("IS_GAMEPLAY_CAM_RENDERING");
    const bool hasCinematicView = has("IS_CINEMATIC_CAM_RENDERING");
    const bool hasIdleCamera    = has("IS_CINEMATIC_IDLE_CAM_RENDERING");
    const bool hasScreenFade    = has("IS_SCREEN_FADED_IN");
    const bool hasHeading       = has("SET_ENTITY_HEADING");
    const bool hasGetHeading    = has("GET_ENTITY_HEADING");
    const bool hasCoordsNoOff   = has("SET_ENTITY_COORDS_NO_OFFSET");
    const bool hasDesHeading    = has("SET_PED_DESIRED_HEADING");
    const bool hasDesBlend      = has("SET_PED_DESIRED_MOVE_BLEND_RATIO");
    const bool hasMoveRate      = has("SET_PED_MOVE_RATE_OVERRIDE");
    const bool hasBlockAI       = has("SET_BLOCKING_OF_NON_TEMPORARY_EVENTS");
    const bool hasKeepTask      = has("SET_PED_KEEP_TASK");
    const bool hasStand         = has("TASK_STAND_STILL");
    const bool hasClearTask     = has("CLEAR_PED_TASKS");
    const bool hasClearTaskImm  = has("CLEAR_PED_TASKS_IMMEDIATELY");
    const bool hasWalkTask      = has("TASK_GO_TO_COORD_ANY_MEANS");
    const bool hasStraightWalkTask = has("TASK_GO_STRAIGHT_TO_COORD");
    const bool hasJump          = has("TASK_JUMP");
    const bool hasInVeh         = has("IS_PED_IN_ANY_VEHICLE");
    const bool hasGetVehUsing   = has("GET_VEHICLE_PED_IS_USING");
    const bool hasEnterVeh      = has("TASK_ENTER_VEHICLE");
    const bool hasLeaveVeh      = has("TASK_LEAVE_VEHICLE");
    const bool hasVehTempAction = has("TASK_VEHICLE_TEMP_ACTION");
    const bool hasSteerBias     = has("SET_VEHICLE_STEER_BIAS");
    const bool hasVehicleControlFloat = has("_0x67ECBD982B3D09A5");
    const bool hasVehFwdSpeed   = has("SET_VEHICLE_FORWARD_SPEED");
    const bool hasGetSeat       = has("GET_PED_IN_VEHICLE_SEAT");
    const bool hasSeatFree      = has("IS_VEHICLE_SEAT_FREE");
    const bool hasMaxPass       = has("GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS");
    const bool hasGettingIn = has("IS_PED_GETTING_INTO_A_VEHICLE");
    const bool hasEntering      = has("GET_VEHICLE_PED_IS_ENTERING") && has("GET_SEAT_PED_IS_TRYING_TO_ENTER");
    const bool hasIsJacking     = has("IS_PED_JACKING");
    const bool hasBeingJacked   = has("IS_PED_BEING_JACKED");
    const bool hasGetJackTarget = has("GET_JACK_TARGET");
    const bool hasGetJacker     = has("GET_PEDS_JACKER");
    const bool hasExclusiveDrv  = has("SET_VEHICLE_EXCLUSIVE_DRIVER");
    const bool hasShuffleSeat   = has("TASK_SHUFFLE_TO_NEXT_VEHICLE_SEAT");
    const bool hasBoneIndex     = has("GET_ENTITY_BONE_INDEX_BY_NAME");
    const bool hasBonePos       = has("GET_WORLD_POSITION_OF_ENTITY_BONE");
    const bool canBoardAsPassenger = hasInVeh && hasGetSeat && hasClearTask && hasMaxPass &&
        has("SET_PED_INTO_VEHICLE");
    const auto cancel_vehicle_entry = [hasClearTaskImm](Ref actor) {
        if (hasClearTaskImm) A::CLEAR_PED_TASKS_IMMEDIATELY(actor, true, true);
        else A::CLEAR_PED_TASKS(actor, true, true);
    };
    const bool hasLookBehind    = has("IS_GAMEPLAY_CAM_LOOKING_BEHIND");
    const bool hasIsDead        = has("IS_ENTITY_DEAD");
    const bool hasPedDead       = has("IS_PED_DEAD_OR_DYING");
    const bool hasBeingArrested = has("IS_PED_BEING_ARRESTED");
    const bool hasResurrect     = has("RESURRECT_PED");
    const bool hasRevive        = has("REVIVE_INJURED_PED");
    const bool hasSetHealth     = has("SET_ENTITY_HEALTH");
    const bool hasGetRelGroup   = has("GET_PED_RELATIONSHIP_GROUP_HASH");
    const bool hasSetRelGroup   = has("SET_PED_RELATIONSHIP_GROUP_HASH");
    const bool hasSetRelDef     = has("SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH");
    const bool hasSetRelBetween = has("SET_RELATIONSHIP_BETWEEN_GROUPS");
    CoopDamageRules damageRules(has("SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP"));
    const bool hasSetVisible    = has("SET_ENTITY_VISIBLE");
    const bool hasAimedEntity   = has("GET_ENTITY_PLAYER_IS_FREE_AIMING_AT") && has("IS_ENTITY_A_PED");
    const bool hasHumanPed      = has("IS_PED_HUMAN");
    const bool hasMissionCheck  = has("IS_ENTITY_A_MISSION_ENTITY");
    const bool hasFleeing       = has("IS_PED_FLEEING");
    const bool hasAmbientAnims  = has("SET_PED_CAN_PLAY_AMBIENT_ANIMS");
    const bool hasSecondaryTask = has("CLEAR_PED_SECONDARY_TASK");
    const bool hasGetBlockAI    = has("_GET_BLOCKING_OF_NON_TEMPORARY_EVENTS");
    const bool hasGiveWpnCol    = has("_GIVE_WEAPON_COLLECTION_TO_PED");
    const bool hasHasWeapon     = has("HAS_PED_GOT_WEAPON");
    const bool hasSetWeapon     = has("SET_CURRENT_PED_WEAPON");
    const bool hasGetCurWpn     = has("GET_CURRENT_PED_WEAPON");
    const bool hasWpnEnt        = has("GET_CURRENT_PED_WEAPON_ENTITY_INDEX");
    const bool hasWpnGroup      = has("GET_WEAPONTYPE_GROUP");
    const bool hasMaxClip       = has("GET_MAX_AMMO_IN_CLIP");
    const bool hasReload        = has("MAKE_PED_RELOAD");
    const bool hasShootBullet   = has("SHOOT_SINGLE_BULLET_BETWEEN_COORDS");
    const bool hasShootIgnore   = has("SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY");
    const bool hasHeldWpn       = has("_GET_PED_CURRENT_HELD_WEAPON");
    const bool hasAimWalkTask   = has("TASK_GO_TO_COORD_WHILE_AIMING_AT_COORD");
    const bool hasCombatPed     = has("TASK_COMBAT_PED");
    const bool hasVehAimCoord   = has("TASK_VEHICLE_AIM_AT_COORD");
    const bool hasVehAimPed     = has("TASK_VEHICLE_AIM_AT_PED");
    const bool hasBestWpn       = has("GET_BEST_PED_WEAPON");
    const bool hasVehicleWeapon = has("GET_CURRENT_PED_VEHICLE_WEAPON");
    const bool hasControlPressed = has("IS_CONTROL_PRESSED");
    const bool hasSetAmmoByType = has("SET_PED_AMMO_BY_TYPE");
    const AmmoNatives ammoNatives{has("GET_PED_AMMO_TYPE_FROM_WEAPON") && has("GET_PED_AMMO_BY_TYPE"),
                                  hasSetAmmoByType, has("IS_PED_RELOADING"), has("_SHOOT_TRIGGER_AT_COORDS"),
                                  hasGetCurWpn, hasHeldWpn, has("IS_PED_SHOOTING"),
                                  healthAvailable && has("HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY")};
    api->log(infiniteAmmo ? "story_probe: Infinite Ammo ON" : "story_probe: Infinite Ammo OFF");
    if (!ammoNatives.trigger || !ammoNatives.read)
        api->log("story_probe: finite fire unavailable (trigger or inventory read missing)");
    const bool hasRecAmmo       = has("_GET_AMMO_RECOMMENDED_TYPE_FOR_WEAPON") && has("GET_MAX_AMMO");
    const bool hasRefill        = has("_REFILL_AMMO_IN_CURRENT_PED_WEAPON");
    const bool hasPlayerTarget = has("GET_PLAYER_TARGET_ENTITY");
    const bool hasInteractionTarget = has("GET_PLAYER_INTERACTION_TARGET_ENTITY");
    const bool hasGunCheck = has("IS_WEAPON_A_GUN");
    const bool hasBinocularCheck = has("_IS_WEAPON_BINOCULARS");
    const bool hasFreeAimCheck = has("IS_PLAYER_FREE_AIMING");
    const bool hasSimulatedAim = has("SET_PLAYER_SIMULATE_AIMING");
    PlayerAimPose playerPose;
    PlayerShotOrigin playerOrigin{hasWpnEnt, hasBoneIndex && hasBonePos};
    const bool hasPedShooting   = ammoNatives.shooting;
    const bool hasDisableControl= has("DISABLE_CONTROL_ACTION");
    const bool hasDisableFiring = has("DISABLE_PLAYER_FIRING");
    const bool hasControlNormal = has("GET_CONTROL_NORMAL");
    const bool hasEntitySpeed = has("GET_ENTITY_SPEED");
    const bool hasIsRagdoll     = has("IS_PED_RAGDOLL");
    const bool hasInMelee       = has("IS_PED_IN_MELEE_COMBAT");
    const bool hasInCombat      = has("IS_PED_IN_COMBAT");
    const bool hasApplyForce    = has("APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS");
    const bool hasApplyDmg      = has("APPLY_DAMAGE_TO_PED");
    const bool hasSetCtrlVal    = has("SET_CONTROL_VALUE_NEXT_FRAME");
    const bool hasTargetMode    = has("SET_PLAYER_TARGETING_MODE");
    const bool hasScreenCoord   = has("GET_SCREEN_COORD_FROM_WORLD_COORD");
    const bool hasPickupObjExist= has("DOES_PICKUP_OBJECT_EXIST");
    const bool hasIsAttached    = has("IS_ENTITY_ATTACHED");
    const bool hasDeleteObj     = has("DELETE_OBJECT");
    const bool hasSetMission    = has("SET_ENTITY_AS_MISSION_ENTITY");
    const bool hasNoLongerNeed  = has("SET_ENTITY_AS_NO_LONGER_NEEDED");
    const bool hasGetPersChar   = has("VI_GET_PERSISTENT_CHARACTER");
    const bool hasCreatePers    = has("_CREATE_PERSISTENT_CHARACTER");
    const bool hasPersChar      = (hasGetPersChar || hasCreatePers) && has("_IS_PERSISTENT_CHARACTER_VALID") &&
        has("_FORCE_SPAWN_PERSCHAR") && has("_GET_PERSCHAR_PED_INDEX");
    const bool hasDespawnPers   = has("_FORCE_DESPAWN_PERSCHAR");
    const bool hasGetPersModel  = has("_GET_PERSCHAR_MODEL_NAME");
    const bool hasIsModelPed    = has("IS_MODEL_A_PED");
    const bool hasRequestModel  = has("REQUEST_MODEL");
    const auto resolve_perschar = [&](std::uint32_t hash) -> Ref {
        if (hasGetPersChar) {
            Ref pc = A::VI_GET_PERSISTENT_CHARACTER(hash);
            if (valid(pc) && A::_IS_PERSISTENT_CHARACTER_VALID(pc)) return pc;
        }
        if (hasCreatePers) {
            Ref pc = A::_CREATE_PERSISTENT_CHARACTER(hash);
            if (valid(pc) && A::_IS_PERSISTENT_CHARACTER_VALID(pc)) return pc;
        }
        return Ref{};
    };
    const auto resolve_story_model_key = [&](std::uint32_t hash) -> std::uint64_t {
        std::uint64_t key = 0;
        if (hasGetPersModel && hash != 0) {
            const auto nativeKey = shvi::invoke<std::uint64_t>(shvi::sdk::EngineHash("_GET_PERSCHAR_MODEL_NAME"), hash);
            if (dispatched() && nativeKey != 0) key = nativeKey;
        }
        if (key == 0) {
            if (const auto* def = find_story_skin_def(hash)) key = def->fallbackModel;
        }
        if (key == 0 || is_bare_ambient_body_model(key)) return 0;
        if (hasIsModelPed && !trainer::ModelQuery("IS_MODEL_A_PED", key)) return 0;
        return key;
    };
    const auto warm_model = [&](std::uint64_t modelKey) {
        if (hasRequestModel && modelKey != 0) {
            shvi::invoke<void>(shvi::sdk::EngineHash("REQUEST_MODEL"), modelKey, std::uint64_t{0});
        }
    };

    CoopCamera coopCam;
    coopCam.supported = hasCamCoord && hasGameplayView && api->native_exists(kPublishCoopView);

    const auto apply_clone_relationship = [&](Ref ped, std::uint32_t playerRel) {
        if (playerRel != 0) {
            if (hasSetRelGroup) A::SET_PED_RELATIONSHIP_GROUP_HASH(ped, playerRel);
            if (hasSetRelDef) A::SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(ped, playerRel);
            if (hasSetRelBetween) A::SET_RELATIONSHIP_BETWEEN_GROUPS(0, playerRel, playerRel);
            if (hasRelAffectsWanted) A::SET_RELATIONSHIP_GROUP_AFFECTS_WANTED_LEVEL(playerRel, false);
        }
        damageRules.Apply(ped, playerRel, friendlyFireEnabled);
    };
    const auto player_relationship = [&](Ref curPlayer) -> std::uint32_t {
        return hasGetRelGroup && valid(curPlayer) ? A::GET_PED_RELATIONSHIP_GROUP_HASH(curPlayer) : 0;
    };
    auto lock_clone_ai = [&](Ref ped, Ref curPlayer, bool ambientPed = false) {
        // Disconnect borrowed city NPCs from the ambient population/traffic AI so they never
        // wander off, drive away on their own, or bail out of the protagonist's vehicle.
        if (ambientPed && hasSetMission && hasMissionCheck && !A::IS_ENTITY_A_MISSION_ENTITY(ped) &&
            dispatched() && has("VI_COOP_REQUEST_PED_REMOVAL_CONTEXT") &&
            shvi::invoke<std::int32_t>(shvi_engine_hash("VI_COOP_REQUEST_PED_REMOVAL_CONTEXT"))) {
            A::SET_ENTITY_AS_MISSION_ENTITY(ped, true, false);
        }
        if (hasBlockAI) A::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(ped, true);
        if (hasKeepTask) A::SET_PED_KEEP_TASK(ped, true);
        if (hasAmbientAnims) A::SET_PED_CAN_PLAY_AMBIENT_ANIMS(ped, false);
        const auto playerRel = player_relationship(curPlayer);
        apply_clone_relationship(ped, playerRel);
        damageRules.ApplyProtagonist(curPlayer, playerRel, friendlyFireEnabled);
    };

    const auto clear_npc_behavior = [&](Ref ped) {
        if (hasAmbientAnims) A::SET_PED_CAN_PLAY_AMBIENT_ANIMS(ped, false);
        if (hasClearTask) A::CLEAR_PED_TASKS(ped, true, true);
        if (hasSecondaryTask) A::CLEAR_PED_SECONDARY_TASK(ped);
    };

    const bool hasDefaultGroup = has("GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH");
    const RemovalSupport cleanupSupport{
        has("VI_COOP_REQUEST_PED_REMOVAL_CONTEXT"), hasMissionCheck, has("DOES_ENTITY_BELONG_TO_THIS_SCRIPT"),
        hasSetMission, hasDespawnPers && hasPersChar, hasNoLongerNeed, hasKeepTask, hasClearTask,
        hasSecondaryTask, hasGetRelGroup && hasSetRelGroup, hasDefaultGroup && hasSetRelDef,
        hasGetBlockAI && hasBlockAI, hasAmbientAnims};

    Ref player{};
    while (!valid(player = A::PLAYER_PED_ID()) || !A::IS_PLAYER_PLAYING(A::GET_PLAYER_INDEX()) ||
           (hasGameplayView && !A::IS_GAMEPLAY_CAM_RENDERING()) ||
           (hasScreenFade && !A::IS_SCREEN_FADED_IN())) {
        api->script_wait(250);
    }
    api->log("story_probe: gameplay visible, waiting for deliberate clone creation");

    XInputLoader xinput;
    xinput.init();
    if (xinput.getState) {
        XInputState probeSt[4]{};
        char xmsg[128];
        std::snprintf(xmsg, sizeof(xmsg), "story_probe: XInput ready (slots: 0=%d 1=%d 2=%d 3=%d)",
                      xinput.poll(0, probeSt[0]) ? 1 : 0, xinput.poll(1, probeSt[1]) ? 1 : 0,
                      xinput.poll(2, probeSt[2]) ? 1 : 0, xinput.poll(3, probeSt[3]) ? 1 : 0);
        api->log(xmsg);
    } else {
        api->log("story_probe: XInput unavailable");
    }

    WinMmLoader winmm;
    winmm.init();
    WinMmPadInfo winmmPads[kMaxWinMmPads]{};
    int winmmCount = winmm.scan(winmmPads);
    {
        char wmsg[160];
        std::snprintf(wmsg, sizeof(wmsg), "story_probe: WinMM pads detected=%d (0=%s 1=%s 2=%s 3=%s)",
                      winmmCount,
                      winmmPads[0].connected ? device_name(InputDevice::Joy0, winmmPads) : "none",
                      winmmPads[1].connected ? device_name(InputDevice::Joy1, winmmPads) : "none",
                      winmmPads[2].connected ? device_name(InputDevice::Joy2, winmmPads) : "none",
                      winmmPads[3].connected ? device_name(InputDevice::Joy3, winmmPads) : "none");
        api->log(wmsg);
    }
    std::uint64_t lastWinMmScanMs = now_ms();

    std::vector<PendingSpawn> pendingSpawns;
    std::vector<PendingCharacterSwap> pendingSwaps;
    std::vector<CloneSlot> clones;
    std::vector<CloneSlot> corpses;
    std::array<ClonePreferences, kMaxClones> slotPreferences{};
    std::array<bool, kMaxClones> spawnFailed{};
    coop_input::Bridge inputBridge;
    coop_input::Snapshot hostInput;
    InputDevice protagonistDevice = InputDevice::None; // Automatic
    InputDevice retainedProtagonistDevice = InputDevice::None;
    bool inputPreferencesLoaded = false;
    const MoveMode mode = hasWalkTask ? MoveMode::Anim : MoveMode::Direct;
    const auto find_pending_clone = [&](std::size_t slotId) {
        return std::find_if(pendingSpawns.begin(), pendingSpawns.end(), [slotId](const PendingSpawn& spawn) {
            return spawn.slotId == slotId;
        });
    };
    const auto find_pending_swap = [&](std::size_t slotId) {
        return std::find_if(pendingSwaps.begin(), pendingSwaps.end(), [slotId](const PendingCharacterSwap& swap) {
            return swap.slotId == slotId;
        });
    };
    const auto release_stalled_perschar = [&](const PendingCharacterSwap& swap) {
        if (swap.mode == CharacterSwapMode::PersChar && swap.persCharForced && hasDespawnPers &&
            valid(swap.persChar) && A::_IS_PERSISTENT_CHARACTER_VALID(swap.persChar)) {
            A::_FORCE_DESPAWN_PERSCHAR(swap.persChar);
        }
    };
    const auto cancel_slot_swap = [&](std::size_t slotId) {
        for (auto it = pendingSwaps.begin(); it != pendingSwaps.end();) {
            if (it->slotId == slotId) {
                release_stalled_perschar(*it);
                it = pendingSwaps.erase(it);
            } else {
                ++it;
            }
        }
    };
    const auto cancel_all_swaps = [&]() {
        for (const auto& swap : pendingSwaps) release_stalled_perschar(swap);
        pendingSwaps.clear();
    };
    const auto request_create = [&](std::size_t slotId) {
        if (slotId >= kMaxClones || cleaning(slotId) || find_active_clone(clones, slotId) != clones.end() ||
            find_active_clone(corpses, slotId) != corpses.end() ||
            find_pending_clone(slotId) != pendingSpawns.end()) return false;
        PendingSpawn spawn{};
        spawn.slotId = slotId;
        pendingSpawns.push_back(std::move(spawn));
        spawnFailed[slotId] = false;
        return true;
    };

    std::uint64_t lastAiLockMs = 0;
    auto lastTickClock = std::chrono::steady_clock::now();
    int idleCamPokeCounterPulse = 0;
    int idleCamSuppressTicks = 0;
    bool prevJump[static_cast<int>(InputDevice::Count)]{};
    bool prevVehToggle[static_cast<int>(InputDevice::Count)]{};
    bool prevWeaponCycle[static_cast<int>(InputDevice::Count)]{};
    bool prevInteract[static_cast<int>(InputDevice::Count)]{};
    CloneKeyboardEdges cloneKeys;
    PassengerEntry passengerEntry;
    PassengerBoarding boarding;
    PassengerWatch passengerWatch;
    ExclusiveDriverGuard exclusiveDriver(hasExclusiveDrv);
    if (!hasExclusiveDrv) api->log("story_probe: SET_VEHICLE_EXCLUSIVE_DRIVER unavailable");
    bool prevProtPassengerAccel = false;
    Ref p1ShuffleVeh{};
    std::uint64_t p1ShuffleUntilMs = 0;
    const bool legacyDemo = g_demoEnabled && !menuAvailable;
    struct AppearanceRequest {
        std::size_t slot;
        Ref recipient;
        bool aimed;
        int candidateIndex = 0;
        Ref highlightedNpc{};
        bool immediate = false;
    };
    bool borrowingEnabled = true;
    bool clonePickupsEnabled = true;
    bool sharePickupsEnabled = true;
    bool autoProtUsesKeyboard = false;
    RespawnRecovery recovery;
    GamepadMenuPoller padMenu;
    ProtagonistCombatState protCombat{};
    coop_phone::CameraPolicy phoneCameraPolicy;
    Ref chaseVehicle{};
    std::optional<VehicleChasePose> chasePose;
    Vec3 previousChasePosition{};
    std::uint64_t previousChaseMs = 0;
    bool chasePublished = false;
    const auto set_phone_overlay = [&](bool active) {
        if (hasPhoneOverlayMode) shvi::invoke<void>(kPhoneOverlayMode, std::int32_t{active});
    };
    struct CloneHealthSample { Ref actor{}; int health = 0; };
    std::array<CloneHealthSample, 3> cloneHealthSamples{};
    std::uint64_t suppressCrimeUntil = 0;
    std::uint64_t pendingTeamWeaponSyncAtMs = 0;
    std::uint64_t lastIdleCamPokeMs = 0;
    std::optional<AppearanceRequest> appearanceRequest;
    std::string appearanceMessage;
    KeyEdge appearanceConfirm{shvi::ui::vk::Return};
    KeyEdge appearanceCancel{shvi::ui::vk::Back};
    KeyEdge appearancePrev{shvi::ui::vk::Left};
    KeyEdge appearanceNext{shvi::ui::vk::Right};
    std::array<KeyEdge, 4> menuKeys{{
        {shvi::ui::vk::Up}, {shvi::ui::vk::Down}, {shvi::ui::vk::Return}, {shvi::ui::vk::Back}
    }};
    const auto is_already_tracked = [&](Ref ped) {
        const auto matches = [ped](const CloneSlot& c) { return same(c.actor, ped); };
        return detaching(ped) || std::any_of(clones.begin(), clones.end(), matches) ||
            std::any_of(corpses.begin(), corpses.end(), matches);
    };

    update_hud_ready(clones, false, winmmPads);

    if (coopCam.supported) api->log(g_keyboardRegistered ? "story_probe: Ctrl+6 ready (window keyboard events)"
                                                        : "story_probe: Ctrl+6 ready (keyboard polling)");

    while (true) {
        api->script_wait((!removals.empty() || !pendingSpawns.empty() || !pendingSwaps.empty() || !clones.empty() ||
                          (autoReviveClones && !corpses.empty()) || coopCam.active || menu.IsOpen()) ? 0 : 30);

        const auto tickClock = std::chrono::steady_clock::now();
        std::uint64_t tNow = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(tickClock.time_since_epoch()).count());
        float dt = std::chrono::duration<float>(tickClock - lastTickClock).count();
        lastTickClock = tickClock;
        if (hasFrameTime) {
            const float engineDt = A::GET_FRAME_TIME();
            if (dispatched() && std::isfinite(engineDt) && engineDt >= 0.001f && engineDt <= 0.1f) {
                dt = engineDt;
            }
        }
        if (dt > 0.1f) dt = 0.1f;
        if (dt < 0.004f) dt = 0.004f;

        player = A::PLAYER_PED_ID();
        const auto player_foot_tasks_available = [&] {
            return valid(player) && !boarding.pending() &&
                (!hasInVeh || !A::IS_PED_IN_ANY_VEHICLE(player, false, false, true)) &&
                (!hasGettingIn || !A::IS_PED_GETTING_INTO_A_VEHICLE(player)) &&
                !valid(get_vehicle_approach(player, hasEntering).vehicle);
        };
        const bool playing = valid(player) && A::IS_PLAYER_PLAYING(A::GET_PLAYER_INDEX());
        auto step = RespawnRecovery::Step::Normal;
        if (!removals.empty() || !clones.empty() || !corpses.empty() || coopCam.selected) {
            const bool available = playing && (!hasScreenFade || A::IS_SCREEN_FADED_IN()) &&
                !ped_is_dead(player, hasIsDead, hasPedDead) &&
                (!hasBeingArrested || !A::IS_PED_BEING_ARRESTED(player));
            const bool pending = recovery.pending;
            step = recovery.update(available, available ? A::GET_ENTITY_COORDS(player, true) : Vec3{},
                                   !hasGameplayView || (available && A::IS_GAMEPLAY_CAM_RENDERING()), tNow);
            if (!pending && recovery.pending) {
                api->log("story_probe: waiting for gameplay after protagonist transition");
                coopCam.hasPose = false;
                protCombat = {};
            }
        } else {
            recovery = {};
        }
        const bool autoRespawnBring = step == RespawnRecovery::Step::Reunite && !clones.empty();
        if (!playing || step == RespawnRecovery::Step::Waiting) {
            indicators = {};
            playerPose.update(false);
            passengerEntry.redirect(false);
            passengerEntry.take_request();
            passengerWatch = {};
            exclusiveDriver.release_all();
            prevProtPassengerAccel = false;
            p1ShuffleVeh = {};
            p1ShuffleUntilMs = 0;
            menu.SetOpen(false);
            publish_menu_open(false);
            appearanceRequest.reset();
            g_appearancePromptOpen.store(false);
            clear_appearance_key_events();
            cancel_all_swaps();
            inputBridge.SetRoute(coop_input::Route::Legacy);
            inputBridge.SetCameraRoute(coop_input::Route::Legacy);
            inputBridge.SetPassengerCombat(false);
            if (g_demoTarget) set_demo_target(0);
            boarding = {};
            if (coopCam.active) coopCam.disable();
            if (chasePublished) release_coop_view();
            chasePublished = false;
            chaseVehicle = {};
            chasePose.reset();
            previousChaseMs = 0;
            coopCam.pausedForVehicle = false;
            coopCam.pausedForPhone = false;
            phoneCameraPolicy = {};
            set_phone_overlay(false);
            coopCam.nextAttemptMs = 0;
            cloneHealthSamples = {};
            suppressCrimeUntil = 0;
            continue;
        }

        if (!g_keyboardRegistered) poll_hotkeys();

        if (hasSuppressCrime && friendlyFireEnabled && (!clones.empty() || tNow < suppressCrimeUntil)) {
            constexpr float kCloseCombatRadiusSq = 4.0f * 4.0f;
            constexpr std::uint64_t kCrimeGraceMs = 600;
            const auto position = A::GET_ENTITY_COORDS(player, true);
            const auto meleeTarget = hasMeleeTarget ? A::GET_MELEE_TARGET_FOR_PED(player) : Ref{};
            const bool inMelee = hasInMelee && A::IS_PED_IN_MELEE_COMBAT(player);
            auto previousHealth = cloneHealthSamples;
            cloneHealthSamples = {};
            for (const auto& clone : clones) {
                if (!valid(clone.actor) || !A::DOES_ENTITY_EXIST(clone.actor)) continue;
                const auto clonePos = A::GET_ENTITY_COORDS(clone.actor, true);
                const bool nearby = finite(position) && finite(clonePos) &&
                    dist_sq(position, clonePos) <= kCloseCombatRadiusSq;
                if (nearby && (same(meleeTarget, clone.actor) ||
                    (inMelee && hasPedInCombat && A::IS_PED_IN_COMBAT(player, clone.actor)))) {
                    suppressCrimeUntil = tNow + kCrimeGraceMs;
                }
                if (hasEntityHealth) {
                    const int health = A::GET_ENTITY_HEALTH(clone.actor);
                    const auto& previous = previousHealth[clone.slotId];
                    if (nearby && same(previous.actor, clone.actor) && health < previous.health)
                        suppressCrimeUntil = tNow + kCrimeGraceMs;
                    cloneHealthSamples[clone.slotId] = {clone.actor, health};
                }
            }
            if (tNow < suppressCrimeUntil) A::SUPPRESS_CRIME_THIS_FRAME(player, 0u, 0, 0, 0);
        } else {
            cloneHealthSamples = {};
            suppressCrimeUntil = 0;
        }

        const std::size_t previousBodies = corpses.size();
        const bool hadLiveClones = !clones.empty();
        move_dead_clones(clones, corpses, tNow, hasIsDead, hasPedDead);
        for (std::size_t i = previousBodies; i < corpses.size(); ++i) {
            damageRules.Release(corpses[i].actor);
            exclusiveDriver.release_driver(corpses[i].actor);
            if (g_demoTarget == corpses[i].slotId + 1) set_demo_target(0);
            char msg[96];
            std::snprintf(msg, sizeof(msg), "%s died", coop_menu::slot_tag(corpses[i].slotId));
            set_status(msg);
            api->log(msg);
        }
        if (previousBodies != corpses.size()) {
            if (clones.empty()) damageRules.ApplyProtagonist({}, 0, friendlyFireEnabled);
            if (hadLiveClones && clones.empty()) {
                boarding = {};
                exclusiveDriver.release_all();
                pendingTeamWeaponSyncAtMs = 0;
                restore_solo(player, hasClearTask && player_foot_tasks_available(), playerPose, protCombat,
                             passengerEntry, coopCam, indicators, reticles);
            }
            update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
        }

        XInputState padStates[4]{};
        bool padConnected[4]{false, false, false, false};
        const bool hostRouting = inputBridge.Read(hostInput);
        const bool testingEnabled = hostRouting || g_demoEnabled;
        if (hostRouting) {
            if (!inputPreferencesLoaded) {
                read_input_preferences(protagonistDevice, slotPreferences);
                inputPreferencesLoaded = true;
                api->log("story_probe: shared LARP input ready");
            }
            for (std::size_t slot = 0; slot < kControllerSlots.size(); ++slot) {
                padConnected[slot] = (hostInput.connected & (1u << slot)) != 0;
                padStates[slot].Gamepad = host_gamepad(hostInput.pads[slot]);
            }
            for (auto& pad : winmmPads) pad = {};
        } else {
            for (std::uint32_t s = 0; s < 4; ++s) padConnected[s] = xinput.poll(s, padStates[s]);
            if (tNow - lastWinMmScanMs >= 2000) {
                lastWinMmScanMs = tNow;
                winmm.scan(winmmPads);
            } else {
                winmm.poll_all(winmmPads);
            }
        }
        const auto reserved_for_clone = [&](InputDevice device) {
            return std::any_of(slotPreferences.begin(), slotPreferences.end(), [&](const auto& slot) {
                return !slot.autoAssignDevice && slot.device == device;
            });
        };
        const auto resolve_protagonist = [&] {
            if (hostRouting) {
                if (protagonistDevice != InputDevice::None) return protagonistDevice;
                if (retainedProtagonistDevice != InputDevice::None) {
                    if (!reserved_for_clone(retainedProtagonistDevice) &&
                        is_device_available(retainedProtagonistDevice, padConnected, winmmPads)) {
                        return retainedProtagonistDevice;
                    }
                    retainedProtagonistDevice = InputDevice::None;
                }
                for (const auto device : kControllerSlots) {
                    if (!reserved_for_clone(device) && is_device_available(device, padConnected, winmmPads)) return device;
                }
                return reserved_for_clone(InputDevice::Keyboard) ? InputDevice::None : InputDevice::Keyboard;
            }
            for (const auto device : {InputDevice::Pad0, InputDevice::Joy0, InputDevice::Pad1,
                                      InputDevice::Pad2, InputDevice::Pad3}) {
                if (is_device_available(device, padConnected, winmmPads)) return device;
            }
            return InputDevice::None;
        };
        auto primaryPad = resolve_protagonist();
        const auto has_main_device = [&] {
            return primaryPad != InputDevice::None && (primaryPad != InputDevice::Keyboard || hostRouting) &&
                is_device_available(primaryPad, padConnected, winmmPads);
        };
        if (!legacyDemo) {
            bool changed = false;
            for (auto& clone : clones) {
                if (clone.device == primaryPad || !is_device_available(clone.device, padConnected, winmmPads)) {
                    changed |= clone.device != InputDevice::None;
                    clone.device = InputDevice::None;
                }
            }
            for (auto& clone : clones) {
                if (clone.device != InputDevice::None) continue;
                const auto& preference = slotPreferences[clone.slotId];
                if (preference.autoAssignDevice) {
                    clone.device = pick_default_device(clones, padConnected, winmmPads, primaryPad, slotPreferences);
                } else if (preference.device != primaryPad && is_device_available(preference.device, padConnected, winmmPads) &&
                           !device_in_use(clones, preference.device)) {
                    clone.device = preference.device;
                }
                changed |= clone.device != InputDevice::None;
            }
            if (changed) update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
        }

        const auto can_assign = [&](std::size_t slot, InputDevice device) {
            return can_assign_device(slot, device, clones, slotPreferences, padConnected, winmmPads, primaryPad);
        };
        const auto assign_device = [&](std::size_t slot, InputDevice device, bool automatic) {
            if (!set_clone_preference(slotPreferences, slot, {device, automatic}, protagonistDevice, hostRouting)) {
                set_status("The device assignment could not be saved");
            }
            const auto actor = find_active_clone(clones, slot);
            if (actor == clones.end()) return;
            actor->device = device;
            actor->lastTaskHdgRad = -10.0f;
            if (device != InputDevice::None) {
                const auto id = static_cast<int>(device);
                prevJump[id] = prevVehToggle[id] = prevWeaponCycle[id] = true;
            }
        };
        const auto free_device = [&](std::size_t slot) {
            if (!slotPreferences[slot].autoAssignDevice) {
                const auto freedDevice = slotPreferences[slot].device;
                if (!set_clone_preference(slotPreferences, slot, {}, protagonistDevice, inputPreferencesLoaded)) {
                    api->log("story_probe: could not save the freed clone device");
                }
                // Releasing an earlier controller must not reroute an active protagonist.
                if (hostRouting && protagonistDevice == InputDevice::None &&
                    primaryPad != InputDevice::None && freedDevice != primaryPad &&
                    resolve_protagonist() == freedDevice) {
                    retainedProtagonistDevice = primaryPad;
                }
            }
        };
        const auto detach = [&](const CloneSlot& c) {
            damageRules.Release(c.actor);
            exclusiveDriver.release_driver(c.actor);
            if (same(protCombat.aimLock, c.actor)) protCombat.aimLock = {};
            for (auto& ally : clones) {
                if (same(ally.lastAimLock, c.actor)) ally.lastAimLock = {};
            }
            if (appearanceRequest && same(appearanceRequest->recipient, c.actor)) appearanceRequest.reset();
            cancel_slot_swap(c.slotId);
            if (same(boarding.driver, c.actor)) boarding = {};
            indicators = {};
            reticles.clear();
            loggedPlayers = -1;
        };
        const auto erase_clone = [&](std::vector<CloneSlot>& slots, auto selected) {
            const bool hadClones = !clones.empty();
            if (g_demoTarget == selected->slotId + 1) set_demo_target(0);
            detach(*selected);
            const auto next = slots.erase(selected);
            if (hadClones && clones.empty()) {
                damageRules.ApplyProtagonist({}, 0, friendlyFireEnabled);
                pendingTeamWeaponSyncAtMs = 0;
                boarding = {};
                exclusiveDriver.release_all();
                restore_solo(player, hasClearTask && player_foot_tasks_available(), playerPose, protCombat,
                             passengerEntry, coopCam, indicators, reticles);
            }
            update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
            return next;
        };

        const auto process_removal = [&](auto it) {
            return advance_cleanup(it, player, cleanupSupport, tNow, free_device, request_create);
        };
        for (auto it = removals.begin(); it != removals.end();) it = process_removal(it);
        prune_missing_clones(player, clones, corpses, pendingSpawns, erase_clone, free_device);
        if (g_demoTarget && (!has_main_device() ||
            find_active_clone(clones, g_demoTarget - 1) == clones.end())) {
            set_demo_target(0);
            update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
        }

        const auto begin_cleanup = [&](const CloneSlot& c, Cleanup action) {
            removals.emplace_back(c, action, tNow);
            log_removal(removals.back(), "start", tNow);
        };
        const auto replace_actor = [&](CloneSlot& current, CloneSlot replacement) {
            begin_cleanup(current, Cleanup::Replace);
            detach(current);
            current = std::move(replacement);
            process_removal(std::prev(removals.end()));
        };
        const auto request_remove = [&](std::size_t slotId, Cleanup action = Cleanup::Remove) {
            const auto pending = find_active_clone(removals, slotId);
            if (pending != removals.end()) {
                if (pending->removalFailed) {
                    pending->start(tNow);
                    log_removal(*pending, "retry", tNow);
                    process_removal(pending);
                }
                return;
            }
            auto* slots = &clones;
            auto selected = find_active_clone(*slots, slotId);
            if (selected == slots->end()) {
                slots = &corpses;
                selected = find_active_clone(*slots, slotId);
            }
            if (selected == slots->end()) return;
            begin_cleanup(*selected, action);
            erase_clone(*slots, selected);
            process_removal(std::prev(removals.end()));
            if (cleaning(slotId)) set_status("Removing player...");
        };

        const auto revive_clone = [&](std::size_t slotId, bool automatic) {
            const auto selected = find_active_clone(corpses, slotId);
            if (selected == corpses.end() || detaching(selected->actor) ||
                !A::DOES_ENTITY_EXIST(selected->actor)) return;
            if (tNow < recovery.reviveAt || ped_is_dead(player, hasIsDead, hasPedDead) ||
                (hasBeingArrested && A::IS_PED_BEING_ARRESTED(player) != 0) ||
                (hasScreenFade && !A::IS_SCREEN_FADED_IN())) {
                if (!automatic) set_status("Wait until the protagonist recovers to revive a player");
                return;
            }
            auto& c = *selected;
            if (ped_is_dead(c.actor, hasIsDead, hasPedDead)) {
                if (tNow < c.nextReviveAttemptMs) return;
                c.nextReviveAttemptMs = tNow + 1000;
                if (hasResurrect) A::RESURRECT_PED(c.actor);
                else if (hasRevive) A::REVIVE_INJURED_PED(c.actor);
                if (hasSetHealth) A::SET_ENTITY_HEALTH(c.actor, 200, Ref{}, false, false);
                if (ped_is_dead(c.actor, hasIsDead, hasPedDead)) {
                    if (!automatic) set_status("Waiting for the game to revive the player");
                    return;
                }
            }
            if (hasClearTask) A::CLEAR_PED_TASKS(c.actor, false, false);
            const Vec3 respawnPos = spot_near_player(player, hasForward, static_cast<int>(slotId));
            if (finite(respawnPos)) teleport_ped_safe(c.actor, respawnPos);
            lock_clone_ai(c.actor, player, c.usesNpcAppearance);
            c.deadSinceMs = 0;
            c.pendingShot = {};
            c.clipWeapon = 0;
            c.reloadUntilMs = 0;
            c.nextReviveAttemptMs = 0;
            c.reviveGraceUntilMs = tNow + 1000;
            c.device = InputDevice::None;
            c.wasMoving = false;
            c.wasInVeh = false;
            c.wasAiming = false;
            c.footAimTask = {};
            c.passengerAimTask = {};
            c.meleeTaskIssued = false;
            c.underCloseAttack = false;
            c.lastAimLock = {};
            c.lastTaskHdgRad = -10.0f;
            c.leavePendingUntilMs = 0;
            c.lastDriveAction = -1;
            c.assignedVeh = {};
            c.assignedVehUntilMs = 0;
            clear_clone_veh_target(c);
            const bool hadClones = !clones.empty();
            clones.push_back(std::move(c));
            corpses.erase(selected);
            coopCam.update_clone_session(hadClones, true);
            update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
            char msg[96];
            std::snprintf(msg, sizeof(msg), "%s revived %s", coop_menu::slot_tag(slotId), automatic ? "automatically" : "manually");
            api->log(msg);
            set_status(msg);
        };
        for (std::size_t slot = 0; slot < kMaxClones && !corpses.empty(); ++slot) {
            const auto corpse = find_active_clone(corpses, slot);
            if (corpse == corpses.end()) continue;
            const bool finishing = corpse->nextReviveAttemptMs && !ped_is_dead(corpse->actor, hasIsDead, hasPedDead);
            if (finishing || auto_revive_due(*corpse, autoReviveClones, tNow)) {
                revive_clone(slot, autoReviveClones);
            }
        }

        const GamepadMenuEvents padMenuEv = padMenu.poll(padStates, padConnected, winmmPads, tNow, true, menuShortcut);
        if (padMenuEv.toggleCamera) g_reqToggleCam.store(true);
        const bool toggleMenu = g_reqToggleMenu.exchange(false) || padMenuEv.toggleMenu;
        if (toggleMenu) {
            appearanceRequest.reset();
            g_appearancePromptOpen.store(false);
            clear_appearance_key_events();
        }
        bool appearanceOpenedThisTick = false;
        const bool wantsMenu = toggleMenu || menu.IsOpen();
        if (wantsMenu && (!menuAvailable || !menu_can_draw(menu, hasOverlayStatus))) {
            set_status("Co-op menu requires the ScriptHook overlay");
            api->log("story_probe: overlay unavailable, ignoring menu input");
            if (g_demoTarget) set_demo_target(0);
        } else if (wantsMenu) {
            const auto device_label = [&](InputDevice device) -> std::string {
                if (device == InputDevice::None) return "Unassigned";
                if (device == InputDevice::Keyboard) return "Keyboard";
                if (hostRouting) {
                    const auto slot = std::find(kControllerSlots.begin(), kControllerSlots.end(), device);
                    if (slot != kControllerSlots.end()) {
                        return "Controller " + std::to_string(slot - kControllerSlots.begin() + 1);
                    }
                }
                const int id = static_cast<int>(device);
                const int number = device == InputDevice::Pad0 ? 1 :
                    (device >= InputDevice::Joy0 && device <= InputDevice::Joy3)
                    ? id - static_cast<int>(InputDevice::Joy0) + 1 : id;
                char label[48];
                std::snprintf(label, sizeof(label), "Controller %d (%s)", number, device_name(device, winmmPads));
                return label;
            };
            const auto build_view = [&] {
                coop_menu::View view{};
                view.protagonist = hostRouting ? device_label(primaryPad) :
                    primaryPad == InputDevice::None ? "LARP input" : device_label(primaryPad);
                if (hostRouting) {
                    if (protagonistDevice == InputDevice::None) view.protagonist = "Auto - " + view.protagonist;
                    else if (!is_device_available(primaryPad, padConnected, winmmPads)) view.protagonist += " - disconnected";
                    view.protagonistDevices.push_back({static_cast<int>(InputDevice::None), "Automatic", true});
                    for (const auto device : {InputDevice::Keyboard, InputDevice::Pad0,
                                              InputDevice::Pad1, InputDevice::Pad2, InputDevice::Pad3}) {
                        if (!is_device_available(device, padConnected, winmmPads)) continue;
                        const bool reserved = reserved_for_clone(device);
                        view.protagonistDevices.push_back({static_cast<int>(device),
                            device_label(device) + (reserved ? " - assigned to a clone" : ""), !reserved});
                    }
                }
                view.hasClones = !clones.empty();
                view.cameraAvailable = coopCam.supported;
                view.cameraSelected = coopCam.selected;
                view.phoneCameraMode = phoneCameraMode;
                view.menuShortcut = menuShortcut;
                view.borrowingEnabled = borrowingEnabled;
                view.aimAvailable = hasAimedEntity;
                view.clonePickupsEnabled = clonePickupsEnabled;
                view.sharePickupsEnabled = sharePickupsEnabled;
                view.healthBars = healthBars;
                view.ammoDisplay = ammoDisplay;
                view.infiniteAmmo = infiniteAmmo;
                view.classicWalk = classicWalk;
                view.friendlyFireEnabled = friendlyFireEnabled;
                view.autoReviveClones = autoReviveClones;
                view.testingEnabled = testingEnabled;
                view.testingAvailable = view.testingEnabled && has_main_device() && view.hasClones;
                view.testingTargetIndex = g_demoTarget;
                view.testingTarget = coop_menu::kPlayerTags.at(g_demoTarget);
                static std::vector<coop_menu::CharacterChoice> cachedStorySkins;
                static std::uint64_t cachedStorySkinsMs = 0;
                if (cachedStorySkins.empty() || tNow - cachedStorySkinsMs >= 10000) {
                    cachedStorySkinsMs = tNow;
                    cachedStorySkins.clear();
                    cachedStorySkins.push_back({0u, "Default (Match P1)"});
                    for (const auto& def : kStorySkins) {
                        bool available = resolve_story_model_key(def.hash) != 0;
                        if (!available && hasPersChar) {
                            const Ref pc = resolve_perschar(def.hash);
                            if (valid(pc)) {
                                const Ref existingPed = A::_GET_PERSCHAR_PED_INDEX(pc);
                                available = !valid(existingPed) || !same(existingPed, player);
                            }
                        }
                        if (available) {
                            cachedStorySkins.push_back({def.hash, def.name});
                        }
                    }
                }
                for (std::size_t slot = 0; slot < view.clones.size(); ++slot) {
                    auto& row = view.clones[slot];
                    const auto actor = find_active_clone(clones, slot);
                    const auto corpse = find_active_clone(corpses, slot);
                    const auto pending = find_active_clone(removals, slot);
                    if (pending != removals.end()) {
                        row.state = coop_menu::SlotState::Removing;
                        row.removalFailed = pending->removalFailed;
                        row.retiringAppearance = pending->action == Cleanup::Replace;
                    } else if (actor != clones.end()) {
                        row.state = coop_menu::SlotState::Active;
                    } else if (corpse != corpses.end()) {
                        row.state = coop_menu::SlotState::Dead;
                    } else if (auto spawn = find_pending_clone(slot); spawn != pendingSpawns.end()) {
                        row.state = spawn->state();
                    } else if (spawnFailed[slot]) {
                        row.state = coop_menu::SlotState::Failed;
                    }
                    if (row.state == coop_menu::SlotState::Active) {
                        row.weapon = weapon_display_name(clone_effective_weapon(*actor, hasGetCurWpn, hasHeldWpn));
                        row.weapons = build_clone_weapon_choices(*actor, player, hasHasWeapon, hasGetCurWpn, hasBestWpn, hasHeldWpn);
                        row.character = find_pending_swap(slot) != pendingSwaps.end()
                            ? "Swapping..."
                            : (actor->usesNpcAppearance ? "NPC" : actor->characterName);
                        row.characters = cachedStorySkins;
                    }
                    const auto& preference = slotPreferences[slot];
                    if (preference.autoAssignDevice) {
                        row.assignment = actor != clones.end() ? device_label(actor->device) : "Automatic";
                    } else {
                        row.assignment = device_label(preference.device);
                        if (!is_device_available(preference.device, padConnected, winmmPads)) row.assignment += " - disconnected";
                    }
                    row.devices.push_back({-1, "Automatic", true});
                    for (const auto device : {InputDevice::Keyboard, InputDevice::Pad0, InputDevice::Pad1,
                        InputDevice::Pad2, InputDevice::Pad3, InputDevice::Joy0, InputDevice::Joy1,
                        InputDevice::Joy2, InputDevice::Joy3}) {
                        if (!is_device_available(device, padConnected, winmmPads)) continue;
                        const bool available = can_assign(slot, device);
                        auto label = device_label(device);
                        if (!available) label += device == primaryPad ? " - P1" : " - in use";
                        row.devices.push_back({static_cast<int>(device), std::move(label), available});
                    }
                    row.devices.push_back({static_cast<int>(InputDevice::None), "Unassigned", true});
                }
                return view;
            };
            const auto apply_menu_action = [&](shvi::ui::Action action) {
                const auto command = menu.Handle(action);
                if (!command) return;
                switch (command->operation) {
                    case coop_menu::Operation::Create:
                        if (request_create(command->slot)) set_status((std::string("Creating ") + coop_menu::slot_tag(command->slot) + "...").c_str());
                        break;
                    case coop_menu::Operation::RetryCleanup:
                        if (cleaning(command->slot)) request_remove(command->slot);
                        break;
                    case coop_menu::Operation::Remove:
                        if (!cleaning(command->slot)) request_remove(command->slot);
                        break;
                    case coop_menu::Operation::Revive:
                        revive_clone(command->slot, false);
                        break;
                    case coop_menu::Operation::Assign: {
                        if (cleaning(command->slot)) break;
                        const bool automatic = command->device == -1;
                        const auto device = automatic ? InputDevice::None : static_cast<InputDevice>(command->device);
                        if (!can_assign(command->slot, device)) break;
                        assign_device(command->slot, device, automatic);
                        menu.Handle(shvi::ui::Action::Back);
                        break;
                    }
                    case coop_menu::Operation::AssignProtagonist: {
                        const auto device = static_cast<InputDevice>(command->device);
                        if (!hostRouting || (device != InputDevice::None &&
                            (reserved_for_clone(device) || !is_device_available(device, padConnected, winmmPads)))) break;
                        protagonistDevice = device;
                        if (!save_input_preferences(protagonistDevice, slotPreferences)) {
                            set_status("The device assignment could not be saved");
                        }
                        if (g_demoTarget) set_demo_target(0);
                        retainedProtagonistDevice = InputDevice::None;
                        primaryPad = resolve_protagonist();
                        for (auto& actor : clones) {
                            if (actor.device != primaryPad) continue;
                            actor.device = InputDevice::None;
                            actor.lastTaskHdgRad = -10.0f;
                        }
                        menu.Handle(shvi::ui::Action::Back);
                        break;
                    }
                    case coop_menu::Operation::Reunite:
                        g_reqBring.store(true);
                        break;
                    case coop_menu::Operation::Camera:
                        g_reqToggleCam.store(true);
                        break;
                    case coop_menu::Operation::CycleMenuShortcut:
                        menuShortcut = coop_shortcuts::next(menuShortcut);
                        if (!save_coop_setting(coopIni, coop_shortcuts::setting, coop_shortcuts::preset(menuShortcut).key))
                            set_status("Menu shortcut changed, save failed");
                        break;
                    case coop_menu::Operation::CyclePhoneCamera:
                        phoneCameraMode = coop_phone::next(phoneCameraMode);
                        if (!save_coop_setting(coopIni, coop_phone::setting,
                                               coop_phone::keys[static_cast<unsigned>(phoneCameraMode)]))
                            set_status("Phone mode changed, save failed");
                        break;
                    case coop_menu::Operation::CycleHealthBars:
                        healthBars = coop_health::next(healthBars);
                        if (!save_coop_setting(coopIni, "health_bars", coop_health::keys[static_cast<unsigned>(healthBars)]))
                            set_status("Health Bars changed, save failed");
                        else if (!healthAvailable && healthBars != coop_health::Mode::Off)
                            set_status("Health natives unavailable");
                        break;
                    case coop_menu::Operation::ToggleAmmoDisplay:
                        ammoDisplay = !ammoDisplay;
                        if (!save_coop_setting(coopIni, "ammo_display", ammoDisplay ? "on" : "off"))
                            set_status("Ammo Display changed, save failed");
                        break;
                    case coop_menu::Operation::ToggleClassicWalk:
                        classicWalk = !classicWalk;
                        if (!save_coop_setting(coopIni, "classic_walk", classicWalk ? "on" : "off"))
                            set_status("Classic Walk changed, save failed");
                        break;
                    case coop_menu::Operation::ToggleInfiniteAmmo:
                        infiniteAmmo = !infiniteAmmo;
                        api->log(infiniteAmmo ? "story_probe: Infinite Ammo ON" : "story_probe: Infinite Ammo OFF");
                        for (auto& c : clones) {
                            c.pendingShot = {};
                            c.clipWeapon = 0;
                        }
                        if (!save_coop_setting(coopIni, "infinite_ammo", infiniteAmmo ? "on" : "off"))
                            set_status("Infinite Ammo changed, save failed");
                        break;
                    case coop_menu::Operation::ToggleFriendlyFire: {
                        friendlyFireEnabled = !friendlyFireEnabled;
                        if (!clones.empty()) {
                            const auto playerRel = player_relationship(player);
                            damageRules.ApplyProtagonist(player, playerRel, friendlyFireEnabled);
                            for (const auto& c : clones) {
                                apply_clone_relationship(c.actor, playerRel);
                            }
                        }
                        if (save_coop_setting(coopIni, "friendly_fire", friendlyFireEnabled ? "on" : "off")) {
                            set_status(friendlyFireEnabled ? "Friendly Fire ON" : "Friendly Fire OFF");
                            api->log(friendlyFireEnabled ? "story_probe: Friendly Fire ON" :
                                                          "story_probe: Friendly Fire OFF");
                        } else {
                            set_status("Friendly Fire changed, but coop.ini could not be saved");
                            api->log("story_probe: could not save Friendly Fire in coop.ini");
                        }
                        break;
                    }
                    case coop_menu::Operation::ToggleCloneRevive:
                        autoReviveClones = !autoReviveClones;
                        if (save_coop_setting(coopIni, "clone_revive", autoReviveClones ? "auto" : "manual")) {
                            set_status(autoReviveClones ? "P2-P4 Revive: Auto" : "P2-P4 Revive: Manual");
                        } else {
                            set_status("P2-P4 Revive changed, but coop.ini could not be saved");
                            api->log("story_probe: could not save Clone Revive in coop.ini");
                        }
                        break;
                    case coop_menu::Operation::Transfer:
                        if (!clones.empty() && has_main_device()) {
                            const auto next = next_demo_target(g_demoTarget, clones);
                            if (set_demo_target(next)) {
                                const auto device = static_cast<int>(primaryPad);
                                prevJump[device] = prevVehToggle[device] = prevWeaponCycle[device] = true;
                                update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
                            }
                        }
                        break;
                    case coop_menu::Operation::SetTestingTarget: {
                        if (!testingEnabled || !has_main_device()) break;
                        const std::size_t wanted = command->slot;
                        if (wanted > 0 && find_active_clone(clones, wanted - 1) == clones.end()) break;
                        if (set_demo_target(wanted)) {
                            const auto device = static_cast<int>(primaryPad);
                            prevJump[device] = prevVehToggle[device] = prevWeaponCycle[device] = true;
                            update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
                        }
                        break;
                    }
                    case coop_menu::Operation::ToggleAppearance:
                        borrowingEnabled = !borrowingEnabled;
                        break;
                    case coop_menu::Operation::CopyWeaponsToClone: {
                        const auto actor = find_active_clone(clones, command->slot);
                        if (actor == clones.end()) break;
                        const int count = copy_weapons_from_protagonist(
                            player, *actor, tNow, hasGiveWpnCol, hasHasWeapon, hasSetWeapon,
                            hasGetCurWpn, hasBestWpn, hasHeldWpn, hasWpnGroup, hasSetAmmoByType, hasRecAmmo, hasRefill);
                        char msg[96];
                        if (count > 0) {
                            std::snprintf(msg, sizeof(msg), "Copied loadout (%d weapon(s)) to %s", count, coop_menu::slot_tag(command->slot));
                        } else {
                            std::snprintf(msg, sizeof(msg), "Granted Jason loadout to %s", coop_menu::slot_tag(command->slot));
                        }
                        set_status(msg);
                        break;
                    }
                    case coop_menu::Operation::CopyWeaponsToAll: {
                        int totalClones = 0;
                        int lastCount = 0;
                        for (auto& actor : clones) {
                            lastCount = copy_weapons_from_protagonist(
                                player, actor, tNow, hasGiveWpnCol, hasHasWeapon, hasSetWeapon,
                                hasGetCurWpn, hasBestWpn, hasHeldWpn, hasWpnGroup, hasSetAmmoByType, hasRecAmmo, hasRefill);
                            ++totalClones;
                        }
                        if (totalClones > 0) {
                            char msg[96];
                            if (lastCount > 0) {
                                std::snprintf(msg, sizeof(msg), "Copied loadout to %d clone(s)", totalClones);
                            } else {
                                std::snprintf(msg, sizeof(msg), "Granted Jason loadout to %d clone(s)", totalClones);
                            }
                            set_status(msg);
                        }
                        break;
                    }
                    case coop_menu::Operation::CycleCloneWeapon: {
                        const auto actor = find_active_clone(clones, command->slot);
                        if (actor == clones.end()) break;
                        cycle_clone_weapon(*actor, hasGiveWpnCol, hasHasWeapon, hasSetWeapon,
                                           hasGetCurWpn, hasBestWpn, hasHeldWpn, false, hasWpnGroup, tNow);
                        break;
                    }
                    case coop_menu::Operation::SetCloneWeapon: {
                        const auto actor = find_active_clone(clones, command->slot);
                        if (actor == clones.end()) break;
                        set_clone_weapon(*actor, command->hash, tNow, hasGiveWpnCol, hasSetWeapon,
                                         hasBestWpn, hasSetAmmoByType, hasRecAmmo, hasRefill,
                                         hasHasWeapon, hasGetCurWpn, hasHeldWpn, hasWpnGroup);
                        break;
                    }
                    case coop_menu::Operation::ToggleClonePickups:
                        clonePickupsEnabled = !clonePickupsEnabled;
                        set_status(clonePickupsEnabled ? "P2-P4 ground pickups: On" : "P2-P4 ground pickups: Off");
                        break;
                    case coop_menu::Operation::ToggleSharePickups:
                        sharePickupsEnabled = !sharePickupsEnabled;
                        set_status(sharePickupsEnabled ? "P2-P4 pickups shared with team" : "Individual pickups");
                        break;
                    case coop_menu::Operation::SetCloneCharacter: {
                        const auto actor = find_active_clone(clones, command->slot);
                        if (actor == clones.end() || cleaning(command->slot)) break;
                        if (hasInVeh && A::IS_PED_IN_ANY_VEHICLE(actor->actor, false, false, true)) {
                            set_status("Leave the vehicle before changing character");
                            break;
                        }
                        const Vec3 pos = A::GET_ENTITY_COORDS(actor->actor, true);
                        if (!finite(pos)) break;
                        const std::uint64_t protModel = trainer::ModelOf(player);
                        if (command->hash == 0u && !valid(actor->persChar) && !actor->usesNpcAppearance &&
                            actor->customModelKey == 0) {
                            set_status("Already using default character");
                            break;
                        }
                        const auto* skinDef = find_story_skin_def(command->hash);
                        const std::string chosenName = command->hash == 0u
                            ? std::string(default_character_name_for_model(protModel))
                            : (skinDef ? std::string(skinDef->name) : std::string("Story Character"));
                        const Ref pc = (command->hash != 0u && hasPersChar) ? resolve_perschar(command->hash) : Ref{};
                        Ref existing{};
                        bool persCharBusy = false;
                        if (valid(pc)) {
                            existing = A::_GET_PERSCHAR_PED_INDEX(pc);
                            if (!dispatched()) {
                                persCharBusy = true;
                                existing = {};
                            } else if (valid(existing) && A::DOES_ENTITY_EXIST(existing)) {
                                persCharBusy = same(existing, player) || is_already_tracked(existing);
                            } else {
                                existing = {};
                            }
                        }
                        const std::uint64_t validModelKey = command->hash == 0u ? protModel : resolve_story_model_key(command->hash);
                        const auto plan = plan_character_swap(command->hash, protModel, hasPersChar, hasDespawnPers,
                                                              pc, persCharBusy, validModelKey);
                        if (!plan) {
                            char errLog[160];
                            std::snprintf(errLog, sizeof(errLog),
                                          "story_probe: %s character swap unavailable name=%s hash=0x%08X pc=%d busy=%d model=0x%llX",
                                          coop_menu::slot_tag(command->slot), chosenName.c_str(), command->hash,
                                          int(valid(pc)), int(persCharBusy),
                                          static_cast<unsigned long long>(validModelKey));
                            api->log(errLog);
                            set_status(persCharBusy ? "Character already in use" : "Character unavailable at this story point");
                            break;
                        }

                        cancel_slot_swap(command->slot);
                        if (plan->mode == CharacterSwapMode::PersChar && valid(existing) &&
                            A::DOES_ENTITY_EXIST(existing) && !same(existing, player) && !is_already_tracked(existing)) {
                            CloneSlot replacement{};
                            replacement.actor = existing;
                            replacement.slotId = actor->slotId;
                            replacement.persChar = pc;
                            replacement.characterName = chosenName;
                            replacement.usesNpcAppearance = false;
                            replacement.device = actor->device;
                            replacement.arsenal = actor->arsenal;
                            replacement.lastEquippedWeapon = actor->lastEquippedWeapon;
                            replacement.weaponIdx = actor->weaponIdx;
                            lock_clone_ai(existing, player, true);
                            clear_npc_behavior(existing);
                            teleport_ped_safe(existing, pos);
                            if (hasStand) A::TASK_STAND_STILL(existing, -1);
                            arm_clone(replacement, hasGiveWpnCol);
                            replace_actor(*actor, std::move(replacement));
                            char msg[160];
                            std::snprintf(msg, sizeof(msg), "story_probe: %s is now %s (perschar immediate)",
                                          coop_menu::slot_tag(command->slot), chosenName.c_str());
                            api->log(msg);
                            set_status((std::string(coop_menu::slot_tag(command->slot)) + " is now " + chosenName).c_str());
                            break;
                        }

                        PendingCharacterSwap swap{};
                        swap.slotId = command->slot;
                        swap.recipient = actor->actor;
                        swap.persCharHash = command->hash;
                        swap.persChar = plan->persChar;
                        swap.modelKey = plan->modelKey;
                        swap.fallbackModelKey = plan->fallbackModelKey;
                        swap.name = chosenName;
                        swap.mode = plan->mode;
                        swap.startedAtMs = tNow;
                        swap.deadlineMs = tNow + kPersCharSpawnTimeoutMs;
                        swap.spawnPos = pos;
                        swap.hasSpawnPos = true;

                        char reqLog[200];
                        std::snprintf(reqLog, sizeof(reqLog),
                                      "story_probe: %s character swap requested name=%s hash=0x%08X mode=%s model=0x%llX fallback=0x%llX",
                                      coop_menu::slot_tag(command->slot), chosenName.c_str(), command->hash,
                                      plan->mode == CharacterSwapMode::PersChar ? "perschar" : "model",
                                      static_cast<unsigned long long>(plan->modelKey),
                                      static_cast<unsigned long long>(plan->fallbackModelKey));
                        api->log(reqLog);

                        if (swap.mode == CharacterSwapMode::PersChar) {
                            A::_FORCE_SPAWN_PERSCHAR(swap.persChar);
                            swap.persCharForced = dispatched();
                            if (swap.fallbackModelKey != 0) warm_model(swap.fallbackModelKey);
                        } else {
                            warm_model(swap.modelKey);
                        }
                        pendingSwaps.push_back(std::move(swap));
                        set_status(("Switching " + std::string(coop_menu::slot_tag(command->slot)) + " to " + chosenName + "...").c_str());
                        break;
                    }
                    case coop_menu::Operation::BorrowQuickNearest: {
                        const auto actor = find_active_clone(clones, command->slot);
                        if (actor == clones.end()) break;
                        char reqLog[96];
                        std::snprintf(reqLog, sizeof(reqLog), "story_probe: %s borrow requested (quick)",
                                      coop_menu::slot_tag(command->slot));
                        api->log(reqLog);
                        appearanceRequest = AppearanceRequest{command->slot, actor->actor, false, 0, {}, true};
                        appearanceMessage.clear();
                        clear_appearance_key_events();
                        menu.SetOpen(false);
                        break;
                    }
                    case coop_menu::Operation::BorrowNearby:
                    case coop_menu::Operation::BorrowAimed: {
                        const auto actor = find_active_clone(clones, command->slot);
                        const bool aimed = command->operation == coop_menu::Operation::BorrowAimed;
                        if (actor == clones.end() || (aimed && !hasAimedEntity)) break;
                        char reqLog[96];
                        std::snprintf(reqLog, sizeof(reqLog), "story_probe: %s borrow requested (%s)",
                                      coop_menu::slot_tag(command->slot), aimed ? "aimed" : "nearby");
                        api->log(reqLog);
                        appearanceRequest = AppearanceRequest{command->slot, actor->actor, aimed, 0, {}, false};
                        appearanceMessage.clear();
                        appearanceConfirm.wasDown = true;
                        appearanceCancel.wasDown = true;
                        appearancePrev.wasDown = true;
                        appearanceNext.wasDown = true;
                        clear_appearance_key_events();
                        appearanceOpenedThisTick = true;
                        padMenu.reset_edges();
                        menu.SetOpen(false);
                        break;
                    }
                }
                menu.Update(build_view());
            };

            menu.Update(build_view());
            if (toggleMenu) {
                while (g_menuInput.Pop() != shvi::ui::Action::None) {}
                menu.Handle(shvi::ui::Action::Open);
                padMenu.reset_edges();
            }
            publish_menu_open(menu.IsOpen());
            if (menu.IsOpen()) {
                if (!g_keyboardRegistered) {
                    constexpr shvi::ui::Action actions[] = {shvi::ui::Action::Up, shvi::ui::Action::Down,
                        shvi::ui::Action::Select, shvi::ui::Action::Back};
                    for (std::size_t key = 0; key < menuKeys.size(); ++key) {
                        if (menuKeys[key].pressed()) apply_menu_action(actions[key]);
                    }
                } else {
                    for (auto action = g_menuInput.Pop(); action != shvi::ui::Action::None && menu.IsOpen();
                         action = g_menuInput.Pop()) apply_menu_action(action);
                }
                // Controller navigation for Co-op menu (D-Pad, A/Cross = Select, B/Circle = Back)
                if (menu.IsOpen() && !toggleMenu) {
                    if (padMenuEv.up) apply_menu_action(shvi::ui::Action::Up);
                    if (padMenuEv.down && menu.IsOpen()) apply_menu_action(shvi::ui::Action::Down);
                    if (padMenuEv.select && menu.IsOpen()) apply_menu_action(shvi::ui::Action::Select);
                    if (padMenuEv.back && menu.IsOpen()) apply_menu_action(shvi::ui::Action::Back);
                }
                publish_menu_open(menu.IsOpen());
                if (menu.IsOpen()) {
                    shvi::ui::Submit(menuRenderer, menu.Layout());
                }
            }
        }
        // Testing transfers P1 to another actor. Ordinary pages leave movement live.
        const bool navigating = wantsMenu || menu.IsOpen();

        if (g_reqCycleDemo.exchange(false) && testingEnabled) {
            if (clones.empty() || !has_main_device()) {
                set_status("Input transfer requires an active player and an assigned main device");
            } else {
                const auto next = next_demo_target(g_demoTarget, clones);
                if (set_demo_target(next)) {
                    // Ignore a held jump/enter button until it is released after a handoff.
                    const auto device = static_cast<int>(primaryPad);
                    prevJump[device] = true;
                    prevVehToggle[device] = true;
                    prevWeaponCycle[device] = true;
                    update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
                }
            }
        }
        // Host-only device reassignment per clone (Ctrl+7 -> C1, Ctrl+8 -> C2, Ctrl+9 -> C3)
        std::atomic<bool>* cycleReqs[3] = {&g_reqCycleDev1, &g_reqCycleDev2, &g_reqCycleDev3};
        for (int idx = 0; idx < 3; ++idx) {
            if (cycleReqs[idx]->exchange(false) && !g_demoEnabled) {
                const auto clone = find_active_clone(clones, idx);
                if (clone == clones.end()) {
                    set_status("Create that player before assigning its device");
                    continue;
                }
                const auto next = cycle_device_for_clone(*clone, can_assign);
                assign_device(idx, next, false);
                update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
            }
        }

        const auto can_use_skin = [&](Ref npc) {
            return is_owned_clone(npc, player) && !is_already_tracked(npc) &&
                hasNoLongerNeed && hasMissionCheck && cleanupSupport.context && cleanupSupport.owner &&
                (!hasSetRelGroup || hasGetRelGroup) && (!hasSetRelDef || hasDefaultGroup) &&
                (!hasBlockAI || hasGetBlockAI) &&
                (!hasHumanPed || A::IS_PED_HUMAN(npc)) &&
                !A::IS_ENTITY_A_MISSION_ENTITY(npc) && dispatched() &&
                !ped_is_dead(npc, hasIsDead, hasPedDead) &&
                (!hasInVeh || !A::IS_PED_IN_ANY_VEHICLE(npc, false, false, true));
        };
        constexpr float kSkinBorrowRadius = 35.0f;
        std::optional<AppearanceRequest> confirmedAppearance;
        if (appearanceRequest) {
            const auto target = find_active_clone(clones, appearanceRequest->slot);
            if (target == clones.end() || !same(target->actor, appearanceRequest->recipient)) {
                appearanceRequest.reset();
            } else if (appearanceRequest->immediate) {
                confirmedAppearance = appearanceRequest;
            } else {
                const bool keyCancel = g_appKeyCancel.exchange(false) || appearanceCancel.pressed();
                const bool keyConfirm = g_appKeyConfirm.exchange(false) || appearanceConfirm.pressed();
                const bool keyPrev = g_appKeyPrev.exchange(false) || appearancePrev.pressed();
                const bool keyNext = g_appKeyNext.exchange(false) || appearanceNext.pressed();
                const bool cancel = !appearanceOpenedThisTick && (keyCancel || padMenuEv.back);
                const bool confirm = !appearanceOpenedThisTick && (keyConfirm || padMenuEv.select);
                const bool prevNpc = !appearanceOpenedThisTick && (keyPrev || padMenuEv.left);
                const bool nextNpc = !appearanceOpenedThisTick && (keyNext || padMenuEv.right);
                if (cancel) {
                    appearanceRequest.reset();
                } else {
                    // Build sorted candidate list across the full ped pool so the player can preview & cycle NPCs.
                    const Vec3 cposRef = A::GET_ENTITY_COORDS(target->actor, true);
                    std::vector<std::pair<float, Ref>> candidates;
                    if (!appearanceRequest->aimed && finite(cposRef)) {
                        const int pedCount = shvi::world_get_all(SHVI_ENTITY_PED, nullptr, 0);
                        if (pedCount > 0) {
                            std::vector<Ref> peds(static_cast<std::size_t>(pedCount) + 16);
                            const int total = shvi::world_get_all(SHVI_ENTITY_PED, peds.data(), static_cast<int>(peds.size()));
                            for (int k = 0; k < total && k < static_cast<int>(peds.size()); ++k) {
                                const Ref p = peds[k];
                                if (!valid(p) || !can_use_skin(p)) continue;
                                const Vec3 np = A::GET_ENTITY_COORDS(p, true);
                                if (!finite(np)) continue;
                                const float d2 = dist_sq(cposRef, np);
                                if (d2 <= kSkinBorrowRadius * kSkinBorrowRadius) candidates.push_back({d2, p});
                            }
                        }
                        std::sort(candidates.begin(), candidates.end(),
                                  [](const auto& a, const auto& b) { return a.first < b.first; });
                    }
                    if (!candidates.empty()) {
                        if (prevNpc) --appearanceRequest->candidateIndex;
                        if (nextNpc) ++appearanceRequest->candidateIndex;
                        const int count = static_cast<int>(candidates.size());
                        appearanceRequest->candidateIndex = ((appearanceRequest->candidateIndex % count) + count) % count;
                        appearanceRequest->highlightedNpc = candidates[static_cast<std::size_t>(appearanceRequest->candidateIndex)].second;
                        char info[96];
                        const float distM = std::sqrt(candidates[static_cast<std::size_t>(appearanceRequest->candidateIndex)].first);
                        std::snprintf(info, sizeof(info), "NPC %d/%d (%.1f m away) - highlighted in gold",
                                      appearanceRequest->candidateIndex + 1, count, distM);
                        appearanceMessage = info;
                    } else if (!appearanceRequest->aimed) {
                        appearanceRequest->highlightedNpc = {};
                        appearanceMessage = "No eligible NPC within 35 m of this clone";
                    } else if (hasAimedEntity) {
                        Ref aimed{};
                        if (A::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(A::GET_PLAYER_INDEX(), shvi_p2u(&aimed)) &&
                            valid(aimed) && A::IS_ENTITY_A_PED(aimed) && can_use_skin(aimed)) {
                            appearanceRequest->highlightedNpc = aimed;
                            appearanceMessage = "Target NPC locked - press Enter or A to confirm";
                        } else {
                            appearanceRequest->highlightedNpc = {};
                            appearanceMessage = "Aim the protagonist at an eligible NPC within 35 m";
                        }
                    }
                    if (confirm && coop_input::GameHasFocus()) {
                        confirmedAppearance = appearanceRequest;
                    }
                }
            }
        }
        std::atomic<bool>* stealReqs[] = {&g_reqStealSkin1, &g_reqStealSkin2, &g_reqStealSkin3};
        for (std::size_t idx = 0; idx < std::size(stealReqs); ++idx) {
            const bool legacyRequest = stealReqs[idx]->exchange(false);
            const bool fromMenu = confirmedAppearance && confirmedAppearance->slot == idx;
            if (!fromMenu && (!legacyRequest || menuAvailable)) continue;
            const auto appearance_feedback = [&](const char* text) {
                if (fromMenu) appearanceMessage = text;
                set_status(text);
                char logMsg[160];
                std::snprintf(logMsg, sizeof(logMsg), "story_probe: %s borrow failed: %s",
                              coop_menu::slot_tag(idx), text);
                api->log(logMsg);
            };
            const auto selected = find_active_clone(clones, idx);
            if (selected == clones.end()) {
                appearance_feedback("Create that clone before changing its appearance");
                if (fromMenu && confirmedAppearance->immediate) appearanceRequest.reset();
                continue;
            }
            auto& clone = *selected;
            if (cleaning(idx)) {
                appearance_feedback("Wait for previous character cleanup to finish");
                if (fromMenu) appearanceRequest.reset();
                continue;
            }
            if (hasInVeh && A::IS_PED_IN_ANY_VEHICLE(clone.actor, false, false, true)) {
                appearance_feedback("The receiving clone must leave its vehicle");
                if (fromMenu && confirmedAppearance->immediate) appearanceRequest.reset();
                continue;
            }
            const Vec3 position = A::GET_ENTITY_COORDS(clone.actor, true);
            if (!finite(position)) {
                appearance_feedback("Could not read clone position");
                if (fromMenu && confirmedAppearance->immediate) appearanceRequest.reset();
                continue;
            }

            Ref npc{};
            Ref aimed{};
            if (fromMenu && !confirmedAppearance->immediate && valid(confirmedAppearance->highlightedNpc) &&
                can_use_skin(confirmedAppearance->highlightedNpc)) {
                npc = confirmedAppearance->highlightedNpc;
            } else if ((!fromMenu || confirmedAppearance->aimed) && hasAimedEntity &&
                A::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(A::GET_PLAYER_INDEX(), shvi_p2u(&aimed)) && valid(aimed)) {
                const Vec3 playerPos = A::GET_ENTITY_COORDS(player, true);
                if (!A::IS_ENTITY_A_PED(aimed) || !can_use_skin(aimed) ||
                    !(dist_sq(playerPos, A::GET_ENTITY_COORDS(aimed, true)) <= kSkinBorrowRadius * kSkinBorrowRadius)) {
                    appearance_feedback("The targeted NPC is unavailable");
                    continue;
                }
                npc = aimed;
            } else if (!fromMenu || !confirmedAppearance->aimed) {
                npc = find_nearest_skin_source(position, kSkinBorrowRadius, can_use_skin);
            }
            if (!valid(npc)) {
                appearance_feedback(fromMenu && confirmedAppearance->aimed ?
                    "Aim the protagonist at an eligible NPC within 35 m" : "No eligible NPC near this clone");
                if (fromMenu && confirmedAppearance->immediate) appearanceRequest.reset();
                continue;
            }

            // Reuse this exact entity: the model key alone cannot retain the NPC's outfit.
            const Vec3 npcBefore = A::GET_ENTITY_COORDS(npc, true);
            const bool copyHeading = hasGetHeading && hasHeading;
            const float targetHeading = copyHeading ? A::GET_ENTITY_HEADING(clone.actor) : 0.0f;
            const auto npcRelationship = hasGetRelGroup ? A::GET_PED_RELATIONSHIP_GROUP_HASH(npc) : 0;
            if (hasGetRelGroup && !dispatched()) {
                appearance_feedback("Could not save NPC relationship");
                if (fromMenu && confirmedAppearance->immediate) appearanceRequest.reset();
                continue;
            }
            const auto npcDefaultRelationship = hasDefaultGroup ? A::GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(npc) : 0;
            if (hasDefaultGroup && !dispatched()) {
                appearance_feedback("Could not save NPC default relationship");
                if (fromMenu && confirmedAppearance->immediate) appearanceRequest.reset();
                continue;
            }
            const bool npcBlockedEvents = hasGetBlockAI && A::_GET_BLOCKING_OF_NON_TEMPORARY_EVENTS(npc);
            if (hasGetBlockAI && !dispatched()) {
                appearance_feedback("Could not save NPC behavior");
                if (fromMenu && confirmedAppearance->immediate) appearanceRequest.reset();
                continue;
            }

            CloneSlot replacement{};
            replacement.actor = npc;
            replacement.slotId = clone.slotId;
            replacement.usesNpcAppearance = true;
            replacement.characterName = "NPC";
            replacement.npcRelationship = npcRelationship;
            replacement.npcDefaultRelationship = npcDefaultRelationship;
            replacement.npcBlockedEvents = npcBlockedEvents;
            replacement.device = clone.device;
            replacement.arsenal = clone.arsenal;
            replacement.lastEquippedWeapon = clone.lastEquippedWeapon;
            replacement.weaponIdx = clone.weaponIdx;
            replacement.settlePos = position;
            replacement.settleHeading = targetHeading;
            replacement.settleHasHeading = copyHeading;
            replacement.settlePosActive = true;
            replacement.settlePosUntilMs = tNow + 1500;
            lock_clone_ai(npc, player, true);
            clear_npc_behavior(npc);
            if (hasStand) A::TASK_STAND_STILL(npc, -1);
            arm_clone(replacement, hasGiveWpnCol);
            const bool wasAimed = same(npc, aimed);
            replace_actor(clone, std::move(replacement));
            // Teleport after replacing/starting cleanup on the old clone so the two peds do not
            // collide apart, using NO_OFFSET + keepTasks=true for exact center Z without deadlocking.
            teleport_ped_safe_exact(npc, position, hasCoordsNoOff);
            if (copyHeading) A::SET_ENTITY_HEADING(npc, targetHeading);
            if (hasStand) A::TASK_STAND_STILL(npc, -1);
            const Vec3 afterPos = A::GET_ENTITY_COORDS(npc, true);
            if (fromMenu) appearanceRequest.reset();
            char msg[240];
            std::snprintf(msg, sizeof(msg),
                          "story_probe: %s took exact NPC %llX:%llX (%s) target=(%.1f,%.1f,%.1f) before=(%.1f,%.1f,%.1f) after=(%.1f,%.1f,%.1f)",
                          coop_menu::slot_tag(idx), static_cast<unsigned long long>(npc.lo),
                          static_cast<unsigned long long>(npc.hi), wasAimed ? "aimed" : "selected",
                          position.x, position.y, position.z,
                          npcBefore.x, npcBefore.y, npcBefore.z,
                          afterPos.x, afterPos.y, afterPos.z);
            api->log(msg);
            update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
        }
        g_appearancePromptOpen.store(appearanceRequest && !appearanceRequest->immediate);
        if (appearanceRequest && !appearanceRequest->immediate) {
            const char* instruction = appearanceRequest->aimed ?
                "Aim the protagonist at an NPC within 35 m" : "Select an eligible NPC within 35 m of this clone";
            shvi::ui::DrawList prompt = coop_menu::Menu::AppearancePrompt(
                appearanceRequest->slot, appearanceMessage.empty() ? instruction : appearanceMessage);
            if (hasScreenCoord && valid(appearanceRequest->highlightedNpc) &&
                A::DOES_ENTITY_EXIST(appearanceRequest->highlightedNpc)) {
                const Vec3 np = A::GET_ENTITY_COORDS(appearanceRequest->highlightedNpc, true);
                float sx = 0.0f, sy = 0.0f;
                if (finite(np) &&
                    A::GET_SCREEN_COORD_FROM_WORLD_COORD(Vec3{np.x, np.y, np.z + 0.55f},
                                                         shvi_p2u(&sx), shvi_p2u(&sy)) &&
                    sx >= 0.02f && sx <= 0.98f && sy >= 0.02f && sy <= 0.98f) {
                    coop_menu::Menu::AppendReticle(prompt, sx, sy, {255, 220, 60, 255}, "NPC");
                }
            }
            shvi::ui::Submit(menuRenderer, prompt);
        }

        const bool hostCamera = take_host_request("LARP_COOP_CAMERA_REQUEST");
        if (g_reqToggleCam.exchange(false) || hostCamera) {
            api->log(hostCamera ? "story_probe: F6 camera toggle requested" : "story_probe: camera toggle requested");
            if (coopCam.selected) {
                coopCam.set_selected(false);
                update_hud_ready(clones, false, winmmPads);
            } else if (!coopCam.supported) {
                api->log("story_probe: gameplay viewport hook unavailable");
                set_status("Dynamic camera unavailable for this game build");
            } else {
                coopCam.set_selected(true);
            }
        }

        if (g_reqDelete.exchange(false)) {
            const auto failed = std::find_if(removals.begin(), removals.end(),
                [](const Removal& r) { return r.removalFailed; });
            if (failed != removals.end()) {
                request_remove(failed->slotId);
            } else if (clones.empty()) {
                set_status("No active player to remove");
            } else {
                const auto last = std::max_element(clones.begin(), clones.end(),
                    [](const CloneSlot& lhs, const CloneSlot& rhs) { return lhs.slotId < rhs.slotId; });
                request_remove(last->slotId);
            }
        }

        if (g_reqSpawn.exchange(false)) {
            bool queued = false;
            for (std::size_t slot = 0; slot < kMaxClones; ++slot) {
                if (request_create(slot)) {
                    queued = true;
                    set_status((std::string("Creating ") + coop_menu::slot_tag(slot) + "...").c_str());
                    break;
                }
            }
            if (!queued) set_status("All three player slots are occupied");
        }

        for (auto it = pendingSpawns.begin(); it != pendingSpawns.end();) {
            if (!it->sample || it->sample->SpawnPinLost()) {
                ++it;
                continue;
            }
            it->sample->Tick();
            const Ref confirmed = it->sample->ConfirmedSpawn();
            if (valid(confirmed)) {
                // Keep the confirmed result if either identity check cannot run.
                const Ref currentPlayer = A::PLAYER_PED_ID();
                const bool playerChecked = dispatched();
                const bool exists = A::DOES_ENTITY_EXIST(confirmed);
                if (!dispatched() || !playerChecked) {
                    it->slowReported = true;
                    ++it;
                    continue;
                }
                if (!exists || same(confirmed, player) || same(confirmed, currentPlayer) || is_already_tracked(confirmed)) {
                    api->log("story_probe: clone identity check failed");
                    spawnFailed[it->slotId] = true;
                } else {
                    CloneSlot slot{};
                    slot.actor = confirmed;
                    slot.slotId = it->slotId;
                    slot.characterName = default_character_name_for_model(trainer::ModelOf(confirmed));
                    const auto& preferences = slotPreferences[slot.slotId];
                    if (!legacyDemo) {
                        if (preferences.autoAssignDevice) {
                            slot.device = pick_default_device(clones, padConnected, winmmPads, primaryPad, slotPreferences);
                        } else if (preferences.device != primaryPad && !device_in_use(clones, preferences.device)) {
                            slot.device = preferences.device;
                        }
                    }
                    api->log("story_probe: clone task confirmed; initializing without teleport");
                    lock_clone_ai(confirmed, player);
                    if (hasClearTask) A::CLEAR_PED_TASKS(confirmed, true, true);
                    if (hasStand) A::TASK_STAND_STILL(confirmed, -1);
                    arm_clone(slot, hasGiveWpnCol);
                    const bool hadClones = !clones.empty();
                    clones.push_back(slot);
                    coopCam.update_clone_session(hadClones, true);
                    char logBuf[128];
                    std::snprintf(logBuf, sizeof(logBuf), "story_probe: %s READY (device=%s)",
                                  coop_menu::slot_tag(slot.slotId), device_name(legacyDemo
                                      ? demo_device(slot.slotId, g_demoTarget, primaryPad, clones) : slot.device, winmmPads));
                    api->log(logBuf);
                    update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
                }
                it = pendingSpawns.erase(it);
            } else if (it->endedWithoutActor()) {
                if (it->queueRetry()) {
                    api->log("story_probe: spawn task ended without a clone, queued for retry");
                    ++it;
                } else {
                    api->log("story_probe: spawn failed after retries");
                    spawnFailed[it->slotId] = true;
                    it = pendingSpawns.erase(it);
                    set_status("Could not create the player. Try again.");
                }
            } else {
                if (!it->slowReported && tNow - it->startMs >= 6000) {
                    it->slowReported = true;
                    api->log("story_probe: still waiting for clone spawn task; no duplicate request sent");
                }
                ++it;
            }
        }
        if (auto queued = next_spawn(pendingSpawns); queued != pendingSpawns.end()) {
            auto& retry = *queued;
            if (canWaitForPedOwner && !shvi::invoke<std::int32_t>(requestPedOwner)) {
                if (!retry.waitingSinceMs) {
                    retry.waitingSinceMs = tNow;
                    api->log("story_probe: waiting for a game script that can create the requested clone");
                } else if (tNow - retry.waitingSinceMs >= 30000) {
                    api->log("story_probe: no eligible game script for clone creation (30s)");
                    spawnFailed[retry.slotId] = true;
                    pendingSpawns.erase(queued);
                    set_status("The game could not create this player here. Try again.");
                }
            } else if (start_spawn(retry.sample, player, retry.slotId, "queued spawn requested near player")) {
                retry.startMs = tNow;
                retry.slowReported = false;
            } else {
                spawnFailed[retry.slotId] = true;
                pendingSpawns.erase(queued);
                set_status("Could not retry player creation");
            }
        }

        // Advance asynchronous character swaps (PersChar polling + 64-bit ModelKey spawn/fallback).
        const bool baseSpawnBusy = std::any_of(pendingSpawns.begin(), pendingSpawns.end(), [](const PendingSpawn& s) {
            return s.sample && s.state() == coop_menu::SlotState::Creating;
        });
        bool swapSpawnStarted = false;
        for (auto it = pendingSwaps.begin(); it != pendingSwaps.end();) {
            auto actor = find_active_clone(clones, it->slotId);
            if (actor == clones.end() || !same(actor->actor, it->recipient) || cleaning(it->slotId) ||
                (hasInVeh && A::IS_PED_IN_ANY_VEHICLE(actor->actor, false, false, true))) {
                release_stalled_perschar(*it);
                it = pendingSwaps.erase(it);
                continue;
            }
            const Vec3 curPos = A::GET_ENTITY_COORDS(actor->actor, true);
            if (finite(curPos)) {
                it->spawnPos = curPos;
                it->hasSpawnPos = true;
            }
            if (it->mode == CharacterSwapMode::PersChar) {
                const Ref ped = A::_GET_PERSCHAR_PED_INDEX(it->persChar);
                if (dispatched() && valid(ped) && A::DOES_ENTITY_EXIST(ped) &&
                    !same(ped, player) && !is_already_tracked(ped)) {
                    CloneSlot replacement{};
                    replacement.actor = ped;
                    replacement.slotId = actor->slotId;
                    replacement.persChar = it->persChar;
                    replacement.characterName = it->name;
                    replacement.usesNpcAppearance = false;
                    replacement.device = actor->device;
                    replacement.arsenal = actor->arsenal;
                    replacement.lastEquippedWeapon = actor->lastEquippedWeapon;
                    replacement.weaponIdx = actor->weaponIdx;
                    lock_clone_ai(ped, player, true);
                    clear_npc_behavior(ped);
                    if (it->hasSpawnPos) teleport_ped_safe(ped, it->spawnPos);
                    if (hasStand) A::TASK_STAND_STILL(ped, -1);
                    arm_clone(replacement, hasGiveWpnCol);
                    const std::string chosenName = it->name;
                    const std::size_t slotId = it->slotId;
                    const std::uint64_t elapsed = tNow - it->startedAtMs;
                    const std::uint64_t spawnedModel = trainer::ModelOf(ped);
                    it = pendingSwaps.erase(it);
                    replace_actor(*actor, std::move(replacement));
                    char doneLog[192];
                    std::snprintf(doneLog, sizeof(doneLog),
                                  "story_probe: %s swapped to %s via perschar (ms=%llu model=0x%llX)",
                                  coop_menu::slot_tag(slotId), chosenName.c_str(),
                                  static_cast<unsigned long long>(elapsed),
                                  static_cast<unsigned long long>(spawnedModel));
                    api->log(doneLog);
                    set_status((std::string(coop_menu::slot_tag(slotId)) + " is now " + chosenName).c_str());
                    continue;
                }
                if (tNow >= it->deadlineMs) {
                    release_stalled_perschar(*it);
                    it->persCharForced = false;
                    it->persChar = {};
                    if (it->fallbackModelKey != 0) {
                        char fbLog[192];
                        std::snprintf(fbLog, sizeof(fbLog),
                                      "story_probe: %s perschar timed out for %s; falling back to model 0x%llX",
                                      coop_menu::slot_tag(it->slotId), it->name.c_str(),
                                      static_cast<unsigned long long>(it->fallbackModelKey));
                        api->log(fbLog);
                        it->mode = CharacterSwapMode::ModelSpawn;
                        it->modelKey = it->fallbackModelKey;
                        it->fallbackModelKey = 0;
                        it->waitingSinceMs = 0;
                        warm_model(it->modelKey);
                        ++it;
                    } else {
                        char failLog[160];
                        std::snprintf(failLog, sizeof(failLog),
                                      "story_probe: %s perschar timed out for %s with no model fallback",
                                      coop_menu::slot_tag(it->slotId), it->name.c_str());
                        api->log(failLog);
                        set_status((it->name + " could not spawn at this story point").c_str());
                        it = pendingSwaps.erase(it);
                    }
                    continue;
                }
                ++it;
                continue;
            }

            // CharacterSwapMode::ModelSpawn
            if (it->sample) {
                if (it->sample->SpawnPinLost()) {
                    api->log("story_probe: character swap task pin lost");
                    set_status(("Could not switch to " + it->name).c_str());
                    it = pendingSwaps.erase(it);
                    continue;
                }
                it->sample->Tick();
                const Ref confirmed = it->sample->ConfirmedSpawn();
                if (valid(confirmed)) {
                    const Ref currentPlayer = A::PLAYER_PED_ID();
                    const bool playerChecked = dispatched();
                    const bool exists = A::DOES_ENTITY_EXIST(confirmed);
                    if (!dispatched() || !playerChecked) {
                        ++it;
                        continue;
                    }
                    if (!exists || same(confirmed, player) || same(confirmed, currentPlayer) || is_already_tracked(confirmed)) {
                        api->log("story_probe: character swap identity check failed");
                        set_status(("Could not switch to " + it->name).c_str());
                        it = pendingSwaps.erase(it);
                        continue;
                    }
                    CloneSlot replacement{};
                    replacement.actor = confirmed;
                    replacement.slotId = actor->slotId;
                    replacement.customModelKey = it->persCharHash == 0u ? 0ull : it->modelKey;
                    replacement.characterName = it->name;
                    replacement.usesNpcAppearance = false;
                    replacement.device = actor->device;
                    replacement.arsenal = actor->arsenal;
                    replacement.lastEquippedWeapon = actor->lastEquippedWeapon;
                    replacement.weaponIdx = actor->weaponIdx;
                    lock_clone_ai(confirmed, player, false);
                    if (hasClearTask) A::CLEAR_PED_TASKS(confirmed, true, true);
                    if (hasStand) A::TASK_STAND_STILL(confirmed, -1);
                    arm_clone(replacement, hasGiveWpnCol);
                    const std::string chosenName = it->name;
                    const std::size_t slotId = it->slotId;
                    const std::uint64_t elapsed = tNow - it->startedAtMs;
                    const std::uint64_t spawnedModel = trainer::ModelOf(confirmed);
                    it = pendingSwaps.erase(it);
                    replace_actor(*actor, std::move(replacement));
                    char doneLog[192];
                    std::snprintf(doneLog, sizeof(doneLog),
                                  "story_probe: %s swapped to %s via model spawn (ms=%llu model=0x%llX)",
                                  coop_menu::slot_tag(slotId), chosenName.c_str(),
                                  static_cast<unsigned long long>(elapsed),
                                  static_cast<unsigned long long>(spawnedModel));
                    api->log(doneLog);
                    set_status((std::string(coop_menu::slot_tag(slotId)) + " is now " + chosenName).c_str());
                    continue;
                }
                if (it->endedWithoutActor()) {
                    if (it->queueRetry()) {
                        api->log("story_probe: character model spawn ended without actor, retrying");
                        ++it;
                    } else {
                        api->log("story_probe: character model spawn failed after retries");
                        set_status(("Could not switch to " + it->name).c_str());
                        it = pendingSwaps.erase(it);
                    }
                    continue;
                }
                ++it;
                continue;
            }

            if (baseSpawnBusy || swapSpawnStarted) {
                ++it;
                continue;
            }
            if (canWaitForPedOwner && !shvi::invoke<std::int32_t>(requestPedOwner)) {
                if (!it->waitingSinceMs) {
                    it->waitingSinceMs = tNow;
                } else if (tNow - it->waitingSinceMs >= 15000) {
                    api->log("story_probe: no eligible game script for character swap (15s)");
                    set_status(("Could not switch to " + it->name + " here").c_str());
                    it = pendingSwaps.erase(it);
                    continue;
                }
                ++it;
                continue;
            }
            const std::optional<Vec3> fixedPos = it->hasSpawnPos ? std::optional<Vec3>(it->spawnPos) : std::nullopt;
            if (start_spawn(it->sample, player, it->slotId, "character model spawn requested", it->modelKey, fixedPos)) {
                swapSpawnStarted = true;
                it->slowReported = false;
                ++it;
            } else {
                set_status(("Could not switch to " + it->name).c_str());
                it = pendingSwaps.erase(it);
            }
        }

        // Publish ownership after hotkeys and confirmed spawns, before either player reads gameplay input.
        const bool keyboardAvailable = !device_in_use(clones, InputDevice::Keyboard);
        if (hostRouting) {
            const bool gameplayBlocked = g_demoTarget != 0;
            if (!keyboardAvailable) {
                autoProtUsesKeyboard = false;
            } else if (!gameplayBlocked && !appearanceRequest && coop_input::GameHasFocus()) {
                if (pad_gameplay_active(primaryPad, padStates, padConnected)) {
                    autoProtUsesKeyboard = false;
                } else if (keyboard_gameplay_active(key_down)) {
                    autoProtUsesKeyboard = true;
                }
            }

            const bool soloAutomatic = clones.empty() && protagonistDevice == InputDevice::None &&
                retainedProtagonistDevice == InputDevice::None;
            inputBridge.SetRoute(protagonist_route(primaryPad, soloAutomatic, keyboardAvailable,
                                                   autoProtUsesKeyboard, gameplayBlocked));
        }

        const bool manualBring = g_reqBring.exchange(false);
        if (manualBring || autoRespawnBring) {
            if (clones.empty()) {
                if (manualBring) {
                    set_status(!pendingSpawns.empty() ? "Wait for player creation to finish" : "Create another player before reuniting the team");
                }
            } else {
                for (int i = 0; i < static_cast<int>(clones.size()); ++i) {
                    auto& c = clones[i];
                    if (!is_owned_clone(c.actor, player)) continue;
                    Vec3 target = spot_near_player(player, hasForward, static_cast<int>(c.slotId));
                    if (finite(target)) {
                        if (hasClearTask) A::CLEAR_PED_TASKS(c.actor, true, true);
                        teleport_ped_safe(c.actor, target);
                        lock_clone_ai(c.actor, player, c.usesNpcAppearance);
                        if (hasStand) A::TASK_STAND_STILL(c.actor, -1);
                        c.wasMoving = false;
                        c.wasInVeh = false;
                        c.wasAiming = false;
                        c.footAimTask = {};
                        c.passengerAimTask = {};
                        c.meleeTaskIssued = false;
                        c.lastAimLock = {};
                        c.lastTaskHdgRad = -10.0f;
                        clear_clone_veh_target(c);
                    }
                }
                if (autoRespawnBring) {
                    api->log("story_probe: auto-reunited clones after protagonist respawn/teleport");
                    set_status("Team reunited at protagonist respawn");
                }
                update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
            }
        }

        if (clones.empty()) {
            passengerWatch = {};
            boarding = {};
            exclusiveDriver.release_all();
            prevProtPassengerAccel = false;
            p1ShuffleVeh = {};
            p1ShuffleUntilMs = 0;
            passengerEntry.redirect(false);
            passengerEntry.take_request();
            inputBridge.SetCameraRoute(coop_input::Route::Legacy);
            inputBridge.SetPassengerCombat(false);
            if (!coopCam.selected) {
                playerPose.update(false);
                protCombat.footAimTask.release(player, hasClearTask && valid(protCombat.footAimTask.actor) &&
                                                      player_foot_tasks_available());
                protCombat = {};
                continue;
            }
        }

        Vec3 ppos = A::GET_ENTITY_COORDS(player, true);
        std::vector<Vec3> groupPositions;
        std::vector<Vec3> clonePositions(clones.size());
        std::vector<bool> cloneInVehList(clones.size(), false);
        if (finite(ppos)) groupPositions.push_back(ppos);
        for (std::size_t i = 0; i < clones.size(); ++i) {
            clonePositions[i] = A::GET_ENTITY_COORDS(clones[i].actor, true);
            if (finite(clonePositions[i])) groupPositions.push_back(clonePositions[i]);
            cloneInVehList[i] = hasInVeh ? A::IS_PED_IN_ANY_VEHICLE(clones[i].actor, false, false, false) : false;
        }

        const bool playerInVeh = hasInVeh && A::IS_PED_IN_ANY_VEHICLE(player, false, false, false);
        const Ref playerVehicle = playerInVeh && hasGetVehUsing ? A::GET_VEHICLE_PED_IS_USING(player, false) : Ref{};
        auto playerApproach = get_vehicle_approach(player, hasEntering && !playerInVeh);
        bool p1EntryChanged = false;
        const bool protectDriver = canBoardAsPassenger && hasGetVehUsing && finite(ppos);
        Ref nearbyCloneCar{};
        float closestCloneCar = kPassengerEntryRadius * kPassengerEntryRadius;
        std::vector<ExclusiveDriverGuard::Entry> protectedDrivers;
        if (protectDriver) {
            for (std::size_t i = 0; i < clones.size(); ++i) {
                auto& clone = clones[i];
                if (!cloneInVehList[i] || tNow < clone.leavePendingUntilMs) continue;
                const Ref vehicle = A::GET_VEHICLE_PED_IS_USING(clone.actor, false);
                if (!valid(vehicle) || !A::DOES_ENTITY_EXIST(vehicle) ||
                    !same(A::GET_PED_IN_VEHICLE_SEAT(vehicle, kDriverSeat), clone.actor)) continue;
                clone.recentDriverVeh = vehicle;
                clone.recentDriverUntilMs = tNow + 1200;
                const bool p1Riding = playerInVeh && same(playerVehicle, vehicle);
                const bool p1Boarding = boarding.pending() && same(boarding.reserved.vehicle, vehicle);
                bool p1Nearby = false;
                const Vec3 position = A::GET_ENTITY_COORDS(vehicle, true);
                if (finite(position)) {
                    const float distance = dist_sq(ppos, position);
                    if (distance <= kPassengerEntryRadius * kPassengerEntryRadius) {
                        p1Nearby = true;
                        if (distance < closestCloneCar) {
                            nearbyCloneCar = vehicle;
                            closestCloneCar = distance;
                        }
                    }
                }
                if (p1Riding || (!g_demoTarget && (p1Boarding || p1Nearby))) {
                    protectedDrivers.push_back({vehicle, clone.actor});
                }
            }
        }
        if (canBoardAsPassenger && hasGetVehUsing && playerInVeh && valid(playerVehicle) &&
            A::DOES_ENTITY_EXIST(playerVehicle)) {
            const Ref wheelOccupant = A::GET_PED_IN_VEHICLE_SEAT(playerVehicle, kDriverSeat);
            const bool p1InFrontPassenger = same(A::GET_PED_IN_VEHICLE_SEAT(playerVehicle, kFrontPassengerSeat), player);
            if (tNow < p1ShuffleUntilMs && same(playerVehicle, p1ShuffleVeh) && !same(wheelOccupant, player)) {
                playerApproach = {playerVehicle, kDriverSeat};
                p1EntryChanged = true;
            }
            const bool driverSeatOpen = p1InFrontPassenger &&
                seat_free(playerVehicle, kDriverSeat, hasSeatFree) &&
                !seat_reserved(playerVehicle, kDriverSeat, {}, clones, player, tNow);
            const InputDevice protDev = protagonist_gameplay_device(primaryPad, keyboardAvailable, autoProtUsesKeyboard);
            const bool p1AccelDown = !navigating && !g_demoTarget && !appearanceRequest &&
                coop_input::GameHasFocus() &&
                read_protagonist_accel(protDev, keyboardAvailable, padStates, padConnected, winmmPads,
                                       key_down(kVkCtrl), key_down(kVkW));
            if (should_shuffle_to_driver(p1InFrontPassenger, driverSeatOpen, p1AccelDown,
                                         prevProtPassengerAccel, tNow, p1ShuffleUntilMs)) {
                if (exclusiveDriver.release_for_vehicle(playerVehicle)) {
                    if (hasShuffleSeat) {
                        A::TASK_SHUFFLE_TO_NEXT_VEHICLE_SEAT(player, playerVehicle, kDriverSeat);
                    } else {
                        A::SET_PED_INTO_VEHICLE(player, playerVehicle, kDriverSeat);
                    }
                    if (dispatched()) {
                        p1EntryChanged = true;
                        protCombat.footAimTask.forget(player);
                        protCombat.wasAiming = false;
                        p1ShuffleVeh = playerVehicle;
                        p1ShuffleUntilMs = tNow + 1400;
                        playerApproach = {playerVehicle, kDriverSeat};
                        passengerWatch = {};
                        api->log("story_probe: P1 voluntary shuffle to driver seat");
                    }
                }
            }
            retain_passenger_driver_guard(playerInVeh, playerVehicle, wheelOccupant, player,
                                          clones, tNow, exclusiveDriver, protectedDrivers);
        } else {
            prevProtPassengerAccel = false;
            p1ShuffleVeh = {};
            p1ShuffleUntilMs = 0;
        }

        if (passengerWatch.checkAt) {
            auto& watch = passengerWatch;
            const bool exists = A::DOES_ENTITY_EXIST(watch.car);
            const bool wheel = exists && same(A::GET_PED_IN_VEHICLE_SEAT(watch.car, kDriverSeat), watch.driver);
            if (!wheel && !watch.driverLostLogged) {
                watch.driverLostLogged = true;
                const bool riding = exists && same(A::GET_PED_IN_VEHICLE_SEAT(watch.car, watch.seat), player);
                const bool p1Wheel = exists && same(A::GET_PED_IN_VEHICLE_SEAT(watch.car, kDriverSeat), player);
                const bool wheelOcc = exists && seat_occupied(watch.car, kDriverSeat);
                const bool drvExists = A::DOES_ENTITY_EXIST(watch.driver);
                const bool drvInVeh = hasInVeh && drvExists && A::IS_PED_IN_ANY_VEHICLE(watch.driver, false, false, false);
                const bool drvJacked = hasBeingJacked && drvExists && A::IS_PED_BEING_JACKED(watch.driver);
                const bool p1Jacking = hasIsJacking && A::IS_PED_JACKING(player);
                const bool excl = exclusiveDriver.active_for(watch.car, watch.driver);
                char line[200];
                std::snprintf(line, sizeof(line),
                              "story_probe: P1 passenger driver lost ms=%llu seated=%d p1Wheel=%d wheelOcc=%d driverInVeh=%d driverJacked=%d p1Jacking=%d exclusive=%d",
                              static_cast<unsigned long long>(tNow - watch.startedAt),
                              int(riding), int(p1Wheel), int(wheelOcc), int(drvInVeh), int(drvJacked), int(p1Jacking), int(excl));
                api->log(line);
            }
            if (tNow >= watch.checkAt) {
                const bool riding = exists && same(A::GET_PED_IN_VEHICLE_SEAT(watch.car, watch.seat), player);
                const bool p1Wheel = exists && same(A::GET_PED_IN_VEHICLE_SEAT(watch.car, kDriverSeat), player);
                const bool drvInVeh = hasInVeh && A::DOES_ENTITY_EXIST(watch.driver) &&
                    A::IS_PED_IN_ANY_VEHICLE(watch.driver, false, false, false);
                const bool excl = exclusiveDriver.active_for(watch.car, watch.driver);
                char line[160];
                std::snprintf(line, sizeof(line),
                              "story_probe: P1 passenger check seated=%d originalDriver=%d p1Wheel=%d driverInVeh=%d exclusive=%d",
                              int(riding), int(wheel), int(p1Wheel), int(drvInVeh), int(excl));
                api->log(line);
                passengerWatch = {};
            }
        }
        exclusiveDriver.sync(protectedDrivers);
        const bool requested = passengerEntry.take_request();
        const bool wasPending = boarding.pending();
        if (wasPending) {
            const auto car = boarding.reserved.vehicle;
            const bool exists = A::DOES_ENTITY_EXIST(car);
            const bool atWheel = exists && same(A::GET_PED_IN_VEHICLE_SEAT(car, kDriverSeat), boarding.driver);
            const bool seated = exists && same(A::GET_PED_IN_VEHICLE_SEAT(car, boarding.reserved.seat), player);
            const bool jacking = atWheel && ((hasGetJacker && same(A::GET_PEDS_JACKER(boarding.driver), player)) ||
                (hasIsJacking && A::IS_PED_JACKING(player)));
            const auto seat = boarding.reserved.seat;
            const auto driver = boarding.driver;
            const bool entering = valid(playerApproach.vehicle) || (hasGettingIn && A::IS_PED_GETTING_INTO_A_VEHICLE(player));
            const bool fallback = boarding.fallbackUsed;
            const bool observed = boarding.observedEntry;
            const auto elapsed = tNow - boarding.started;
            const auto result = boarding.observe(tNow, playerVehicle, seated, atWheel, jacking, entering || playerInVeh);
            if (result != PassengerBoarding::Result::Waiting) {
                char line[160];
                std::snprintf(line, sizeof(line), "story_probe: P1 boarding ms=%llu approaching=%d seat=%d wheel=%d jacking=%d fallback=%d",
                    static_cast<unsigned long long>(elapsed), int(observed || entering), seat, int(atWheel), int(jacking), int(fallback));
                api->log(line);
            }
            switch (result) {
            case PassengerBoarding::Result::FallbackSeat: {
                // One attempt only, for a still-present teammate and a vacant,
                // unreserved passenger seat. Never override another entry task.
                const auto ally = std::find_if(clones.begin(), clones.end(), [&](const CloneSlot& c) {
                    return same(c.actor, driver) && tNow >= c.leavePendingUntilMs;
                });
                const auto pos = A::GET_ENTITY_COORDS(car, true);
                if (!dispatched() || !finite(ppos) || !finite(pos) || ally == clones.end() ||
                    dist_sq(pos, ppos) > kPassengerEntryRadius * kPassengerEntryRadius ||
                    g_demoTarget || !seat_free(car, seat, hasSeatFree) || !dispatched() ||
                    seat_reserved(car, seat, {}, clones, player, tNow)) {
                    api->log("story_probe: P1 passenger fallback skipped, no eligible seat or driver");
                    boarding = {};
                    break;
                }
                A::SET_PED_INTO_VEHICLE(player, car, seat);
                if (dispatched()) {
                    p1EntryChanged = true;
                    protCombat.footAimTask.forget(player);
                    playerApproach = boarding.reserved;
                    api->log("story_probe: P1 passenger fallback dispatched once");
                } else {
                    boarding = {};
                    api->log("story_probe: P1 passenger fallback dispatch failed");
                }
                break;
            }
            case PassengerBoarding::Result::Waiting:
                playerApproach = boarding.reserved;
                break;
            case PassengerBoarding::Result::Cancel:
                if (!playerInVeh && (jacking || same(playerApproach.vehicle, car))) {
                    cancel_vehicle_entry(player);
                    p1EntryChanged = true;
                }
                api->log("story_probe: P1 passenger task cancelled without retry");
                break;
            case PassengerBoarding::Result::Seated:
                passengerWatch = {car, driver, seat, tNow, tNow + 2500, false};
                api->log(atWheel ? "story_probe: P1 passenger seated with original driver"
                                 : "story_probe: P1 seated but driver changed");
                break;
            default:
                api->log("story_probe: P1 passenger task ended");
                break;
            }
        }

        if (!clones.empty() && !g_demoTarget && canBoardAsPassenger && hasEnterVeh &&
            !playerInVeh && finite(ppos) &&
            (!hasGameplayView || coopCam.renderConfirmed || A::IS_GAMEPLAY_CAM_RENDERING())) {
            const Ref nearest = valid(nearbyCloneCar) ? nearbyCloneCar :
                passengerEntry.nearby_vehicle(ppos, tNow, requested);
            const bool occupiedNearby = valid(nearest) && A::DOES_ENTITY_EXIST(nearest) &&
                (seat_occupied(nearest, kDriverSeat) ||
                 seat_reserved(nearest, kDriverSeat, {}, clones, player, tNow));
            passengerEntry.redirect(occupiedNearby || boarding.pending());
            if (requested && !wasPending && occupiedNearby) {
                const auto seat = free_passenger_seat(nearest, hasSeatFree, {}, clones, player, tNow);
                const Ref wheel = A::GET_PED_IN_VEHICLE_SEAT(nearest, kDriverSeat);
                if (!seat) {
                    set_status("No free passenger seats");
                } else if (boarding.begin(requested, nearest, *seat, wheel, tNow)) {
                    passengerWatch = {};
                    A::TASK_ENTER_VEHICLE(player, nearest, kVehicleEntryTimeoutMs, *seat, 2.0f, 1);
                    if (dispatched()) {
                        protCombat.footAimTask.forget(player);
                        protCombat.wasAiming = false;
                        playerApproach = boarding.reserved;
                        char line[96];
                        std::snprintf(line, sizeof(line), "story_probe: P1 passenger task requested seat=%d", *seat);
                        api->log(line);
                    } else {
                        boarding = {};
                        api->log("story_probe: P1 passenger task dispatch failed");
                    }
                }
            }
        } else {
            passengerEntry.redirect(false);
        }
        bool allInSameVeh = playerInVeh && !clones.empty();
        if (allInSameVeh) {
            Ref pVeh = hasGetVehUsing ? A::GET_VEHICLE_PED_IS_USING(player, false) : Ref{};
            for (std::size_t i = 0; i < clones.size(); ++i) {
                if (!cloneInVehList[i]) {
                    allInSameVeh = false;
                    break;
                }
                bool sameVeh = false;
                if (hasGetVehUsing && valid(pVeh)) {
                    Ref cVeh = A::GET_VEHICLE_PED_IS_USING(clones[i].actor, false);
                    sameVeh = valid(cVeh) && same(pVeh, cVeh);
                }
                if (!hasGetVehUsing && finite(ppos) && finite(clonePositions[i])) {
                    sameVeh = dist_sq(ppos, clonePositions[i]) < 16.0f;
                }
                if (!sameVeh) {
                    allInSameVeh = false;
                    break;
                }
            }
        }

        // Testing lends the main device to a clone while P1 gameplay is muted.
        // Resolve it identically for the vehicle controls and for camera look.
        const auto activeDevice = [&](const CloneSlot& clone) {
            return legacyDemo ? demo_device(clone.slotId, g_demoTarget, primaryPad, clones)
                              : clone_gameplay_device(clone, g_demoTarget, primaryPad);
        };
        const Ref wheelPed = playerInVeh && valid(playerVehicle) && hasGetSeat && A::DOES_ENTITY_EXIST(playerVehicle)
            ? A::GET_PED_IN_VEHICLE_SEAT(playerVehicle, kDriverSeat) : Ref{};
        const auto driver = std::find_if(clones.begin(), clones.end(), [&](const CloneSlot& c) {
            return valid(wheelPed) && same(c.actor, wheelPed);
        });
        const InputDevice vehicleDriverDev = driver != clones.end() ? activeDevice(*driver) : InputDevice::None;
        const auto protActiveDev = protagonist_gameplay_device(primaryPad, keyboardAvailable, autoProtUsesKeyboard);
        const bool gameplayView = hasGameplayView && A::IS_GAMEPLAY_CAM_RENDERING();
        const bool cinematicView = (hasCinematicView && A::IS_CINEMATIC_CAM_RENDERING()) ||
            (hasIdleCamera && A::IS_CINEMATIC_IDLE_CAM_RENDERING());
        const bool normalView = gameplayView || cinematicView;
        const bool sharedVehicle = coopCam.selected && allInSameVeh;
        const bool cameraReady = coopCam.selected && tNow >= recovery.cameraAt && finite(ppos) &&
            (clones.empty() || groupPositions.size() >= 2);
        const bool screenFadedIn = cameraReady && (!hasScreenFade || A::IS_SCREEN_FADED_IN());
        // Opening the phone can briefly take over the gameplay view.
        const bool checkPhone = vehicleDriverDev != InputDevice::None ||
            (screenFadedIn && (phoneCameraMode == coop_phone::Mode::Overlay ||
             (phoneCameraMode == coop_phone::Mode::Pause && !sharedVehicle && normalView)));
        const auto phoneState = checkPhone && hasPhoneState ? shvi::invoke<std::int32_t>(kPhoneState) : 0;
        const bool phoneOpen = checkPhone && (hasPhoneState ? (phoneState & coop_phone::kOpen) != 0 :
            hasPhoneTask && A::IS_PED_RUNNING_MOBILE_PHONE_TASK(player, true));
        const bool protDeadNow = valid(player) && ((hasIsDead && A::IS_ENTITY_DEAD(player)) ||
                                                   (hasPedDead && A::IS_PED_DEAD_OR_DYING(player, true)));
        const bool playerAimReady = !p1EntryChanged && !boarding.pending() && !navigating && !g_demoTarget && !appearanceRequest &&
            !protDeadNow && finite(ppos);
        std::uint32_t equippedP1 = 0;
        const std::uint32_t protCurWpn = valid(player)
            ? clone_current_weapon(player, hasGetCurWpn, hasHeldWpn, ammoDisplay && !clones.empty() ? &equippedP1 : nullptr) : 0;
        const bool playerHasFirearm = supports_player_aim(protCurWpn, hasGunCheck, hasBinocularCheck);
        const bool suppressPassengerZoom = playerInVeh && vehicleDriverDev != InputDevice::None &&
            !phoneOpen && !navigating;
        const bool sharedPassenger = playerAimReady && suppressPassengerZoom;
        const bool assistPassengerAim = sharedPassenger && (playerHasFirearm || seated_firearm_fallback(protCurWpn));
        const bool suppressPassengerCombat = assistPassengerAim || (suppressPassengerZoom && g_demoTarget != 0);
        const auto p1Buttons = device_shortcuts(protActiveDev, padStates, padConnected, winmmPads);
        const bool wheelShortcut = protActiveDev == InputDevice::Keyboard ? key_down(kVkTab) :
            p1Buttons.shoulder_available(menuShortcut);
        const bool p1WeaponWheelOpen = sharedPassenger && !p1Buttons.r3 && !p1Buttons.menu(menuShortcut) &&
            (wheelShortcut || (hasControlPressed && A::IS_CONTROL_PRESSED(0, kOpenWeaponWheel)));
        const coop_phone::CameraEligibility eligibility{cameraReady, sharedVehicle, screenFadedIn, normalView};
        if (sharedVehicle != coopCam.pausedForVehicle) {
            coopCam.pausedForVehicle = sharedVehicle;
            if (sharedVehicle) {
                coopCam.hasPose = false;
                set_status("Shared vehicle | Dynamic camera resumes when the team separates");
            } else {
                coopCam.nextAttemptMs = 0;
            }
        }

        const auto cameraView = eligibility.view(phoneCameraMode, phoneOpen);
        const auto phone = phoneCameraPolicy.update(phoneCameraMode, cameraView != coop_phone::CameraView::Native, phoneOpen,
            hasPhoneOverlayMode && (phoneState & coop_phone::kFreshCapture) != 0, tNow);
        set_phone_overlay(phone.overlay);
        if (phone.pause != coopCam.pausedForPhone) {
            coopCam.pausedForPhone = phone.pause;
            if (phone.pause) coopCam.hasPose = false;
            else coopCam.nextAttemptMs = 0;
        }
        const bool useDynamicCamera = cameraView == coop_phone::CameraView::Aerial && !phone.pause;
        if (coopCam.active && !useDynamicCamera) {
            coopCam.disable();
        }
        const Ref chaseTarget = sharedVehicle && phoneCameraMode == coop_phone::Mode::Overlay ? playerVehicle : Ref{};
        if (!same(chaseTarget, chaseVehicle)) {
            chaseVehicle = chaseTarget;
            chasePose.reset();
            previousChaseMs = 0;
        }
        const bool sampleChase = screenFadedIn && !phoneOpen && gameplayView && !cinematicView && hasCamRot && hasCamFov;
        const bool useChase = cameraView == coop_phone::CameraView::VehicleChase && !phone.pause;
        const bool p1ThrowableAiming = sharedPassenger && !assistPassengerAim && hasFreeAimCheck &&
            A::IS_PLAYER_FREE_AIMING(A::GET_PLAYER_INDEX());
        inputBridge.SetCameraRoute(vehicle_camera_route(playerInVeh, p1WeaponWheelOpen || p1ThrowableAiming,
                                                        vehicleDriverDev, useChase));
        inputBridge.SetPassengerCombat(suppressPassengerCombat);
        if (suppressPassengerZoom && hasDisableControl) {
            A::DISABLE_CONTROL_ACTION(0, kCinematicCamControl, true);
            A::DISABLE_CONTROL_ACTION(0, kInspectZoomControl, true);
        }
        if (suppressPassengerCombat) {
            // PAD group 0 is the gameplay group used by SHVI here and in the on-foot path.
            if (hasDisableControl) {
                for (const auto control : kPassengerCombatControls) A::DISABLE_CONTROL_ACTION(0, control, true);
            }
            if (hasDisableFiring) A::DISABLE_PLAYER_FIRING(static_cast<std::uint64_t>(A::GET_PLAYER_INDEX()), true);
        }
        std::optional<CoopCameraView> chaseView;
        if ((sampleChase || (useChase && chasePose)) && hasForward && valid(chaseVehicle)) {
            const Vec3 position = A::GET_ENTITY_COORDS(chaseVehicle, true);
            const Vec3 forward = A::GET_ENTITY_FORWARD_VECTOR(chaseVehicle);
            if (sampleChase) {
                if (const auto sample = VehicleChasePose::capture(position, forward, A::GET_GAMEPLAY_CAM_COORD(),
                        A::GET_GAMEPLAY_CAM_ROT(2), A::GET_GAMEPLAY_CAM_FOV())) {
                    chasePose = sample;
                }
            } else {
                const InputDevice lookDev = same(wheelPed, player) ? protActiveDev : vehicleDriverDev;
                float lookX = 0.0f, lookY = 0.0f;
                if (lookDev == InputDevice::Keyboard && hasControlNormal) {
                    // The native mouse look actions report normalized axes for this frame.
                    lookX = A::GET_CONTROL_NORMAL(0, joaat("INPUT_VEH_LOOK_LR"));
                    lookY = -A::GET_CONTROL_NORMAL(0, joaat("INPUT_VEH_LOOK_UD"));
                    if (lookX == 0.0f && lookY == 0.0f) {
                        lookX = A::GET_CONTROL_NORMAL(0, joaat("INPUT_LOOK_LR"));
                        lookY = -A::GET_CONTROL_NORMAL(0, joaat("INPUT_LOOK_UD"));
                    }
                } else if (lookDev == InputDevice::Pad0 || (lookDev >= InputDevice::Pad1 && lookDev <= InputDevice::Pad3)) {
                    const int slot = lookDev == InputDevice::Pad0 ? 0 : static_cast<int>(lookDev) - 1;
                    if (padConnected[slot]) {
                        lookX = normalize_stick(padStates[slot].Gamepad.sThumbRX, kXInputRightDeadzone);
                        lookY = normalize_stick(padStates[slot].Gamepad.sThumbRY, kXInputRightDeadzone);
                    }
                } else if (lookDev >= InputDevice::Joy0 && lookDev <= InputDevice::Joy3) {
                    const auto& pad = winmmPads[static_cast<int>(lookDev) - static_cast<int>(InputDevice::Joy0)];
                    if (pad.connected) {
                        lookX = normalize_u16_axis(pad.state.dwZpos, 0.22f);
                        lookY = -normalize_u16_axis(pad.state.dwRpos, 0.22f);
                    }
                }
                const bool moving = hasEntitySpeed && A::GET_ENTITY_SPEED(chaseVehicle) > 1.5f;
                const bool lookBehind = device_shortcuts(lookDev, padStates, padConnected, winmmPads).look_behind();
                chasePose->update_orbit(lookX, lookY, dt, moving, lookBehind);
                chaseView = chasePose->track(position, forward);
            }
            if (chaseView && hasMovingCamera) {
                Vec3 velocity{};
                bool haveVelocity = false;
                if (hasEntityVelocity) {
                    velocity = shvi::invoke<Vec3>(kGetEntityVelocity, chaseVehicle.lo, chaseVehicle.hi);
                    haveVelocity = dispatched() && finite(velocity);
                }
                if (!haveVelocity) {
                    const auto elapsedMs = tNow - previousChaseMs;
                    if (previousChaseMs && elapsedMs > 0 && elapsedMs <= 250) {
                        const float scale = 1000.0f / static_cast<float>(elapsedMs);
                        velocity = Vec3{(position.x - previousChasePosition.x) * scale,
                                        (position.y - previousChasePosition.y) * scale,
                                        (position.z - previousChasePosition.z) * scale};
                    } else {
                        velocity = {};
                    }
                }
                if (finite(velocity)) {
                    chaseView->velocity[0] = velocity.x;
                    chaseView->velocity[1] = velocity.y;
                    chaseView->velocity[2] = velocity.z;
                }
            }
            if (finite(position) && tNow != previousChaseMs) {
                previousChasePosition = position;
                previousChaseMs = tNow;
            }
        }
        if (chaseView) {
            if (hasMovingCamera) shvi::invoke<std::int32_t>(kPublishMovingCoopView, &*chaseView);
            else shvi::invoke<std::int32_t>(kPublishCoopView, &*chaseView, static_cast<CoopCameraView*>(nullptr));
        } else if (chasePublished) {
            release_coop_view();
        }
        chasePublished = chaseView.has_value();
        if (useDynamicCamera && !coopCam.active && tNow >= coopCam.nextAttemptMs) {
            if (coopCam.hasPose) {
                coopCam.resume();
            } else {
                const Vec3 gcam = A::GET_GAMEPLAY_CAM_COORD();
                if (finite(gcam)) {
                    const Vec3 grot = hasCamRot ? A::GET_GAMEPLAY_CAM_ROT(2) : Vec3{};
                    coopCam.enable(groupPositions, gcam, hasCamFov ? A::GET_GAMEPLAY_CAM_FOV() : 56.0f,
                                   hasCamRot && finite(grot), grot);
                }
            }
            coopCam.nextAttemptMs = tNow + 3000;
        }
        if (coopCam.active) {
            // Prevent cinematic black horizontal bars (idle cam / cinematic cam button) during Dynamic camera.
            // Use a balanced +/- pulse every 20s and suppress reading grot on the poke ticks so the camera never jerks.
            if (hasDisableControl) {
                A::DISABLE_CONTROL_ACTION(0, joaat("INPUT_VEH_CIN_CAM"), true);
                A::DISABLE_CONTROL_ACTION(0, 0x53296B75u /* INPUT_INSPECT_ZOOM */, true);
            }
            if (hasSetCtrlVal) {
                if (idleCamPokeCounterPulse > 0) {
                    A::SET_CONTROL_VALUE_NEXT_FRAME(0, 0xA987235Fu /* INPUT_LOOK_LR */, -0.20f);
                    --idleCamPokeCounterPulse;
                } else if (cinematicView || (tNow - lastIdleCamPokeMs >= 20000)) {
                    A::SET_CONTROL_VALUE_NEXT_FRAME(0, 0xA987235Fu /* INPUT_LOOK_LR */, 0.20f);
                    idleCamPokeCounterPulse = 1;
                    idleCamSuppressTicks = 2;
                    lastIdleCamPokeMs = tNow;
                }
            }
            const bool suppressOrbit = idleCamSuppressTicks > 0;
            if (idleCamSuppressTicks > 0) --idleCamSuppressTicks;
            const bool wasRendering = coopCam.renderConfirmed;
            const bool followGameplayOrbit = gameplayView && !cinematicView && hasCamRot && !suppressOrbit;
            const Vec3 grot = followGameplayOrbit ? A::GET_GAMEPLAY_CAM_ROT(2) : Vec3{};
            const bool lookingBehind = followGameplayOrbit && hasLookBehind && A::IS_GAMEPLAY_CAM_LOOKING_BEHIND();
            coopCam.update(groupPositions, dt, followGameplayOrbit && finite(grot), grot, lookingBehind);
            if (!wasRendering && coopCam.renderConfirmed) {
                update_hud_ready(clones, true, winmmPads);
            }
        }

        Vec3 nativeCamRot{0, 0, 0};
        bool hasNativeCamRot = false;
        if (!coopCam.renderConfirmed) {
            if (hasFinalCamRot) {
                nativeCamRot = A::GET_FINAL_RENDERED_CAM_ROT(2);
                hasNativeCamRot = finite(nativeCamRot);
            }
            if (!hasNativeCamRot && hasCamRot) {
                nativeCamRot = A::GET_GAMEPLAY_CAM_ROT(2);
                hasNativeCamRot = finite(nativeCamRot);
            }
        }

        Vec3 activeCamPos = coopCam.renderConfirmed
            ? coopCam.camPos
            : (hasFinalCamCoord ? A::GET_FINAL_RENDERED_CAM_COORD()
                                : (hasCamCoord ? A::GET_GAMEPLAY_CAM_COORD()
                                               : Vec3{ppos.x, ppos.y - 6.0f, ppos.z + 2.5f}));
        Vec3 activeLookAt = coopCam.renderConfirmed
            ? coopCam.lookAt
            : Vec3{ppos.x, ppos.y, ppos.z + 0.55f};

        if (tNow - lastAiLockMs >= 1000) {
            lastAiLockMs = tNow;
            for (const auto& c : clones) {
                lock_clone_ai(c.actor, player, c.usesNpcAppearance);
            }
        }

        // Camera 2D basis shared by all clones this tick
        float camFx = 0.0f, camFy = 1.0f, camRx = 1.0f, camRy = 0.0f;
        if (coopCam.renderConfirmed) {
            coopCam.get_movement_basis(camFx, camFy, camRx, camRy);
        } else if (chaseView) {
            const auto& forward = chaseView->pose[1];
            const float len = std::hypot(forward[0], forward[1]);
            if (len > 0.001f) {
                camFx = forward[0] / len;
                camFy = forward[1] / len;
                camRx = camFy;
                camRy = -camFx;
            }
        } else if (!hasNativeCamRot || !get_cam_rot_basis_2d(nativeCamRot, camFx, camFy, camRx, camRy)) {
            get_screen_2d_basis_from_view(activeCamPos, activeLookAt, player, hasForward, camFx, camFy, camRx, camRy);
        }

        // Delayed weapon sync after a clone shares a ground pickup with the protagonist
        if (pendingTeamWeaponSyncAtMs && tNow >= pendingTeamWeaponSyncAtMs) {
            pendingTeamWeaponSyncAtMs = 0;
            const auto protWeapons = collect_ped_weapons(player, hasHasWeapon, hasGetCurWpn, hasBestWpn, hasHeldWpn);
            for (auto& ally : clones) {
                for (const auto weapon : protWeapons)
                    remember_arsenal_weapon(ally, weapon, loadout_for_weapon_group(weapon, hasWpnGroup));
            }
        }

        // Native camera keeps its own aim and movement. Only route an explicit clone target
        // through the assisted shot when Friendly Fire is enabled.
        const bool protOnFoot = valid(player) && !playerInVeh && !valid(playerApproach.vehicle) &&
            (!hasInVeh || !A::IS_PED_IN_ANY_VEHICLE(player, false, false, true)) &&
            (!hasGettingIn || !A::IS_PED_GETTING_INTO_A_VEHICLE(player));
        PedAimFrame aimFrame{hasBoneIndex && hasBonePos, hasHumanPed, hasInVeh};
        const auto target_aim_point = [&](Ref target) { return aimFrame.resolve(target); };
        if (playerHasFirearm) protCombat.lastFirearm = protCurWpn;
        const bool canAim = playerAimReady && protOnFoot && playerHasFirearm;
        const auto clear_player_aim_task = [&] {
            protCombat.wasAiming = false;
            protCombat.footAimTask.release(player, hasClearTask && protOnFoot &&
                                          !boarding.pending() && !p1EntryChanged && !protDeadNow);
        };
        if (protCombat.passengerAim != assistPassengerAim) {
            clear_player_aim_task();
            playerPose.update(false);
            protCombat.passengerAim = assistPassengerAim;
            protCombat.aimLock = {};
            protCombat.aimStickHeld = false;
        }
        bool wantPlayerPose = false;
        if (canAim && coopCam.active) {
            // Suppress native aim/attack inputs & player firing while Dynamic camera is active:
            // eliminates the white center crosshair, stops the native aim cam from pointing at the sky,
            // and prevents stray native bullets.
            if (hasDisableControl) {
                A::DISABLE_CONTROL_ACTION(0, 0xF84FA74Fu /* INPUT_AIM */, true);
                A::DISABLE_CONTROL_ACTION(0, 0x07CE1E61u /* INPUT_ATTACK */, true);
                A::DISABLE_CONTROL_ACTION(0, 0x406ADFAEu /* INPUT_ACCURATE_AIM */, true);
                A::DISABLE_CONTROL_ACTION(0, 0xF8982F00u /* INPUT_INTERACT_LOCKON */, true);
            }
        }
        if (assistPassengerAim || (canAim && (coopCam.active || (friendlyFireEnabled && !clones.empty())))) {
            float pMoveFwd = 0.0f, pMoveRight = 0.0f;
            float pStickR = 0.0f, pStickU = 0.0f;
            bool pAimInput = false;
            bool pFireInput = false;
            protCombat.usingKeyboard = (protActiveDev == InputDevice::Keyboard);
            bool switchLeftDown = false, switchRightDown = false;
            if (protActiveDev == InputDevice::Keyboard) {
                const bool ctrl = key_down(kVkCtrl);
                pMoveFwd = (key_down(kVkW) ? 1.0f : 0.0f) - (key_down(kVkS) ? 1.0f : 0.0f);
                pMoveRight = (key_down(kVkD) ? 1.0f : 0.0f) - (key_down(kVkA) ? 1.0f : 0.0f);
                pAimInput = !ctrl && key_down(kVkRButton);
                pFireInput = !ctrl && key_down(kVkLButton);
                switchLeftDown = !ctrl && key_down('Q');
                switchRightDown = !ctrl && key_down('E');
            } else if (protActiveDev == InputDevice::Pad0 || protActiveDev == InputDevice::Pad1 ||
                       protActiveDev == InputDevice::Pad2 || protActiveDev == InputDevice::Pad3) {
                const int slot = protActiveDev == InputDevice::Pad0 ? 0 : static_cast<int>(protActiveDev) - 1;
                if (padConnected[slot]) {
                    const auto& gp = padStates[slot].Gamepad;
                    pMoveRight = normalize_stick(gp.sThumbLX, kXInputLeftDeadzone);
                    pMoveFwd = normalize_stick(gp.sThumbLY, kXInputLeftDeadzone);
                    pStickR = normalize_stick(gp.sThumbRX, kXInputRightDeadzone);
                    pStickU = normalize_stick(gp.sThumbRY, kXInputRightDeadzone);
                    pAimInput = gp.bLeftTrigger > 60;
                    pFireInput = gp.bRightTrigger > 80;
                    switchLeftDown = (gp.wButtons & kXInputLeftShoulder) != 0;
                    switchRightDown = (gp.wButtons & kXInputRightShoulder) != 0;
                }
            } else if (protActiveDev == InputDevice::Joy0 || protActiveDev == InputDevice::Joy1 ||
                       protActiveDev == InputDevice::Joy2 || protActiveDev == InputDevice::Joy3) {
                const int j = static_cast<int>(protActiveDev) - static_cast<int>(InputDevice::Joy0);
                if (winmmPads[j].connected) {
                    pMoveRight = normalize_u16_axis(winmmPads[j].state.dwXpos, 0.22f);
                    pMoveFwd = -normalize_u16_axis(winmmPads[j].state.dwYpos, 0.22f);
                    pStickR = normalize_u16_axis(winmmPads[j].state.dwZpos, 0.22f);
                    pStickU = -normalize_u16_axis(winmmPads[j].state.dwRpos, 0.22f);
                    pAimInput = (winmmPads[j].state.dwButtons & (1u << 6)) != 0;
                    pFireInput = (winmmPads[j].state.dwButtons & (1u << 7)) != 0;
                    switchLeftDown = (winmmPads[j].state.dwButtons & (1u << 4)) != 0;
                    switchRightDown = (winmmPads[j].state.dwButtons & (1u << 5)) != 0;
                }
            }
            if (assistPassengerAim) {
                switchLeftDown |= p1Buttons.left;
                switchRightDown |= p1Buttons.right;
            }
            const int manualSwitchDir =
                (switchRightDown && !protCombat.prevSwitchRight) ? 1 :
                ((switchLeftDown && !protCombat.prevSwitchLeft) ? -1 : 0);
            protCombat.prevSwitchLeft = switchLeftDown;
            protCombat.prevSwitchRight = switchRightDown;

            if (assistPassengerAim) {
                // Keep P1's assisted shots independent of the clone's vehicle camera.
                protCombat.freeAimUntil = 0;
                if (!p1WeaponWheelOpen && (pAimInput || pFireInput)) {
                    float aimDx = camFx, aimDy = camFy;
                    const Ref target = update_aim_lock(protCombat.aimLock, protCombat.aimStickHeld, player, ppos,
                        pStickR, pStickU, camFx, camFy, camRx, camRy, 45.0f, player, clones,
                        hasForward, hasIsDead, friendlyFireEnabled, hasHumanPed, aimDx, aimDy, manualSwitchDir,
                        playerVehicle, hasScreenCoord, hasInVeh);
                    Vec3 aimPos{ppos.x + aimDx * 25.0f, ppos.y + aimDy * 25.0f, ppos.z + 0.45f};
                    bool aimPointReady = true;
                    if (valid(target)) {
                        aimPos = target_aim_point(target);
                        aimPointReady = finite(aimPos);
                    }
                    if (pFireInput && aimPointReady) {
                        const auto weapon = resolve_passenger_firearm(
                            player, protCurWpn, protCombat.lastFirearm, hasVehicleWeapon, hasBestWpn, hasGunCheck);
                        fire_assisted_bullet(playerOrigin, player, weapon, aimPos, protCombat.lastShotMs, tNow,
                                             hasWpnGroup, hasShootIgnore, hasShootBullet,
                                             team_aim(target, player, clones, friendlyFireEnabled), playerVehicle);
                    }
                } else {
                    protCombat.aimLock = {};
                    protCombat.aimStickHeld = false;
                }
            } else if (!coopCam.active) {
                clear_player_aim_task();
                protCombat.aimLock = {};
                if (pAimInput && gameplayView && coop_input::GameHasFocus()) {
                    const auto index = A::GET_PLAYER_INDEX();
                    Ref target{};
                    const bool acquired =
                        (hasAimedEntity && A::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(index, shvi_p2u(&target))) ||
                        (hasPlayerTarget && A::GET_PLAYER_TARGET_ENTITY(index, shvi_p2u(&target))) ||
                        (hasInteractionTarget && A::GET_PLAYER_INTERACTION_TARGET_ENTITY(
                            index, shvi_p2u(&target), false, false));
                    if (acquired && is_live_clone_target(target, clones) &&
                        is_valid_combat_target(target, player, ppos, 45.0f, player, clones, hasIsDead, true, hasHumanPed)) {
                        wantPlayerPose = true;
                        if (hasDisableControl) A::DISABLE_CONTROL_ACTION(0, 0xF8982F00u, true);
                        if (pFireInput && hasDisableControl && (hasShootIgnore || hasShootBullet)) {
                            const Vec3 aimPos = target_aim_point(target);
                            if (finite(aimPos)) {
                                A::DISABLE_CONTROL_ACTION(0, 0x07CE1E61u, true);
                                if (!hasPedShooting || !A::IS_PED_SHOOTING(player)) {
                                    fire_assisted_bullet(playerOrigin, player, protCurWpn, aimPos, protCombat.lastShotMs,
                                                         tNow, hasWpnGroup, hasShootIgnore, hasShootBullet,
                                                         team_aim(target, player, clones, friendlyFireEnabled));
                                }
                            }
                        }
                    }
                }
            } else if (pAimInput || pFireInput) {
                playerPose.update(hasSimulatedAim, protCurWpn, tNow, hasFreeAimCheck);
                protCombat.wasAiming = true;
                float pAimDx = camFx, pAimDy = camFy;
                const Ref target = update_aim_lock(
                    protCombat.aimLock, protCombat.aimStickHeld, player, ppos,
                    pStickR, pStickU, camFx, camFy, camRx, camRy,
                    45.0f, player, clones, hasForward, hasIsDead, friendlyFireEnabled, hasHumanPed,
                    pAimDx, pAimDy, manualSwitchDir);
                // The movement task alone does not raise P1's arms. Request the pose
                // independently of attack input, including when firing without a lock.
                const bool instantAim = !valid(target) || team_aim(target, player, clones, friendlyFireEnabled);
                protCombat.freeAimUntil = !valid(target) && pFireInput ? tNow + 300 : 0;
                // When no target is locked, aim horizontally straight ahead (never at the sky!)
                Vec3 aimPos{ppos.x + pAimDx * 25.0f, ppos.y + pAimDy * 25.0f, ppos.z + 0.45f};
                if (valid(target)) {
                    const Vec3 tp = target_aim_point(target);
                    if (finite(tp)) aimPos = tp;
                }
                const float aimHdg = wrap_rad(std::atan2(-(aimPos.x - ppos.x), aimPos.y - ppos.y));
                if (hasDesHeading) A::SET_PED_DESIRED_HEADING(player, aimHdg);
                if (hasHeading) A::SET_ENTITY_HEADING(player, aimHdg);

                if (hasAimWalkTask) {
                    const Vec3 move{camFx * pMoveFwd + camRx * pMoveRight, camFy * pMoveFwd + camRy * pMoveRight, 0.0f};
                    protCombat.footAimTask.update(player, ppos, aimPos, move, target, protCurWpn, instantAim, tNow, 2500);
                }
                if (pFireInput) {
                    fire_assisted_bullet(playerOrigin, player, protCurWpn, aimPos, protCombat.lastShotMs, tNow,
                                         hasWpnGroup, hasShootIgnore, hasShootBullet,
                                         team_aim(target, player, clones, friendlyFireEnabled));
                }
            } else if (!protCombat.holdFreeAim(tNow)) {
                clear_player_aim_task();
                protCombat.aimLock = {};
            }
        } else {
            clear_player_aim_task();
            protCombat.aimLock = {};
            protCombat.targetingModeSet = false;
        }
        if (assistPassengerAim || !coopCam.active || !protCombat.wasAiming) {
            playerPose.update(hasSimulatedAim && wantPlayerPose, protCurWpn, tNow, hasFreeAimCheck);
        }
        if (canAim && coopCam.active && hasDisableFiring) {
            A::DISABLE_PLAYER_FIRING(static_cast<std::uint64_t>(A::GET_PLAYER_INDEX()), true);
        }

        const auto keyboardInput = cloneKeys.sample(key_down);
        for (std::size_t i = 0; i < clones.size(); ++i) {
            auto& c = clones[i];

            if (same(c.actor, player) || tNow < c.reviveGraceUntilMs) continue;
            if (c.pendingShot.type) observe_clone_shot(c, ammoNatives, infiniteAmmo, tNow);

            Vec3 cpos = clonePositions[i];
            bool inVeh = cloneInVehList[i];

            // Wait for the selected collection to stream without switching back to its highest-ranked gun.
            if (tNow < c.pendingEquipUntilMs && is_firearm_weapon(c.pendingEquipWeapon)) {
                const auto current = clone_current_weapon(c.actor, hasGetCurWpn, hasHeldWpn);
                if (current == c.pendingEquipWeapon) {
                    c.pendingEquipUntilMs = 0;
                } else if (hasSetWeapon) {
                    A::SET_CURRENT_PED_WEAPON(c.actor, c.pendingEquipWeapon, true, 0, false, false, 4);
                }
            }

            // Ground item pickups for clones (optional team sharing from Co-op menu)
            if (!inVeh && clonePickupsEnabled && !menu.IsOpen() && finite(cpos)) {
                bool scheduleSync = false;
                if (try_clone_ground_pickup(c, cpos, player, ppos, clones, sharePickupsEnabled, tNow,
                                            hasPickupObjExist, hasIsAttached, hasDeleteObj, hasSetMission,
                                            hasSetVisible, hasSetHealth, hasGiveWpnCol, hasSetAmmoByType,
                                            hasRecAmmo, hasRefill, scheduleSync) && scheduleSync) {
                    pendingTeamWeaponSyncAtMs = tNow + 450;
                }
            }
            // Periodically re-assert AI lock so ambient/traffic AI never reclaims a disguised NPC clone
            if (tNow - c.lastAiLockMs >= 1000) {
                c.lastAiLockMs = tNow;
                lock_clone_ai(c.actor, player, c.usesNpcAppearance);
            }

            if (inVeh != c.wasInVeh) {
                c.wasInVeh = inVeh;
                c.leavePendingUntilMs = 0;
                c.lastDriveAction = -1;
                c.driveTaskVehicle = {};
                c.passengerAimTask = {};
                c.footAimTask = {};
                c.meleeTaskIssued = false;
                c.wasAiming = false;
                c.lastAimLock = {};
                c.aimStickHeld = false;
                c.driveSpeed = {};
                if (inVeh) {
                    c.enteredVehAtMs = tNow;
                    c.wasMoving = false;
                    if (hasMoveRate) A::SET_PED_MOVE_RATE_OVERRIDE(c.actor, 1.0f);
                    clear_clone_veh_target(c);
                }
            }

            const InputDevice device = activeDevice(c);
            CloneInput in = device == InputDevice::None ? CloneInput{} :
                read_device_input(device, padStates, padConnected, winmmPads, prevJump, prevVehToggle,
                                  prevWeaponCycle, prevInteract, keyboardInput);
            if (navigating && device != InputDevice::Keyboard) reserve_menu_buttons(in);
            if (appearanceRequest && device == InputDevice::Keyboard) {
                in.aim = false;
                in.fire = false;
                in.manualSwitchDir = 0;
            }
            if (c.settlePosActive) {
                const bool playerSteered = std::hypot(in.moveFwd, in.moveRight) > 0.15f;
                if (inVeh || playerSteered || in.aim || tNow >= c.settlePosUntilMs) {
                    c.settlePosActive = false;
                    if (finite(cpos)) {
                        char settleLog[180];
                        std::snprintf(settleLog, sizeof(settleLog),
                                      "story_probe: %s borrow settled at (%.1f,%.1f,%.1f) target=(%.1f,%.1f,%.1f)",
                                      coop_menu::slot_tag(c.slotId),
                                      cpos.x, cpos.y, cpos.z,
                                      c.settlePos.x, c.settlePos.y, c.settlePos.z);
                        api->log(settleLog);
                    }
                } else if (finite(cpos) && dist_sq(cpos, c.settlePos) > 0.25f) {
                    teleport_ped_safe_exact(c.actor, c.settlePos, hasCoordsNoOff);
                    if (c.settleHasHeading && hasHeading) A::SET_ENTITY_HEADING(c.actor, c.settleHeading);
                    cpos = A::GET_ENTITY_COORDS(c.actor, true);
                }
            }
            // Never let native AI start autonomous combat or fleeing on a clone when its player isn't aiming/firing
            const bool idleAi = !inVeh && !in.aim && !in.fire && !valid(c.targetVeh) &&
                ((hasInCombat && A::IS_PED_IN_COMBAT(c.actor, Ref{})) ||
                 (c.usesNpcAppearance && hasFleeing && A::IS_PED_FLEEING(c.actor)));
            if (idleAi && !c.clearedIdleAi) {
                clear_npc_behavior(c.actor);
                c.footAimTask.forget(c.actor);
                c.meleeTaskIssued = false;
                c.wasMoving = false;
                c.wasAiming = false;
            }
            c.clearedIdleAi = idleAi;

            // Detect close-range animal / melee attack or ragdoll so the clone can break free with Square/X/B/E
            c.underCloseAttack = false;
            if (!inVeh && finite(cpos)) {
                const bool cloneRagdoll = hasIsRagdoll && A::IS_PED_RAGDOLL(c.actor);
                const bool cloneInMelee = hasInMelee && A::IS_PED_IN_MELEE_COMBAT(c.actor);
                Ref closeAttacker{};
                if (cloneRagdoll || cloneInMelee || in.jumpPressed || in.interactPressed || in.manualSwitchDir == 1) {
                    closeAttacker = find_combat_target(c.actor, cpos, camFx, camFy, 2.4f,
                                                      player, clones, hasIsDead, false, {}, false);
                }
                c.underCloseAttack = cloneRagdoll || cloneInMelee ||
                    (valid(closeAttacker) && hasHumanPed && !A::IS_PED_HUMAN(closeAttacker));
                const bool breakFreeRequested = clone_break_free_requested(in, c.underCloseAttack, valid(closeAttacker));
                if (breakFreeRequested && (tNow - c.lastBreakFreeMs >= 450)) {
                    c.lastBreakFreeMs = tNow;
                    if (hasClearTaskImm) A::CLEAR_PED_TASKS_IMMEDIATELY(c.actor, true, true);
                    else if (hasClearTask) A::CLEAR_PED_TASKS(c.actor, true, true);
                    if (valid(closeAttacker) && A::DOES_ENTITY_EXIST(closeAttacker)) {
                        const Vec3 ap = A::GET_ENTITY_COORDS(closeAttacker, true);
                        if (finite(ap)) {
                            float dx = ap.x - cpos.x, dy = ap.y - cpos.y;
                            float len = std::max(0.1f, std::hypot(dx, dy));
                            if (hasApplyForce) {
                                A::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
                                    closeAttacker, 1, Vec3{(dx / len) * 7.5f, (dy / len) * 7.5f, 2.5f},
                                    false, false, true, false);
                            }
                            if (hasApplyDmg) {
                                A::APPLY_DAMAGE_TO_PED(closeAttacker, 25, 0, c.actor, false, joaat("WEAPON_UNARMED"));
                            }
                        }
                    }
                    c.wasMoving = false;
                    c.wasAiming = false;
                    c.footAimTask.forget(c.actor);
                    c.meleeTaskIssued = false;
                    char msg[96];
                    std::snprintf(msg, sizeof(msg), "%s broke free!", coop_menu::slot_tag(c.slotId));
                    set_status(msg);
                    continue;
                }
                // Manual interact button (B / Circle / E): force immediate ground pickup scan nearby
                if (in.interactPressed && clonePickupsEnabled) {
                    c.lastPickupCheckMs = 0;
                    bool scheduleSync = false;
                    if (try_clone_ground_pickup(c, cpos, player, ppos, clones, sharePickupsEnabled, tNow,
                                                hasPickupObjExist, hasIsAttached, hasDeleteObj, hasSetMission,
                                                hasSetVisible, hasSetHealth, hasGiveWpnCol, hasSetAmmoByType,
                                                hasRecAmmo, hasRefill, scheduleSync) && scheduleSync) {
                        pendingTeamWeaponSyncAtMs = tNow + 450;
                    }
                }
            }

            if (!inVeh && valid(c.targetVeh)) {
                const Ref vehicle = c.targetVeh;
                const bool exists = A::DOES_ENTITY_EXIST(vehicle);
                const Ref seatOccupant = exists ? A::GET_PED_IN_VEHICLE_SEAT(vehicle, c.targetSeat) : Ref{};
                const bool seatTakenByAlly = is_ally_ped(seatOccupant, player, clones, c.actor);
                const bool seatTakenByNonTarget = c.targetSeat != kDriverSeat && seat_occupied(vehicle, c.targetSeat, c.actor);
                const bool jackingAlly = hasIsJacking && A::IS_PED_JACKING(c.actor) &&
                    (!hasGetJackTarget || is_ally_ped(A::GET_JACK_TARGET(c.actor), player, clones, c.actor));
                const bool conflict = exists && (seat_reserved(vehicle, c.targetSeat, playerApproach, clones, c.actor, tNow) ||
                    seatTakenByAlly || seatTakenByNonTarget || jackingAlly);
                const bool cancel = in.vehTogglePressed || in.jumpPressed || in.aim;
                if (exists && !conflict && !cancel && tNow < c.targetVehUntilMs) continue;

                const bool entering = valid(get_vehicle_approach(c.actor, hasEntering).vehicle) ||
                    (hasGettingIn && A::IS_PED_GETTING_INTO_A_VEHICLE(c.actor));
                if (jackingAlly || entering || (exists && tNow < c.targetVehUntilMs && !hasEntering && !hasGettingIn)) {
                    cancel_vehicle_entry(c.actor);
                    c.cancelledAllyJack = jackingAlly;
                }
                clear_clone_veh_target(c);
                if (conflict && !cancel) {
                    const auto seat = free_passenger_seat(vehicle, hasSeatFree, playerApproach, clones, c.actor, tNow);
                    if (seat && finite(cpos) &&
                        dist_sq(cpos, A::GET_ENTITY_COORDS(vehicle, true)) <= kPassengerEntryRadius * kPassengerEntryRadius) {
                        if (seat_clone(c, vehicle, *seat, tNow)) {
                            api->log("story_probe: redirected contested boarding to passenger seat");
                        }
                    }
                    continue;
                }
                continue;
            }

            // Anti-jacking symmetry: if this clone is ever trying to jack the protagonist or another clone,
            // cancel immediately and seat the clone in a free passenger seat instead.
            if (!inVeh && hasIsJacking && A::IS_PED_JACKING(c.actor)) {
                const Ref victim = hasGetJackTarget ? A::GET_JACK_TARGET(c.actor) : Ref{};
                const bool victimIsAlly = valid(victim) && (same(victim, player) || is_already_tracked(victim));
                if (victimIsAlly) {
                    if (c.cancelledAllyJack) continue;
                    c.cancelledAllyJack = true;
                    const Ref victimCar = hasGetVehUsing ? A::GET_VEHICLE_PED_IS_USING(victim, false) : Ref{};
                    cancel_vehicle_entry(c.actor);
                    clear_clone_veh_target(c);
                    if (valid(victimCar) && A::DOES_ENTITY_EXIST(victimCar)) {
                        const auto seat = free_passenger_seat(victimCar, hasSeatFree, playerApproach, clones, c.actor, tNow);
                        if (seat && seat_clone(c, victimCar, *seat, tNow)) {
                            lock_clone_ai(c.actor, player, c.usesNpcAppearance);
                        }
                    }
                    continue;
                }
            }
            c.cancelledAllyJack = false;

            // Retain disguised NPC clones if ambient AI tries to eject them right after boarding an ally vehicle
            if (!inVeh && !in.vehTogglePressed && assigned_seat_retry_due(c, tNow)) {
                if (A::DOES_ENTITY_EXIST(c.assignedVeh) && finite(cpos) &&
                    dist_sq(cpos, A::GET_ENTITY_COORDS(c.assignedVeh, true)) <= kPassengerEntryRadius * kPassengerEntryRadius) {
                    int targetSeat = c.assignedSeat;
                    if (targetSeat < kDriverSeat || seat_occupied(c.assignedVeh, targetSeat, c.actor) ||
                        seat_reserved(c.assignedVeh, targetSeat, playerApproach, clones, c.actor, tNow)) {
                        const auto fallback = free_passenger_seat(c.assignedVeh, hasSeatFree, playerApproach, clones, c.actor, tNow);
                        targetSeat = fallback ? *fallback : -2;
                    }
                    if (targetSeat >= kDriverSeat) {
                        if (retry_assigned_seat(c, targetSeat)) lock_clone_ai(c.actor, player, true);
                        continue;
                    }
                }
            }

            if (in.vehTogglePressed && tNow >= c.leavePendingUntilMs && tNow - c.lastVehToggleMs >= 300) {
                c.lastVehToggleMs = tNow;
                if (inVeh && hasGetVehUsing && hasLeaveVeh) {
                    const Ref vehicle = A::GET_VEHICLE_PED_IS_USING(c.actor, false);
                    if (valid(vehicle) && A::DOES_ENTITY_EXIST(vehicle)) {
                        if (canBoardAsPassenger && unseated_rider(vehicle, c.actor, player, clones)) {
                            const auto seat = free_passenger_seat(vehicle, hasSeatFree, playerApproach, clones, c.actor, tNow);
                            if (seat) {
                                if (seat_clone(c, vehicle, *seat, tNow)) {
                                    api->log("story_probe: moved unseated rider to free passenger seat");
                                }
                                continue;
                            }
                        }
                        A::TASK_LEAVE_VEHICLE(c.actor, vehicle, 0, Ref{}, 0, 0);
                        if (!dispatched()) continue;
                        c.passengerAimTask = {};
                        const bool keepForPassenger = playerInVeh && same(playerVehicle, vehicle) &&
                            !same(A::GET_PED_IN_VEHICLE_SEAT(vehicle, kDriverSeat), player);
                        if (keepForPassenger) {
                            if (exclusiveDriver.active_for(vehicle, c.actor)) {
                                api->log("story_probe: exclusive driver retained for passenger");
                            }
                        } else {
                            exclusiveDriver.release_driver(c.actor);
                        }
                        if (same(c.actor, boarding.driver)) boarding = {};
                        clear_clone_veh_target(c);
                        c.leavePendingUntilMs = tNow + 2000;
                        c.recentDriverVeh = {};
                        c.recentDriverUntilMs = 0;
                        c.assignedVeh = {};
                        c.assignedSeat = -2;
                        c.assignedVehUntilMs = 0;
                        c.prevPassengerAccel = false;
                        c.shuffleUntilMs = 0;
                        c.wasAiming = false;
                        c.lastAimLock = {};
                        c.aimStickHeld = false;
                        continue;
                    }
                } else if (!inVeh && canBoardAsPassenger && finite(cpos)) {
                    Ref vehicle = find_nearest_vehicle(cpos, kPassengerEntryRadius);
                    std::optional<int> preferredSeat;
                    if (playerInVeh && valid(playerVehicle) && A::DOES_ENTITY_EXIST(playerVehicle)) {
                        const Vec3 playerCarPos = A::GET_ENTITY_COORDS(playerVehicle, true);
                        std::optional<float> otherDistanceSq;
                        if (valid(vehicle) && !same(vehicle, playerVehicle))
                            otherDistanceSq = dist_sq(cpos, A::GET_ENTITY_COORDS(vehicle, true));
                        if (finite(playerCarPos) && prefer_protagonist_vehicle(dist_sq(cpos, playerCarPos), otherDistanceSq)) {
                            preferredSeat = choose_vehicle_seat(playerVehicle, hasSeatFree, playerApproach,
                                                                 player, clones, c.actor, tNow, false,
                                                                 exclusiveDriver.active_for(playerVehicle, c.actor));
                            if (preferredSeat) vehicle = playerVehicle;
                        }
                    }
                    if (valid(vehicle)) {
                        const auto seat = preferredSeat ? preferredSeat :
                            choose_vehicle_seat(vehicle, hasSeatFree, playerApproach, player, clones, c.actor, tNow);
                        if (!seat) {
                            set_status("No free passenger seats");
                            continue;
                        }
                        const bool npcDriverInSeat = (*seat == kDriverSeat) &&
                            driver_seat_can_carjack_npc(vehicle, player, clones, c.actor);
                        char entryLog[128];
                        std::snprintf(entryLog, sizeof(entryLog), "story_probe: %s boarding seat=%d npcDriver=%d",
                                      coop_menu::slot_tag(c.slotId), *seat, int(npcDriverInSeat));
                        api->log(entryLog);
                        const Ref guardedDriver = exclusiveDriver.driver_for(vehicle);
                        const bool returningToGuardedWheel = *seat == kDriverSeat && !npcDriverInSeat &&
                            valid(guardedDriver) && playerInVeh && same(playerVehicle, vehicle);
                        if (*seat != kDriverSeat && same(guardedDriver, c.actor) &&
                            !same(A::GET_PED_IN_VEHICLE_SEAT(vehicle, kDriverSeat), c.actor)) {
                            exclusiveDriver.release_for_vehicle(vehicle);
                        }
                        c.leavePendingUntilMs = 0;
                        c.wasMoving = false;
                        c.wasAiming = false;
                        c.lastTaskHdgRad = -10.0f;
                        if (*seat == kDriverSeat && valid(guardedDriver) && !same(guardedDriver, c.actor)) {
                            exclusiveDriver.claim_driver(vehicle, c.actor);
                        }
                        if (hasVehicleLockStatus) {
                            const auto lock = vehicle_entry_lock_actions(
                                A::GET_VEHICLE_DOOR_LOCK_STATUS(vehicle), *seat, npcDriverInSeat);
                            if (lock.unlock && hasSetVehicleLock) A::SET_VEHICLE_DOORS_LOCKED(vehicle, 1);
                            if (lock.breakWindow && hasRemoveVehicleWindow) A::REMOVE_VEHICLE_WINDOW(vehicle, 0);
                        }
                        // Passengers and unoccupied-car disguised NPC clones seat directly so ambient AI
                        // cannot yank an ally or loop entering/exiting. When an NPC occupies the driver seat,
                        // use TASK_ENTER_VEHICLE with ECF_JACK_ANYONE (9) so P2-P4 carjack just like P1.
                        if (*seat != kDriverSeat || returningToGuardedWheel || (!npcDriverInSeat && c.usesNpcAppearance) || !hasEnterVeh) {
                            if (seat_clone(c, vehicle, *seat, tNow)) lock_clone_ai(c.actor, player, c.usesNpcAppearance);
                        } else {
                            const int enterFlags = npcDriverInSeat ? 9 : 1;
                            A::TASK_ENTER_VEHICLE(c.actor, vehicle, kVehicleEntryTimeoutMs, kDriverSeat, 2.0f, enterFlags);
                            if (dispatched()) {
                                c.footAimTask.forget(c.actor);
                                c.meleeTaskIssued = false;
                                c.targetVeh = vehicle;
                                c.targetSeat = kDriverSeat;
                                c.targetVehUntilMs = tNow + kVehicleEntryTimeoutMs;
                            }
                        }
                        continue;
                    }
                }
            }

            // --- Vehicle control (clone drives whenever in seat -1) ---
            if (inVeh) {
                if (tNow < c.leavePendingUntilMs) continue;
                if (tNow - c.enteredVehAtMs >= 600) {
                    const Ref veh = hasGetVehUsing ? A::GET_VEHICLE_PED_IS_USING(c.actor, false) : Ref{};
                    if (hasGetVehUsing && !dispatched()) continue;
                    const bool canReadSeat = valid(veh) && hasGetSeat;
                    const Ref driver = canReadSeat ? A::GET_PED_IN_VEHICLE_SEAT(veh, kDriverSeat) : Ref{};
                    if (canReadSeat && !dispatched()) continue;
                    const bool cloneIsDriver = same(driver, c.actor);
                    const auto vehicle_combat = [&](bool aim, bool fire, bool cycleWeapon, bool driving, int switchDir,
                                                    bool canUsePassengerTask) {
                        if (cycleWeapon) {
                            cycle_clone_weapon(c, hasGiveWpnCol, hasHasWeapon, hasSetWeapon, hasGetCurWpn,
                                               hasBestWpn, hasHeldWpn, driving, hasWpnGroup, tNow);
                        }
                        if ((aim || fire) && finite(cpos)) {
                            const bool freshAim = !c.wasAiming;
                            c.wasAiming = true;
                            std::uint32_t w = clone_effective_weapon(c, hasGetCurWpn, hasHeldWpn);
                            if (!supports_player_aim(w, hasGunCheck, hasBinocularCheck) &&
                                (freshAim || (driving && tNow - c.lastDriveWeaponAttemptMs >= 350))) {
                                if (driving) c.lastDriveWeaponAttemptMs = tNow;
                                cycle_clone_weapon(c, hasGiveWpnCol, hasHasWeapon, hasSetWeapon, hasGetCurWpn,
                                                   hasBestWpn, hasHeldWpn, driving, hasWpnGroup, tNow);
                                w = clone_effective_weapon(c, hasGetCurWpn, hasHeldWpn);
                            }
                            if (supports_player_aim(w, hasGunCheck, hasBinocularCheck)) {
                                float aimDx = camFx, aimDy = camFy;
                                const Ref target = update_aim_lock(
                                    c.lastAimLock, c.aimStickHeld, c.actor, cpos,
                                    in.aimRight, in.aimUp, camFx, camFy, camRx, camRy,
                                    45.0f, player, clones, hasForward, hasIsDead, friendlyFireEnabled,
                                    hasHumanPed, aimDx, aimDy, switchDir, veh, hasScreenCoord, hasInVeh);
                                Vec3 aimPos{cpos.x + aimDx * 25.0f, cpos.y + aimDy * 25.0f, cpos.z + 0.4f};
                                if (valid(target)) {
                                    Vec3 tp = target_aim_point(target);
                                    if (!finite(tp)) {
                                        if (canUsePassengerTask) c.passengerAimTask.release(c.actor, hasClearTask, tNow);
                                        return;
                                    }
                                    aimPos = tp;
                                } else if (driving && fire && hasForward && valid(veh)) {
                                    const auto forward = horizontal_vehicle_forward(A::GET_ENTITY_FORWARD_VECTOR(veh));
                                    if (forward) aimPos = {cpos.x + forward->x * 25.0f, cpos.y + forward->y * 25.0f, cpos.z + 0.4f};
                                }
                                if (canUsePassengerTask) {
                                    c.passengerAimTask.update(c.actor, target, aimPos, w, hasVehAimPed, hasVehAimCoord, tNow);
                                }
                                if (fire) {
                                    fire_clone_weapon(c, w, aimPos, tNow, hasWpnGroup, hasMaxClip, hasReload, hasWpnEnt,
                                                      hasShootIgnore, hasShootBullet, ammoNatives, infiniteAmmo, target,
                                                      veh, team_aim(target, player, clones, friendlyFireEnabled));
                                }
                            }
                        } else if (c.wasAiming) {
                            c.wasAiming = false;
                            c.lastAimLock = {};
                        }
                        if (canUsePassengerTask) c.passengerAimTask.release(c.actor, hasClearTask, tNow);
                    };
                    if (cloneIsDriver) {
                        c.passengerAimTask = {};
                        if (!same(c.driveTaskVehicle, veh)) {
                            c.driveTaskVehicle = veh;
                            c.lastDriveAction = -1;
                            c.driveSpeed = {};
                            c.currentSteerBias = 0.0f;
                        }
                        c.prevPassengerAccel = false;
                        c.shuffleUntilMs = 0;
                        if (same(c.targetVeh, veh) && c.targetSeat == kDriverSeat) {
                            clear_clone_veh_target(c);
                        }
                        Vec3 fw{};
                        bool haveForward = false;
                        if (hasForward) {
                            fw = A::GET_ENTITY_FORWARD_VECTOR(veh);
                            haveForward = dispatched() && finite(fw) && (fw.x != 0.0f || fw.y != 0.0f || fw.z != 0.0f);
                        }
                        float fwdSpeed = c.driveSpeed.forward;
                        if (haveForward) {
                            std::optional<Vec3> velocity;
                            if (hasEntityVelocity) {
                                const auto v = shvi::invoke<Vec3>(kGetEntityVelocity, veh.lo, veh.hi);
                                if (dispatched() && finite(v)) velocity = v;
                            }
                            if (!velocity && hasEntitySpeedVector) {
                                // The build's SDK metadata labels the two entity cells as a vector.
                                const auto v = shvi::invoke<Vec3>(kGetEntitySpeedVector, veh.lo, veh.hi, false);
                                if (dispatched() && finite(v)) velocity = v;
                            }
                            const auto vp = A::GET_ENTITY_COORDS(veh, true);
                            const auto position = dispatched() && finite(vp) ? std::optional{vp} : std::nullopt;
                            fwdSpeed = c.driveSpeed.sample(fw, velocity, position, tNow);
                        }

                        const bool keyboard = device == InputDevice::Keyboard;
                        const auto buttons = device_shortcuts(device, padStates, padConnected, winmmPads);
                        const bool combatEnabled = !navigating && !appearanceRequest;
                        const auto combat = coop_shortcuts::driver_combat(
                            buttons, menuShortcut, keyboard, in.aim, in.fire, in.handbrake, combatEnabled);
                        int action = 0;
                        if (combat.handbrake) {
                            action = 6; // handbrake (sets 0x281E61A5 = 1.0f)
                        } else if (in.throttle > 0.15f) {
                            // Build 1794606036: actions 9 and 34 use the same centered steering
                            // helper with 0.5 and 1.0 throttle, respectively.
                            if (!hasSteerBias && in.steerLeft) action = 7;
                            else if (!hasSteerBias && in.steerRight) action = 8;
                            else action = (in.boost || in.throttle > 0.65f) ? 34 : 9;
                        } else if (in.brake > 0.15f && fwdSpeed > 1.5f) {
                            action = 24; // foot brake with a centered steering request
                        } else if (in.brake > 0.15f) {
                            // When SET_VEHICLE_STEER_BIAS is available, use straight reverse (28)
                            // so steering is not doubled by actions 13/14.
                            action = hasSteerBias ? 28 : (in.steerLeft ? 13 : (in.steerRight ? 14 : 28));
                        } else if (!hasSteerBias && in.steerLeft) {
                            action = 4;
                        } else if (!hasSteerBias && in.steerRight) {
                            action = 5;
                        }

                        // Keep a temp action alive to retain driver control while rolling or parked.
                        // Action 40 runs the centered steering helper without writing pedal values.
                        // Clear the pedals explicitly while coasting. Action 24 applies the foot brake.
                        constexpr int kCenteredSteeringAction = 40;
                        const bool coastWithCenteredSteering = hasVehicleControlFloat && action == 0;
                        const bool releasedThrottle = !keyboard && hasVehTempAction &&
                            driver_released_throttle(c.lastDriveAction, action);
                        if (hasVehTempAction) {
                            // Reissuing the native replaces the engine's script-task record.
                            // Renew before the timeout and apply input changes immediately.
                            if (refresh_driver_task(c.lastDriveAction, action, c.lastVehActionMs, tNow)) {
                                const int tempAction = action != 0 ? action :
                                    (coastWithCenteredSteering ? kCenteredSteeringAction : 1);
                                A::TASK_VEHICLE_TEMP_ACTION(c.actor, veh, tempAction, kDriveTaskDurationMs);
                                if (dispatched()) {
                                    c.lastDriveAction = action;
                                    c.lastVehActionMs = tNow;
                                }
                            }
                            if (coastWithCenteredSteering) {
                                // The native rotates the 64-bit selector by 32 bits and adds flag
                                // 0x1000. Mode 2 gives the same flags as SET_VEHICLE_STEER_BIAS.
                                constexpr std::uint64_t kThrottleChannel = 0xEA0151DC00000000ull;
                                constexpr std::uint64_t kBrakeChannel = 0x0E83633C00000000ull;
                                constexpr std::uint64_t kHandbrakeChannel = 0x281E61A500000000ull;
                                constexpr int kScriptInputMode = 2;
                                using shvi::nativedb::_UNNAMED::_0x67ECBD982B3D09A5;
                                _0x67ECBD982B3D09A5(veh, kThrottleChannel, 0.0f, kScriptInputMode);
                                _0x67ECBD982B3D09A5(veh, kBrakeChannel, 0.0f, kScriptInputMode);
                                _0x67ECBD982B3D09A5(veh, kHandbrakeChannel, 0.0f, kScriptInputMode);
                            }
                        }
                        // Apply speed-sensitive, rate-limited steering after each task refresh.
                        const float targetBias = vehicle_steer_bias(in.steer, fwdSpeed);
                        c.currentSteerBias = step_vehicle_steer(c.currentSteerBias, targetBias, dt, releasedThrottle);
                        if (hasSteerBias) {
                            A::SET_VEHICLE_STEER_BIAS(veh, c.currentSteerBias);
                        }

                        const bool cycle = combatEnabled && (keyboard ? in.weaponCyclePressed :
                            (in.jumpPressed && !buttons.camera() && !buttons.menu(menuShortcut)));
                        const int switchDir = keyboard ? in.manualSwitchDir :
                            (buttons.right && !c.prevDriverDpadRight ? 1 :
                             buttons.left && !c.prevDriverDpadLeft ? -1 : 0);
                        c.prevDriverDpadLeft = buttons.left;
                        c.prevDriverDpadRight = buttons.right;
                        vehicle_combat(combat.aim, combat.fire, cycle, true, switchDir, false);
                    } else {
                        c.currentSteerBias = 0.0f;
                        c.driveSpeed = {};
                        c.lastDriveAction = -1;
                        c.driveTaskVehicle = {};
                        const bool inFrontPassenger = valid(veh) && hasGetSeat &&
                            same(A::GET_PED_IN_VEHICLE_SEAT(veh, kFrontPassengerSeat), c.actor);
                        const bool driverSeatOpen = inFrontPassenger &&
                            seat_free(veh, kDriverSeat, hasSeatFree) &&
                            !seat_reserved(veh, kDriverSeat, playerApproach, clones, c.actor, tNow);
                        const bool cloneAccelDown = in.accel && !in.aim;
                        if (should_shuffle_to_driver(inFrontPassenger, driverSeatOpen, cloneAccelDown,
                                                     c.prevPassengerAccel, tNow, c.shuffleUntilMs)) {
                            if ((playerInVeh && same(playerVehicle, veh)) || valid(exclusiveDriver.driver_for(veh))) {
                                exclusiveDriver.claim_driver(veh, c.actor);
                            }
                            if (hasShuffleSeat) {
                                A::TASK_SHUFFLE_TO_NEXT_VEHICLE_SEAT(c.actor, veh, kDriverSeat);
                            } else {
                                A::SET_PED_INTO_VEHICLE(c.actor, veh, kDriverSeat);
                            }
                            if (!dispatched()) continue;
                            c.passengerAimTask = {};
                            c.wasAiming = false;
                            c.lastAimLock = {};
                            c.targetVeh = veh;
                            c.targetSeat = kDriverSeat;
                            c.targetVehUntilMs = tNow + 2200;
                            c.shuffleUntilMs = c.targetVehUntilMs;
                            char shuffleLog[96];
                            std::snprintf(shuffleLog, sizeof(shuffleLog),
                                          "story_probe: %s voluntary shuffle to driver seat",
                                          coop_menu::slot_tag(c.slotId));
                            api->log(shuffleLog);
                            continue;
                        }
                        if (tNow < c.shuffleUntilMs) {
                            continue;
                        }
                        if (same(c.targetVeh, veh) && c.targetSeat == kDriverSeat) clear_clone_veh_target(c);
                        bool canUsePassengerTask = false;
                        if (canReadSeat && (in.aim || in.fire || c.passengerAimTask.issued)) {
                            const int cached = same(c.passengerAimTask.vehicle, veh) ? c.passengerAimTask.seat : -2;
                            const auto seat = inFrontPassenger ? std::optional{kFrontPassengerSeat} :
                                occupied_passenger_seat(veh, c.actor, hasMaxPass, cached);
                            if (seat) {
                                c.passengerAimTask.update_seat(veh, *seat);
                                canUsePassengerTask = *seat >= 0;
                            }
                        }
                        vehicle_combat(in.aim, in.fire, in.weaponCyclePressed, false, in.manualSwitchDir, canUsePassengerTask);
                    }
                }
                continue;
            }
            c.prevPassengerAccel = false;
            c.shuffleUntilMs = 0;
            c.currentSteerBias = 0.0f;

            if (in.weaponCyclePressed) {
                cycle_clone_weapon(c, hasGiveWpnCol, hasHasWeapon, hasSetWeapon, hasGetCurWpn,
                                   hasBestWpn, hasHeldWpn, false, hasWpnGroup, tNow);
            }

            // --- Aiming, strafing and firing on foot (always-on clone auto-aim) ---
            if ((in.aim || in.fire) && finite(cpos)) {
                c.wasAiming = true;
                if (hasMoveRate) A::SET_PED_MOVE_RATE_OVERRIDE(c.actor, 1.0f);
                const auto aim_replaced_walk = [&] {
                    c.wasMoving = false;
                    c.smoothedPace = 0.0f;
                    c.stopDecelUntilMs = 0;
                };

                float aimDx = camFx, aimDy = camFy;
                const Ref target = update_aim_lock(
                    c.lastAimLock, c.aimStickHeld, c.actor, cpos,
                    in.aimRight, in.aimUp, camFx, camFy, camRx, camRy,
                    42.0f, player, clones, hasForward, hasIsDead, friendlyFireEnabled, hasHumanPed,
                    aimDx, aimDy, in.manualSwitchDir);
                Vec3 aimPos{cpos.x + aimDx * 25.0f, cpos.y + aimDy * 25.0f, cpos.z + 0.45f};
                if (valid(target)) {
                    Vec3 tp = target_aim_point(target);
                    if (finite(tp)) aimPos = tp;
                }

                std::uint32_t w = clone_effective_weapon(c, hasGetCurWpn, hasHeldWpn);
                const bool armedNow = is_firearm_weapon(w);

                if (!armedNow) {
                    // Unarmed melee attack against closest foe in front
                    if (in.fire && valid(target) && hasCombatPed &&
                        (!c.meleeTaskIssued || tNow - c.lastMeleeTaskMs >= 2000)) {
                        A::TASK_COMBAT_PED(c.actor, target, 0, 0, 0, 0);
                        if (dispatched()) {
                            c.footAimTask.forget(c.actor);
                            c.meleeTaskIssued = true;
                            c.lastMeleeTaskMs = tNow;
                            aim_replaced_walk();
                        }
                    }
                    continue;
                }

                if (hasHeading) {
                    float aimHdg = wrap_rad(std::atan2(-(aimPos.x - cpos.x), aimPos.y - cpos.y));
                    A::SET_ENTITY_HEADING(c.actor, aimHdg);
                }

                const bool instantAim = !valid(target) || team_aim(target, player, clones, friendlyFireEnabled);
                // Strafe while aiming, or hold aim stance with arms up when standing still
                if (hasAimWalkTask) {
                    const Vec3 move{camFx * in.moveFwd + camRx * in.moveRight,
                                    camFy * in.moveFwd + camRy * in.moveRight, 0.0f};
                    c.footAimTask.update(c.actor, cpos, aimPos, move, target, w, instantAim, tNow, 3500);
                    if (valid(c.footAimTask.actor)) {
                        c.meleeTaskIssued = false;
                        aim_replaced_walk();
                    }
                }

                if (in.fire) {
                    fire_clone_weapon(c, w, aimPos, tNow, hasWpnGroup, hasMaxClip, hasReload, hasWpnEnt,
                                      hasShootIgnore, hasShootBullet, ammoNatives, infiniteAmmo, target);
                }
                continue;
            }

            c.wasAiming = false;
            c.lastAimLock = {};
            const bool hadAimTask = c.footAimTask.forget(c.actor);
            const bool hadMeleeTask = std::exchange(c.meleeTaskIssued, false);
            if (in.jumpPressed && hasJump && (tNow - c.lastJumpMs > 700)) {
                c.lastJumpMs = tNow;
                if (hasMoveRate) A::SET_PED_MOVE_RATE_OVERRIDE(c.actor, 1.0f);
                c.wasMoving = false;
                c.smoothedPace = 0.0f;
                c.stopDecelUntilMs = 0;
                A::TASK_JUMP(c.actor, false);
                continue;
            }
            if (c.lastJumpMs && tNow - c.lastJumpMs < 350) continue;

            const float inputMag = std::min(1.0f, std::hypot(in.moveFwd, in.moveRight));
            const bool walkReplacesAim = mode == MoveMode::Anim && hasWalkTask && inputMag > 0.08f && finite(cpos);
            if ((hadAimTask || hadMeleeTask) && !walkReplacesAim && hasStand) A::TASK_STAND_STILL(c.actor, -1);
            if (inputMag > 0.08f && finite(cpos)) {
                c.stopDecelUntilMs = 0;
                float dx = camFx * in.moveFwd + camRx * in.moveRight;
                float dy = camFy * in.moveFwd + camRy * in.moveRight;
                const float length = std::hypot(dx, dy);
                dx /= length;
                dy /= length;
                const float heading = wrap_rad(std::atan2(-dx, dy));
                const float targetPace = desired_walk_pace(inputMag, in.sprint, in.walk || classicWalk);
                const float paceAlpha = 1.0f - std::exp(-(targetPace > c.smoothedPace ? 12.0f : 16.0f) * dt);
                c.smoothedPace = c.wasMoving
                    ? (c.smoothedPace + (targetPace - c.smoothedPace) * paceAlpha)
                    : targetPace;

                if (mode == MoveMode::Anim && hasWalkTask) {
                    if (refresh_walk_task(c, heading, targetPace, tNow)) {
                        // Avoid approaching the end of a short path while sprinting.
                        const float reach = movement_lookahead(classicWalk, in.sprint);
                        const Vec3 dest{cpos.x + dx * reach, cpos.y + dy * reach, cpos.z};
                        const bool reverse = c.wasMoving && c.lastTaskHdgRad >= 0.0f &&
                            angle_diff_rad(heading, c.lastTaskHdgRad) > 1.2f;
                        if (reverse && hasStraightWalkTask) {
                            A::TASK_GO_STRAIGHT_TO_COORD(c.actor, dest.x, dest.y, dest.z, targetPace,
                                                        0, -1, 0, heading, 0.5f, 0);
                        } else {
                            A::TASK_GO_TO_COORD_ANY_MEANS(c.actor, dest, targetPace, Ref{}, false, 0, 0.0f);
                        }
                        c.lastWalkTaskMs = tNow;
                        c.lastTaskHdgRad = heading;
                        c.lastWalkPace = targetPace;
                    }
                    if (hasDesHeading) A::SET_PED_DESIRED_HEADING(c.actor, heading);
                    if (hasDesBlend) A::SET_PED_DESIRED_MOVE_BLEND_RATIO(c.actor, c.smoothedPace);
                } else {
                    const float speed = classicWalk && !in.sprint ? 1.2f : (in.sprint ? 6.5f : 2.4f) * inputMag;
                    const Vec3 next{cpos.x + dx * speed * dt, cpos.y + dy * speed * dt, cpos.z};
                    teleport_ped_safe(c.actor, next);
                    if (hasHeading) A::SET_ENTITY_HEADING(c.actor, heading);
                }
                c.wasMoving = true;
            } else if (c.wasMoving) {
                c.wasMoving = false;
                c.lastTaskHdgRad = -10.0f;
                c.smoothedPace = 0.0f;
                c.stopDecelUntilMs = 0;
                if (mode == MoveMode::Anim) {
                    if (hasDesBlend) A::SET_PED_DESIRED_MOVE_BLEND_RATIO(c.actor, 0.0f);
                    if (hasStand) A::TASK_STAND_STILL(c.actor, -1);
                    else if (hasClearTask) A::CLEAR_PED_TASKS(c.actor, false, false);
                }
            }
        }

        // Keep overhead player badges visible while the co-op menu is open.
        if (menuAvailable) {
            reticles.clear();
            indicators.refresh(player, playerInVeh, clones, cloneInVehList,
                               healthAvailable && healthBars != coop_health::Mode::Off, dt);
            int players = 0;
            for (std::size_t i = 0; i < indicators.slots.size(); ++i)
                if (valid(indicators.slots[i].actor)) players |= 1 << i;
            if (loggedMode != healthBars || loggedPlayers != players) {
                char msg[112];
                std::snprintf(msg, sizeof(msg), "story_probe: Health Bars=%s active slots=%c%c%c%c health natives=%s",
                              coop_health::labels[static_cast<unsigned>(healthBars)],
                              players & 1 ? '1' : '-', players & 2 ? '2' : '-',
                              players & 4 ? '3' : '-', players & 8 ? '4' : '-', healthAvailable ? "yes" : "no");
                api->log(msg);
                loggedMode = healthBars;
                loggedPlayers = players;
            }
            if (ammoDisplay && players)
                indicators.sample_ammo(equippedP1, protDeadNow, infiniteAmmo, ammoNatives,
                                       hasGetCurWpn, hasHeldWpn, hasGunCheck, tNow, &clones);
            if (players && (ammoDisplay || coop_health::hud(healthBars)))
                append_health_hud(reticles, indicators, coop_health::hud(healthBars));
            constexpr std::int32_t kSkelHeadHash = static_cast<std::int32_t>(0x34C53E77u); // skel_head in build 1794606036
            const auto append_head_badge = [&](Ref ped, bool inVehNow, shvi::ui::Color accent, const char* label,
                                               const coop_health::Gauge& gauge) {
                if (!hasScreenCoord || !valid(ped)) return;
                const Vec3 basePos = A::GET_ENTITY_COORDS(ped, true);
                if (!finite(basePos)) return;
                Vec3 anchor{basePos.x, basePos.y, basePos.z + (inVehNow ? 0.95f : 1.05f)};
                if (hasBoneIndex && hasBonePos) {
                    const std::int32_t headIdx = A::GET_ENTITY_BONE_INDEX_BY_NAME(ped, kSkelHeadHash);
                    if (headIdx >= 0) {
                        const Vec3 headPos = A::GET_WORLD_POSITION_OF_ENTITY_BONE(ped, headIdx);
                        if (finite(headPos) && dist_sq(headPos, basePos) < 4.0f) {
                            anchor = Vec3{headPos.x, headPos.y, headPos.z + (inVehNow ? 0.40f : 0.32f)};
                        }
                    }
                }
                float sx = 0.0f, sy = 0.0f;
                if (!A::GET_SCREEN_COORD_FROM_WORLD_COORD(anchor, shvi_p2u(&sx), shvi_p2u(&sy))) return;
                if (sx < 0.02f || sx > 0.98f || sy < 0.03f || sy > 0.96f) return;

                append_badge(reticles, sx, sy, accent, label, gauge, healthBars);
            };

            for (std::size_t i = 0; i < indicators.slots.size(); ++i) {
                const auto& slot = indicators.slots[i];
                append_head_badge(slot.actor, slot.inVehicle, kPlayerColors[i], coop_menu::kPlayerTags[i], slot.gauge);
            }

            if (hasScreenCoord && !menu.IsOpen()) {
                const auto append_lock_reticle = [&](Ref target, shvi::ui::Color color, const char* tag) {
                    if (!valid(target) || !A::DOES_ENTITY_EXIST(target)) return;
                    const Vec3 tp = target_aim_point(target);
                    if (!finite(tp)) return;
                    float sx = 0.0f, sy = 0.0f;
                    if (A::GET_SCREEN_COORD_FROM_WORLD_COORD(tp, shvi_p2u(&sx), shvi_p2u(&sy)) &&
                        sx >= 0.02f && sx <= 0.98f && sy >= 0.02f && sy <= 0.98f) {
                        coop_menu::Menu::AppendReticle(reticles, sx, sy, color, tag);
                    }
                };
                if ((coopCam.active || assistPassengerAim) && valid(protCombat.aimLock)) {
                    append_lock_reticle(protCombat.aimLock, {80, 235, 255, 235},
                                        assistPassengerAim ? "P1" : protCombat.usingKeyboard ? "P1 [Q/E]" : "P1 [LB/RB]");
                }
                for (const auto& c : clones) {
                    if (c.wasAiming && valid(c.lastAimLock) && c.slotId < 3) {
                        append_lock_reticle(c.lastAimLock, kPlayerColors[c.slotId + 1], coop_menu::slot_tag(c.slotId));
                    }
                    if (c.underCloseAttack && valid(c.actor) && A::DOES_ENTITY_EXIST(c.actor) && c.slotId < 3) {
                        const Vec3 cp = A::GET_ENTITY_COORDS(c.actor, true);
                        float sx = 0.0f, sy = 0.0f;
                        if (finite(cp) &&
                            A::GET_SCREEN_COORD_FROM_WORLD_COORD(Vec3{cp.x, cp.y, cp.z + 1.05f},
                                                                 shvi_p2u(&sx), shvi_p2u(&sy)) &&
                            sx >= 0.02f && sx <= 0.90f && sy >= 0.05f && sy <= 0.95f) {
                            char promptText[48];
                            std::snprintf(promptText, sizeof(promptText), "%s: Square/X/Space break free!", coop_menu::slot_tag(c.slotId));
                            reticles.push_back({shvi::ui::DrawCmd::Text, sx, sy, 0, 0, {255, 230, 80, 255}, promptText});
                        }
                    }
                }
            }
            if (!reticles.empty()) shvi::ui::Submit(menuRenderer, reticles);
        }
    }
}

} // namespace

extern "C" SHVI_PLUGIN_EXPORT int shvi_plugin_load(const shvi_api* api) {
    if (!shvi_api_compatible(api) || !api->native_exists ||
        !SHVI_API_HAS(api, native_call_succeeded) || !api->native_call_succeeded)
        return SHVI_E_ABI_MISMATCH;
    shvi::api() = api;
    const char* demo = std::getenv("LARP_COOP_DEMO");
    g_demoEnabled = demo && std::string_view(demo) == "1";
    if (SHVI_API_HAS(api, keyboard_register) && api->keyboard_register) {
        g_keyboardRegistered = api->keyboard_register(&on_key, nullptr) == SHVI_OK;
    }
    api->log("story_probe: loaded (actor lifecycle, co-op ABI 1.8)");
    if (g_demoEnabled) api->log("story_probe: main input transfer enabled for testing");
    return api->script_register(SHVI_THIS_MODULE, run, nullptr);
}
