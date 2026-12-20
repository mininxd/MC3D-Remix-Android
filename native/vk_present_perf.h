#pragma once
// Modular Vulkan swapchain present-mode selection, display-timing gate,
// idle/city-map VRAM promote budgeting, and lightweight per-frame telemetry.

#include <cstdint>
#include <vector>

#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR
#endif
#include <volk.h>

namespace vk_perf {

struct TelemetrySnapshot {
    uint64_t mid_submits = 0;
    uint64_t wait_val_blocked = 0;
    uint64_t pool_resets = 0;
    uint64_t promote_count = 0;
    uint64_t promote_bytes = 0;
    uint64_t postfx_passes = 0;
    uint64_t gpu_wait_samples = 0;
    double gpu_wait_ms_sum = 0.0;
    float gpu_wait_ms_max = 0.0f;
};

// Selects swapchain present mode:
// When !vsync && !is_panvk: prefers IMMEDIATE -> MAILBOX -> FIFO_RELAXED -> FIFO.
// PanVK stays on FIFO due to Android WSI quirks; vsync stays on FIFO.
// Logs all driver-supported modes and the exact selected mode to logcat and driver_log.txt.
VkPresentModeKHR PickPresentMode(const std::vector<VkPresentModeKHR>& modes, bool vsync, bool is_panvk);

// Returns true when VK_GOOGLE_display_timing should attach a desiredPresentTime target.
// Bypassed on VK_PRESENT_MODE_IMMEDIATE_KHR so SurfaceFlinger does not hold immediate frames back.
bool ShouldUseDesiredPresentTime(bool display_timing_ok, bool vsync, uint32_t fps_cap, VkPresentModeKHR mode);

// Staging copy budget per frame for FlushPendingPromotes().
// While the fullscreen city map hides the 3D world, drain queued static buffers faster (4 MiB/frame)
// so returning to driving immediately hits DEVICE_LOCAL VRAM without stutter.
VkDeviceSize PromoteBudgetBytes(float last_raw_frame_ms, bool in_city_map);

const char* PresentModeLabel(VkPresentModeKHR mode);

void RecordMidSubmit();
void RecordWaitValueBlocked();
void RecordPoolReset();
void RecordPromote(uint64_t bytes);
void RecordPostFxPass();
void RecordGpuWaitMs(float ms);

// Logs interval telemetry summary alongside vkPerf and resets interval accumulators.
void LogIntervalSummary(uint64_t frame, VkPresentModeKHR active_mode, bool vsync);

}  // namespace vk_perf
