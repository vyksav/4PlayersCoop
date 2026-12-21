#include "../story_probe.cpp"

extern "C" __declspec(dllimport) int __stdcall VirtualProtect(void*, std::size_t, unsigned long, unsigned long*);
bool test_input_page();

namespace {
std::uint64_t hash;
std::vector<std::uint64_t> args;
std::uint64_t result[2];
std::uint64_t occupants[4];
int cameraReleases = 0;
bool overlayDrawing = false;
std::vector<bool> aimTransitions;
bool freeAimConfirmed = false;
Ref animal{};
std::vector<Ref> shotOwners;
Vec3 shotStart{}, shotEnd{};
Ref bulletIgnored{};
int muzzleIndex = 4;
int spineIndex = 6, headIndex = 8, poseReads = 0, indexReads = 0;
Vec3 headPosition{};
Vec3 spinePosition{};
int passengers = 3;
int unavailableSeat = -2;
Ref deadPed{};
int ammoReads = 0, ammoWrites = 0, stock = 0, reloadCalls = 0;
int triggerCalls = 0;
bool targetHit = false;
int targetHealth = 100;
bool debitTrigger = false, failTrigger = false;
bool debitRay = false, reloading = false, failAmmoRead = false;
std::uint32_t equipped = 0, vehicleWeapon = 0, bestWeapon = 0, activeMockCollection = 0;
std::vector<std::pair<Ref, Ref>> pedVehicles;
Ref ammoOwner{};
int healthReads = 0, maxReads = 0;
struct TaskCall {
    std::uint64_t native;
    Ref actor;
};
std::vector<TaskCall> taskCalls;
bool captureTasks = false;
std::uint64_t rejectedTask = 0;

struct DamageCall {
    Ref actor;
    bool allowed;
    std::uint32_t group;
};
std::vector<DamageCall> damageCalls;

struct ExclusiveDriverCall {
    Ref vehicle;
    Ref driver;
    int index;
};
std::vector<ExclusiveDriverCall> exclusiveDriverCalls;
Ref missingEntity{};
bool failExclusiveDriver = false;

struct RemovalMock {
    Ref actor{31, 41};
    Ref protagonist{31, 99};
    Ref persistent{61, 71};
    Ref persistentActor{};
    bool exists = true;
    bool hasContextNative = true;
    bool validContext = true;
    bool alreadyOwned = false;
    bool claimed = false;
    bool refusesRemoval = false;
    bool mission = false, failExistence = false;
    int claims = 0, returns = 0, clearTasks = 0, keepOff = 0;
    int group = -1, defaultGroup = -1, blocked = -1, ambient = -1;
    int deleteCalls = 0;
    int despawnCalls = 0;
};
RemovalMock* removalMock = nullptr;

int native_exists(std::uint64_t name) {
    return removalMock && removalMock->hasContextNative &&
        name == shvi_engine_hash("VI_COOP_REQUEST_PED_REMOVAL_CONTEXT");
}

std::vector<Ref> skinCandidates;

int list_mock_peds(std::uint32_t kind, Ref* out, int max) {
    if (kind != SHVI_ENTITY_PED) std::abort();
    if (!out) return static_cast<int>(skinCandidates.size());
    const int count = std::min(max, static_cast<int>(skinCandidates.size()));
    std::copy_n(skinCandidates.begin(), count, out);
    return count;
}

void native_init(std::uint64_t next) {
    hash = next;
    args.clear();
}
void native_push(std::uint64_t argument) {
    args.push_back(argument);
}
std::uint64_t* native_call() {
    result[0] = result[1] = 0;
    if (captureTasks && (hash == shvi_engine_hash("TASK_GO_TO_COORD_WHILE_AIMING_AT_COORD") ||
        hash == shvi_engine_hash("TASK_VEHICLE_AIM_AT_PED") || hash == shvi_engine_hash("TASK_VEHICLE_AIM_AT_COORD") ||
        hash == shvi_engine_hash("CLEAR_PED_TASKS") || hash == shvi_engine_hash("SET_PED_INTO_VEHICLE"))) {
        taskCalls.push_back({hash, {args.at(0), args.at(1)}});
        return result;
    }
    if (hash == shvi_engine_hash("GET_CURRENT_PED_WEAPON")) {
        *reinterpret_cast<std::uint32_t*>(args.at(2)) = equipped;
        result[0] = equipped != 0;
    } else if (hash == shvi_engine_hash("GET_CURRENT_PED_VEHICLE_WEAPON")) {
        *reinterpret_cast<std::uint32_t*>(args.at(2)) = vehicleWeapon;
        result[0] = vehicleWeapon != 0;
    } else if (hash == shvi_engine_hash("GET_BEST_PED_WEAPON")) {
        result[0] = bestWeapon;
    } else if (hash == shvi_engine_hash("_GIVE_WEAPON_COLLECTION_TO_PED")) {
        activeMockCollection = static_cast<std::uint32_t>(args.at(2));
        equipped = 0;
    } else if (hash == shvi_engine_hash("SET_CURRENT_PED_WEAPON")) {
        equipped = static_cast<std::uint32_t>(args.at(2));
    } else if (hash == shvi_engine_hash("_GET_CURRENT_PED_WEAPON_AMMO_TYPE")) {
        result[0] = 42;
    } else if (hash == shvi_engine_hash("GET_PED_AMMO_TYPE_FROM_WEAPON")) {
        result[0] = args.at(2) == 51 ? 42 : 0;
    } else if (hash == shvi_engine_hash("GET_PED_AMMO_BY_TYPE")) {
        ++ammoReads;
        result[0] = stock;
    } else if (hash == shvi_engine_hash("SET_PED_AMMO_BY_TYPE")) {
        ++ammoWrites;
        ammoOwner = {args.at(0), args.at(1)};
        stock = std::max(stock, static_cast<int>(args.at(3)));
    } else if (hash == shvi_engine_hash("IS_PED_RELOADING")) {
        result[0] = reloading;
    } else if (hash == shvi_engine_hash("MAKE_PED_RELOAD")) {
        ++reloadCalls;
        result[0] = 1;
    } else if (hash == shvi_engine_hash("GET_MAX_AMMO_IN_CLIP")) {
        result[0] = 2;
    } else if (hash == shvi_engine_hash("GET_ENTITY_HEALTH")) {
        ++healthReads;
        result[0] = targetHealth;
    } else if (hash == shvi_engine_hash("HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY")) {
        result[0] = targetHit;
    } else if (hash == shvi_engine_hash("GET_ENTITY_MAX_HEALTH")) {
        ++maxReads;
        result[0] = args.at(0) == 4 ? 400 : 200;
    } else if (hash == shvi_engine_hash("IS_PED_HUMAN")) {
        result[0] = !same({args.at(0), args.at(1)}, animal);
    } else if (hash == shvi_engine_hash("IS_PLAYER_FREE_AIMING")) {
        result[0] = freeAimConfirmed;
    } else if (hash == shvi_engine_hash("_IS_WEAPON_BINOCULARS")) {
        result[0] = args.at(0) == 50;
    } else if (hash == shvi_engine_hash("IS_WEAPON_A_GUN")) {
        result[0] = args.at(0) == 51;
    } else if (hash == shvi_engine_hash("GET_PLAYER_INDEX")) {
        result[0] = 3;
    } else if (hash == shvi_engine_hash("SET_PLAYER_SIMULATE_AIMING")) {
        if (args.at(0) != 3) std::abort();
        aimTransitions.push_back(args.at(1) != 0);
    } else if (hash == shvi_engine_hash("_SHOOT_TRIGGER_AT_COORDS")) {
        ++triggerCalls;
        if (debitTrigger && !failTrigger && stock) --stock;
        // A trigger request is not an assisted projectile.
    } else if (hash == shvi_engine_hash("IS_PED_SHOOTING")) {
        result[0] = debitTrigger;
    } else if (hash == shvi_engine_hash("SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY")) {
        if (args.at(4) != 35) std::abort();
        shotOwners.push_back({args.at(7), args.at(8)});
        bulletIgnored = {args.at(12), args.at(13)};
        std::memcpy(&shotStart, args.data(), sizeof(shotStart));
        std::memcpy(&shotEnd, args.data() + 2, sizeof(shotEnd));
    } else if (hash == shvi_engine_hash("SHOOT_SINGLE_BULLET_BETWEEN_COORDS")) {
        if (debitRay && stock) --stock;
        shotOwners.push_back({args.at(7), args.at(8)});
        std::memcpy(&shotStart.x, &args.at(0), 8);
        std::memcpy(&shotStart.z, &args.at(1), 4);
    } else if (hash == shvi_engine_hash("GET_CURRENT_PED_WEAPON_ENTITY_INDEX")) {
        result[0] = 700;
        result[1] = 4;
    } else if (hash == shvi_engine_hash("GET_ENTITY_BONE_INDEX_BY_NAME")) {
        ++indexReads;
        if (static_cast<std::uint32_t>(args.at(2)) == joaat("skel_spine2")) {
            result[0] = spineIndex;
            return result;
        }
        if (static_cast<std::uint32_t>(args.at(2)) == joaat("skel_head")) {
            result[0] = headIndex;
            return result;
        }
        result[0] = args.at(0) == 700 ? muzzleIndex : 5;
    } else if (hash == shvi_engine_hash("GET_WORLD_POSITION_OF_ENTITY_BONE")) {
        ++poseReads;
        Vec3 point{3.5f, 0.1f, args.at(2) == 4 ? 0.75f : 0.5f};
        if (args.at(2) == spineIndex) point = spinePosition;
        if (args.at(2) == headIndex) point = headPosition;
        std::memcpy(result, &point, sizeof(point));
    } else if (hash == shvi_engine_hash("VI_COOP_OVERLAY_READY")) {
        result[0] = overlayDrawing;
    } else if (hash == kPublishCoopView && args.size() == 2 && args[0] == 0 && args[1] == 0) {
        ++cameraReleases;
    } else if (hash == shvi_engine_hash("DOES_ENTITY_EXIST")) {
        const Ref ref{args.at(0), args.at(1)};
        result[0] = valid(ref) && !same(ref, missingEntity) &&
            (!removalMock || !same(ref, removalMock->actor) || removalMock->exists);
    } else if (removalMock && hash == shvi_engine_hash("PLAYER_PED_ID")) {
        result[0] = removalMock->protagonist.lo;
        result[1] = removalMock->protagonist.hi;
    } else if (removalMock && hash == shvi_engine_hash("VI_COOP_REQUEST_PED_REMOVAL_CONTEXT")) {
        result[0] = removalMock->validContext;
    } else if (removalMock && hash == shvi_engine_hash("IS_ENTITY_A_MISSION_ENTITY")) {
        result[0] = removalMock->mission;
    } else if (removalMock && hash == shvi_engine_hash("DOES_ENTITY_BELONG_TO_THIS_SCRIPT")) {
        result[0] = removalMock->alreadyOwned || removalMock->claimed;
    } else if (removalMock && hash == shvi_engine_hash("_IS_PERSISTENT_CHARACTER_VALID")) {
        result[0] = same({args.at(0), args.at(1)}, removalMock->persistent);
    } else if (removalMock && hash == shvi_engine_hash("SET_ENTITY_AS_NO_LONGER_NEEDED")) {
        auto* ref = reinterpret_cast<Ref*>(args.at(0));
        if (!same(*ref, removalMock->actor)) std::abort();
        ++removalMock->returns;
        if (!removalMock->refusesRemoval) removalMock->mission = false;
        *ref = {};
    } else if (removalMock && hash == shvi_engine_hash("SET_PED_KEEP_TASK")) {
        if (!args.at(2)) ++removalMock->keepOff;
    } else if (removalMock && hash == shvi_engine_hash("CLEAR_PED_TASKS")) {
        ++removalMock->clearTasks;
    } else if (removalMock && hash == shvi_engine_hash("SET_PED_RELATIONSHIP_GROUP_HASH")) {
        removalMock->group = int(args.at(2));
    } else if (removalMock && hash == shvi_engine_hash("SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH")) {
        removalMock->defaultGroup = int(args.at(2));
    } else if (removalMock && hash == shvi_engine_hash("SET_BLOCKING_OF_NON_TEMPORARY_EVENTS")) {
        removalMock->blocked = int(args.at(2));
    } else if (removalMock && hash == shvi_engine_hash("SET_PED_CAN_PLAY_AMBIENT_ANIMS")) {
        removalMock->ambient = int(args.at(2));
    } else if (removalMock && hash == shvi_engine_hash("SET_ENTITY_AS_MISSION_ENTITY")) {
        if (!removalMock->validContext || !same({args.at(0), args.at(1)}, removalMock->actor) ||
            !args.at(2) || args.at(3)) std::abort();
        ++removalMock->claims;
        removalMock->claimed = true;
    } else if (removalMock && hash == shvi_engine_hash("DELETE_PED")) {
        auto* ref = reinterpret_cast<Ref*>(args.at(0));
        if (!same(*ref, removalMock->actor)) std::abort();
        ++removalMock->deleteCalls;
        if ((removalMock->alreadyOwned || removalMock->claimed) && !removalMock->refusesRemoval) {
            removalMock->exists = false;
        }
        *ref = {};
    } else if (removalMock && hash == shvi_engine_hash("_GET_PERSCHAR_PED_INDEX")) {
        if (!same({args.at(0), args.at(1)}, removalMock->persistent)) std::abort();
        result[0] = removalMock->persistentActor.lo;
        result[1] = removalMock->persistentActor.hi;
    } else if (removalMock && hash == shvi_engine_hash("_FORCE_DESPAWN_PERSCHAR")) {
        if (!same({args.at(0), args.at(1)}, removalMock->persistent)) std::abort();
        ++removalMock->despawnCalls;
        if (!removalMock->refusesRemoval) removalMock->exists = false;
    } else if (hash == shvi_engine_hash("GET_ENTITY_COORDS")) {
        const Vec3 position{static_cast<float>(args.at(1)), 0, 0};
        std::memcpy(result, &position, sizeof(position));
    } else if (hash == shvi_engine_hash("GET_SCREEN_COORD_FROM_WORLD_COORD")) {
        float x = 0.0f;
        std::memcpy(&x, args.data(), sizeof(x));
        *reinterpret_cast<float*>(args.at(2)) = x < 10.0f ? 0.85f - x / 10.0f : 1.1f;
        *reinterpret_cast<float*>(args.at(3)) = 0.5f;
        result[0] = 1;
    } else if (hash == shvi_engine_hash("GET_ENTITY_FORWARD_VECTOR")) {
        const Vec3 forward{1, 0, 0};
        std::memcpy(result, &forward, sizeof(forward));
    } else if (hash == shvi_engine_hash("GET_ENTITY_HEADING")) {
        return result;
    } else if (hash == shvi_engine_hash("IS_PED_IN_ANY_VEHICLE")) {
        const Ref ped{args.at(0), args.at(1)};
        result[0] = std::any_of(pedVehicles.begin(), pedVehicles.end(), [&](const auto& entry) {
            return same(entry.first, ped) && valid(entry.second);
        });
    } else if (hash == shvi_engine_hash("GET_VEHICLE_PED_IS_USING")) {
        const Ref ped{args.at(0), args.at(1)};
        for (const auto& [actor, vehicle] : pedVehicles) {
            if (same(actor, ped)) {
                result[0] = vehicle.lo;
                result[1] = vehicle.hi;
                break;
            }
        }
    } else if (hash == shvi_engine_hash("GET_MODEL_DIMENSIONS")) {
        *reinterpret_cast<Vec3*>(args.at(1)) = {-2.0f, -1.0f, -0.5f};
        *reinterpret_cast<Vec3*>(args.at(2)) = {2.0f, 1.0f, 1.0f};
    } else if (hash == shvi_engine_hash("GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS")) {
        result[0] = args.at(2);
        result[1] = args.at(3);
    } else if (hash == shvi_engine_hash("GET_ENTITY_MODEL")) {
        result[0] = 42;
    } else if (hash == shvi_engine_hash("IS_ENTITY_DEAD")) {
        result[0] = same({args.at(0), args.at(1)}, deadPed);
    } else if (hash == shvi_engine_hash("SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP")) {
        damageCalls.push_back({{args.at(0), args.at(1)}, args.at(2) != 0, static_cast<std::uint32_t>(args.at(3))});
    } else if (hash == shvi_engine_hash("SET_VEHICLE_EXCLUSIVE_DRIVER")) {
        exclusiveDriverCalls.push_back({{args.at(0), args.at(1)}, {args.at(2), args.at(3)}, static_cast<int>(args.at(4))});
    } else if (hash == shvi_engine_hash("SET_ENTITY_COORDS") ||
               hash == shvi_engine_hash("SET_ENTITY_COORDS_NO_OFFSET")) {
        // Captured in `hash` and `args` for teleport_ped_safe(_exact) regression checks.
    }
    else if (hash == shvi_engine_hash("GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS")) result[0] = passengers;
    else if (hash == shvi_engine_hash("GET_PED_IN_VEHICLE_SEAT")) {
        result[0] = occupants[static_cast<int>(args.at(2)) + 1];
    } else if (hash == shvi_engine_hash("IS_VEHICLE_SEAT_FREE")) {
        const int seat = static_cast<int>(args.at(2));
        result[0] = !occupants[seat + 1] && seat != unavailableSeat;
    } else {
        std::abort();
    }
    return result;
}

void expect(bool condition, const char* failure) {
    if (condition) return;
    std::fprintf(stderr, "%s\n", failure);
    std::exit(1);
}

void test_respawn_recovery() {
    RespawnRecovery r;
    using Step = RespawnRecovery::Step;
    const Vec3 spawn{500, 25, 0};
    expect(r.update(true, {}, true, 0) == Step::Normal, "Starting a session must not move the team.");
    expect(r.update(false, {}, false, 100) == Step::Waiting &&
           r.update(true, spawn, false, 9000) == Step::Waiting &&
           r.update(true, spawn, true, 9500) == Step::Waiting,
           "Death and loading time must not count as stable gameplay.");
    expect(r.update(true, spawn, false, 10000) == Step::Waiting &&
           r.update(true, spawn, true, 11000) == Step::Waiting &&
           r.update(true, spawn, true, 12499) == Step::Waiting &&
           r.update(true, spawn, true, 12500) == Step::Reunite,
           "A second fade must restart the recovery interval.");
    expect(r.reviveAt > 12500 && r.cameraAt > r.reviveAt &&
           r.update(true, spawn, true, 12550) == Step::Normal,
           "Reunion must happen once, before revive and camera restoration.");
    expect(r.update(true, {}, true, 17000) == Step::Waiting &&
           r.update(true, spawn, true, 18300) == Step::Waiting &&
           r.update(true, spawn, true, 18600) == Step::Waiting &&
           r.update(true, spawn, true, 19800) == Step::Reunite,
           "A second teleport must invalidate the previous destination.");
}

void test_overlay_input() {
    using shvi::ui::Action;
    coop_menu::Menu menu;
    menu.Update({});
    expect(menu_can_draw(menu, false), "A legacy core must still support the menu.");
    expect(!menu_can_draw(menu, true), "An unattached overlay must not open a hidden menu.");
    overlayDrawing = true;
    expect(menu_can_draw(menu, true), "The menu must work after the first rendered frame.");
    menu.Handle(Action::Open);
    g_menuOpen.store(menu.IsOpen());
    on_key(shvi::ui::vk::Return, 1, nullptr);
    expect(g_menuOpen.load(), "The visible menu should accept keyboard input.");
    overlayDrawing = false;
    expect(!menu_can_draw(menu, true) && !menu.IsOpen() && !g_menuOpen.load() &&
           g_menuInput.Pop() == Action::None, "Overlay failure must release gameplay controls and discard input.");
    on_key(shvi::ui::vk::Return, 0, nullptr);
}

void test_friendly_fire_preferences() {
    const auto dir = std::filesystem::current_path() / ("coop-regression-" + std::to_string(now_ms()));
    expect(std::filesystem::create_directory(dir), "The regression test must have an isolated preferences directory.");
    const auto path = dir / "coop.ini";
    const auto friendly_fire_on = [&] { return coop_setting_is(path, "friendly_fire", "on"); };
    const auto auto_revive_on = [&] { return coop_setting_is(path, "clone_revive", "auto"); };
    expect(!friendly_fire_on() && !auto_revive_on(), "A missing coop.ini must default to OFF and Manual.");
    const std::string legacy = "# Co-op settings\nclones = 3\ncustom = keep\n";
    std::ofstream(path) << legacy;
    expect(!friendly_fire_on() && !auto_revive_on(), "Older config files must default to OFF and Manual.");
    expect(save_coop_setting(path, "friendly_fire", "on") && friendly_fire_on(), "Friendly Fire ON must round-trip.");
    {
        std::ifstream saved(path);
        const std::string contents((std::istreambuf_iterator<char>(saved)), {});
        expect(contents == legacy + "friendly_fire = on\n", "Saving must retain legacy settings and comments.");
    }
    std::ofstream(path) << legacy << "friendly_fire = on # keep this comment\n";
    expect(save_coop_setting(path, "friendly_fire", "off") && !friendly_fire_on(), "Friendly Fire OFF must round-trip.");
    {
        std::ifstream saved(path);
        const std::string contents((std::istreambuf_iterator<char>(saved)), {});
        expect(contents == legacy + "friendly_fire = off # keep this comment\n",
               "Toggling must update the existing assignment and keep its inline comment.");
    }
    expect(save_coop_setting(path, "clone_revive", "auto") && auto_revive_on() &&
           coop_setting_is(path, "friendly_fire", "off"),
           "Auto revive must round-trip without changing the saved Friendly Fire setting.");
    expect(save_coop_setting(path, "clone_revive", "manual") && !auto_revive_on(), "Manual revive must round-trip.");
    std::ofstream(path) << "friendly_fire = invalid\n";
    expect(!friendly_fire_on(), "An invalid Friendly Fire value must default to OFF.");
    std::filesystem::remove(path);
    std::filesystem::remove(dir);
}

void test_clone_creation_recovery() {
    using coop_menu::SlotState;
    RemovalMock engine;
    removalMock = &engine;
    engine.protagonist = {11, 1};
    engine.actor = {12, 9};
    engine.exists = false;
    const Ref created{12, 7};
    // Keep status readable while denying access to the result on the next page.
    constexpr std::size_t pageSize = 4096; // Windows x64
    constexpr unsigned long noAccess = 0x01, readWrite = 0x04;
    alignas(pageSize) static unsigned char pages[2 * pageSize]{};
    auto* resultPage = pages + pageSize;
    auto* words = reinterpret_cast<std::uint64_t*>(resultPage - 0x28);
    auto setTask = [&](int status, Ref actor) {
        words[2] = std::uint64_t(status) << 16;
        words[5] = actor.lo;
        words[6] = actor.hi;
    };
    auto task = reinterpret_cast<std::uint64_t>(words);
    std::uint32_t clock = 1000;
    int calls = 0, pins = 0, releases = 0, pinStatus = SHVI_OK, callStatus = SHVI_OK;
    std::uint64_t pinId = 1;
    std::vector<PendingSpawn> queue(2);
    auto& first = queue.front();
    queue.back().slotId = 1;
    auto start = [&] {
        first.sample = std::make_unique<trainer::Trainer>();
        auto& t = *first.sample;
        t.settings.showStatus = false;
        t.settings.requireSpawnTaskResult = true;
        t.SetClock([&] { return clock; });
        t.SetExists([](const char*) { return true; });
        t.SetScriptCall([] { return true; }, [&](std::uint32_t, std::uint32_t, const std::uint64_t*,
                                                 std::uint32_t, std::uint64_t* out, std::uint32_t) {
            ++calls;
            *out = task;
            return callStatus;
        });
        t.SetPin([&](std::uint64_t object, std::uint64_t* out) {
            expect(object == task, "Pin only the task returned by this request.");
            ++pins;
            *out = pinId;
            return pinStatus;
        }, [&](std::uint64_t id) {
            expect(id == 1, "Release only successfully acquired pins.");
            ++releases;
            return SHVI_OK;
        });
        t.Refresh();
        t.Tick();
        expect(t.Activate(*t.Find("spawn.clone")), "Start clone creation.");
    };
    auto tick = [&] { clock += 1100; first.sample->Tick(); };

    setTask(3, {});
    start();
    expect(next_spawn(queue) == queue.end(), "Serialize ordinary creation requests.");
    setTask(5, created);
    tick();
    expect(same(first.sample->ConfirmedSpawn(), created) && !first.queueRetry() && releases == 1,
           "Normal creation must consume its own result once.");

    setTask(3, {});
    start();
    setTask(5, engine.actor);
    engine.failExistence = true;
    tick();
    expect(first.state() == SlotState::Waiting && !first.queueRetry() && releases == 1 &&
           next_spawn(queue) == queue.begin() + 1, "Failed dispatch must keep the pin and allow another slot.");
    engine.failExistence = false;
    tick();
    expect(first.endedWithoutActor() && releases == 2 && !valid(first.sample->ConfirmedSpawn()),
           "A terminal reference to a nonexistent actor must permit recovery.");
    expect(first.queueRetry() && first.retriesLeft == 2, "Recover the slot using one retry.");
    expect(next_spawn(queue) == queue.begin(), "The failed slot must be eligible for retry.");
    setTask(3, {});
    start();
    setTask(5, created);
    unsigned long old = 0;
    expect(VirtualProtect(resultPage, pageSize, noAccess, &old) != 0, "Hide task result.");
    tick();
    clock += 120000;
    tick();
    expect(first.state() == SlotState::Waiting && !first.queueRetry() && next_spawn(queue) == queue.begin() + 1 &&
           releases == 2 && calls == 3, "Lost observation cannot prove failure or block another slot.");
    expect(VirtualProtect(resultPage, pageSize, readWrite, &old) != 0, "Restore task result.");
    tick();
    tick();
    expect(same(first.sample->ConfirmedSpawn(), created) && releases == 3 && calls == 3 && !first.queueRetry(),
           "A late result on retry must be adopted exactly once without a duplicate.");

    for (int failure : {SHVI_E_NOT_READY, SHVI_OK}) {
        pinStatus = failure;
        pinId = failure == SHVI_OK ? 0 : 99;
        setTask(3, {});
        start();
        const int before = calls;
        setTask(5, created);
        clock += 120000;
        tick();
        first.sample->Activate(*first.sample->Find("spawn.clone"));
        expect(first.state() == SlotState::Untracked && !first.queueRetry() && !first.sample->SpawnPending() &&
               next_spawn(queue) == queue.begin() + 1 && !valid(first.sample->ConfirmedSpawn()) &&
               calls == before && releases == 3, "Failed or zero pin must never permit a second request or stale adoption.");
    }
    task = 0;
    start();
    expect(first.state() == SlotState::Untracked && pins == 5 && !first.queueRetry(),
           "A successful call without a task cannot establish failure.");
    callStatus = SHVI_E_NOT_READY;
    start();
    expect(first.sample->SpawnPending() && !first.queueRetry(), "Retry a pre-dispatch refusal.");
    callStatus = pinStatus = SHVI_OK;
    pinId = 1;
    task = reinterpret_cast<std::uint64_t>(words);
    setTask(3, {});
    tick();
    setTask(5, created);
    tick();
    expect(same(first.sample->ConfirmedSpawn(), created) && calls == 8 && releases == 4,
           "A refused request can recover on a later tick.");
    setTask(5, {});
    start();
    expect(first.sample->SpawnPending() && releases == 5, "Release a refused task before its fast retry.");
    setTask(3, {});
    clock += 101;
    first.sample->Tick();
    setTask(5, created);
    tick();
    expect(calls == 10 && releases == 6 && same(first.sample->ConfirmedSpawn(), created),
           "Immediate terminal refusal must preserve the bounded fast retry.");
    removalMock = nullptr;
}

void test_slow_clone_creation(std::size_t slot, float expectedY) {
    RemovalMock engine;
    removalMock = &engine;
    engine.protagonist = {11, 1};
    const Ref bystander{12, 6}, created{12, 7};
    // Model the runtime's pinned task, with the result at +0x28 and state at +0x10.
    std::array<std::uint64_t, 12> words{};
    words[6] = std::uint64_t{3} << 16;
    const auto task = reinterpret_cast<std::uint64_t>(words.data() + 4);
    std::uint32_t clock = 1000;
    int requests = 0, pins = 0, unpins = 0;
    trainer::Trainer sample;
    sample.settings.showStatus = false;
    sample.settings.requireSpawnTaskResult = true;
    sample.SetClock([&] { return clock; });
    sample.SetExists([](const char*) { return true; });
    sample.SetScriptCall([] { return true; }, clone_creation(slot,
        [&](std::uint32_t, std::uint32_t, const std::uint64_t* args,
            std::uint32_t count, std::uint64_t* result, std::uint32_t) {
            expect(count == 13 && args[0] == 42 && args[6] == 1 && args[10] == 1,
                   "Clone placement must preserve model and creation flags.");
            expect(args[1] == (shvi_f2u(3.5f) | (shvi_f2u(expectedY) << 32)) && args[2] == 0,
                   "Each slot must use its formation position in the original request.");
            ++requests;
            *result = task;
            return SHVI_OK;
        }));
    sample.SetPin([&](std::uint64_t object, std::uint64_t* pin) {
        expect(object == task, "The trainer must pin the exact creation request.");
        ++pins;
        *pin = 1;
        return SHVI_OK;
    }, [&](std::uint64_t) {
        ++unpins;
        return SHVI_OK;
    });
    skinCandidates.clear();
    sample.Refresh();
    sample.Tick();
    auto* spawn = sample.Find("spawn.clone");
    expect(spawn && sample.Activate(*spawn) && sample.SpawnPending(), "An accepted spawn must reserve its slot.");
    skinCandidates = {bystander};
    clock = 93000;
    sample.Tick();
    expect(sample.SpawnPending() && !valid(sample.ConfirmedSpawn()) && requests == 1 && pins == 1 && unpins == 0,
           "Neither a matching nearby ped nor elapsed time may replace a pending task with a retry.");
    words[6] = std::uint64_t{5} << 16;
    words[9] = created.lo;
    words[10] = created.hi;
    clock += 1100;
    sample.Tick();
    expect(!sample.SpawnPending() && same(sample.ConfirmedSpawn(), created) && requests == 1 && unpins == 1,
           "A late task must accept its own actor exactly once and release the pin.");

    trainer::Trainer failed;
    failed.settings = sample.settings;
    failed.SetClock([&] { return clock; });
    failed.SetExists([](const char*) { return true; });
    failed.SetScriptCall([] { return true; }, [&](std::uint32_t, std::uint32_t, const std::uint64_t*,
                                                std::uint32_t, std::uint64_t* result, std::uint32_t) {
        *result = task;
        return SHVI_OK;
    });
    failed.SetPin([](std::uint64_t, std::uint64_t* pin) { *pin = 2; return SHVI_OK; },
                  [&](std::uint64_t) { ++unpins; return SHVI_OK; });
    words[6] = std::uint64_t{3} << 16;
    words[9] = words[10] = 0;
    failed.Refresh();
    failed.Tick();
    expect(failed.Activate(*failed.Find("spawn.clone")) && failed.SpawnPending(),
           "The failure case must begin with a pinned pending task.");
    words[6] = std::uint64_t{5} << 16;
    clock += 1100;
    failed.Tick();
    expect(!failed.SpawnPending() && !valid(failed.ConfirmedSpawn()) && unpins == 2,
           "A terminal task with no actor must release the pin and allow a safe retry.");
    skinCandidates.clear();
    removalMock = nullptr;
}

void test_device_recovery() {
    using D = InputDevice;
    const auto dir = std::filesystem::current_path() / ("coop-devices-" + std::to_string(now_ms()));
    const auto* data = _wgetenv(L"LARP_DATA_DIR");
    const std::wstring previous = data ? data : L"";
    expect(std::filesystem::create_directory(dir) && !_wputenv_s(L"LARP_DATA_DIR", dir.c_str()),
           "Isolate the device profile.");
    RemovalMock engine;
    removalMock = &engine;
    std::vector<CloneSlot> clones(2), corpses;
    clones[0].actor = engine.actor;
    clones[0].device = D::Pad1;
    clones[1].actor = {12, 3};
    clones[1].slotId = 2;
    clones[1].device = D::Pad0;
    std::vector<PendingSpawn> pending(1);
    pending[0].slotId = 1;
    std::array<ClonePreferences, kMaxClones> prefs{};
    prefs[0] = {D::Pad1, false};
    prefs[1] = {D::Pad2, false};
    bool connected[4]{true, true, true, true};
    WinMmPadInfo joy[kMaxWinMmPads]{};
    const auto available = [&](std::size_t slot, D device) {
        return can_assign_device(slot, device, clones, prefs, connected, joy, D::Keyboard);
    };
    const auto prune = [&] {
        prune_missing_clones(engine.protagonist, clones, corpses, pending,
            [](auto& slots, auto it) { return slots.erase(it); },
            [&](std::size_t slot) {
                expect(set_clone_preference(prefs, slot, {}, D::Keyboard, true), "Persist device release.");
            });
    };
    deadPed = engine.actor;
    move_dead_clones(clones, corpses, 100, true, false);
    deadPed = {};
    prune();
    const auto next = cycle_device_for_clone(clones.front(), available);
    expect(next == D::Pad3 && !available(2, D::Keyboard) && !available(1, D::Pad0),
           "Cycling skips P1, live devices, the dead player and the pending spawn.");
    expect(set_clone_preference(prefs, 2, {next, false}, D::Keyboard, true), "Save the hotkey selection.");
    std::array<ClonePreferences, kMaxClones> saved{};
    D primary = D::None;
    read_input_preferences(primary, saved);
    expect(primary == D::Keyboard && saved[0].device == D::Pad1 && saved[2].device == next,
           "Reload the physical assignment without losing the revivable player's controller.");
    engine.exists = false;
    engine.failExistence = true;
    prune();
    expect(corpses.size() == 1 && !available(2, D::Pad1), "An unreadable body retains its reservation.");
    engine.failExistence = false;
    prune();
    read_input_preferences(primary, saved);
    expect(corpses.empty() && available(2, D::Pad1) && saved[0].autoAssignDevice &&
           saved[1].device == D::Pad2 && saved[2].device == next, "Only the missing body releases its device.");
    clones.front().actor = engine.actor;
    prune();
    expect(clones.empty() && available(0, next), "A vanished live player releases its controller too.");
    prefs = {};
    expect(set_clone_preference(prefs, 1, {D::Keyboard, false}, D::Pad0, true),
           "Save a permanent P3 keyboard assignment.");
    saved = {};
    read_input_preferences(primary, saved);
    expect(primary == D::Pad0 && !saved[1].autoAssignDevice && saved[1].device == D::Keyboard &&
           !can_assign_device(0, D::Keyboard, clones, saved, connected, joy, primary),
           "Reloading P3's keyboard must keep it reserved even before P3 spawns.");
    removalMock = nullptr;
    expect(!_wputenv_s(L"LARP_DATA_DIR", previous.c_str()), "Restore the data directory.");
    std::filesystem::remove(dir / "coop-input.cfg");
    std::filesystem::remove(dir);
}

void test_dead_clone() {
    const Ref fallen{12, 2}, survivor{12, 3};
    std::vector<CloneSlot> clones(2), corpses;
    clones[0].actor = fallen;
    clones[0].device = InputDevice::Keyboard;
    clones[0].usesNpcAppearance = true;
    clones[1].actor = survivor;
    clones[1].slotId = 1;
    deadPed = fallen;
    move_dead_clones(clones, corpses, 100, true, false);
    deadPed = {};
    expect(clones.size() == 1 && same(clones[0].actor, survivor) &&
           !device_in_use(clones, InputDevice::Keyboard) && corpses.size() == 1 &&
           same(corpses[0].actor, fallen) && corpses[0].slotId == 0 && corpses[0].usesNpcAppearance,
           "Death removes the clone from the live team and keeps its exact body and slot for revival.");
    const auto& corpse = corpses[0];
    expect(!auto_revive_due(corpse, false, 20000) && !auto_revive_due(corpse, true, 5099) &&
           auto_revive_due(corpse, true, 5100), "Only Auto may revive the corpse after five seconds.");
    removals.emplace_back(corpse, Cleanup::Remove, 500);
    expect(!auto_revive_due(corpse, true, 5100), "A body being removed must not be automatically revived.");
    removals.clear();

    using shvi::ui::Action;
    coop_menu::Menu menu;
    coop_menu::View view{};
    view.clones[0].state = coop_menu::SlotState::Dead;
    menu.Update(view);
    menu.Handle(Action::Open);
    menu.Handle(Action::Down);
    menu.Handle(Action::Select);
    const auto revive = menu.Handle(Action::Select);
    expect(revive && revive->operation == coop_menu::Operation::Revive && revive->slot == 0,
           "The dead clone's own page must offer Revive as its first action.");
    menu.Handle(Action::Back);
    view.hasClones = true;
    view.cameraAvailable = true;
    menu.Update(view);
    for (int i = 0; i < 11; ++i) menu.Handle(Action::Down); // P2 -> Revive
    const auto mode = menu.Handle(Action::Select);
    expect(mode && mode->operation == coop_menu::Operation::ToggleCloneRevive,
           "The main menu must expose the Manual/Auto revive option.");
}

void test_friendly_fire_damage() {
    const std::array<Ref, 4> team{{{11, 1}, {12, 2}, {13, 3}, {14, 4}}};
    constexpr std::uint32_t group = 17;
    CoopDamageRules rules(true);
    const auto apply = [&](bool enabled) {
        rules.ApplyProtagonist(team[0], group, enabled);
        for (std::size_t i = 1; i < team.size(); ++i) rules.Apply(team[i], group, enabled);
    };
    for (const bool enabled : {false, true, false}) {
        damageCalls.clear();
        apply(enabled);
        expect(damageCalls.size() == team.size(), "A live toggle must update all four co-op peds.");
        for (std::size_t i = 0; i < team.size(); ++i) {
            const auto& call = damageCalls[i];
            expect(same(call.actor, team[i]) && call.allowed == enabled && call.group == group,
                   "Only team peds and their relationship group may receive the damage override.");
        }
    }
    damageCalls.clear();
    rules.Apply(team[1], group, false);
    expect(damageCalls.size() == 1 && !damageCalls[0].allowed,
           "Reapplying the rule after revive must preserve Friendly Fire OFF.");
    damageCalls.clear();
    const Ref respawned{15, 5};
    rules.ApplyProtagonist(respawned, group + 1, false);
    expect(damageCalls.size() == 2 && same(damageCalls[0].actor, team[0]) &&
           damageCalls[0].allowed && damageCalls[0].group == group &&
           same(damageCalls[1].actor, respawned) && !damageCalls[1].allowed && damageCalls[1].group == group + 1,
           "Protagonist replacement must restore the old ped and protect the new one.");
    damageCalls.clear();
    rules.Release(team[1]);
    expect(damageCalls.size() == 1 && same(damageCalls[0].actor, team[1]) && damageCalls[0].allowed,
           "Returning a borrowed clone to the world must clear the co-op damage rule.");
}

void test_team_aim_pose() {
    const Ref players[] = {{100, 3}, {101, 9}, {102, 20}, {103, 40}};
    std::vector<CloneSlot> clones(3);
    for (int i = 0; i < 3; ++i) clones[i].actor = players[i + 1];
    for (Ref self : players) for (Ref target : players) {
        if (same(self, target)) continue;
        const Vec3 origin = A::GET_ENTITY_COORDS(self, true);
        Ref lock = target;
        bool held = false;
        float dx = 0, dy = 0;
        Vec3 previous{};
        for (float height : {0.25f, 0.05f, -0.25f, 0.25f}) {
            PedAimFrame frame{true};
            spineIndex = spineIndex == 6 ? 7 : 6;
            spinePosition = {static_cast<float>(target.hi) + height, -height, height};
            expect(same(update_aim_lock(lock, held, self, origin, 0, 0, 1, 0, 0, 1,
                   42, players[0], clones, false, true, true, true, dx, dy), target),
                   "Posture changes must preserve a valid teammate lock.");
            indexReads = poseReads = 0;
            const Vec3 point = frame.resolve(lock);
            expect(dist_sq(point, spinePosition) == 0 && dist_sq(frame.resolve(lock), point) == 0 &&
                   indexReads == 1 && poseReads == 1, "Sample the current rig once per target per tick.");
            expect(aim_task_moved(point, previous, true), "Follow crouching and standing promptly.");
            previous = point;
        }
        expect(!is_valid_combat_target(target, self, origin, 42, players[0], clones, true, false),
               "Friendly Fire OFF must reject every teammate.");
        deadPed = target;
        expect(!is_valid_combat_target(target, self, origin, 42, players[0], clones, true, true),
               "Dead teammates cannot retain a lock.");
        deadPed = {};
        expect(is_valid_combat_target(target, self, origin, 42, players[0], clones, true, true),
               "Revived teammates must be eligible again.");
    }
    indexReads = poseReads = 0;
    expect(!aim_task_moved({0, 0, 0.05f}, {}, true) && !aim_task_moved({0, 0, 0.5f}, {}, false),
           "Ignore small animation changes and preserve NPC task cadence.");
    expect(PedAimFrame{false}.resolve(players[0]).z == 0.25f && !indexReads && !poseReads,
           "Missing bone natives retain the human fallback height.");
    const Ref npc{201, 8};
    spinePosition = {8.2f, 0.1f, -0.18f};
    PedAimFrame humanNpcFrame{true, true};
    expect(dist_sq(humanNpcFrame.resolve(npc), spinePosition) == 0 &&
           dist_sq(humanNpcFrame.resolve(npc), spinePosition) == 0 && poseReads == 1,
           "A prone human NPC uses the same cached torso for shooting and the reticle.");
    animal = npc;
    indexReads = poseReads = 0;
    expect(PedAimFrame{true, true}.resolve(npc).z == 0.0f && !indexReads && !poseReads,
           "An animal uses its entity position without human bone queries.");
    animal = {};
    headPosition = {8.1f, 0.05f, 0.70f};
    pedVehicles = {{npc, {301, 0}}};
    indexReads = poseReads = 0;
    PedAimFrame seatedFrame{true, true, true};
    expect(dist_sq(seatedFrame.resolve(npc), headPosition) == 0 &&
           dist_sq(seatedFrame.resolve(npc), headPosition) == 0 && indexReads == 1 && poseReads == 1,
           "Seated humans use the cached head point for both the reticle and shot.");
    headIndex = -1;
    const Vec3 raisedTorso{spinePosition.x, spinePosition.y, spinePosition.z + 0.26f};
    expect(dist_sq(PedAimFrame{true, true, true}.resolve(npc), raisedTorso) == 0,
           "A missing seated head bone falls back to the torso plus 0.26 m.");
    headIndex = 8;
    headPosition = {};
    expect(dist_sq(PedAimFrame{true, true, true}.resolve(npc), raisedTorso) == 0,
           "An invalid seated head sample falls back to the raised torso.");
    pedVehicles.clear();
    expect(dist_sq(PedAimFrame{true, true, true}.resolve(npc), spinePosition) == 0,
           "An on-foot NPC still uses the unmodified torso point.");
    spineIndex = 6;
    for (Vec3 bad : {Vec3{}, Vec3{99, 0, 0}, Vec3{9, 0, NAN}}) {
        spinePosition = bad;
        expect(PedAimFrame{true}.resolve(players[1]).z == 0.25f,
               "Reject invalid or distant rig samples.");
    }
}

void test_friendly_fire_aim() {
    const Ref protagonist{100, 3}, clone{101, 4}, npc{201, 8};
    std::vector<CloneSlot> clones(1);
    clones[0].actor = clone;
    PlayerAimPose pose;
    pose.update(true);
    pose.update(true);
    pose.update(false);
    pose.update(false);
    expect(aimTransitions == std::vector<bool>{true, false}, "Aim pose must start and stop once.");
    expect(!supports_player_aim(50, false, true) && !supports_player_aim(52, true, true) &&
           supports_player_aim(51, true, true), "Leave binoculars and non-gun equipment to the game.");
    aimTransitions.clear();
    pose.update(true, 51, 100, true);
    pose.update(true, 51, 150, true);
    pose.update(true, 51, 500, true);
    freeAimConfirmed = true;
    pose.update(true, 51, 900, true);
    pose.update(true, 53, 950, true);
    pose.update(false);
    expect(aimTransitions == std::vector<bool>{true, true, false, true, false},
           "Retry a missed initial pose, leave confirmed aim alone and reset on equipment changes.");
    expect(team_aim(clone, protagonist, clones, true) && team_aim(protagonist, protagonist, clones, true) &&
           !team_aim(npc, protagonist, clones, true) && !team_aim(clone, protagonist, clones, false),
           "Only friendly fire on a teammate should use teammate animations.");
    std::uint64_t shot = 0;
    const auto weapon = joaat("WEAPON_PISTOL");
    PlayerShotOrigin originResolver{true, true};
    muzzleIndex = -1;
    expect(originResolver.resolve(protagonist).x == 4, "Missing muzzle must use the held entity.");
    originResolver.weaponEntity = false;
    expect(originResolver.resolve(protagonist).z == 0.5f, "Missing weapon must use the right hand.");
    originResolver.weaponEntity = true;
    muzzleIndex = 4;
    equipped = weapon;
    for (auto now : {1000, 1010, 1300}) {
        fire_assisted_bullet(originResolver, protagonist, weapon, {}, shot, now, false, false, true);
        if (now != 1010) expect(shotStart.x == 3.5f && shotStart.z == 0.75f,
                                "P1 must emit from the exact muzzle without a second forward offset.");
        fire_clone_weapon(clones[0], weapon, {}, now, false, false, false, false, false, true,
                          {false, false, false, false, true}, true);
        expect(shotOwners.size() == (now == 1300 ? 4 : 2) &&
               same(shotOwners[0], protagonist) && same(shotOwners[1], clone),
               "P1 and P2 must fire immediately and only repeat after the cooldown.");
    }
    fire_assisted_bullet(originResolver, protagonist, weapon, {}, shot, 1600, false, false, true, true);
    expect(shotOwners.size() == 5 && !valid(shotOwners.back()) && shotStart.x == 3.5f,
           "Ownerless friendly fire must still fire from P1's muzzle.");
    equipped = 0;
    ProtagonistCombatState freeAim{};
    freeAim.wasAiming = true;
    freeAim.freeAimUntil = 1300;
    expect(freeAim.holdFreeAim(1050) && !freeAim.holdFreeAim(1300),
           "A short untargeted tap should hold the pose briefly without repeating the shot.");
    skinCandidates = {protagonist, clone, npc};
    const Vec3 origin{};
    expect(same(find_combat_target(protagonist, origin, 1, 0, 40, protagonist, clones, true, false), npc) &&
           same(find_combat_target(clone, origin, 1, 0, 40, protagonist, clones, true, false), npc),
           "Friendly Fire OFF must keep both protagonist and clone locks on NPCs.");
    expect(same(find_combat_target(protagonist, origin, 1, 0, 40, protagonist, clones, true, true), clone) &&
           same(find_combat_target(clone, origin, 1, 0, 40, protagonist, clones, true, true), protagonist),
           "Friendly Fire ON must allow both directions of targeting without self-lock.");
    expect(same(switch_aim_target_directional(npc, 1, clone, origin, 1, 0, 40,
                protagonist, clones, true, true), protagonist),
           "Directional target selection must include teammates with Friendly Fire ON.");
    Ref lock = protagonist;
    bool stickHeld = false;
    float dx = 0, dy = 0;
    expect(same(update_aim_lock(lock, stickHeld, clone, origin, 0, 0, 1, 0, 0, 1,
                40, protagonist, clones, false, true, false, true, dx, dy), npc),
           "Turning Friendly Fire OFF must invalidate a sticky teammate lock immediately.");
    animal = Ref{250, 1};
    const Ref nearbyNpc{251, 2};
    skinCandidates = {animal, nearbyNpc, npc, protagonist, clone};
    expect(same(find_combat_target(protagonist, origin, 1, 0, 40, protagonist, clones, true, false), nearbyNpc),
           "A nearby bird must not displace a human target.");
    expect(same(find_combat_target(protagonist, origin, 1, 0, 40, protagonist, clones, true, true), nearbyNpc),
           "At equal angles the closer NPC must beat a teammate even with Friendly Fire on.");
    // Mock peds lie on the X axis at 2, 4 and 8. Offset the shooter to separate their bearings.
    const Vec3 offset{0, -1, 0};
    expect(same(find_combat_target(protagonist, offset, 8 / std::sqrt(65.f), 1 / std::sqrt(65.f),
                40, protagonist, clones, true, true), npc),
           "A well-aligned NPC must beat a closer teammate inside the former priority cone.");
    expect(same(find_combat_target(protagonist, offset, 4 / std::sqrt(17.f), 1 / std::sqrt(17.f),
                40, protagonist, clones, true, true), clone),
           "A well-aligned teammate must also beat a closer NPC.");
    const Ref middleNpc{252, 3};
    skinCandidates.push_back(middleNpc);
    expect(same(switch_aim_target_directional(nearbyNpc, 1, protagonist, origin, 1, 0, 40,
                protagonist, clones, true, true), middleNpc),
           "Right cycling must visit the intervening NPC before the clone.");
    skinCandidates.pop_back();
    expect(same(find_combat_target(protagonist, origin, 1, 0, 2.4f, protagonist, clones, true, false, {}, false), animal),
           "The separate break-free search must still detect animal attacks.");
    lock = animal;
    expect(same(update_aim_lock(lock, stickHeld, protagonist, origin, 0, 0, 1, 0, 0, 1,
                40, protagonist, clones, false, true, false, true, dx, dy), nearbyNpc),
           "Sticky lock must discard a non-human target.");
    for (int i = 0; i < 3; ++i) {
        expect(same(update_aim_lock(lock, stickHeld, protagonist, origin, 0, 1, 1, 0, 0, 1,
                    40, protagonist, clones, false, true, true, true, dx, dy), clone),
               "A held stick must switch once to the next best target without cycling away.");
    }
    update_aim_lock(lock, stickHeld, protagonist, origin, 0, 0, 1, 0, 0, 1,
                    40, protagonist, clones, false, true, true, true, dx, dy);
    expect(same(update_aim_lock(lock, stickHeld, protagonist, origin, 0, 1, 1, 0, 0, 1,
                40, protagonist, clones, false, true, true, true, dx, dy), nearbyNpc),
           "A second flick must leave the clone and select the NPC in the same direction.");
    expect(same(switch_aim_target_directional(nearbyNpc, -1, protagonist, origin, 1, 0, 40,
                protagonist, clones, true, false), npc), "Manual cycling must skip animals.");
    for (float range : {42.f, 45.f}) {
        CloneKeyboardEdges keys;
        XInputState pads[4]{};
        bool connected[4]{};
        WinMmPadInfo joy[kMaxWinMmPads]{};
        constexpr int count = static_cast<int>(InputDevice::Count);
        bool jump[count]{}, vehicle[count]{}, weaponCycle[count]{}, interaction[count]{};
        auto press = [&](std::initializer_list<int> down) {
            const auto frame = keys.sample([&](int vk) { return std::find(down.begin(), down.end(), vk) != down.end(); });
            return read_device_input(InputDevice::Keyboard, pads, connected, joy, jump, vehicle,
                                     weaponCycle, interaction, frame);
        };
        auto cycle = [&](CloneInput in, bool ff) {
            return update_aim_lock(lock, stickHeld, clone, origin, in.aimRight, in.aimUp, 0, 1, 1, 0,
                                   range, protagonist, clones, false, true, ff, true, dx, dy, in.manualSwitchDir);
        };
        lock = nearbyNpc;
        auto e = press({kVkRButton, 'E'});
        expect(e.aim && !e.interactPressed && !clone_break_free_requested(e, false, true) &&
               same(cycle(e, true), protagonist), "Aiming E selects the next teammate without interacting.");
        expect(same(cycle(press({kVkRButton, 'E'}), true), protagonist) && !press({'E'}).interactPressed,
               "Holding E keeps the lock and releasing aim must not trigger pickup.");
        expect(same(cycle(press({kVkRButton, 'Q'}), true), nearbyNpc) &&
               same(cycle(press({kVkRButton, 'Q'}), true), nearbyNpc),
               "Q selects the previous NPC once per press.");
        expect(same(cycle(press({kVkC, 'E'}), false), npc),
               "Alternate aim with Friendly Fire off skips teammates.");
        press({});
        auto interact = press({'E'});
        expect(interact.interactPressed && !interact.manualSwitchDir &&
               clone_break_free_requested(interact, false, true) && !press({'E'}).interactPressed &&
               !press({kVkRButton, 'E'}).manualSwitchDir, "Interaction stays on the original E edge.");
        press({});
        auto grab = press({kVkRButton, 'E'});
        expect(clone_break_free_requested(grab, true, false) && !grab.manualSwitchDir && !grab.interactPressed,
               "Escaping a grab consumes aiming E even during the cooldown.");
        press({});
        auto shortcut = press({kVkCtrl, kVkRButton, 'E'});
        expect(!shortcut.aim && !shortcut.interactPressed && !shortcut.manualSwitchDir &&
               !press({kVkRButton, 'E'}).manualSwitchDir, "Releasing Ctrl must not synthesize E.");
        expect(!press({'Q'}).manualSwitchDir && !press({'Q', kVkRButton}).manualSwitchDir,
               "Q held before aiming must not switch.");
    }
    animal = {};
    skinCandidates = {protagonist, clone, npc};
    deadPed = protagonist;
    expect(same(find_combat_target(clone, origin, 1, 0, 40, protagonist, clones, true, true), npc),
           "Friendly Fire ON must still exclude dead targets.");
    deadPed = {};
    skinCandidates.assign(128, npc);
    expect(same(find_combat_target(protagonist, origin, 1, 0, 40, protagonist, clones, true, true), clone),
           "A crowded scene must not hide a clone outside the first 128 peds.");
    expect(is_live_clone_target(clone, clones) && !is_live_clone_target({clone.lo, 9}, clones),
           "Interaction overrides must match the entire clone reference.");
    removals.emplace_back(clones[0], Cleanup::Remove, 0);
    expect(!is_live_clone_target(clone, clones) &&
           same(find_combat_target(protagonist, origin, 1, 0, 40, protagonist, clones, true, true), npc),
           "Pending removal must exclude a clone from both targeting paths.");
    removals.clear();
    skinCandidates.clear();
}

void test_phone_camera() {
    using namespace coop_phone;
    using shvi::ui::Action;

    CameraEligibility eligibility{true, false, true, true};
    expect(eligibility.view(Mode::Overlay, false) == CameraView::Aerial, "The normal view allows Dynamic Camera with the phone closed.");
    eligibility.normalView = false;
    expect(eligibility.view(Mode::Overlay, true) == CameraView::Aerial, "An open overlay phone allows Dynamic Camera through a view transition.");
    expect(eligibility.view(Mode::Overlay, false) == CameraView::Native, "A view transition with the phone closed releases the camera.");
    expect(eligibility.view(Mode::Pause, true) == CameraView::Native && eligibility.view(Mode::Off, true) == CameraView::Native,
           "Only Overlay mode can keep the camera without a normal view.");
    eligibility.screenFadedIn = false;
    expect(eligibility.view(Mode::Overlay, true) == CameraView::Native, "A screen fade releases the camera even with an open overlay phone.");
    eligibility.screenFadedIn = true;
    eligibility.ready = false;
    expect(eligibility.view(Mode::Overlay, true) == CameraView::Native, "An open phone cannot bypass the other camera prerequisites.");

    CameraPolicy camera;
    auto decision = camera.update(Mode::Overlay, true, false, false, 0);
    expect(!decision.overlay && !decision.pause, "Closing the phone leaves Dynamic Camera in control.");
    decision = camera.update(Mode::Overlay, true, true, false, 0);
    expect(decision.overlay && !decision.pause, "An open phone starts trying to capture before pausing.");
    decision = camera.update(Mode::Overlay, true, true, false, 1000);
    expect(decision.overlay && !decision.pause, "Wait the full capture startup interval.");
    decision = camera.update(Mode::Overlay, true, true, true, 1001);
    expect(decision.overlay && !decision.pause, "A fresh capture keeps Dynamic Camera active.");
    decision = camera.update(Mode::Overlay, true, true, false, 4000);
    expect(decision.overlay && !decision.pause, "A missing capture starts a new grace interval.");
    decision = camera.update(Mode::Overlay, true, true, false, 5001);
    expect(!decision.overlay && decision.pause, "A missing capture pauses Dynamic Camera.");
    decision = camera.update(Mode::Overlay, true, true, true, 5200);
    expect(!decision.overlay && decision.pause, "A capture from gameplay camera must not oscillate the camera.");
    decision = camera.update(Mode::Overlay, true, false, false, 5300);
    expect(!decision.overlay && !decision.pause, "Closing after a fallback resumes Dynamic Camera.");
    decision = camera.update(Mode::Overlay, true, true, false, 5310);
    expect(decision.overlay && !decision.pause, "Reopening retries the overlay.");
    decision = camera.update(Mode::Overlay, false, true, false, 5500);
    expect(!decision.overlay && !decision.pause, "A deselected camera leaves the normal phone visible.");
    decision = camera.update(Mode::Pause, true, true, true, 5600);
    expect(!decision.overlay && decision.pause, "Pause Camera pauses immediately even if a capture exists.");
    decision = camera.update(Mode::Pause, true, false, false, 5700);
    expect(!decision.overlay && !decision.pause, "Pause Camera resumes when the phone closes.");
    decision = camera.update(Mode::Off, true, true, true, 5800);
    expect(!decision.overlay && !decision.pause, "Off leaves Dynamic Camera in control with the phone open.");

    CameraPolicy inCar;
    const CameraEligibility chaseView{true, true, true, true};
    expect(chaseView.view(Mode::Overlay, false) == CameraView::Native,
           "A shared car uses the native chase camera while the phone is closed.");
    const CameraEligibility phoneView{true, true, true, false};
    const auto openView = phoneView.view(Mode::Overlay, true);
    const bool eligibleWithPhone = openView != CameraView::Native;
    decision = inCar.update(Mode::Overlay, eligibleWithPhone, true, false, 100);
    expect(openView == CameraView::VehicleChase && decision.overlay && !decision.pause,
           "Opening the overlay phone uses the captured chase view and starts capture immediately.");
    decision = inCar.update(Mode::Overlay, eligibleWithPhone, true, false, 100 + kFallbackMs + 1);
    expect(!decision.overlay && decision.pause, "A missing capture restores the native phone camera inside a shared car.");
    decision = inCar.update(Mode::Overlay, eligibleWithPhone, true, true, 1200);
    expect(!decision.overlay && decision.pause, "A delayed capture must not switch the camera back during fallback.");
    const auto closedView = phoneView.view(Mode::Overlay, false);
    decision = inCar.update(Mode::Overlay, closedView != CameraView::Native, false, false, 1300);
    expect(closedView == CameraView::Native &&
           !decision.overlay && !decision.pause, "Closing the phone restores the shared-vehicle pause immediately.");
    decision = inCar.update(Mode::Overlay, eligibleWithPhone, true, true, 1400);
    expect(decision.overlay && !decision.pause, "Reopening the phone retries the overlay in the same car.");
    for (const auto mode : {Mode::Pause, Mode::Off}) {
        expect(chaseView.view(mode, true) == CameraView::Native,
               "Pause and Off keep the native driving camera even when the phone opens.");
    }

    const Vec3 north{0, 1, 0.1f}, east{1, 0, 0.1f};
    const auto pose = VehicleChasePose::capture({10, 20, 3}, north, {12, 14, 5}, {-0.2f, 0.1f, 0.3f}, 62.0f);
    const auto near = [](float a, float b) { return std::abs(a - b) < 0.001f; };
    expect(pose && near(pose->back, 6) && near(pose->right, 2) && near(pose->height, 2) &&
           near(pose->relativeYaw, 0.3f) && pose->lookAheadHeight < 0,
           "Capture keeps the chase offset, yaw and downward pitch relative to the vehicle.");
    const auto initial = pose ? pose->track({10, 20, 3}, north) : std::nullopt;
    const auto turned = pose ? pose->track({30, 40, 4}, east) : std::nullopt;
    expect(initial && turned && near(initial->pose[3][0], 12) && near(initial->pose[3][1], 14) &&
           near(turned->pose[3][0], 24) && near(turned->pose[3][1], 38) && near(turned->pose[3][2], 6) &&
           near(turned->pose[1][0], initial->pose[1][1]) && near(turned->pose[1][1], -initial->pose[1][0]) &&
           near(turned->pose[1][2], std::sin(-0.2f)) && turned->fovDegrees == 62.0f,
           "The chase view follows translation and heading changes without changing pitch or FOV.");
    auto orbit = *pose;
    orbit.update_orbit(1.0f, -1.0f, 0.10f, true, false);
    const auto offCenter = orbit.track({10, 20, 3}, north);
    expect(offCenter && !near(offCenter->pose[3][0], initial->pose[3][0]) &&
           !near(offCenter->pose[3][2], initial->pose[3][2]) && offCenter->fovDegrees == initial->fovDegrees,
           "The driver can orbit in yaw and pitch while the chase view retains its FOV.");
    const float parkedYaw = orbit.orbitYaw;
    orbit.update_orbit(0.0f, 0.0f, 0.10f, false, false);
    expect(near(orbit.orbitYaw, parkedYaw), "A parked vehicle holds the driver's orbit.");
    for (int i = 0; i < 45; ++i) orbit.update_orbit(0.0f, 0.0f, 0.10f, true, false);
    expect(std::abs(orbit.orbitYaw) < 0.01f && std::abs(orbit.orbitPitch) < 0.01f,
           "An idle stick gradually recenters the chase view on the moving vehicle.");
    for (int i = 0; i < 10; ++i) orbit.update_orbit(0.0f, 0.0f, 0.10f, true, true);
    const auto rear = orbit.track({10, 20, 3}, north);
    expect(rear && rear->pose[3][1] > 20 && rear->pose[1][1] < 0,
           "Look Behind brings the camera in front of the vehicle and faces backward.");
    expect(!VehicleChasePose::capture({}, {0, 0, 1}, {}, {}, 62.0f),
           "A vehicle with no horizontal heading cannot produce a chase pose.");
    expect(!VehicleChasePose::capture({}, north, {0, -3.49f, 4}, {}, 62.0f) &&
           VehicleChasePose::capture({}, north, {0, -3.5f, 4}, {}, 62.0f).has_value(),
           "Reject the phone zoom inside 3.5 horizontal meters and accept the boundary.");
    if (initial) {
        auto predicted = *initial;
        extrapolate_coop_camera(predicted, 0.05f);
        expect(predicted.pose[3][0] == initial->pose[3][0] && predicted.pose[3][1] == initial->pose[3][1],
               "A stationary camera keeps its published position.");
        predicted.velocity[0] = 30.0f;
        predicted.velocity[1] = -10.0f;
        predicted.velocity[2] = 2.0f;
        extrapolate_coop_camera(predicted, -0.02f);
        expect(predicted.pose[3][0] == initial->pose[3][0], "A frame cannot extrapolate backward.");
        extrapolate_coop_camera(predicted, 0.025f);
        expect(near(predicted.pose[3][0], initial->pose[3][0] + 0.75f) &&
               near(predicted.pose[3][1], initial->pose[3][1] - 0.25f),
               "A render frame advances the chase pose by world velocity.");
        predicted.pose[3][0] = initial->pose[3][0];
        predicted.pose[3][1] = initial->pose[3][1];
        predicted.pose[3][2] = initial->pose[3][2];
        extrapolate_coop_camera(predicted, 0.2f);
        expect(near(predicted.pose[3][0], initial->pose[3][0] + 1.5f) &&
               near(predicted.pose[3][1], initial->pose[3][1] - 0.5f) &&
               near(predicted.pose[3][2], initial->pose[3][2] + 0.1f) &&
               predicted.pose[3][3] == 1.0f && predicted.fovDegrees == initial->fovDegrees,
               "Chase extrapolation clamps to 50 ms while preserving FOV and pose layout.");
    }

    const auto dir = std::filesystem::current_path() / ("phone-regression-" + std::to_string(now_ms()));
    expect(std::filesystem::create_directory(dir), "Create isolated phone preferences.");
    const auto path = dir / "coop.ini";
    const auto load = [&] { return parse(load_coop_setting(path, setting)); };
    expect(load() == Mode::Overlay && parse("invalid") == Mode::Overlay, "Overlay is the default phone mode.");
    std::ofstream(path) << "friendly_fire = on\n";
    coop_menu::View view{};
    view.cameraAvailable = view.hasClones = true;
    coop_menu::Menu menu;
    menu.Update(view);
    menu.Handle(Action::Open);
    for (int i = 0; i < 8; ++i) menu.Handle(Action::Down);
    for (const auto mode : {Mode::Overlay, Mode::Pause, Mode::Off}) {
        const auto layout = menu.Layout();
        const auto index = static_cast<unsigned>(mode);
        expect(view.phoneCameraMode == mode && std::any_of(layout.begin(), layout.end(), [&](const auto& item) {
            return item.text == labels[index];
        }), "Phone camera mode appears in the menu.");
        const auto command = menu.Handle(Action::Select);
        expect(command && command->operation == coop_menu::Operation::CyclePhoneCamera, "Select cycles phone camera modes.");
        view.phoneCameraMode = next(mode);
        menu.Update(view);
        expect(save_coop_setting(path, setting, keys[static_cast<unsigned>(view.phoneCameraMode)]) &&
               load() == view.phoneCameraMode && coop_setting_is(path, "friendly_fire", "on"),
               "All phone camera modes round-trip with existing settings.");
    }
    std::filesystem::remove(path);
    std::filesystem::remove(dir);
}

void test_controller_shortcuts() {
    using namespace coop_shortcuts;
    const std::array<std::uint16_t, 5> xbox{
        kXInputLeftShoulder | kXInputDpadLeft, kXInputRightShoulder | kXInputDpadLeft,
        kXInputLeftShoulder | kXInputDpadDown, kXInputRightShoulder | kXInputRightThumb,
        kXInputLeftThumb | kXInputRightThumb
    };
    const unsigned psButtons[]{1u << 4, 1u << 5, 1u << 4, (1u << 5) | (1u << 11), (1u << 10) | (1u << 11)};
    const unsigned psPov[]{27000, 27000, 18000, 0xffff, 0xffff};
    const auto dir = std::filesystem::current_path() / ("shortcuts-regression-" + std::to_string(now_ms()));
    expect(std::filesystem::create_directory(dir), "Create isolated shortcut preferences.");
    const auto path = dir / "coop.ini";
    std::ofstream(path) << "friendly_fire = on\n";
    expect(parse(load_coop_setting(path, setting)) == Menu::LbLeft && parse("invalid") == Menu::LbLeft,
           "Missing and invalid menu shortcut settings use LB/L1 + D-pad Left.");
    auto mode = Menu::LbLeft;
    for (std::size_t i = 0; i < presets.size(); ++i, mode = next(mode)) {
        expect(save_coop_setting(path, setting, preset(mode).key) &&
               parse(load_coop_setting(path, setting)) == mode && coop_setting_is(path, "friendly_fire", "on"),
               "Every shortcut round-trips without changing unrelated settings.");
        for (std::size_t j = 0; j < xbox.size(); ++j) {
            XInputState pads[4]{};
            const bool connected[4]{true};
            WinMmPadInfo winmm[kMaxWinMmPads]{};
            pads[0].Gamepad.wButtons = xbox[j];
            GamepadMenuPoller xboxPoll;
            expect(xboxPoll.poll(pads, connected, winmm, 1000, true, mode).toggleMenu == (i == j) &&
                   !xboxPoll.poll(pads, connected, winmm, 1050, true, mode).toggleMenu,
                   "Only the selected Xbox combo toggles the menu, on its rising edge.");
            const bool none[4]{};
            winmm[0].connected = true;
            winmm[0].state.dwButtons = psButtons[j];
            winmm[0].state.dwPOV = psPov[j];
            GamepadMenuPoller psPoll;
            expect(psPoll.poll(pads, none, winmm, 1000, true, mode).toggleMenu == (i == j) &&
                   !psPoll.poll(pads, none, winmm, 1050, true, mode).toggleMenu,
                   "Only the selected PlayStation combo toggles the menu, on its rising edge.");
        }
        for (const bool usePs : {false, true}) {
            XInputState pads[4]{};
            const bool connected[4]{!usePs};
            WinMmPadInfo winmm[kMaxWinMmPads]{};
            winmm[0].connected = usePs;
            winmm[0].state.dwPOV = 27000;
            pads[0].Gamepad.wButtons = kXInputLeftShoulder | kXInputRightThumb | xbox[std::min(i, xbox.size() - 1)];
            winmm[0].state.dwButtons = (1u << 4) | (1u << 11) | psButtons[std::min(i, xbox.size() - 1)];
            GamepadMenuPoller poller;
            const auto ev = poller.poll(pads, connected, winmm, 1000, true, mode);
            expect(ev.toggleCamera && !ev.toggleMenu &&
                   !poller.poll(pads, connected, winmm, 1050, true, mode).toggleCamera,
                   "LB/L1 + R3 toggles only the camera and only on the rising edge.");
            const auto buttons = device_shortcuts(usePs ? InputDevice::Joy0 : InputDevice::Pad0, pads, connected, winmm);
            expect(!buttons.shoulder_available(mode) && !buttons.look_behind(),
                   "The camera combo suppresses driver shooting and Look Behind.");
        }
    }
    const auto lb = shortcut_buttons(kXInputLeftShoulder);
    const auto r3 = shortcut_buttons(kXInputRightThumb);
    const auto menu = shortcut_buttons(static_cast<std::uint16_t>(kXInputLeftShoulder | kXInputDpadLeft));
    expect(mode == Menu::LbLeft && lb.shoulder_available(mode) && !menu.shoulder_available(mode) && r3.look_behind(),
           "On the default preset, LB shoots, LB + Left opens the menu and R3 looks behind.");
    std::filesystem::remove(path);
    std::filesystem::remove(dir);
}

void test_vehicle_combat() {
    const auto is_suppressed = [](std::uint32_t control) {
        return std::find(std::begin(kPassengerCombatControls), std::end(kPassengerCombatControls), control) !=
            std::end(kPassengerCombatControls);
    };
    expect(!is_suppressed(0xB6F3E4FEu) && !is_suppressed(0x482560EEu),
           "Passenger combat leaves VEH_GUN_LR and VEH_GUN_UD available for driver look.");
    using coop_shortcuts::driver_combat;
    using coop_shortcuts::Menu;
    const auto input = [](std::uint16_t keys) {
        return driver_combat(shortcut_buttons(keys), Menu::LbLeft, false, false, false,
                             (keys & (kXInputRightShoulder | kXInputA)) != 0, true);
    };
    const auto aim = input(kXInputLeftShoulder);
    const auto rb = input(kXInputLeftShoulder | kXInputRightShoulder);
    const auto b = input(kXInputLeftShoulder | kXInputB | kXInputA);
    expect(aim.aim && !aim.fire && rb.aim && rb.fire && !rb.handbrake &&
           b.fire && b.handbrake && input(kXInputRightShoulder).handbrake,
           "LB aims, LB+RB/B fires, and handbrake uses A while aiming.");
    JoyInfoEx sony{};
    sony.dwButtons = (1u << 4) | (1u << 2);
    sony.dwPOV = 0xFFFF;
    expect(driver_combat(shortcut_buttons(sony), Menu::LbLeft, false, false, false, false, true).fire,
           "PlayStation L1+Circle fires.");
    expect(!input(kXInputLeftShoulder | kXInputDpadLeft).aim &&
           !input(kXInputLeftShoulder | kXInputRightThumb | kXInputRightShoulder).fire,
           "The menu and camera combos do not shoot.");
    const auto rmb = driver_combat({}, Menu::LbLeft, true, true, false, false, true);
    const auto lmb = driver_combat({}, Menu::LbLeft, true, false, true, true, true);
    expect(rmb.aim && !rmb.fire && !lmb.aim && lmb.fire && lmb.handbrake,
           "Keyboard aim, fire and handbrake are independent.");

    const Ref player{90, 0}, ownCar{91, 0}, otherCar{93, 0};
    const Ref cabin{51, 1}, driver{52, 3}, pedestrian{53, 6};
    skinCandidates = {cabin, driver, pedestrian};
    pedVehicles = {{cabin, ownCar}, {driver, otherCar}};
    Ref lock = cabin;
    bool held = false;
    float dx = 0, dy = 0;
    expect(same(update_aim_lock(lock, held, player, {}, 0, 0, 1, 0, 0, 1, 45,
                    player, {}, false, false, true, false, dx, dy, 0, ownCar), pedestrian),
           "A cabin lock is cleared and a nearby pedestrian outranks a nearby vehicle occupant.");
    expect(same(update_aim_lock(lock, held, player, {}, 0, 0, 1, 0, 1, 0, 45,
                    player, {}, false, false, true, false, dx, dy, 1, ownCar), driver),
           "Directional switching reaches another vehicle while skipping the shooter's vehicle.");
    const Ref leftPed{54, 7}, offScreen{55, 11};
    skinCandidates = {offScreen, driver, leftPed, cabin, pedestrian};
    lock = driver;
    expect(same(update_aim_lock(lock, held, player, {}, 0, 0, 1, 0, 1, 0, 45,
                    player, {}, false, false, true, false, dx, dy, 1, ownCar, true), leftPed),
           "Screen-space switching starts at the leftmost visible pedestrian, ignoring car occupants.");
    expect(same(update_aim_lock(lock, held, player, {}, 0.9f, 0, 1, 0, 1, 0, 45,
                    player, {}, false, false, true, false, dx, dy, 0, ownCar, true), pedestrian),
           "A right-stick flick selects the next pedestrian in projected screen order.");
    expect(same(update_aim_lock(lock, held, player, {}, 0.9f, 0, 1, 0, 1, 0, 45,
                    player, {}, false, false, true, false, dx, dy, 0, ownCar, true), pedestrian),
           "A held stick preserves the choice instead of cycling or reacquiring the car occupant.");
    pedVehicles.clear();
    skinCandidates.clear();
    emit_bullet_ray(player, joaat("WEAPON_PISTOL"), {0, 0, 0.5f}, {8, 0, 0.5f},
                    true, false, true, true, ownCar);
    expect(same(bulletIgnored, ownCar) && !valid(shotOwners.back()) &&
           std::abs(shotStart.x - 2.10f) < 0.001f && shotEnd.x == 8.0f,
           "A seated shot starts outside the bodywork, ignores the car, and ends at the selected aim point.");
    shotOwners.clear();

    const auto& first = kCloneLoadouts[1];
    const auto& second = kCloneLoadouts[2];
    const auto unarmed = joaat("WEAPON_UNARMED");
    expect(resolve_passenger_firearm(player, unarmed, first.fallbackWeaponHash, true, true) == first.fallbackWeaponHash,
           "A seated unarmed reading falls back to the remembered gun.");
    bestWeapon = second.fallbackWeaponHash;
    expect(resolve_passenger_firearm(player, unarmed, first.fallbackWeaponHash, true, true) == bestWeapon,
           "Best owned gun takes precedence over the remembered fallback.");
    vehicleWeapon = first.fallbackWeaponHash;
    expect(resolve_passenger_firearm(player, unarmed, second.fallbackWeaponHash, true, true) == vehicleWeapon &&
           resolve_passenger_firearm(player, second.fallbackWeaponHash, 0, true, true) == second.fallbackWeaponHash,
           "Current firearm, then vehicle firearm, take precedence.");
    const auto stickyBomb = joaat("WEAPON_STICKYBOMB");
    bestWeapon = vehicleWeapon = 51; // The mock weapon classified as a gun.
    const auto throwableFallback = resolve_passenger_firearm(player, stickyBomb, 51, true, true, true);
    PlayerShotOrigin origin{false, false};
    std::uint64_t lastShot = 0;
    fire_assisted_bullet(origin, player, throwableFallback, {8, 0, 0.5f}, lastShot, 1000, false, true, false);
    expect(!seated_firearm_fallback(stickyBomb) && !throwableFallback && shotOwners.empty() && !lastShot,
           "An explicitly equipped sticky bomb never selects a gun or dispatches a phantom shot.");
    bestWeapon = vehicleWeapon = equipped = 0;

    CloneSlot clone{};
    clone.actor = {94, 0};
    const auto grant = [&](std::uint32_t hash) {
        set_clone_weapon(clone, hash, 1000, true, true, false, false, false, false, false, true, false, false);
    };
    grant(first.loadoutHash);
    grant(second.loadoutHash);
    expect(clone.arsenal.size() == 2 && equipped == second.fallbackWeaponHash,
           "Granting B preserves A after the engine replaces the collection.");
    cycle_clone_weapon(clone, true, false, true, true, false, false, true, false, 1100);
    expect(activeMockCollection == first.loadoutHash && equipped == first.fallbackWeaponHash,
           "Driving cycle wraps to A and reloads A's collection.");
    cycle_clone_weapon(clone, true, false, true, true, false, false, true, false, 1200);
    expect(activeMockCollection == second.loadoutHash && equipped == second.fallbackWeaponHash,
           "Driving cycle reapplies B after A.");
    grant(unarmed);
    expect(equipped == unarmed && clone.arsenal.size() == 2, "Unarmed keeps the arsenal intact.");
    equipped = activeMockCollection = 0;
}

void test_vehicle_ammo() {
    const AmmoNatives natives{true, true, true, true, true};
    CloneSlot driver{};
    driver.actor = {94, 0};
    const Ref vehicle{95, 0};
    equipped = 51;
    stock = 3;
    triggerCalls = ammoWrites = reloadCalls = 0;
    debitTrigger = true;
    const auto fire = [&](std::uint64_t now) {
        fire_clone_weapon(driver, 51, {8, 0, 0.5f}, now, false, true, true, false,
                          true, false, natives, false, {}, vehicle);
        observe_clone_shot(driver, natives, false, now + 1);
    };
    fire(1000);
    fire(1300);
    expect(read_ammo(driver.actor, 51).total == 1 && triggerCalls == 2 && shotOwners.size() == 2 && !ammoWrites,
           "Two finite driver volleys spend two rounds through native trigger debits and the HUD stock reader.");
    fire(1600);
    fire(2000);
    expect(reloadCalls == 1 && stock == 1 && triggerCalls == 2,
           "Driver firing pauses at clip capacity and does not spend a round while reloading.");
    fire(3400);
    fire(3700);
    expect(read_ammo(driver.actor, 51).total == 0 && triggerCalls == 3 && shotOwners.size() == 3,
           "The last vehicle round fires exactly once and empty ammo blocks later requests.");
    debitTrigger = false;
    equipped = stock = 0;
    shotOwners.clear();
}

void test_parked_car_locks() {
    expect(prefer_protagonist_vehicle(100.0f, std::nullopt) &&
           prefer_protagonist_vehicle(64.0f, 9.1f) &&
           !prefer_protagonist_vehicle(64.0f, 9.0f) &&
           !prefer_protagonist_vehicle(100.1f, std::nullopt),
           "Prefer the shared car within 10 meters unless another car is within 3 meters.");
    for (int status : {0, 1, 2, 3, 7, 10}) {
        const auto parked = vehicle_entry_lock_actions(status, kDriverSeat, false);
        const auto carjack = vehicle_entry_lock_actions(status, kDriverSeat, true);
        const auto passenger = vehicle_entry_lock_actions(status, 0, false);
        const bool locked = status != 0 && status != 1;
        expect(parked.unlock == locked && carjack.unlock == locked && passenger.unlock == locked,
               "A clone can unlock any locked car from either seat.");
        expect(parked.breakWindow == (status == 2 || status == 7) && !carjack.breakWindow && !passenger.breakWindow,
               "Only locked, parked driver entry should break the front-left window.");
    }
}

void test_main_menu_layout() {
    using namespace shvi::ui;
    using coop_menu::Operation;
    const std::array<const char*, 17> labels{
        "P1", "P2", "P3", "P4", "Reunite team", "Dynamic camera", "Health Bars", "Ammo Display",
        "Phone (Dynamic Cam)", "Weapons & pickups", "Friendly Fire", "Infinite Ammo", "P2-P4 Revive",
        "P2-P4 Classic Walk", "Appearance borrowing", "Testing", "Menu shortcut"};
    for (int clones = 0; clones <= 3; ++clones) {
        coop_menu::View view{};
        view.hasClones = clones != 0;
        view.cameraAvailable = clones != 0;
        for (int i = 0; i < clones; ++i) view.clones[i].state = coop_menu::SlotState::Active;
        coop_menu::Menu menu;
        menu.Update(view);
        menu.Handle(Action::Open);
        const int total = clones ? 17 : 15;
        auto checkPosition = [&](int n) {
            const auto layout = menu.Layout();
            const auto count = std::to_string(n) + " / " + std::to_string(total);
            expect(std::any_of(layout.begin(), layout.end(), [&](const auto& cmd) { return cmd.text == count; }),
                   "Root counter must track selectable rows only.");
            constexpr const char* headings[]{"P L A Y E R S", "D I S P L A Y", "G A M E P L A Y", "A D V A N C E D"};
            constexpr int starts[]{0, 5, 9, 14};
            int captions = 0, segments = 0, individual = 0;
            bool footer = false;
            for (const auto& cmd : layout) {
                if (cmd.kind == DrawCmd::Text && cmd.scale == 0.22f) {
                    expect(captions < 4 && cmd.text == headings[captions] && cmd.color.a < 255 &&
                           segments == 2 * captions + 1, "Each muted heading belongs between two line segments.");
                    ++captions;
                }
                if (cmd.kind != DrawCmd::Rect) continue;
                if (cmd.color == Color{255, 255, 255, 26} && std::abs(cmd.y - 0.694f) < 0.00001f) footer = true;
                if (cmd.color == Color{255, 255, 255, 19}) {
                    expect(cmd.h == 0.0012f, "Individual dividers retain their original thickness.");
                    ++individual;
                }
                if (cmd.color != Color{255, 255, 255, 76}) continue;
                const int group = segments / 2;
                expect(group < 4 && cmd.w > 0 && std::abs(cmd.h - 0.0018f) < 0.000001f &&
                       std::abs(cmd.y + cmd.h / 2 - (0.180f + starts[group] * (.444f / 17) + group * 0.018f)) < 0.00001f,
                       "Split dividers must precede the correct rows.");
                ++segments;
            }
            expect(individual >= 11 && individual <= 13, "Only selection may hide individual dividers.");
            expect(captions == 4 && segments == 8 && footer, "Headings must fit inside the original list height.");
        };
        if (clones) {
            const auto layout = menu.Layout();
            auto it = layout.begin();
            for (const auto label : labels) {
                it = std::find_if(it, layout.end(), [&](const auto& cmd) { return cmd.text == label; });
                expect(it != layout.end(), "Root labels must appear in the expected order.");
                if (it == layout.end()) return;
                ++it;
            }
        }
        KeyMap keys;
        menu.Handle(keys.Map(vk::Up));
        checkPosition(total);
        menu.Handle(keys.Map(vk::Down));
        int position = 0;
        for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
            if (!clones && (i == 4 || i == 5)) continue;
            checkPosition(++position);
            const auto command = menu.Handle(keys.Map(vk::Return));
            if (i == 4 || i == 5 || i == 6 || i == 7 || i == 8 || i == 10 || i == 11 || i == 12 || i == 13 || i == 16) {
                const auto expected = i == 4 ? Operation::Reunite : i == 5 ? Operation::Camera :
                    i == 6 ? Operation::CycleHealthBars : i == 7 ? Operation::ToggleAmmoDisplay :
                    i == 8 ? Operation::CyclePhoneCamera : i == 10 ? Operation::ToggleFriendlyFire :
                    i == 11 ? Operation::ToggleInfiniteAmmo :
                    i == 12 ? Operation::ToggleCloneRevive :
                    i == 13 ? Operation::ToggleClassicWalk : Operation::CycleMenuShortcut;
                expect(command && command->operation == expected, "Root action must match the selected label.");
            } else {
                expect(!command && menu.IsOnTestingPage() == (i == 15), "Only Testing enables live control.");
                view.cameraSelected = !view.cameraSelected;
                menu.Update(view);
                const auto page = menu.Layout();
                expect(std::any_of(page.begin(), page.end(), [&](const auto& cmd) {
                    return cmd.text.find("  /  " + std::string(labels[i])) != std::string::npos;
                }), "The matching submenu must stay open after updating state.");
                menu.Handle(keys.Map(vk::Back));
                checkPosition(position);
            }
            menu.Handle(keys.Map(vk::Down));
        }
        checkPosition(1);
    }
}

void test_solo_camera_and_testing() {
    using shvi::ui::Action;
    coop_menu::View view{};
    view.cameraAvailable = true;
    view.testingEnabled = true;
    coop_menu::Menu solo;
    solo.Update(view);
    solo.Handle(Action::Open);
    for (int i = 0; i < 4; ++i) solo.Handle(Action::Down);
    const auto camera = solo.Handle(Action::Select);
    expect(camera && camera->operation == coop_menu::Operation::Camera, "Solo camera must be selectable.");
    CoopCamera cam{};
    cam.supported = true;
    cam.set_selected(true);
    cam.enable({Vec3{1, 2, 3}}, Vec3{1, -5, 7}, 56, false, {});
    cam.update_clone_session(false, true);
    cam.update_clone_session(true, false);
    expect(cam.selected && cam.active && cam.hasPose, "Preserve solo camera after the last clone leaves.");

    coop_menu::Menu menu;
    view.hasClones = view.testingAvailable = true;
    view.clones[1].state = coop_menu::SlotState::Active;
    menu.Update(view);
    menu.Handle(Action::Open);
    for (int i = 0; i < 15; ++i) menu.Handle(Action::Down);
    menu.Handle(Action::Select);
    menu.Handle(Action::Down);
    const auto control = menu.Handle(Action::Select);
    expect(control && control->operation == coop_menu::Operation::SetTestingTarget && control->slot == 2,
           "Testing must offer an active clone without a dedicated device.");
    const auto items = menu.Layout();
    expect(std::any_of(items.begin(), items.end(), [](const auto& item) {
        return item.text == "Control P3";
    }), "A lone second clone must still be labelled P3.");
    std::vector<CloneSlot> reordered(3);
    reordered[0].slotId = 2;
    reordered[1].slotId = 0;
    reordered[2].slotId = 1;
    std::size_t target = 0;
    for (std::size_t n = 1; n <= 3; ++n) {
        target = next_demo_target(target, reordered);
        expect(target == n && coop_menu::slot_tag(target - 1) == "P" + std::to_string(n + 1),
               "Cycling after revival must use slot numbers, regardless of actor order.");
    }
    expect(std::string(coop_menu::kPlayerTags.at(next_demo_target(target, reordered))) == "P1",
           "Cycling after P4 must return to the protagonist.");
}

void test_friendly_fire_menu() {
    using shvi::ui::Action;
    coop_menu::Menu menu;
    coop_menu::View view{};
    view.hasClones = true;
    view.cameraAvailable = true;
    menu.Update(view);
    menu.Handle(Action::Open);
    for (int i = 0; i < 10; ++i) menu.Handle(Action::Down);
    const auto shows = [&](std::string_view text) {
        const auto layout = menu.Layout();
        return std::any_of(layout.begin(), layout.end(), [text](const auto& cmd) { return cmd.text == text; });
    };
    expect(shows("Friendly Fire") && shows("OFF"), "The main menu must show Friendly Fire OFF by default.");
    shvi::ui::InputQueue keyboard(shvi::ui::KeyMap{{}});
    shvi::ui::InputQueue::OnKey(shvi::ui::vk::Return, 1, &keyboard);
    const auto keyCommand = menu.Handle(keyboard.Pop());
    expect(keyCommand && keyCommand->operation == coop_menu::Operation::ToggleFriendlyFire,
           "Keyboard Enter must select the Friendly Fire toggle.");
    view.friendlyFireEnabled = true;
    menu.Update(view);
    expect(shows("ON"), "The Friendly Fire tag must update without reopening the menu.");
    GamepadMenuPoller poller;
    XInputState pads[4]{};
    const bool connected[4]{true, false, false, false};
    WinMmPadInfo joy[kMaxWinMmPads]{};
    pads[0].Gamepad.wButtons = kXInputA;
    const auto event = poller.poll(pads, connected, joy, 1000);
    const auto padCommand = menu.Handle(event.select ? Action::Select : Action::None);
    expect(padCommand && padCommand->operation == coop_menu::Operation::ToggleFriendlyFire,
           "Controller A must select the same Friendly Fire toggle after refreshing the menu.");
}

void test_ammo() {
    const AmmoNatives natives{true, true, true, true, true, false, true, true};
    const Ref player{1, 1};
    std::vector<CloneSlot> clones(1);
    auto& c = clones.front();
    c.actor = {2, 2};
    c.slotId = 2;
    PlayerIndicators hud;
    shvi::ui::DrawList draw;
    auto render = [&](bool infinite = false, bool dead = false) {
        hud.refresh(player, false, clones, {}, false, .016f);
        hud.sample_ammo(51, dead, infinite, natives, true, false, true, 2000);
        draw.clear();
        append_health_hud(draw, hud, false);
    };
    equipped = 51;
    stock = 0;
    render();
    expect(draw.size() == 6 && draw.back().text == "OUT OF AMMO" && draw.back().color.g < 100 &&
           draw[4].text == "P4", "Ammo-only HUD uses stable slots and red for native zero.");
    failAmmoRead = true;
    render();
    expect(draw.empty(), "Failed dispatch cannot report an empty inventory.");
    failAmmoRead = false;
    stock = 9;
    reloading = true;
    render();
    expect(draw.back().text == "RELOAD 9", "A reload with stock is distinct from exhaustion.");
    reloading = false;
    equipped = joaat("WEAPON_UNARMED");
    render();
    expect(draw.back().text == "UNARMED", "Weapon changes discard old ammo.");
    equipped = 51;
    ammoReads = 0;
    render(true);
    expect(hud.slots[3].unlimited && !hud.slots[0].unlimited && draw[2].text == "9" &&
           ammoReads == 1 && draw.size() > 6, "Infinity glyph belongs to clones only.");
    render(false, true);
    expect(draw.size() == 3 && draw.back().text == "9", "Dead protagonist has no stale ammo.");
    ammoReads = 0;
    hud.refresh(player, false, clones, {}, false, .016f);
    draw.clear();
    append_health_hud(draw, hud, false);
    expect(draw.empty() && !ammoReads, "Both displays disabled skip reads and clear the previous row.");
    auto fire = [&](int time, bool infinite) {
        fire_clone_weapon(c, 51, {}, time, false, true, true, false, false, true, natives, infinite);
    };
    shotOwners.clear();
    ammoWrites = triggerCalls = 0;
    stock = 300;
    debitTrigger = true;
    fire(1000, false);
    expect(stock == 299 && triggerCalls == 1 && shotOwners.empty() && c.pendingShot.immediate == 299,
           "Finite mode uses just the clone trigger and reads its actual debit.");
    observe_clone_shot(c, natives, false, 1005);
    observe_clone_shot(c, natives, false, 1007);
    expect(shotOwners.size() == 1 && same(shotOwners.front(), c.actor), "One confirmed ray from P4 only.");
    fire(1010, false);
    expect(stock == 299 && !ammoWrites && triggerCalls == 1, "Held input cannot charge a second time.");
    debitTrigger = false;
    fire(1300, false);
    expect(stock == 299 && c.pendingShot.immediate == 299, "Dispatch alone cannot prove a shot.");
    observe_clone_shot(c, natives, false, 1310);
    observe_clone_shot(c, natives, false, 1320);
    expect(c.pendingShot.type && shotOwners.size() == 1, "An unchanged tick is not a hit.");
    --stock; // the mock engine posts the actual inventory change a frame later
    observe_clone_shot(c, natives, false, 1340);
    render();
    expect(draw.back().text == "298" && !ammoWrites, "Delayed debit is never duplicated.");
    fire(1600, false);
    observe_clone_shot(c, natives, false, 1851);
    expect(shotOwners.size() == 2 && stock == 298 && !ammoWrites, "A rejected trigger must not cost ammunition.");
    failTrigger = true;
    fire(1900, false);
    failTrigger = false;
    expect(!c.pendingShot.type && shotOwners.size() == 2 && !ammoWrites,
           "A dispatch error cannot fall back to an extra ray or spend inventory.");
    reloading = true;
    fire(2200, false);
    reloading = false;
    failAmmoRead = true;
    fire(2500, false);
    failAmmoRead = false;
    stock = 0;
    fire(2800, false);
    expect(triggerCalls == 4, "No finite trigger while reloading, on unreadable stock or at zero.");
    stock = 1;
    debitTrigger = true;
    fire(3100, false);
    observe_clone_shot(c, natives, false, c.lastShotMs + 16);
    fire(3400, false);
    expect(shotOwners.size() == 3 && stock == 0 && triggerCalls == 5 && !ammoWrites, "Pickup permits exactly one last round.");
    debitTrigger = false;
    fire(3700, true);
    observe_clone_shot(c, natives, true, c.lastShotMs + 16);
    expect(shotOwners.size() == 4 && !stock && !ammoWrites, "Infinite mode fires at zero without a grant.");
    stock = 5;
    debitRay = true;
    fire(4000, true);
    observe_clone_shot(c, natives, true, c.lastShotMs + 16);
    expect(stock == 5 && ammoWrites == 1 && same(ammoOwner, c.actor), "Only restore the clone debit.");
    fire(4300, true);
    expect(shotOwners.size() == 5 && c.reloadUntilMs > 4300, "Unlimited reserve preserves reloads.");
    debitRay = false;
    fire(6400, true);
    --stock;
    observe_clone_shot(c, natives, true, c.lastShotMs + 16);
    expect(stock == 5 && ammoWrites == 2, "A delayed clone debit is restored once.");
    fire(6700, true);
    stock = 8;
    observe_clone_shot(c, natives, true, c.lastShotMs + 16);
    expect(stock == 8 && ammoWrites == 2, "Preserve pickups across observation.");
    debitTrigger = true;
    fire(7000, false);
    observe_clone_shot(c, natives, false, c.lastShotMs + 16);
    expect(stock == 7 && ammoWrites == 2, "Live OFF stops restoration immediately.");
    const Ref target{8, 2};
    auto aimed = [&](int time) {
        fire_clone_weapon(c, 51, {10, 2, 1}, time, false, true, true, false, true, true, natives, false, target);
    };
    const auto rays = shotOwners.size();
    aimed(7300);
    targetHit = true;
    observe_clone_shot(c, natives, false, 7320);
    expect(shotOwners.size() == rays && stock == 6, "Newly attributed native hit suppresses extra damage.");
    aimed(7600);
    targetHealth = 80;
    observe_clone_shot(c, natives, false, 7620);
    expect(shotOwners.size() == rays && stock == 5, "Repeated native damage must not stack with a ray.");
    aimed(7900);
    observe_clone_shot(c, natives, false, 7920);
    expect(shotOwners.size() == rays + 1 && stock == 4, "Old attribution cannot suppress fresh assisted damage.");
    targetHit = false;
    targetHealth = 100;
    debitRay = true;
    fire(8200, false);
    observe_clone_shot(c, natives, false, 8220);
    expect(stock == 3 && ammoWrites == 3 && same(ammoOwner, c.actor), "Restore only a second synchronous debit.");
    debitRay = false;
    debitTrigger = false;
    fire(8500, false);
    stock = 9;
    observe_clone_shot(c, natives, false, 8510);
    expect(!c.pendingShot.type && shotOwners.size() == rays + 2 && stock == 9, "Pickup cancels ambiguous debit.");
    clones.clear();
    render();
    expect(draw.empty(), "Last removal clears ammo too.");
    clones.emplace_back();
    clones.front().slotId = 2;
    clones.front().actor = {3, 3};
    stock = 17;
    render();
    expect(draw.back().text == "17", "A reused slot reads the new actor after a pickup or respawn.");
    stock = 4;
    render();
    expect(draw.back().text == "4", "An external stock change must be visible on the next frame.");
    equipped = 0;
    shotOwners.clear();
}

void test_health_bars() {
    using namespace coop_health;
    using shvi::ui::Action;
    const auto dir = std::filesystem::current_path() / ("health-regression-" + std::to_string(now_ms()));
    expect(std::filesystem::create_directory(dir), "Create isolated health preferences.");
    const auto path = dir / "coop.ini";
    expect(coop_menu::View{}.ammoDisplay && !coop_menu::View{}.infiniteAmmo, "Default ammo settings.");
    expect(load_health_bars(path) == Mode::Both, "Missing config defaults to Both.");
    std::ofstream(path) << "friendly_fire = on\nclone_revive = auto\n";
    expect(save_coop_setting(path, "classic_walk", "on") && coop_setting_is(path, "classic_walk", "on") &&
           save_coop_setting(path, "classic_walk", "off") && coop_setting_is(path, "classic_walk", "off"),
           "Classic Walk setting round-trips.");
    expect(save_coop_setting(path, "ammo_display", "off") && save_coop_setting(path, "infinite_ammo", "on") &&
           coop_setting_is(path, "ammo_display", "off") && coop_setting_is(path, "infinite_ammo", "on"),
           "Both ammo preferences round-trip in a legacy file.");
    expect(load_health_bars(path) == Mode::Both && parse("bogus") == Mode::Both, "Legacy and invalid default to Both.");

    coop_menu::Menu menu;
    coop_menu::View view{};
    view.hasClones = view.cameraAvailable = true;
    menu.Update(view);
    menu.Handle(Action::Open);
    for (int i = 0; i < 6; ++i) menu.Handle(Action::Down);
    PlayerIndicators players;
    std::vector<CloneSlot> clones(1);
    clones[0].actor = {4, 8};
    clones[0].slotId = 2;
    const Ref player{1, 7};
    shvi::ui::InputQueue keyboard(shvi::ui::KeyMap{{}});
    GamepadMenuPoller poller;
    XInputState pads[4]{};
    const bool connected[4]{true};
    WinMmPadInfo joy[kMaxWinMmPads]{};
    int tick = 1000;
    for (const auto mode : {Mode::Both, Mode::Off, Mode::Hud, Mode::Overhead}) {
        const auto index = static_cast<unsigned>(mode);
        const auto layout = menu.Layout();
        const auto shows = [&](std::string_view text) {
            return std::any_of(layout.begin(), layout.end(), [&](const auto& cmd) { return cmd.text == text; });
        };
        expect(view.healthBars == mode && shows("Health Bars") && shows(labels[index]), "Live menu mode.");
        expect(save_coop_setting(path, "health_bars", keys[index]) && load_health_bars(path) == mode &&
               coop_setting_is(path, "friendly_fire", "on") && coop_setting_is(path, "clone_revive", "auto"),
               "All modes round-trip alongside gameplay settings.");
        healthReads = maxReads = 0;
        players.refresh(player, false, clones, {true}, mode != Mode::Off, .033f);
        expect(healthReads == (mode == Mode::Off ? 0 : 2) && maxReads == healthReads, "One pair per actor or none.");
        shvi::ui::DrawList draw;
        if (hud(mode)) append_health_hud(draw, players);
        if (mode == Mode::Hud || mode == Mode::Both) {
            expect(draw.size() == 10 && draw[1].text == "P1" && draw[4].text == "50%" &&
                   draw[6].text == "P4" && draw[9].text == "25%", "Compact HUD uses permanent slots and real maxima.");
        } else expect(draw.empty(), "No HUD in Overhead or OFF.");
        draw.clear();
        const auto& slot = players.slots[3];
        expect(slot.inVehicle && same(slot.actor, clones[0].actor), "Vehicle state follows the actor.");
        append_badge(draw, .5f, .5f, kPlayerColors[3], "P4", slot.gauge, mode);
        const bool bar = mode == Mode::Both || mode == Mode::Overhead;
        expect(draw.size() == (bar ? 7 : 4) && draw.back().text == "P4", "Only overhead modes extend the open-menu tag.");
        if (bar) expect(draw[3].y > draw[0].y + draw[0].h && draw[4].w == draw[3].w * .25f, "Fill below badge.");
        expect(healthReads == (mode == Mode::Off ? 0 : 2) && maxReads == healthReads, "Rendering never samples health.");

        pads[0].Gamepad.wButtons = index % 2 ? kXInputA : 0;
        const auto event = poller.poll(pads, connected, joy, tick += 300);
        if (!event.select) shvi::ui::InputQueue::OnKey(shvi::ui::vk::Return, 1, &keyboard);
        expect(event.select == (index % 2 == 1), "Controller selects alternating modes.");
        const auto command = menu.Handle(event.select ? Action::Select : keyboard.Pop());
        expect(command && command->operation == coop_menu::Operation::CycleHealthBars, "Select cycles without closing.");
        view.healthBars = next(mode);
        menu.Update(view);
    }
    expect(view.healthBars == Mode::Both, "A full cycle returns to Both.");
    std::filesystem::remove(path);
    std::filesystem::remove(dir);
    for (int i = 0; i < 20; ++i) {
        removals.clear();
        players.refresh(player, false, clones, {}, true, .033f);
        expect(players.slots[3].gauge.fill == .25f, "Recreated slot starts at current health.");
        removals.emplace_back(clones[0], Cleanup::Remove, 0);
        players.refresh(player, false, clones, {}, true, .033f);
        expect(!valid(players.slots[0].actor) && !valid(players.slots[3].actor), "Last removal hides P1 too.");
    }
    clones.resize(3);
    removals.clear();
    clones[1].actor = {2, 9};
    clones[1].slotId = 0;
    clones[2].actor = {3, 10};
    clones[2].slotId = 1;
    const std::vector<bool> vehicles{false, true, false};
    shvi::ui::DrawList frame;
    frame.reserve(64);
    const auto capacity = frame.capacity();
    const auto start = std::chrono::steady_clock::now();
    healthReads = maxReads = 0;
    constexpr int frames = 10000;
    for (int n = 0; n < frames; ++n) {
        players.refresh(player, false, clones, vehicles, true, .033f);
        frame.clear();
        append_health_hud(frame, players);
        for (std::size_t i = 0; i < players.slots.size(); ++i) {
            const auto& slot = players.slots[i];
            append_badge(frame, .2f * (i + 1), .5f, kPlayerColors[i], coop_menu::kPlayerTags[i],
                         slot.gauge, Mode::Both);
        }
    }
    const auto elapsed = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start);
    std::printf("Four players, Both (mock natives, CPU only): %.2f us/frame over %d frames\n",
                elapsed.count() / frames, frames);
    expect(healthReads == 4 * frames && maxReads == healthReads && frame.size() == 48 &&
           frame.capacity() == capacity, "Four players share samples and reuse the draw buffer.");
    expect(frame[6].text == "P2" && frame[11].text == "P3" && frame[16].text == "P4" &&
           players.slots[1].inVehicle, "Creation order and vehicles cannot reorder the HUD.");
    struct Size { int w, h; };
    for (auto size : {Size{1280, 720}, Size{1920, 1080}, Size{3440, 1440}, Size{1024, 768}, Size{3840, 2160}}) {
        for (std::size_t i = 0; i < frame.size(); ++i) {
            const auto& cmd = frame[i];
            expect(std::floor(cmd.x * size.w) >= 0 && std::ceil((cmd.x + cmd.w) * size.w) <= size.w &&
                   std::floor(cmd.y * size.h) >= 0 && std::ceil((cmd.y + cmd.h) * size.h) <= size.h,
                   "Draw geometry fits the viewport.");
            if (i < 20) {
                expect(cmd.x >= .83f && cmd.x + cmd.w <= .971f && cmd.y >= .27f && cmd.y + cmd.h < .40f,
                       "HUD stays in the right margin below the counters and clears the center and menu.");
            }
            if (cmd.kind == shvi::ui::DrawCmd::Rect)
                expect(cmd.h * size.h >= 1, "Rectangles remain visible at low resolutions.");
        }
    }
    Gauge gauge;
    gauge.update(200, 200, .033f, true);
    gauge.update(50, 200, .033f, false);
    expect(gauge.fraction == .25f && gauge.fill > .25f && gauge.fill < .7f, "Smooth damage with immediate percentage.");
    gauge.update(200, 200, .033f, false);
    expect(gauge.fill > .7f && gauge.fill < 1.f, "Smooth healing.");
    gauge.update(-1, 200, .033f, false);
    expect(gauge.fill == 0, "Dead health clamps immediately.");
    gauge.update(80, 200, .033f, false);
    expect(gauge.fill == .4f, "Revival resets interpolation.");
    gauge.update(80, 100, .033f, false);
    expect(gauge.fill == .8f, "New maximum resets interpolation.");
    gauge.update(500, 100, .033f, true);
    expect(gauge.fill == 1, "Replacement clamps over-heal.");
    gauge.update(100, 0, .033f, false);
    expect(!gauge.maximum && !gauge.fill, "Invalid maximum suppresses stale health.");
    expect(health_color(0).g < health_color(.5f).g && health_color(1).r < health_color(.5f).r,
           "Red through yellow to green.");
}

void test_protagonist_input() {
    using coop_input::Route;
    expect(protagonist_route(InputDevice::Pad0, true, true, false) == Route::Legacy,
           "Solo automatic play must leave keyboard and controller routing to the host.");
    for (const int key : std::array<int, 4>{shvi::ui::vk::Return, kVkEscape, shvi::ui::vk::Left, kVkW}) {
        expect(keyboard_gameplay_active([key](int vk) { return vk == key; }),
               "Game menu and movement keys must be able to take over from an idle controller.");
    }
    expect(!keyboard_gameplay_active([](int vk) { return vk == kVkCtrl || vk == kVkW; }),
           "Co-op shortcuts must not switch the protagonist to the keyboard.");
    const auto controller = protagonist_route(InputDevice::Pad1, false, true, false);
    expect(controller != Route::Keyboard && controller != Route::Muted && controller != Route::Legacy,
           "Explicit controller selection must still route to the selected controller.");
    expect(protagonist_route(InputDevice::Pad1, false, true, true) == Route::Keyboard,
           "An unused keyboard must be available even with a controller assigned to the protagonist.");
    expect(protagonist_route(InputDevice::Pad1, false, false, true) == controller &&
           protagonist_route(InputDevice::Keyboard, false, false, true) == Route::Muted,
           "An active clone's keyboard must never also feed the protagonist.");
    expect(protagonist_route(InputDevice::Pad1, false, true, true) == Route::Keyboard,
           "The protagonist must regain keyboard input when the keyboard clone is gone.");

    using D = InputDevice;
    std::vector<CloneSlot> team(kMaxClones);
    for (std::size_t i = 0; i < team.size(); ++i) team[i].slotId = i;
    for (const int key : {kVkW, kVkRButton, kVkLButton, int('Q'), int('E')}) {
        const bool active = keyboard_gameplay_active([key](int vk) { return vk == key; });
        expect(active, "Exercise a key or mouse button that could otherwise activate P1.");
        for (auto& owner : team) {
            owner.device = D::Keyboard;
            const bool free = !device_in_use(team, D::Keyboard);
            expect(protagonist_route(D::Pad0, false, free, active) == Route::Controller1 &&
                   protagonist_gameplay_device(D::Pad0, free, active) == D::Pad0 &&
                   protagonist_gameplay_device(D::Keyboard, free, active) == D::None,
                   "A clone taking the keyboard must immediately exclude native and custom P1 input.");
            for (const auto& c : team)
                expect((clone_gameplay_device(c, 0, D::Pad0) == D::Keyboard) == (&c == &owner),
                       "Only the permanently assigned clone may read the keyboard and mouse.");
            owner.device = D::None;
        }
        for (std::size_t target : {1u, 2u, 3u, 0u}) {
            expect(protagonist_route(D::Keyboard, false, true, active, target != 0) ==
                   (target ? Route::Muted : Route::Keyboard), "Testing must mute P1 until control returns.");
            for (const auto& c : team)
                expect((clone_gameplay_device(c, target, D::Keyboard) == D::Keyboard) == (target == c.slotId + 1) &&
                       c.device == D::None, "Testing transfers only the main device without saving it.");
        }
    }
}

void test_clone_removal() {
    RemovalMock engine;
    removalMock = &engine;
    const RemovalSupport cap{true,true,true,true,true,true,true,true,false,true,true,true,true};
    CloneSlot clone{};
    clone.actor = engine.actor;
    clone.wasInVeh = clone.wasMoving = clone.wasAiming = true;
    Removal r(clone, Cleanup::Remove, 0);
    auto poll = [&](std::uint64_t now) { return poll_removal(r, engine.protagonist, cap, now); };
    auto missing = cap;
    missing.context = false;
    expect(!poll_removal(r, engine.protagonist, missing, 0) && !engine.deleteCalls, "Missing bridge must fail closed.");
    engine.validContext = false;
    expect(!poll(1) && !engine.deleteCalls && !engine.claimed, "No deletion outside a mission context.");
    engine.validContext = engine.alreadyOwned = true;
    expect(poll(16) && engine.deleteCalls == 1 && !engine.claimed && !engine.exists,
           "Consume the next eligible tick without waiting 100 ms.");
    expect(poll(17) && engine.deleteCalls == 1, "Already absent requires no additional writes.");

    engine = {};
    engine.refusesRemoval = true;
    r = Removal(clone, Cleanup::Replace, 0);
    expect(!poll(0) && !poll(249) && engine.deleteCalls == 1 && same(r.actor, engine.actor),
           "Pointer clearing cannot confirm deletion or destroy the original reference.");
    expect(!poll(250) && engine.claims == 1 && !poll(749) && engine.deleteCalls == 2,
           "One non-transferring claim and bounded backoff after refusal.");
    expect(!poll(750) && !poll(4999) && !r.removalFailed && !poll(5000) && r.removalFailed,
           "Timeout must preserve the full five seconds.");
    const int writes = engine.deleteCalls;
    expect(!poll(6500) && engine.deleteCalls == writes && engine.clearTasks == 1 && engine.keepOff == 1,
           "Failed removal must stop writes and avoid repeatedly interrupting tasks.");
    removals.push_back(r);
    expect(detaching(engine.actor) && !detaching(engine.protagonist) &&
           !is_combat_candidate(engine.actor, {}, engine.protagonist, {}, true, true) &&
           find_active_clone(removals, 0) != removals.end(), "Failed replacement reserves its slot and excludes world targets.");
    removals.clear();
    r.start(7000);
    expect(!poll(7000) && !poll(12000) && r.removalFailed, "A second refusal remains recoverable.");
    r.start(13000);
    engine.refusesRemoval = false;
    expect(poll(13000) && engine.claims == 1 && engine.clearTasks == 1, "Retries reuse identity and preparation.");
    engine = {};
    engine.mission = true;
    r = Removal(clone, Cleanup::Remove, 100);
    expect(!poll(100) && !poll(340) && !engine.claims && !engine.deleteCalls && r.ownerMisses == 2,
           "An unrelated mission context must not mutate an actor or trigger backoff.");
    engine.alreadyOwned = engine.refusesRemoval = true;
    expect(!poll(350) && engine.deleteCalls == 1, "The first matching mission owner can request deletion.");
    engine.exists = false;
    engine.failExistence = true;
    expect(!poll(351) && r.faults == 1, "A zero result from a failed dispatch must not confirm deletion.");
    engine.failExistence = false;
    expect(poll(352) && engine.deleteCalls == 1, "Delayed disappearance is observed during backoff.");

    engine = {};
    clone.usesNpcAppearance = true;
    clone.npcRelationship = 5;
    clone.npcDefaultRelationship = 8;
    clone.npcBlockedEvents = true;
    engine.mission = engine.refusesRemoval = true;
    r = Removal(clone, Cleanup::Reset, 0);
    expect(!poll(0) && !engine.returns, "Do not release an NPC in a foreign mission context.");
    engine.alreadyOwned = true;
    expect(!poll(1) && engine.returns == 1 && engine.exists && same(r.actor, engine.actor) &&
           engine.group == 5 && engine.defaultGroup == 8 && engine.blocked == 1 && engine.ambient == 1 &&
           engine.keepOff == 1 && !engine.claims && !engine.deleteCalls, "Return a borrowed NPC with its saved AI and groups.");
    expect(!poll(5000) && r.removalFailed, "An NPC still on mission cannot free the slot.");
    engine.mission = false;
    expect(poll(6000) && engine.exists && engine.returns == 1 && !engine.deleteCalls,
           "Late NPC release is confirmed without deleting the NPC.");
    clone.usesNpcAppearance = false;
    clone.persChar = engine.persistent;
    r = Removal(clone, Cleanup::Replace, 0);
    expect(!poll(0) && !engine.despawnCalls, "A changed persistent mapping must not despawn another actor.");
    engine.persistentActor = engine.actor;
    expect(!poll(10) && engine.despawnCalls == 1, "Keep a rejected persistent despawn pending.");
    engine.refusesRemoval = false;
    expect(poll(260) && engine.despawnCalls == 2 && !engine.deleteCalls, "Only use mapped persistent despawn.");
    engine = {};
    clone = {};
    clone.actor = engine.protagonist;
    r = Removal(clone, Cleanup::Remove, 0);
    expect(!poll_removal(r, engine.actor, cap, 0) && !engine.deleteCalls, "Protect the live protagonist.");
    PlayerAimPose pose;
    pose.update(true, 42);
    ProtagonistCombatState combat{};
    combat.wasAiming = true;
    combat.aimLock = engine.actor;
    PassengerEntry passenger;
    passenger.nearest = {22, 41};
    passenger.checkAgainMs = 123;
    passenger.redirect(true);
    PlayerIndicators indicators{};
    indicators.slots[0].actor = engine.protagonist;
    indicators.slots[1].actor = engine.actor;
    shvi::ui::DrawList marks(2);
    CoopCamera camera{};
    camera.supported = true;
    camera.update_clone_session(false, true);
    camera.resume();
    const auto releases = cameraReleases;
    set_demo_target(1);
    restore_solo(engine.protagonist, true, pose, combat, passenger, camera, indicators, marks);
    expect(!pose.active && !combat.wasAiming && !valid(combat.aimLock) && !g_demoTarget &&
           !passenger.redirecting && !valid(passenger.nearest) && !passenger.checkAgainMs &&
           !camera.active && !camera.selected && cameraReleases == releases + 1 &&
           !valid(indicators.slots[0].actor) && !valid(indicators.slots[1].actor) && marks.empty(),
           "Last detachment restores P1 aim, camera, controls, vehicle cache, tags and health HUD.");
    aimTransitions.clear();
    cameraReleases = releases;
    int freed = 0, created = 0;
    const auto advance = [&](std::uint64_t now) {
        advance_cleanup(removals.begin(), engine.protagonist, cap, now,
            [&](std::size_t slot) { expect(!cleaning(slot), "Release only after confirmation."); ++freed; },
            [&](std::size_t slot) { expect(!cleaning(slot), "Reset requires an empty slot."); ++created; return true; });
    };
    clone.actor = engine.actor;
    removals.emplace_back(clone, Cleanup::Replace, 0);
    advance(0);
    expect(cleaning(0) && !freed && !created, "A live predecessor blocks a second replacement.");
    engine.exists = false;
    advance(1);
    expect(!cleaning(0) && !freed && !created, "Retiring an appearance preserves the successor and device.");
    removals.emplace_back(clone, Cleanup::Reset, 0);
    advance(2);
    expect(created == 1 && !freed && !cleaning(0), "Default appearance is queued exactly once.");
    engine.deleteCalls = 0;
    for (int cycle = 0; cycle < 32; ++cycle) {
        engine.exists = engine.alreadyOwned = true;
        ++engine.actor.hi;
        clone.actor = engine.actor;
        removals.emplace_back(clone, Cleanup::Remove, 0);
        advance(0);
        expect(!cleaning(0) && freed == cycle + 1 && !engine.exists, "Fresh actor releases one device.");
        expect(!detaching(clone.actor) && engine.deleteCalls == cycle + 1, "No stale references across generations.");
    }
    removalMock = nullptr;
}

void test_exclusive_driver_guard() {
    exclusiveDriverCalls.clear();
    missingEntity = {};
    failExclusiveDriver = false;

    const Ref carA{10, 1}, carB{10, 2}, p2{20, 1}, p3{20, 2};
    ExclusiveDriverGuard unsupported(false);
    unsupported.sync({{carA, p2}});
    unsupported.release_driver(p2);
    unsupported.release_all();
    expect(exclusiveDriverCalls.empty() && !unsupported.active_for(carA, p2),
           "Unsupported exclusive driver guard must not dispatch natives.");

    ExclusiveDriverGuard guard(true);
    guard.sync({{carA, p2}});
    expect(exclusiveDriverCalls.size() == 1 &&
           same(exclusiveDriverCalls[0].vehicle, carA) &&
           same(exclusiveDriverCalls[0].driver, p2) &&
           exclusiveDriverCalls[0].index == 0 &&
           guard.active_for(carA, p2),
           "Acquire exclusive driver once for a protected clone vehicle.");

    guard.sync({{carA, p2}});
    expect(exclusiveDriverCalls.size() == 1,
           "Steady-state sync must not spam SET_VEHICLE_EXCLUSIVE_DRIVER.");

    guard.sync({{carA, p3}, {carB, p2}});
    expect(exclusiveDriverCalls.size() == 3 &&
           same(exclusiveDriverCalls[1].vehicle, carA) && same(exclusiveDriverCalls[1].driver, p3) &&
           same(exclusiveDriverCalls[2].vehicle, carB) && same(exclusiveDriverCalls[2].driver, p2) &&
           guard.active_for(carA, p3) && guard.active_for(carB, p2),
           "Driver swap and second vehicle must update cleanly.");

    guard.release_driver(p3);
    expect(exclusiveDriverCalls.size() == 4 &&
           same(exclusiveDriverCalls[3].vehicle, carA) && !valid(exclusiveDriverCalls[3].driver) &&
           exclusiveDriverCalls[3].index == 0 &&
           !guard.active_for(carA, p3) && guard.active_for(carB, p2),
           "Releasing one departing driver must clear only its vehicle with Ref{}.");

    missingEntity = carB;
    guard.release_all();
    expect(exclusiveDriverCalls.size() == 4 && !guard.active_for(carB, p2),
           "Releasing a nonexistent vehicle must clear tracking without calling the native.");
    missingEntity = {};

    failExclusiveDriver = true;
    guard.sync({{carA, p2}});
    expect(exclusiveDriverCalls.size() == 5 && !guard.active_for(carA, p2),
           "Failed dispatch must not mark exclusive driver as active.");
    failExclusiveDriver = false;

    guard.sync({{carA, p2}});
    expect(guard.active_for(carA, p2), "Acquire must succeed once dispatch recovers.");
    guard.sync({});
    expect(exclusiveDriverCalls.size() == 7 &&
           same(exclusiveDriverCalls[6].vehicle, carA) && !valid(exclusiveDriverCalls[6].driver) &&
           !guard.active_for(carA, p2),
           "Empty desired set must release exclusive driver so no permanent vehicle state remains.");
    guard.sync({{carA, p2}});
    failExclusiveDriver = true;
    guard.release_driver(p2);
    expect(guard.active_for(carA, p2), "Failed release must stay tracked.");
    guard.sync({{carA, p3}});
    expect(guard.active_for(carA, p2) && !guard.active_for(carA, p3),
           "Failed replacement must retain the previous guard.");
    failExclusiveDriver = false;
    guard.release_all();
    expect(!guard.active_for(carA, p2) && !valid(exclusiveDriverCalls.back().driver),
           "Retry release once dispatch recovers.");

    // Passenger seat-hold retention after the clone driver steps out.
    const Ref p1{20, 0};
    std::vector<CloneSlot> team(2);
    team[0].actor = p2;
    team[1].actor = p3;
    guard.sync({{carA, p2}});
    expect(same(guard.driver_for(carA), p2) && !valid(guard.driver_for(carB)),
           "driver_for must report the current holder only for guarded vehicles.");

    std::vector<ExclusiveDriverGuard::Entry> desired;
    retain_passenger_driver_guard(true, carA, Ref{}, p1, team, 1000, guard, desired);
    expect(desired.size() == 1 && same(desired[0].vehicle, carA) && same(desired[0].driver, p2),
           "P1 seated as passenger must retain the departed driver's exclusive reservation.");

    std::array<std::uint64_t, 4> savedOccupants{};
    std::copy_n(occupants, savedOccupants.size(), savedOccupants.begin());
    const auto savedUnavailableSeat = unavailableSeat;
    const auto savedPassengerCount = passengers;
    passengers = 2;
    occupants[0] = 0;
    occupants[1] = p1.lo;
    occupants[2] = 0;
    unavailableSeat = kDriverSeat;
    expect(choose_vehicle_seat(carA, true, {}, p1, team, p2, 1000, false, guard.active_for(carA, p2)) == kDriverSeat,
           "The exiting P2 can reboard the guarded, empty driver seat while P1 stays in front.");
    expect(choose_vehicle_seat(carA, true, {carA, kDriverSeat}, p1, team, p2, 1000, false, true) == 1,
           "The returning driver still respects P1's voluntary driver-seat reservation.");
    occupants[0] = p1.lo;
    occupants[1] = 0;
    expect(choose_vehicle_seat(carA, true, {}, p1, team, p2, 1000, false, true) == kFrontPassengerSeat,
           "When P1 drives, even the former exclusive driver reboards a passenger seat.");
    std::copy(savedOccupants.begin(), savedOccupants.end(), occupants);
    unavailableSeat = savedUnavailableSeat;
    passengers = savedPassengerCount;

    // Unrelated vehicles without an active guard must remain untouched.
    desired.clear();
    retain_passenger_driver_guard(true, carB, Ref{}, p1, team, 1000, guard, desired);
    expect(desired.empty(), "Unrelated passenger vehicles must not acquire an exclusive driver.");

    // Another live clone boarding the vacant driver seat must receive the reservation seamlessly.
    team[1].targetVeh = carA;
    team[1].targetSeat = kDriverSeat;
    team[1].targetVehUntilMs = 5000;
    desired.clear();
    retain_passenger_driver_guard(true, carA, Ref{}, p1, team, 1000, guard, desired);
    expect(desired.size() == 1 && same(desired[0].vehicle, carA) && same(desired[0].driver, p3),
           "Another clone boarding the driver seat must supersede the departed driver's hold.");
    expect(guard.claim_driver(carA, p3) && same(guard.driver_for(carA), p3),
           "claim_driver must transfer exclusive ownership immediately without releasing first.");
    team[1].targetVeh = {};
    team[1].targetSeat = -2;
    team[1].targetVehUntilMs = 0;

    // Exiting as P1 or losing the held clone must stop retaining the reservation.
    desired.clear();
    retain_passenger_driver_guard(false, carA, Ref{}, p1, team, 1000, guard, desired);
    expect(desired.empty(), "Once P1 exits the vehicle, the departed driver's hold must end.");
    desired.clear();
    retain_passenger_driver_guard(true, carA, p1, p1, team, 1000, guard, desired);
    expect(desired.empty(), "If P1 is already driving, passenger retention must not apply.");
    team.pop_back(); // remove P3 (current holder)
    desired.clear();
    retain_passenger_driver_guard(true, carA, Ref{}, p1, team, 1000, guard, desired);
    expect(desired.empty(), "A dead or removed holder must not permanently lock the vehicle.");

    // Voluntary front-passenger shuffle: release_for_vehicle + input & rising-edge rules.
    guard.sync({{carA, p2}, {carB, p3}});
    failExclusiveDriver = true;
    expect(!guard.release_for_vehicle(carA) && guard.active_for(carA, p2),
           "Failed vehicle release must keep guard active so shuffle is not dispatched prematurely.");
    failExclusiveDriver = false;
    expect(guard.release_for_vehicle(carA) && !valid(guard.driver_for(carA)) && guard.active_for(carB, p3),
           "release_for_vehicle must release only the requested vehicle.");
    expect(guard.release_for_vehicle(carA),
           "release_for_vehicle on an unguarded vehicle must succeed as a no-op.");

    XInputState shufPads[4]{};
    bool shufConn[4]{true, false, false, false};
    WinMmPadInfo shufJoy[kMaxWinMmPads]{};
    expect(read_protagonist_accel(InputDevice::Keyboard, true, shufPads, shufConn, shufJoy, false, true) &&
           !read_protagonist_accel(InputDevice::Keyboard, true, shufPads, shufConn, shufJoy, true, true) &&
           !read_protagonist_accel(InputDevice::None, false, shufPads, shufConn, shufJoy, false, true),
           "Keyboard accelerate must respect Ctrl and keyboard ownership.");
    shufPads[0].Gamepad.bRightTrigger = 200;
    expect(read_protagonist_accel(InputDevice::Pad0, true, shufPads, shufConn, shufJoy, false, false),
           "Gamepad RT without LT must trigger voluntary shuffle.");
    shufPads[0].Gamepad.bLeftTrigger = 180;
    expect(!read_protagonist_accel(InputDevice::Pad0, true, shufPads, shufConn, shufJoy, false, false),
           "Aiming with LT+RT must not trigger voluntary shuffle.");
    shufJoy[0].connected = true;
    shufJoy[0].state.dwButtons = (1u << 7);
    expect(read_protagonist_accel(InputDevice::Joy0, true, shufPads, shufConn, shufJoy, false, false),
           "HID R2 without L2 must trigger voluntary shuffle.");
    shufJoy[0].state.dwButtons = (1u << 7) | (1u << 6);
    expect(!read_protagonist_accel(InputDevice::Joy0, true, shufPads, shufConn, shufJoy, false, false),
           "HID L2+R2 drive-by aim must not trigger voluntary shuffle.");

    bool prevAccel = false;
    expect(!should_shuffle_to_driver(true, false, true, prevAccel, 1000, 0),
           "Pressing accelerate while driver seat is occupied must not trigger shuffle.");
    expect(!should_shuffle_to_driver(true, true, true, prevAccel, 1050, 0),
           "Holding accelerate across driver exit must not accidentally trigger shuffle.");
    expect(!should_shuffle_to_driver(true, true, false, prevAccel, 1100, 0),
           "Releasing accelerate must arm the rising-edge detector.");
    expect(!should_shuffle_to_driver(false, true, true, prevAccel, 1150, 0),
           "Rear passengers must not shuffle to the driver seat.");
    should_shuffle_to_driver(true, true, false, prevAccel, 1200, 0);
    expect(should_shuffle_to_driver(true, true, true, prevAccel, 1250, 0),
           "Fresh accelerate press by front passenger with vacant driver seat must trigger shuffle.");
    should_shuffle_to_driver(true, true, false, prevAccel, 1300, 2650);
    expect(!should_shuffle_to_driver(true, true, true, prevAccel, 1500, 2650),
           "Cooldown must prevent repeated shuffle triggers mid-animation.");

    // Character swap planner and model/position override in clone_creation.
    const Ref pcChester{90, 1};
    const std::uint64_t chesterModel = 0x979140B54D3C357Bull;
    const std::uint64_t bareMale = 0x64C136F030398043ull;
    const auto defPlan = plan_character_swap(0u, kModelPlayerLucia, true, true, {}, false, 0);
    expect(defPlan && defPlan->mode == CharacterSwapMode::ModelSpawn &&
           defPlan->modelKey == kModelPlayerLucia && defPlan->fallbackModelKey == 0,
           "Default character swap must spawn a fresh clone matching P1's current protagonist model.");
    const auto luciaPlan = plan_character_swap(kPersCharPlayerLucia, kModelPlayerJason, true, true, pcChester, true, kModelPlayerLucia);
    expect(luciaPlan && luciaPlan->mode == CharacterSwapMode::ModelSpawn && luciaPlan->modelKey == kModelPlayerLucia,
           "Protagonist swaps (Jason/Lucia) must use direct 64-bit ModelSpawn even when perschar is busy.");
    const auto jasonPlan = plan_character_swap(kPersCharPlayerJason, kModelPlayerLucia, false, false, {}, false, kModelPlayerJason);
    expect(jasonPlan && jasonPlan->mode == CharacterSwapMode::ModelSpawn && jasonPlan->modelKey == kModelPlayerJason,
           "Jason swap must work via direct 64-bit ModelSpawn without perschar natives.");
    const auto chesterPers = plan_character_swap(0x89F3B0F2u, kModelPlayerLucia, true, true, pcChester, false, chesterModel);
    expect(chesterPers && chesterPers->mode == CharacterSwapMode::PersChar &&
           same(chesterPers->persChar, pcChester) && chesterPers->fallbackModelKey == chesterModel,
           "Available story characters must try async PersChar first and retain their ModelKey fallback.");
    const auto chesterBusy = plan_character_swap(0x89F3B0F2u, kModelPlayerLucia, true, true, pcChester, true, chesterModel);
    expect(chesterBusy && chesterBusy->mode == CharacterSwapMode::ModelSpawn && chesterBusy->modelKey == chesterModel,
           "Busy or unregistered story perschar must fall back immediately to a valid non-bare ModelKey.");
    const auto bareOnly = plan_character_swap(0x03114189u, kModelPlayerLucia, true, true, pcChester, true, bareMale);
    expect(!bareOnly, "Bare ambient body meshes must never be spawned directly via ModelSpawn.");
    const auto bareWithPers = plan_character_swap(0x03114189u, kModelPlayerLucia, true, true, pcChester, false, bareMale);
    expect(bareWithPers && bareWithPers->mode == CharacterSwapMode::PersChar && bareWithPers->fallbackModelKey == 0,
           "PersChar with a bare ambient model must use PersChar without a bare-body fallback.");
    expect(std::string(default_character_name_for_model(kModelPlayerLucia)) == "Lucia" &&
           std::string(default_character_name_for_model(kModelPlayerJason)) == "Jason" &&
           std::string(default_character_name_for_model(0x1234ull)) == "Default",
           "Default character label must match the active protagonist model.");
    const auto* jasonDef = find_story_skin_def(kPersCharPlayerJason);
    const auto* luciaDef = find_story_skin_def(kPersCharPlayerLucia);
    const auto* storyLuciaDef = find_story_skin_def(kPersCharStoryLucia);
    expect(jasonDef && jasonDef->fallbackModel == kModelPlayerJason &&
           luciaDef && luciaDef->fallbackModel == kModelPlayerLucia &&
           storyLuciaDef && storyLuciaDef->fallbackModel == kModelPlayerLucia,
           "Protagonist fallback model keys must map Jason to player_story000_01 and Lucia to player_story000_00.");

    std::array<std::uint64_t, 13> rawArgs{};
    rawArgs[0] = kModelPlayerJason;
    std::array<std::uint64_t, 13> capturedArgs{};
    auto captureCall = [&](std::uint32_t, std::uint32_t, const std::uint64_t* a, std::uint32_t n,
                           std::uint64_t*, std::uint32_t) -> int {
        std::copy_n(a, n, capturedArgs.begin());
        return SHVI_OK;
    };
    const Vec3 fixedSpot{12.5f, -4.25f, 3.5f};
    std::uint64_t dummyRes = 0;
    RemovalMock swapMock{};
    swapMock.protagonist = p1;
    removalMock = &swapMock;
    const auto wrappedSwap = clone_creation(0, captureCall, kModelPlayerLucia, fixedSpot);
    const int swapRc = wrappedSwap(0x48391B87u, 0x18247u, rawArgs.data(), static_cast<std::uint32_t>(rawArgs.size()), &dummyRes, 1);
    removalMock = nullptr;
    expect(swapRc == SHVI_OK &&
           capturedArgs[0] == kModelPlayerLucia &&
           capturedArgs[1] == (shvi_f2u(fixedSpot.x) | (shvi_f2u(fixedSpot.y) << 32)) &&
           capturedArgs[2] == shvi_f2u(fixedSpot.z),
           "clone_creation must apply explicit 64-bit model override and fixed spawn position when provided.");

    hash = 0;
    args.clear();
    teleport_ped_safe(p2, fixedSpot);
    expect(hash == shvi_engine_hash("SET_ENTITY_COORDS") && args.size() >= 9 &&
           args[0] == p2.lo && args[1] == p2.hi && args[4] == 1u &&
           args[5] == 0u && args[6] == 0u && args[7] == 0u,
           "teleport_ped_safe must set keepTasks=true (arg 3) to skip the blocking task-teardown wait on VODKA.");

    hash = 0;
    args.clear();
    teleport_ped_safe_exact(p2, fixedSpot, true);
    expect(hash == shvi_engine_hash("SET_ENTITY_COORDS_NO_OFFSET") && args.size() >= 8 &&
           args[0] == p2.lo && args[1] == p2.hi && args[4] == 1u &&
           args[5] == 0u && args[6] == 0u,
           "teleport_ped_safe_exact must use SET_ENTITY_COORDS_NO_OFFSET with keepTasks=true (arg 3) for exact center Z.");

    for (std::size_t slot = 0; slot < kControllerSlots.size(); ++slot) {
        const auto route = vehicle_camera_route(true, false, kControllerSlots[slot]);
        expect(static_cast<std::uint32_t>(route) == static_cast<std::uint32_t>(coop_input::Route::Controller1) + slot,
               "Vehicle look follows the driver's assigned controller.");
        for (std::size_t index = 0; index < kMaxClones; ++index) {
            CloneSlot driver{};
            driver.slotId = index;
            driver.device = InputDevice::Keyboard;
            expect(vehicle_camera_route(true, false, clone_gameplay_device(driver, index + 1, kControllerSlots[slot])) == route &&
                   vehicle_camera_route(true, false, clone_gameplay_device(driver, 0, kControllerSlots[slot])) == coop_input::Route::Keyboard,
                   "Testing lends the driver both sticks and restores the original mouse on return.");
        }
    }
    expect(vehicle_camera_route(true, false, InputDevice::Pad1, true) == coop_input::Route::Legacy &&
           vehicle_camera_route(true, false, InputDevice::Keyboard, true) == coop_input::Route::Legacy,
           "An active phone chase view suppresses driver look injection into native controls.");
    const auto cloneRoute = static_cast<coop_input::Route>(static_cast<unsigned>(coop_input::Route::Controller1) + 1u);
    expect(vehicle_camera_route(true, true, InputDevice::Pad1) == coop_input::Route::Legacy &&
           vehicle_camera_route(true, false, InputDevice::Pad1) == cloneRoute,
           "Opening the weapon wheel restores P1 look and releasing it restores clone driver look.");
    expect(vehicle_camera_route(false, false, InputDevice::Pad1) == coop_input::Route::Legacy &&
           vehicle_camera_route(true, true, InputDevice::Pad1) == coop_input::Route::Legacy &&
           vehicle_camera_route(true, false, InputDevice::None) == coop_input::Route::Legacy,
           "Native look when P1 is outside the vehicle, using the wheel, or no clone drives P1's vehicle.");
    {
        DriverSpeed speed;
        const Vec3 nose{0.0f, 1.0f, 0.0f};
        const Vec3 first{0.0f, 0.0f, 0.0f};
        const Vec3 next{0.0f, 3.1f, 0.0f};
        expect(speed.sample(nose, Vec3{4.0f, 31.0f, 2.0f}, first, 1000) == 31.0f &&
               speed.sample(nose, std::nullopt, first, 1081) == 31.0f &&
               std::fabs(speed.sample(nose, std::nullopt, next, 1100) - 31.0f) < 0.001f,
               "A repeated physics position preserves forward speed until the next movement sample.");
        expect(speed.sample(nose, std::nullopt, next, 1620) > 1.5f &&
               speed.sample(nose, std::nullopt, next, 1739) > 1.5f &&
               speed.sample(nose, std::nullopt, next, 1740) == 0.0f,
               "Position fallback permits reverse only after stationary samples span the grace period.");
        expect(speed.sample(nose, Vec3{4.0f, -2.0f, 1.0f}, next, 1760) == -2.0f &&
               speed.sample(nose, Vec3{}, next, 1780) == 0.0f,
               "Native velocity reports signed forward motion and an immediate real standstill.");
    }
    expect(vehicle_steer_bias(0.0f) == 0.0f && vehicle_steer_bias(0.02f) == 0.0f &&
           std::fabs(vehicle_steer_bias(0.15f)) > 0.04f &&
           std::fabs(vehicle_steer_bias(1.f, 0.f) - (-0.68f)) < 0.001f &&
           std::fabs(vehicle_steer_bias(-1.f, 0.f) - 0.68f) < 0.001f &&
           vehicle_steer_bias(0.5f, 10.f) == -vehicle_steer_bias(-0.5f, 10.f) &&
           std::fabs(vehicle_steer_bias(1.f, 30.f)) < 0.22f &&
           std::fabs(vehicle_steer_bias(1.f, 30.f)) > 0.14f,
           "Steering outputs radians with no double deadzone, realistic low-speed lock, and smooth high-speed attenuation.");
    {
        const float firstStep = step_vehicle_steer(0.0f, -0.68f, 0.016f);
        const float returnStep = step_vehicle_steer(-0.4f, 0.0f, 0.016f);
        expect(firstStep < 0.0f && firstStep > -0.10f &&
               std::fabs(returnStep - (-0.4f)) > std::fabs(firstStep),
               "Steering rate-limits sudden key/stick inputs and returns to center faster than it turns in.");
        for (const auto& [previous, next] : {std::pair{34, 9}, std::pair{9, 0}, std::pair{34, 0}}) {
            const bool released = driver_released_throttle(previous, next);
            expect(released && step_vehicle_steer(-0.4f, 0.0f, 0.016f, released) == 0.0f &&
                   step_vehicle_steer(0.4f, 0.0f, 0.016f, released) == 0.0f,
                   "Partial and complete throttle release discard stale steering on either side when the stick is centered.");
            expect(step_vehicle_steer(0.0f, -0.68f, 0.016f, released) == firstStep,
                   "Steering input keeps its existing smoothing through a throttle release.");
        }
        expect(!driver_released_throttle(34, 34) && !driver_released_throttle(9, 34) &&
               !driver_released_throttle(34, 24),
               "Task refresh, acceleration and braking do not trigger the neutral steering reset.");
    }
    expect(movement_lookahead(true, true) == 9.0f &&
           movement_lookahead(true, false) == 4.5f &&
           movement_lookahead(false, true) == 4.5f &&
           movement_lookahead(false, false) == 4.5f,
           "Only Classic Walk sprints use a longer path.");
    expect(!coop_menu::View{}.classicWalk &&
           desired_walk_pace(0.2f, false, true) == 1.0f &&
           desired_walk_pace(1.0f, true, true) == 3.0f,
           "Classic Walk is opt-in and explicit sprint takes priority.");
    expect(desired_walk_pace(0.10f, false, false) < 0.50f &&
           desired_walk_pace(1.0f, false, false) == 2.0f &&
           desired_walk_pace(1.0f, false, true) == 1.0f &&
           desired_walk_pace(0.5f, true, false) == 3.0f,
           "Analog walking supports slow strolls, full jog, walk modifier, and sprint.");
    {
        CloneSlot walker{};
        walker.wasMoving = true;
        walker.lastTaskHdgRad = 0.0f;
        walker.lastWalkPace = 1.5f;
        walker.lastWalkTaskMs = 1000;
        expect(!refresh_walk_task(walker, 0.0f, 1.5f, 1250) &&
               refresh_walk_task(walker, 0.0f, 1.5f, 1340) &&
               !refresh_walk_task(walker, 0.05f, 1.6f, 1100) &&
               !refresh_walk_task(walker, 0.16f, 1.5f, 1034) &&
               refresh_walk_task(walker, 0.16f, 1.5f, 1035) &&
               refresh_walk_task(walker, 0.23f, 1.5f, 1001),
               "Walk task refreshes responsively around obstacles and turns without spamming every frame.");
    }

    guard.release_all();
}
}

void test_task_registry_pressure() {
    const Ref p1{91, 1}, p2{91, 2}, p3{91, 3}, p4{91, 4};
    const Ref car{92, 1}, nextCar{92, 2}, target{93, 1}, nextTarget{93, 2};
    const auto footNative = shvi_engine_hash("TASK_GO_TO_COORD_WHILE_AIMING_AT_COORD");
    const auto pedNative = shvi_engine_hash("TASK_VEHICLE_AIM_AT_PED");
    const auto coordNative = shvi_engine_hash("TASK_VEHICLE_AIM_AT_COORD");
    const auto clearNative = shvi_engine_hash("CLEAR_PED_TASKS");
    const auto seatNative = shvi_engine_hash("SET_PED_INTO_VEHICLE");
    const auto calls = [&](std::uint64_t native, Ref actor) {
        return std::count_if(taskCalls.begin(), taskCalls.end(), [&](const TaskCall& call) {
            return call.native == native && same(call.actor, actor);
        });
    };
    captureTasks = true;
    AimWalkTask p1Aim{}, p4Aim{};
    PassengerAimTask p2Aim{}, p3Aim{};
    p2Aim.update_seat(car, 0);
    p3Aim.update_seat(car, 1);
    // 80 simulated seconds at 125 Hz. The old foot path rewrote every frame
    // for these aim deltas; both old passenger paths rewrote every 1200 ms.
    for (int frame = 0; frame < 10000; ++frame) {
        const auto now = 1000 + static_cast<std::uint64_t>(frame) * 8;
        const Vec3 aim{10.0f + static_cast<float>(frame % 2) * 4.0f, 20, 0.5f};
        // A steadily advancing target stresses both walking goal and aim point.
        const Vec3 advancing{static_cast<float>(frame) * 2.0f, 20, 0.5f};
        p1Aim.update(p1, {}, advancing, {1, 0, 0}, target, 51, false, now, 2500);
        p4Aim.update(p4, {}, advancing, {}, target, 51, false, now, 3500);
        p2Aim.update(p2, target, aim, 51, true, true, now);
        p3Aim.update(p3, {}, {10, 20, 0.5f}, 51, true, true, now);
        p2Aim.release(p2, true, now);
        p3Aim.release(p3, true, now);
    }
    expect(calls(footNative, p1) == 625 && calls(footNative, p4) == 625 &&
           calls(pedNative, p2) == 1 && calls(coordNative, p3) == 1 &&
           calls(clearNative, p2) == 0 && calls(clearNative, p3) == 0,
           "Bound replacements during P1/P4 strafing and tracked aim, and keep stable passenger tasks.");
    std::printf("Task stress, old policy vs current dispatches per actor: P1/P4 10000 -> 625, P2/P3 67 -> 1.\n");

    taskCalls.clear();
    p1Aim = {};
    p1Aim.update(p1, {}, {0, 25, 0.5f}, {}, {}, 51, true, 1000, 2500);
    p1Aim.update(p1, {5, 0, 0}, {5, 25, 0.5f}, {}, {}, 51, true, 4000, 2500);
    expect(calls(footNative, p1) == 1, "Stationary free aim ignores matching origin motion and timer churn.");
    p1Aim.update(p1, {}, {10, 20, 0.5f}, {}, target, 51, false, 4016, 2500);
    p1Aim.update(p1, {}, {10, 20, 0.5f}, {}, nextTarget, 51, false, 4024, 2500);
    p1Aim.update(p1, {}, {10, 20, 0.5f}, {}, nextTarget, 51, false, 4141, 2500);
    expect(calls(footNative, p1) == 3 && same(p1Aim.target, nextTarget),
           "A lock change within the interval is coalesced and applied when the interval ends.");
    p1Aim.release(p1, false);
    p1Aim.release(p1, true);
    expect(calls(clearNative, p1) == 0, "P1 entering or seated drops ownership without a late clear.");
    rejectedTask = footNative;
    p1Aim.update(p1, {}, {0, 25, 0.5f}, {}, {}, 51, true, 5000, 2500);
    p1Aim.release(p1, true);
    expect(calls(clearNative, p1) == 0, "Failed foot task dispatch does not confer cleanup ownership.");
    rejectedTask = 0;
    p1Aim.update(p1, {}, {0, 25, 0.5f}, {1, 0, 0}, {}, 51, true, 5125, 2500);
    p1Aim.release(p1, true);
    p1Aim.release(p1, true);
    expect(calls(clearNative, p1) == 1, "P1 still releases a real foot task exactly once.");

    taskCalls.clear();
    p3Aim = {};
    p3Aim.update_seat(car, 1);
    rejectedTask = pedNative;
    p3Aim.update(p3, target, {10, 20, 0.5f}, 51, true, true, 1000);
    p3Aim.release(p3, true, 1160);
    expect(calls(clearNative, p3) == 0, "A failed passenger aim dispatch cannot trigger a global clear.");
    rejectedTask = 0;
    p3Aim.update(p3, target, {10, 20, 0.5f}, 51, true, true, 1200);
    p3Aim.release(p3, true, 1300);
    p3Aim.update(p3, target, {11, 20, 0.5f}, 51, true, true, 1340);
    p3Aim.release(p3, true, 1499);
    expect(calls(pedNative, p3) == 2 && calls(clearNative, p3) == 0,
           "A brief passenger trigger gap neither replaces pose nor clears the ped.");
    p3Aim.release(p3, true, 1500);
    p3Aim.release(p3, true, 1700);
    expect(calls(clearNative, p3) == 1, "A settled passenger release clears the issued pose once.");
    p3Aim.update(p3, target, {10, 20, 0.5f}, 51, true, true, 1800);
    p3Aim.update_seat(car, 2);
    p3Aim.release(p3, true, 2000);
    p3Aim.update(p3, target, {10, 20, 0.5f}, 51, true, true, 2010);
    p3Aim.update_seat(car, -2);
    p3Aim.release(p3, true, 2200);
    p3Aim.update_seat(nextCar, 0);
    p3Aim.update(p3, target, {10, 20, 0.5f}, 51, false, true, 2210);
    p3Aim.update(p3, target, {13, 20, 0.5f}, 51, false, true, 2300);
    p3Aim.update(p3, target, {13, 20, 0.5f}, 51, false, true, 2410);
    expect(calls(pedNative, p3) == 4 && calls(coordNative, p3) == 2 && calls(clearNative, p3) == 1,
           "Seat swaps and drive takeover retire old ownership. A new car accepts coordinate fallback and material movement.");

    const Ref rearRider{95, 0};
    occupants[2] = rearRider.lo;
    expect(occupied_passenger_seat(car, rearRider, true, -2) == 1 &&
           occupied_passenger_seat(car, rearRider, true, 1) == 1,
           "Resolve a confirmed rear seat with or without a cached seat.");
    rejectedTask = shvi_engine_hash("GET_PED_IN_VEHICLE_SEAT");
    expect(!occupied_passenger_seat(car, rearRider, true, 1),
           "A rejected seat read must remain inconclusive even if it returned an occupant.");
    occupants[2] = 0;
    rejectedTask = 0;
    expect(occupied_passenger_seat(car, rearRider, true, 1) == -2,
           "A completed scan can verify that the previous passenger is unseated.");

    CloneSlot rider{};
    rider.actor = p3;
    rider.usesNpcAppearance = true;
    expect(seat_clone(rider, car, 1, 3000), "A fresh direct seat assignment must dispatch.");
    expect(!assigned_seat_retry_due(rider, 3199) && assigned_seat_retry_due(rider, 3200),
           "Wait for the initial direct seat assignment to settle before trying again.");
    rejectedTask = seatNative;
    expect(!retry_assigned_seat(rider, 2) && rider.assignedSeat == 1 && !assigned_seat_retry_due(rider, 3500) &&
           calls(seatNative, p3) == 2 && calls(clearNative, p3) == 1,
           "A rejected corrective seat assignment consumes its single retry without clearing the ped.");
    rejectedTask = 0;
    taskCalls.clear();
    captureTasks = false;
}

int main(int argc, char** argv) {
    shvi_api api{};
    api.size = sizeof(api);
    api.log = [](const char*) {};
    api.native_init = native_init;
    api.native_push64 = native_push;
    api.native_call = native_call;
    api.native_exists = native_exists;
    api.native_call_succeeded = [] {
        if (rejectedTask && hash == rejectedTask) return 0;
        if (failTrigger && hash == shvi_engine_hash("_SHOOT_TRIGGER_AT_COORDS")) return 0;
        if (failAmmoRead && hash == shvi_engine_hash("GET_PED_AMMO_BY_TYPE")) return 0;
        if (failExclusiveDriver && hash == shvi_engine_hash("SET_VEHICLE_EXCLUSIVE_DRIVER")) return 0;
        return removalMock && removalMock->failExistence && hash == shvi_engine_hash("DOES_ENTITY_EXIST") ? 0 : 1;
    };
    api.world_get_all = list_mock_peds;
    shvi::api() = &api;
    if (argc == 2 && std::string_view(argv[1]) == "--ammo") {
        test_friendly_fire_damage();
        test_friendly_fire_aim();
        test_ammo();
        std::puts("Ammo, assisted fire and P1 isolation checks passed.");
        return 0;
    }
    PassengerEntry passenger;
    SetEnvironmentVariableA("LARP_COOP_PASSENGER_REQUEST", "1");
    expect(passenger.take_request() && !passenger.take_request(), "Consume each boarding edge exactly once.");
    SetEnvironmentVariableA("LARP_COOP_CAMERA_REQUEST", "1");
    expect(take_host_request("LARP_COOP_CAMERA_REQUEST") && !take_host_request("LARP_COOP_CAMERA_REQUEST"),
           "A host camera request must trigger once.");
    CloneInput moving{};
    moving.moveFwd = moving.steer = 0.75f;
    moving.sprint = moving.interactPressed = moving.handbrake = moving.weaponCyclePressed = true;
    reserve_menu_buttons(moving);
    expect(moving.moveFwd == 0.75f && moving.steer == 0.75f && !moving.sprint && !moving.interactPressed &&
           !moving.handbrake && !moving.weaponCyclePressed, "Menu navigation preserves walking and steering.");
    expect(test_input_page(), "The plugin must use a supported, coherent host input page and update its route.");
    test_protagonist_input();
    const auto pad = host_gamepad({0x0000800100ff1020, 0x7fff0000});
    expect(pad.wButtons == (kXInputLeftThumb | kXInputY) &&
        pad.bLeftTrigger == 255 && pad.sThumbLX == -32767 && pad.sThumbRY == 32767,
        "The plugin must decode the host's normalized controller frame.");
    for (std::size_t slot = 0; slot < kControllerSlots.size(); ++slot) {
        expect(input_preference_device(input_preference_value(kControllerSlots[slot], false)) == kControllerSlots[slot],
            "Saved controller numbers must round-trip in physical host order.");
    }
    expect(input_preference_value(InputDevice::None, true) != input_preference_value(InputDevice::None, false),
        "Automatic and unassigned must remain distinct in the profile.");
    const auto borrow = coop_menu::Menu::AppearancePrompt(1, "Aim at an NPC");
    expect(borrow[1].text == "Borrow appearance for P3", "Confirmation must name the receiving clone.");
    test_overlay_input();
    test_respawn_recovery();
    test_clone_removal();
    test_friendly_fire_preferences();
    test_friendly_fire_damage();
    test_friendly_fire_aim();
    test_team_aim_pose();
    test_task_registry_pressure();
    test_friendly_fire_menu();
    test_phone_camera();
    test_controller_shortcuts();
    test_vehicle_combat();
    test_vehicle_ammo();
    test_health_bars();
    test_ammo();
    test_main_menu_layout();
    test_solo_camera_and_testing();
    test_parked_car_locks();
    test_slow_clone_creation(0, 0.0f);
    test_slow_clone_creation(1, -1.6f);
    test_slow_clone_creation(2, 1.6f);
    test_clone_creation_recovery();
    test_dead_clone();
    test_device_recovery();
    skinCandidates.resize(257, Ref{11, 30});
    skinCandidates.push_back({11, 1});
    skinCandidates.push_back({11, 3});
    const Ref exact = find_nearest_skin_source(Vec3{0, 0, 0}, 25, [](Ref candidate) {
        return candidate.hi != 1;
    });
    expect(same(exact, Ref{11, 3}), "Skin selection must preserve both halves of the eligible NPC reference.");
    expect(!valid(find_nearest_skin_source(Vec3{0, 0, 0}, 2, [](Ref candidate) {
        return candidate.hi != 1;
    })), "Skin selection must not substitute an NPC outside the requested radius.");
    const Ref car{1, 0}, actor{2, 0}, teammate{3, 0};
    std::vector<CloneSlot> clones;
    PassengerBoarding boarding;
    using Outcome = PassengerBoarding::Result;
    expect(!boarding.begin(true, car, -1, teammate, 0), "Never request the wheel for P1.");
    int requests = 0;
    for (int cycle = 0; cycle < 23; ++cycle) {
        const auto now = 3200ull * cycle;
        if (boarding.begin(cycle == 0, car, 0, teammate, now)) ++requests;
        const auto result = boarding.observe(now + 1900, {}, false, true, true);
        expect(result == (cycle == 0 ? Outcome::Cancel : Outcome::Idle),
               "An interrupted entry must stop without triggering another entry.");
    }
    expect(requests == 1, "One P1 press cannot start another task in any of 23 cycles.");
    expect(boarding.begin(true, car, 0, teammate, 80000) &&
           !boarding.begin(true, car, 1, teammate, 80100) &&
           boarding.observe(80200, {}, false, true, false) == Outcome::Waiting &&
           boarding.observe(80500, car, true, true, false) == Outcome::Seated &&
           !boarding.pending(), "Reserve one passenger seat until confirmed.");
    expect(boarding.begin(true, car, 1, teammate, 81000) &&
           boarding.observe(81100, {}, false, false, false) == Outcome::Cancel,
           "A departing driver must never be forced back into the car.");
    expect(boarding.begin(true, car, 0, teammate, 82000) &&
           boarding.observe(82000 + kVehicleEntryTimeoutMs, {}, false, true, false) == Outcome::Cancel &&
           !boarding.pending(), "Timeout releases the passenger reservation.");
    expect(boarding.begin(true, car, 0, teammate, 90000) &&
           boarding.observe(90100, {}, false, true, false, true) == Outcome::Waiting &&
           boarding.observe(91000, {}, false, true, false) == Outcome::Waiting &&
           boarding.observe(91500, car, true, true, false) == Outcome::Seated,
           "Never warp over an observed entry animation.");
    expect(boarding.begin(true, car, 0, teammate, 92000), "Start an unacknowledged request.");
    int fallbacks = 0;
    for (int i = 0; i < 23; ++i) {
        if (boarding.observe(92000 + 320 * i, {}, false, true, false) == Outcome::FallbackSeat) ++fallbacks;
    }
    expect(fallbacks == 1 && boarding.observe(100000, {}, false, true, false) == Outcome::Cancel,
           "A stalled native request gets only one fallback and must still expire.");
    expect(boarding.begin(true, car, 1, teammate, 101000) &&
           boarding.observe(101649, {}, false, true, false) == Outcome::Waiting &&
           boarding.observe(101650, {}, false, true, false) == Outcome::FallbackSeat &&
           boarding.observe(101700, car, true, true, false) == Outcome::Seated && !boarding.pending(),
           "One fallback may confirm the requested passenger seat.");
    for (const int action : {0, 6, 9, 24, 28, 34}) {
        expect(!refresh_driver_task(action, action, 1000, 1549) &&
               refresh_driver_task(action, action, 1000, 1550),
               "Renew each held driving task at 550 ms.");
    }
    expect(refresh_driver_task(-1, 0, 0, 100) && refresh_driver_task(34, 0, 1000, 1001) &&
           refresh_driver_task(0, 24, 1000, 1001) && refresh_driver_task(24, 28, 1000, 1001) &&
           kDriveTaskDurationMs > kDriveTaskRefreshMs,
           "Apply driving transitions immediately and renew before task expiration.");
    test_exclusive_driver_guard();
    const Ref seatProtagonist{77, 0};
    expect(choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 100) == -1,
           "Empty vehicle should allow a driver.");
    occupants[0] = 4;
    expect(choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 100) == -1,
           "NPC driver must be targeted for carjacking in seat -1.");
    occupants[0] = seatProtagonist.lo;
    expect(choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 100) == 0,
           "Protagonist driver must keep the wheel while clones board as passengers.");
    occupants[0] = teammate.lo;
    expect(unseated_rider(car, actor, teammate, clones), "An unseated rider may join an ally driver.");
    expect(!unseated_rider(car, teammate, actor, clones), "Driver must be able to exit.");
    occupants[1] = actor.lo;
    expect(!unseated_rider(car, actor, teammate, clones), "A seated passenger must be able to exit.");
    occupants[0] = seatProtagonist.lo;
    occupants[1] = 9;
    expect(choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 100) == 1,
           "Skip an occupied passenger seat.");
    expect(free_passenger_seat(car, true, {car, 1}, clones, actor, 100) == 2,
           "Honor protagonist's seat reservation.");
    occupants[2] = occupants[3] = 9;
    expect(!choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 100),
           "Reject a full ally-driven vehicle.");
    occupants[0] = 4;
    expect(choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 100) == -1,
           "Carjack an NPC driver even when all passenger seats are full.");
    occupants[0] = occupants[1] = occupants[2] = occupants[3] = 0;
    expect(choose_vehicle_seat(car, true, {car, -1}, seatProtagonist, clones, actor, 100) == 0,
           "Honor incoming protagonist.");
    CloneSlot clone{};
    clone.actor = teammate;
    clone.targetVeh = car;
    clone.targetSeat = -1;
    clone.targetVehUntilMs = 200;
    clones.push_back(clone);
    expect(choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 100) == 0,
           "Honor incoming clone.");
    expect(choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 200) == -1,
           "Expire a clone's reservation.");
    occupants[0] = teammate.lo;
    expect(choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 200) == 0,
           "Teammate clone driver must keep the wheel while other clones board as passengers.");
    occupants[0] = 0;
    clones[0].recentDriverVeh = car;
    clones[0].recentDriverUntilMs = 400;
    clones[0].assignedVeh = car;
    clones[0].assignedSeat = 0;
    clones[0].assignedVehUntilMs = 300;
    expect(choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 220) == 1,
           "A momentarily empty wheel and a just-assigned passenger must both stay reserved.");
    expect(choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 300) == 0,
           "A stale passenger reservation expires independently of the protected driver.");
    expect(choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 400) == -1,
           "Driver protection must expire.");
    clones[0].recentDriverVeh = {};
    clones[0].assignedVeh = {};
    unavailableSeat = -1;
    expect(choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 200) == 0,
           "Respect the engine's free-seat result when no NPC occupies the driver seat.");
    passengers = 0;
    expect(!choose_vehicle_seat(car, true, {}, seatProtagonist, clones, actor, 200),
           "Reject a vehicle without a passenger seat.");
    std::vector<CloneSlot> sparseClones(2);
    sparseClones[0].slotId = 2;
    sparseClones[1].slotId = 0;
    expect(find_active_clone(sparseClones, 1) == sparseClones.end(), "A vacant slot must not refer to another clone.");
    expect(next_demo_target(0, sparseClones) == 1 && next_demo_target(1, sparseClones) == 3 &&
           next_demo_target(3, sparseClones) == 0, "Controller transfer must skip empty slots.");
    expect(demo_device(0, 1, InputDevice::Joy0, sparseClones) == InputDevice::Joy0,
           "The main controller must use the selected slot.");
    expect(demo_device(2, 1, InputDevice::Joy0, sparseClones) == InputDevice::Keyboard,
           "The keyboard must go to the next active slot.");
    XInputState pads[4]{};
    const bool connected[4]{true, true, false, false};
    WinMmPadInfo joy[4]{};
    bool prevJump[static_cast<int>(InputDevice::Count)]{}, prevVeh[static_cast<int>(InputDevice::Count)]{},
         prevWeapon[static_cast<int>(InputDevice::Count)]{};
    pads[1].Gamepad.sThumbLY = 32767;
    pads[1].Gamepad.wButtons = kXInputA;
    auto input = read_device_input(InputDevice::Pad1, pads, connected, joy, prevJump, prevVeh, prevWeapon);
    expect(input.moveFwd > 0.99f && input.sprint && !input.jumpPressed, "A sprints while analog movement remains active.");
    pads[1].Gamepad.wButtons = kXInputX | kXInputY;
    input = read_device_input(InputDevice::Pad1, pads, connected, joy, prevJump, prevVeh, prevWeapon);
    expect(input.jumpPressed && input.vehTogglePressed, "X jumps and Y enters on the press.");
    input = read_device_input(InputDevice::Pad1, pads, connected, joy, prevJump, prevVeh, prevWeapon);
    expect(!input.jumpPressed && !input.vehTogglePressed, "Held input must not repeat.");
    CoopCamera camera{};
    camera.enable({Vec3{1, 2, 3}, Vec3{2, 3, 3}}, Vec3{1, -5, 7}, 56, true, Vec3{0, 0, 1.25f});
    camera.active = false;
    camera.renderConfirmed = true;
    camera.timeWithoutViewport = 3.0f;
    camera.resume();
    expect(camera.active && camera.hasPose && !camera.renderConfirmed && camera.timeWithoutViewport == 0,
           "A resumed camera must retry its viewport.");
    expect(std::fabs(camera.yawRad - 1.25f) < 0.001f, "A resumed camera must retain its orbit.");

    CoopCamera sessionCamera{};
    sessionCamera.update_clone_session(false, true);
    expect(!sessionCamera.selected, "An unsupported camera must stay off when the first clone appears.");
    sessionCamera.supported = true;
    sessionCamera.update_clone_session(false, false);
    expect(!sessionCamera.selected, "An empty session must leave the camera off.");
    sessionCamera.update_clone_session(false, true);
    expect(sessionCamera.selected, "The first active clone must select Dynamic Camera.");
    sessionCamera.enable({Vec3{1, 2, 3}, Vec3{2, 3, 3}}, Vec3{1, -5, 7}, 56, false, {});
    sessionCamera.renderConfirmed = true;
    sessionCamera.nextAttemptMs = 3000;
    sessionCamera.update_clone_session(true, true);
    expect(sessionCamera.selected && sessionCamera.active && sessionCamera.hasPose &&
           sessionCamera.renderConfirmed && sessionCamera.nextAttemptMs == 3000 && cameraReleases == 0,
           "Adding or removing a clone within the session must preserve the active camera.");
    sessionCamera.set_selected(false);
    expect(!sessionCamera.selected && !sessionCamera.active && !sessionCamera.renderConfirmed &&
           !sessionCamera.hasPose && cameraReleases == 1,
           "Turning Dynamic Camera off manually must release the gameplay view.");
    sessionCamera.update_clone_session(true, true);
    expect(!sessionCamera.selected && cameraReleases == 1,
           "Adding or removing a clone within the session must preserve a manual off selection.");
    sessionCamera.set_selected(true);
    expect(sessionCamera.selected && sessionCamera.nextAttemptMs == 0,
           "Turning Dynamic Camera on manually must allow an immediate attempt.");
    sessionCamera.set_selected(false);
    sessionCamera.update_clone_session(true, false);
    expect(!sessionCamera.selected && cameraReleases == 1,
           "Removing the last clone while Dynamic Camera is off must keep the original view.");
    sessionCamera.update_clone_session(false, true);
    expect(sessionCamera.selected, "A new clone session must select the camera after a manual override.");
    sessionCamera.enable({Vec3{1, 2, 3}, Vec3{2, 3, 3}}, Vec3{1, -5, 7}, 56, false, {});
    sessionCamera.renderConfirmed = true;
    sessionCamera.nextAttemptMs = 3000;
    sessionCamera.update_clone_session(true, false);
    expect(!sessionCamera.selected && !sessionCamera.active && !sessionCamera.renderConfirmed &&
           !sessionCamera.hasPose && sessionCamera.nextAttemptMs == 0 && cameraReleases == 2,
           "Removing the last clone must clear the selection and restore the original camera.");
    sessionCamera.update_clone_session(false, true);
    sessionCamera.hasPose = true;
    sessionCamera.pausedForVehicle = true;
    sessionCamera.update_clone_session(true, false);
    expect(!sessionCamera.selected && !sessionCamera.hasPose && !sessionCamera.pausedForVehicle &&
           cameraReleases == 2, "Ending a paused session must discard its saved camera pose.");

    expect(trainer::ParseHashEntry("0xA1B2C3D4E5F60718") == 0xA1B2C3D4E5F60718ull,
           "Skin models must retain the full 64-bit model key.");
    coop_menu::Menu menu;
    coop_menu::View view{};
    view.protagonist = "Controller 1";
    view.clones[1].devices = {{-1, "Automatic", true}, {1, "Keyboard", true}};
    menu.Update(view);
    using shvi::ui::Action;
    menu.Handle(Action::Open);
    expect(!menu.Layout().empty(), "Opening the co-op menu must produce draw commands.");
    menu.Handle(Action::Down);
    menu.Handle(Action::Down);
    menu.Handle(Action::Select);
    const auto creation = menu.Layout();
    expect(std::any_of(creation.begin(), creation.end(), [](const auto& item) {
        return item.text == "Create P3";
    }), "The creation button must name the same player as Testing.");
    const auto create = menu.Handle(Action::Select);
    expect(create && create->operation == coop_menu::Operation::Create && create->slot == 1,
           "Create must target the selected clone slot.");
    view.clones[1].state = coop_menu::SlotState::Creating;
    menu.Update(view);
    expect(!menu.Handle(Action::Select), "A pending clone must not offer a second create command.");
    menu.Handle(Action::Down);
    menu.Handle(Action::Select);
    const auto assign = menu.Handle(Action::Select);
    expect(assign && assign->operation == coop_menu::Operation::Assign && assign->slot == 1,
           "Assignment must target the selected clone slot.");
    menu.Handle(Action::Back);
    menu.Handle(Action::Back);
    view.clones[1].state = coop_menu::SlotState::Active;
    menu.Update(view);
    menu.Handle(Action::Select);
    const auto remove = menu.Handle(Action::Select);
    expect(remove && remove->operation == coop_menu::Operation::Remove && remove->slot == 1,
           "Remove must target the same slot used for creation and assignment.");
    const auto menu_shows = [&](std::string_view text) {
        const auto layout = menu.Layout();
        return std::any_of(layout.begin(), layout.end(), [&](const auto& item) { return item.text == text; });
    };
    view.clones[1].state = coop_menu::SlotState::Removing;
    menu.Update(view);
    expect(menu_shows("Removing...") && !menu_shows("Remove P3") && !menu_shows("Create P3"),
           "A pending removal must show progress in the slot page without offering another remove.");
    expect(!menu.Handle(Action::Select) && menu_shows("Removing..."),
           "Pressing Select again during removal must leave the progress page in place.");
    menu.Handle(Action::Back);
    expect(menu_shows("Removing..."), "A pending removal must also be visible in the main menu.");
    menu.Handle(Action::Select);
    view.clones[1].removalFailed = true;
    menu.Update(view);
    expect(menu_shows("Retry removal") && !menu_shows("Device") && !menu_shows("Revive P3"),
           "Timeout offers only retry for the reserved slot.");
    const auto retry = menu.Handle(Action::Select);
    expect(retry && retry->operation == coop_menu::Operation::RetryCleanup && retry->slot == 1,
           "Retry must resolve the reserved slot.");
    view.clones[1].retiringAppearance = true;
    menu.Update(view);
    expect(menu_shows("Retry previous actor cleanup") && !menu_shows("Remove P3"),
           "A failed replacement cannot delete its successor.");
    view.clones[1].retiringAppearance = false;
    view.clones[1].state = coop_menu::SlotState::Empty;
    view.clones[1].removalFailed = false;
    menu.Update(view);
    const auto recreate = menu.Handle(Action::Select);
    expect(recreate && recreate->operation == coop_menu::Operation::Create && recreate->slot == 1,
           "After removal the same menu page must offer creation again.");
    for (auto state : {coop_menu::SlotState::Waiting, coop_menu::SlotState::Untracked}) {
        view.clones[1].state = state;
        menu.Update(view);
        expect(!menu_shows("Create P3") && !menu_shows("Retry creation") && !menu_shows("Retry removal") &&
               !menu_shows("Remove P3"), "A new unresolved task must reserve the previously removed slot.");
    }
    view.clones[1].state = coop_menu::SlotState::Failed;
    menu.Update(view);
    expect(menu_shows("Retry creation") && !menu_shows("Retry removal"),
           "A terminal creation failure must only retry creation.");
    shvi::ui::DrawList reticleList;
    coop_menu::Menu::AppendReticle(reticleList, 0.5f, 0.5f, {80, 235, 255, 235}, "P1");
    expect(reticleList.size() == 5, "Reticle helper must emit 4 crosshair ticks and 1 label.");
    expect(std::string(weapon_display_name(0x298D4E30u)) == "Duke 556 (Carbine)" &&
           std::string(weapon_display_name(joaat("WEAPON_UNARMED"))) == "Unarmed",
           "Weapon display names must resolve real GTA VI weapons and unarmed.");
    // Sticky auto-aim & stick-flick target switching test
    skinCandidates.clear();
    const Ref prot{100, 0};
    const Ref foeA{201, 5};
    const Ref foeB{202, 12};
    skinCandidates.push_back(prot);
    skinCandidates.push_back(teammate);
    skinCandidates.push_back(foeA);
    skinCandidates.push_back(foeB);
    Ref lock{};
    bool stickHeld = false;
    float aimDx = 0.0f, aimDy = 0.0f;
    const Ref locked1 = update_aim_lock(lock, stickHeld, prot, Vec3{0, 0, 0}, 0.0f, 0.0f,
                                        1.0f, 0.0f, 0.0f, 1.0f, 40.0f, prot, clones, false, false, false, true, aimDx, aimDy);
    expect(same(locked1, foeA), "Auto-aim must lock onto the closest non-teammate foe.");
    const Ref locked2 = update_aim_lock(lock, stickHeld, prot, Vec3{0, 0, 0}, 0.1f, 0.0f,
                                        1.0f, 0.0f, 0.0f, 1.0f, 40.0f, prot, clones, false, false, false, true, aimDx, aimDy);
    expect(same(locked2, foeA), "Sticky auto-aim must hold the current lock while aiming.");
    const Ref locked3 = update_aim_lock(lock, stickHeld, prot, Vec3{0, 0, 0}, 0.0f, 0.9f,
                                        1.0f, 0.0f, 0.0f, 1.0f, 40.0f, prot, clones, false, false, false, true, aimDx, aimDy);
    expect(same(locked3, foeB), "Flicking the right stick must switch auto-aim to another target.");
    // Controller menu navigation + host_gamepad D-pad/Back/B/L3/R3 mapping test
    const auto menuPad = host_gamepad({0x0000000000003048ull, 0}); // B(0x8) | UP(0x40) | L3(0x1000) | R3(0x2000)
    expect((menuPad.wButtons & (kXInputB | kXInputDpadUp | kXInputLeftThumb | kXInputRightThumb)) ==
           (kXInputB | kXInputDpadUp | kXInputLeftThumb | kXInputRightThumb),
           "host_gamepad must decode B, D-Pad Up, L3, and R3 for controller menu navigation.");
    GamepadMenuPoller poller{};
    XInputState menuPads[4]{};
    menuPads[0].Gamepad = menuPad;
    const bool menuConn[4]{true, false, false, false};
    const auto ev1 = poller.poll(menuPads, menuConn, joy, 1000);
    expect(!ev1.toggleMenu && ev1.up && ev1.back, "The default ignores L3+R3 and retains D-pad/B edge events.");
    const auto ev2 = poller.poll(menuPads, menuConn, joy, 1050);
    expect(!ev2.toggleMenu && !ev2.up && !ev2.back, "Held menu buttons must not immediately repeat.");
    const auto ev3 = poller.poll(menuPads, menuConn, joy, 1350);
    expect(ev3.up && !ev3.toggleMenu && !ev3.back, "Held D-Pad Up must auto-repeat after the initial delay.");
    menuPads[0].Gamepad = {};
    poller.poll(menuPads, menuConn, joy, 1400);
    menuPads[0].Gamepad.wButtons = kXInputRightShoulder | kXInputDpadLeft;
    menuPads[0].Gamepad.sThumbLY = 30000;
    const auto ev4 = poller.poll(menuPads, menuConn, joy, 1500, true, coop_shortcuts::Menu::RbLeft);
    expect(ev4.toggleMenu && !ev4.up, "RB+D-Pad Left must toggle menu and Left Stick must be ignored in Testing live control.");
    std::puts("All co-op regression checks passed.");
}
