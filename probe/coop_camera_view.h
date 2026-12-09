#pragma once

// Passed synchronously from the co-op plugin to the hosted game profile.
// Rows use world-space right, forward, up and position, respectively.
struct alignas(16) CoopCameraView {
    float pose[4][4];
    float fovDegrees;
};

// The invoker returns a zero-filled result when an engine call fails.
inline constexpr int kCoopViewApplied = 1;
