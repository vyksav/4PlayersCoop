#include "coop_input_bridge.h"

#include <windows.h>
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <fstream>

namespace coop_input {
namespace {

struct Page {
    std::atomic<std::uint32_t> magic, version, route, sequence, connected;
    struct Pad {
        std::atomic<std::uint64_t> buttonsAndSticks;
        std::atomic<std::uint32_t> look;
    } pads[4];
};

static_assert(sizeof(Page) == 88 && offsetof(Page, pads) == 24);
static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

Page* FindPage() {
    constexpr std::uintptr_t address = 0x5A52434F0000ull;
    auto* page = reinterpret_cast<Page*>(address);
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(page, &info, sizeof(info)) || info.BaseAddress != page ||
        info.State != MEM_COMMIT || info.Protect != PAGE_READWRITE || info.RegionSize < sizeof(Page)) {
        return nullptr;
    }
    return page->magic.load(std::memory_order_acquire) == 0x504F4F43 &&
        page->version.load(std::memory_order_relaxed) == 1 ? page : nullptr;
}

} // namespace

bool Bridge::Read(Snapshot& snapshot) {
    if (!page_) page_ = FindPage();
    const auto* page = static_cast<const Page*>(page_);
    if (!page) return false;
    for (int attempt = 0; attempt < 3; ++attempt) {
        const auto seq = page->sequence.load();
        if (seq & 1) continue;
        Snapshot next;
        next.connected = page->connected.load();
        for (int slot = 0; slot < 4; ++slot) {
            next.pads[slot] = {page->pads[slot].buttonsAndSticks.load(), page->pads[slot].look.load()};
        }
        if (page->sequence.load() == seq) {
            snapshot = next;
            break;
        }
    }
    return true;
}

void Bridge::SetRoute(Route route) const {
    if (page_) static_cast<Page*>(page_)->route.store(static_cast<std::uint32_t>(route), std::memory_order_release);
}

std::filesystem::path PreferencesPath() {
    if (const auto* data = _wgetenv(L"LARP_DATA_DIR"); data && *data) {
        return std::filesystem::path(data) / "coop-input.cfg";
    }
    if (const auto* appData = _wgetenv(L"LOCALAPPDATA"); appData && *appData) {
        return std::filesystem::path(appData) / "larp" / "data" / "coop-input.cfg";
    }
    return {};
}

bool SavePreferences(const std::filesystem::path& path, const std::string& contents) {
    if (path.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return false;
    auto temporary = path;
    temporary += "." + std::to_string(GetCurrentProcessId()) + ".tmp";
    std::ofstream file(temporary, std::ios::trunc);
    file << contents;
    file.close();
    const bool saved = file &&
        MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!saved) std::filesystem::remove(temporary, error);
    return saved;
}

bool GameHasFocus() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

} // namespace coop_input
