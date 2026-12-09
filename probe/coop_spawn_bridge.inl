// This profile is bound only for build 1794606036, where the ped wrapper
// uses this same ownership check. Let the game choose the eligible owner.
std::atomic<std::uint64_t> g_coopSpawnUntilUs{0};

bool CoopHasPedOwner() {
    if (!t_tickThread || !g_heaps.imageBase) return false;
    __try {
        std::uint32_t owner = 0;
        reinterpret_cast<char (*)(std::uint32_t*)>(g_heaps.imageBase + 0x4F61E80)(&owner);
        return owner != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::int32_t CoopRequestPedOwner() {
    if (CoopHasPedOwner()) {
        g_coopSpawnUntilUs.store(0, std::memory_order_relaxed);
        return 1;
    }
    g_coopSpawnUntilUs.store(NowUs() + 500000, std::memory_order_relaxed);
    return 0;
}

bool CoopSpawnTick(std::uint64_t nowUs) {
    // The core's tick lock serializes this function. Limit extra ticks to the
    // same minimum interval as regular plugin ticks.
    static std::uint64_t nextTickUs = 0;
    if (nowUs >= g_coopSpawnUntilUs.load(std::memory_order_relaxed) ||
        nowUs < nextTickUs || !CoopHasPedOwner()) return false;
    nextTickUs = nowUs + 15000;
    return true;
}
