#include "vk_driver.h"

#include <adrenotools/driver.h>
#include <android/api-level.h>
#include <android/log.h>
#include <dlfcn.h>
#include <jni.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_system.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

#include "build_info.h"
#include "core/log.h"

namespace vkdrv {

namespace {

std::mutex g_mutex;
std::mutex g_log_mutex;
FILE* g_driver_log_file = nullptr;
std::string g_driver_log_path;

std::string g_files_dir;
std::string g_cache_dir;
std::string g_native_lib_dir;

void* g_vk_handle = nullptr;
void* g_nramv_handle = nullptr;
using PFN_nramv_init = int (*)();
using PFN_nramv_apply_profile = int (*)(int);
using PFN_nramv_flush = int (*)();
using PFN_nramv_version = const char* (*)();
PFN_nramv_flush g_nramv_flush = nullptr;

PFN_vkGetInstanceProcAddr g_vk_gipa = nullptr;
PFN_vkGetInstanceProcAddr g_base_gipa = nullptr;
PFN_vkGetDeviceProcAddr g_base_gdpa = nullptr;
VkInstance g_chained_instance = VK_NULL_HANDLE;
bool g_layer_chain_active = false;
bool g_init_attempted = false;
bool g_init_ok = false;

// Standard Khronos vk_layer.h ABI v2 (verified against libLayer_Helix.so & libVkLayer_VortekXclipse.so)
enum LayerFunction : uint32_t {
    kLayerLinkInfo = 0,
    kLoaderDataCallback = 1,
};

struct LayerInstanceLink {
    LayerInstanceLink* pNext;
    PFN_vkGetInstanceProcAddr pfnNextGetInstanceProcAddr;
    void* pfnNextGetPhysicalDeviceProcAddr;
};

struct LayerInstanceCreateInfo {
    VkStructureType sType;  // VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO (47)
    const void* pNext;
    LayerFunction function;
    union {
        LayerInstanceLink* pLayerInfo;
        void* pfnSetInstanceLoaderData;
    } u;
};

struct LayerDeviceLink {
    LayerDeviceLink* pNext;
    PFN_vkGetInstanceProcAddr pfnNextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr pfnNextGetDeviceProcAddr;
};

struct LayerDeviceCreateInfo {
    VkStructureType sType;  // VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO (48)
    const void* pNext;
    LayerFunction function;
    union {
        LayerDeviceLink* pLayerInfo;
        void* pfnSetDeviceLoaderData;
    } u;
};

struct NegotiateLayerInterface {
    uint32_t sType;  // 1 = LAYER_NEGOTIATE_INTERFACE_STRUCT
    void* pNext;
    uint32_t loaderLayerInterfaceVersion;
    PFN_vkGetInstanceProcAddr pfnGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr pfnGetDeviceProcAddr;
    void* pfnGetPhysicalDeviceProcAddr;
};

using PFN_vkNegotiateLoaderLayerInterfaceVersion = VkResult(VKAPI_PTR*)(NegotiateLayerInterface*);

struct ChainedLayer {
    void* handle = nullptr;
    std::string lib_name;
    PFN_vkGetInstanceProcAddr gipa = nullptr;
    PFN_vkGetDeviceProcAddr gdpa = nullptr;
};

std::vector<ChainedLayer> g_chained_layers;
thread_local const void* tl_orig_inst_pnext = nullptr;
thread_local const void* tl_orig_dev_pnext = nullptr;

VKAPI_ATTR VkResult VKAPI_CALL TerminatorCreateInstance(
    const VkInstanceCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkInstance* pInstance) {
    if (!g_base_gipa) return VK_ERROR_INITIALIZATION_FAILED;
    auto base_ci = reinterpret_cast<PFN_vkCreateInstance>(g_base_gipa(VK_NULL_HANDLE, "vkCreateInstance"));
    if (!base_ci) return VK_ERROR_INITIALIZATION_FAILED;
    VkInstanceCreateInfo clean = *pCreateInfo;
    // Strip our synthetic VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO before reaching stock libvulkan.so
    if (clean.pNext) {
        const auto* hdr = reinterpret_cast<const VkBaseInStructure*>(clean.pNext);
        if (hdr->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO) {
            clean.pNext = hdr->pNext;
        }
    }
    return base_ci(&clean, pAllocator, pInstance);
}

VKAPI_ATTR VkResult VKAPI_CALL TerminatorCreateDevice(
    VkPhysicalDevice physicalDevice,
    const VkDeviceCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkDevice* pDevice) {
    if (!g_base_gipa) return VK_ERROR_INITIALIZATION_FAILED;
    auto base_cd = reinterpret_cast<PFN_vkCreateDevice>(g_base_gipa(g_chained_instance, "vkCreateDevice"));
    if (!base_cd) return VK_ERROR_INITIALIZATION_FAILED;
    VkDeviceCreateInfo clean = *pCreateInfo;
    if (clean.pNext) {
        const auto* hdr = reinterpret_cast<const VkBaseInStructure*>(clean.pNext);
        if (hdr->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO) {
            clean.pNext = hdr->pNext;
        }
    }
    return base_cd(physicalDevice, &clean, pAllocator, pDevice);
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL TerminatorGetInstanceProcAddr(
    VkInstance instance, const char* pName) {
    if (pName) {
        if (std::strcmp(pName, "vkCreateInstance") == 0) {
            return reinterpret_cast<PFN_vkVoidFunction>(TerminatorCreateInstance);
        }
        if (std::strcmp(pName, "vkCreateDevice") == 0) {
            return reinterpret_cast<PFN_vkVoidFunction>(TerminatorCreateDevice);
        }
    }
    return g_base_gipa ? g_base_gipa(instance, pName) : nullptr;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL TerminatorGetDeviceProcAddr(
    VkDevice device, const char* pName) {
    return g_base_gdpa ? g_base_gdpa(device, pName) : nullptr;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL ChainedGetDeviceProcAddr(
    VkDevice device, const char* pName) {
    if (g_layer_chain_active && !g_chained_layers.empty() && g_chained_layers[0].gdpa) {
        PFN_vkVoidFunction fn = g_chained_layers[0].gdpa(device, pName);
        if (fn) return fn;
    }
    return g_base_gdpa ? g_base_gdpa(device, pName) : nullptr;
}

VKAPI_ATTR VkResult VKAPI_CALL ChainedCreateInstance(
    const VkInstanceCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkInstance* pInstance) {
    if (g_layer_chain_active && !g_chained_layers.empty() && g_chained_layers[0].gipa) {
        auto layer_ci = reinterpret_cast<PFN_vkCreateInstance>(
            g_chained_layers[0].gipa(VK_NULL_HANDLE, "vkCreateInstance"));
        if (layer_ci) {
            const size_t n = g_chained_layers.size();
            std::vector<LayerInstanceLink> links(n);
            for (size_t i = 0; i < n; ++i) {
                links[i].pNext = (i + 1 < n) ? &links[i + 1] : nullptr;
                links[i].pfnNextGetInstanceProcAddr =
                    (i + 1 < n) ? g_chained_layers[i + 1].gipa : TerminatorGetInstanceProcAddr;
                links[i].pfnNextGetPhysicalDeviceProcAddr = nullptr;
            }
            LayerInstanceCreateInfo lci{};
            lci.sType = VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO;
            lci.pNext = pCreateInfo->pNext;
            lci.function = kLayerLinkInfo;
            lci.u.pLayerInfo = links.data();

            VkInstanceCreateInfo wrapped = *pCreateInfo;
            wrapped.pNext = &lci;
            tl_orig_inst_pnext = pCreateInfo->pNext;
            const VkResult r = layer_ci(&wrapped, pAllocator, pInstance);
            tl_orig_inst_pnext = nullptr;
            if (r == VK_SUCCESS && pInstance && *pInstance != VK_NULL_HANDLE) {
                g_chained_instance = *pInstance;
                g_base_gdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(
                    g_base_gipa(g_chained_instance, "vkGetDeviceProcAddr"));
                LogDriver("[OK] [LAYER] In-process chained vkCreateInstance succeeded through %zu layer(s)", n);
                return r;
            }
            LogDriver("[WARN] [LAYER] Chained vkCreateInstance failed (VkResult=%d); falling back to direct loader",
                      int(r));
            g_layer_chain_active = false;
        }
    }
    const VkResult r = TerminatorCreateInstance(pCreateInfo, pAllocator, pInstance);
    if (r == VK_SUCCESS && pInstance && *pInstance != VK_NULL_HANDLE) {
        g_chained_instance = *pInstance;
        g_base_gdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(
            g_base_gipa(g_chained_instance, "vkGetDeviceProcAddr"));
    }
    return r;
}

VKAPI_ATTR VkResult VKAPI_CALL ChainedCreateDevice(
    VkPhysicalDevice physicalDevice,
    const VkDeviceCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkDevice* pDevice) {
    if (g_layer_chain_active && !g_chained_layers.empty() && g_chained_layers[0].gipa) {
        auto layer_cd = reinterpret_cast<PFN_vkCreateDevice>(
            g_chained_layers[0].gipa(g_chained_instance, "vkCreateDevice"));
        if (layer_cd) {
            const size_t n = g_chained_layers.size();
            std::vector<LayerDeviceLink> links(n);
            for (size_t i = 0; i < n; ++i) {
                links[i].pNext = (i + 1 < n) ? &links[i + 1] : nullptr;
                links[i].pfnNextGetInstanceProcAddr =
                    (i + 1 < n) ? g_chained_layers[i + 1].gipa : TerminatorGetInstanceProcAddr;
                links[i].pfnNextGetDeviceProcAddr =
                    (i + 1 < n) ? g_chained_layers[i + 1].gdpa : TerminatorGetDeviceProcAddr;
            }
            LayerDeviceCreateInfo lci{};
            lci.sType = VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO;
            lci.pNext = pCreateInfo->pNext;
            lci.function = kLayerLinkInfo;
            lci.u.pLayerInfo = links.data();

            VkDeviceCreateInfo wrapped = *pCreateInfo;
            wrapped.pNext = &lci;
            tl_orig_dev_pnext = pCreateInfo->pNext;
            const VkResult r = layer_cd(physicalDevice, &wrapped, pAllocator, pDevice);
            tl_orig_dev_pnext = nullptr;
            if (r == VK_SUCCESS && pDevice && *pDevice != VK_NULL_HANDLE) {
                LogDriver("[OK] [LAYER] In-process chained vkCreateDevice succeeded through %zu layer(s)", n);
                return r;
            }
            LogDriver("[WARN] [LAYER] Chained vkCreateDevice failed (VkResult=%d); falling back to direct loader",
                      int(r));
            g_layer_chain_active = false;
        }
    }
    return TerminatorCreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL ChainedGetInstanceProcAddr(
    VkInstance instance, const char* pName) {
    if (pName) {
        if (std::strcmp(pName, "vkGetInstanceProcAddr") == 0) {
            return reinterpret_cast<PFN_vkVoidFunction>(ChainedGetInstanceProcAddr);
        }
        if (std::strcmp(pName, "vkCreateInstance") == 0) {
            return reinterpret_cast<PFN_vkVoidFunction>(ChainedCreateInstance);
        }
        if (std::strcmp(pName, "vkCreateDevice") == 0) {
            return reinterpret_cast<PFN_vkVoidFunction>(ChainedCreateDevice);
        }
        if (std::strcmp(pName, "vkGetDeviceProcAddr") == 0) {
            return reinterpret_cast<PFN_vkVoidFunction>(ChainedGetDeviceProcAddr);
        }
    }
    if (g_layer_chain_active && !g_chained_layers.empty() && g_chained_layers[0].gipa) {
        PFN_vkVoidFunction fn = g_chained_layers[0].gipa(instance, pName);
        if (fn) return fn;
    }
    return g_base_gipa ? g_base_gipa(instance, pName) : nullptr;
}

DriverRuntimeStatus g_status{};

std::string EnsureTrailingSlash(std::string p) {
    if (!p.empty() && p.back() != '/') p.push_back('/');
    return p;
}

std::string StripTrailingSlash(std::string p) {
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    return p;
}

std::string Trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string SanitizeValue(std::string s) {
    for (char& c : s) {
        if (c == '\r' || c == '\n') c = ' ';
    }
    return Trim(s);
}

std::vector<std::string> SplitDelim(const std::string& s, char delim) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t pos = s.find(delim, start);
        std::string tok = Trim(pos == std::string::npos ? s.substr(start) : s.substr(start, pos - start));
        if (!tok.empty()) out.push_back(std::move(tok));
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return out;
}

std::string SysProp(const char* key) {
    char buf[PROP_VALUE_MAX] = {};
    __system_property_get(key, buf);
    return buf;
}

std::string ResolveUserDriversDirLocked() {
    for (const char* cand : {"/storage/emulated/0/mc3dr/drivers", "/sdcard/mc3dr/drivers"}) {
        struct stat st{};
        if (stat(cand, &st) == 0 && S_ISDIR(st.st_mode)) {
            return cand;
        }
    }
    // Check if parent mc3dr exists and is writable
    for (const char* parent : {"/storage/emulated/0/mc3dr", "/sdcard/mc3dr"}) {
        struct stat st{};
        if (stat(parent, &st) == 0 && S_ISDIR(st.st_mode) && access(parent, W_OK) == 0) {
            return std::string(parent) + "/drivers";
        }
    }
    return "/storage/emulated/0/mc3dr/drivers";
}

std::string UserConfigFilePathLocked() {
    return StripTrailingSlash(ResolveUserDriversDirLocked()) + "/active_driver.cfg";
}

std::string InternalConfigFilePathLocked() {
    if (g_files_dir.empty()) return {};
    return StripTrailingSlash(g_files_dir) + "/custom_driver.cfg";
}

std::string InternalExecDirLocked() {
    if (g_files_dir.empty()) return {};
    return StripTrailingSlash(g_files_dir) + "/custom_drivers/active/";
}

std::string BootGuardPathLocked() {
    if (g_files_dir.empty()) return {};
    return StripTrailingSlash(g_files_dir) + "/custom_driver_booting.flag";
}

void QueryAndroidPathsViaJniIfMissingLocked() {
    if (g_files_dir.empty()) {
        if (const char* p = SDL_GetAndroidInternalStoragePath(); p && p[0]) {
            g_files_dir = StripTrailingSlash(p);
        }
    }
    if (g_cache_dir.empty() || g_native_lib_dir.empty()) {
        auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (env && activity) {
            jclass act_cls = env->GetObjectClass(activity);
            if (g_cache_dir.empty()) {
                jmethodID get_cache = env->GetMethodID(act_cls, "getCacheDir", "()Ljava/io/File;");
                if (!env->ExceptionCheck() && get_cache) {
                    jobject fobj = env->CallObjectMethod(activity, get_cache);
                    if (!env->ExceptionCheck() && fobj) {
                        jclass fcls = env->GetObjectClass(fobj);
                        jmethodID get_abs = env->GetMethodID(fcls, "getAbsolutePath", "()Ljava/lang/String;");
                        if (!env->ExceptionCheck() && get_abs) {
                            auto jdir = static_cast<jstring>(env->CallObjectMethod(fobj, get_abs));
                            if (!env->ExceptionCheck() && jdir) {
                                const char* chars = env->GetStringUTFChars(jdir, nullptr);
                                if (chars && chars[0]) g_cache_dir = StripTrailingSlash(chars);
                                if (chars) env->ReleaseStringUTFChars(jdir, chars);
                                env->DeleteLocalRef(jdir);
                            }
                        }
                        env->DeleteLocalRef(fcls);
                        env->DeleteLocalRef(fobj);
                    }
                }
                if (env->ExceptionCheck()) env->ExceptionClear();
            }
            if (g_native_lib_dir.empty()) {
                jmethodID get_app_info = env->GetMethodID(act_cls, "getApplicationInfo", "()Landroid/content/pm/ApplicationInfo;");
                if (!env->ExceptionCheck() && get_app_info) {
                    jobject app_info = env->CallObjectMethod(activity, get_app_info);
                    if (!env->ExceptionCheck() && app_info) {
                        jclass ai_cls = env->GetObjectClass(app_info);
                        jfieldID fid = env->GetFieldID(ai_cls, "nativeLibraryDir", "Ljava/lang/String;");
                        if (!env->ExceptionCheck() && fid) {
                            auto jdir = static_cast<jstring>(env->GetObjectField(app_info, fid));
                            if (!env->ExceptionCheck() && jdir) {
                                const char* chars = env->GetStringUTFChars(jdir, nullptr);
                                if (chars && chars[0]) {
                                    g_native_lib_dir = StripTrailingSlash(chars);
                                }
                                if (chars) env->ReleaseStringUTFChars(jdir, chars);
                                env->DeleteLocalRef(jdir);
                            }
                        }
                        env->DeleteLocalRef(ai_cls);
                        env->DeleteLocalRef(app_info);
                    }
                }
                if (env->ExceptionCheck()) env->ExceptionClear();
            }
            env->DeleteLocalRef(act_cls);
            env->DeleteLocalRef(activity);
        }
    }
}

void OpenDriverLogLocked() {
    if (g_driver_log_file) return;
    std::vector<std::string> candidates = {
        "/sdcard/mc3dr/driver_log.txt",
        "/storage/emulated/0/mc3dr/driver_log.txt",
    };
    if (!g_files_dir.empty()) {
        candidates.push_back(StripTrailingSlash(g_files_dir) + "/driver_log.txt");
    }
    for (const std::string& p : candidates) {
        std::error_code ec;
        std::filesystem::path fp(p);
        if (fp.has_parent_path()) {
            std::filesystem::create_directories(fp.parent_path(), ec);
        }
        FILE* f = std::fopen(p.c_str(), "wb");
        if (f) {
            g_driver_log_file = f;
            g_driver_log_path = p;
            break;
        }
    }
    if (g_driver_log_file) {
        auto now = std::chrono::system_clock::now();
        std::time_t tt = std::chrono::system_clock::to_time_t(now);
        std::tm tm_now{};
        localtime_r(&tt, &tm_now);
        char ts[64] = {};
        std::strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_now);
        std::fprintf(g_driver_log_file,
                     "============================================================\n"
                     " MC3DR Vulkan Driver Diagnostic Log\n"
                     " Started      : %s\n"
                     " Version      : %s\n"
                     " Build Commit : %s\n"
                     " Device       : %s %s (Android %s, SDK %d)\n"
                     " SoC/ABI      : soc=%s board=%s hw_vulkan=%s\n"
                     " LogPath      : %s\n"
                     "============================================================\n",
                     ts,
                     APP_VERSION_NAME,
                     MC3D_COMMIT,
                     SysProp("ro.product.manufacturer").c_str(),
                     SysProp("ro.product.model").c_str(),
                     SysProp("ro.build.version.release").c_str(),
                     android_get_device_api_level(),
                     SysProp("ro.soc.model").c_str(),
                     SysProp("ro.board.platform").c_str(),
                     SysProp("ro.hardware.vulkan").c_str(),
                     g_driver_log_path.c_str());
        std::fflush(g_driver_log_file);
    }
}

void WriteDriverLogLine(const char* line) {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (!g_driver_log_file) {
        OpenDriverLogLocked();
    }
    auto now = std::chrono::system_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_now{};
    localtime_r(&tt, &tm_now);
    char ts[32] = {};
    std::strftime(ts, sizeof(ts), "%H:%M:%S", &tm_now);
    if (g_driver_log_file) {
        std::fprintf(g_driver_log_file, "[%s.%03d] %s\n", ts, int(ms.count()), line);
        std::fflush(g_driver_log_file);
    }
    __android_log_print(ANDROID_LOG_INFO, "MC3DR_Driver", "%s", line);
}

bool ValidateDriverFilesPresent(const std::string& dir, const DriverConfig& cfg) {
    if (dir.empty()) return false;
    struct stat st{};
    const std::string base = EnsureTrailingSlash(dir);
    if (!cfg.library_name.empty()) {
        const std::string full = base + cfg.library_name;
        return (stat(full.c_str(), &st) == 0 && st.st_size > 0);
    }
    if (!cfg.layer_libs.empty()) {
        auto libs = SplitDelim(cfg.layer_libs, ',');
        if (libs.empty()) return false;
        for (const auto& l : libs) {
            const std::string full = base + l;
            if (stat(full.c_str(), &st) != 0 || st.st_size <= 0) return false;
        }
        return true;
    }
    return false;
}

bool SyncSourceDirToInternalExecLocked(const std::string& src_dir, const std::string& dst_dir) {
    if (src_dir.empty() || dst_dir.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::is_directory(src_dir, ec)) return false;
    std::filesystem::create_directories(dst_dir, ec);
    if (ec) return false;

    bool copied_any = false;
    for (const auto& entry : std::filesystem::directory_iterator(src_dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::filesystem::path src = entry.path();
        const std::filesystem::path dst = std::filesystem::path(dst_dir) / src.filename();
        bool need_copy = true;
        if (std::filesystem::exists(dst, ec)) {
            const auto s_sz = std::filesystem::file_size(src, ec);
            const auto d_sz = std::filesystem::file_size(dst, ec);
            const auto s_mt = std::filesystem::last_write_time(src, ec);
            const auto d_mt = std::filesystem::last_write_time(dst, ec);
            if (!ec && s_sz == d_sz && d_mt >= s_mt) {
                need_copy = false;
            }
        }
        if (need_copy) {
            std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) {
                LogDriver("[WARN] [SYNC] Failed to copy %s -> %s: %s",
                          src.c_str(), dst.c_str(), ec.message().c_str());
                return false;
            }
            copied_any = true;
        }
        const std::string fn = dst.filename().string();
        if (fn.size() > 3 && fn.substr(fn.size() - 3) == ".so") {
            chmod(dst.c_str(), 0755);
        }
    }
    if (copied_any) {
        LogDriver("[INFO] [SYNC] Synced driver files from %s -> %s", src_dir.c_str(), dst_dir.c_str());
    }
    return true;
}

bool ParseConfigFile(const std::string& path, DriverConfig& out) {
    if (path.empty()) return false;
    std::ifstream in(path);
    if (!in.is_open()) return false;
    DriverConfig cfg{};
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = Trim(line.substr(0, eq));
        const std::string v = Trim(line.substr(eq + 1));
        if (k == "use_custom") {
            cfg.use_custom = (v == "1" || v == "true" || v == "TRUE" || v == "yes");
        } else if (k == "driver_dir") {
            cfg.driver_dir = v.empty() ? "" : EnsureTrailingSlash(v);
        } else if (k == "source_dir") {
            cfg.source_dir = v.empty() ? "" : EnsureTrailingSlash(v);
        } else if (k == "library_name") {
            cfg.library_name = v;
        } else if (k == "driver_name") {
            cfg.driver_name = v;
        } else if (k == "driver_version") {
            cfg.driver_version = v;
        } else if (k == "driver_author") {
            cfg.driver_author = v;
        } else if (k == "description") {
            cfg.description = v;
        } else if (k == "zip_name") {
            cfg.zip_name = v;
        } else if (k == "layer_names") {
            cfg.layer_names = v;
        } else if (k == "layer_libs") {
            cfg.layer_libs = v;
        } else if (k == "layer_envs") {
            cfg.layer_envs = v;
        } else if (k == "nramv_lib") {
            cfg.nramv_lib = v;
        }
    }
    out = std::move(cfg);
    return true;
}

bool WriteConfigFile(const std::string& path, const DriverConfig& cfg) {
    if (path.empty()) return false;
    std::error_code ec;
    std::filesystem::path fp(path);
    if (fp.has_parent_path()) {
        std::filesystem::create_directories(fp.parent_path(), ec);
    }
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out << "use_custom=" << (cfg.use_custom ? "1" : "0") << "\n";
        out << "driver_dir=" << SanitizeValue(cfg.driver_dir.empty() ? "" : EnsureTrailingSlash(cfg.driver_dir)) << "\n";
        out << "source_dir=" << SanitizeValue(cfg.source_dir.empty() ? "" : EnsureTrailingSlash(cfg.source_dir)) << "\n";
        out << "library_name=" << SanitizeValue(cfg.library_name) << "\n";
        out << "driver_name=" << SanitizeValue(cfg.driver_name) << "\n";
        out << "driver_version=" << SanitizeValue(cfg.driver_version) << "\n";
        out << "driver_author=" << SanitizeValue(cfg.driver_author) << "\n";
        out << "description=" << SanitizeValue(cfg.description) << "\n";
        out << "zip_name=" << SanitizeValue(cfg.zip_name) << "\n";
        out << "layer_names=" << SanitizeValue(cfg.layer_names) << "\n";
        out << "layer_libs=" << SanitizeValue(cfg.layer_libs) << "\n";
        out << "layer_envs=" << SanitizeValue(cfg.layer_envs) << "\n";
        out << "nramv_lib=" << SanitizeValue(cfg.nramv_lib) << "\n";
        out.flush();
        if (!out.good()) return false;
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        // FAT/FUSE rename fallback
        std::filesystem::copy_file(tmp, path, std::filesystem::copy_options::overwrite_existing, ec);
        std::filesystem::remove(tmp, ec);
        return !ec;
    }
    return true;
}

bool IsUserStorageAccessibleLocked() {
    for (const char* parent : {"/storage/emulated/0/mc3dr", "/sdcard/mc3dr"}) {
        struct stat st{};
        if (stat(parent, &st) == 0 && S_ISDIR(st.st_mode) && access(parent, R_OK) == 0) {
            return true;
        }
    }
    return false;
}

bool WriteConfigToDiskLocked(const DriverConfig& cfg) {
    const std::string user_cfg = UserConfigFilePathLocked();
    const std::string int_cfg = InternalConfigFilePathLocked();
    std::error_code ec;
    if (!cfg.use_custom && !cfg.HasPackage()) {
        if (!user_cfg.empty()) std::filesystem::remove(user_cfg, ec);
        if (!int_cfg.empty()) std::filesystem::remove(int_cfg, ec);
        return true;
    }
    const bool ok_user = WriteConfigFile(user_cfg, cfg);
    if (ok_user) {
        // Keep mc3dr/drivers/active_driver.cfg as the single source of truth whenever shared storage
        // is writable, so deleting active_driver.cfg always reverts to System Stock Driver.
        if (!int_cfg.empty()) std::filesystem::remove(int_cfg, ec);
        return true;
    }
    return WriteConfigFile(int_cfg, cfg);
}

DriverConfig ReadAndSyncConfigFromDiskLocked() {
    DriverConfig cfg{};
    const std::string user_cfg_path = UserConfigFilePathLocked();
    const std::string int_cfg_path = InternalConfigFilePathLocked();
    const bool has_user_cfg = ParseConfigFile(user_cfg_path, cfg);
    if (!has_user_cfg) {
        if (IsUserStorageAccessibleLocked()) {
            // Shared storage mc3dr/ IS accessible, yet mc3dr/drivers/active_driver.cfg is absent
            // (deleted by user or never configured). Wipe any stale internal config/cache from
            // earlier builds and revert cleanly to System (Stock) Driver!
            std::error_code ec;
            const bool had_stale_int = !int_cfg_path.empty() && std::filesystem::exists(int_cfg_path, ec);
            const std::string exec_dir = InternalExecDirLocked();
            const bool had_stale_exec = !exec_dir.empty() && std::filesystem::exists(exec_dir, ec);
            if (had_stale_int || had_stale_exec) {
                LogDriver("[INFO] [SYNC] active_driver.cfg missing from mc3dr/drivers (removed by user) - wiping internal cache and reverting to System Driver");
                if (!int_cfg_path.empty()) std::filesystem::remove(int_cfg_path, ec);
                if (!exec_dir.empty()) std::filesystem::remove_all(exec_dir, ec);
                const std::string guard = BootGuardPathLocked();
                if (!guard.empty()) std::filesystem::remove(guard, ec);
            }
            return DriverConfig{};
        }
        if (!ParseConfigFile(int_cfg_path, cfg)) {
            return DriverConfig{};
        }
    }

    // Source of truth check: if the driver was saved inside mc3dr/drivers/ and the user deleted
    // mc3dr/drivers or deleted that driver folder, IMMEDIATELY wipe the internal exec copy and
    // revert to System (Stock) Driver!
    if (!cfg.source_dir.empty()) {
        if (!ValidateDriverFilesPresent(cfg.source_dir, cfg)) {
            LogDriver("[INFO] [SYNC] Driver missing from %s (deleted by user) - clearing cache and reverting to System Driver",
                      cfg.source_dir.c_str());
            std::error_code ec;
            const std::string exec_dir = InternalExecDirLocked();
            if (!exec_dir.empty()) std::filesystem::remove_all(exec_dir, ec);
            if (!int_cfg_path.empty()) std::filesystem::remove(int_cfg_path, ec);
            if (!user_cfg_path.empty()) std::filesystem::remove(user_cfg_path, ec);
            const std::string guard = BootGuardPathLocked();
            if (!guard.empty()) std::filesystem::remove(guard, ec);
            return DriverConfig{};
        }
        // Ensure private internal exec dir is synced with mc3dr/drivers/<pkg>/
        const std::string exec_dir = cfg.driver_dir.empty() ? InternalExecDirLocked() : cfg.driver_dir;
        if (!exec_dir.empty()) {
            cfg.driver_dir = EnsureTrailingSlash(exec_dir);
            SyncSourceDirToInternalExecLocked(cfg.source_dir, exec_dir);
        }
    }

    if (!ValidateDriverFilesPresent(cfg.driver_dir, cfg)) {
        return DriverConfig{};
    }
    return cfg;
}

void UpdatePendingRestartLocked() {
    const DriverConfig& a = g_status.active_cfg;
    const DriverConfig& p = g_status.pending_cfg;
    const bool mode_diff = (g_status.active_is_custom != p.use_custom);
    const bool pkg_diff = p.use_custom &&
                          (a.source_dir != p.source_dir ||
                           a.driver_dir != p.driver_dir ||
                           a.library_name != p.library_name ||
                           a.layer_names != p.layer_names ||
                           a.driver_name != p.driver_name);
    g_status.pending_restart = mode_diff || pkg_diff;
}

void SetupCustomCompanionLibsAndEnvLocked(const DriverConfig& cfg) {
    const std::string custom_dir = StripTrailingSlash(cfg.driver_dir);
    if (!custom_dir.empty() && (!cfg.layer_names.empty() || !cfg.layer_libs.empty())) {
        setenv("VK_LAYER_PATH", custom_dir.c_str(), 1);
        setenv("VK_ADD_LAYER_PATH", custom_dir.c_str(), 1);
        LogDriver("[INFO] [LAYER] Set VK_LAYER_PATH=%s (layers=%s libs=%s)",
                  custom_dir.c_str(), cfg.layer_names.c_str(), cfg.layer_libs.c_str());
    }
    // Redirect Layer Helix & Vortek Xclipse cache paths into writable app cacheDir (never /data/local/tmp)
    if (!g_cache_dir.empty() && !cfg.layer_libs.empty()) {
        std::error_code ec;
        const std::string helix_pipe = g_cache_dir + "/helix_cache/pipeline";
        const std::string helix_tex = g_cache_dir + "/helix_cache/texture";
        const std::string vortek_dir = g_cache_dir + "/vortek_cache";
        std::filesystem::create_directories(helix_pipe, ec);
        std::filesystem::create_directories(helix_tex, ec);
        std::filesystem::create_directories(vortek_dir, ec);
        setenv("PERFCACHE_PIPELINE_CACHE_DIR", helix_pipe.c_str(), 0);
        setenv("PERFCACHE_TEXTURE_CACHE_DIR", helix_tex.c_str(), 0);
        setenv("PERFCACHE_DRIVER_VERSIONED_CACHE", "1", 0);
        setenv("VORTEK_XCLIPSE_CACHE_DIR", vortek_dir.c_str(), 0);
        const std::string vortek_pipe = vortek_dir + "/pipeline.bin";
        setenv("VORTEK_XCLIPSE_PIPELINE_CACHE_PATH", vortek_pipe.c_str(), 0);
    }
    for (const auto& pair : SplitDelim(cfg.layer_envs, ';')) {
        const size_t eq = pair.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        const std::string k = Trim(pair.substr(0, eq));
        const std::string v = Trim(pair.substr(eq + 1));
        if (!k.empty()) {
            setenv(k.c_str(), v.c_str(), 1);
            LogDriver("[INFO] [LAYER] Set env %s=%s", k.c_str(), v.c_str());
        }
    }
    if (!cfg.nramv_lib.empty() && !cfg.driver_dir.empty()) {
        const std::string nramv_path = EnsureTrailingSlash(cfg.driver_dir) + cfg.nramv_lib;
        struct stat st{};
        if (stat(nramv_path.c_str(), &st) == 0 && st.st_size > 0) {
            void* nh = dlopen(nramv_path.c_str(), RTLD_NOW | RTLD_GLOBAL);
            if (nh) {
                g_nramv_handle = nh;
                auto p_ver = reinterpret_cast<PFN_nramv_version>(dlsym(nh, "nramv_version"));
                auto p_init = reinterpret_cast<PFN_nramv_init>(dlsym(nh, "nramv_init"));
                auto p_prof = reinterpret_cast<PFN_nramv_apply_profile>(dlsym(nh, "nramv_apply_profile"));
                g_nramv_flush = reinterpret_cast<PFN_nramv_flush>(dlsym(nh, "nramv_flush"));
                const char* ver_str = p_ver ? p_ver() : "unknown";
                int init_rc = p_init ? p_init() : -99;
                int prof_rc = (init_rc == 0 && p_prof) ? p_prof(1) : -99;  // 1 = MEDIUM (meta.json defaultProfile)
                LogDriver("[OK] [NRAMV] Loaded %s (%lld bytes) v%s init=%d profile(MEDIUM)=%d flush=%s",
                          nramv_path.c_str(), static_cast<long long>(st.st_size),
                          ver_str ? ver_str : "unknown", init_rc, prof_rc,
                          g_nramv_flush ? "ready" : "none");
            } else {
                const char* err = dlerror();
                LogDriver("[WARN] [NRAMV] Failed to preload %s: %s",
                          nramv_path.c_str(), err ? err : "unknown");
            }
        }
    }
}

void LoadInProcessCustomLayersLocked(const DriverConfig& cfg) {
    if (cfg.layer_libs.empty() || cfg.driver_dir.empty() || !g_vk_gipa) return;
    const std::string dir = EnsureTrailingSlash(cfg.driver_dir);
    for (const auto& lib_name : SplitDelim(cfg.layer_libs, ',')) {
        if (lib_name.empty()) continue;
        const std::string full = dir + lib_name;
        struct stat st{};
        if (stat(full.c_str(), &st) != 0 || st.st_size <= 0) {
            LogDriver("[WARN] [LAYER] Layer .so missing: %s", full.c_str());
            continue;
        }
        void* lh = dlopen(full.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!lh) {
            const char* err = dlerror();
            LogDriver("[WARN] [LAYER] dlopen(%s) failed: %s", full.c_str(), err ? err : "unknown");
            continue;
        }
        PFN_vkGetInstanceProcAddr lgipa = nullptr;
        PFN_vkGetDeviceProcAddr lgdpa = nullptr;
        auto neg_fn = reinterpret_cast<PFN_vkNegotiateLoaderLayerInterfaceVersion>(
            dlsym(lh, "vkNegotiateLoaderLayerInterfaceVersion"));
        if (neg_fn) {
            NegotiateLayerInterface neg{};
            neg.sType = 1u;  // LAYER_NEGOTIATE_INTERFACE_STRUCT
            neg.pNext = nullptr;
            neg.loaderLayerInterfaceVersion = 2u;
            const VkResult nr = neg_fn(&neg);
            if (nr == VK_SUCCESS) {
                lgipa = neg.pfnGetInstanceProcAddr;
                lgdpa = neg.pfnGetDeviceProcAddr;
                LogDriver("[OK] [LAYER] Negotiated %s (iface v%u, gipa=%p, gdpa=%p)",
                          lib_name.c_str(), neg.loaderLayerInterfaceVersion,
                          reinterpret_cast<void*>(lgipa), reinterpret_cast<void*>(lgdpa));
            } else {
                LogDriver("[WARN] [LAYER] vkNegotiateLoaderLayerInterfaceVersion(%s) returned %d",
                          lib_name.c_str(), int(nr));
            }
        }
        if (!lgipa) {
            lgipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(lh, "vkGetInstanceProcAddr"));
        }
        if (!lgdpa) {
            lgdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(dlsym(lh, "vkGetDeviceProcAddr"));
        }
        if (lgipa) {
            ChainedLayer cl{};
            cl.handle = lh;
            cl.lib_name = lib_name;
            cl.gipa = lgipa;
            cl.gdpa = lgdpa;
            g_chained_layers.push_back(std::move(cl));
        } else {
            LogDriver("[WARN] [LAYER] %s has no vkGetInstanceProcAddr; unloading", lib_name.c_str());
            dlclose(lh);
        }
    }
    if (!g_chained_layers.empty()) {
        g_base_gipa = g_vk_gipa;
        g_layer_chain_active = true;
        g_vk_gipa = ChainedGetInstanceProcAddr;
        if (g_status.active_loader_mode == "Custom (AdrenoTools)") {
            g_status.active_loader_mode = "Custom (AdrenoTools + Layer)";
        } else {
            g_status.active_loader_mode = "Custom Layer (In-Process)";
        }
        LogDriver("[OK] [LAYER] Activated in-process Khronos layer chain (%zu layer(s), mode=%s)",
                  g_chained_layers.size(), g_status.active_loader_mode.c_str());
    }
}

const char* VkFormatName(VkFormat fmt) {
    switch (fmt) {
        case VK_FORMAT_B8G8R8A8_UNORM: return "VK_FORMAT_B8G8R8A8_UNORM";
        case VK_FORMAT_R8G8B8A8_UNORM: return "VK_FORMAT_R8G8B8A8_UNORM";
        case VK_FORMAT_B8G8R8A8_SRGB: return "VK_FORMAT_B8G8R8A8_SRGB";
        case VK_FORMAT_R8G8B8A8_SRGB: return "VK_FORMAT_R8G8B8A8_SRGB";
        case VK_FORMAT_D24_UNORM_S8_UINT: return "VK_FORMAT_D24_UNORM_S8_UINT";
        case VK_FORMAT_D32_SFLOAT_S8_UINT: return "VK_FORMAT_D32_SFLOAT_S8_UINT";
        case VK_FORMAT_D32_SFLOAT: return "VK_FORMAT_D32_SFLOAT";
        default: return "VK_FORMAT_OTHER";
    }
}

const char* VkPresentModeName(VkPresentModeKHR m) {
    switch (m) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
        case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX";
        case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
        default: return "OTHER";
    }
}

const char* VkTransformName(VkSurfaceTransformFlagBitsKHR t) {
    switch (t) {
        case VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR: return "IDENTITY";
        case VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR: return "ROTATE_90";
        case VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR: return "ROTATE_180";
        case VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR: return "ROTATE_270";
        default: return "OTHER";
    }
}

const char* VkDeviceTypeName(VkPhysicalDeviceType t) {
    switch (t) {
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return "INTEGRATED_GPU";
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return "DISCRETE_GPU";
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return "VIRTUAL_GPU";
        case VK_PHYSICAL_DEVICE_TYPE_CPU: return "CPU";
        default: return "OTHER";
    }
}

}  // namespace

void SetAndroidPaths(const char* files_dir, const char* cache_dir, const char* native_lib_dir) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (files_dir && files_dir[0]) g_files_dir = StripTrailingSlash(files_dir);
    if (cache_dir && cache_dir[0]) g_cache_dir = StripTrailingSlash(cache_dir);
    if (native_lib_dir && native_lib_dir[0]) g_native_lib_dir = StripTrailingSlash(native_lib_dir);
}

void LogDriver(const char* fmt, ...) {
    char buf[1536];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    WriteDriverLogLine(buf);
}

void FlushDriverLog() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_driver_log_file) std::fflush(g_driver_log_file);
}

void OnTrimMemory(int level) {
    if (g_nramv_flush) {
        const int rc = g_nramv_flush();
        LogDriver("[INFO] [NRAMV] onTrimMemory(level=%d) -> nramv_flush() rc=%d", level, rc);
    }
}

bool InitLoader() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_init_attempted) return g_init_ok;
    g_init_attempted = true;

    QueryAndroidPathsViaJniIfMissingLocked();
    {
        std::lock_guard<std::mutex> llock(g_log_mutex);
        OpenDriverLogLocked();
        g_status.driver_log_path = g_driver_log_path;
    }
    g_status.user_drivers_dir = ResolveUserDriversDirLocked();

    LogDriver("[INFO] [INIT] files_dir=%s", g_files_dir.empty() ? "(empty)" : g_files_dir.c_str());
    LogDriver("[INFO] [INIT] cache_dir=%s", g_cache_dir.empty() ? "(empty)" : g_cache_dir.c_str());
    LogDriver("[INFO] [INIT] native_lib_dir=%s", g_native_lib_dir.empty() ? "(empty)" : g_native_lib_dir.c_str());
    LogDriver("[INFO] [INIT] user_drivers_dir=%s", g_status.user_drivers_dir.c_str());

    DriverConfig cfg = ReadAndSyncConfigFromDiskLocked();
    g_status.active_cfg = cfg;
    g_status.pending_cfg = cfg;

    LogDriver("[INFO] [CFG] use_custom=%d name=\"%s\" ver=\"%s\" author=\"%s\" zip=\"%s\" icd=\"%s\" layers=\"%s\" nramv=\"%s\" src=\"%s\" exec=\"%s\"",
              cfg.use_custom ? 1 : 0,
              cfg.driver_name.c_str(),
              cfg.driver_version.c_str(),
              cfg.driver_author.c_str(),
              cfg.zip_name.c_str(),
              cfg.library_name.c_str(),
              cfg.layer_names.c_str(),
              cfg.nramv_lib.c_str(),
              cfg.source_dir.c_str(),
              cfg.driver_dir.c_str());

    // Crash-guard check: if a previous boot crashed inside custom Vulkan driver initialization,
    // automatically fall back to the stock system driver so the user is never soft-locked.
    bool attempt_custom = cfg.use_custom && cfg.HasPackage();
    const std::string guard_path = BootGuardPathLocked();
    if (attempt_custom && !guard_path.empty()) {
        struct stat st{};
        if (stat(guard_path.c_str(), &st) == 0) {
            LogDriver("[WARN] [SAFETY] Previous boot did not finish Vulkan init with custom driver \"%s\" - auto-falling back to System Driver!",
                      cfg.driver_name.empty() ? cfg.library_name.c_str() : cfg.driver_name.c_str());
            LOGE("vkdrv: previous custom driver boot crashed; falling back to stock system Vulkan driver");
            std::error_code ec;
            std::filesystem::remove(guard_path, ec);
            attempt_custom = false;
            g_status.auto_fallback_crash_guard = true;
            g_status.custom_load_failed = true;
            g_status.last_error = "Previous boot crashed with custom driver; reverted to System";
            g_status.pending_cfg.use_custom = false;
            WriteConfigToDiskLocked(g_status.pending_cfg);
        }
    }

    const bool is_layer_only_pkg = attempt_custom && cfg.library_name.empty() && !cfg.layer_names.empty();

    if (attempt_custom) {
        if (!guard_path.empty()) {
            std::ofstream gf(guard_path, std::ios::binary | std::ios::trunc);
            if (gf.is_open()) {
                gf << (cfg.library_name.empty() ? cfg.layer_names : cfg.library_name) << "\n";
                gf.flush();
            }
        }
        SetupCustomCompanionLibsAndEnvLocked(cfg);
    }

    if (attempt_custom && !is_layer_only_pkg) {
        const std::string hook_dir = EnsureTrailingSlash(g_native_lib_dir);
        const std::string custom_dir = EnsureTrailingSlash(cfg.driver_dir);
        const std::string full_so = custom_dir + cfg.library_name;

        struct stat st_hook{};
        struct stat st_so{};
        const std::string main_hook_path = hook_dir + "libmain_hook.so";
        const std::string hook_impl_path = hook_dir + "libhook_impl.so";
        const bool has_main_hook = !g_native_lib_dir.empty() && (stat(main_hook_path.c_str(), &st_hook) == 0);
        const bool has_hook_impl = !g_native_lib_dir.empty() && (stat(hook_impl_path.c_str(), &st_hook) == 0);
        const bool has_custom_so = (stat(full_so.c_str(), &st_so) == 0 && st_so.st_size > 0);

        LogDriver("[INFO] [CUSTOM] Pre-flight check: custom_so=%s (%lld bytes) libmain_hook=%d libhook_impl=%d",
                  full_so.c_str(),
                  has_custom_so ? static_cast<long long>(st_so.st_size) : 0LL,
                  has_main_hook ? 1 : 0,
                  has_hook_impl ? 1 : 0);

        if (!has_custom_so) {
            g_status.custom_load_failed = true;
            g_status.last_error = "Custom driver .so missing on disk";
            LogDriver("[ERROR] [CUSTOM] %s: %s", g_status.last_error.c_str(), full_so.c_str());
        } else if (!has_main_hook || !has_hook_impl) {
            g_status.custom_load_failed = true;
            g_status.last_error = "AdrenoTools hook libs missing from nativeLibraryDir";
            LogDriver("[ERROR] [CUSTOM] %s (hook_dir=%s)", g_status.last_error.c_str(), hook_dir.c_str());
        } else {
            const std::string tmp_dir = g_cache_dir.empty() ? "" : EnsureTrailingSlash(g_cache_dir + "/adrenotools_tmp");
            if (!tmp_dir.empty()) {
                std::error_code ec;
                std::filesystem::create_directories(tmp_dir, ec);
            }
            LogDriver("[INFO] [CUSTOM] Calling adrenotools_open_libvulkan(RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM, tmp=%s, hook=%s, dir=%s, lib=%s)",
                      tmp_dir.empty() ? "nullptr" : tmp_dir.c_str(),
                      hook_dir.c_str(),
                      custom_dir.c_str(),
                      cfg.library_name.c_str());

            void* handle = adrenotools_open_libvulkan(
                RTLD_NOW,
                ADRENOTOOLS_DRIVER_CUSTOM,
                tmp_dir.empty() ? nullptr : tmp_dir.c_str(),
                hook_dir.c_str(),
                custom_dir.c_str(),
                cfg.library_name.c_str(),
                nullptr,
                nullptr);

            if (handle) {
                auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(handle, "vkGetInstanceProcAddr"));
                if (gipa) {
                    g_vk_handle = handle;
                    g_vk_gipa = gipa;
                    g_status.active_is_custom = true;
                    g_status.active_loader_mode = "Custom (AdrenoTools)";
                    g_status.active_driver_label = cfg.driver_name.empty() ? cfg.library_name : cfg.driver_name;
                    if (!cfg.driver_version.empty() &&
                        g_status.active_driver_label.find(cfg.driver_version) == std::string::npos) {
                        g_status.active_driver_label += " " + cfg.driver_version;
                    }
                    LogDriver("[OK] [CUSTOM] adrenotools_open_libvulkan succeeded! handle=%p vkGetInstanceProcAddr=%p",
                              handle, reinterpret_cast<void*>(gipa));
                } else {
                    const char* err = dlerror();
                    g_status.custom_load_failed = true;
                    g_status.last_error = "vkGetInstanceProcAddr missing in custom driver";
                    LogDriver("[ERROR] [CUSTOM] dlsym(vkGetInstanceProcAddr) failed: %s", err ? err : "unknown");
                    dlclose(handle);
                }
            } else {
                const char* err = dlerror();
                g_status.custom_load_failed = true;
                g_status.last_error = std::string("adrenotools load failed: ") + (err ? err : "unsupported device or ABI");
                LogDriver("[ERROR] [CUSTOM] adrenotools_open_libvulkan returned nullptr (dlerror=%s)",
                          err ? err : "none");
            }
            if (!g_vk_gipa && !guard_path.empty()) {
                std::error_code ec;
                std::filesystem::remove(guard_path, ec);
            }
        }
    }

    if (!g_vk_gipa) {
        const bool was_fallback = (!is_layer_only_pkg) && (attempt_custom || g_status.auto_fallback_crash_guard);
        LogDriver("[INFO] [SYSTEM] Opening system libvulkan.so via dlopen (layer_only=%d fallback=%d)",
                  is_layer_only_pkg ? 1 : 0, was_fallback ? 1 : 0);
        void* handle = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
        if (!handle) {
            handle = dlopen("/system/lib64/libvulkan.so", RTLD_NOW | RTLD_LOCAL);
        }
        if (!handle) {
            const char* err = dlerror();
            g_status.last_error = std::string("dlopen(libvulkan.so) failed: ") + (err ? err : "unknown");
            LogDriver("[FATAL] [SYSTEM] %s", g_status.last_error.c_str());
            LOGE("vkdrv: %s", g_status.last_error.c_str());
            g_init_ok = false;
            return false;
        }
        auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(handle, "vkGetInstanceProcAddr"));
        if (!gipa) {
            const char* err = dlerror();
            g_status.last_error = std::string("dlsym(vkGetInstanceProcAddr) failed: ") + (err ? err : "unknown");
            LogDriver("[FATAL] [SYSTEM] %s", g_status.last_error.c_str());
            LOGE("vkdrv: %s", g_status.last_error.c_str());
            dlclose(handle);
            g_init_ok = false;
            return false;
        }
        g_vk_handle = handle;
        g_vk_gipa = gipa;
        if (is_layer_only_pkg) {
            g_status.active_is_custom = true;
            g_status.active_loader_mode = "Custom Layer (Stock ICD)";
            g_status.active_driver_label = cfg.driver_name.empty() ? cfg.layer_names : cfg.driver_name;
        } else {
            g_status.active_is_custom = false;
            g_status.active_loader_mode = was_fallback ? "System (Fallback)" : "System (Stock)";
            g_status.active_driver_label = was_fallback ? "System Driver (Fallback)" : "System Driver";
        }
        LogDriver("[OK] [SYSTEM] Loaded system libvulkan.so handle=%p vkGetInstanceProcAddr=%p mode=%s",
                  handle, reinterpret_cast<void*>(gipa), g_status.active_loader_mode.c_str());
    }

    if (attempt_custom && !cfg.layer_libs.empty() && !g_status.auto_fallback_crash_guard && !g_status.custom_load_failed) {
        LoadInProcessCustomLayersLocked(cfg);
    }

    volkInitializeCustom(g_vk_gipa);
    g_status.loader_initialized = true;
    UpdatePendingRestartLocked();

    const uint32_t inst_ver = volkGetInstanceVersion();
    LogDriver("[OK] [VOLK] volkInitializeCustom complete; loader instance version=%u.%u.%u",
              VK_API_VERSION_MAJOR(inst_ver),
              VK_API_VERSION_MINOR(inst_ver),
              VK_API_VERSION_PATCH(inst_ver));
    LOGR("vkdrv: loader=%s active=\"%s\" log=%s",
         g_status.active_loader_mode.c_str(),
         g_status.active_driver_label.c_str(),
         g_status.driver_log_path.c_str());

    g_init_ok = true;
    return true;
}

PFN_vkGetInstanceProcAddr GetInstanceProcAddr() {
    if (!g_init_attempted) InitLoader();
    return g_vk_gipa;
}

std::vector<std::string> GetRequestedLayers() {
    std::lock_guard<std::mutex> lock(g_mutex);
    // When our in-process Khronos layer chain already loaded the package's layer .so directly,
    // do not pass them to stock libvulkan.so's ppEnabledLayerNames (which ignores VK_LAYER_PATH on Android).
    if (g_layer_chain_active) {
        return {};
    }
    if (!g_status.active_is_custom || g_status.active_cfg.layer_names.empty()) {
        return {};
    }
    return SplitDelim(g_status.active_cfg.layer_names, ',');
}

void MarkBootHealthy() {
    std::lock_guard<std::mutex> lock(g_mutex);
    const std::string guard_path = BootGuardPathLocked();
    if (!guard_path.empty()) {
        std::error_code ec;
        if (std::filesystem::remove(guard_path, ec)) {
            LogDriver("[OK] [HEALTH] Vulkan backend initialized cleanly - custom driver boot guard cleared");
        }
    }
}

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
                              VkFormat depth_fmt) {
    std::string drv_name;
    std::string drv_info;
    uint32_t drv_id = 0;
    VkConformanceVersion conf{};
    bool has_drv_props = false;

    bool can_query_drv_props = (props.apiVersion >= VK_API_VERSION_1_2);
    if (!can_query_drv_props && pd != VK_NULL_HANDLE && vkEnumerateDeviceExtensionProperties) {
        uint32_t ext_n = 0;
        if (vkEnumerateDeviceExtensionProperties(pd, nullptr, &ext_n, nullptr) == VK_SUCCESS && ext_n > 0) {
            std::vector<VkExtensionProperties> exts(ext_n);
            if (vkEnumerateDeviceExtensionProperties(pd, nullptr, &ext_n, exts.data()) == VK_SUCCESS) {
                for (const auto& e : exts) {
                    if (std::strcmp(e.extensionName, VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME) == 0) {
                        can_query_drv_props = true;
                        break;
                    }
                }
            }
        }
    }

    if (can_query_drv_props && instance != VK_NULL_HANDLE && pd != VK_NULL_HANDLE && vkGetPhysicalDeviceProperties2) {
        VkPhysicalDeviceDriverProperties dp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &dp};
        vkGetPhysicalDeviceProperties2(pd, &p2);
        if (dp.driverName[0] != '\0' || dp.driverInfo[0] != '\0') {
            drv_name = dp.driverName;
            drv_info = dp.driverInfo;
            drv_id = static_cast<uint32_t>(dp.driverID);
            conf = dp.conformanceVersion;
            has_drv_props = true;
        }
    }

    char api_buf[32];
    std::snprintf(api_buf, sizeof(api_buf), "Vulkan %u.%u.%u",
                  VK_API_VERSION_MAJOR(props.apiVersion),
                  VK_API_VERSION_MINOR(props.apiVersion),
                  VK_API_VERSION_PATCH(props.apiVersion));

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status.gpu_name = props.deviceName;
        g_status.vk_api_str = api_buf;
        g_status.vendor_id = props.vendorID;
        g_status.device_id = props.deviceID;
        g_status.driver_version_raw = props.driverVersion;
        g_status.vk_driver_name = drv_name;
        g_status.vk_driver_info = drv_info;
    }

    LogDriver("[INFO] [GPU] Selected Device: %s", props.deviceName);
    LogDriver("[INFO] [GPU] Type=%s Vendor=0x%04X Device=0x%04X API=%s (negotiated %u.%u) RawDriverVer=0x%08X",
              VkDeviceTypeName(props.deviceType),
              props.vendorID, props.deviceID,
              api_buf,
              VK_API_VERSION_MAJOR(negotiated_api),
              VK_API_VERSION_MINOR(negotiated_api),
              props.driverVersion);
    if (has_drv_props) {
        LogDriver("[INFO] [DRIVER] driverID=%u driverName=\"%s\" driverInfo=\"%s\" conformance=%u.%u.%u.%u",
                  drv_id, drv_name.c_str(), drv_info.c_str(),
                  conf.major, conf.minor, conf.subminor, conf.patch);
    } else {
        LogDriver("[INFO] [DRIVER] VkPhysicalDeviceDriverProperties not reported by driver");
    }

    LogDriver("[INFO] [FEATURES] bc=%d dynamicRendering=%d timelineSemaphore=%d powervrQuirk=%d panvkQuirk=%d colorFmt=%s depthFmt=%s",
              bc_ok ? 1 : 0, dynamic_ok ? 1 : 0, timeline_ok ? 1 : 0,
              is_powervr ? 1 : 0, is_panvk ? 1 : 0,
              VkFormatName(color_fmt), VkFormatName(depth_fmt));
    LogDriver("[INFO] [LIMITS] maxImageDim2D=%u maxTexelBuf=%u maxBoundDescSets=%u maxUboRange=%u "
              "minUboAlign=%llu bufCopyOffAlign=%llu bufCopyRowAlign=%llu maxAniso=%.1f",
              props.limits.maxImageDimension2D,
              props.limits.maxTexelBufferElements,
              props.limits.maxBoundDescriptorSets,
              props.limits.maxUniformBufferRange,
              static_cast<unsigned long long>(props.limits.minUniformBufferOffsetAlignment),
              static_cast<unsigned long long>(props.limits.optimalBufferCopyOffsetAlignment),
              static_cast<unsigned long long>(props.limits.optimalBufferCopyRowPitchAlignment),
              props.limits.maxSamplerAnisotropy);

    if (pd != VK_NULL_HANDLE && vkGetPhysicalDeviceMemoryProperties) {
        VkPhysicalDeviceMemoryProperties mp{};
        vkGetPhysicalDeviceMemoryProperties(pd, &mp);
        for (uint32_t i = 0; i < mp.memoryHeapCount; ++i) {
            LogDriver("[INFO] [MEM] Heap[%u]: %llu MB flags=0x%X%s",
                      i,
                      static_cast<unsigned long long>(mp.memoryHeaps[i].size >> 20),
                      mp.memoryHeaps[i].flags,
                      (mp.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) ? " (DEVICE_LOCAL)" : "");
        }
    }

    std::string ext_list;
    for (size_t i = 0; i < enabled_dev_exts.size(); ++i) {
        if (i > 0) ext_list += ", ";
        ext_list += enabled_dev_exts[i];
    }
    LogDriver("[INFO] [EXTS] Enabled device extensions (%zu): %s", enabled_dev_exts.size(), ext_list.c_str());
}

void OnSwapchainCreated(uint32_t width,
                        uint32_t height,
                        VkFormat fmt,
                        VkPresentModeKHR mode,
                        uint32_t img_count,
                        VkSurfaceTransformFlagBitsKHR pre_transform,
                        const std::vector<VkPresentModeKHR>& avail_modes) {
    std::string modes_str;
    for (size_t i = 0; i < avail_modes.size(); ++i) {
        if (i > 0) modes_str += ", ";
        modes_str += VkPresentModeName(avail_modes[i]);
    }
    LogDriver("[INFO] [SWAPCHAIN] %ux%u format=%s presentMode=%s images=%u preTransform=%s (avail: %s)",
              width, height,
              VkFormatName(fmt),
              VkPresentModeName(mode),
              img_count,
              VkTransformName(pre_transform),
              modes_str.c_str());
}

DriverRuntimeStatus GetStatus() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_status;
}

void SetPendingUseCustom(bool use_custom) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (use_custom && !g_status.pending_cfg.HasPackage()) {
        g_status.last_import_notice = "Import a driver .zip first";
        return;
    }
    g_status.pending_cfg.use_custom = use_custom;
    UpdatePendingRestartLocked();
    LogDriver("[INFO] [UI] Selected driver mode -> %s (pending_restart=%d, saved on Apply & Restart)",
              use_custom ? "Custom Driver" : "System Driver",
              g_status.pending_restart ? 1 : 0);
}

bool SavePendingConfig() {
    std::lock_guard<std::mutex> lock(g_mutex);
    QueryAndroidPathsViaJniIfMissingLocked();
    const bool ok = WriteConfigToDiskLocked(g_status.pending_cfg);
    UpdatePendingRestartLocked();
    LogDriver("[INFO] [CFG] Apply & Save config ok=%d use_custom=%d icd=%s layers=%s src=%s",
              ok ? 1 : 0,
              g_status.pending_cfg.use_custom ? 1 : 0,
              g_status.pending_cfg.library_name.c_str(),
              g_status.pending_cfg.layer_names.c_str(),
              g_status.pending_cfg.source_dir.c_str());
    FlushDriverLog();
    return ok;
}

void ClearCustomDriver() {
    std::lock_guard<std::mutex> lock(g_mutex);
    QueryAndroidPathsViaJniIfMissingLocked();
    std::error_code ec;
    if (!g_status.pending_cfg.source_dir.empty()) {
        std::filesystem::remove_all(StripTrailingSlash(g_status.pending_cfg.source_dir), ec);
    }
    const std::string user_dir = ResolveUserDriversDirLocked();
    if (!user_dir.empty() && std::filesystem::is_directory(user_dir, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(user_dir, ec)) {
            std::filesystem::remove_all(entry.path(), ec);
        }
    }
    const std::string exec_dir = InternalExecDirLocked();
    if (!exec_dir.empty()) std::filesystem::remove_all(exec_dir, ec);
    const std::string guard = BootGuardPathLocked();
    if (!guard.empty()) std::filesystem::remove(guard, ec);

    g_status.pending_cfg = DriverConfig{};
    g_status.last_error.clear();
    g_status.last_import_notice = "Deleted from mc3dr/drivers (System selected)";
    WriteConfigToDiskLocked(g_status.pending_cfg);
    UpdatePendingRestartLocked();
    LogDriver("[INFO] [UI] Deleted custom driver from mc3dr/drivers & cache; reverted to System Driver");
}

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
                            const char* error_msg) {
    std::lock_guard<std::mutex> lock(g_mutex);
    QueryAndroidPathsViaJniIfMissingLocked();
    if (!ok) {
        g_status.last_import_notice = (error_msg && error_msg[0]) ? error_msg : "Custom driver import failed";
        LogDriver("[ERROR] [IMPORT] %s", g_status.last_import_notice.c_str());
        return;
    }
    DriverConfig cfg{};
    cfg.use_custom = true;
    cfg.driver_dir = (driver_dir && driver_dir[0]) ? EnsureTrailingSlash(driver_dir) : "";
    cfg.source_dir = (source_dir && source_dir[0]) ? EnsureTrailingSlash(source_dir) : "";
    cfg.library_name = library_name ? library_name : "";
    cfg.layer_names = layer_names ? layer_names : "";
    cfg.layer_libs = layer_libs ? layer_libs : "";
    cfg.layer_envs = layer_envs ? layer_envs : "";
    cfg.nramv_lib = nramv_lib ? nramv_lib : "";
    cfg.driver_name = (driver_name && driver_name[0])
                          ? driver_name
                          : (!cfg.library_name.empty() ? cfg.library_name : cfg.layer_names);
    cfg.driver_version = driver_version ? driver_version : "";
    cfg.driver_author = driver_author ? driver_author : "";
    cfg.description = description ? description : "";
    cfg.zip_name = zip_name ? zip_name : "";

    // Stage in pending_cfg ONLY (do NOT commit use_custom=1 to disk until user taps Apply & Restart,
    // so importing never silently activates or triggers an unintended boot switch!)
    g_status.pending_cfg = cfg;
    g_status.last_error.clear();
    g_status.last_import_notice = "Saved to mc3dr/drivers - tap Apply & Restart";
    const std::string guard_path = BootGuardPathLocked();
    if (!guard_path.empty()) {
        std::error_code ec;
        std::filesystem::remove(guard_path, ec);
    }
    UpdatePendingRestartLocked();
    LogDriver("[OK] [IMPORT] zip=\"%s\" name=\"%s\" ver=\"%s\" author=\"%s\" icd=\"%s\" layers=\"%s\" nramv=\"%s\" src=\"%s\" exec=\"%s\" (awaiting Apply & Restart)",
              cfg.zip_name.c_str(),
              cfg.driver_name.c_str(),
              cfg.driver_version.c_str(),
              cfg.driver_author.c_str(),
              cfg.library_name.c_str(),
              cfg.layer_names.c_str(),
              cfg.nramv_lib.c_str(),
              cfg.source_dir.c_str(),
              cfg.driver_dir.c_str());
}

}  // namespace vkdrv

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeSetDriverPaths(
    JNIEnv* env, jclass, jstring files_dir, jstring cache_dir, jstring native_lib_dir) {
    auto to_utf8 = [env](jstring js) -> std::string {
        if (!js) return {};
        const char* chars = env->GetStringUTFChars(js, nullptr);
        if (!chars) return {};
        std::string out(chars);
        env->ReleaseStringUTFChars(js, chars);
        return out;
    };
    const std::string f = to_utf8(files_dir);
    const std::string c = to_utf8(cache_dir);
    const std::string n = to_utf8(native_lib_dir);
    vkdrv::SetAndroidPaths(f.c_str(), c.c_str(), n.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeOnCustomDriverImported(
    JNIEnv* env, jclass,
    jboolean ok,
    jstring driver_dir,
    jstring source_dir,
    jstring library_name,
    jstring driver_name,
    jstring driver_version,
    jstring driver_author,
    jstring description,
    jstring zip_name,
    jstring layer_names,
    jstring layer_libs,
    jstring layer_envs,
    jstring nramv_lib,
    jstring error_msg) {
    auto to_utf8 = [env](jstring js) -> std::string {
        if (!js) return {};
        const char* chars = env->GetStringUTFChars(js, nullptr);
        if (!chars) return {};
        std::string out(chars);
        env->ReleaseStringUTFChars(js, chars);
        return out;
    };
    const std::string s_dir = to_utf8(driver_dir);
    const std::string s_src = to_utf8(source_dir);
    const std::string s_lib = to_utf8(library_name);
    const std::string s_name = to_utf8(driver_name);
    const std::string s_ver = to_utf8(driver_version);
    const std::string s_auth = to_utf8(driver_author);
    const std::string s_desc = to_utf8(description);
    const std::string s_zip = to_utf8(zip_name);
    const std::string s_lnames = to_utf8(layer_names);
    const std::string s_llibs = to_utf8(layer_libs);
    const std::string s_lenvs = to_utf8(layer_envs);
    const std::string s_nramv = to_utf8(nramv_lib);
    const std::string s_err = to_utf8(error_msg);
    vkdrv::OnCustomDriverImported(ok != JNI_FALSE,
                                  s_dir.c_str(), s_src.c_str(), s_lib.c_str(), s_name.c_str(),
                                  s_ver.c_str(), s_auth.c_str(), s_desc.c_str(),
                                  s_zip.c_str(), s_lnames.c_str(), s_llibs.c_str(),
                                  s_lenvs.c_str(), s_nramv.c_str(), s_err.c_str());
}

namespace {
std::string JsonEscape(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 8);
    for (unsigned char c : in) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20u) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", unsigned(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}
}  // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeGetDriverStatusJson(
    JNIEnv* env, jclass) {
    const vkdrv::DriverRuntimeStatus st = vkdrv::GetStatus();
    std::string j = "{";
    auto add_bool = [&](const char* k, bool v, bool comma) {
        if (comma) j += ",";
        j += "\"";
        j += k;
        j += "\":";
        j += (v ? "true" : "false");
    };
    auto add_str = [&](const char* k, const std::string& v, bool comma) {
        if (comma) j += ",";
        j += "\"";
        j += k;
        j += "\":\"";
        j += JsonEscape(v);
        j += "\"";
    };
    add_bool("activeIsCustom", st.active_is_custom, false);
    add_bool("customLoadFailed", st.custom_load_failed, true);
    add_bool("autoFallbackCrashGuard", st.auto_fallback_crash_guard, true);
    add_bool("pendingRestart", st.pending_restart, true);
    add_str("activeLoaderMode", st.active_loader_mode, true);
    add_str("activeDriverLabel", st.active_driver_label, true);
    add_str("lastError", st.last_error, true);
    add_str("lastImportNotice", st.last_import_notice, true);
    add_str("gpuName", st.gpu_name, true);
    add_str("vkApiStr", st.vk_api_str, true);
    add_str("vkDriverName", st.vk_driver_name, true);
    add_str("vkDriverInfo", st.vk_driver_info, true);
    add_str("driverLogPath", st.driver_log_path, true);
    add_str("userDriversDir", st.user_drivers_dir, true);
    add_bool("pendingUseCustom", st.pending_cfg.use_custom, true);
    add_bool("hasPackage", st.pending_cfg.HasPackage(), true);
    add_str("pendingDriverName", st.pending_cfg.driver_name, true);
    add_str("pendingDriverVersion", st.pending_cfg.driver_version, true);
    add_str("pendingDriverAuthor", st.pending_cfg.driver_author, true);
    add_str("pendingDescription", st.pending_cfg.description, true);
    add_str("pendingLibraryName", st.pending_cfg.library_name, true);
    add_str("pendingZipName", st.pending_cfg.zip_name, true);
    add_str("pendingLayerNames", st.pending_cfg.layer_names, true);
    add_str("pendingNramvLib", st.pending_cfg.nramv_lib, true);
    add_str("pendingSourceDir", st.pending_cfg.source_dir, true);
    j += "}";
    return env->NewStringUTF(j.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeSetPendingUseCustom(
    JNIEnv*, jclass, jboolean use_custom) {
    vkdrv::SetPendingUseCustom(use_custom != JNI_FALSE);
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeClearCustomDriver(
    JNIEnv*, jclass) {
    vkdrv::ClearCustomDriver();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeSavePendingDriverConfig(
    JNIEnv*, jclass) {
    const bool ok = vkdrv::SavePendingConfig();
    vkdrv::FlushDriverLog();
    return ok ? JNI_TRUE : JNI_FALSE;
}
