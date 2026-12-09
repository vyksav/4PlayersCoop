#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace coop_input {

enum class Route : std::uint32_t { Legacy, Keyboard, Muted, Controller1 };

struct Snapshot {
    std::uint32_t connected = 0;
    struct Pad {
        std::uint64_t buttonsAndSticks = 0;
        std::uint32_t look = 0;
    } pads[4];
};

class Bridge {
public:
    bool Read(Snapshot& snapshot);
    void SetRoute(Route route) const;

private:
    void* page_ = nullptr;
};

std::filesystem::path PreferencesPath();
bool SavePreferences(const std::filesystem::path& path, const std::string& contents);
bool GameHasFocus();

} // namespace coop_input
