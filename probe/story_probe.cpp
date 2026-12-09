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
    bool accel = false;
    bool reverse = false;
    bool steerLeft = false;
    bool steerRight = false;
    bool handbrake = false;
    bool boost = false;
};

struct CloneSlot {
    Ref actor{};
    std::size_t slotId = 0;
    InputDevice device = InputDevice::None;
    bool usesNpcAppearance = false;
    Ref persChar{};
    std::string characterName = "Jason";
    std::uint32_t npcRelationship = 0;
    bool npcBlockedEvents = false;
    bool wasMoving = false;
    bool wasInVeh = false;
    bool wasAiming = false;
    bool armed = false;
    float lastTaskHdgRad = -10.0f;
    float lastWalkPace = 0.0f;
    int lastDriveAction = -1;
    Vec3 lastVehPos{};
    std::uint64_t lastVehPosMs = 0;
    std::uint64_t deadSinceMs = 0;
    std::uint64_t reviveGraceUntilMs = 0;
    bool isDowned = false;
    std::uint64_t enteredVehAtMs = 0;
    std::uint64_t lastWalkTaskMs = 0;
    std::uint64_t lastVehActionMs = 0;
    std::uint64_t lastVehToggleMs = 0;
    std::uint64_t leavePendingUntilMs = 0;
    std::uint64_t lastJumpMs = 0;
    std::uint64_t lastBreakFreeMs = 0;
    std::uint64_t lastAiLockMs = 0;
    bool underCloseAttack = false;
    // Combat & weapon state
    int weaponIdx = -1; // -1 = unarmed
    std::uint32_t lastEquippedWeapon = 0;
    std::uint32_t pendingEquipWeapon = 0;
    std::uint64_t pendingEquipUntilMs = 0;
    std::vector<std::uint32_t> extraWeapons;
    std::uint32_t clipWeapon = 0;
    int clipAmmoLeft = 0;
    std::uint64_t reloadUntilMs = 0;
    std::uint64_t lastShotMs = 0;
    std::uint64_t lastAimTaskMs = 0;
    std::uint64_t lastAimSwitchMs = 0;
    std::uint64_t lastPickupCheckMs = 0;
    Vec3 lastAimGo{};
    Vec3 lastAimTarget{};
    bool lastAimWalking = false;
    Ref lastAimLock{};
    Ref targetVeh{};
    int targetSeat = -2;
    std::uint64_t targetVehUntilMs = 0;
    Ref assignedVeh{};
    int assignedSeat = -2;
    std::uint64_t assignedVehUntilMs = 0;
};

struct ProtagonistCombatState {
    Ref aimLock{};
    std::uint64_t lastShotMs = 0;
    std::uint64_t lastSwitchMs = 0;
    std::uint64_t lastAimTaskMs = 0;
    Vec3 lastAimGo{};
    Vec3 lastAimTarget{};
    bool lastAimWalking = false;
    bool wasAiming = false;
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
    return std::find_if(clones.begin(), clones.end(), [slotId](const CloneSlot& clone) {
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

bool set_demo_target(std::size_t target) {
    if (target == g_demoTarget) return true;
    if (!SetEnvironmentVariableA("LARP_COOP_DEMO_REDIRECT", target ? "1" : "0")) {
        shvi::api()->log("story_probe: demo controller handoff failed");
        return false;
    }
    g_demoTarget = target;
    return true;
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

// Shared camera for the story player and the clone.
struct CoopCamera {
    bool supported = false;
    bool active = false;
    bool hasPose = false;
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
        shvi::invoke<std::int32_t>(kPublishCoopView, static_cast<const CoopCameraView*>(nullptr),
                                  static_cast<CoopCameraView*>(nullptr));
        active = false;
        renderConfirmed = false;
        shvi::api()->log("story_probe: coop camera released to gameplay");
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

        float posAlpha   = 1.0f - std::exp(-5.5f * dt);
        float pitchAlpha = 1.0f - std::exp(-12.0f * dt);
        lookAt = lerp_vec3(lookAt, desiredLook, posAlpha);
        currentRadius = currentRadius + (targetRadius - currentRadius) * posAlpha;
        currentPitch  = currentPitch  + (targetPitch  - currentPitch)  * pitchAlpha;
        fov = fov + (targetFov - fov) * posAlpha;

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

bool delete_clone(Ref& actor) {
    Ref ref = actor;
    if (A::DOES_ENTITY_EXIST(ref)) {
        A::DELETE_PED(shvi_p2u(&ref));
        if (A::DOES_ENTITY_EXIST(actor)) return false;
    }
    actor = {};
    return true;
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

struct CloneSpawnObservation {
    void start(Ref player, float distance) {
        model = 0;
        previous = {};
        nextPollMs = 0;
        if (!shvi::native_exists("GET_ENTITY_FORWARD_VECTOR") || !shvi::native_exists("IS_PED_A_PLAYER")) return;
        const auto pos = A::GET_ENTITY_COORDS(player, true);
        const auto forward = A::GET_ENTITY_FORWARD_VECTOR(player);
        origin = {pos.x + forward.x * distance, pos.y + forward.y * distance, pos.z + forward.z * distance};
        if (!finite(origin) || !read_peds(before)) return;
        owner = player;
        model = trainer::ModelOf(player);
    }

    template <typename Tracked>
    Ref poll(Ref player, std::uint64_t now, const Tracked& alreadyTracked) {
        if (!model || !same(owner, player) || now < nextPollMs) return {};
        nextPollMs = now + 250;
        Ref candidate{};
        if (read_peds(current)) {
            for (Ref ped : current) {
                if (!is_owned_clone(ped, player) || alreadyTracked(ped) ||
                    trainer::ModelOf(ped) != model || A::IS_PED_A_PLAYER(ped) ||
                    std::any_of(before.begin(), before.end(), [ped](Ref old) { return same(ped, old); })) continue;
                if (!(dist_sq(origin, A::GET_ENTITY_COORDS(ped, true)) <= 4.0f)) continue;
                if (valid(candidate) && !same(candidate, ped)) {
                    candidate = {};
                    break;
                }
                candidate = ped;
            }
        }
        const Ref confirmed = same(previous, candidate) ? candidate : Ref{};
        previous = candidate;
        return confirmed;
    }

private:
    static bool read_peds(std::vector<Ref>& peds) {
        const int count = shvi::world_get_all(SHVI_ENTITY_PED, nullptr, 0);
        if (count < 0) return false;
        peds.resize(static_cast<std::size_t>(count) + 32);
        const int read = shvi::world_get_all(SHVI_ENTITY_PED, peds.data(), static_cast<int>(peds.size()));
        if (read < 0 || static_cast<std::size_t>(read) > peds.size()) return false;
        peds.resize(read);
        return true;
    }

    Ref owner{};
    Ref previous{};
    Vec3 origin{};
    std::uint64_t model = 0;
    std::uint64_t nextPollMs = 0;
    std::vector<Ref> before;
    std::vector<Ref> current;
};

bool start_spawn(std::unique_ptr<trainer::Trainer>& sample, CloneSpawnObservation& observation,
                 Ref player, const char* tag) {
    sample = std::make_unique<trainer::Trainer>();
    sample->settings.showStatus = false;
    sample->Refresh();
    sample->Tick();
    auto feat = sample->Find("spawn.clone");
    if (const auto* distance = sample->Find("spawn.distance")) observation.start(player, distance->f);
    if (!feat || !sample->Activate(*feat)) {
        shvi::api()->log("story_probe: spawn.clone unavailable");
        sample.reset();
        return false;
    }
    log_pos(tag, A::GET_ENTITY_COORDS(player, true));
    return true;
}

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

InputDevice cycle_device_for_clone(const std::vector<CloneSlot>& clones, int idx,
                                   const bool padConnected[4], const WinMmPadInfo winmm[kMaxWinMmPads], InputDevice primary) {
    constexpr InputDevice kOrder[] = {
        InputDevice::Pad0, InputDevice::Pad1, InputDevice::Pad2, InputDevice::Pad3,
        InputDevice::Joy0, InputDevice::Joy1, InputDevice::Joy2, InputDevice::Joy3,
        InputDevice::Keyboard, InputDevice::None
    };
    constexpr int kCount = static_cast<int>(sizeof(kOrder) / sizeof(kOrder[0]));
    int cur = 0;
    for (int i = 0; i < kCount; ++i) {
        if (kOrder[i] == clones[idx].device) { cur = i; break; }
    }
    for (int step = 1; step <= kCount; ++step) {
        InputDevice cand = kOrder[(cur + step) % kCount];
        if (cand != primary && is_device_available(cand, padConnected, winmm) && !device_in_use(clones, cand, idx)) {
            return cand;
        }
    }
    return clones[idx].device;
}

CloneInput read_device_input(InputDevice dev, const XInputState padStates[4], const bool padConnected[4],
                             const WinMmPadInfo winmm[kMaxWinMmPads],
                             bool prevJump[static_cast<int>(InputDevice::Count)],
                             bool prevVehToggle[static_cast<int>(InputDevice::Count)],
                             bool prevWeaponCycle[static_cast<int>(InputDevice::Count)],
                             bool prevInteract[static_cast<int>(InputDevice::Count)] = nullptr) {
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
        in.aim        = !ctrl && (key_down(kVkRButton) || key_down(kVkC));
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
        interactDown  = !ctrl && key_down('E');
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
            in.boost      = in.accel && ((b & (1u << 5)) != 0);
            jumpDown      = (b & 1u) != 0;
            vehDown       = (b & (1u << 3)) != 0;
            wpnDown       = (b & (1u << 4)) != 0;
            interactDown  = (b & (1u << 2)) != 0;
        }
    }

    in.jumpPressed        = jumpDown && !prevJump[dIdx];
    in.vehTogglePressed   = vehDown && !prevVehToggle[dIdx];
    in.weaponCyclePressed = wpnDown && !prevWeaponCycle[dIdx];
    if (prevInteract) {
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

struct GamepadMenuEvents {
    bool toggleMenu = false;
    bool up = false;
    bool down = false;
    bool left = false;
    bool right = false;
    bool select = false;
    bool back = false;
};

struct GamepadMenuPoller {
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
        prevToggle = prevUp = prevDown = prevLeft = prevRight = prevSelect = prevBack = true;
        upRepeatAt = downRepeatAt = 0;
    }

    GamepadMenuEvents poll(const XInputState padStates[4], const bool padConnected[4],
                           const WinMmPadInfo winmm[kMaxWinMmPads], std::uint64_t now,
                           bool dpadOnlyNav = false) {
        bool toggle = false, up = false, down = false, left = false, right = false, select = false, back = false;
        for (int s = 0; s < 4; ++s) {
            if (!padConnected[s]) continue;
            const auto& gp = padStates[s].Gamepad;
            const std::uint16_t b = gp.wButtons;
            const float lx = normalize_stick(gp.sThumbLX, kXInputLeftDeadzone);
            const float ly = normalize_stick(gp.sThumbLY, kXInputLeftDeadzone);
            // Open/close Co-op menu with RB+D-Pad Left or L3+R3 (never touches Share/Back/Map)
            toggle |= (((b & kXInputRightShoulder) != 0) && ((b & kXInputDpadLeft) != 0)) ||
                      (((b & kXInputLeftThumb) != 0) && ((b & kXInputRightThumb) != 0));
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
            // DS4/DualSense: bit1=Cross, bit2=Circle, bit4=L1, bit5=R1, bit10=L3, bit11=R3
            toggle |= (((b & (1u << 5)) != 0) && povLeft) ||
                      (((b & (1u << 10)) != 0) && ((b & (1u << 11)) != 0));
            up     |= povUp || (!dpadOnlyNav && ly > 0.55f);
            down   |= povDown || (!dpadOnlyNav && ly < -0.55f);
            left   |= povLeft || ((b & (1u << 4)) != 0) || (!dpadOnlyNav && lx < -0.55f);
            right  |= povRight || ((b & (1u << 5)) != 0) || (!dpadOnlyNav && lx > 0.55f);
            select |= (b & (1u << 1)) != 0;
            back   |= (b & (1u << 2)) != 0;
        }

        GamepadMenuEvents ev{};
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

bool keyboard_gameplay_active() {
    if (key_down(kVkCtrl)) return false;
    return key_down(kVkW) || key_down(kVkA) || key_down(kVkS) || key_down(kVkD) ||
           key_down(kVkSpace) || key_down(kVkLShift) || key_down(kVkF) ||
           key_down(kVkLButton) || key_down(kVkRButton) || key_down(kVkTab) ||
           key_down('E') || key_down('R');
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

std::uint32_t clone_current_weapon(Ref ped, bool hasGetCurWpn, bool hasHeldWpn = false) {
    if (!valid(ped)) return 0;
    if (hasGetCurWpn) {
        std::uint32_t w = 0;
        if (A::GET_CURRENT_PED_WEAPON(ped, shvi_p2u(&w), 0, false) && is_firearm_weapon(w)) return w;
    }
    if (hasHeldWpn) {
        const std::uint32_t h = A::_GET_PED_CURRENT_HELD_WEAPON(ped);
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
        if (ammoType != 0) A::SET_PED_AMMO_BY_TYPE(ped, ammoType, 250, 0);
    }
    if (hasRefill) A::_REFILL_AMMO_IN_CURRENT_PED_WEAPON(ped);
}

void arm_clone(CloneSlot& c, bool hasGiveCollection, std::uint32_t loadoutHash = 0x0541F4BDu) {
    if (!valid(c.actor) || !A::DOES_ENTITY_EXIST(c.actor)) return;
    if (hasGiveCollection) {
        // Apply a verified armed loadout from GTA VI scripts (e.g. LO_BIL_FINAL_JASON).
        A::_GIVE_WEAPON_COLLECTION_TO_PED(c.actor, loadoutHash, 0x066532DDu);
    }
    c.armed = true;
}

std::uint32_t loadout_for_weapon_group(std::uint32_t weaponHash, bool hasWpnGroup) {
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

void set_clone_weapon(CloneSlot& c, std::size_t cloneNumber, std::uint32_t selectedHash, std::uint64_t now,
                      bool hasGiveCollection, bool hasSetWeapon, bool hasBestWpn,
                      bool hasSetAmmoByType, bool hasRecAmmo, bool hasRefill) {
    if (!valid(c.actor)) return;
    const std::uint32_t unarmed = joaat("WEAPON_UNARMED");
    if (!is_firearm_weapon(selectedHash) || selectedHash == 0xAFEF2A99u) {
        c.weaponIdx = -1;
        c.lastEquippedWeapon = 0;
        c.pendingEquipWeapon = 0;
        c.pendingEquipUntilMs = 0;
        if (hasSetWeapon) A::SET_CURRENT_PED_WEAPON(c.actor, unarmed, true, 0, false, false, 4);
        char msg[96];
        std::snprintf(msg, sizeof(msg), "Clone %zu: Unarmed", cloneNumber);
        set_status(msg);
        return;
    }

    // If the selection is one of our verified GTA VI armed loadouts, grant that collection to the ped!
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
    push_unique_weapon(c.extraWeapons, fallbackWpn);
    c.weaponIdx = 0;
    c.lastEquippedWeapon = fallbackWpn;
    c.pendingEquipWeapon = fallbackWpn;
    c.pendingEquipUntilMs = now + 6000; // Wait up to 6s for async loadout streaming and auto-equip best weapon
    const std::uint32_t immediateWpn = hasBestWpn ? A::GET_BEST_PED_WEAPON(c.actor, false, true) : 0;
    const std::uint32_t equipNow = is_firearm_weapon(immediateWpn) ? immediateWpn : fallbackWpn;
    if (hasSetWeapon) A::SET_CURRENT_PED_WEAPON(c.actor, equipNow, true, 0, false, false, 4);
    grant_ammo_to_ped(c.actor, equipNow, hasSetAmmoByType, hasRecAmmo, hasRefill);
    char msg[96];
    std::snprintf(msg, sizeof(msg), "Clone %zu: %s", cloneNumber, label);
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
    arm_clone(c, hasGiveCollection, matchingLoadout);

    for (const std::uint32_t hash : protWeapons) {
        push_unique_weapon(c.extraWeapons, hash);
    }
    push_unique_weapon(c.extraWeapons, primaryWpn);
    c.lastEquippedWeapon = primaryWpn;
    c.pendingEquipWeapon = primaryWpn;
    c.pendingEquipUntilMs = now + 6000;
    if (c.weaponIdx < 0) c.weaponIdx = 0;
    if (hasSetWeapon) A::SET_CURRENT_PED_WEAPON(c.actor, primaryWpn, true, 0, false, false, 4);
    grant_ammo_to_ped(c.actor, primaryWpn, hasSetAmmoByType, hasRecAmmo, hasRefill);
    return static_cast<int>(protWeapons.size());
}

void cycle_clone_weapon(CloneSlot& c, std::size_t cloneNumber, bool hasGiveCollection,
                        bool hasHasWeapon, bool hasSetWeapon, bool hasGetCurWpn,
                        bool hasBestWpn, bool hasHeldWpn,
                        bool hasSetAmmoByType, bool hasRecAmmo, bool hasRefill) {
    if (!valid(c.actor)) return;
    if (!c.armed) arm_clone(c, hasGiveCollection);

    const std::uint32_t unarmed = joaat("WEAPON_UNARMED");
    // Prefer weapons the ped ACTUALLY owns in GTA VI's inventory so every L1/LB/Tab press visibly switches!
    std::vector<std::uint32_t> owned = collect_ped_weapons(c.actor, hasHasWeapon, hasGetCurWpn, hasBestWpn, hasHeldWpn);
    if (owned.empty()) {
        for (const std::uint32_t hash : c.extraWeapons) push_unique_weapon(owned, hash);
    }

    const std::uint32_t cur = clone_current_weapon(c.actor, hasGetCurWpn, hasHeldWpn);
    if (owned.empty()) {
        if (is_firearm_weapon(cur)) {
            c.lastEquippedWeapon = cur;
            c.weaponIdx = -1;
            if (hasSetWeapon) A::SET_CURRENT_PED_WEAPON(c.actor, unarmed, true, 0, false, false, 4);
            char msg[96];
            std::snprintf(msg, sizeof(msg), "Clone %zu: Unarmed", cloneNumber);
            set_status(msg);
        } else if (is_firearm_weapon(c.lastEquippedWeapon)) {
            c.weaponIdx = 0;
            if (hasSetWeapon) A::SET_CURRENT_PED_WEAPON(c.actor, c.lastEquippedWeapon, true, 0, false, false, 4);
            grant_ammo_to_ped(c.actor, c.lastEquippedWeapon, hasSetAmmoByType, hasRecAmmo, hasRefill);
            char msg[96];
            std::snprintf(msg, sizeof(msg), "Clone %zu: %s", cloneNumber, weapon_display_name(c.lastEquippedWeapon));
            set_status(msg);
        } else {
            char msg[96];
            std::snprintf(msg, sizeof(msg), "Clone %zu: loading weapons...", cloneNumber);
            set_status(msg);
        }
        return;
    }

    // Find the currently equipped weapon in `owned` so cycling is deterministic and never has dead clicks
    int curIdx = -1;
    if (is_firearm_weapon(cur)) {
        for (int idx = 0; idx < static_cast<int>(owned.size()); ++idx) {
            if (owned[static_cast<std::size_t>(idx)] == cur) { curIdx = idx; break; }
        }
    }
    int next = curIdx + 1;
    if (next >= static_cast<int>(owned.size())) next = -1;
    c.weaponIdx = next;

    const std::uint32_t targetHash = (next < 0) ? unarmed : owned[static_cast<std::size_t>(next)];
    const char* targetName = (next < 0) ? "Unarmed" : weapon_display_name(targetHash);
    c.lastEquippedWeapon = (next < 0) ? 0 : targetHash;
    c.pendingEquipWeapon = c.lastEquippedWeapon;
    c.pendingEquipUntilMs = 0; // Cancel any pending auto-equip so manual L1/LB/Tab choice sticks immediately
    if (hasSetWeapon) A::SET_CURRENT_PED_WEAPON(c.actor, targetHash, true, 0, false, false, 4);
    if (next >= 0) grant_ammo_to_ped(c.actor, targetHash, hasSetAmmoByType, hasRecAmmo, hasRefill);

    char msg[96];
    std::snprintf(msg, sizeof(msg), "Clone %zu: %s", cloneNumber, targetName);
    set_status(msg);
}

bool is_teammate(Ref ped, Ref player, const std::vector<CloneSlot>& clones, Ref ignorePed);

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
                            Ref player, const std::vector<CloneSlot>& clones, bool hasIsDead) {
    if (!valid(target) || same(target, self) || is_teammate(target, player, clones, self)) return false;
    if (!A::DOES_ENTITY_EXIST(target)) return false;
    if (hasIsDead && A::IS_ENTITY_DEAD(target)) return false;
    const Vec3 tp = A::GET_ENTITY_COORDS(target, true);
    if (!finite(tp)) return false;
    const float d = std::hypot(tp.x - selfPos.x, tp.y - selfPos.y);
    return d >= 0.4f && d <= maxRange;
}

Ref find_combat_target(Ref self, Vec3 selfPos, float aimDx, float aimDy, float maxRange,
                       Ref player, const std::vector<CloneSlot>& clones, bool hasIsDead,
                       Ref excludeTarget = {}) {
    std::vector<Ref> peds(128);
    int n = shvi::world_get_all(SHVI_ENTITY_PED, peds.data(), static_cast<int>(peds.size()));
    Ref best{};
    float bestScore = 1e9f;
    for (int i = 0; i < n && i < static_cast<int>(peds.size()); ++i) {
        Ref p = peds[i];
        if (!valid(p) || same(p, self) || (valid(excludeTarget) && same(p, excludeTarget)) ||
            is_teammate(p, player, clones, self) || !A::DOES_ENTITY_EXIST(p)) continue;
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
        float score = angDeg * 1.25f + d * 1.15f;
        if (score < bestScore) {
            bestScore = score;
            best = p;
        }
    }
    return best;
}

Ref switch_aim_target_directional(Ref currentLock, int dir, Ref self, Vec3 selfPos,
                                  float camRx, float camRy, float maxRange,
                                  Ref player, const std::vector<CloneSlot>& clones, bool hasIsDead) {
    std::vector<Ref> peds(128);
    const int n = shvi::world_get_all(SHVI_ENTITY_PED, peds.data(), static_cast<int>(peds.size()));
    std::vector<std::pair<float, Ref>> candidates;
    for (int i = 0; i < n && i < static_cast<int>(peds.size()); ++i) {
        const Ref p = peds[i];
        if (!valid(p) || same(p, self) || is_teammate(p, player, clones, self) || !A::DOES_ENTITY_EXIST(p)) continue;
        if (hasIsDead && A::IS_ENTITY_DEAD(p)) continue;
        const Vec3 tp = A::GET_ENTITY_COORDS(p, true);
        if (!finite(tp)) continue;
        const float ox = tp.x - selfPos.x;
        const float oy = tp.y - selfPos.y;
        const float d = std::hypot(ox, oy);
        if (d < 0.4f || d > maxRange) continue;
        // Project onto camera-right axis so dir=+1 moves right on screen and dir=-1 moves left
        const float screenProj = ox * camRx + oy * camRy;
        candidates.push_back({screenProj, p});
    }
    if (candidates.empty()) return {};
    std::sort(candidates.begin(), candidates.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    int curIdx = -1;
    for (int i = 0; i < static_cast<int>(candidates.size()); ++i) {
        if (valid(currentLock) && same(candidates[static_cast<std::size_t>(i)].second, currentLock)) {
            curIdx = i;
            break;
        }
    }
    const int count = static_cast<int>(candidates.size());
    if (curIdx < 0) return candidates[0].second;
    const int nextIdx = ((curIdx + (dir >= 0 ? 1 : -1)) % count + count) % count;
    return candidates[static_cast<std::size_t>(nextIdx)].second;
}

Ref update_aim_lock(Ref& currentLock, std::uint64_t& lastSwitchMs, Ref self, Vec3 selfPos,
                    float stickRight, float stickUp, float camFx, float camFy, float camRx, float camRy,
                    float maxRange, Ref player, const std::vector<CloneSlot>& clones,
                    bool hasForward, bool hasIsDead, std::uint64_t now,
                    float& outAimDx, float& outAimDy, int manualSwitchDir = 0) {
    resolve_aim_direction(self, stickRight, stickUp, camFx, camFy, camRx, camRy, hasForward, outAimDx, outAimDy);
    const bool lockValid = is_valid_combat_target(currentLock, self, selfPos, maxRange + 4.0f, player, clones, hasIsDead);
    if (!lockValid) {
        currentLock = find_combat_target(self, selfPos, outAimDx, outAimDy, maxRange, player, clones, hasIsDead);
        return currentLock;
    }
    if (manualSwitchDir != 0) {
        const Ref switched = switch_aim_target_directional(
            currentLock, manualSwitchDir, self, selfPos, camRx, camRy, maxRange, player, clones, hasIsDead);
        if (valid(switched)) {
            currentLock = switched;
            lastSwitchMs = now;
        }
        return currentLock;
    }
    // Allow flicking the right stick left/right to switch to another target
    if (std::hypot(stickRight, stickUp) > 0.72f && now - lastSwitchMs >= 350) {
        const Ref switched = std::fabs(stickRight) >= 0.55f
            ? switch_aim_target_directional(currentLock, stickRight >= 0.0f ? 1 : -1,
                                            self, selfPos, camRx, camRy, maxRange, player, clones, hasIsDead)
            : find_combat_target(self, selfPos, outAimDx, outAimDy, maxRange, player, clones, hasIsDead, currentLock);
        if (valid(switched)) {
            currentLock = switched;
            lastSwitchMs = now;
        }
    }
    return currentLock;
}

Vec3 target_aim_point(Ref target, bool hasHumanPed) {
    const Vec3 tp = A::GET_ENTITY_COORDS(target, true);
    if (!finite(tp)) return tp;
    // Animals (dogs, etc.) are low to the ground: GET_ENTITY_COORDS is already their torso center.
    // Adding +0.35m aimed right over a dog's back! Use +0.0m for non-humans and +0.25m for humans.
    const float zOffset = (hasHumanPed && !A::IS_PED_HUMAN(target)) ? 0.0f : 0.25f;
    return Vec3{tp.x, tp.y, tp.z + zOffset};
}

void emit_bullet_ray(Ref shooter, std::uint32_t weaponHash, Vec3 from, Vec3 aimPos,
                     bool hasShootIgnore, bool hasShootBullet) {
    // Extend ray 1.5m through the target center so it reliably connects with small or moving peds
    float dx = aimPos.x - from.x, dy = aimPos.y - from.y, dz = aimPos.z - from.z;
    float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    Vec3 to = aimPos;
    if (len > 0.05f) {
        const float ux = dx / len, uy = dy / len, uz = dz / len;
        // Clamp start offset proportionally to distance so close-range animals (e.g. dogs <1m) are never skipped
        const float startOff = std::min(0.55f, len * 0.25f);
        from = Vec3{from.x + ux * startOff, from.y + uy * startOff, from.z + uz * startOff};
        to = Vec3{aimPos.x + ux * 1.5f, aimPos.y + uy * 1.5f, aimPos.z + uz * 1.5f};
    }
    if (hasShootIgnore) {
        A::SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY(
            from, to, 35, true, weaponHash, shooter, true, 250.0f, false, shooter, Ref{});
    } else if (hasShootBullet) {
        A::SHOOT_SINGLE_BULLET_BETWEEN_COORDS(
            from, to, 35, true, weaponHash, shooter, false, 250.0f, false);
    }
}

void fire_assisted_bullet(Ref shooter, std::uint32_t weaponHash, Vec3 aimPos,
                          std::uint64_t& lastShotMs, std::uint64_t now,
                          bool hasWpnGroup, bool hasShootIgnore, bool hasShootBullet) {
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

    // Originate from shooter chest height so native aim-cam pitch quirks never deflect the assisted ray
    Vec3 from = A::GET_ENTITY_COORDS(shooter, true);
    from.z += 0.55f;
    for (int i = 0; i < pellets; ++i) {
        Vec3 to = aimPos;
        if (spread > 0.0f) {
            float dist = std::hypot(aimPos.x - from.x, aimPos.y - from.y);
            float r = spread * dist;
            to.x += r * (static_cast<float>(std::rand() % 200) / 100.0f - 1.0f);
            to.y += r * (static_cast<float>(std::rand() % 200) / 100.0f - 1.0f);
            to.z += r * 0.5f * (static_cast<float>(std::rand() % 200) / 100.0f - 1.0f);
        }
        emit_bullet_ray(shooter, weaponHash, from, to, hasShootIgnore, hasShootBullet);
    }
}

bool try_clone_ground_pickup(CloneSlot& c, std::size_t cloneNumber, Vec3 cpos, Ref player, Vec3 ppos,
                             std::vector<CloneSlot>& clones, bool shareWithTeam, std::uint64_t now,
                             bool hasPickupObjExist, bool hasIsAttached, bool hasDeleteObj,
                             bool hasSetMission, bool hasSetVisible, bool hasSetHealth,
                             bool hasGiveWpnCol, bool hasSetAmmoByType, bool hasRecAmmo, bool hasRefill,
                             bool& outScheduleWeaponSync) {
    if (!hasPickupObjExist || !valid(c.actor) || !finite(cpos)) return false;
    if (now - c.lastPickupCheckMs < 250) return false;
    c.lastPickupCheckMs = now;

    std::vector<Ref> objects(128);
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
            if (ally.clipAmmoLeft < 30) ally.clipAmmoLeft = 30;
        }
        outScheduleWeaponSync = true;
        char msg[96];
        std::snprintf(msg, sizeof(msg), "Clone %zu picked up an item (shared with team)", cloneNumber);
        set_status(msg);
        return true;
    }

    // Clone-only mode: grant health/ammo to this clone and consume the pickup object
    if (hasSetHealth) A::SET_ENTITY_HEALTH(c.actor, 200, Ref{}, false, false);
    if (!c.armed && hasGiveWpnCol) arm_clone(c, hasGiveWpnCol);
    grant_ammo_to_ped(c.actor, c.lastEquippedWeapon, hasSetAmmoByType, hasRecAmmo, hasRefill);
    if (c.clipAmmoLeft < 30) c.clipAmmoLeft = 30;

    if (hasSetMission) A::SET_ENTITY_AS_MISSION_ENTITY(bestObj, true, true);
    if (hasDeleteObj) {
        Ref toDelete = bestObj;
        A::DELETE_OBJECT(shvi_p2u(&toDelete));
    } else {
        if (hasSetVisible) A::SET_ENTITY_VISIBLE(bestObj, false);
        A::SET_ENTITY_COORDS(bestObj, Vec3{cpos.x, cpos.y, cpos.z - 50.0f}, false, false, false, false, -1.0f);
    }

    char msg[96];
    std::snprintf(msg, sizeof(msg), "Clone %zu picked up an item", cloneNumber);
    set_status(msg);
    return true;
}

void fire_clone_weapon(CloneSlot& c, std::uint32_t weaponHash, Vec3 aimPos, std::uint64_t now,
                       bool hasWpnGroup, bool hasMaxClip, bool hasReload, bool hasWpnEnt,
                       bool hasShootIgnore, bool hasShootBullet) {
    if ((!hasShootIgnore && !hasShootBullet) || weaponHash == 0 || now < c.reloadUntilMs) return;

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

    if (weaponHash != c.clipWeapon) {
        c.clipWeapon = weaponHash;
        int cap = hasMaxClip ? A::GET_MAX_AMMO_IN_CLIP(c.actor, weaponHash) : 30;
        if (cap <= 0 || cap > 500) cap = 30;
        c.clipAmmoLeft = cap;
    }
    if (c.clipAmmoLeft <= 0) {
        if (hasReload) A::MAKE_PED_RELOAD(c.actor);
        c.reloadUntilMs = now + 1800;
        int cap = hasMaxClip ? A::GET_MAX_AMMO_IN_CLIP(c.actor, weaponHash) : 30;
        if (cap <= 0 || cap > 500) cap = 30;
        c.clipAmmoLeft = cap;
        return;
    }
    --c.clipAmmoLeft;
    c.lastShotMs = now;

    Vec3 from = A::GET_ENTITY_COORDS(c.actor, true);
    from.z += 0.45f;
    if (hasWpnEnt) {
        Ref gun = A::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(c.actor, 0);
        if (valid(gun) && A::DOES_ENTITY_EXIST(gun)) {
            Vec3 gp = A::GET_ENTITY_COORDS(gun, true);
            if (finite(gp)) from = gp;
        }
    }

    for (int i = 0; i < pellets; ++i) {
        Vec3 to = aimPos;
        if (spread > 0.0f) {
            float dist = std::hypot(aimPos.x - from.x, aimPos.y - from.y);
            float r = spread * dist;
            to.x += r * (static_cast<float>(std::rand() % 200) / 100.0f - 1.0f);
            to.y += r * (static_cast<float>(std::rand() % 200) / 100.0f - 1.0f);
            to.z += r * 0.5f * (static_cast<float>(std::rand() % 200) / 100.0f - 1.0f);
        }
        emit_bullet_ray(c.actor, weaponHash, from, to, hasShootIgnore, hasShootBullet);
    }
}

bool is_teammate(Ref ped, Ref player, const std::vector<CloneSlot>& clones, Ref ignorePed = {}) {
    const auto matches_ref = [](Ref a, Ref b) {
        return valid(a) && valid(b) && (same(a, b) || (a.lo != 0 && a.lo == b.lo));
    };
    if (!valid(ped) || matches_ref(ped, ignorePed)) return false;
    if (matches_ref(ped, player)) return true;
    for (const auto& c : clones) {
        if (matches_ref(ped, c.actor)) return true;
    }
    return false;
}

constexpr int kDriverSeat = -1;
constexpr int kVehicleEntryTimeoutMs = 8000;

void clear_clone_veh_target(CloneSlot& c) {
    c.targetVeh = {};
    c.targetSeat = -2;
    c.targetVehUntilMs = 0;
}

bool seat_occupied(Ref vehicle, int seat, Ref except = {}) {
    const Ref occupant = A::GET_PED_IN_VEHICLE_SEAT(vehicle, seat);
    return valid(occupant) && !same(occupant, except) && A::DOES_ENTITY_EXIST(occupant);
}

bool seat_free(Ref vehicle, int seat, bool hasSeatFree) {
    return !seat_occupied(vehicle, seat) && (!hasSeatFree || A::IS_VEHICLE_SEAT_FREE(vehicle, seat));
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
        if (!same(clone.actor, actor) && same(clone.targetVeh, vehicle) &&
            clone.targetSeat == seat && now < clone.targetVehUntilMs) return true;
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

std::optional<int> choose_vehicle_seat(Ref vehicle, bool hasSeatFree,
                                       const VehicleApproach& playerApproach,
                                       const std::vector<CloneSlot>& clones, Ref actor, std::uint64_t now) {
    if (seat_free(vehicle, kDriverSeat, hasSeatFree) &&
        !seat_reserved(vehicle, kDriverSeat, playerApproach, clones, actor, now)) return kDriverSeat;
    return free_passenger_seat(vehicle, hasSeatFree, playerApproach, clones, actor, now);
}

struct ProtectedDriver {
    Ref vehicle{};
    Ref driver{};
    int doorLockStatus = 0;
    bool playerLock = false;
    std::uint64_t lastAtWheelMs = 0;
    std::uint64_t returnDriverUntilMs = 0;
};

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
        char signal[2]{};
        if (GetEnvironmentVariableA("LARP_COOP_PASSENGER_REQUEST", signal, sizeof(signal)) != 1 || signal[0] != '1') {
            return false;
        }
        return SetEnvironmentVariableA("LARP_COOP_PASSENGER_REQUEST", "0") != 0;
    }

    Ref nearby_vehicle(Vec3 pos, std::uint64_t now, bool refresh) {
        if (refresh || now >= checkAgainMs) {
            nearest = find_nearest_vehicle(pos, kPassengerEntryRadius);
            checkAgainMs = now + 100;
        }
        return nearest;
    }
};

bool vehicle_button_down(InputDevice device, const XInputState pads[4],
                         const WinMmPadInfo winmm[kMaxWinMmPads]) {
    if (device == InputDevice::Pad0) return (pads[0].Gamepad.wButtons & kXInputY) != 0;
    const int index = static_cast<int>(device);
    if (device >= InputDevice::Pad1 && device <= InputDevice::Pad3) {
        return (pads[index - 1].Gamepad.wButtons & kXInputY) != 0;
    }
    if (device >= InputDevice::Joy0 && device <= InputDevice::Joy3) {
        const auto& pad = winmm[index - static_cast<int>(InputDevice::Joy0)];
        return (pad.state.dwButtons & (1u << 3)) != 0;
    }
    return false;
}

bool refresh_walk_task(const CloneSlot& clone, float heading, float pace, std::uint64_t now) {
    if (!clone.wasMoving || clone.lastTaskHdgRad < 0.0f) return true;
    const auto elapsed = now - clone.lastWalkTaskMs;
    const float turn = angle_diff_rad(heading, clone.lastTaskHdgRad);
    return turn > 0.32f || (elapsed >= 90 && (turn > 0.13f ||
        std::fabs(pace - clone.lastWalkPace) > 0.20f)) || elapsed >= 450;
}

Vec3 spot_near_player(Ref player, bool hasForward, int cloneIdx) {
    Vec3 pos = A::GET_ENTITY_COORDS(player, true);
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
            if (g_demoEnabled && g_demoTarget == slot + 1) {
                label = "Main input";
            } else {
                const auto device = g_demoEnabled && !g_menuAvailable.load()
                    ? demo_device(slot, g_demoTarget, InputDevice::None, clones) : clone->device;
                label = device_name(device, winmm);
            }
        }
        std::snprintf(tag, sizeof(tag), "C%zu: %s", slot + 1, label);
        devices += tag;
    }
    std::snprintf(buf, sizeof(buf), "%s | %s", camOn ? "Dynamic camera" : "Co-op", devices.c_str());
    set_status(buf);
}

void run(void*) {
    auto api = shvi::api();
    init_paths();
    set_status("Waiting for Story Mode...");

    const auto has = [api](const char* name) { return api->native_exists(shvi_engine_hash(name)); };
    const bool menuAvailable = !g_overlayDisabled && has("UI_DRAW_RECT") && has("UI_DRAW_TEXT");
    g_menuAvailable.store(menuAvailable);
    coop_menu::Menu menu;
    shvi::vi::EngineBackend menuRenderer;
    const bool canSuppressMenuControls = has("UI_DISABLE_MENU_CONTROLS");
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

    const bool hasForward       = has("GET_ENTITY_FORWARD_VECTOR");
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
    const bool hasDesHeading    = has("SET_PED_DESIRED_HEADING");
    const bool hasDesBlend      = has("SET_PED_DESIRED_MOVE_BLEND_RATIO");
    const bool hasMoveRate      = has("SET_PED_MOVE_RATE_OVERRIDE");
    const bool hasBlockAI       = has("SET_BLOCKING_OF_NON_TEMPORARY_EVENTS");
    const bool hasKeepTask      = has("SET_PED_KEEP_TASK");
    const bool hasStand         = has("TASK_STAND_STILL");
    const bool hasClearTask     = has("CLEAR_PED_TASKS");
    const bool hasClearTaskImm  = has("CLEAR_PED_TASKS_IMMEDIATELY");
    const bool hasWalkTask      = has("TASK_GO_TO_COORD_ANY_MEANS");
    const bool hasJump          = has("TASK_JUMP");
    const bool hasInVeh         = has("IS_PED_IN_ANY_VEHICLE");
    const bool hasGetVehUsing   = has("GET_VEHICLE_PED_IS_USING");
    const bool hasEnterVeh      = has("TASK_ENTER_VEHICLE");
    const bool hasLeaveVeh      = has("TASK_LEAVE_VEHICLE");
    const bool hasVehTempAction = has("TASK_VEHICLE_TEMP_ACTION");
    const bool hasSteerBias     = has("SET_VEHICLE_STEER_BIAS");
    const bool hasVehFwdSpeed   = has("SET_VEHICLE_FORWARD_SPEED");
    const bool hasGetSeat       = has("GET_PED_IN_VEHICLE_SEAT");
    const bool hasSeatFree      = has("IS_VEHICLE_SEAT_FREE");
    const bool hasMaxPass       = has("GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS");
    const bool hasEntering      = has("GET_VEHICLE_PED_IS_ENTERING") && has("GET_SEAT_PED_IS_TRYING_TO_ENTER");
    const bool hasIsJacking     = has("IS_PED_JACKING");
    const bool hasBeingJacked   = has("IS_PED_BEING_JACKED");
    const bool hasGetJackTarget = has("GET_JACK_TARGET");
    const bool hasGetJacker     = has("GET_PEDS_JACKER");
    const bool hasBoneIndex     = has("GET_ENTITY_BONE_INDEX_BY_NAME");
    const bool hasBonePos       = has("GET_WORLD_POSITION_OF_ENTITY_BONE");
    const bool canLockDoors     = has("GET_VEHICLE_DOOR_LOCK_STATUS") && has("SET_VEHICLE_DOORS_LOCKED");
    const bool canLockForPlayer = has("GET_VEHICLE_DOORS_LOCKED_FOR_PLAYER") &&
        has("SET_VEHICLE_DOORS_LOCKED_FOR_ALL_PLAYERS");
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
    const bool hasNoFriendlyDmg = has("SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP");
    const bool hasSetVisible    = has("SET_ENTITY_VISIBLE");
    const bool hasAimedEntity   = has("GET_ENTITY_PLAYER_IS_FREE_AIMING_AT") && has("IS_ENTITY_A_PED");
    const bool hasHumanPed      = has("IS_PED_HUMAN");
    const bool hasMissionCheck  = has("IS_ENTITY_A_MISSION_ENTITY");
    const bool hasFleeing       = has("IS_PED_FLEEING");
    const bool hasAmbientAnims  = has("SET_PED_CAN_PLAY_AMBIENT_ANIMS");
    const bool hasSecondaryTask = has("CLEAR_PED_SECONDARY_TASK");
    const bool hasGetBlockAI    = has("_GET_BLOCKING_OF_NON_TEMPORARY_EVENTS");
    const bool hasSetCollision  = has("SET_ENTITY_COLLISION");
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
    const bool hasSetAmmoByType = has("SET_PED_AMMO_BY_TYPE");
    const bool hasRecAmmo       = has("_GET_AMMO_RECOMMENDED_TYPE_FOR_WEAPON");
    const bool hasRefill        = has("_REFILL_AMMO_IN_CURRENT_PED_WEAPON");
    const bool hasPlayerFreeAim = has("IS_PLAYER_FREE_AIMING");
    const bool hasAimCamActive  = has("IS_AIM_CAM_ACTIVE");
    const bool hasPedShooting   = has("IS_PED_SHOOTING");
    const bool hasDisableControl= has("DISABLE_CONTROL_ACTION");
    const bool hasDisableFiring = has("DISABLE_PLAYER_FIRING");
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

    CoopCamera coopCam;
    coopCam.supported = hasCamCoord && hasGameplayView && api->native_exists(kPublishCoopView);

    auto lock_clone_ai = [&](Ref ped, Ref curPlayer, bool ambientPed = false) {
        // Disconnect borrowed city NPCs from the ambient population/traffic AI so they never
        // wander off, drive away on their own, or bail out of the protagonist's vehicle.
        if (ambientPed && hasSetMission) A::SET_ENTITY_AS_MISSION_ENTITY(ped, true, true);
        if (hasBlockAI) A::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(ped, true);
        if (hasKeepTask) A::SET_PED_KEEP_TASK(ped, true);
        if (hasAmbientAnims) A::SET_PED_CAN_PLAY_AMBIENT_ANIMS(ped, false);
        if (hasGetRelGroup && valid(curPlayer)) {
            std::uint32_t playerRel = A::GET_PED_RELATIONSHIP_GROUP_HASH(curPlayer);
            if (playerRel != 0) {
                if (hasSetRelGroup) A::SET_PED_RELATIONSHIP_GROUP_HASH(ped, playerRel);
                if (hasSetRelDef) A::SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(ped, playerRel);
                if (hasSetRelBetween) A::SET_RELATIONSHIP_BETWEEN_GROUPS(0, playerRel, playerRel);
                if (hasNoFriendlyDmg) {
                    A::SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP(ped, false, playerRel);
                    A::SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP(curPlayer, false, playerRel);
                }
            }
        }
    };

    const auto clear_npc_behavior = [&](Ref ped) {
        if (hasAmbientAnims) A::SET_PED_CAN_PLAY_AMBIENT_ANIMS(ped, false);
        if (hasClearTask) A::CLEAR_PED_TASKS(ped, true, true);
        if (hasSecondaryTask) A::CLEAR_PED_SECONDARY_TASK(ped);
    };

    std::vector<Ref> retiredActors;
    const auto release_actor = [&](const CloneSlot& clone, bool replacing) {
        Ref actor = clone.actor;
        if (valid(clone.persChar)) {
            if (A::DOES_ENTITY_EXIST(actor) && !same(actor, A::PLAYER_PED_ID())) {
                if (hasClearTask) A::CLEAR_PED_TASKS(actor, true, true);
                if (hasDespawnPers) A::_FORCE_DESPAWN_PERSCHAR(clone.persChar);
            }
            return true;
        }
        if (clone.usesNpcAppearance) {
            if (A::DOES_ENTITY_EXIST(actor)) {
                if (hasGetRelGroup && hasNoFriendlyDmg) {
                    const Ref curP = A::PLAYER_PED_ID();
                    const std::uint32_t playerRel = valid(curP) ? A::GET_PED_RELATIONSHIP_GROUP_HASH(curP) : 0;
                    if (playerRel != 0) A::SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP(actor, true, playerRel);
                }
                if (hasGetRelGroup && hasSetRelGroup) {
                    A::SET_PED_RELATIONSHIP_GROUP_HASH(actor, clone.npcRelationship);
                }
                if (hasSetRelDef && clone.npcRelationship != 0) {
                    A::SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(actor, clone.npcRelationship);
                }
                if (hasKeepTask) A::SET_PED_KEEP_TASK(actor, false);
                if (hasBlockAI) A::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(actor, clone.npcBlockedEvents);
                if (hasAmbientAnims) A::SET_PED_CAN_PLAY_AMBIENT_ANIMS(actor, true);
                if (hasClearTask) A::CLEAR_PED_TASKS(actor, true, true);
                if (hasNoLongerNeed) A::SET_ENTITY_AS_NO_LONGER_NEEDED(shvi_p2u(&actor));
            }
            retiredActors.push_back(actor);
            return true;
        }
        if (delete_clone(actor)) return true;
        if (!replacing) return false;

        // A failed deletion can leave a live entity in the world pool.
        if (hasClearTask) A::CLEAR_PED_TASKS(actor, true, true);
        if (hasSetVisible) A::SET_ENTITY_VISIBLE(actor, false);
        if (hasSetCollision) A::SET_ENTITY_COLLISION(actor, false, false, false);
        retiredActors.push_back(actor);
        return true;
    };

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

    struct PendingSpawn {
        std::unique_ptr<trainer::Trainer> sample;
        CloneSpawnObservation observation;
        std::uint64_t startMs = 0;
        std::uint64_t waitingSinceMs = 0;
        std::size_t slotId = 0;
        int retriesLeft = 3;
    };

    std::vector<PendingSpawn> pendingSpawns;
    std::vector<CloneSlot> clones;
    std::array<ClonePreferences, kMaxClones> slotPreferences{};
    std::array<bool, kMaxClones> spawnFailed{};
    coop_input::Bridge inputBridge;
    coop_input::Snapshot hostInput;
    InputDevice protagonistDevice = InputDevice::None; // Automatic
    bool inputPreferencesLoaded = false;
    const MoveMode mode = hasWalkTask ? MoveMode::Anim : MoveMode::Direct;
    const auto find_pending_clone = [&](std::size_t slotId) {
        return std::find_if(pendingSpawns.begin(), pendingSpawns.end(), [slotId](const PendingSpawn& spawn) {
            return spawn.slotId == slotId;
        });
    };
    const auto request_create = [&](std::size_t slotId) {
        if (slotId >= kMaxClones || find_active_clone(clones, slotId) != clones.end() ||
            find_pending_clone(slotId) != pendingSpawns.end()) return false;
        PendingSpawn spawn{};
        spawn.slotId = slotId;
        pendingSpawns.push_back(std::move(spawn));
        spawnFailed[slotId] = false;
        return true;
    };

    std::uint64_t lastAiLockMs = 0;
    std::uint64_t lastTickMs = now_ms();
    bool dynamicCameraSelected = false;
    bool coopCamPausedForVeh = false;
    std::uint64_t nextCameraAttemptMs = 0;

    bool prevJump[static_cast<int>(InputDevice::Count)]{};
    bool prevVehToggle[static_cast<int>(InputDevice::Count)]{};
    bool prevWeaponCycle[static_cast<int>(InputDevice::Count)]{};
    bool prevInteract[static_cast<int>(InputDevice::Count)]{};
    PassengerEntry passengerEntry;
    bool primaryEnterWasDown = false;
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
    Vec3 lastKnownPlayerPos{};
    bool hasLastPlayerPos = false;
    bool pendingRespawnReunite = false;
    GamepadMenuPoller padMenu;
    ProtagonistCombatState protCombat{};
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
    std::vector<ProtectedDriver> protectedDrivers;
    const auto restore_vehicle_lock = [&](const ProtectedDriver& guard) {
        if (!A::DOES_ENTITY_EXIST(guard.vehicle)) return;
        if (canLockDoors && guard.doorLockStatus < 2 && A::GET_VEHICLE_DOOR_LOCK_STATUS(guard.vehicle) == 2) {
            A::SET_VEHICLE_DOORS_LOCKED(guard.vehicle, guard.doorLockStatus);
        }
        if (canLockForPlayer && !guard.playerLock) {
            A::SET_VEHICLE_DOORS_LOCKED_FOR_ALL_PLAYERS(guard.vehicle, false);
        }
    };
    const auto release_protected_drivers = [&] {
        for (const auto& guard : protectedDrivers) restore_vehicle_lock(guard);
        protectedDrivers.clear();
    };

    auto is_already_tracked = [&](Ref ped) {
        for (const auto& c : clones) {
            if (same(c.actor, ped)) return true;
        }
        return false;
    };

    update_hud_ready(clones, false, winmmPads);

    if (coopCam.supported) api->log(g_keyboardRegistered ? "story_probe: Ctrl+6 ready (window keyboard events)"
                                                        : "story_probe: Ctrl+6 ready (keyboard polling)");

    while (true) {
        api->script_wait((!pendingSpawns.empty() || !clones.empty() || coopCam.active || menu.IsOpen()) ? 0 : 30);

        std::uint64_t tNow = now_ms();
        float dt = static_cast<float>(tNow - lastTickMs) / 1000.0f;
        if (dt > 0.1f) dt = 0.1f;
        if (dt < 0.004f) dt = 0.004f;
        lastTickMs = tNow;

        player = A::PLAYER_PED_ID();
        if (!valid(player) || !A::IS_PLAYER_PLAYING(A::GET_PLAYER_INDEX())) {
            passengerEntry.redirect(false);
            passengerEntry.take_request();
            menu.SetOpen(false);
            g_menuOpen.store(false);
            appearanceRequest.reset();
            inputBridge.SetRoute(coop_input::Route::Legacy);
            if (g_demoTarget) set_demo_target(0);
            release_protected_drivers();
            primaryEnterWasDown = false;
            if (coopCam.active) coopCam.disable();
            coopCamPausedForVeh = false;
            nextCameraAttemptMs = 0;
            continue;
        }

        if (!g_keyboardRegistered) poll_hotkeys();

        XInputState padStates[4]{};
        bool padConnected[4]{false, false, false, false};
        const bool hostRouting = inputBridge.Read(hostInput);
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

        bool pruned = false;
        for (auto it = clones.begin(); it != clones.end();) {
            if (is_owned_clone(it->actor, player)) {
                ++it;
                continue;
            }
            it = clones.erase(it);
            pruned = true;
        }
        if (g_demoTarget && (!has_main_device() ||
            find_active_clone(clones, g_demoTarget - 1) == clones.end())) {
            set_demo_target(0);
            update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
        } else if (pruned) {
            update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
        }

        const auto request_remove = [&](std::size_t slotId) {
            const auto selected = find_active_clone(clones, slotId);
            if (selected == clones.end()) return false;
            if (!release_actor(*selected, false)) {
                set_status("The game could not remove that clone");
                return false;
            }
            clones.erase(selected);
            if (g_demoTarget == slotId + 1) set_demo_target(0);
            update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
            return true;
        };

        const GamepadMenuEvents padMenuEv = padMenu.poll(padStates, padConnected, winmmPads, tNow, menu.IsOnTestingPage());
        const bool toggleMenu = g_reqToggleMenu.exchange(false) || padMenuEv.toggleMenu;
        if (toggleMenu) appearanceRequest.reset();
        if (toggleMenu && !menuAvailable) set_status("Co-op menu requires the ScriptHook overlay");
        if (menuAvailable && (toggleMenu || menu.IsOpen())) {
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
            const auto can_assign = [&](std::size_t slot, InputDevice device) {
                if (device == InputDevice::None) return true;
                if (device == primaryPad || !is_device_available(device, padConnected, winmmPads)) return false;
                for (std::size_t other = 0; other < kMaxClones; ++other) {
                    if (other == slot) continue;
                    const auto actor = find_active_clone(clones, other);
                    if ((actor != clones.end() && actor->device == device) ||
                        (!slotPreferences[other].autoAssignDevice && slotPreferences[other].device == device)) return false;
                }
                return true;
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
                view.cameraAvailable = coopCam.supported && (view.hasClones || dynamicCameraSelected);
                view.cameraSelected = dynamicCameraSelected;
                view.borrowingEnabled = borrowingEnabled;
                view.aimAvailable = hasAimedEntity;
                view.clonePickupsEnabled = clonePickupsEnabled;
                view.sharePickupsEnabled = sharePickupsEnabled;
                view.testingEnabled = g_demoEnabled;
                view.testingAvailable = view.testingEnabled && has_main_device() && view.hasClones;
                view.testingTargetIndex = g_demoTarget;
                view.testingTarget = g_demoTarget ? "Clone " + std::to_string(g_demoTarget) : "Protagonist";
                struct StorySkinDef { std::uint32_t hash; const char* name; };
                static constexpr StorySkinDef kStorySkins[] = {
                    {0xD058819Fu, "Lucia"},
                    {0x2FE5AF54u, "Lucia (Story)"},
                    {0x89F3B0F2u, "Chester"},
                    {0xBF1039AFu, "Shanese"},
                    {0xE71C90BBu, "Vicki"},
                    {0x01D27A98u, "Wyman"},
                    {0x0C5B75FBu, "Nate"},
                    {0x025ABBB7u, "Lori"},
                    {0x3A0E525Du, "Marv"},
                    {0x0F8E1A9Bu, "Jojo"},
                    {0x05CB9F45u, "Glasses"},
                    {0x03114189u, "Cop"},
                    {0x0DAA44C8u, "Security Guard"},
                    {0x0ABDACB9u, "Bouncer"},
                    {0x0C5999DFu, "Bartender"},
                    {0x032E1164u, "Club Dancer"},
                };
                static std::vector<coop_menu::CharacterChoice> cachedStorySkins;
                static std::uint64_t cachedStorySkinsMs = 0;
                if (cachedStorySkins.empty() || tNow - cachedStorySkinsMs >= 10000) {
                    cachedStorySkinsMs = tNow;
                    cachedStorySkins.clear();
                    cachedStorySkins.push_back({0u, "Jason (Default)"});
                    if (hasPersChar) {
                        for (const auto& def : kStorySkins) {
                            const Ref pc = resolve_perschar(def.hash);
                            if (valid(pc)) {
                                const Ref existingPed = A::_GET_PERSCHAR_PED_INDEX(pc);
                                if (!valid(existingPed) || !same(existingPed, player)) {
                                    cachedStorySkins.push_back({def.hash, def.name});
                                }
                            }
                        }
                    }
                }
                for (std::size_t slot = 0; slot < view.clones.size(); ++slot) {
                    auto& row = view.clones[slot];
                    const auto actor = find_active_clone(clones, slot);
                    row.state = actor != clones.end() ? coop_menu::SlotState::Active :
                        find_pending_clone(slot) != pendingSpawns.end() ? coop_menu::SlotState::Creating :
                        spawnFailed[slot] ? coop_menu::SlotState::Failed : coop_menu::SlotState::Empty;
                    if (actor != clones.end()) {
                        row.downed = actor->isDowned;
                        row.weapon = weapon_display_name(clone_effective_weapon(*actor, hasGetCurWpn, hasHeldWpn));
                        row.weapons = build_clone_weapon_choices(*actor, player, hasHasWeapon, hasGetCurWpn, hasBestWpn, hasHeldWpn);
                        row.character = actor->usesNpcAppearance ? "NPC" : actor->characterName;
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
                        if (!available) label += device == primaryPad ? " - protagonist" : " - in use";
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
                        if (request_create(command->slot)) set_status("Creating clone...");
                        break;
                    case coop_menu::Operation::Remove:
                        request_remove(command->slot);
                        break;
                    case coop_menu::Operation::Revive: {
                        const auto actor = find_active_clone(clones, command->slot);
                        if (actor == clones.end()) break;
                        auto& c = *actor;
                        if (hasResurrect) A::RESURRECT_PED(c.actor);
                        else if (hasRevive) A::REVIVE_INJURED_PED(c.actor);
                        if (hasSetHealth) A::SET_ENTITY_HEALTH(c.actor, 200, Ref{}, false, false);
                        if (hasClearTask) A::CLEAR_PED_TASKS(c.actor, false, false);
                        const Vec3 respawnPos = spot_near_player(player, hasForward, static_cast<int>(c.slotId));
                        if (finite(respawnPos)) {
                            A::SET_ENTITY_COORDS(c.actor, respawnPos, false, false, false, false, -1.0f);
                        }
                        lock_clone_ai(c.actor, player, c.usesNpcAppearance);
                        c.isDowned = false;
                        c.deadSinceMs = 0;
                        c.reviveGraceUntilMs = tNow + 1000;
                        c.wasMoving = false;
                        c.wasInVeh = false;
                        c.wasAiming = false;
                        c.underCloseAttack = false;
                        c.lastAimLock = {};
                        c.lastTaskHdgRad = -10.0f;
                        clear_clone_veh_target(c);
                        char msg[80];
                        std::snprintf(msg, sizeof(msg), "Clone %zu revived", command->slot + 1);
                        set_status(msg);
                        api->log("story_probe: clone revived manually from Co-op menu (exact appearance preserved)");
                        break;
                    }
                    case coop_menu::Operation::Assign: {
                        const bool automatic = command->device == -1;
                        const auto device = automatic ? InputDevice::None : static_cast<InputDevice>(command->device);
                        if (!can_assign(command->slot, device)) break;
                        slotPreferences[command->slot] = {device, automatic};
                        if (hostRouting && !save_input_preferences(protagonistDevice, slotPreferences)) {
                            set_status("The device assignment could not be saved");
                        }
                        const auto actor = find_active_clone(clones, command->slot);
                        if (actor != clones.end()) {
                            actor->device = device;
                            actor->lastTaskHdgRad = -10.0f;
                            if (device != InputDevice::None) {
                                const auto id = static_cast<int>(device);
                                prevJump[id] = prevVehToggle[id] = prevWeaponCycle[id] = true;
                            }
                        }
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
                        if (!g_demoEnabled || !has_main_device()) break;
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
                            std::snprintf(msg, sizeof(msg), "Copied loadout (%d weapon(s)) to Clone %zu", count, command->slot + 1);
                        } else {
                            std::snprintf(msg, sizeof(msg), "Granted Jason loadout to Clone %zu", command->slot + 1);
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
                        cycle_clone_weapon(*actor, command->slot + 1, hasGiveWpnCol, hasHasWeapon, hasSetWeapon,
                                           hasGetCurWpn, hasBestWpn, hasHeldWpn, hasSetAmmoByType, hasRecAmmo, hasRefill);
                        break;
                    }
                    case coop_menu::Operation::SetCloneWeapon: {
                        const auto actor = find_active_clone(clones, command->slot);
                        if (actor == clones.end()) break;
                        set_clone_weapon(*actor, command->slot + 1, command->hash, tNow, hasGiveWpnCol, hasSetWeapon,
                                         hasBestWpn, hasSetAmmoByType, hasRecAmmo, hasRefill);
                        break;
                    }
                    case coop_menu::Operation::ToggleClonePickups:
                        clonePickupsEnabled = !clonePickupsEnabled;
                        set_status(clonePickupsEnabled ? "Clone ground pickups: On" : "Clone ground pickups: Off");
                        break;
                    case coop_menu::Operation::ToggleSharePickups:
                        sharePickupsEnabled = !sharePickupsEnabled;
                        set_status(sharePickupsEnabled ? "Clone pickups shared with team" : "Clone pickups kept by clone only");
                        break;
                    case coop_menu::Operation::SetCloneCharacter: {
                        const auto actor = find_active_clone(clones, command->slot);
                        if (actor == clones.end()) break;
                        if (command->hash == 0u) {
                            if (!valid(actor->persChar) && !actor->usesNpcAppearance) {
                                set_status("Already using default Jason clone");
                                break;
                            }
                            request_remove(command->slot);
                            request_create(command->slot);
                            set_status("Resetting clone to Jason...");
                            break;
                        }
                        if (!hasPersChar) {
                            set_status("Story characters unavailable in this build");
                            break;
                        }
                        if (hasInVeh && A::IS_PED_IN_ANY_VEHICLE(actor->actor, false, false, true)) {
                            set_status("Leave the vehicle before changing character");
                            break;
                        }
                        const Vec3 pos = A::GET_ENTITY_COORDS(actor->actor, true);
                        if (!finite(pos)) break;
                        const Ref pc = resolve_perschar(command->hash);
                        if (!valid(pc)) {
                            set_status("Character is not registered at this story point");
                            break;
                        }
                        A::_FORCE_SPAWN_PERSCHAR(pc);
                        const Ref ped = A::_GET_PERSCHAR_PED_INDEX(pc);
                        if (!valid(ped) || !A::DOES_ENTITY_EXIST(ped) || same(ped, player) || is_already_tracked(ped)) {
                            set_status("Character already in use or could not spawn");
                            break;
                        }
                        std::string chosenName = "Story Character";
                        static constexpr struct { std::uint32_t h; const char* n; } kNames[] = {
                            {0xD058819Fu, "Lucia"}, {0x2FE5AF54u, "Lucia"}, {0x89F3B0F2u, "Chester"},
                            {0xBF1039AFu, "Shanese"}, {0xE71C90BBu, "Vicki"}, {0x01D27A98u, "Wyman"},
                            {0x0C5B75FBu, "Nate"}, {0x025ABBB7u, "Lori"}, {0x3A0E525Du, "Marv"},
                            {0x0F8E1A9Bu, "Jojo"}, {0x05CB9F45u, "Glasses"}, {0x03114189u, "Cop"},
                            {0x0DAA44C8u, "Security Guard"}, {0x0ABDACB9u, "Bouncer"},
                            {0x0C5999DFu, "Bartender"}, {0x032E1164u, "Club Dancer"},
                        };
                        for (const auto& e : kNames) { if (e.h == command->hash) { chosenName = e.n; break; } }

                        CloneSlot replacement{};
                        replacement.actor = ped;
                        replacement.slotId = actor->slotId;
                        replacement.persChar = pc;
                        replacement.characterName = chosenName;
                        replacement.usesNpcAppearance = false;
                        replacement.device = actor->device;
                        replacement.extraWeapons = actor->extraWeapons;
                        replacement.lastEquippedWeapon = actor->lastEquippedWeapon;
                        replacement.weaponIdx = actor->weaponIdx;
                        lock_clone_ai(ped, player, true);
                        clear_npc_behavior(ped);
                        A::SET_ENTITY_COORDS(ped, pos, false, false, false, false, -1.0f);
                        if (hasStand) A::TASK_STAND_STILL(ped, -1);
                        arm_clone(replacement, hasGiveWpnCol);
                        release_actor(*actor, true);
                        *actor = replacement;
                        char msg[128];
                        std::snprintf(msg, sizeof(msg), "Clone %zu is now %s", command->slot + 1, chosenName.c_str());
                        set_status(msg);
                        api->log(msg);
                        break;
                    }
                    case coop_menu::Operation::BorrowQuickNearest: {
                        const auto actor = find_active_clone(clones, command->slot);
                        if (actor == clones.end()) break;
                        appearanceRequest = AppearanceRequest{command->slot, actor->actor, false, 0, {}, true};
                        appearanceMessage.clear();
                        menu.SetOpen(false);
                        break;
                    }
                    case coop_menu::Operation::BorrowNearby:
                    case coop_menu::Operation::BorrowAimed: {
                        const auto actor = find_active_clone(clones, command->slot);
                        const bool aimed = command->operation == coop_menu::Operation::BorrowAimed;
                        if (actor == clones.end() || (aimed && !hasAimedEntity)) break;
                        appearanceRequest = AppearanceRequest{command->slot, actor->actor, aimed, 0, {}, false};
                        appearanceMessage.clear();
                        appearanceConfirm.wasDown = true;
                        appearanceCancel.wasDown = true;
                        appearancePrev.wasDown = true;
                        appearanceNext.wasDown = true;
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
            g_menuOpen.store(menu.IsOpen());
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
                // Controller navigation for Co-op menu (D-Pad / Left Stick, A/Cross = Select, B/Circle = Back)
                if (menu.IsOpen() && !toggleMenu) {
                    if (padMenuEv.up) apply_menu_action(shvi::ui::Action::Up);
                    if (padMenuEv.down && menu.IsOpen()) apply_menu_action(shvi::ui::Action::Down);
                    if (padMenuEv.select && menu.IsOpen()) apply_menu_action(shvi::ui::Action::Select);
                    if (padMenuEv.back && menu.IsOpen()) apply_menu_action(shvi::ui::Action::Back);
                }
                g_menuOpen.store(menu.IsOpen());
                if (menu.IsOpen()) {
                    if (canSuppressMenuControls && !menu.IsOnTestingPage()) shvi::vi::DisableMenuControls();
                    shvi::ui::Submit(menuRenderer, menu.Layout());
                }
            }
        }
        const bool testingLiveControl = menu.IsOpen() && menu.IsOnTestingPage();
        const bool menuBlocksGameplay = menu.IsOpen() && !testingLiveControl;

        if (g_reqCycleDemo.exchange(false) && g_demoEnabled) {
            if (clones.empty() || !has_main_device()) {
                set_status("Input transfer requires an active clone and an assigned main device");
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
        if (hostRouting) {
            const bool anyCloneUsesKeyboard = std::any_of(clones.begin(), clones.end(), [](const CloneSlot& c) {
                return c.device == InputDevice::Keyboard;
            });
            if (anyCloneUsesKeyboard || protagonistDevice != InputDevice::None) {
                autoProtUsesKeyboard = false;
            } else if (!menuBlocksGameplay && !g_demoTarget && !appearanceRequest) {
                if (pad_gameplay_active(primaryPad, padStates, padConnected)) {
                    autoProtUsesKeyboard = false;
                } else if (keyboard_gameplay_active()) {
                    autoProtUsesKeyboard = true;
                }
            }

            auto route = coop_input::Route::Muted;
            if (!menuBlocksGameplay && !g_demoTarget) {
                if (primaryPad == InputDevice::Keyboard || autoProtUsesKeyboard) {
                    route = coop_input::Route::Keyboard;
                } else {
                    const auto slot = std::find(kControllerSlots.begin(), kControllerSlots.end(), primaryPad);
                    if (slot != kControllerSlots.end()) {
                        route = static_cast<coop_input::Route>(
                            static_cast<std::uint32_t>(coop_input::Route::Controller1) + (slot - kControllerSlots.begin()));
                    }
                }
            }
            inputBridge.SetRoute(route);
        }

        // Host-only device reassignment per clone (Ctrl+7 -> C1, Ctrl+8 -> C2, Ctrl+9 -> C3)
        std::atomic<bool>* cycleReqs[3] = {&g_reqCycleDev1, &g_reqCycleDev2, &g_reqCycleDev3};
        for (int idx = 0; idx < 3; ++idx) {
            if (cycleReqs[idx]->exchange(false) && !g_demoEnabled) {
                const auto clone = find_active_clone(clones, idx);
                if (clone == clones.end()) {
                    set_status("Create that clone before assigning its device");
                    continue;
                }
                const auto index = static_cast<int>(clone - clones.begin());
                const auto next = cycle_device_for_clone(clones, index, padConnected, winmmPads, primaryPad);
                clone->device = next;
                clone->lastTaskHdgRad = -10.0f;
                slotPreferences[idx] = {next, false};
                update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
            }
        }

        const auto can_use_skin = [&](Ref npc) {
            return is_owned_clone(npc, player) && !is_already_tracked(npc) &&
                std::none_of(retiredActors.begin(), retiredActors.end(), [npc](Ref retired) { return same(npc, retired); }) &&
                (!hasHumanPed || A::IS_PED_HUMAN(npc)) &&
                (!hasMissionCheck || !A::IS_ENTITY_A_MISSION_ENTITY(npc)) &&
                (!hasIsDead || !A::IS_ENTITY_DEAD(npc)) &&
                (!hasInVeh || !A::IS_PED_IN_ANY_VEHICLE(npc, false, false, true));
        };
        std::optional<AppearanceRequest> confirmedAppearance;
        if (appearanceRequest) {
            const auto target = find_active_clone(clones, appearanceRequest->slot);
            if (target == clones.end() || !same(target->actor, appearanceRequest->recipient)) {
                appearanceRequest.reset();
            } else if (appearanceRequest->immediate) {
                confirmedAppearance = appearanceRequest;
            } else {
                const bool cancel = appearanceCancel.pressed() || padMenuEv.back;
                const bool confirm = appearanceConfirm.pressed() || padMenuEv.select;
                const bool prevNpc = appearancePrev.pressed() || padMenuEv.left;
                const bool nextNpc = appearanceNext.pressed() || padMenuEv.right;
                if (cancel) {
                    appearanceRequest.reset();
                } else {
                    // Build sorted candidate list within 25 m so the player can visually preview & cycle NPCs
                    constexpr float skinRadius = 25.0f;
                    const Vec3 cposRef = A::GET_ENTITY_COORDS(target->actor, true);
                    std::vector<std::pair<float, Ref>> candidates;
                    if (!appearanceRequest->aimed && finite(cposRef)) {
                        std::vector<Ref> peds(128);
                        const int total = shvi::world_get_all(SHVI_ENTITY_PED, peds.data(), static_cast<int>(peds.size()));
                        for (int k = 0; k < total && k < static_cast<int>(peds.size()); ++k) {
                            const Ref p = peds[k];
                            if (!valid(p) || !can_use_skin(p)) continue;
                            const Vec3 np = A::GET_ENTITY_COORDS(p, true);
                            if (!finite(np)) continue;
                            const float d2 = dist_sq(cposRef, np);
                            if (d2 <= skinRadius * skinRadius) candidates.push_back({d2, p});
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
                        appearanceMessage = "No eligible NPC within 25 m of this clone";
                    } else if (hasAimedEntity) {
                        Ref aimed{};
                        if (A::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(A::GET_PLAYER_INDEX(), shvi_p2u(&aimed)) &&
                            valid(aimed) && A::IS_ENTITY_A_PED(aimed) && can_use_skin(aimed)) {
                            appearanceRequest->highlightedNpc = aimed;
                            appearanceMessage = "Target NPC locked - press Enter or A to confirm";
                        } else {
                            appearanceRequest->highlightedNpc = {};
                            appearanceMessage = "Aim the protagonist at an eligible NPC within 25 m";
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
            };
            const auto selected = find_active_clone(clones, idx);
            if (selected == clones.end()) {
                appearance_feedback("Create that clone before changing its appearance");
                if (fromMenu && confirmedAppearance->immediate) appearanceRequest.reset();
                continue;
            }
            auto& clone = *selected;
            if (hasInVeh && A::IS_PED_IN_ANY_VEHICLE(clone.actor, false, false, true)) {
                appearance_feedback("The receiving clone must leave its vehicle");
                if (fromMenu && confirmedAppearance->immediate) appearanceRequest.reset();
                continue;
            }
            const Vec3 position = A::GET_ENTITY_COORDS(clone.actor, true);
            if (!finite(position)) continue;

            Ref npc{};
            Ref aimed{};
            constexpr float skinRadius = 25.0f;
            if (fromMenu && !confirmedAppearance->immediate && valid(confirmedAppearance->highlightedNpc) &&
                can_use_skin(confirmedAppearance->highlightedNpc)) {
                npc = confirmedAppearance->highlightedNpc;
            } else if ((!fromMenu || confirmedAppearance->aimed) && hasAimedEntity &&
                A::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(A::GET_PLAYER_INDEX(), shvi_p2u(&aimed)) && valid(aimed)) {
                const Vec3 playerPos = A::GET_ENTITY_COORDS(player, true);
                if (!A::IS_ENTITY_A_PED(aimed) || !can_use_skin(aimed) ||
                    !(dist_sq(playerPos, A::GET_ENTITY_COORDS(aimed, true)) <= skinRadius * skinRadius)) {
                    appearance_feedback("The targeted NPC is unavailable");
                    continue;
                }
                npc = aimed;
            } else if (!fromMenu || !confirmedAppearance->aimed) {
                npc = find_nearest_skin_source(position, skinRadius, can_use_skin);
            }
            if (!valid(npc)) {
                appearance_feedback(fromMenu && confirmedAppearance->aimed ?
                    "Aim the protagonist at an eligible NPC within 25 m" : "No eligible NPC near this clone");
                if (fromMenu && confirmedAppearance->immediate) appearanceRequest.reset();
                continue;
            }

            // Reuse this exact entity: the model key alone cannot retain the NPC's outfit.
            CloneSlot replacement{};
            replacement.actor = npc;
            replacement.slotId = clone.slotId;
            replacement.usesNpcAppearance = true;
            replacement.npcRelationship = hasGetRelGroup ? A::GET_PED_RELATIONSHIP_GROUP_HASH(npc) : 0;
            replacement.npcBlockedEvents = hasGetBlockAI && A::_GET_BLOCKING_OF_NON_TEMPORARY_EVENTS(npc);
            replacement.device = clone.device;
            replacement.extraWeapons = clone.extraWeapons;
            replacement.lastEquippedWeapon = clone.lastEquippedWeapon;
            replacement.weaponIdx = clone.weaponIdx;
            lock_clone_ai(npc, player, true);
            clear_npc_behavior(npc);
            A::SET_ENTITY_COORDS(npc, position, false, false, false, false, -1.0f);
            if (hasStand) A::TASK_STAND_STILL(npc, -1);
            arm_clone(replacement, hasGiveWpnCol);
            release_actor(clone, true);
            clone = replacement;
            char msg[160];
            std::snprintf(msg, sizeof(msg), "story_probe: clone %zu took exact NPC %llX:%llX (%s)",
                          idx + 1, static_cast<unsigned long long>(npc.lo), static_cast<unsigned long long>(npc.hi),
                          same(npc, aimed) ? "aimed" : "selected");
            api->log(msg);
            if (fromMenu) appearanceRequest.reset();
            update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
        }
        if (appearanceRequest && !appearanceRequest->immediate) {
            const char* instruction = appearanceRequest->aimed ?
                "Aim the protagonist at an NPC within 25 m" : "Select an eligible NPC within 25 m of this clone";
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

        if (g_reqToggleCam.exchange(false)) {
            api->log("story_probe: [Ctrl+6] camera toggle requested");
            if (dynamicCameraSelected) {
                dynamicCameraSelected = false;
                coopCam.hasPose = false;
                if (coopCam.active) coopCam.disable();
                update_hud_ready(clones, false, winmmPads);
            } else if (!coopCam.supported) {
                api->log("story_probe: [Ctrl+6] gameplay viewport hook unavailable");
                set_status("Dynamic camera unavailable for this game build");
            } else if (clones.empty()) {
                api->log("story_probe: [Ctrl+6] no clone is ready");
                set_status("Create a clone before enabling dynamic camera");
            } else {
                dynamicCameraSelected = true;
                nextCameraAttemptMs = 0;
            }
        }

        if (g_reqDelete.exchange(false)) {
            if (clones.empty()) {
                set_status("No active clone to remove");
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
                    set_status("Creating clone...");
                    break;
                }
            }
            if (!queued) set_status("All three clone slots are occupied");
        }

        for (auto it = pendingSpawns.begin(); it != pendingSpawns.end();) {
            if (!it->sample) {
                ++it;
                continue;
            }
            it->sample->Tick();
            Ref confirmed = it->sample->ConfirmedSpawn();
            // A task result identifies its own clone. Use observed peds only after
            // one request remains, since simultaneous clones share a model and spot.
            if (!valid(confirmed) && std::count_if(pendingSpawns.begin(), pendingSpawns.end(),
                    [](const PendingSpawn& spawn) { return bool(spawn.sample); }) == 1) {
                confirmed = it->observation.poll(player, tNow, is_already_tracked);
                if (valid(confirmed)) api->log("story_probe: clone confirmed by model and position in two reads");
            }
            if (valid(confirmed)) {
                if (!is_owned_clone(confirmed, player) || is_already_tracked(confirmed)) {
                    api->log("story_probe: clone identity check failed");
                    spawnFailed[it->slotId] = true;
                } else {
                    CloneSlot slot{};
                    slot.actor = confirmed;
                    slot.slotId = it->slotId;
                    const auto& preferences = slotPreferences[slot.slotId];
                    if (!legacyDemo) {
                        if (preferences.autoAssignDevice) {
                            slot.device = pick_default_device(clones, padConnected, winmmPads, primaryPad, slotPreferences);
                        } else if (preferences.device != primaryPad && !device_in_use(clones, preferences.device)) {
                            slot.device = preferences.device;
                        }
                    }
                    const Vec3 target = spot_near_player(player, hasForward, static_cast<int>(slot.slotId));
                    lock_clone_ai(confirmed, player);
                    if (hasClearTask) A::CLEAR_PED_TASKS(confirmed, true, true);
                    if (finite(target)) {
                        A::SET_ENTITY_COORDS(confirmed, target, false, false, false, false, -1.0f);
                    }
                    if (hasStand) A::TASK_STAND_STILL(confirmed, -1);
                    arm_clone(slot, hasGiveWpnCol);
                    clones.push_back(slot);
                    char logBuf[128];
                    std::snprintf(logBuf, sizeof(logBuf), "story_probe: clone %zu READY (device=%s)",
                                  slot.slotId + 1, device_name(legacyDemo
                                      ? demo_device(slot.slotId, g_demoTarget, primaryPad, clones) : slot.device, winmmPads));
                    api->log(logBuf);
                    update_hud_ready(clones, coopCam.renderConfirmed, winmmPads);
                }
                it = pendingSpawns.erase(it);
            } else if (tNow - it->startMs > 6000) {
                it->sample.reset();
                if (it->retriesLeft > 0) {
                    --it->retriesLeft;
                    it->waitingSinceMs = 0;
                    api->log("story_probe: spawn attempt timed out (6s), queued for retry");
                    ++it;
                } else {
                    api->log("story_probe: spawn failed after retries");
                    spawnFailed[it->slotId] = true;
                    it = pendingSpawns.erase(it);
                    set_status("Could not create the clone. Try again.");
                }
            } else {
                ++it;
            }
        }
        // Run one creation request at a time so a spawn stays associated with its slot.
        if (!pendingSpawns.empty() && std::none_of(pendingSpawns.begin(), pendingSpawns.end(),
                [](const PendingSpawn& spawn) { return bool(spawn.sample); })) {
            auto& retry = pendingSpawns.front();
            if (canWaitForPedOwner && !shvi::invoke<std::int32_t>(requestPedOwner)) {
                if (!retry.waitingSinceMs) {
                    retry.waitingSinceMs = tNow;
                    api->log("story_probe: waiting for a game script that can create the requested clone");
                } else if (tNow - retry.waitingSinceMs >= 30000) {
                    api->log("story_probe: no eligible game script for clone creation (30s)");
                    spawnFailed[retry.slotId] = true;
                    pendingSpawns.erase(pendingSpawns.begin());
                    set_status("The game could not create this clone here. Try again.");
                }
            } else if (start_spawn(retry.sample, retry.observation, player, "queued spawn requested near player")) {
                retry.startMs = tNow;
            } else {
                spawnFailed[retry.slotId] = true;
                pendingSpawns.erase(pendingSpawns.begin());
                set_status("Could not retry clone creation");
            }
        }

        // Auto-reunite clones when the protagonist respawns after death/arrest, screen fade, or a sudden teleport
        const Vec3 livePlayerPos = valid(player) ? A::GET_ENTITY_COORDS(player, true) : Vec3{};
        const bool screenFadedIn = !hasScreenFade || A::IS_SCREEN_FADED_IN();
        const bool protDeadOrBusted = valid(player) &&
            ((hasIsDead && A::IS_ENTITY_DEAD(player)) ||
             (hasPedDead && A::IS_PED_DEAD_OR_DYING(player, true)) ||
             (hasBeingArrested && A::IS_PED_BEING_ARRESTED(player) != 0));
        bool autoRespawnBring = false;
        if (protDeadOrBusted || !screenFadedIn) {
            if (!clones.empty()) pendingRespawnReunite = true;
        } else if (valid(player) && finite(livePlayerPos)) {
            const bool suddenWarp = hasLastPlayerPos && dist_sq(livePlayerPos, lastKnownPlayerPos) > (35.0f * 35.0f);
            if ((pendingRespawnReunite || suddenWarp) && !clones.empty()) {
                autoRespawnBring = true;
                pendingRespawnReunite = false;
                // Snap dynamic camera cleanly to the new spawn location instead of panning across the map
                coopCam.hasPose = false;
                if (coopCam.active) coopCam.disable();
                nextCameraAttemptMs = 0;
            }
            lastKnownPlayerPos = livePlayerPos;
            hasLastPlayerPos = true;
        }

        const bool manualBring = g_reqBring.exchange(false);
        if (manualBring || autoRespawnBring) {
            if (clones.empty()) {
                if (manualBring) {
                    set_status(!pendingSpawns.empty() ? "Wait for clone creation to finish" : "Create a clone before reuniting the team");
                }
            } else {
                for (int i = 0; i < static_cast<int>(clones.size()); ++i) {
                    auto& c = clones[i];
                    if (c.isDowned) continue; // Keep downed clones dead until revived manually from Co-op menu
                    Vec3 target = spot_near_player(player, hasForward, static_cast<int>(c.slotId));
                    if (finite(target)) {
                        if (hasClearTask) A::CLEAR_PED_TASKS(c.actor, true, true);
                        A::SET_ENTITY_COORDS(c.actor, target, false, false, false, false, -1.0f);
                        lock_clone_ai(c.actor, player, c.usesNpcAppearance);
                        if (hasStand) A::TASK_STAND_STILL(c.actor, -1);
                        c.wasMoving = false;
                        c.wasInVeh = false;
                        c.wasAiming = false;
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
            release_protected_drivers();
            passengerEntry.redirect(false);
            passengerEntry.take_request();
            if (coopCam.active) coopCam.disable();
            coopCamPausedForVeh = false;
            nextCameraAttemptMs = 0;
            continue;
        }

        Vec3 ppos = A::GET_ENTITY_COORDS(player, true);
        std::vector<Vec3> groupPositions;
        std::vector<Vec3> clonePositions(clones.size());
        std::vector<bool> cloneInVehList(clones.size(), false);
        if (finite(ppos)) groupPositions.push_back(ppos);
        for (std::size_t i = 0; i < clones.size(); ++i) {
            clonePositions[i] = A::GET_ENTITY_COORDS(clones[i].actor, true);
            if (!clones[i].isDowned && finite(clonePositions[i])) groupPositions.push_back(clonePositions[i]);
            cloneInVehList[i] = hasInVeh ? A::IS_PED_IN_ANY_VEHICLE(clones[i].actor, false, false, false) : false;
        }

        const bool playerInVeh = hasInVeh && A::IS_PED_IN_ANY_VEHICLE(player, false, false, false);
        const Ref playerVehicle = playerInVeh && hasGetVehUsing ? A::GET_VEHICLE_PED_IS_USING(player, false) : Ref{};
        auto playerApproach = get_vehicle_approach(player, hasEntering && !playerInVeh);
        const bool protectDriver = canBoardAsPassenger && hasGetVehUsing && finite(ppos);
        Ref nearbyCloneCar{};
        Ref interruptedCloneCar{};
        float closestCloneCar = kPassengerEntryRadius * kPassengerEntryRadius;
        if (protectDriver) {
            for (std::size_t i = 0; i < clones.size(); ++i) {
                const auto& clone = clones[i];
                if (!cloneInVehList[i] || tNow < clone.leavePendingUntilMs) continue;
                const Ref vehicle = A::GET_VEHICLE_PED_IS_USING(clone.actor, false);
                if (!valid(vehicle) || !A::DOES_ENTITY_EXIST(vehicle) ||
                    !same(A::GET_PED_IN_VEHICLE_SEAT(vehicle, kDriverSeat), clone.actor)) continue;
                const Vec3 position = A::GET_ENTITY_COORDS(vehicle, true);
                if (!finite(position)) continue;
                const float distance = dist_sq(ppos, position);
                if (distance < closestCloneCar) {
                    nearbyCloneCar = vehicle;
                    closestCloneCar = distance;
                }
                if ((hasGetJacker && same(A::GET_PEDS_JACKER(clone.actor), player)) ||
                    (hasBeingJacked && A::IS_PED_BEING_JACKED(clone.actor))) {
                    interruptedCloneCar = vehicle;
                }
                constexpr float guardRadius = kPassengerEntryRadius + 4.0f;
                if (playerInVeh || distance > guardRadius * guardRadius) continue;
                auto guard = std::find_if(protectedDrivers.begin(), protectedDrivers.end(),
                    [&](const ProtectedDriver& old) { return same(old.vehicle, vehicle); });
                if (guard == protectedDrivers.end()) {
                    protectedDrivers.push_back({vehicle, clone.actor,
                        canLockDoors ? A::GET_VEHICLE_DOOR_LOCK_STATUS(vehicle) : 0,
                        canLockForPlayer && A::GET_VEHICLE_DOORS_LOCKED_FOR_PLAYER(vehicle, player), tNow});
                    guard = std::prev(protectedDrivers.end());
                }
                guard->driver = clone.actor;
                guard->lastAtWheelMs = tNow;
                if (canLockDoors && A::GET_VEHICLE_DOOR_LOCK_STATUS(vehicle) < 2) {
                    A::SET_VEHICLE_DOORS_LOCKED(vehicle, 2);
                }
                if (canLockForPlayer && !A::GET_VEHICLE_DOORS_LOCKED_FOR_PLAYER(vehicle, player)) {
                    A::SET_VEHICLE_DOORS_LOCKED_FOR_ALL_PLAYERS(vehicle, true);
                }
            }
        }

        for (auto guard = protectedDrivers.begin(); guard != protectedDrivers.end();) {
            const auto driver = std::find_if(clones.begin(), clones.end(), [&](const CloneSlot& clone) {
                return same(clone.actor, guard->driver);
            });
            const bool guardRecent = protectDriver && driver != clones.end() &&
                tNow >= driver->leavePendingUntilMs && tNow - guard->lastAtWheelMs < 1200 &&
                A::DOES_ENTITY_EXIST(guard->vehicle);
            if (guardRecent && !playerInVeh && hasGetJacker &&
                same(A::GET_PEDS_JACKER(driver->actor), player)) {
                interruptedCloneCar = guard->vehicle;
            }
            if (guardRecent && !guard->returnDriverUntilMs && same(guard->vehicle, playerVehicle) &&
                same(A::GET_PED_IN_VEHICLE_SEAT(guard->vehicle, kDriverSeat), player)) {
                const auto seat = free_passenger_seat(guard->vehicle, hasSeatFree, {}, clones, player, tNow);
                if (seat) {
                    A::SET_PED_INTO_VEHICLE(player, guard->vehicle, *seat);
                    guard->returnDriverUntilMs = tNow + 3000;
                } else if (hasLeaveVeh) {
                    restore_vehicle_lock(*guard);
                    A::TASK_LEAVE_VEHICLE(player, guard->vehicle, 0, Ref{}, 0, 0);
                    guard->returnDriverUntilMs = tNow + 3000;
                    set_status("No free passenger seats");
                }
            }
            if (protectDriver && driver != clones.end() && tNow < guard->returnDriverUntilMs &&
                A::DOES_ENTITY_EXIST(guard->vehicle)) {
                if (!seat_free(guard->vehicle, kDriverSeat, hasSeatFree)) {
                    ++guard;
                    continue;
                }
                cancel_vehicle_entry(driver->actor);
                A::SET_PED_INTO_VEHICLE(driver->actor, guard->vehicle, kDriverSeat);
                api->log("story_probe: restored clone driver after interrupted entry");
            }
            if (protectDriver && guard->lastAtWheelMs == tNow) {
                ++guard;
            } else if (guardRecent && !playerInVeh &&
                       (same(guard->vehicle, playerApproach.vehicle) || same(guard->vehicle, interruptedCloneCar) ||
                        dist_sq(ppos, A::GET_ENTITY_COORDS(guard->vehicle, true)) <
                            kPassengerEntryRadius * kPassengerEntryRadius)) {
                ++guard;
            } else {
                restore_vehicle_lock(*guard);
                guard = protectedDrivers.erase(guard);
            }
        }

        const bool enterRequested = passengerEntry.take_request();
        const bool primaryEnterDown = vehicle_button_down(primaryPad, padStates, winmmPads);
        const bool primaryPressed = primaryEnterDown && !primaryEnterWasDown;
        const bool requestFromPrimary = enterRequested &&
            (primaryPad == InputDevice::None || primaryPad == InputDevice::Keyboard ||
             primaryEnterDown || primaryEnterWasDown);
        primaryEnterWasDown = primaryEnterDown;
        if (canBoardAsPassenger && !playerInVeh && finite(ppos) &&
            (!hasGameplayView || coopCam.renderConfirmed || A::IS_GAMEPLAY_CAM_RENDERING())) {
            const Ref nearest = valid(nearbyCloneCar) ? nearbyCloneCar :
                passengerEntry.nearby_vehicle(ppos, tNow, requestFromPrimary);
            const bool occupiedNearby = valid(nearest) && A::DOES_ENTITY_EXIST(nearest) &&
                (seat_occupied(nearest, kDriverSeat) ||
                 seat_reserved(nearest, kDriverSeat, {}, clones, player, tNow));
            passengerEntry.redirect(occupiedNearby);

            Ref target = interruptedCloneCar;
            if (valid(playerApproach.vehicle) &&
                (seat_occupied(playerApproach.vehicle, playerApproach.seat, player) ||
                 seat_reserved(playerApproach.vehicle, playerApproach.seat, {}, clones, player, tNow))) {
                target = playerApproach.vehicle;
            }
            if (hasIsJacking && A::IS_PED_JACKING(player)) {
                const Ref victim = hasGetJackTarget ? A::GET_JACK_TARGET(player) : Ref{};
                const Ref victimCar = valid(victim) && hasGetVehUsing
                    ? A::GET_VEHICLE_PED_IS_USING(victim, false) : Ref{};
                if (valid(victimCar)) target = victimCar;
                else if (!valid(target)) target = valid(playerApproach.vehicle) ? playerApproach.vehicle : nearest;
            }
            if (!valid(target) && occupiedNearby &&
                (requestFromPrimary || (primaryPressed && valid(nearbyCloneCar)))) target = nearest;

            if (valid(target) && A::DOES_ENTITY_EXIST(target)) {
                cancel_vehicle_entry(player);
                playerApproach = {};
                const auto seat = free_passenger_seat(target, hasSeatFree, {}, clones, player, tNow);
                if (seat) {
                    A::SET_PED_INTO_VEHICLE(player, target, *seat);
                    api->log("story_probe: protagonist assigned a free passenger seat");
                } else {
                    set_status("No free passenger seats");
                }
                if (same(target, interruptedCloneCar) && seat_free(target, kDriverSeat, hasSeatFree)) {
                    const auto guard = std::find_if(protectedDrivers.begin(), protectedDrivers.end(),
                        [&](const ProtectedDriver& old) { return same(old.vehicle, target); });
                    if (guard != protectedDrivers.end() && is_already_tracked(guard->driver) &&
                        A::DOES_ENTITY_EXIST(guard->driver)) {
                        cancel_vehicle_entry(guard->driver);
                        A::SET_PED_INTO_VEHICLE(guard->driver, target, kDriverSeat);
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

        const bool pauseForVehicle = dynamicCameraSelected && allInSameVeh;
        if (pauseForVehicle != coopCamPausedForVeh) {
            coopCamPausedForVeh = pauseForVehicle;
            if (pauseForVehicle) {
                set_status("Shared vehicle | Dynamic camera resumes when the team separates");
            } else {
                nextCameraAttemptMs = 0;
            }
        }

        const bool gameplayView = hasGameplayView && A::IS_GAMEPLAY_CAM_RENDERING();
        const bool cinematicView = (hasCinematicView && A::IS_CINEMATIC_CAM_RENDERING()) ||
            (hasIdleCamera && A::IS_CINEMATIC_IDLE_CAM_RENDERING());
        const bool useDynamicCamera = dynamicCameraSelected && !pauseForVehicle && groupPositions.size() >= 2 &&
            (gameplayView || cinematicView) && (!hasScreenFade || A::IS_SCREEN_FADED_IN());
        if (coopCam.active && !useDynamicCamera) {
            coopCam.disable();
        }
        if (useDynamicCamera && !coopCam.active && tNow >= nextCameraAttemptMs) {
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
            nextCameraAttemptMs = tNow + 3000;
        }
        if (coopCam.active) {
            // Prevent cinematic black horizontal bars (idle cam / cinematic cam button) during Dynamic camera.
            // Pulse INPUT_LOOK_LR above the stick deadzone (0.35f) every 6s (or immediately when cinematicView fires)
            // so the game's idle timer actually resets even while the protagonist controller is idle/muted.
            if (hasDisableControl) {
                A::DISABLE_CONTROL_ACTION(0, joaat("INPUT_VEH_CIN_CAM"), true);
                A::DISABLE_CONTROL_ACTION(0, 0x53296B75u /* INPUT_INSPECT_ZOOM */, true);
            }
            if (hasSetCtrlVal && (cinematicView || (tNow - lastIdleCamPokeMs >= 6000))) {
                A::SET_CONTROL_VALUE_NEXT_FRAME(0, 0xA987235Fu /* INPUT_LOOK_LR */, 0.35f);
                A::SET_CONTROL_VALUE_NEXT_FRAME(0, 0xD2047988u /* INPUT_LOOK_UD */, 0.15f);
                lastIdleCamPokeMs = tNow;
            }
            const bool wasRendering = coopCam.renderConfirmed;
            const bool followGameplayOrbit = gameplayView && !cinematicView && hasCamRot;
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
        } else if (!hasNativeCamRot || !get_cam_rot_basis_2d(nativeCamRot, camFx, camFy, camRx, camRy)) {
            get_screen_2d_basis_from_view(activeCamPos, activeLookAt, player, hasForward, camFx, camFy, camRx, camRy);
        }

        // Delayed weapon sync after a clone shares a ground pickup with the protagonist
        if (pendingTeamWeaponSyncAtMs && tNow >= pendingTeamWeaponSyncAtMs) {
            pendingTeamWeaponSyncAtMs = 0;
            const auto protWeapons = collect_ped_weapons(player, hasHasWeapon, hasGetCurWpn, hasBestWpn, hasHeldWpn);
            for (auto& ally : clones) {
                for (const std::uint32_t w : protWeapons) push_unique_weapon(ally.extraWeapons, w);
            }
        }

        // --- Protagonist auto-aim (active ONLY when Dynamic camera is active) ---
        const bool protOnFoot = valid(player) && (!hasInVeh || !A::IS_PED_IN_ANY_VEHICLE(player, false, false, true));
        const bool protDeadNow = valid(player) && ((hasIsDead && A::IS_ENTITY_DEAD(player)) ||
                                                   (hasPedDead && A::IS_PED_DEAD_OR_DYING(player, true)));
        const std::uint32_t protCurWpn = valid(player) ? clone_current_weapon(player, hasGetCurWpn, hasHeldWpn) : 0;
        const bool protCustomAimActive = coopCam.active && !menuBlocksGameplay && !g_demoTarget &&
                                         protOnFoot && !protDeadNow && finite(ppos) && is_firearm_weapon(protCurWpn);
        if (protCustomAimActive) {
            // Suppress native aim/attack inputs & player firing while Dynamic camera is active:
            // eliminates the white center crosshair, stops the native aim cam from pointing at the sky,
            // and prevents stray native bullets.
            if (hasDisableControl) {
                A::DISABLE_CONTROL_ACTION(0, 0xF84FA74Fu /* INPUT_AIM */, true);
                A::DISABLE_CONTROL_ACTION(0, 0x07CE1E61u /* INPUT_ATTACK */, true);
                A::DISABLE_CONTROL_ACTION(0, 0x406ADFAEu /* INPUT_ACCURATE_AIM */, true);
                A::DISABLE_CONTROL_ACTION(0, 0xF8982F00u /* INPUT_INTERACT_LOCKON */, true);
            }
            if (hasDisableFiring) {
                A::DISABLE_PLAYER_FIRING(static_cast<std::uint64_t>(A::GET_PLAYER_INDEX()), true);
            }
            float pMoveFwd = 0.0f, pMoveRight = 0.0f;
            float pStickR = 0.0f, pStickU = 0.0f;
            bool pAimInput = false;
            bool pFireInput = false;
            const InputDevice protActiveDev = (autoProtUsesKeyboard || primaryPad == InputDevice::Keyboard)
                ? InputDevice::Keyboard : primaryPad;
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
            const int manualSwitchDir =
                (switchRightDown && !protCombat.prevSwitchRight) ? 1 :
                ((switchLeftDown && !protCombat.prevSwitchLeft) ? -1 : 0);
            protCombat.prevSwitchLeft = switchLeftDown;
            protCombat.prevSwitchRight = switchRightDown;

            if (pAimInput || pFireInput) {
                const bool freshAim = !protCombat.wasAiming;
                protCombat.wasAiming = true;
                float pAimDx = camFx, pAimDy = camFy;
                const Ref target = update_aim_lock(
                    protCombat.aimLock, protCombat.lastSwitchMs, player, ppos,
                    pStickR, pStickU, camFx, camFy, camRx, camRy,
                    45.0f, player, clones, hasForward, hasIsDead, tNow, pAimDx, pAimDy, manualSwitchDir);
                // When no target is locked, aim horizontally straight ahead (never at the sky!)
                Vec3 aimPos{ppos.x + pAimDx * 25.0f, ppos.y + pAimDy * 25.0f, ppos.z + 0.45f};
                if (valid(target)) {
                    const Vec3 tp = target_aim_point(target, hasHumanPed);
                    if (finite(tp)) aimPos = tp;
                }
                const float aimHdg = wrap_rad(std::atan2(-(aimPos.x - ppos.x), aimPos.y - ppos.y));
                if (hasDesHeading) A::SET_PED_DESIRED_HEADING(player, aimHdg);
                if (hasHeading) A::SET_ENTITY_HEADING(player, aimHdg);

                if (hasAimWalkTask) {
                    const bool walking = (pMoveFwd * pMoveFwd + pMoveRight * pMoveRight) > 0.08f;
                    Vec3 go = ppos;
                    float aimSpeed = 0.0f;
                    if (walking) {
                        float mdx = camFx * pMoveFwd + camRx * pMoveRight;
                        float mdy = camFy * pMoveFwd + camRy * pMoveRight;
                        float mlen = std::hypot(mdx, mdy);
                        if (mlen > 0.001f) { mdx /= mlen; mdy /= mlen; }
                        go = Vec3{ppos.x + mdx * 3.0f, ppos.y + mdy * 3.0f, ppos.z};
                        aimSpeed = 1.0f;
                    } else {
                        float adx = aimPos.x - ppos.x, ady = aimPos.y - ppos.y;
                        float an = std::max(0.1f, std::hypot(adx, ady));
                        go = Vec3{ppos.x + (adx / an) * 20.0f, ppos.y + (ady / an) * 20.0f, ppos.z};
                        aimSpeed = 0.0f;
                    }
                    const bool goMoved = (std::fabs(go.x - protCombat.lastAimGo.x) + std::fabs(go.y - protCombat.lastAimGo.y)) > (walking ? 1.0f : 6.0f);
                    const bool aimMoved = (std::fabs(aimPos.x - protCombat.lastAimTarget.x) + std::fabs(aimPos.y - protCombat.lastAimTarget.y) + std::fabs(aimPos.z - protCombat.lastAimTarget.z)) > 1.0f;
                    if (freshAim || walking != protCombat.lastAimWalking || goMoved || aimMoved || (tNow - protCombat.lastAimTaskMs >= 2500)) {
                        A::TASK_GO_TO_COORD_WHILE_AIMING_AT_COORD(player, go, aimPos, aimSpeed, 0.5f, 0, 0, 0, Ref{});
                        protCombat.lastAimTaskMs = tNow;
                        protCombat.lastAimGo = go;
                        protCombat.lastAimTarget = aimPos;
                        protCombat.lastAimWalking = walking;
                    }
                }
                if (pFireInput) {
                    fire_assisted_bullet(player, protCurWpn, aimPos, protCombat.lastShotMs, tNow,
                                         hasWpnGroup, hasShootIgnore, hasShootBullet);
                }
            } else {
                if (protCombat.wasAiming) {
                    protCombat.wasAiming = false;
                    if (hasClearTask) A::CLEAR_PED_TASKS(player, false, false);
                }
                protCombat.aimLock = {};
            }
        } else {
            if (protCombat.wasAiming && valid(player)) {
                protCombat.wasAiming = false;
                if (hasClearTask) A::CLEAR_PED_TASKS(player, false, false);
            }
            protCombat.aimLock = {};
            protCombat.targetingModeSet = false;
        }

        for (std::size_t i = 0; i < clones.size(); ++i) {
            auto& c = clones[i];

            // Keep downed clones dead until the player manually revives them from the Co-op menu
            // (reviving uses RESURRECT_PED on the exact same entity, preserving any stolen NPC skin).
            bool isDead = (hasIsDead && A::IS_ENTITY_DEAD(c.actor)) ||
                          (hasPedDead && A::IS_PED_DEAD_OR_DYING(c.actor, true));
            if (isDead) {
                if (!c.isDowned) {
                    c.isDowned = true;
                    c.deadSinceMs = tNow;
                    c.wasMoving = false;
                    c.wasAiming = false;
                    c.underCloseAttack = false;
                    c.lastAimLock = {};
                    clear_clone_veh_target(c);
                    char msg[96];
                    std::snprintf(msg, sizeof(msg), "Clone %zu is downed - revive from Co-op menu", c.slotId + 1);
                    set_status(msg);
                    api->log("story_probe: clone downed, waiting for manual revive from Co-op menu");
                }
                continue;
            } else if (c.isDowned && tNow >= c.reviveGraceUntilMs) {
                c.isDowned = false;
                c.deadSinceMs = 0;
            }
            if (tNow < c.reviveGraceUntilMs) continue;

            Vec3 cpos = clonePositions[i];
            bool inVeh = cloneInVehList[i];

            // Retry equipping the best weapon as the async GTA VI loadout finishes streaming into the clone's hands
            if (tNow < c.pendingEquipUntilMs) {
                const std::uint32_t bestNow = hasBestWpn ? A::GET_BEST_PED_WEAPON(c.actor, false, true) : 0;
                const std::uint32_t curW = clone_current_weapon(c.actor, hasGetCurWpn, hasHeldWpn);
                if (is_firearm_weapon(bestNow)) {
                    c.lastEquippedWeapon = bestNow;
                    push_unique_weapon(c.extraWeapons, bestNow);
                    if (curW != bestNow && hasSetWeapon) {
                        A::SET_CURRENT_PED_WEAPON(c.actor, bestNow, true, 0, false, false, 4);
                        grant_ammo_to_ped(c.actor, bestNow, hasSetAmmoByType, hasRecAmmo, hasRefill);
                    } else if (curW == bestNow) {
                        c.pendingEquipUntilMs = 0;
                    }
                } else if (is_firearm_weapon(c.pendingEquipWeapon) && curW != c.pendingEquipWeapon && hasSetWeapon) {
                    A::SET_CURRENT_PED_WEAPON(c.actor, c.pendingEquipWeapon, true, 0, false, false, 4);
                }
            }

            // Ground item pickups for clones (optional team sharing from Co-op menu)
            if (!inVeh && clonePickupsEnabled && !menu.IsOpen() && finite(cpos)) {
                bool scheduleSync = false;
                if (try_clone_ground_pickup(c, c.slotId + 1, cpos, player, ppos, clones, sharePickupsEnabled, tNow,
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
                c.lastVehPosMs = 0;
                if (inVeh) {
                    c.enteredVehAtMs = tNow;
                    c.wasMoving = false;
                    if (hasMoveRate) A::SET_PED_MOVE_RATE_OVERRIDE(c.actor, 1.0f);
                    clear_clone_veh_target(c);
                }
            }

            const InputDevice device = legacyDemo
                ? demo_device(c.slotId, g_demoTarget, primaryPad, clones)
                : g_demoTarget == c.slotId + 1 ? primaryPad : c.device;
            CloneInput in = menuBlocksGameplay || device == InputDevice::None ? CloneInput{} :
                read_device_input(device, padStates, padConnected, winmmPads, prevJump, prevVehToggle, prevWeaponCycle, prevInteract);
            if (appearanceRequest && device == InputDevice::Keyboard) {
                in.aim = false;
                in.fire = false;
            }
            // Never let native AI start autonomous combat or fleeing on a clone when its player isn't aiming/firing
            if (!inVeh && !in.aim && !in.fire && !valid(c.targetVeh) &&
                ((hasInCombat && A::IS_PED_IN_COMBAT(c.actor, Ref{})) ||
                 (c.usesNpcAppearance && hasFleeing && A::IS_PED_FLEEING(c.actor)))) {
                clear_npc_behavior(c.actor);
                if (hasStand) A::TASK_STAND_STILL(c.actor, -1);
                c.wasMoving = false;
                c.wasAiming = false;
            }

            // Detect close-range animal / melee attack or ragdoll so the clone can break free with Square/X/B/E
            c.underCloseAttack = false;
            if (!inVeh && finite(cpos)) {
                const bool cloneRagdoll = hasIsRagdoll && A::IS_PED_RAGDOLL(c.actor);
                const bool cloneInMelee = hasInMelee && A::IS_PED_IN_MELEE_COMBAT(c.actor);
                Ref closeAttacker{};
                if (cloneRagdoll || cloneInMelee || in.jumpPressed || in.interactPressed) {
                    closeAttacker = find_combat_target(c.actor, cpos, camFx, camFy, 2.4f, player, clones, hasIsDead);
                }
                c.underCloseAttack = cloneRagdoll || cloneInMelee ||
                    (valid(closeAttacker) && hasHumanPed && !A::IS_PED_HUMAN(closeAttacker));
                const bool breakFreeRequested = (c.underCloseAttack && (in.jumpPressed || in.interactPressed)) ||
                    (in.interactPressed && valid(closeAttacker));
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
                    char msg[96];
                    std::snprintf(msg, sizeof(msg), "Clone %zu broke free!", c.slotId + 1);
                    set_status(msg);
                    continue;
                }
                // Manual interact button (B / Circle / E): force immediate ground pickup scan nearby
                if (in.interactPressed && clonePickupsEnabled) {
                    c.lastPickupCheckMs = 0;
                    bool scheduleSync = false;
                    if (try_clone_ground_pickup(c, c.slotId + 1, cpos, player, ppos, clones, sharePickupsEnabled, tNow,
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
                const bool conflict = exists && (seat_occupied(vehicle, c.targetSeat, c.actor) ||
                    (hasIsJacking && A::IS_PED_JACKING(c.actor)));
                const bool cancel = in.vehTogglePressed || in.jumpPressed || in.aim;
                if (exists && !conflict && !cancel && tNow < c.targetVehUntilMs) continue;

                cancel_vehicle_entry(c.actor);
                clear_clone_veh_target(c);
                if (conflict && !cancel) {
                    const auto seat = free_passenger_seat(vehicle, hasSeatFree, playerApproach, clones, c.actor, tNow);
                    if (seat && finite(cpos) &&
                        dist_sq(cpos, A::GET_ENTITY_COORDS(vehicle, true)) <= kPassengerEntryRadius * kPassengerEntryRadius) {
                        A::SET_PED_INTO_VEHICLE(c.actor, vehicle, *seat);
                    }
                    continue;
                }
                if (in.vehTogglePressed) continue;
            }

            // Anti-jacking symmetry: if this clone is ever trying to jack the protagonist or another clone,
            // cancel immediately and seat the clone in a free passenger seat instead.
            if (!inVeh && hasIsJacking && A::IS_PED_JACKING(c.actor)) {
                const Ref victim = hasGetJackTarget ? A::GET_JACK_TARGET(c.actor) : Ref{};
                const bool victimIsAlly = valid(victim) && (same(victim, player) || is_already_tracked(victim));
                if (victimIsAlly) {
                    const Ref victimCar = hasGetVehUsing ? A::GET_VEHICLE_PED_IS_USING(victim, false) : Ref{};
                    cancel_vehicle_entry(c.actor);
                    clear_clone_veh_target(c);
                    if (valid(victimCar) && A::DOES_ENTITY_EXIST(victimCar)) {
                        const auto seat = free_passenger_seat(victimCar, hasSeatFree, playerApproach, clones, c.actor, tNow);
                        if (seat) {
                            A::SET_PED_INTO_VEHICLE(c.actor, victimCar, *seat);
                            c.assignedVeh = victimCar;
                            c.assignedSeat = *seat;
                            c.assignedVehUntilMs = tNow + 1800;
                            lock_clone_ai(c.actor, player, c.usesNpcAppearance);
                        }
                    }
                    continue;
                }
            }

            // Retain disguised NPC clones if ambient AI tries to eject them right after boarding an ally vehicle
            if (!inVeh && c.usesNpcAppearance && valid(c.assignedVeh) &&
                tNow < c.assignedVehUntilMs && tNow >= c.leavePendingUntilMs && !in.vehTogglePressed) {
                if (A::DOES_ENTITY_EXIST(c.assignedVeh) && finite(cpos) &&
                    dist_sq(cpos, A::GET_ENTITY_COORDS(c.assignedVeh, true)) <= kPassengerEntryRadius * kPassengerEntryRadius) {
                    int targetSeat = c.assignedSeat;
                    if (targetSeat < kDriverSeat || seat_occupied(c.assignedVeh, targetSeat, c.actor)) {
                        const auto fallback = free_passenger_seat(c.assignedVeh, hasSeatFree, playerApproach, clones, c.actor, tNow);
                        targetSeat = fallback ? *fallback : -2;
                    }
                    if (targetSeat >= kDriverSeat) {
                        cancel_vehicle_entry(c.actor);
                        A::SET_PED_INTO_VEHICLE(c.actor, c.assignedVeh, targetSeat);
                        lock_clone_ai(c.actor, player, true);
                        continue;
                    }
                }
            }

            if (in.vehTogglePressed && tNow - c.lastVehToggleMs >= 300) {
                c.lastVehToggleMs = tNow;
                if (inVeh && hasGetVehUsing && hasLeaveVeh) {
                    const Ref vehicle = A::GET_VEHICLE_PED_IS_USING(c.actor, false);
                    if (valid(vehicle) && A::DOES_ENTITY_EXIST(vehicle)) {
                        A::TASK_LEAVE_VEHICLE(c.actor, vehicle, 0, Ref{}, 0, 0);
                        c.leavePendingUntilMs = tNow + 2000;
                        c.assignedVeh = {};
                        c.assignedSeat = -2;
                        c.assignedVehUntilMs = 0;
                        continue;
                    }
                } else if (!inVeh && canBoardAsPassenger && finite(cpos)) {
                    const Ref vehicle = find_nearest_vehicle(cpos, kPassengerEntryRadius);
                    if (valid(vehicle)) {
                        // Never allow a clone to claim the driver seat if the protagonist or another clone is already
                        // driving or boarding this vehicle.
                        bool allyHasWheel = (playerInVeh && same(playerVehicle, vehicle) &&
                                             same(A::GET_PED_IN_VEHICLE_SEAT(vehicle, kDriverSeat), player));
                        if (!allyHasWheel) {
                            for (std::size_t oi = 0; oi < clones.size(); ++oi) {
                                if (oi == i) continue;
                                if (cloneInVehList[oi] && hasGetVehUsing &&
                                    same(A::GET_VEHICLE_PED_IS_USING(clones[oi].actor, false), vehicle) &&
                                    same(A::GET_PED_IN_VEHICLE_SEAT(vehicle, kDriverSeat), clones[oi].actor)) {
                                    allyHasWheel = true;
                                    break;
                                }
                            }
                        }
                        const auto seat = allyHasWheel
                            ? free_passenger_seat(vehicle, hasSeatFree, playerApproach, clones, c.actor, tNow)
                            : choose_vehicle_seat(vehicle, hasSeatFree, playerApproach, clones, c.actor, tNow);
                        if (!seat) {
                            set_status("No free passenger seats");
                            continue;
                        }
                        A::CLEAR_PED_TASKS(c.actor, true, true);
                        c.wasMoving = false;
                        c.wasAiming = false;
                        c.lastTaskHdgRad = -10.0f;
                        // For passengers or disguised NPC clones, seat directly so ambient/jacking AI can never
                        // yank an ally out of the car or loop entering/exiting.
                        if (*seat != kDriverSeat || c.usesNpcAppearance || !hasEnterVeh) {
                            A::SET_PED_INTO_VEHICLE(c.actor, vehicle, *seat);
                            c.assignedVeh = vehicle;
                            c.assignedSeat = *seat;
                            c.assignedVehUntilMs = tNow + 1800;
                            lock_clone_ai(c.actor, player, c.usesNpcAppearance);
                        } else {
                            c.targetVeh = vehicle;
                            c.targetSeat = kDriverSeat;
                            c.targetVehUntilMs = tNow + kVehicleEntryTimeoutMs;
                            A::TASK_ENTER_VEHICLE(c.actor, vehicle, kVehicleEntryTimeoutMs, kDriverSeat, 2.0f, 1);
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
                    const bool cloneIsDriver = valid(veh) && hasGetSeat &&
                        same(A::GET_PED_IN_VEHICLE_SEAT(veh, kDriverSeat), c.actor);
                    if (cloneIsDriver) {
                        // Proportional analog steering via SET_VEHICLE_STEER_BIAS (Friendzone style)
                        if (hasSteerBias) {
                            A::SET_VEHICLE_STEER_BIAS(veh, std::fabs(in.steer) > 0.15f ? -in.steer : 0.0f);
                        }

                        // Measure forward speed along vehicle nose to separate braking from smooth reverse
                        float fwdSpeed = 0.0f;
                        Vec3 vp = A::GET_ENTITY_COORDS(veh, true);
                        if (finite(vp)) {
                            if (hasForward && c.lastVehPosMs > 0 && tNow > c.lastVehPosMs && (tNow - c.lastVehPosMs) < 500) {
                                Vec3 fw = A::GET_ENTITY_FORWARD_VECTOR(veh);
                                if (finite(fw)) {
                                    float dtVeh = static_cast<float>(tNow - c.lastVehPosMs) / 1000.0f;
                                    fwdSpeed = ((vp.x - c.lastVehPos.x) * fw.x + (vp.y - c.lastVehPos.y) * fw.y) / dtVeh;
                                }
                            }
                            c.lastVehPos = vp;
                            c.lastVehPosMs = tNow;
                        }

                        int action = 0;
                        if (in.handbrake) {
                            action = 1;
                        } else if (in.throttle > 0.15f) {
                            if (!hasSteerBias && in.steerLeft) action = 7;
                            else if (!hasSteerBias && in.steerRight) action = 8;
                            else action = (in.boost || in.throttle > 0.7f) ? 23 : 9;
                        } else if (in.brake > 0.15f && fwdSpeed > 1.5f) {
                            action = 6; // braking while moving forward
                        } else if (in.brake > 0.15f) {
                            // Use native AI reverse driving action (13=rev+left, 14=rev+right, 28=reverse straight)
                            action = in.steerLeft ? 13 : (in.steerRight ? 14 : 28);
                        } else if (!hasSteerBias && in.steerLeft) {
                            action = 4;
                        } else if (!hasSteerBias && in.steerRight) {
                            action = 5;
                        }

                        const bool keepNpcIdle = (action == 0 && c.usesNpcAppearance && (tNow - c.lastVehActionMs >= 220));
                        if (hasVehTempAction &&
                            (action != c.lastDriveAction || keepNpcIdle || (action != 0 && (tNow - c.lastVehActionMs >= 150)))) {
                            if (action != 0) {
                                A::TASK_VEHICLE_TEMP_ACTION(c.actor, veh, action, 250);
                            } else {
                                // Hold idle cleanly so city traffic AI never drives a disguised NPC clone away
                                A::TASK_VEHICLE_TEMP_ACTION(c.actor, veh, 1, c.usesNpcAppearance ? 280 : 100);
                            }
                            c.lastDriveAction = action;
                            c.lastVehActionMs = tNow;
                        }
                    } else {
                        // Passenger drive-by: cycle weapon, aim and shoot from the window
                        if (in.weaponCyclePressed) {
                            cycle_clone_weapon(c, c.slotId + 1, hasGiveWpnCol, hasHasWeapon, hasSetWeapon, hasGetCurWpn,
                                               hasBestWpn, hasHeldWpn, hasSetAmmoByType, hasRecAmmo, hasRefill);
                        }
                        if ((in.aim || in.fire) && finite(cpos)) {
                            const bool freshAim = !c.wasAiming;
                            c.wasAiming = true;
                            std::uint32_t w = clone_effective_weapon(c, hasGetCurWpn, hasHeldWpn);
                            if (!is_firearm_weapon(w) && freshAim) {
                                cycle_clone_weapon(c, c.slotId + 1, hasGiveWpnCol, hasHasWeapon, hasSetWeapon, hasGetCurWpn,
                                                   hasBestWpn, hasHeldWpn, hasSetAmmoByType, hasRecAmmo, hasRefill);
                                w = clone_effective_weapon(c, hasGetCurWpn, hasHeldWpn);
                            }
                            if (is_firearm_weapon(w)) {
                                float aimDx = camFx, aimDy = camFy;
                                const Ref prevLock = c.lastAimLock;
                                const Ref target = update_aim_lock(
                                    c.lastAimLock, c.lastAimSwitchMs, c.actor, cpos,
                                    in.aimRight, in.aimUp, camFx, camFy, camRx, camRy,
                                    45.0f, player, clones, hasForward, hasIsDead, tNow, aimDx, aimDy);
                                Vec3 aimPos{cpos.x + aimDx * 25.0f, cpos.y + aimDy * 25.0f, cpos.z + 0.4f};
                                if (valid(target)) {
                                    Vec3 tp = target_aim_point(target, hasHumanPed);
                                    if (finite(tp)) aimPos = tp;
                                }
                                const bool lockChanged = valid(target) && !same(target, prevLock);
                                if (freshAim || lockChanged || (tNow - c.lastAimTaskMs >= 1200)) {
                                    if (valid(target) && hasVehAimPed) A::TASK_VEHICLE_AIM_AT_PED(c.actor, target);
                                    else if (hasVehAimCoord) A::TASK_VEHICLE_AIM_AT_COORD(c.actor, aimPos);
                                    c.lastAimTaskMs = tNow;
                                }
                                if (in.fire) {
                                    fire_clone_weapon(c, w, aimPos, tNow, hasWpnGroup, hasMaxClip, hasReload, hasWpnEnt, hasShootIgnore, hasShootBullet);
                                }
                            }
                        } else if (c.wasAiming) {
                            c.wasAiming = false;
                            c.lastAimLock = {};
                            if (hasClearTask) A::CLEAR_PED_TASKS(c.actor, false, false);
                        }
                    }
                }
                continue;
            }

            if (in.weaponCyclePressed) {
                cycle_clone_weapon(c, c.slotId + 1, hasGiveWpnCol, hasHasWeapon, hasSetWeapon, hasGetCurWpn,
                                   hasBestWpn, hasHeldWpn, hasSetAmmoByType, hasRecAmmo, hasRefill);
            }

            // --- Aiming, strafing and firing on foot (always-on clone auto-aim) ---
            if ((in.aim || in.fire) && finite(cpos)) {
                clear_clone_veh_target(c);
                const bool freshAim = !c.wasAiming;
                c.wasAiming = true;
                c.wasMoving = false;
                if (hasMoveRate) A::SET_PED_MOVE_RATE_OVERRIDE(c.actor, 1.0f);

                float aimDx = camFx, aimDy = camFy;
                const Ref target = update_aim_lock(
                    c.lastAimLock, c.lastAimSwitchMs, c.actor, cpos,
                    in.aimRight, in.aimUp, camFx, camFy, camRx, camRy,
                    42.0f, player, clones, hasForward, hasIsDead, tNow, aimDx, aimDy);
                Vec3 aimPos{cpos.x + aimDx * 25.0f, cpos.y + aimDy * 25.0f, cpos.z + 0.45f};
                if (valid(target)) {
                    Vec3 tp = target_aim_point(target, hasHumanPed);
                    if (finite(tp)) aimPos = tp;
                }

                std::uint32_t w = clone_effective_weapon(c, hasGetCurWpn, hasHeldWpn);
                const bool armedNow = is_firearm_weapon(w);

                if (!armedNow) {
                    // Unarmed melee attack against closest foe in front
                    if (in.fire && valid(target) && hasCombatPed && (freshAim || (tNow - c.lastAimTaskMs >= 2000))) {
                        A::TASK_COMBAT_PED(c.actor, target, 0, 0, 0, 0);
                        c.lastAimTaskMs = tNow;
                    }
                    continue;
                }

                if (hasHeading) {
                    float aimHdg = wrap_rad(std::atan2(-(aimPos.x - cpos.x), aimPos.y - cpos.y));
                    A::SET_ENTITY_HEADING(c.actor, aimHdg);
                }

                // Strafe while aiming, or hold aim stance with arms up when standing still
                if (hasAimWalkTask) {
                    const bool walking = (in.moveFwd * in.moveFwd + in.moveRight * in.moveRight) > 0.08f;
                    Vec3 go = cpos;
                    float aimSpeed = 0.0f;
                    if (walking) {
                        float mdx = camFx * in.moveFwd + camRx * in.moveRight;
                        float mdy = camFy * in.moveFwd + camRy * in.moveRight;
                        float mlen = std::hypot(mdx, mdy);
                        if (mlen > 0.001f) { mdx /= mlen; mdy /= mlen; }
                        go = Vec3{cpos.x + mdx * 3.0f, cpos.y + mdy * 3.0f, cpos.z};
                        aimSpeed = 1.0f;
                    } else {
                        float adx = aimPos.x - cpos.x, ady = aimPos.y - cpos.y;
                        float an = std::max(0.1f, std::hypot(adx, ady));
                        go = Vec3{cpos.x + (adx / an) * 20.0f, cpos.y + (ady / an) * 20.0f, cpos.z};
                        aimSpeed = 0.0f;
                    }
                    const bool goMoved = (std::fabs(go.x - c.lastAimGo.x) + std::fabs(go.y - c.lastAimGo.y)) > (walking ? 1.0f : 6.0f);
                    const bool aimMoved = (std::fabs(aimPos.x - c.lastAimTarget.x) + std::fabs(aimPos.y - c.lastAimTarget.y) + std::fabs(aimPos.z - c.lastAimTarget.z)) > 1.0f;
                    if (freshAim || walking != c.lastAimWalking || goMoved || aimMoved || (tNow - c.lastAimTaskMs >= 3500)) {
                        A::TASK_GO_TO_COORD_WHILE_AIMING_AT_COORD(c.actor, go, aimPos, aimSpeed, 0.5f, 0, 0, 0, Ref{});
                        c.lastAimTaskMs = tNow;
                        c.lastAimGo = go;
                        c.lastAimTarget = aimPos;
                        c.lastAimWalking = walking;
                    }
                }

                if (in.fire) {
                    fire_clone_weapon(c, w, aimPos, tNow, hasWpnGroup, hasMaxClip, hasReload, hasWpnEnt, hasShootIgnore, hasShootBullet);
                }
                continue;
            } else if (c.wasAiming) {
                c.wasAiming = false;
                c.lastAimLock = {};
                if (hasStand) A::TASK_STAND_STILL(c.actor, -1);
            }

            if (in.jumpPressed && hasJump && (tNow - c.lastJumpMs > 700)) {
                c.lastJumpMs = tNow;
                if (hasMoveRate) A::SET_PED_MOVE_RATE_OVERRIDE(c.actor, 1.0f);
                c.wasMoving = false;
                A::TASK_JUMP(c.actor, false);
                continue;
            }
            if (c.lastJumpMs && tNow - c.lastJumpMs < 350) continue;

            const float inputMag = std::min(1.0f, std::hypot(in.moveFwd, in.moveRight));
            if (inputMag > 0.08f && finite(cpos)) {
                float dx = camFx * in.moveFwd + camRx * in.moveRight;
                float dy = camFy * in.moveFwd + camRy * in.moveRight;
                const float length = std::hypot(dx, dy);
                dx /= length;
                dy /= length;
                const float heading = wrap_rad(std::atan2(-dx, dy));
                const float pace = in.sprint ? 3.0f : in.walk ? 1.0f : clampf(inputMag * 2.0f, 0.8f, 2.0f);

                if (mode == MoveMode::Anim && hasWalkTask) {
                    if (refresh_walk_task(c, heading, pace, tNow)) {
                        const Vec3 dest{cpos.x + dx * 6.0f, cpos.y + dy * 6.0f, cpos.z};
                        A::TASK_GO_TO_COORD_ANY_MEANS(c.actor, dest, pace, Ref{}, false, 0, 0.0f);
                        c.lastWalkTaskMs = tNow;
                        c.lastTaskHdgRad = heading;
                        c.lastWalkPace = pace;
                    }
                    if (hasDesHeading) A::SET_PED_DESIRED_HEADING(c.actor, heading);
                    if (hasDesBlend) A::SET_PED_DESIRED_MOVE_BLEND_RATIO(c.actor, pace);
                } else {
                    const float speed = (in.sprint ? 6.5f : 2.4f) * inputMag;
                    const Vec3 next{cpos.x + dx * speed * dt, cpos.y + dy * speed * dt, cpos.z};
                    A::SET_ENTITY_COORDS(c.actor, next, false, false, false, false, -1.0f);
                    if (hasHeading) A::SET_ENTITY_HEADING(c.actor, heading);
                }
                c.wasMoving = true;
            } else if (c.wasMoving) {
                c.wasMoving = false;
                c.lastTaskHdgRad = -10.0f;
                if (mode == MoveMode::Anim) {
                    if (hasDesBlend) A::SET_PED_DESIRED_MOVE_BLEND_RATIO(c.actor, 0.0f);
                    if (hasStand) A::TASK_STAND_STILL(c.actor, -1);
                    else if (hasClearTask) A::CLEAR_PED_TASKS(c.actor, false, false);
                }
            }
        }

        // Draw overhead player badges (anchored to exact skel_head bone), lock-on reticles, and break-free prompts
        if (menuAvailable && !menu.IsOpen() && hasScreenCoord) {
            shvi::ui::DrawList reticles;
            constexpr std::int32_t kSkelHeadHash = static_cast<std::int32_t>(0x34C53E77u); // skel_head in build 1794606036
            const auto append_head_badge = [&](Ref ped, bool inVehNow, shvi::ui::Color accent, const char* label) {
                if (!valid(ped) || !A::DOES_ENTITY_EXIST(ped)) return;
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

                using Cmd = shvi::ui::DrawCmd;
                const std::size_t len = std::strlen(label);
                const float badgeW = std::max(0.024f, 0.012f + static_cast<float>(len) * 0.0056f);
                constexpr float badgeH = 0.022f;
                const float bx = sx - badgeW * 0.5f;
                const float by = sy - badgeH - 0.004f;
                // Translucent dark pill + colored top accent + centered label + downward head pointer
                reticles.push_back({Cmd::Rect, bx, by, badgeW, badgeH, {12, 14, 18, 195}, {}});
                reticles.push_back({Cmd::Rect, bx, by, badgeW, 0.0024f, accent, {}});
                reticles.push_back({Cmd::Rect, sx - 0.0012f, by + badgeH, 0.0024f, 0.0045f, accent, {}});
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
            };

            constexpr shvi::ui::Color kCloneColors[3] = {
                {95, 245, 130, 245},
                {255, 185, 70, 245},
                {245, 110, 235, 245},
            };
            constexpr const char* kCloneTags[3] = {"P2", "P3", "P4"};

            if (!clones.empty() || coopCam.active) {
                append_head_badge(player, playerInVeh, {90, 235, 255, 245}, "P1");
                for (std::size_t idx = 0; idx < clones.size(); ++idx) {
                    const auto& c = clones[idx];
                    if (c.slotId >= 3) continue;
                    const bool cInVeh = idx < cloneInVehList.size() && cloneInVehList[idx];
                    if (c.isDowned) {
                        char downLbl[16];
                        std::snprintf(downLbl, sizeof(downLbl), "P%zu DOWN", c.slotId + 2);
                        append_head_badge(c.actor, cInVeh, {245, 95, 95, 245}, downLbl);
                    } else {
                        append_head_badge(c.actor, cInVeh, kCloneColors[c.slotId], kCloneTags[c.slotId]);
                    }
                }
            }

            const auto append_lock_reticle = [&](Ref target, shvi::ui::Color color, const char* tag) {
                if (!valid(target) || !A::DOES_ENTITY_EXIST(target)) return;
                const Vec3 tp = target_aim_point(target, hasHumanPed);
                if (!finite(tp)) return;
                float sx = 0.0f, sy = 0.0f;
                if (A::GET_SCREEN_COORD_FROM_WORLD_COORD(tp, shvi_p2u(&sx), shvi_p2u(&sy)) &&
                    sx >= 0.02f && sx <= 0.98f && sy >= 0.02f && sy <= 0.98f) {
                    coop_menu::Menu::AppendReticle(reticles, sx, sy, color, tag);
                }
            };
            if (coopCam.active && valid(protCombat.aimLock)) {
                append_lock_reticle(protCombat.aimLock, {80, 235, 255, 235},
                                    protCombat.usingKeyboard ? "P1 [Q/E]" : "P1 [LB/RB]");
            }
            for (const auto& c : clones) {
                if (c.wasAiming && valid(c.lastAimLock) && c.slotId < 3) {
                    append_lock_reticle(c.lastAimLock, kCloneColors[c.slotId], kCloneTags[c.slotId]);
                }
                if (c.underCloseAttack && valid(c.actor) && A::DOES_ENTITY_EXIST(c.actor) && c.slotId < 3) {
                    const Vec3 cp = A::GET_ENTITY_COORDS(c.actor, true);
                    float sx = 0.0f, sy = 0.0f;
                    if (finite(cp) &&
                        A::GET_SCREEN_COORD_FROM_WORLD_COORD(Vec3{cp.x, cp.y, cp.z + 1.05f},
                                                             shvi_p2u(&sx), shvi_p2u(&sy)) &&
                        sx >= 0.02f && sx <= 0.90f && sy >= 0.05f && sy <= 0.95f) {
                        char promptText[48];
                        std::snprintf(promptText, sizeof(promptText), "C%zu: Square/X/Space break free!", c.slotId + 1);
                        reticles.push_back({shvi::ui::DrawCmd::Text, sx, sy, 0, 0, {255, 230, 80, 255}, promptText});
                    }
                }
            }
            if (!reticles.empty()) shvi::ui::Submit(menuRenderer, reticles);
        }
    }
}

} // namespace

extern "C" SHVI_PLUGIN_EXPORT int shvi_plugin_load(const shvi_api* api) {
    if (!shvi_api_compatible(api) || !SHVI_API_HAS(api, native_exists) || !api->native_exists)
        return SHVI_E_ABI_MISMATCH;
    shvi::api() = api;
    const char* demo = std::getenv("LARP_COOP_DEMO");
    g_demoEnabled = demo && std::string_view(demo) == "1";
    if (SHVI_API_HAS(api, keyboard_register) && api->keyboard_register) {
        g_keyboardRegistered = api->keyboard_register(&on_key, nullptr) == SHVI_OK;
    }
    api->log("story_probe: loaded (protected drivers, exact NPC appearance with actor handback and persistent dynamic camera)");
    if (g_demoEnabled) api->log("story_probe: main input transfer enabled for testing");
    return api->script_register(SHVI_THIS_MODULE, run, nullptr);
}
