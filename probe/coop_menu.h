#pragma once

#include <shvi/vi_ui.hpp>

#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace coop_menu {

enum class Operation {
    Create, Remove, Revive, Assign, AssignProtagonist, Reunite, Camera, Transfer, SetTestingTarget,
    ToggleAppearance, BorrowNearby, BorrowAimed, BorrowQuickNearest, SetCloneCharacter,
    CopyWeaponsToClone, CopyWeaponsToAll, CycleCloneWeapon, SetCloneWeapon,
    ToggleClonePickups, ToggleSharePickups
};
enum class SlotState { Empty, Creating, Active, Failed };

struct Command {
    Operation operation;
    std::size_t slot = 0;
    int device = -1;
    std::uint32_t hash = 0;
};

struct WeaponChoice {
    std::uint32_t hash;
    std::string name;
    bool operator==(const WeaponChoice& other) const {
        return hash == other.hash && name == other.name;
    }
};

struct CharacterChoice {
    std::uint32_t hash;
    std::string name;
    bool operator==(const CharacterChoice& other) const {
        return hash == other.hash && name == other.name;
    }
};

struct Device {
    int id;
    std::string name;
    bool available;
    bool operator==(const Device& other) const {
        return id == other.id && name == other.name && available == other.available;
    }
};

struct Slot {
    SlotState state = SlotState::Empty;
    bool downed = false;
    std::string assignment = "Automatic";
    std::string weapon = "Unarmed";
    std::string character = "Jason";
    std::vector<Device> devices;
    std::vector<WeaponChoice> weapons;
    std::vector<CharacterChoice> characters;
    bool operator==(const Slot& other) const {
        return state == other.state && downed == other.downed &&
            assignment == other.assignment && weapon == other.weapon &&
            character == other.character && devices == other.devices &&
            weapons == other.weapons && characters == other.characters;
    }
};

struct View {
    std::string protagonist;
    std::vector<Device> protagonistDevices;
    std::array<Slot, 3> clones;
    bool hasClones = false;
    bool cameraAvailable = false;
    bool cameraSelected = false;
    bool borrowingEnabled = true;
    bool aimAvailable = false;
    bool clonePickupsEnabled = true;
    bool sharePickupsEnabled = true;
    bool testingEnabled = false;
    bool testingAvailable = false;
    std::size_t testingTargetIndex = 0;
    std::string testingTarget;
    bool operator==(const View& other) const {
        return protagonist == other.protagonist && protagonistDevices == other.protagonistDevices &&
            clones == other.clones && hasClones == other.hasClones &&
            cameraAvailable == other.cameraAvailable && cameraSelected == other.cameraSelected &&
            borrowingEnabled == other.borrowingEnabled && aimAvailable == other.aimAvailable &&
            clonePickupsEnabled == other.clonePickupsEnabled &&
            sharePickupsEnabled == other.sharePickupsEnabled &&
            testingEnabled == other.testingEnabled && testingAvailable == other.testingAvailable &&
            testingTargetIndex == other.testingTargetIndex &&
            testingTarget == other.testingTarget;
    }
};

class Menu {
public:
    bool IsOpen() const { return menu_ && menu_->IsOpen(); }
    void SetOpen(bool open) { if (menu_) menu_->SetOpen(open); }
    bool IsOnTestingPage() const {
        if (!IsOpen() || testingRootIndex_ < 0) return false;
        const auto path = menu_->Path();
        return path.size() >= 2 && path[0] == testingRootIndex_;
    }

    void Update(const View& view) {
        if (view_ && *view_ == view) return;
        const bool open = IsOpen();
        const auto path = menu_ ? menu_->Path() : std::vector<int>{};
        view_ = view;
        menu_ = std::make_unique<shvi::ui::Menu>("4 PLAYERS CO-OP");
        auto& root = menu_->Root();
        auto& protagonist = menu_->AddPage("Protagonist");
        if (view.protagonistDevices.empty()) {
            protagonist.Section("Device assignment requires the co-op input bridge");
        } else {
            auto& devices = menu_->AddPage("Device");
            protagonist.Submenu("Device", devices).Tag(view.protagonist, kStatus);
            if (view.protagonist.find("disconnected") != std::string::npos) {
                protagonist.Section("Reconnect the controller or choose another device");
            }
            for (const auto& device : view.protagonistDevices) {
                if (device.available) Button(devices, device.name, {Operation::AssignProtagonist, 0, device.id});
                else devices.Section(device.name);
            }
        }
        root.Submenu("Protagonist", protagonist).Tag(view.protagonist, kStatus);

        for (std::size_t index = 0; index < view.clones.size(); ++index) {
            const auto& slot = view.clones[index];
            const auto name = "Clone " + std::to_string(index + 1);
            auto& page = menu_->AddPage(name);
            auto& devices = menu_->AddPage("Device");
            const char* state = slot.state == SlotState::Active ? (slot.downed ? "Downed" : "Active") :
                slot.state == SlotState::Creating ? "Creating..." :
                slot.state == SlotState::Failed ? "Creation failed" : "Not created";
            const shvi::ui::Color stateColor = slot.state == SlotState::Active ? (slot.downed ? kTagDowned : kTagActive) :
                slot.state == SlotState::Creating ? kTagCreating :
                slot.state == SlotState::Failed ? kTagFailed : kTagMuted;
            root.Submenu(name, page).Tag(state, stateColor);
            switch (slot.state) {
                case SlotState::Empty:
                    Button(page, "Create", {Operation::Create, index});
                    break;
                case SlotState::Failed:
                    Button(page, "Retry creation", {Operation::Create, index});
                    page.Section("The game did not create this clone");
                    break;
                case SlotState::Active: {
                    if (slot.downed) {
                        Button(page, "Revive", {Operation::Revive, index})
                            .Hint("Revive this clone next to the protagonist keeping its exact appearance");
                    }
                    Button(page, "Remove", {Operation::Remove, index});
                    auto& weaponPage = menu_->AddPage("Weapon");
                    page.Submenu("Weapon", weaponPage).Tag(slot.weapon, kStatus);
                    Button(weaponPage, "Copy protagonist weapons", {Operation::CopyWeaponsToClone, index})
                        .Hint("Copy the protagonist's current weapons to this clone");
                    Button(weaponPage, "Cycle weapon", {Operation::CycleCloneWeapon, index})
                        .Hint("Switch to next weapon (in-game: Tab, LB, or L1)");
                    for (const auto& w : slot.weapons) {
                        Button(weaponPage, w.name, {Operation::SetCloneWeapon, index, -1, w.hash});
                    }
                    auto& skinPage = menu_->AddPage("Story Characters [Beta]");
                    page.Submenu("Story Characters", skinPage)
                        .Tag(slot.character, kStatus)
                        .Hint("Available characters depend on your current story progress (Beta)");
                    skinPage.Section("Available characters depend on your story progress");
                    skinPage.Section("Some characters may lack textures in early chapters");
                    for (const auto& ch : slot.characters) {
                        Button(skinPage, ch.name, {Operation::SetCloneCharacter, index, -1, ch.hash})
                            .Hint("Swap this clone to a story character loaded at this story point");
                    }
                    auto& appearance = menu_->AddPage("Appearance (NPC) [Beta]");
                    page.Submenu("Change appearance (NPC)", appearance)
                        .Tag("Beta", kTagDowned)
                        .Hint("Experimental: NPC skins can cause vehicle/AI issues. Default Jason recommended.");
                    appearance.Section("WARNING: Experimental - may cause vehicle & AI bugs");
                    appearance.Section("Recommended: keep default Jason clone for stability");
                    Button(appearance, "Pick nearby NPC (highlighted)", {Operation::BorrowNearby, index})
                        .Hint("Highlights NPCs on screen: Left/Right cycles, Enter/A confirms");
                    Button(appearance, "Take nearest NPC now", {Operation::BorrowQuickNearest, index})
                        .Hint("Immediately swap this clone to the closest eligible NPC");
                    if (view.aimAvailable) {
                        Button(appearance, "Aim at NPC", {Operation::BorrowAimed, index})
                            .Hint("Aim with the protagonist and confirm with Enter or A");
                    }
                    break;
                }
                case SlotState::Creating:
                    page.Section("Creating...");
                    break;
            }
            page.Submenu("Device", devices).Tag(slot.assignment, kStatus);
            for (const auto& device : slot.devices) {
                if (device.available) Button(devices, device.name, {Operation::Assign, index, device.id});
                else devices.Section(device.name);
            }
        }

        if (view.hasClones) Button(root, "Reunite team", {Operation::Reunite});
        else root.Section("Reunite team requires a clone");

        auto& weapons = menu_->AddPage("Weapons & pickups");
        root.Submenu("Weapons & pickups", weapons)
            .Tag(view.clonePickupsEnabled ? (view.sharePickupsEnabled ? "Team" : "Clone") : "Off",
                 view.clonePickupsEnabled ? kTagOn : kTagMuted);
        if (view.hasClones) {
            Button(weapons, "Copy protagonist weapons to all clones", {Operation::CopyWeaponsToAll})
                .Hint("Copy the protagonist's weapons to every active clone");
        } else {
            weapons.Section("Create a clone to copy weapons");
        }
        Button(weapons, "Clone ground pickups", {Operation::ToggleClonePickups})
            .Tag(view.clonePickupsEnabled ? "On" : "Off", view.clonePickupsEnabled ? kTagOn : kTagMuted)
            .Hint("Allow clones to pick up items and weapons from the ground");
        Button(weapons, "Share clone pickups", {Operation::ToggleSharePickups})
            .Tag(view.sharePickupsEnabled ? "Team" : "Clone only", view.sharePickupsEnabled ? kTagOn : kTagMuted)
            .Hint("Pass items picked up by a clone to the protagonist and other clones");
        weapons.Section("Protagonist auto-aim is active with Dynamic camera");
        weapons.Section("Clones always use auto-aim (Tab / LB / L1 cycles weapons)");

        auto& appearance = menu_->AddPage("Appearance borrowing [Beta]");
        root.Submenu("Appearance borrowing", appearance)
            .Tag(view.borrowingEnabled ? "Beta" : "Off", view.borrowingEnabled ? kTagDowned : kTagMuted)
            .Hint("Experimental: NPC skins may cause vehicle/AI bugs. Default Jason recommended.");
        appearance.Section("WARNING: Experimental - NPC skins may cause vehicle/AI bugs");
        appearance.Section("Recommended: keep default Jason clones for best stability");
        Button(appearance, view.borrowingEnabled ? "Disable borrowing" : "Enable borrowing",
            {Operation::ToggleAppearance});
        appearance.Section("To test: open Clone X -> Change appearance (NPC)");
        appearance.Section("Enter / A confirms. Backspace / B cancels.");
        if (view.cameraAvailable) {
            Button(root, "Dynamic camera", {Operation::Camera})
                .Tag(view.cameraSelected ? "On" : "Off", view.cameraSelected ? kTagOn : kTagMuted)
                .Hint("Enter or Ctrl+6 toggles the dynamic camera");
        } else {
            root.Section("Dynamic camera unavailable");
        }

        auto& testing = menu_->AddPage("Testing");
        testingRootIndex_ = static_cast<int>(root.Items().size());
        root.Submenu("Testing", testing).Tag(view.testingAvailable ? view.testingTarget : "", kStatus);
        testing.Section("Live control: move characters while this page stays open (D-Pad navigates)");
        if (view.testingAvailable) {
            Button(testing, "Control Protagonist", {Operation::SetTestingTarget, 0})
                .Tag(view.testingTargetIndex == 0 ? "Active" : "", view.testingTargetIndex == 0 ? kTagActive : kTagMuted);
            for (std::size_t idx = 0; idx < view.clones.size(); ++idx) {
                if (view.clones[idx].state != SlotState::Active) continue;
                Button(testing, "Control Clone " + std::to_string(idx + 1), {Operation::SetTestingTarget, idx + 1})
                    .Tag(view.testingTargetIndex == idx + 1 ? "Active" : "", view.testingTargetIndex == idx + 1 ? kTagActive : kTagMuted);
            }
            Button(testing, "Cycle next character", {Operation::Transfer})
                .Tag(view.testingTarget, kStatus)
                .Hint("Stays in menu so you can pick the character you want");
        } else if (view.testingEnabled) {
            testing.Section(view.hasClones ? "Assign a device to the protagonist first" : "Create a clone first");
        } else {
            testing.Section("Available in development and Demo mode");
        }
        menu_->RestorePath(path);
        menu_->SetOpen(open);
    }

    std::optional<Command> Handle(shvi::ui::Action action) {
        command_.reset();
        if (menu_) menu_->Handle(action);
        return command_;
    }

    shvi::ui::DrawList Layout() const {
        using namespace shvi::ui;
        if (!IsOpen()) return {};

        constexpr Color panel{13, 14, 18, 178};
        constexpr Color frame{104, 96, 90, 185};
        constexpr Color divider{255, 255, 255, 26};
        constexpr Color amber{255, 152, 41, 255};
        constexpr Color amberText{255, 192, 104, 255};
        constexpr Color muted{182, 186, 198, 255};
        constexpr Color white{242, 243, 247, 255};

        Style style;
        style.x = 0.030f;
        style.y = 0.050f;
        style.width = 0.365f;
        style.padX = 0.016f;
        style.headerHeight = 0.074f;
        style.subHeight = 0.047f;
        style.itemHeight = 0.043f;
        style.footerHeight = 0.063f;
        style.titleScale = 0.60f;
        style.subScale = 0.27f;
        style.itemScale = 0.36f;
        style.tagScale = 0.29f;
        style.hintScale = 0.28f;

        const auto& page = menu_->Current();
        const bool isRoot = &page == &menu_->Root();
        const auto& items = page.Items();
        const int top = menu_->ScrollTop(style);
        const int shown = std::min(style.maxVisible, static_cast<int>(items.size()) - top);
        const float left = style.x + style.padX;
        const float right = style.x + style.width - style.padX;
        const float headBottom = style.y + style.headerHeight;
        const float listTop = headBottom + style.subHeight;
        const float footerTop = listTop + shown * style.itemHeight + 0.007f;
        const float panelHeight = footerTop + style.footerHeight - style.y;
        const float valueRight = right - 0.020f;

        DrawList draw;
        draw.reserve(320);
        auto rect = [&](float x, float y, float w, float h, Color color) {
            draw.push_back({DrawCmd::Rect, x, y, w, h, color, {}});
        };
        auto text = [&](std::string label, float x, float centerY, float scale,
                        int face, Color color, Align align = Align::Left) {
            draw.push_back({DrawCmd::Text, x, centerY - scale * style.textHeight * 0.5f,
                            0, 0, color, std::move(label), scale, face, align});
        };

        // The engine backend exposes rectangles and text. Use horizontal strips at the
        // corners, with the X radius adjusted for the SDK's layout aspect ratio.
        auto rounded = [&](float x, float y, float w, float h, float radius, Color color) {
            const int slices = std::max(4, static_cast<int>(radius * 600.0f));
            const float step = radius / slices;
            rect(x, y + radius, w, h - 2.0f * radius, color);
            for (int i = 0; i < slices; ++i) {
                const float distance = 1.0f - (i + 0.5f) / slices;
                const float inset = radius * (1.0f - std::sqrt(1.0f - distance * distance)) / style.aspect;
                rect(x + inset, y + i * step, w - 2.0f * inset, step, color);
                rect(x + inset, y + h - (i + 1) * step, w - 2.0f * inset, step, color);
            }
        };
        auto roundedBorder = [&](float x, float y, float w, float h, float radius, float bx, float by, Color color) {
            const int slices = std::max(4, static_cast<int>(radius * 600.0f));
            const float step = radius / slices;
            rect(x, y + radius, bx, h - 2.0f * radius, color);
            rect(x + w - bx, y + radius, bx, h - 2.0f * radius, color);
            for (int i = 0; i < slices; ++i) {
                const float d0 = 1.0f - (i + 0.5f) / slices;
                const float inset0 = radius * (1.0f - std::sqrt(1.0f - d0 * d0)) / style.aspect;
                const float yt = y + i * step;
                const float yb = y + h - (i + 1) * step;
                if (i == 0) {
                    rect(x + inset0, y, w - 2.0f * inset0, by, color);
                    rect(x + inset0, y + h - by, w - 2.0f * inset0, by, color);
                } else {
                    const float dPrev = 1.0f - (i - 0.5f) / slices;
                    const float insetPrev = radius * (1.0f - std::sqrt(1.0f - dPrev * dPrev)) / style.aspect;
                    const float segW = std::max(bx, (insetPrev - inset0) + bx);
                    rect(x + inset0, yt, segW, step, color);
                    rect(x + w - inset0 - segW, yt, segW, step, color);
                    rect(x + inset0, yb, segW, step, color);
                    rect(x + w - inset0 - segW, yb, segW, step, color);
                }
            }
        };
        constexpr float borderY = 0.0012f;
        const float borderX = borderY / style.aspect;
        rounded(style.x + borderX, style.y + borderY, style.width - 2.0f * borderX,
                panelHeight - 2.0f * borderY, 0.020f - borderY, panel);
        roundedBorder(style.x, style.y, style.width, panelHeight, 0.020f, borderX, borderY, frame);

        const float headerMid = style.y + style.headerHeight * 0.5f;
        constexpr int logoSlices = 24;
        const float logoStep = 0.029f / logoSlices;
        for (int slash = 0; slash < 2; ++slash) {
            for (int i = 0; i < logoSlices; ++i) {
                const float slant = 0.0054f * (1.0f - (i + 0.5f) / logoSlices);
                rect(left + slash * 0.0081f + slant, headerMid - 0.0145f + i * logoStep,
                     0.0046f, logoStep, amber);
            }
        }
        text(menu_->Root().Title(), left + 0.026f, headerMid, style.titleScale, font::Bold, white);
        text("@vyksav", right, headerMid, 0.30f, font::Regular, muted, Align::Right);
        rect(left, headBottom, right - left, borderY, divider);

        const float subMid = (headBottom + listTop) * 0.5f;
        const auto [position, total] = menu_->Position();
        const std::string count = std::to_string(position) + " / " + std::to_string(total);
        const std::string caption = isRoot ? "M A I N   M E N U" : menu_->Breadcrumb();
        const float countWidth = TextWidth(count, style.subScale, font::Regular, style);
        text(FitText(caption, right - left - countWidth - 0.014f, style.subScale, font::Bold, style),
             left, subMid, style.subScale, font::Bold, muted);
        text(count, right, subMid, style.subScale, font::Regular, muted, Align::Right);

        const int cursor = menu_->Cursor();
        const Item* active = cursor >= 0 && cursor < static_cast<int>(items.size()) ? &items[cursor] : nullptr;
        const bool hasSelection = active && active->Selectable();
        for (int row = 0; row < shown; ++row) {
            const int index = top + row;
            const Item& item = items[static_cast<std::size_t>(index)];
            const bool selected = hasSelection && index == cursor;
            const float rowY = listTop + row * style.itemHeight;
            const float centerY = rowY + style.itemHeight * 0.5f;
            const float labelX = left + (isRoot ? 0.028f : 0.0f);
            if (selected) {
                const float x = left - 0.006f;
                const float y = rowY + 0.002f;
                const float w = right - x + 0.006f;
                const float h = style.itemHeight - 0.004f;
                constexpr Color base{34, 26, 20, 145};
                rounded(x - 0.0012f, y - 0.0015f, 0.0064f, h + 0.003f, 0.004f, {255, 139, 30, 42});
                rounded(x, y, 0.0036f, h, 0.0025f, amber);
                // Small color increments keep the warm fade smooth while staying translucent
                constexpr int bands = 64;
                constexpr float shadeStart = 0.0036f;
                const float shadeWidth = std::max(0.05f, w - shadeStart);
                const float step = shadeWidth / bands;
                for (int i = 0; i < bands; ++i) {
                    const float remaining = 1.0f - static_cast<float>(i) / (bands - 1);
                    const float weight = remaining * remaining;
                    const Color shade{static_cast<std::uint8_t>(base.r + 120 * weight),
                                      static_cast<std::uint8_t>(base.g + 58 * weight),
                                      static_cast<std::uint8_t>(base.b + 8 * weight),
                                      static_cast<std::uint8_t>(92 + 108 * weight)};
                    rect(x + shadeStart + i * step, y, step, h, shade);
                }
            } else if (row == 0 || !hasSelection || index - 1 != cursor) {
                rect(left, rowY, right - left, borderY, divider);
            }

            if (isRoot) {
                DrawRootIcon(draw, index, left + 0.005f, centerY, selected ? amberText : muted, style.aspect);
            }

            float labelRight = right;
            if (item.kind == Item::Submenu) {
                text(">", right, centerY, style.itemScale, font::Regular,
                     selected ? white : muted, Align::Right);
            }
            if (!item.tag.empty()) {
                const bool warm = item.tagColor == kTagActive || item.tagColor == kTagOn;
                const bool danger = item.tagColor == kTagDowned;
                const Color ink = warm ? amberText : danger ? Color{255, 154, 154, 255} : white;
                const std::string tag = FitText(item.tag, style.width * 0.37f, style.tagScale, font::Regular, style);
                const float tagWidth = std::max(0.030f, TextWidth(tag, style.tagScale, font::Regular, style) + 0.014f);
                constexpr float tagHeight = 0.026f;
                const float tagX = valueRight - tagWidth;
                rounded(tagX, centerY - tagHeight * 0.5f, tagWidth, tagHeight, tagHeight * 0.5f, item.tagColor);
                text(tag, tagX + tagWidth * 0.5f, centerY, style.tagScale, font::Regular, ink, Align::Center);
                labelRight = tagX - 0.010f;
            } else if (item.kind == Item::Submenu) {
                labelRight = valueRight;
            }

            const bool section = item.kind == Item::Section;
            const float scale = section ? style.subScale : style.itemScale;
            const int face = selected || section ? font::Bold : font::Regular;
            text(FitText(item.label, labelRight - labelX, scale, face, style), labelX, centerY,
                 scale, face, section || (item.dim && !selected) ? muted : white);
        }

        if (static_cast<int>(items.size()) > shown) {
            const float track = shown * style.itemHeight;
            const float thumb = track * shown / items.size();
            const float thumbY = listTop + track * top / items.size();
            rect(right + 0.007f, listTop, 0.0015f, track, divider);
            rect(right + 0.007f, thumbY, 0.0015f, thumb, amber);
        }

        rect(left, footerTop, right - left, borderY, divider);
        const float footerMid = footerTop + style.footerHeight * 0.5f;
        if (active && !active->hint.empty()) {
            text(FitText(active->hint, right - left, style.hintScale, font::Regular, style),
                 left, footerMid, style.hintScale, font::Regular, muted);
        } else {
            auto keycap = [&](const char* key, float x, float w, Color edge, Color ink) {
                constexpr float h = 0.028f;
                const float y = footerMid - h * 0.5f;
                rounded(x + borderX, y + borderY, w - 2.0f * borderX, h - 2.0f * borderY,
                        0.007f - borderY, {18, 20, 26, 150});
                roundedBorder(x, y, w, h, 0.007f, borderX, borderY, edge);
                text(key, x + w * 0.5f, footerMid, style.hintScale, font::Regular, ink, Align::Center);
            };
            float backX = left;
            if (hasSelection) {
                keycap("Enter", left, 0.033f, amber, amberText);
                text(active->kind == Item::Submenu ? "Open" : "Run", left + 0.040f, footerMid,
                     style.hintScale, font::Regular, muted);
                rect(left + 0.071f, footerMid - 0.009f, borderX, 0.018f, frame);
                backX += 0.082f;
            }
            keycap("Backspace", backX, 0.053f, frame, white);
            text("Back", backX + 0.061f, footerMid, style.hintScale, font::Regular, muted);
        }
        return draw;
    }

    static shvi::ui::DrawList AppearancePrompt(std::size_t slot, const std::string& instruction) {
        using Cmd = shvi::ui::DrawCmd;
        return {
            {Cmd::Rect, 0.032f, 0.055f, 0.41f, 0.112f, {13, 14, 18, 185}, {}},
            {Cmd::Text, 0.046f, 0.070f, 0, 0, {250, 248, 242, 255}, "Borrow appearance for Clone " + std::to_string(slot + 1)},
            {Cmd::Text, 0.046f, 0.100f, 0, 0, {218, 178, 96, 255}, instruction},
            {Cmd::Text, 0.046f, 0.130f, 0, 0, {158, 154, 144, 255}, "Left/Right or LB/RB: switch NPC | Enter/A: confirm | Backspace/B: cancel"},
            {Cmd::Rect, 0.032f, 0.055f, 0.41f, 0.0024f, {218, 178, 96, 255}, {}}
        };
    }

    static void AppendReticle(shvi::ui::DrawList& out, float sx, float sy, shvi::ui::Color color, const char* label) {
        using Cmd = shvi::ui::DrawCmd;
        constexpr float kArm = 0.0085f;
        constexpr float kThickX = 0.0018f;
        constexpr float kThickY = 0.0032f;
        constexpr float kGap = 0.0040f;
        out.push_back({Cmd::Rect, sx - kGap - kArm, sy - kThickY * 0.5f, kArm, kThickY, color, {}});
        out.push_back({Cmd::Rect, sx + kGap, sy - kThickY * 0.5f, kArm, kThickY, color, {}});
        out.push_back({Cmd::Rect, sx - kThickX * 0.5f, sy - kGap - kArm * 1.6f, kThickX, kArm * 1.6f, color, {}});
        out.push_back({Cmd::Rect, sx - kThickX * 0.5f, sy + kGap, kThickX, kArm * 1.6f, color, {}});
        if (label && *label) {
            out.push_back({Cmd::Text, sx + kGap + kArm + 0.003f, sy - 0.011f, 0, 0, color, label});
        }
    }

private:
    static void DrawRootIcon(shvi::ui::DrawList& draw, int index, float x, float centerY,
                             shvi::ui::Color color, float aspect) {
        // Monochrome icons, drawn as horizontal runs to use the existing backend.
        static constexpr const char* icons[][10] = {
            { "..........", "..######..", ".#......#.", ".#.#..#.#.", "#.###....#", "#..#...#.#", "#........#", "##.####.##", ".##....##.", ".........." }, // Controller
            { "..##..##..", ".#..##..#.", ".#..##..#.", "..##..##..", "..........", ".####.###.", "#....#...#", "#....#...#", "#....#...#", ".........." }, // Clones
            { ".......##.", "......#..#", ".....#...#", "....#...#.", "...#.#.#..", "..#.#.#...", ".#...#....", "#...#.....", "#..#......", ".##......." }, // Link
            { "....##....", "..##..##..", "##......##", "#.##..##.#", "#...##...#", "#...##...#", "#...##...#", ".##.##.##.", "...####...", ".........." }, // Pickups
            { "..##..##..", ".#..##..#.", "#........#", "#.#....#.#", ".##....##.", "..#....#..", "..#....#..", "..#....#..", "..######..", ".........." }, // Shirt
            { "..........", "...####...", "###....###", "#........#", "#...##...#", "#..#..#..#", "#..#..#..#", "#...##...#", "##########", ".........." }, // Camera
            { "...####...", "....##....", "....##....", "....##....", "...#..#...", "..#....#..", ".#......#.", "#..####..#", "#........#", ".########." }, // Testing
        };
        constexpr std::array iconForRow{0, 1, 1, 1, 2, 3, 4, 5, 6};
        if (static_cast<std::size_t>(index) >= iconForRow.size()) return;
        constexpr float pixelY = 0.0022f;
        const float pixelX = pixelY / aspect;
        const auto& icon = icons[iconForRow[index]];
        for (int row = 0; row < 10; ++row) {
            int column = 0;
            while (column < 10) {
                if (icon[row][column] != '#') {
                    ++column;
                    continue;
                }
                const int start = column;
                while (column < 10 && icon[row][column] == '#') ++column;
                draw.push_back({shvi::ui::DrawCmd::Rect, x + start * pixelX,
                                centerY + (row - 5) * pixelY, (column - start) * pixelX, pixelY, color, {}});
            }
        }
    }

    shvi::ui::Page& Button(shvi::ui::Page& page, const std::string& name, Command command) {
        return page.Button(name, [this, command] { command_ = command; });
    }

    static constexpr shvi::ui::Color kStatus{38, 40, 48, 240};
    static constexpr shvi::ui::Color kTagActive{84, 54, 18, 242};
    static constexpr shvi::ui::Color kTagDowned{84, 26, 30, 242};
    static constexpr shvi::ui::Color kTagCreating{84, 54, 18, 242};
    static constexpr shvi::ui::Color kTagFailed{84, 26, 30, 242};
    static constexpr shvi::ui::Color kTagOn{58, 40, 16, 240};
    static constexpr shvi::ui::Color kTagMuted{36, 38, 46, 238};
    int testingRootIndex_ = -1;
    std::optional<View> view_;
    std::unique_ptr<shvi::ui::Menu> menu_;
    std::optional<Command> command_;
};

} // namespace coop_menu
