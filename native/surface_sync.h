#pragma once
// Android SurfaceFlinger / HyperOS frame-pacing, VSync clock, ANativeWindow frame rate,
// and ADPF performance-hint integration.

#include <cstdint>

namespace surface_sync {

void OnForeground(bool on);
void NotifyWindow(void* anw, float want_hz, bool fixed_source);

// Live VSync period / timestamp tracking (CLOCK_MONOTONIC nanoseconds)
void ReportPresentTiming(uint64_t actual_present_ns, uint64_t refresh_period_ns);
uint64_t MeasuredRefreshPeriodNs();
float MeasuredRefreshHz();
uint64_t NextAlignedPresentNs(int64_t now_ns, uint64_t target_period_ns, int64_t& io_last_desired_ns);
int64_t MonoNowNs();

// VSync-aligned frame limiter shared by app::Pace and menu::PaceAt
void PaceTarget(uint32_t cap);

// ADPF + thread QoS registration for Game and Render threads
void RegisterGameThread();
void RegisterRenderThread();
void BeginWorkFrame();
void EndWorkFrame(uint32_t target_fps);

}  // namespace surface_sync
