// Included by the ScriptHook VI GTA VI profile for build 1794606036.
namespace coop_camera {
constexpr std::uintptr_t kApplyViewRva = 0x874E80;
constexpr std::uintptr_t kPublishCallRva = 0x4A24896;
constexpr std::uintptr_t kBuildFrameRva = 0xA81940;
constexpr std::uintptr_t kPrepareSceneRva = 0x11C68F0;
constexpr std::uintptr_t kPrepareSceneCallRva = 0xA81AE1;
constexpr std::uintptr_t kBuildFrustumRva = 0x11C6CA0;
constexpr std::uintptr_t kBuildFrustumCallRva = 0x11C6C34;
constexpr std::uintptr_t kSceneLensScaleRva = 0xAE6EC0;
constexpr std::uintptr_t kMainViewportOwnerRva = 0xA94D9F0;
constexpr std::uintptr_t kPublishSceneCameraRva = 0xF51CB0;
constexpr std::uintptr_t kPublishSceneCameraCallRva = 0xC6CB20;
constexpr std::uintptr_t kCopySceneCameraCallRva = 0xF5202A;
constexpr std::uintptr_t kPlayerControlCamHelperRva = 0x8012970;
constexpr std::uintptr_t kUpdatePlayerControlCamRva = 0xA81FA0;
constexpr std::uintptr_t kUpdatePlayerControlCamSceneLoadRva = 0xA82204;
constexpr std::uintptr_t kSceneHeadingRva = 0xA951450;
constexpr std::uintptr_t kScenePitchRva = 0xA02CFF8;
constexpr std::uint64_t kMaxFramesWithoutRequest = 30;
constexpr std::uint64_t kMaxFramesWithoutApplication = 6;

struct alignas(16) EngineCameraPose {
    float axes[3][4];
    gta6::ecs::PackedPosition position;
};
struct alignas(16) EngineCameraInput {
    EngineCameraPose pose;
    std::byte lensFields[0x10];
    float fovDegrees;
    std::byte extraFields[0x5C];
};
static_assert(offsetof(EngineCameraPose, position) == 0x30);
static_assert(sizeof(EngineCameraPose) == 0x40);
static_assert(offsetof(EngineCameraInput, fovDegrees) == 0x50);
static_assert(sizeof(EngineCameraInput) == 0xB0);

struct alignas(16) RenderVector {
    float lane[4];
};
struct alignas(16) FrustumTransform {
    RenderVector right, up, backward, origin;
};

using BuildFrame = void (*)();
using PrepareScene = void (*)(const EngineCameraPose*, float, float, const RenderVector*);
using BuildFrustum = void (*)(void*, const FrustumTransform*, const RenderVector*, const RenderVector*,
                              const RenderVector*, const RenderVector*);
using ApplyView = void (*)(void*, const EngineCameraInput*);
using PublishSceneCamera = void (*)(const EngineCameraInput*);
using UpdatePlayerControlCam = void (*)(void*);
BuildFrame originalBuildFrame = nullptr;
PrepareScene originalPrepareScene = nullptr;
BuildFrustum originalBuildFrustum = nullptr;
ApplyView originalApply = nullptr;
PublishSceneCamera originalPublishSceneCamera = nullptr;
UpdatePlayerControlCam originalUpdatePlayerControlCam = nullptr;
std::uintptr_t imageBase = 0;

SRWLOCK viewLock = SRWLOCK_INIT;
CoopCameraView requestedView{};
bool hasRequestedView = false;
std::uint64_t gameplayFrame = 0;
std::uint64_t requestedOnFrame = 0;
std::uint64_t generation = 0;
CoopCameraView sceneView{};
bool hasSceneView = false;
CoopCameraView appliedView{};
bool hasAppliedView = false;
std::uint64_t appliedOnFrame = 0;
std::atomic<bool> observedPublication{false};
std::atomic<bool> observedFrustumUpdate{false};
std::atomic<bool> observedSceneUpdate{false};
std::atomic<bool> observedControlHeadingOverride{false};

struct FrameView {
    CoopCameraView view;
    std::uint64_t generation;
    std::uint64_t frameNumber;
};
thread_local const FrameView* currentFrame = nullptr;

void ClearView() {
    hasRequestedView = false;
    hasSceneView = false;
    hasAppliedView = false;
    ++generation;
}

bool HasRecentApplication() {
    return hasAppliedView && gameplayFrame - appliedOnFrame <= kMaxFramesWithoutApplication;
}

std::int32_t Publish(const CoopCameraView* view, CoopCameraView* rendered) {
    if (view) {
        for (const auto& row : view->pose) {
            for (float value : row) {
                if (!std::isfinite(value)) return SHVI_E_INVALID_ARG;
            }
        }
        const auto& position = view->pose[3];
        if (std::abs(position[0]) >= 1000000.0f || std::abs(position[1]) >= 1000000.0f ||
            !(view->fovDegrees >= 30.0f && view->fovDegrees <= 90.0f)) return SHVI_E_INVALID_ARG;
    }

    AcquireSRWLockExclusive(&viewLock);
    if (view) {
        requestedView = *view;
        hasRequestedView = true;
        requestedOnFrame = gameplayFrame;
    } else {
        ClearView();
    }
    const bool recentlyApplied = HasRecentApplication();
    if (recentlyApplied && rendered) *rendered = appliedView;
    ReleaseSRWLockExclusive(&viewLock);
    if (!view) return SHVI_OK;
    return recentlyApplied ? kCoopViewApplied : SHVI_E_NOT_READY;
}

void SetPose(EngineCameraPose& pose, const CoopCameraView& view) {
    std::memcpy(pose.axes, view.pose, sizeof(pose.axes));
    const auto& position = view.pose[3];
    pose.position = gta6::ecs::Encode({position[0], position[1], position[2]});
}

void PublishGameplaySceneCamera(const EngineCameraInput* input) {
    if (!input ||
        reinterpret_cast<std::uintptr_t>(_ReturnAddress()) != imageBase + kPublishSceneCameraCallRva + 5) {
        originalPublishSceneCamera(input);
        return;
    }

    CoopCameraView view{};
    AcquireSRWLockShared(&viewLock);
    const bool haveView = hasRequestedView;
    const auto requestGeneration = generation;
    if (haveView) view = requestedView;
    ReleaseSRWLockShared(&viewLock);
    if (!haveView) {
        originalPublishSceneCamera(input);
        return;
    }

    // Both locomotion and the scene read the result of this game's update.
    // Supply the shared pose before it derives heading and camera history.
    EngineCameraInput adjusted = *input;
    SetPose(adjusted.pose, view);
    adjusted.fovDegrees = view.fovDegrees;
    originalPublishSceneCamera(&adjusted);

    AcquireSRWLockExclusive(&viewLock);
    if (generation == requestGeneration) {
        sceneView = view;
        hasSceneView = true;
    }
    ReleaseSRWLockExclusive(&viewLock);
    if (!observedSceneUpdate.exchange(true, std::memory_order_relaxed)) {
        SHVI_LOG("coop camera: scene camera and player heading published from the shared pose");
    }
}

void UpdateGameplayControlCamera(void* helper) {
    originalUpdatePlayerControlCam(helper);
    if (!helper ||
        helper != *reinterpret_cast<void* const*>(imageBase + kPlayerControlCamHelperRva)) {
        return;
    }

    AcquireSRWLockShared(&viewLock);
    const bool active = hasSceneView;
    ReleaseSRWLockShared(&viewLock);
    if (!active) return;

    // When an internal override slot (0..7) activates in CPlayerControlCameraHelper,
    // it replaces the player's movement heading with a latched or native-camera angle
    // instead of the published scene heading. Keep locomotion locked to the shared pose.
    const float heading = *reinterpret_cast<const float*>(imageBase + kSceneHeadingRva);
    const float pitch = *reinterpret_cast<const float*>(imageBase + kScenePitchRva);
    if (!std::isfinite(heading) || !std::isfinite(pitch)) return;

    auto* bytes = static_cast<std::byte*>(helper);
    const auto activeSlot = *reinterpret_cast<const std::int32_t*>(bytes + 0x5C);
    if (activeSlot >= 0 && activeSlot <= 7 &&
        !observedControlHeadingOverride.exchange(true, std::memory_order_relaxed)) {
        SHVI_LOG("coop camera: overrode player control heading slot %d with shared scene heading", activeSlot);
    }
    *reinterpret_cast<float*>(bytes + 0x68) = heading;
    *reinterpret_cast<float*>(bytes + 0x6C) = pitch;
    *reinterpret_cast<float*>(bytes + 0x70) = heading;
    *reinterpret_cast<float*>(bytes + 0x74) = pitch;
    *reinterpret_cast<float*>(bytes + 0x78) = heading;
    *reinterpret_cast<float*>(bytes + 0x7C) = pitch;
}

void BuildGameplayFrame() {
    FrameView frame{};
    AcquireSRWLockExclusive(&viewLock);
    ++gameplayFrame;
    if (hasRequestedView && gameplayFrame - requestedOnFrame > kMaxFramesWithoutRequest) {
        ClearView();
    }
    const bool haveView = hasSceneView;
    if (haveView) frame = {sceneView, generation, gameplayFrame};
    ReleaseSRWLockExclusive(&viewLock);

    // Keep one pose per frame even when the script publishes a new one mid-frame.
    const auto* previousFrame = currentFrame;
    currentFrame = haveView ? &frame : nullptr;
    originalBuildFrame();
    currentFrame = previousFrame;
}

void PrepareGameplayScene(const EngineCameraPose* pose, float fov, float lensScale, const RenderVector* focus) {
    if (!currentFrame ||
        reinterpret_cast<std::uintptr_t>(_ReturnAddress()) != imageBase + kPrepareSceneCallRva + 5) {
        originalPrepareScene(pose, fov, lensScale, focus);
        return;
    }
    EngineCameraPose adjusted{};
    SetPose(adjusted, currentFrame->view);
    const float sharedFov = currentFrame->view.fovDegrees;
    if (lensScale != 1.0f) {
        const auto sceneLensScale = reinterpret_cast<float (*)(float)>(imageBase + kSceneLensScaleRva);
        lensScale = sceneLensScale(sharedFov);
    }
    originalPrepareScene(&adjusted, sharedFov, lensScale, focus);
}

void BuildGameplayFrustum(void* output, const FrustumTransform* transform, const RenderVector* horizontal,
                          const RenderVector* vertical, const RenderVector* nearPlane, const RenderVector* options) {
    if (!currentFrame ||
        reinterpret_cast<std::uintptr_t>(_ReturnAddress()) != imageBase + kBuildFrustumCallRva + 5 ||
        !(vertical->lane[0] > 0.0f) || !std::isfinite(horizontal->lane[0]) ||
        !std::isfinite(vertical->lane[0])) {
        originalBuildFrustum(output, transform, horizontal, vertical, nearPlane, options);
        return;
    }

    // This pass takes a different transform layout: right, up, -forward and world origin.
    FrustumTransform adjusted = *transform;
    const auto& view = currentFrame->view;
    for (int n = 0; n < 3; ++n) {
        adjusted.right.lane[n] = view.pose[0][n];
        adjusted.up.lane[n] = view.pose[2][n];
        adjusted.backward.lane[n] = -view.pose[1][n];
        adjusted.origin.lane[n] = view.pose[3][n];
    }
    // The original pass uses 70% of the vertical angle and folds an extra
    // horizontal scale into its aspect ratio. Preserve both adjustments.
    constexpr float kFrustumDegreesToRadians = 0.00610865233f;
    const float tanHalfFov = std::tan(view.fovDegrees * kFrustumDegreesToRadians);
    const float horizontalScale = horizontal->lane[0] / vertical->lane[0];
    const float tanHalfHorizontalFov = horizontalScale * tanHalfFov;
    const RenderVector sharedVertical{{tanHalfFov, tanHalfFov, tanHalfFov, tanHalfFov}};
    const RenderVector sharedHorizontal{{tanHalfHorizontalFov, tanHalfHorizontalFov,
                                         tanHalfHorizontalFov, tanHalfHorizontalFov}};
    originalBuildFrustum(output, &adjusted, &sharedHorizontal, &sharedVertical, nearPlane, options);
    if (!observedFrustumUpdate.exchange(true, std::memory_order_relaxed)) {
        SHVI_LOG("coop camera: scene frustum synchronized with the shared view");
    }
}

void ApplyGameplayView(void* owner, const EngineCameraInput* input) {
    if (!owner || !input ||
        reinterpret_cast<std::uintptr_t>(_ReturnAddress()) != imageBase + kPublishCallRva + 5 ||
        owner != *reinterpret_cast<void* const*>(imageBase + kMainViewportOwnerRva)) {
        originalApply(owner, input);
        return;
    }

    if (!observedPublication.exchange(true, std::memory_order_relaxed)) {
        SHVI_LOG("coop camera: main gameplay viewport publication observed");
    }

    if (!currentFrame) {
        originalApply(owner, input);
        return;
    }

    // The caller owns this input state. The engine still computes clipping,
    // projection and the published viewport from our temporary copy.
    EngineCameraInput adjusted = *input;
    SetPose(adjusted.pose, currentFrame->view);
    adjusted.fovDegrees = currentFrame->view.fovDegrees;
    originalApply(owner, &adjusted);

    AcquireSRWLockExclusive(&viewLock);
    if (currentFrame->generation == generation &&
        (!hasAppliedView || currentFrame->frameNumber >= appliedOnFrame)) {
        appliedView = currentFrame->view;
        appliedOnFrame = currentFrame->frameNumber;
        hasAppliedView = true;
    }
    ReleaseSRWLockExclusive(&viewLock);
}

void Bind(EngineTable& table, std::uintptr_t base, std::size_t size) {
    constexpr std::uint8_t framePrefix[]{0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53,
                                         0x48, 0x81, 0xEC, 0x00, 0x01, 0x00, 0x00};
    constexpr std::uint8_t scenePrefix[]{0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xA0, 0x01, 0x00, 0x00};
    constexpr std::uint8_t frustumPrefix[]{0x48, 0x81, 0xEC, 0xA8, 0x00, 0x00, 0x00};
    constexpr std::uint8_t applyPrefix[]{0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53,
                                         0x48, 0x81, 0xEC, 0x90, 0x01, 0x00, 0x00};
    constexpr std::uint8_t prepareCall[]{0xE8, 0x0A, 0x4E, 0x74, 0x00};
    constexpr std::uint8_t frustumCall[]{0xE8, 0x67, 0x00, 0x00, 0x00};
    constexpr std::uint8_t publishCall[]{0xE8, 0xE5, 0x05, 0xE5, 0xFB};
    constexpr std::uint8_t lensPrefix[]{0x48, 0x83, 0xEC, 0x28, 0xC5, 0xFA, 0x59, 0x05};
    constexpr std::uint8_t sceneCameraPrefix[]{0x56, 0x57, 0x48, 0x81, 0xEC, 0xF8, 0x00, 0x00, 0x00};
    constexpr std::uint8_t sceneCameraCall[]{0xE8, 0x8B, 0x51, 0x2E, 0x00};
    constexpr std::uint8_t sceneCameraCopy[]{0xE8, 0x81, 0xD8, 0x45, 0x04};
    constexpr std::uint8_t updateControlPrefix[]{0x56, 0x57, 0x48, 0x83, 0xEC, 0x38, 0x48, 0x89, 0xCE};
    constexpr std::uint8_t updateControlSceneLoad[]{0xC5, 0xFA, 0x10, 0x05, 0x44, 0xF2, 0xEC, 0x09};
    const auto matches = [base](std::uintptr_t rva, const auto& bytes) {
        return std::memcmp(reinterpret_cast<const void*>(base + rva), bytes, sizeof(bytes)) == 0;
    };
    if (size < kSceneHeadingRva + sizeof(float) ||
        !matches(kBuildFrameRva, framePrefix) || !matches(kPrepareSceneRva, scenePrefix) ||
        !matches(kBuildFrustumRva, frustumPrefix) || !matches(kApplyViewRva, applyPrefix) ||
        !matches(kPrepareSceneCallRva, prepareCall) || !matches(kBuildFrustumCallRva, frustumCall) ||
        !matches(kPublishCallRva, publishCall) || !matches(kSceneLensScaleRva, lensPrefix) ||
        !matches(kPublishSceneCameraRva, sceneCameraPrefix) ||
        !matches(kPublishSceneCameraCallRva, sceneCameraCall) ||
        !matches(kCopySceneCameraCallRva, sceneCameraCopy) ||
        !matches(kUpdatePlayerControlCamRva, updateControlPrefix) ||
        !matches(kUpdatePlayerControlCamSceneLoadRva, updateControlSceneLoad)) {
        SHVI_LOG("coop camera: gameplay frame signature mismatch");
        return;
    }

    imageBase = base;
    const auto createHook = [base](std::uintptr_t rva, auto detour, auto& original) {
        void* trampoline = nullptr;
        const auto result = MH_CreateHook(reinterpret_cast<void*>(base + rva),
                                          reinterpret_cast<void*>(detour), &trampoline);
        original = reinterpret_cast<decltype(detour)>(trampoline);
        if (result != MH_OK) {
            SHVI_LOG("coop camera: could not hook RVA %llX (%s)",
                     static_cast<unsigned long long>(rva), MH_StatusToString(result));
        }
        return result;
    };
    auto status = createHook(kBuildFrameRva, &BuildGameplayFrame, originalBuildFrame);
    if (status == MH_OK) status = createHook(kPrepareSceneRva, &PrepareGameplayScene, originalPrepareScene);
    if (status == MH_OK) status = createHook(kBuildFrustumRva, &BuildGameplayFrustum, originalBuildFrustum);
    if (status == MH_OK) status = createHook(kApplyViewRva, &ApplyGameplayView, originalApply);
    if (status == MH_OK) status = createHook(kPublishSceneCameraRva, &PublishGameplaySceneCamera, originalPublishSceneCamera);
    if (status == MH_OK) status = createHook(kUpdatePlayerControlCamRva, &UpdateGameplayControlCamera, originalUpdatePlayerControlCam);
    if (status == MH_OK) status = MH_QueueEnableHook(reinterpret_cast<void*>(base + kPrepareSceneRva));
    if (status == MH_OK) status = MH_QueueEnableHook(reinterpret_cast<void*>(base + kBuildFrustumRva));
    if (status == MH_OK) status = MH_QueueEnableHook(reinterpret_cast<void*>(base + kApplyViewRva));
    if (status == MH_OK) status = MH_QueueEnableHook(reinterpret_cast<void*>(base + kBuildFrameRva));
    if (status == MH_OK) status = MH_QueueEnableHook(reinterpret_cast<void*>(base + kPublishSceneCameraRva));
    if (status == MH_OK) status = MH_QueueEnableHook(reinterpret_cast<void*>(base + kUpdatePlayerControlCamRva));
    if (status == MH_OK) status = MH_ApplyQueued();
    if (status != MH_OK) {
        for (const auto rva : {kBuildFrameRva, kPrepareSceneRva, kBuildFrustumRva, kApplyViewRva,
                               kPublishSceneCameraRva, kUpdatePlayerControlCamRva}) {
            MH_QueueDisableHook(reinterpret_cast<void*>(base + rva));
        }
        MH_ApplyQueued();
        SHVI_LOG("coop camera: gameplay frame hook failed (%d)", static_cast<int>(status));
        return;
    }

    table.Bind<std::int32_t(const CoopCameraView*, CoopCameraView*)>(
        EngineHash("VI_COOP_SCENE_CAMERA"), &Publish);
    SHVI_LOG("coop camera: scene camera, control heading and viewport hooks installed");
}

void Disable() {
    Publish(nullptr, nullptr);
    if (!imageBase) return;
    for (const auto rva : {kBuildFrameRva, kPrepareSceneRva, kBuildFrustumRva, kApplyViewRva,
                           kPublishSceneCameraRva, kUpdatePlayerControlCamRva}) {
        MH_QueueDisableHook(reinterpret_cast<void*>(imageBase + rva));
    }
    MH_ApplyQueued();
}
} // namespace coop_camera
