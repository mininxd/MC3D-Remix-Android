#pragma once

#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR
#endif
#include <volk.h>

#include <cstdint>
#include <string>
#include <vector>

namespace vkdrv {

struct DriverConfig {
    bool use_custom = false;
    std::string driver_dir;      // Private internal storage dir for dlopen (always trailing '/')
    std::string source_dir;      // User-visible dir in /storage/emulated/0/mc3dr/drivers/<pkg>/ (always trailing '/')
    std::string library_name;    // Primary Vulkan ICD .so filename (empty for layer-only packages like MdiEx Nativo)
    std::string driver_name;     // Human-readable name (e.g. "Turnip v27.0.0-R4-patched", "PanVK", "MdiEx Nativo v3.2")
    std::string driver_version;  // Version string from meta.json
    std::string driver_author;   // Author string from meta.json
    std::string description;     // Optional description from meta.json
    std::string zip_name;        // Original imported .zip filename
    std::string layer_names;     // Comma-separated Vulkan layer names (e.g. "VK_LAYER_HELIX")
    std::string layer_libs;      // Comma-separated Vulkan layer .so filenames
    std::string layer_envs;      // Semicolon-separated KEY=VAL env vars from layer enable_environment
    std::string nramv_lib;       // Companion NRAMV library filename (e.g. "libnramv.so") if enabled

    bool HasPackage() const {
        return (!driver_dir.empty() || !source_dir.empty()) && (!library_name.empty() || !layer_names.empty());
    }
};

struct DriverRuntimeStatus {
    bool loader_initialized = false;
    bool active_is_custom = false;
    bool custom_load_failed = false;
    bool auto_fallback_crash_guard = false;
    bool pending_restart = false;

    std::string active_loader_mode;   // "System (Stock)" | "Custom (AdrenoTools)" | "Custom Layer (Stock ICD)" | "System (Fallback)"
    std::string active_driver_label;  // Active driver display label
    std::string last_error;
    std::string last_import_notice;

    std::string gpu_name;
    std::string vk_api_str;
    std::string vk_driver_name;
    std::string vk_driver_info;
    uint32_t vendor_id = 0;
    uint32_t device_id = 0;
    uint32_t driver_version_raw = 0;

    std::string driver_log_path;
    std::string user_drivers_dir;     // e.g. "/storage/emulated/0/mc3dr/drivers"

    DriverConfig active_cfg{};   // Config that was active at boot
    DriverConfig pending_cfg{};  // Current in-memory/edited config (saved & activated on Apply & Restart)
};

// Called early from MC3DActivity.onCreate via JNI (and auto-queried as fallback if not set yet).
void SetAndroidPaths(const char* files_dir, const char* cache_dir, const char* native_lib_dir);

// Opens libvulkan (custom via libadrenotools or stock system libvulkan.so), syncs from mc3dr/drivers
// (auto-reverting to System Driver if the user deleted the driver from mc3dr/drivers), preloads
// companion NRAMV / layer env vars, initializes volk, and starts driver_log.txt. Idempotent.
bool InitLoader();

// Returns the loaded vkGetInstanceProcAddr from whichever Vulkan loader InitLoader() opened.
PFN_vkGetInstanceProcAddr GetInstanceProcAddr();

// Returns requested Vulkan instance layer names from the active custom driver package (if any).
std::vector<std::string> GetRequestedLayers();

// Clears the crash-guard sentinel once Vulkan device + swapchain initialization succeeds.
void MarkBootHealthy();

// Records selected GPU, Vulkan driver properties, memory heaps, limits, extensions, and quirks into driver_log.txt.
void OnPhysicalDeviceSelected(VkInstance instance,
                              VkPhysicalDevice pd,
                              const VkPhysicalDeviceProperties& props,
                              uint32_t negotiated_api,
                              const std::vector<const char*>& enabled_dev_exts,
                              bool is_powervr,
                              bool is_panvk,
                              bool bc_ok,
                              bool dynamic_ok,
                              bool timeline_ok,
                              VkFormat color_fmt,
                              VkFormat depth_fmt);

// Records swapchain geometry, format, present mode, and pre-transform into driver_log.txt.
void OnSwapchainCreated(uint32_t width,
                        uint32_t height,
                        VkFormat fmt,
                        VkPresentModeKHR mode,
                        uint32_t img_count,
                        VkSurfaceTransformFlagBitsKHR pre_transform,
                        const std::vector<VkPresentModeKHR>& avail_modes);

// Thread-safe timestamped logging directly to driver_log.txt (flushed immediately).
void LogDriver(const char* fmt, ...);
void FlushDriverLog();
void OnTrimMemory(int level);

// Live driver status & Advanced Options overlay controls.
DriverRuntimeStatus GetStatus();
void SetPendingUseCustom(bool use_custom);
bool SavePendingConfig();
void ClearCustomDriver();
void OnCustomDriverImported(bool ok,
                            const char* driver_dir,
                            const char* source_dir,
                            const char* library_name,
                            const char* driver_name,
                            const char* driver_version,
                            const char* driver_author,
                            const char* description,
                            const char* zip_name,
                            const char* layer_names,
                            const char* layer_libs,
                            const char* layer_envs,
                            const char* nramv_lib,
                            const char* error_msg);

}  // namespace vkdrv
