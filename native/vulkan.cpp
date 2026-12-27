// The title's Direct3D 8 calls drawn with Vulkan 1.1, dynamic rendering and a timeline semaphore. The SDK's
// translated shaders are HLSL, which glslang turns into SPIR-V (vk_shader.cpp).
#include "vk_driver.h"

#include <SDL3/SDL.h>
#include <jni.h>
#include <sys/resource.h>
#include <unistd.h>

#if defined(__ARM_NEON) || defined(__aarch64__)
#include <arm_neon.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <dxgiformat.h>

#include "app/app.h"
#include "common/aspect.h"
#include "common/menu.h"
#include "common/options.h"
#include "core/log.h"
#include "d3d/gpu_frame.h"
#include "game/cheats_hook.h"
#include "game/guest_mem_safe.h"
#include "game/city_detail.h"
#include "game/object_logger.h"
#include "game/touch_context.h"
#include "gpu/backend.h"
#include "gpu/shaders.h"
#include "gpu/texture.h"
#include "gpu/vertex.h"
#include "host.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "surface_sync.h"
#include "vk_present_perf.h"
#include "vk_shader.h"

namespace gpu {

namespace {

constexpr int kFrames = 3;
constexpr VkDeviceSize kUploadSize = 32ull << 20;  // per frame: vertices, indices, constants, texture staging
constexpr VkDeviceSize kUboRange = 3072;           // b0 and b1: 192 vertex constants, DrawConstants under it
constexpr VkDeviceSize kUboAlign = 256;
constexpr VkFormat kBgra = VK_FORMAT_B8G8R8A8_UNORM;

inline bool IsPowerVrGpu(const VkPhysicalDeviceProperties& p) {
    if (p.vendorID == 0x1010u) return true;  // Imagination Technologies (PowerVR Rogue / B-Series)
    std::string lower;
    for (const char* s = p.deviceName; *s; ++s) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*s))));
    }
    return lower.find("powervr") != std::string::npos ||
           lower.find("rogue") != std::string::npos ||
           lower.find("img ") != std::string::npos;
}

inline bool IsPanVkGpu(const VkPhysicalDeviceProperties& p) {
    std::string lower;
    for (const char* s = p.deviceName; *s; ++s) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*s))));
    }
    return lower.find("panvk") != std::string::npos ||
           lower.find("panfrost") != std::string::npos;
}

inline void CopyPixelsBgraOrSwap(uint8_t* dst, const uint8_t* src, uint32_t texel_count, bool swap_rb) {
    if (!swap_rb) {
        std::memcpy(dst, src, size_t(texel_count) * 4u);
        return;
    }
    const auto* s = reinterpret_cast<const uint32_t*>(src);
    auto* d = reinterpret_cast<uint32_t*>(dst);
    for (uint32_t i = 0; i < texel_count; ++i) {
        const uint32_t v = s[i];
        d[i] = (v & 0xFF00FF00u) | ((v & 0x00FF0000u) >> 16) | ((v & 0x000000FFu) << 16);
    }
}

inline void SwapRbInPlace(uint8_t* px, size_t texel_count) {
    auto* p = reinterpret_cast<uint32_t*>(px);
    for (size_t i = 0; i < texel_count; ++i) {
        const uint32_t v = p[i];
        p[i] = (v & 0xFF00FF00u) | ((v & 0x00FF0000u) >> 16) | ((v & 0x000000FFu) << 16);
    }
}
constexpr uint32_t kSetsPerPool = 1024;
static_assert(sizeof(DrawConstants) <= kUboRange);

const char* kClearHlsl = R"(
cbuffer B : register(b1) { float4 col; };
struct O { float4 p : SV_Position; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float4 psmain(O i) : SV_Target { return col; }
)";

const char* kBlitHlsl = R"(
cbuffer B : register(b1) { float4 uvrect; float4 opts; };
Texture2D img : register(t0);
Texture2D lut : register(t1);
SamplerState ls : register(s0);
SamplerState ps : register(s1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = uvrect.xy + t * uvrect.zw;
    return o;
}
float4 psmain(O i) : SV_Target {
    float4 c = 0;
    int n = max((int)opts.z, 1);
    float2 px = fwidth(i.uv);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) c += img.SampleLevel(ls, i.uv + px * ((float2(x, y) + 0.5) / n - 0.5), 0);
    c /= n * n;
    c.rgb *= opts.w;
    if (opts.x > 0) c.rgb = float3(lut.Sample(ps, float2(c.r, 0.5)).r, lut.Sample(ps, float2(c.g, 0.5)).g, lut.Sample(ps, float2(c.b, 0.5)).b);
    return float4(c.rgb, opts.y > 0 ? c.a : 1);
}
)";

uint32_t RotModeFromTransform(VkSurfaceTransformFlagBitsKHR t) {
    switch (t) {
        case VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR: return 1u;
        case VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR: return 2u;
        case VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR: return 3u;
        default: return 0u;
    }
}

bool ResolveSwapGeometry(const VkSurfaceCapabilitiesKHR& caps, VkSurfaceTransformFlagBitsKHR& pre_transform,
                         VkExtent2D& phys_extent, uint32_t& log_w, uint32_t& log_h, bool prefer_identity = false) {
    pre_transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    constexpr VkSurfaceTransformFlagsKHR kRotMask =
        VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR | VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR |
        VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR | VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR;
    if (prefer_identity && (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) != 0) {
        pre_transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    } else if ((caps.currentTransform & kRotMask) != 0 && (caps.supportedTransforms & caps.currentTransform) != 0) {
        pre_transform = caps.currentTransform;
    } else if ((caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) == 0) {
        pre_transform = caps.currentTransform;
    }

    int raw_w = 0, raw_h = 0;
    if (caps.currentExtent.width != 0xFFFFFFFFu && caps.currentExtent.width > 0 && caps.currentExtent.height > 0) {
        raw_w = int(caps.currentExtent.width);
        raw_h = int(caps.currentExtent.height);
    } else {
        host::WindowPixels(raw_w, raw_h);
    }
    if (raw_w <= 0 || raw_h <= 0) return false;

    uint32_t rot_mode = RotModeFromTransform(pre_transform);
    bool rotated = (rot_mode == 1u || rot_mode == 3u);
    uint32_t w = uint32_t(raw_w);
    uint32_t h = uint32_t(raw_h);
    if (rotated) {
        // Android WSI typically reports currentExtent in display/landscape coordinates (w > h), while
        // Vulkan pre-rotated swapchain imageExtent must be in physical panel coordinates (w <= h).
        if (w > h) std::swap(w, h);
        const bool fits = w >= caps.minImageExtent.width && w <= caps.maxImageExtent.width &&
                          h >= caps.minImageExtent.height && h <= caps.maxImageExtent.height;
        if (!fits && (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) != 0) {
            pre_transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
            rotated = false;
            w = uint32_t(raw_w);
            h = uint32_t(raw_h);
        }
    }
    w = std::clamp(w, caps.minImageExtent.width, caps.maxImageExtent.width);
    h = std::clamp(h, caps.minImageExtent.height, caps.maxImageExtent.height);
    if (w == 0u || h == 0u) return false;
    phys_extent = {w, h};
    log_w = rotated ? h : w;
    log_h = rotated ? w : h;
    return true;
}

inline void RotateNdc(uint32_t rot, float lx, float ly, float& ox, float& oy) {
    switch (rot) {
        case 1u: ox = ly; oy = -lx; break;
        case 2u: ox = -lx; oy = -ly; break;
        case 3u: ox = -ly; oy = lx; break;
        default: ox = lx; oy = ly; break;
    }
}

void RotateSwapRect(uint32_t rot, float lw, float lh, float lx, float ly, float w, float h,
                    float& px, float& py, float& pw, float& ph) {
    switch (rot) {
        case 1u: px = lh - (ly + h); py = lx; pw = h; ph = w; break;
        case 2u: px = lw - (lx + w); py = lh - (ly + h); pw = w; ph = h; break;
        case 3u: px = ly; py = lw - (lx + w); pw = h; ph = w; break;
        default: px = lx; py = ly; pw = w; ph = h; break;
    }
}

const char* PreRotPosExpr(uint32_t rot) {
    switch (rot) {
        case 1u: return "float4(lp.y, -lp.x, 0.0, 1.0)";
        case 2u: return "float4(-lp.x, -lp.y, 0.0, 1.0)";
        case 3u: return "float4(-lp.y, lp.x, 0.0, 1.0)";
        default: return "float4(lp.x, lp.y, 0.0, 1.0)";
    }
}

const std::string& SwapBlitHlsl(uint32_t rot, bool ssaa, bool use_gamma) {
    static std::unordered_map<uint32_t, std::string> cache;
    const uint32_t key = (rot & 0x3u) | (ssaa ? 0x4u : 0u) | (use_gamma ? 0x8u : 0u);
    if (auto it = cache.find(key); it != cache.end()) return it->second;
    if (ssaa) {
        std::string s = kBlitHlsl;
        if (rot != 0u) {
            const std::string old_vs = "    o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);";
            const std::string new_vs =
                std::string("    float2 lp = t * float2(2.0, -2.0) + float2(-1.0, 1.0);\n    o.p = ") +
                PreRotPosExpr(rot) + ";";
            const size_t pos = s.find(old_vs);
            if (pos != std::string::npos) s.replace(pos, old_vs.size(), new_vs);
        }
        return cache.emplace(key, std::move(s)).first->second;
    }
    std::string s = R"(
cbuffer B : register(b1) { float4 uvrect; float4 opts; };
Texture2D img : register(t0);
Texture2D lut : register(t1);
SamplerState ls : register(s0);
SamplerState ps : register(s1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    float2 lp = t * float2(2.0, -2.0) + float2(-1.0, 1.0);
    o.p = )" + std::string(PreRotPosExpr(rot)) + R"(;
    o.uv = uvrect.xy + t * uvrect.zw;
    return o;
}
float4 psmain(O i) : SV_Target {
    float4 c = img.SampleLevel(ls, i.uv, 0);
    c.rgb *= opts.w;
)";
    if (use_gamma) {
        s += R"(    c.rgb = float3(lut.SampleLevel(ps, float2(c.r, 0.5), 0).r,
                   lut.SampleLevel(ps, float2(c.g, 0.5), 0).g,
                   lut.SampleLevel(ps, float2(c.b, 0.5), 0).b);
)";
    }
    s += "    return float4(c.rgb, 1.0);\n}\n";
    return cache.emplace(key, std::move(s)).first->second;
}

// Batched 2D touch overlay shaders (split for minimal VGPRs & 1-draw-call batching per run):
// 1. Ultra-lightweight textured quad shader (SVG button skins & Roboto glyphs)
const char* kOverlayTexHlsl = R"(
Texture2D img : register(t0);
SamplerState ls : register(s0);
struct I {
    float2 v0 : ATTR0;
    float2 v1 : ATTR1;
    float4 v2 : ATTR2;
};
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; float4 col : TEXCOORD1; };
O vs(I i) {
    O o;
    o.p = float4(i.v0, 0.0, 1.0);
    o.uv = i.v1;
    o.col = i.v2;
    return o;
}
float4 psmain(O i) : SV_Target {
    float4 c = img.SampleLevel(ls, i.uv, 0) * i.col;
    return float4(c.rgb * c.a, c.a);
}
)";

// 2. SDF rounded panel / border / clockwise progress ring shader (bound only when SDF quads exist)
const char* kOverlaySdfHlsl = R"(
struct I {
    float2 v0 : ATTR0;
    float2 v1 : ATTR1;
    float4 v2 : ATTR2;
    float4 v3 : ATTR3;
    float4 v4 : ATTR4;
    float v5 : ATTR5;
};
struct O {
    float4 p : SV_Position;
    float2 loc : TEXCOORD0;
    float4 tint : TEXCOORD1;
    float4 geom : TEXCOORD2;
    float4 bcol : TEXCOORD3;
    float mode : TEXCOORD4;
};
O vs(I i) {
    O o;
    o.p = float4(i.v0, 0.0, 1.0);
    o.loc = i.v1;
    o.tint = i.v2;
    o.geom = i.v3;
    o.bcol = i.v4;
    o.mode = i.v5;
    return o;
}
float4 psmain(O i) : SV_Target {
    if (i.mode > 1.5) {
        float2 p = (i.loc - 0.5) * i.geom.xy;
        float outerR = min(i.geom.x, i.geom.y) * 0.5 - 1.5;
        float innerR = max(outerR - max(i.geom.w, 2.0), 1.0);
        float dist = length(p);
        float ringMask = saturate(0.5 - (dist - outerR)) * saturate(0.5 - (innerR - dist));
        float ang = atan2(p.x, -p.y);
        float frac = (ang < 0.0) ? (ang * 0.15915494 + 1.0) : (ang * 0.15915494);
        float prog = saturate(i.geom.z);
        float fillMask = (prog >= 0.999) ? 1.0 : ((prog <= 0.001) ? 0.0 : saturate((prog - frac) * 90.0));
        float fa = i.tint.a * ringMask * fillMask;
        float ba = i.bcol.a * ringMask * (1.0 - fillMask);
        float outA = fa + ba;
        float3 outRgb = (outA > 1e-4) ? ((i.tint.rgb * fa + i.bcol.rgb * ba) / outA) : float3(0.0, 0.0, 0.0);
        return float4(outRgb * outA, outA);
    }
    float2 halfSz = max(i.geom.xy * 0.5, float2(1.0, 1.0));
    float2 p = (i.loc - 0.5) * i.geom.xy;
    float r = min(i.geom.z, min(halfSz.x, halfSz.y));
    float2 q = abs(p) - (halfSz - float2(r, r));
    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
    float fillMask = saturate(0.5 - d);
    float4 outCol = float4(i.tint.rgb, i.tint.a * fillMask);
    if (i.geom.w > 0.01) {
        float innerMask = saturate(0.5 - (d + i.geom.w));
        float borderMask = saturate(fillMask - innerMask);
        float fa = i.tint.a * innerMask;
        float ba = i.bcol.a * borderMask;
        float outA = ba + fa * (1.0 - ba);
        float3 outRgb = (outA > 1e-4) ? ((i.bcol.rgb * ba + i.tint.rgb * fa * (1.0 - ba)) / outA) : float3(0.0, 0.0, 0.0);
        outCol = float4(outRgb, outA);
    }
    return float4(outCol.rgb * outCol.a, outCol.a);
}
)";

struct OverlayTexVert {
    float x, y, u, v, r, g, b, a;
};
struct OverlaySdfVert {
    float x, y, lx, ly, r, g, b, a, gw, gh, rad, bw, br, bg, bb, ba, mode;
};
struct OverlayRun {
    bool sdf = false;
    uint32_t first = 0;
    uint32_t count = 0;
};

// Builds a specialized post-process / screen-filter pixel shader for only the active filter & features.
// Eliminates unused FXAA/filter branches (cutting VGPR pressure on mobile GPUs), moves gamma LUT
// evaluation to a single pass per pixel instead of per neighborhood tap, and replaces trig/fmod Noise,
// CRT scanlines, and aperture grille modulo with pure ALU arithmetic.
const std::string& FilterHlsl(uint32_t kind, uint32_t mode, bool use_gamma, bool use_fxaa, uint32_t rot = 0u) {
    static std::unordered_map<uint32_t, std::string> cache;
    const uint32_t key = (kind & 0x3u) | ((mode & 0x7u) << 2) | (use_gamma ? 0x20u : 0u) |
                         (use_fxaa ? 0x80u : 0u) | ((rot & 0x3u) << 9);
    if (auto it = cache.find(key); it != cache.end()) return it->second;

    std::string s = R"(
cbuffer B : register(b1) { float4 uvrect; float4 opts; float4 crt; float4 look; float4 src; float4 post; };
Texture2D img : register(t0);
Texture2D lut : register(t1);
SamplerState ls : register(s0);
SamplerState ps : register(s1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    float2 lp = t * float2(2, -2) + float2(-1, 1);
    o.p = )" + std::string(PreRotPosExpr(rot)) + R"(;
    o.uv = uvrect.xy + t * uvrect.zw;
    return o;
}
float3 Fetch(float2 uv) { return img.SampleLevel(ls, uv, 0).rgb; }
float Luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
float Noise(float2 p) {
    float3 q = frac(float3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return frac((q.x + q.y) * q.z);
}
float Corners(float2 uv, float k) { return pow(max(16.0 * uv.x * uv.y * (1.0 - uv.x) * (1.0 - uv.y), 1e-6), k); }
)";
    if (use_gamma) {
        s += R"(
float3 ApplyGamma(float3 c) {
    return float3(lut.SampleLevel(ps, float2(c.r, 0.5), 0).r,
                  lut.SampleLevel(ps, float2(c.g, 0.5), 0).g,
                  lut.SampleLevel(ps, float2(c.b, 0.5), 0).b);
}
)";
    } else {
        s += "float3 ApplyGamma(float3 c) { return c; }\n";
    }
    if (use_fxaa && kind != 2u) {
        s += R"(
float3 Fxaa(float2 uv) {
    float2 px = src.xy;
    float3 m = Fetch(uv);
    float nw = Luma(Fetch(uv + float2(-1, -1) * px)), ne = Luma(Fetch(uv + float2(1, -1) * px));
    float sw = Luma(Fetch(uv + float2(-1,  1) * px)), se = Luma(Fetch(uv + float2(1,  1) * px));
    float lm = Luma(m);
    float lo = min(lm, min(min(nw, ne), min(sw, se))), hi = max(lm, max(max(nw, ne), max(sw, se)));
    if (hi - lo < max(0.0312, hi * 0.125)) return m;
    float2 dir = float2(-((nw + ne) - (sw + se)), (nw + sw) - (ne + se));
    float reduce = max((nw + ne + sw + se) * (0.25 / 8.0), 1.0 / 128.0);
    dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), -8.0, 8.0) * px;
    float3 a = 0.5 * (Fetch(uv + dir * (1.0 / 3.0 - 0.5)) + Fetch(uv + dir * (2.0 / 3.0 - 0.5)));
    float3 b = a * 0.5 + 0.25 * (Fetch(uv - dir * 0.5) + Fetch(uv + dir * 0.5));
    float lb = Luma(b);
    return lb < lo || lb > hi ? a : b;
}
float3 Frame(float2 uv) { return ApplyGamma(Fxaa(uv)); }
)";
    } else {
        s += "float3 Frame(float2 uv) { return ApplyGamma(Fetch(uv)); }\n";
    }

    if (kind == 0u) {
        s += "float4 psmain(O i) : SV_Target { return float4(Frame(i.uv), 1.0); }\n";
    } else if (kind == 1u) {
        s += R"(
float4 psmain(O i) : SV_Target {
    float2 cc = i.uv * 2.0 - 1.0;
    cc *= 1.0 + crt.z * cc.yx * cc.yx;
    if (any(abs(cc) > 1.0)) return float4(0, 0, 0, 1);
    float2 uv = cc * 0.5 + 0.5;
    float3 c = Frame(uv);
    float d = abs(frac(uv.y * crt.x) - 0.5) * 2.0;
    float gap2 = d * d * (3.0 - 2.0 * d);
    float scan = 1.0 - crt.y * gap2;
    scan = lerp(scan, 1.0, saturate(Luma(c)) * 0.4);
    float gx = frac(floor()" + std::string((rot & 1u) ? "i.p.y" : "i.p.x") + R"() * 0.33333334 + 0.05);
    float3 grille = 1.0 - crt.w * float3(gx >= 0.34, gx < 0.34 || gx >= 0.67, gx < 0.67);
    return float4(saturate(c * scan * grille * Corners(uv, look.x) * look.y), 1.0);
}
)";
    } else if (kind == 2u) {
        s += R"(
float4 psmain(O i) : SV_Target {
    float3 c = Fetch(i.uv);
    float3 n = Fetch(i.uv - float2(0.0, src.y)), sv = Fetch(i.uv + float2(0.0, src.y));
    float3 w = Fetch(i.uv - float2(src.x, 0.0)), e = Fetch(i.uv + float2(src.x, 0.0));
    float3 lo = min(c, min(min(n, sv), min(w, e))), hi = max(c, max(max(n, sv), max(w, e)));
    float3 amp = sqrt(saturate(min(lo, 1.0 - hi) / max(hi, 1e-4)));
    return float4(ApplyGamma(saturate(c + (4.0 * c - n - sv - w - e) * amp * 0.35)), 1.0);
}
)";
    } else {
        // pscolor specialized by mode (0: vibrant, 1: noir, 2: sepia, 3: night vision, 4: VHS)
        if (mode == 0u) {
            s += R"(
float4 psmain(O i) : SV_Target {
    float3 c = Frame(i.uv);
    c = lerp(Luma(c), c, 1.35);
    c = (c - 0.5) * 1.08 + 0.5;
    return float4(saturate(c), 1.0);
}
)";
        } else if (mode == 1u) {
            s += R"(
float4 psmain(O i) : SV_Target {
    float3 c = Frame(i.uv);
    float l = saturate((Luma(c) - 0.5) * 1.35 + 0.5);
    l += (Noise(i.p.xy + frac(src.z) * 97.0) - 0.5) * 0.05;
    l = saturate(l * Corners(i.uv, 0.35));
    return float4(l, l, l, 1.0);
}
)";
        } else if (mode == 2u) {
            s += R"(
float4 psmain(O i) : SV_Target {
    float3 c = Frame(i.uv);
    c = float3(dot(c, float3(0.393, 0.769, 0.189)), dot(c, float3(0.349, 0.686, 0.168)),
               dot(c, float3(0.272, 0.534, 0.131)));
    c *= Corners(i.uv, 0.2);
    return float4(saturate(c), 1.0);
}
)";
        } else if (mode == 3u) {
            s += R"(
float4 psmain(O i) : SV_Target {
    float3 c = Frame(i.uv);
    float l = pow(max(Luma(c), 1e-6), 0.7) * 1.5;
    l += (Noise(i.p.xy + frac(src.z) * 131.0) - 0.5) * 0.12;
    l *= 1.0 - 0.12 * step(0.5, frac()" + std::string((rot & 1u) ? "i.p.x" : "i.p.y") + R"( * 0.5));
    return float4(saturate(float3(0.25, 1.0, 0.35) * l * Corners(i.uv, 0.6)), 1.0);
}
)";
        } else {
            s += R"(
float4 psmain(O i) : SV_Target {
    float2 uv = i.uv;
    float t = src.z;
    float row = floor(uv.y * 240.0);
    float band = saturate(1.0 - abs(frac(uv.y - t * 0.07) - 0.5) * 12.0);
    uv.x += (Noise(float2(row, floor(t * 30.0))) - 0.5) * (0.0015 + band * 0.006);
    float off = src.x * 2.5;
    float3 c;
    c.r = Fetch(uv + float2(off, 0.0)).r;
    c.g = Fetch(uv).g;
    c.b = Fetch(uv - float2(off, 0.0)).b;
    c = ApplyGamma(c);
    c = lerp(Luma(c), c, 0.8) * 0.95 + 0.03;
    c += (Noise(i.p.xy + frac(t) * 173.0) - 0.5) * 0.06;
    return float4(saturate(c), 1.0);
}
)";
        }
    }
    return cache.emplace(key, std::move(s)).first->second;
}

const char* kDepthHlsl = R"(
Texture2D<float> img : register(t0);
SamplerState ps : register(s1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float psmain(O i) : SV_Depth { return img.SampleLevel(ps, i.uv, 0); }
)";

const char* kCarMaskPsHlsl = R"(
float4 main() : SV_Target { return float4(1.0, 0.0, 0.0, 1.0); }
)";

const char* kCarMaskCopyHlsl = R"(
cbuffer B : register(b1) { float4 uvrect; float4 opts; };
Texture2D srctex : register(t0);
Texture2D masktex : register(t1);
SamplerState ls : register(s0);
SamplerState ps : register(s1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = uvrect.xy + t * uvrect.zw;
    return o;
}
float4 psmain(O i) : SV_Target {
    float m = masktex.SampleLevel(ps, i.uv, 0).r;
    return (m > 0.01) ? float4(0.0, 0.0, 0.0, 0.0) : srctex.SampleLevel(ls, i.uv, 0);
}
)";

const char* kPostPrepare1xHlsl = R"(
cbuffer B : register(b1) { float4 uvrect; float4 opts; };
Texture2D img : register(t0);
Texture2D<float> ztex : register(t1);
Texture2D carmask : register(t2);
SamplerState ls : register(s0);
SamplerState ps : register(s1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = uvrect.xy + t * uvrect.zw;
    return o;
}
float4 psmain(O i) : SV_Target {
    float3 c = img.SampleLevel(ls, i.uv, 0).rgb;
    float z = ztex.SampleLevel(ps, i.uv, 0);
    float m = carmask.SampleLevel(ls, i.uv, 0).r;
    return float4(m > 0.01 ? float3(0.0, 0.0, 0.0) : c, z);
}
)";

const char* kPostPrepareMsaaHlsl = R"(
cbuffer B : register(b1) { float4 uvrect; float4 opts; };
Texture2D img : register(t0);
Texture2DMS<float> ztex : register(t1);
Texture2D carmask : register(t2);
SamplerState ls : register(s0);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = uvrect.xy + t * uvrect.zw;
    return o;
}
float4 psmain(O i) : SV_Target {
    float3 c = img.SampleLevel(ls, i.uv, 0).rgb;
    int2 px = int2(clamp(i.uv * opts.xy, float2(0.0, 0.0), opts.xy - 1.0));
    float z = ztex.Load(px, 0);
    float m = carmask.SampleLevel(ls, i.uv, 0).r;
    return float4(m > 0.01 ? float3(0.0, 0.0, 0.0) : c, z);
}
)";

const std::string& VolumetricHlsl(bool high) {
    static std::unordered_map<uint32_t, std::string> cache;
    const uint32_t key = high ? 1u : 0u;
    if (auto it = cache.find(key); it != cache.end()) return it->second;

    std::string s = R"(
cbuffer B : register(b1) { float4 uvrect; float4 opts; };
Texture2D half_a : register(t0);
SamplerState ls : register(s0);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = uvrect.xy + t * uvrect.zw;
    return o;
}
float Luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
float Noise(float2 p) {
    float3 q = frac(float3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return frac((q.x + q.y) * q.z);
}
)";
    s += high ? "#define VOL_STEPS 12\n#define VOL_DECAY 0.90\n"
              : "#define VOL_STEPS 6\n#define VOL_DECAY 0.82\n";
    s += R"(
float4 psmain(O i) : SV_Target {
    float2 uv = i.uv;
    float4 cur = half_a.SampleLevel(ls, uv, 0);

    float4 p0 = half_a.SampleLevel(ls, float2(0.22, 0.16), 0);
    float4 p1 = half_a.SampleLevel(ls, float2(0.50, 0.13), 0);
    float4 p2 = half_a.SampleLevel(ls, float2(0.78, 0.16), 0);
    float w0 = max(Luma(p0.rgb) - 0.18, 0.0) * smoothstep(0.94, 0.995, p0.a) + 0.04;
    float w1 = max(Luma(p1.rgb) - 0.18, 0.0) * smoothstep(0.94, 0.995, p1.a) + 0.06;
    float w2 = max(Luma(p2.rgb) - 0.18, 0.0) * smoothstep(0.94, 0.995, p2.a) + 0.04;
    float2 light_uv = (float2(0.22, 0.16) * w0 + float2(0.50, 0.13) * w1 + float2(0.78, 0.16) * w2) / (w0 + w1 + w2);

    float2 delta = (light_uv - uv) * (0.72 / float(VOL_STEPS));
    float2 suv = uv + delta * Noise(i.p.xy + frac(opts.w) * 19.0);
    float3 shafts = float3(0.0, 0.0, 0.0);
    float decay = 1.0;
    for (int k = 0; k < VOL_STEPS; ++k) {
        float4 sp = half_a.SampleLevel(ls, saturate(suv), 0);
        float lum = Luma(sp.rgb);
        float sky_mask = smoothstep(0.955, 0.997, sp.a);
        // Keep normally lit foreground surfaces out of the light shafts; bright emitters still qualify.
        // Foreground pixels only contribute when they are genuinely HDR-bright.
        // A low luma cutoff makes ordinary white paint look emissive.
        float emissive = sky_mask * max(lum - 0.20, 0.0) + max(lum - 1.05, 0.0) * 0.55;
        shafts += sp.rgb * emissive * decay;
        decay *= VOL_DECAY;
        suv += delta;
    }
    shafts *= (opts.z / float(VOL_STEPS)) * 0.46;

    float2 off = opts.xy * 3.0;
    float3 b0 = half_a.SampleLevel(ls, uv + float2(-off.x, -off.y), 0).rgb;
    float3 b1 = half_a.SampleLevel(ls, uv + float2( off.x, -off.y), 0).rgb;
    float3 b2 = half_a.SampleLevel(ls, uv + float2(-off.x,  off.y), 0).rgb;
    float3 b3 = half_a.SampleLevel(ls, uv + float2( off.x,  off.y), 0).rgb;
    // Keep normalized car paint out of the broad haze bloom; emissive HDR lights remain.
    float3 bloom_src = max((b0 + b1 + b2 + b3) * 0.25 - 1.05, 0.0);
    float lin_d = 1.0 / max(1.0 - cur.a, 0.0005);
    float haze_w = smoothstep(8.0, 65.0, lin_d) * 0.24 * opts.z;

    return float4(min(shafts + bloom_src * haze_w, 0.62), 1.0);
}
)";
    return cache.emplace(key, std::move(s)).first->second;
}

const char* kVolCompositeHlsl = R"(
cbuffer B : register(b1) { float4 uvrect; float4 opts; };
Texture2D voltex : register(t0);
Texture2D carmask : register(t1);
SamplerState ls : register(s0);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = uvrect.xy + t * uvrect.zw;
    return o;
}
float4 psmain(O i) : SV_Target {
    float2 d = opts.xy * 0.75;
    float3 c = voltex.SampleLevel(ls, i.uv + float2(-d.x, -d.y), 0).rgb
             + voltex.SampleLevel(ls, i.uv + float2( d.x, -d.y), 0).rgb
             + voltex.SampleLevel(ls, i.uv + float2(-d.x,  d.y), 0).rgb
             + voltex.SampleLevel(ls, i.uv + float2( d.x,  d.y), 0).rgb;
    float m = carmask.SampleLevel(ls, i.uv, 0).r;
    return float4(c * 0.25 * (1.0 - smoothstep(0.05, 0.5, m)), 1.0);
}
)";

// ---- the console's values as Vulkan's

float Bits(uint32_t v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

void Color(uint32_t argb, float* o) {
    o[0] = ((argb >> 16) & 255) / 255.0f;
    o[1] = ((argb >> 8) & 255) / 255.0f;
    o[2] = (argb & 255) / 255.0f;
    o[3] = (argb >> 24) / 255.0f;
}

VkBlendFactor Blend(uint32_t v, bool alpha) {
    switch (v) {
        case 0: return VK_BLEND_FACTOR_ZERO;
        case 1: return VK_BLEND_FACTOR_ONE;
        case 0x300: return alpha ? VK_BLEND_FACTOR_SRC_ALPHA : VK_BLEND_FACTOR_SRC_COLOR;
        case 0x301: return alpha ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
        case 0x302: return VK_BLEND_FACTOR_SRC_ALPHA;
        case 0x303: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        case 0x304: return VK_BLEND_FACTOR_DST_ALPHA;
        case 0x305: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
        case 0x306: return alpha ? VK_BLEND_FACTOR_DST_ALPHA : VK_BLEND_FACTOR_DST_COLOR;
        case 0x307: return alpha ? VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA : VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
        case 0x308: return alpha ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
        case 0x8001: return VK_BLEND_FACTOR_CONSTANT_COLOR;
        case 0x8002: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
        case 0x8003: return VK_BLEND_FACTOR_CONSTANT_ALPHA;
        case 0x8004: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
        default: return VK_BLEND_FACTOR_ONE;
    }
}

VkBlendOp BlendOp(uint32_t v) {
    switch (v) {
        case 0x800A: return VK_BLEND_OP_SUBTRACT;
        case 0x800B: return VK_BLEND_OP_REVERSE_SUBTRACT;
        case 0xF005: return VK_BLEND_OP_REVERSE_SUBTRACT;  // D3DBLENDOP_REVSUBTRACTSIGNED
        case 0x8007: return VK_BLEND_OP_MIN;
        case 0x8008: return VK_BLEND_OP_MAX;
        default: return VK_BLEND_OP_ADD;  // includes 0x8006 ADD and 0xF006 ADDSIGNED
    }
}

bool IsSignedBlendOp(uint32_t v) { return v == 0xF005 || v == 0xF006; }

// D3DCMP_NEVER 0x200 to ALWAYS 0x207: VkCompareOp has the same order, and the shaders take the same numbers
uint32_t CmpIndex(uint32_t v) { return v >= 0x200 && v <= 0x207 ? v - 0x200 : 7; }
VkCompareOp Cmp(uint32_t v) { return VkCompareOp(CmpIndex(v)); }

VkStencilOp StencilOp(uint32_t v) {
    switch (v) {
        case 0: return VK_STENCIL_OP_ZERO;
        case 0x1E01: return VK_STENCIL_OP_REPLACE;
        case 0x1E02: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
        case 0x1E03: return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
        case 0x150A: return VK_STENCIL_OP_INVERT;
        case 0x8507: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
        case 0x8508: return VK_STENCIL_OP_DECREMENT_AND_WRAP;
        default: return VK_STENCIL_OP_KEEP;
    }
}

VkSamplerAddressMode Address(uint32_t v) {
    switch (v) {
        case 2: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
        case 3: case 5: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        case 4: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        default: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    }
}

// the input assembler's formats the SDK's vertex.cpp names
VkFormat VertexFormat(uint32_t dxgi) {
    switch (dxgi) {
        case DXGI_FORMAT_R32G32B32A32_FLOAT: return VK_FORMAT_R32G32B32A32_SFLOAT;
        case DXGI_FORMAT_R32G32B32_FLOAT: return VK_FORMAT_R32G32B32_SFLOAT;
        case DXGI_FORMAT_R32G32_FLOAT: return VK_FORMAT_R32G32_SFLOAT;
        case DXGI_FORMAT_R32_FLOAT: return VK_FORMAT_R32_SFLOAT;
        case DXGI_FORMAT_R32_UINT: return VK_FORMAT_R32_UINT;
        case DXGI_FORMAT_R16G16B16A16_SNORM: return VK_FORMAT_R16G16B16A16_SNORM;
        case DXGI_FORMAT_R16G16B16A16_SINT: return VK_FORMAT_R16G16B16A16_SINT;
        case DXGI_FORMAT_R16G16_SNORM: return VK_FORMAT_R16G16_SNORM;
        case DXGI_FORMAT_R16G16_SINT: return VK_FORMAT_R16G16_SINT;
        case DXGI_FORMAT_R16_SNORM: return VK_FORMAT_R16_SNORM;
        case DXGI_FORMAT_R16_SINT: return VK_FORMAT_R16_SINT;
        case DXGI_FORMAT_R8G8B8A8_UNORM: return VK_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_R8G8_UNORM: return VK_FORMAT_R8G8_UNORM;
        case DXGI_FORMAT_R8_UNORM: return VK_FORMAT_R8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_UNORM: return VK_FORMAT_B8G8R8A8_UNORM;
        default: return VK_FORMAT_R32G32B32A32_SFLOAT;
    }
}

// ---- DXT on the CPU, for GPUs without BC textures (most phones)

inline uint32_t Rgb565Bgra(uint16_t c) {
    uint32_t r = (c >> 11) & 31u;
    uint32_t g = (c >> 5) & 63u;
    uint32_t b = c & 31u;
    r = (r << 3) | (r >> 2);
    g = (g << 2) | (g >> 4);
    b = (b << 3) | (b >> 2);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

inline uint32_t LerpRgbDiv3(uint32_t c0, uint32_t c1) {
    uint32_t b = (((c0 & 0xFFu) * 2u + (c1 & 0xFFu)) * 21846u) >> 16;
    uint32_t g = ((((c0 >> 8) & 0xFFu) * 2u + ((c1 >> 8) & 0xFFu)) * 21846u) >> 16;
    uint32_t r = ((((c0 >> 16) & 0xFFu) * 2u + ((c1 >> 16) & 0xFFu)) * 21846u) >> 16;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

inline uint32_t AvgRgbDiv2(uint32_t c0, uint32_t c1) {
    uint32_t b = ((c0 & 0xFFu) + (c1 & 0xFFu)) >> 1;
    uint32_t g = (((c0 >> 8) & 0xFFu) + ((c1 >> 8) & 0xFFu)) >> 1;
    uint32_t r = (((c0 >> 16) & 0xFFu) + ((c1 >> 16) & 0xFFu)) >> 1;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

// Compute 4-entry packed BGRA palette for a 4x4 BC1/2/3 colour block.
inline void DecodeColourPalette(const uint8_t* b, bool dxt1, uint32_t pal[4]) {
    uint16_t c0 = uint16_t(b[0] | (uint16_t(b[1]) << 8));
    uint16_t c1 = uint16_t(b[2] | (uint16_t(b[3]) << 8));
    pal[0] = Rgb565Bgra(c0);
    pal[1] = Rgb565Bgra(c1);
    if (c0 > c1 || !dxt1) {
        pal[2] = LerpRgbDiv3(pal[0], pal[1]);
        pal[3] = LerpRgbDiv3(pal[1], pal[0]);
    } else {
        pal[2] = AvgRgbDiv2(pal[0], pal[1]);
        pal[3] = 0;
    }
}

// Lightweight persistent worker pool for parallel CPU DXT decoding on mobile GPUs without BC support (e.g. Mali-G57).
class DxtWorkerPool {
public:
    ~DxtWorkerPool() { Shutdown(); }

    void RunRange(uint32_t total_rows, const std::function<void(uint32_t, uint32_t)>& fn) {
        EnsureStarted();
        if (workers_.empty() || total_rows < 32u) {
            fn(0, total_rows);
            return;
        }
        const uint32_t parts = uint32_t(workers_.size()) + 1u;
        const uint32_t chunk = (total_rows + parts - 1u) / parts;
        {
            std::lock_guard<std::mutex> lk(mu_);
            task_fn_ = &fn;
            task_total_ = total_rows;
            task_chunk_ = chunk;
            next_worker_idx_ = 1u;
            active_workers_ = uint32_t(workers_.size());
            ++generation_;
        }
        cv_start_.notify_all();
        // Calling thread executes slice 0 immediately.
        fn(0, std::min(chunk, total_rows));
        std::unique_lock<std::mutex> lk(mu_);
        cv_done_.wait(lk, [&] { return active_workers_ == 0u; });
        task_fn_ = nullptr;
    }

private:
    void EnsureStarted() {
        if (started_) return;
        started_ = true;
        unsigned hw = std::thread::hardware_concurrency();
        unsigned n = hw >= 6u ? 3u : (hw >= 4u ? 2u : (hw >= 2u ? 1u : 0u));
        workers_.reserve(n);
        for (unsigned i = 0; i < n; ++i) {
            workers_.emplace_back([this] { WorkerLoop(); });
        }
    }

    void Shutdown() {
        if (!started_) return;
        {
            std::lock_guard<std::mutex> lk(mu_);
            stop_ = true;
        }
        cv_start_.notify_all();
        for (std::thread& t : workers_) {
            if (t.joinable()) t.join();
        }
        workers_.clear();
    }

    void WorkerLoop() {
        uint64_t seen_gen = 0;
        for (;;) {
            const std::function<void(uint32_t, uint32_t)>* fn = nullptr;
            uint32_t begin = 0, end = 0;
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_start_.wait(lk, [&] { return stop_ || generation_ != seen_gen; });
                if (stop_) return;
                seen_gen = generation_;
                fn = task_fn_;
                uint32_t idx = next_worker_idx_++;
                begin = idx * task_chunk_;
                end = std::min(begin + task_chunk_, task_total_);
            }
            if (fn && begin < end) (*fn)(begin, end);
            {
                std::lock_guard<std::mutex> lk(mu_);
                if (--active_workers_ == 0u) cv_done_.notify_one();
            }
        }
    }

    bool started_ = false;
    bool stop_ = false;
    std::mutex mu_;
    std::condition_variable cv_start_;
    std::condition_variable cv_done_;
    std::vector<std::thread> workers_;
    const std::function<void(uint32_t, uint32_t)>* task_fn_ = nullptr;
    uint32_t task_total_ = 0;
    uint32_t task_chunk_ = 0;
    uint32_t next_worker_idx_ = 0;
    uint32_t active_workers_ = 0;
    uint64_t generation_ = 0;
};

void DecodeDxtRows(Host host, const uint8_t* in, size_t in_size, uint32_t row_pitch, uint32_t w, uint32_t h,
                   uint32_t s, uint32_t bw, uint32_t bh, uint32_t by_begin, uint32_t by_end, uint32_t* dst_slice) {
    uint32_t block = host == Host::BC1 ? 8 : 16;
    uint32_t pal[4];
    for (uint32_t by = by_begin; by < by_end; by++) {
        uint32_t max_y = std::min(4u, h - by * 4u);
        for (uint32_t bx = 0; bx < bw; bx++) {
            size_t at = (size_t(s) * bh + by) * row_pitch + size_t(bx) * block;
            if (at + block > in_size) {
                for (uint32_t y = 0; y < max_y; y++)
                    std::memset(dst_slice + (by * 4u + y) * w + bx * 4u, 0, std::min(4u, w - bx * 4u) * 4u);
                continue;
            }
            const uint8_t* b = &in[at];
            const uint8_t* cb = (host == Host::BC1) ? b : (b + 8);
            DecodeColourPalette(cb, host == Host::BC1, pal);
            uint32_t bits = uint32_t(cb[4]) | (uint32_t(cb[5]) << 8) | (uint32_t(cb[6]) << 16) |
                            (uint32_t(cb[7]) << 24);
            uint32_t max_x = std::min(4u, w - bx * 4u);
            uint32_t* block_dst = dst_slice + size_t(by * 4u) * w + bx * 4u;

            if (host == Host::BC1) {
                if (max_x == 4u && max_y == 4u) {
                    for (uint32_t y = 0; y < 4u; y++) {
                        uint32_t* row = block_dst + y * w;
                        row[0] = pal[bits & 3u];
                        row[1] = pal[(bits >> 2) & 3u];
                        row[2] = pal[(bits >> 4) & 3u];
                        row[3] = pal[(bits >> 6) & 3u];
                        bits >>= 8;
                    }
                } else {
                    for (uint32_t y = 0; y < max_y; y++) {
                        uint32_t* row = block_dst + y * w;
                        for (uint32_t x = 0; x < max_x; x++) row[x] = pal[(bits >> ((y * 4u + x) * 2u)) & 3u];
                    }
                }
            } else if (host == Host::BC2) {
                if (max_x == 4u && max_y == 4u) {
                    for (uint32_t y = 0; y < 4u; y++) {
                        uint32_t* row = block_dst + y * w;
                        uint16_t ab = uint16_t(b[y * 2u]) | (uint16_t(b[y * 2u + 1u]) << 8);
                        row[0] = (pal[bits & 3u] & 0x00FFFFFFu) | (uint32_t((ab & 15u) * 17u) << 24);
                        row[1] = (pal[(bits >> 2) & 3u] & 0x00FFFFFFu) | (uint32_t(((ab >> 4) & 15u) * 17u) << 24);
                        row[2] = (pal[(bits >> 4) & 3u] & 0x00FFFFFFu) | (uint32_t(((ab >> 8) & 15u) * 17u) << 24);
                        row[3] = (pal[(bits >> 6) & 3u] & 0x00FFFFFFu) | (uint32_t(((ab >> 12) & 15u) * 17u) << 24);
                        bits >>= 8;
                    }
                } else {
                    for (uint32_t y = 0; y < max_y; y++) {
                        uint32_t* row = block_dst + y * w;
                        for (uint32_t x = 0; x < max_x; x++) {
                            uint32_t i = y * 4u + x;
                            uint32_t a = ((b[i >> 1] >> ((i & 1u) * 4u)) & 15u) * 17u;
                            row[x] = (pal[(bits >> (i * 2u)) & 3u] & 0x00FFFFFFu) | (a << 24);
                        }
                    }
                }
            } else {
                uint32_t a[8] = {b[0], b[1]};
                if (a[0] > a[1]) {
                    for (uint32_t i = 1; i < 7u; i++) a[i + 1u] = (((7u - i) * a[0] + i * a[1]) * 9363u) >> 16;
                } else {
                    for (uint32_t i = 1; i < 5u; i++) a[i + 1u] = (((5u - i) * a[0] + i * a[1]) * 13108u) >> 16;
                    a[6] = 0;
                    a[7] = 255u;
                }
                uint64_t abits = uint64_t(b[2]) | (uint64_t(b[3]) << 8) | (uint64_t(b[4]) << 16) |
                                 (uint64_t(b[5]) << 24) | (uint64_t(b[6]) << 32) | (uint64_t(b[7]) << 40);
                if (max_x == 4u && max_y == 4u) {
                    for (uint32_t y = 0; y < 4u; y++) {
                        uint32_t* row = block_dst + y * w;
                        row[0] = (pal[bits & 3u] & 0x00FFFFFFu) | (a[abits & 7u] << 24);
                        row[1] = (pal[(bits >> 2) & 3u] & 0x00FFFFFFu) | (a[(abits >> 3) & 7u] << 24);
                        row[2] = (pal[(bits >> 4) & 3u] & 0x00FFFFFFu) | (a[(abits >> 6) & 7u] << 24);
                        row[3] = (pal[(bits >> 6) & 3u] & 0x00FFFFFFu) | (a[(abits >> 9) & 7u] << 24);
                        bits >>= 8;
                        abits >>= 12;
                    }
                } else {
                    for (uint32_t y = 0; y < max_y; y++) {
                        uint32_t* row = block_dst + y * w;
                        for (uint32_t x = 0; x < max_x; x++) {
                            uint32_t i = y * 4u + x;
                            row[x] = (pal[(bits >> (i * 2u)) & 3u] & 0x00FFFFFFu) |
                                     (a[(abits >> (i * 3u)) & 7u] << 24);
                        }
                    }
                }
            }
        }
    }
}

// a level of DXT1, 3 or 5 blocks (bw x bh per slice, row_pitch bytes a block row) into w x h BGRA texels
bool DecodeDxt(Host host, const std::vector<uint8_t>& in, uint32_t row_pitch, uint32_t w, uint32_t h, uint32_t z,
               std::vector<uint8_t>& out, DxtWorkerPool* pool) {
    uint32_t bw = std::max(1u, (w + 3) / 4), bh = std::max(1u, (h + 3) / 4);
    size_t out_bytes = size_t(w) * h * z * 4;
    out.resize(out_bytes);
    if ((w & 3u) || (h & 3u)) std::memset(out.data(), 0, out_bytes);
    auto* dst_all = reinterpret_cast<uint32_t*>(out.data());
    bool used_parallel = false;
    for (uint32_t s = 0; s < z; s++) {
        uint32_t* dst_slice = dst_all + size_t(s) * w * h;
        if (pool && bh >= 32u && bw >= 16u) {
            used_parallel = true;
            pool->RunRange(bh, [&](uint32_t by0, uint32_t by1) {
                DecodeDxtRows(host, in.data(), in.size(), row_pitch, w, h, s, bw, bh, by0, by1, dst_slice);
            });
        } else {
            DecodeDxtRows(host, in.data(), in.size(), row_pitch, w, h, s, bw, bh, 0, bh, dst_slice);
        }
    }
    return used_parallel;
}

// ---- device memory: 64 MB blocks per memory type, first fit inside them; big allocations get their own

class Allocator {
public:
    struct Alloc {
        VkDeviceMemory mem = VK_NULL_HANDLE;
        VkDeviceSize off = 0, size = 0;
        uint8_t* map = nullptr;
        int block = -1;  // -1: memory of its own
    };

    void Init(VkPhysicalDevice pd, VkDevice dev) {
        dev_ = dev;
        vkGetPhysicalDeviceMemoryProperties(pd, &props_);
    }

    bool Get(const VkMemoryRequirements& r, VkMemoryPropertyFlags want, VkMemoryPropertyFlags nice, bool linear, Alloc& out) {
        int type = Type(r.memoryTypeBits, want | nice);
        if (type < 0) type = Type(r.memoryTypeBits, want);
        if (type < 0) return false;
        bool host = props_.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
        std::lock_guard lock(m_);
        if (r.size > kBlock / 4) {
            out = {};
            if (!Allocate(uint32_t(type), r.size, out.mem)) return false;
            out.size = r.size;
            if (host) vkMapMemory(dev_, out.mem, 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void**>(&out.map));
            return true;
        }
        for (size_t i = 0; i < blocks_.size(); i++) {
            Block& b = blocks_[i];
            if (b.type != uint32_t(type) || b.linear != linear) continue;
            if (Carve(b, r, out)) {
                out.block = int(i);
                return true;
            }
        }
        Block b;
        b.type = uint32_t(type);
        b.linear = linear;
        if (!Allocate(b.type, kBlock, b.mem)) return false;
        if (host) vkMapMemory(dev_, b.mem, 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void**>(&b.map));
        b.free[0] = kBlock;
        blocks_.push_back(std::move(b));
        Carve(blocks_.back(), r, out);
        out.block = int(blocks_.size() - 1);
        return true;
    }

    void Free(Alloc& a) {
        if (!a.mem) return;
        std::lock_guard lock(m_);
        if (a.block < 0) {
            vkFreeMemory(dev_, a.mem, nullptr);
        } else {
            auto& free = blocks_[size_t(a.block)].free;
            auto it = free.emplace(a.off, a.size).first;
            if (auto next = std::next(it); next != free.end() && it->first + it->second == next->first) {
                it->second += next->second;
                free.erase(next);
            }
            if (it != free.begin()) {
                auto prev = std::prev(it);
                if (prev->first + prev->second == it->first) {
                    prev->second += it->second;
                    free.erase(it);
                }
            }
        }
        a = {};
    }

    bool HostCoherent(const Alloc& a) const {
        uint32_t type = a.block < 0 ? own_type_ : blocks_[size_t(a.block)].type;
        return props_.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    }

private:
    static constexpr VkDeviceSize kBlock = 64ull << 20;
    struct Block {
        VkDeviceMemory mem = VK_NULL_HANDLE;
        uint32_t type = 0;
        bool linear = false;
        uint8_t* map = nullptr;
        std::map<VkDeviceSize, VkDeviceSize> free;  // offset to size
    };

    int Type(uint32_t bits, VkMemoryPropertyFlags want) const {
        for (uint32_t i = 0; i < props_.memoryTypeCount; i++)
            if ((bits >> i & 1) && (props_.memoryTypes[i].propertyFlags & want) == want) return int(i);
        return -1;
    }

    bool Allocate(uint32_t type, VkDeviceSize size, VkDeviceMemory& mem) {
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = size;
        ai.memoryTypeIndex = type;
        own_type_ = type;
        if (vkAllocateMemory(dev_, &ai, nullptr, &mem) == VK_SUCCESS) return true;
        LOGE("vulkan: out of device memory (%llu bytes)", (unsigned long long)size);
        return false;
    }

    bool Carve(Block& b, const VkMemoryRequirements& r, Alloc& out) {
        for (auto it = b.free.begin(); it != b.free.end(); ++it) {
            VkDeviceSize o = it->first, s = it->second;
            VkDeviceSize at = (o + r.alignment - 1) / r.alignment * r.alignment;
            if (at + r.size > o + s) continue;
            b.free.erase(it);
            if (at > o) b.free[o] = at - o;
            if (at + r.size < o + s) b.free[at + r.size] = o + s - at - r.size;
            out.mem = b.mem;
            out.off = at;
            out.size = r.size;
            out.map = b.map ? b.map + at : nullptr;
            return true;
        }
        return false;
    }

    VkDevice dev_ = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties props_{};
    std::vector<Block> blocks_;
    uint32_t own_type_ = 0;
    std::mutex m_;
};

struct Image {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;    // sampled: every level, a depth image's depth alone
    VkImageView attach = VK_NULL_HANDLE;  // as a render target: level 0, depth and stencil
    Allocator::Alloc mem;
    VkFormat fmt = VK_FORMAT_UNDEFINED;
    uint32_t w = 1, h = 1, d = 1, layers = 1, levels = 1;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    uint64_t cb_render_seq = 0;
    bool depth = false, stencil = false;
    explicit operator bool() const { return image != VK_NULL_HANDLE; }
};

struct Buffer {
    VkBuffer buf = VK_NULL_HANDLE;
    Allocator::Alloc mem;
};

// Persistent DEVICE_LOCAL static geometry / object cache entry (+ cached 3D AABB for O(1) frustum culling)
struct StaticBuf {
    Buffer gpu;
    uint32_t bytes = 0;
    uint64_t epoch = 0;
    uint64_t fast_sig = 0;
    uint64_t last_frame = 0;
    // Reading cached bounds keeps the entry resident without proving GPU reuse.
    uint64_t last_upload_frame = 0;
    uint64_t bounds_epoch = 0;
    uint32_t stable_frames = 0;
    bool promoted = false;
    bool queued = false;
    bool has_aabb = false;
    bool has_unit_uv = false;
    bool unit_uv = false;
    uint32_t aabb_stride = 0;
    uint32_t aabb_offset = 0;
    uint32_t aabb_vcount = 0;
    uint32_t unit_uv_stride = 0;
    uint32_t unit_uv_vcount = 0;
    uint64_t unit_uv_layout = 0;
    float min_p[3] = {};
    float max_p[3] = {};
};

struct PendingStaticPromote {
    uint64_t key = 0;
    uint32_t guest_va = 0;
    uint32_t bytes = 0;
    uint64_t epoch = 0;
    uint64_t fast_sig = 0;
};

// a console surface the renderer draws into
struct Target {
    Image img;
    Image msaa;                   // optional MSAA 2x/4x companion image resolved directly into img
    bool depth = false;
    uint32_t gw = 0, gh = 0, w = 0, h = 0;
    uint32_t data = 0, bytes = 0;
    uint64_t epoch = 0, sig = 0;  // last lock seen, guest memory as last matched
    bool drawn = false;           // the GPU wrote it since the last readback
    uint64_t draw_gen = 0;        // monotonic write generation for dynamic cubemap face sync
    std::vector<uint8_t> read;    // what Sync left in guest memory
    Image fb;                     // copy read by draws that sample the target they render to
};

struct Tex {
    Image img;
    TextureDesc d;
    VkFormat fmt = VK_FORMAT_UNDEFINED;
    bool decode = false;  // DXT decoded on the CPU
    bool is_rt_cube = false;
    std::array<uint64_t, 6> face_gen{};
    uint32_t levels = 1;
    VkDeviceSize mem_bytes = 0;
    uint64_t sig = 0;
    uint64_t fast_sig = 0;
    uint64_t epoch = 0;
    uint64_t frame = 0;
    uint64_t palette = 0;
    uint32_t stable_frames = 0;
    int8_t xbox_btn = -1;
    int8_t font_patch_style = -1;
    const struct XboxFontPagePatch* font_patch = nullptr;
};

enum XboxBtnId : int8_t {
    kXbBtnA = 0,
    kXbBtnB,
    kXbBtnX,
    kXbBtnY,
    kXbBtnLB,
    kXbBtnRB,
    kXbBtnLT,
    kXbBtnRT,
    kXbBtnLS,
    kXbBtnRS,
    kXbBtnBack,
    kXbBtnMenu,
    kXbBtnCount
};

constexpr uint32_t kBtnStyleCount = 2u;  // 0 = Xbox, 1 = PlayStation

constexpr const char* kXboxBtnFiles[kXbBtnCount] = {
    "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS", "Back", "Menu"
};

constexpr const char* kPsBtnFiles[kXbBtnCount] = {
    "Cross", "Circle", "Square", "Triangle", "L1", "R1", "L2", "R2", "L3", "R3", "Create", "Options"
};

int8_t MatchNativeXboxButton(const TextureDesc& d, const FormatInfo& fi, const uint8_t* p) {
    if (!p || d.cube || d.depth != 1u || d.linear || !fi.compressed) {
        return -1;
    }
    uint32_t bytes = 0;
    if (d.width == 32u && d.height == 32u) {
        bytes = (fi.host == Host::BC1) ? 512u : 1024u;
    } else if (d.width == 16u && d.height == 16u && fi.host != Host::BC1) {
        bytes = 256u;
    } else {
        return -1;
    }
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint32_t i = 0; i < bytes; ++i) {
        h ^= p[i];
        h *= 0x100000001B3ull;
    }
    switch (h) {
        case 0x1DD0E98BBA3C4734ull:  // bg_main/career/arcade/options/savegame/network A (32x32)
        case 0x1ED1B38A3D02B131ull:  // garage A (32x32)
        case 0x3C6575BC5BE467FBull:  // dlres.xpr A (32x32)
        case 0xB0E921D42887BA10ull:  // bg_arcade Cross -> A (32x32)
        case 0x198F877C115898C9ull:  // garage Cross -> A (32x32)
        case 0xE5AEDF4EBE0269CDull:  // texture_x/prompt_a.tex (16x16)
        case 0x0B3DCBEFB6A5D878ull:  // texture_x/prompt_cross.tex -> A (16x16)
        case 0xFC6F79629D5D80B7ull:  // navsys_inrace Cross -> A (16x16)
            return kXbBtnA;
        case 0x79B8B118FC3EB8BEull:  // bg_main/career/arcade/options/savegame/network B (32x32)
        case 0x123758910B270312ull:  // garage B (32x32)
        case 0xDBB29DCEB911C824ull:  // dlres.xpr B (32x32)
        case 0x4D41A681C7989624ull:  // texture_x/prompt_b.tex (16x16)
        case 0x1BE0862F0249EF54ull:  // texture_x/prompt_circle.tex -> B (16x16)
            return kXbBtnB;
        case 0xA9859379F06D3FC6ull:  // bg_options/network X (32x32)
        case 0xF768BCD0D5B08F40ull:  // dlres.xpr X (32x32)
        case 0x624670AF6539A50Cull:  // bg_network Square -> X (32x32)
            return kXbBtnX;
        case 0x5F557F6159E7BF1Full:  // bg_arcade/savegame Y (32x32)
        case 0xA3426850FD0EF55Aull:  // bg_arcade Triangle -> Y (32x32)
        case 0xF7B1FD6B3E10E285ull:  // garage Triangle -> Y (32x32)
        case 0xC319C319AC2F52B6ull:  // texture_x/prompt_y.tex (16x16)
        case 0xE480851D05C9C32Full:  // texture_x/prompt_triangle.tex -> Y (16x16)
        case 0xED50FA3ECBEFE8F5ull:  // navsys_inrace Triangle -> Y (16x16)
            return kXbBtnY;
        case 0x5A44409BE31259E8ull:  // toplevel_x White -> LB (32x32)
            return kXbBtnLB;
        case 0x75C5668FE4845D4Bull:  // toplevel_x Black -> RB (32x32)
            return kXbBtnRB;
        case 0x8661D44114345A97ull:  // bg_network L -> LT (32x32)
            return kXbBtnLT;
        case 0x32ED6AF4F14D40B8ull:  // bg_options R -> RT (32x32)
            return kXbBtnRT;
        default:
            return -1;
    }
}

struct XboxFontGlyphSlot {
    uint8_t x, y, w, h;
    XboxBtnId btn;
};

struct XboxFontPagePatch {
    const char* name;
    const XboxFontGlyphSlot* slots;
    uint32_t count;
};

constexpr XboxFontGlyphSlot kSmallspace06Slots[] = {
    {0, 28, 30, 31, kXbBtnX},    // U+20DE (Square -> Xbox X)
    {56, 28, 30, 31, kXbBtnB},   // U+2206 (Circle -> Xbox B)
    {86, 28, 31, 31, kXbBtnA},   // U+2297 (XButton -> Xbox A)
    {0, 59, 37, 35, kXbBtnLT},   // U+2514 (L1 -> Xbox L Trigger)
    {37, 59, 37, 36, kXbBtnRT},  // U+2518 (R1 -> Xbox R Trigger)
    {74, 59, 37, 32, kXbBtnLB},  // U+255A (L2 -> Xbox White / LB)
    {0, 95, 39, 32, kXbBtnRB},   // U+255D (R2 -> Xbox Black / RB)
};

constexpr XboxFontGlyphSlot kSmallspace07Slots[] = {
    {0, 35, 30, 31, kXbBtnY},    // U+3007 (Triangle -> Xbox Y)
};

constexpr XboxFontGlyphSlot kSmallspaceNoOutline03Slots[] = {
    {18, 78, 26, 27, kXbBtnX},   // U+20DE
    {44, 78, 26, 27, kXbBtnB},   // U+2206
    {87, 78, 27, 27, kXbBtnA},   // U+2297
};

constexpr XboxFontGlyphSlot kSmallspaceNoOutline04Slots[] = {
    {0, 0, 33, 31, kXbBtnLT},    // U+2514
    {33, 0, 33, 32, kXbBtnRT},   // U+2518
    {66, 0, 33, 28, kXbBtnLB},   // U+255A
    {0, 32, 35, 28, kXbBtnRB},   // U+255D
    {0, 63, 26, 27, kXbBtnY},    // U+3007
};

const XboxFontPagePatch* MatchXboxFontPage(const TextureDesc& d, const uint8_t* p) {
    if (!p || d.format != 0x0Bu || d.width != 128u || d.height != 128u || d.cube || d.depth != 1u || d.linear) {
        return nullptr;
    }
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint32_t i = 0; i < 16384u; ++i) {
        h ^= p[i];
        h *= 0x100000001B3ull;
    }
    static constexpr XboxFontPagePatch kPatchSmallspace06 = {
        "smallspace_06", kSmallspace06Slots, uint32_t(std::size(kSmallspace06Slots))};
    static constexpr XboxFontPagePatch kPatchSmallspace07 = {
        "smallspace_07", kSmallspace07Slots, uint32_t(std::size(kSmallspace07Slots))};
    static constexpr XboxFontPagePatch kPatchNoOutline03 = {
        "smallspacenooutline_03", kSmallspaceNoOutline03Slots, uint32_t(std::size(kSmallspaceNoOutline03Slots))};
    static constexpr XboxFontPagePatch kPatchNoOutline04 = {
        "smallspacenooutline_04", kSmallspaceNoOutline04Slots, uint32_t(std::size(kSmallspaceNoOutline04Slots))};
    switch (h) {
        case 0x094C65808A421901ull: return &kPatchSmallspace06;
        case 0xA9229AF8BC41A37Dull: return &kPatchSmallspace07;
        case 0xD510A402AE7201D1ull: return &kPatchNoOutline03;
        case 0x593EBB6DCF84F61Bull: return &kPatchNoOutline04;
        default: return nullptr;
    }
}

struct PsoKey {
    uint64_t vs;
    uint64_t ps;
    uint32_t regs;
    uint32_t topo;  // Topology, strip at bit 4
    uint32_t has_rt;
    uint32_t has_ds;
    uint32_t elements[16];  // per register: DXGI format, buffer << 8, offset << 16
    uint32_t strides[16];
    uint32_t buffers;
    uint32_t blend, src, dst, op, wmask;
    uint32_t zen, zwrite, zfunc;
    uint32_t sten, sfunc, smask, swmask, sfail, szfail, spass;
    uint32_t cull, ccw, fill;
    int32_t zbias;
    float zslope;
    uint32_t rtfmt;
    uint32_t samples;
    uint32_t has_resolve;
};

struct BlitOptions {
    bool gamma = false;
    bool alpha = false;
    uint32_t taps = 1;
    float mul = 1;
    bool over = false;  // premultiplied over the target, which keeps its alpha
};

struct DrawTextures {
    uint32_t city_mips = 0;
    TexInfo info[4];
    TextureDesc desc[4] = {};
    bool valid[4] = {};
    VkImageView view[4] = {};
    VkFormat fmt[4] = {};
    uint32_t levels[4] = {1, 1, 1, 1};
    bool rt[4] = {};
    float k[4] = {1, 1, 1, 1};
    float wide[4] = {};
    bool blur[4] = {};
    uint32_t gw[4] = {};  // a render target's guest width, 0 for any other texture
};

struct DrawShaders {
    bool prog = false;
    bool fixed_transform = false;
    FixedKey fk;
    uint64_t vkey = 0, vh = 0, pkey = 0, ph = 0;
    VkShaderModule vs = VK_NULL_HANDLE, ps = VK_NULL_HANDLE;
};

struct GuestExtent {
    uint32_t w, h;
};

// ---- what the console's state asks of a draw

// the game's 2D layer leaves oPos.w at 0: screen space, drawn with w = 1 as XYZRHW is
std::string VertexProgram(const VertexShader& vs, uint16_t regs, uint64_t decode) {
    const std::string clamp = "    p.w = magclamp(p.w);\n";
    const std::string screen_space = "    p.w = p.w == 0 ? 1 : magclamp(p.w);\n";
    std::string src = VertexProgramHlsl(vs.program, regs, decode);
    size_t at = src.find(clamp);
    if (at != std::string::npos) src.replace(at, clamp.size(), screen_space);
    return src;
}

// a point list writes its size: Vulkan leaves it undefined otherwise; empty when the source has no main to wrap
std::string PointsHlsl(const std::string& src) {
    size_t at = src.find("VOut main(");
    if (at == std::string::npos) return {};
    size_t p = at + 10, sp = src.find(' ', p);
    std::string type = src.substr(p, sp - p);
    // the module's entry point is named main: the program's own main goes by another name
    std::string out = src;
    out.replace(at, 10, "VOut vs_body(");
    return out + "\nVOut main_points(" + type + " i, out float psize : PSIZE) { psize = 1; return vs_body(i); }\n";
}

// Map fractional guest bounds conservatively to integer target pixels so right/bottom edges match draws.
inline VkRect2D ClampScaledRect(float x0, float y0, float x1, float y1, float sx, float sy, int32_t max_w, int32_t max_h) {
    if (!(x1 > x0 && y1 > y0)) return {};
    constexpr float kEps = 1e-4f;
    const int32_t l = std::clamp(int32_t(std::floor(x0 * sx + kEps)), 0, max_w);
    const int32_t tp = std::clamp(int32_t(std::floor(y0 * sy + kEps)), 0, max_h);
    const int32_t r = std::clamp(int32_t(std::ceil(x1 * sx - kEps)), 0, max_w);
    const int32_t b = std::clamp(int32_t(std::ceil(y1 * sy - kEps)), 0, max_h);
    return {{l, tp}, {uint32_t(std::max(r - l, 0)), uint32_t(std::max(b - tp, 0))}};
}

inline void ScaledScissorBounds(const State& s, float sx, float sy, int32_t max_w, int32_t max_h,
                                int32_t& x0, int32_t& y0, int32_t& x1, int32_t& y1) {
    float fx0 = s.viewport.x, fy0 = s.viewport.y;
    float fx1 = s.viewport.x + s.viewport.w, fy1 = s.viewport.y + s.viewport.h;
    if (s.scissor_count) {
        fx0 = std::max(fx0, float(s.scissors[0]));
        fy0 = std::max(fy0, float(s.scissors[1]));
        fx1 = std::min(fx1, float(s.scissors[2]));
        fy1 = std::min(fy1, float(s.scissors[3]));
    }
    const VkRect2D rc = ClampScaledRect(fx0, fy0, fx1, fy1, sx, sy, max_w, max_h);
    x0 = rc.offset.x;
    y0 = rc.offset.y;
    x1 = rc.offset.x + int32_t(rc.extent.width);
    y1 = rc.offset.y + int32_t(rc.extent.height);
}

bool UnitTexcoords(const Assembled& a) {
    constexpr float kLo = -1e-4f, kHi = 1.0001f;
    constexpr uint32_t kSmallDrawVertices = 4096;
    if (!a.vertex_count || a.vertex_count > kSmallDrawVertices) return false;
    bool any = false;
    constexpr int kPositionRegister = 0;  // D3DVSDE_POSITION; 2D sprites send x, y in pixels as FLOAT2
    for (int r = kPositionRegister + 1; r < 16; r++) {
        const VertexElement& e = a.elements[size_t(r)];
        if (!(a.regs >> r & 1)) continue;
        if (e.format != DXGI_FORMAT_R32G32_FLOAT && e.format != DXGI_FORMAT_R32G32B32_FLOAT &&
            e.format != DXGI_FORMAT_R32G32B32A32_FLOAT) {
            continue;
        }
        const VertexBuffer& vb = a.buffers[e.buffer];
        if (!vb.src || !vb.stride || uint64_t(a.vertex_count) * vb.stride > vb.bytes) return false;
        for (uint32_t v = 0; v < a.vertex_count; v++) {
            float uv[2];
            std::memcpy(uv, vb.src + size_t(v) * vb.stride + e.offset, sizeof(uv));
            if (!(uv[0] >= kLo && uv[0] <= kHi && uv[1] >= kLo && uv[1] <= kHi)) return false;
        }
        any = true;
    }
    return any;
}

constexpr uint32_t kTaddressWrap = 1;
constexpr uint32_t kTaddressClamp = 3;

bool AnyStageWraps(const State& s) {
    for (const auto& t : s.tss)
        if (t[kTssAddressU] == kTaddressWrap || t[kTssAddressV] == kTaddressWrap) return true;
    return false;
}

constexpr uint32_t kFmtD16 = 0x2C;
constexpr uint32_t kFmtLinD16 = 0x30;
uint8_t ShadowDepthKind(uint32_t format) { return format == kFmtD16 || format == kFmtLinD16 ? 2 : 1; }

uint32_t GuestPitch(uint32_t width) { return (width * 4 + 63) & ~63u; }

constexpr uint32_t kSigWholeMax = 4096;
constexpr uint32_t kSigSamples = 32;
constexpr uint32_t kSigSampleBytes = 64;

uint64_t MemSig(uint32_t data, uint32_t total) {
    const uint8_t* p = static_cast<const uint8_t*>(kernel::HostPtr(data));
    uint64_t sig = Hash(&total, sizeof(total));
    if (total <= kSigWholeMax) return Hash(p, total, sig);
    for (uint32_t i = 0; i < kSigSamples; i++) {
        const uint8_t* sample = p + uint64_t(total - kSigSampleBytes) * i / (kSigSamples - 1);
        sig = Hash(sample, kSigSampleBytes, sig);
    }
    return sig;
}

// Ultra-lightweight 4-point (128-byte) signature for unchanged static guest textures.
uint64_t FastMemSig(uint32_t data, uint32_t total) {
    const uint8_t* p = static_cast<const uint8_t*>(kernel::HostPtr(data));
    uint64_t sig = Hash(&total, sizeof(total));
    if (total <= 256u) return Hash(p, total, sig);
    constexpr uint32_t kFastSample = 32u;
    const uint32_t span = total - kFastSample;
    sig = Hash(p, kFastSample, sig);
    sig = Hash(p + (span / 3u), kFastSample, sig);
    sig = Hash(p + ((span * 2u) / 3u), kFastSample, sig);
    sig = Hash(p + span, kFastSample, sig);
    return sig;
}

// Fast 8-point content fingerprint for intra-frame static vertex/index buffer deduplication.
uint64_t FastBufSig(const uint8_t* p, uint32_t total) {
    uint64_t sig = Hash(&total, sizeof(total));
    if (total <= 256u) return Hash(p, total, sig);
    constexpr uint32_t kSample = 32u;
    const uint32_t span = total - kSample;
    for (uint32_t i = 0; i < 8u; ++i) {
        sig = Hash(p + (uint64_t(span) * i / 7u), kSample, sig);
    }
    return sig;
}

bool Changed(const Target& t) {
    if (t.drawn || t.read.empty()) return false;
    uint32_t row = t.gw * 4, pitch = GuestPitch(t.gw);
    const uint8_t* p = static_cast<const uint8_t*>(kernel::HostPtr(t.data));
    for (uint32_t y = 0; y < t.gh; y++)
        if (std::memcmp(p + size_t(y) * pitch, &t.read[size_t(y) * row], row)) return true;
    return false;
}

bool LatchCpuWrite(Target& t) {
    uint64_t e = DirtyEpoch(t.data);
    if (e <= t.epoch) return false;
    t.epoch = e;
    uint64_t sig = MemSig(t.data, t.bytes);
    if (sig == t.sig && !Changed(t)) return false;
    t.sig = sig;
    return true;
}

std::vector<uint8_t> LatchCpuChanges(Target& t) {
    std::vector<uint8_t> px(t.read.size(), 0);
    uint32_t guest_pitch = GuestPitch(t.gw);
    const uint8_t* guest = static_cast<const uint8_t*>(kernel::HostPtr(t.data));
    for (uint32_t y = 0; y < t.gh; y++)
        for (uint32_t x = 0; x < t.gw; x++) {
            const uint8_t* c = guest + size_t(y) * guest_pitch + x * 4;
            size_t i = (size_t(y) * t.gw + x) * 4;
            if (!std::memcmp(c, &t.read[i], 4)) continue;
            std::memcpy(&t.read[i], c, 4);
            std::memcpy(&px[i], c, 3);
            px[i + 3] = 255;
        }
    return px;
}

TexKind TextureKind(const TextureDesc& d) {
    if (d.cube) return kTexCube;
    if (d.depth > 1) return kTex3D;
    return kTex2D;
}

bool SameTexture(const Tex& tx, const TextureDesc& d) {
    return tx.img && tx.d.format == d.format && tx.d.width == d.width && tx.d.height == d.height &&
           tx.d.depth == d.depth && tx.d.levels == d.levels && tx.d.cube == d.cube && tx.d.pitch == d.pitch;
}

struct StagePalette {
    uint32_t colours[256] = {};
    uint32_t va = 0;
    uint64_t hash = 0;
};

void ReadStagePalette(const State& s, int stage, const TextureDesc& d, StagePalette& palette) {
    constexpr uint32_t kFmtP8 = 0x0B, kPaletteCommon = 0, kPaletteData = 4, kPaletteSizeShift = 30;
    if (d.format != kFmtP8 || !s.palettes[size_t(stage)]) return;
    uint32_t header = s.palettes[size_t(stage)];
    palette.va = mem::VirtualFromPhysical(kernel::R32(header + kPaletteData));
    uint32_t size_code = kernel::R32(header + kPaletteCommon) >> kPaletteSizeShift;
    size_t bytes = (std::size(palette.colours) >> size_code) * sizeof(uint32_t);
    std::memcpy(palette.colours, kernel::HostPtr(palette.va), bytes);
    palette.hash = Hash(palette.colours, sizeof(palette.colours));
}

constexpr uint32_t kTexfLinear = 2;
constexpr uint32_t kTexfAnisotropic = 3;

uint32_t SimpleState(const State& s, uint32_t method) { return s.simple[method >> 2]; }

DrawShaders ClassifyShaders(const State& s, const Assembled& a) {
    DrawShaders sh;
    sh.prog = (s.vs_handle & 1) && s.vs && !s.vs->program.empty();
    sh.fixed_transform = !sh.prog && !a.pretransformed;
    if (!sh.prog) sh.fk = MakeFixedKey(s);
    return sh;
}

void EnsureProgramHash(const State& s) {
    if (!s.vs->hash) s.vs->hash = Hash(s.vs->program.data(), s.vs->program.size() * 4) | 1;
}

constexpr uint64_t kDeclarationSalt = 0x10000;
constexpr uint64_t kPretransformedSalt = 0x5A5A;
constexpr uint64_t kPointsSalt = 0x9017;
constexpr uint64_t kPixelKeySalt = 0x9E3779B97F4A7C15ull;

uint64_t VertexKey(const State& s, const Assembled& a, const DrawShaders& sh) {
    uint64_t seed = sh.prog ? s.vs->hash ^ a.regs : Hash(&s.vs_handle, 4, a.regs | kDeclarationSalt);
    uint64_t vkey = Hash(&a.decode, 8, seed);
    if (!sh.prog && a.pretransformed) vkey ^= kPretransformedSalt;
    if (!sh.prog) vkey = Hash(&sh.fk, sizeof(sh.fk), vkey);
    if (a.topology == Topology::Points) vkey ^= kPointsSalt;
    return vkey;
}

std::string VertexHlsl(const State& s, const Assembled& a, const DrawShaders& sh) {
    if (sh.prog) return VertexProgram(*s.vs, a.regs, a.decode);
    return FixedVertexHlsl(a.regs, a.pretransformed, a.decode, sh.fk);
}

void KeyBlend(const State& s, PsoKey& k) {
    k.blend = SimpleState(s, kMBlendEnable) != 0;
    if (k.blend) {
        k.src = SimpleState(s, kMSrcBlend);
        k.dst = SimpleState(s, kMDestBlend);
        k.op = SimpleState(s, kMBlendOp);
    }
    uint32_t cw = SimpleState(s, kMColorWriteEnable);
    // console ARGB bytes to Vulkan's RGBA bits
    k.wmask = ((cw >> 16) & 1) | ((cw >> 8) & 1) << 1 | (cw & 1) << 2 | ((cw >> 24) & 1) << 3;
}

void KeyRasterizer(const State& s, const Assembled& a, PsoKey& k) {
    constexpr uint32_t kCullCw = 0x900;
    constexpr uint32_t kCullCcw = 0x901;
    uint32_t cull = s.rs[kRsCullMode];
    k.cull = cull != 0 && a.topology == Topology::Triangles;
    // When culling is enabled, k.ccw selects the surviving front winding; otherwise honor kRsFrontFace for SV_IsFrontFace.
    k.ccw = (cull != 0) ? (cull == kCullCw) : (s.rs[kRsFrontFace] == kCullCcw);
    k.fill = s.rs[kRsFillMode];
}

constexpr float kAlphaTestAlways = 7.0f;

// FOG off leaves the constants as fog disabled: the shaders' fog factor is then 1, the colour as drawn
void FillFogConstants(const State& s, DrawConstants& c) {
    if (!s.rs[kRsFogEnable]) return;
    c.fog[0] = Bits(s.rs[kRsFogStart]);
    c.fog[1] = Bits(s.rs[kRsFogEnd]);
    c.fog[2] = Bits(s.rs[kRsFogDensity]);
    c.fog[3] = float(s.rs[kRsFogTableMode]);
}

void FillSurfaceConstants(const State& s, GuestExtent size, DrawConstants& c) {
    c.surf[0] = float(size.w);
    c.surf[1] = float(size.h);
    c.surf[2] = 1.0f / s.zscale;
    Color(s.rs[kRsFogColor], c.fog_color);
    c.misc[0] = float(SimpleState(s, kMAlphaRef) & 0xFF);
    c.misc[1] = SimpleState(s, kMAlphaTestEnable) ? float(CmpIndex(SimpleState(s, kMAlphaFunc))) : kAlphaTestAlways;
    c.misc[2] = float(CmpIndex(s.rs[kRsShadowFunc]));
    c.misc[3] = s.rs[kRsSpecularEnable] ? 1.0f : 0.0f;
}

void FillCombinerConstants(const State& s, DrawConstants& c) {
    if (s.ps) {
        for (int i = 0; i < 8; i++) {
            Color(SimpleState(s, kMPsConstant0 + i * 4), c.pc[i * 2]);
            Color(SimpleState(s, kMPsConstant1 + i * 4), c.pc[i * 2 + 1]);
        }
        Color(SimpleState(s, kMPsFinalConstant0), c.pc[16]);
        Color(SimpleState(s, kMPsFinalConstant1), c.pc[17]);
    }
    Color(s.rs[kRsTextureFactor], c.tfactor);
}

constexpr float kGlowBoxTexels = 3.0f;
constexpr float kBlurTapTexels = 7.0f / 6;

void FillTexelConstants(int i, const TextureDesc& d, const DrawTextures& stages, DrawConstants& c) {
    c.texsize[i][0] = float(d.width);
    c.texsize[i][1] = float(d.height);
    // the console samples pixels at integer positions, the host half a pixel on: targets are read half a texel back
    if (!stages.rt[i]) return;
    float k = stages.k[i];
    c.texsize[i][2] = -0.5f / (float(d.width) * k);
    c.texsize[i][3] = -0.5f / (float(d.height) * k);
    if (stages.wide[i] > 0) {
        bool blur = stages.blur[i];
        float fw = blur ? kBlurTapTexels : kGlowBoxTexels;
        float per_texel = blur ? 1.0f : 0.5f;
        float n = std::ceil(fw * stages.wide[i] * per_texel);
        c.spread[i][0] = fw / (n * float(d.width) * k);
        c.spread[i][1] = fw / (n * float(d.height) * k);
        c.spread[i][2] = n;
    }
}

void FillTextureConstants(const State& s, const DrawTextures& stages, DrawConstants& c) {
    for (int i = 0; i < 4; i++) {
        if (stages.valid[i]) FillTexelConstants(i, stages.desc[i], stages, c);
        const auto& t = s.tss[size_t(i)];
        c.bump[i][0] = Bits(t[kTssBumpEnvMat00]);
        c.bump[i][1] = Bits(t[kTssBumpEnvMat01]);
        c.bump[i][2] = Bits(t[kTssBumpEnvMat10]);
        c.bump[i][3] = Bits(t[kTssBumpEnvMat11]);
        c.bumpl[i][0] = Bits(t[kTssBumpEnvLScale]);
        c.bumpl[i][1] = Bits(t[kTssBumpEnvLOffset]);
    }
}

void MatMul(const float* x, const float* y, float* o) {
    for (int r = 0; r < 4; r++)
        for (int col = 0; col < 4; col++)
            o[r * 4 + col] = x[r * 4] * y[col] + x[r * 4 + 1] * y[4 + col] + x[r * 4 + 2] * y[8 + col] +
                             x[r * 4 + 3] * y[12 + col];
}

void Transpose(const float* m, float* o) {
    for (int r = 0; r < 4; r++)
        for (int col = 0; col < 4; col++) o[col * 4 + r] = m[r * 4 + col];
}

void InverseTranspose3x3(const float* wv, float* n) {
    float det = wv[0] * (wv[5] * wv[10] - wv[6] * wv[9]) - wv[1] * (wv[4] * wv[10] - wv[6] * wv[8]) +
                wv[2] * (wv[4] * wv[9] - wv[5] * wv[8]);
    float id = det != 0 ? 1.0f / det : 0.0f;
    for (int r = 0; r < 3; r++)
        for (int col = 0; col < 3; col++) {
            int r1 = (r + 1) % 3, r2 = (r + 2) % 3, c1 = (col + 1) % 3, c2 = (col + 2) % 3;
            n[r * 4 + col] = (wv[r1 * 4 + c1] * wv[r2 * 4 + c2] - wv[r1 * 4 + c2] * wv[r2 * 4 + c1]) * id;
        }
}

constexpr size_t kTsView = 2;
constexpr size_t kTsProjection = 3;
constexpr size_t kTsTexture0 = 16;
constexpr size_t kTsWorld = 256;

void ComputeFixedMatricesWorld(const State& s, const float world[16], GuestExtent size, float wv[16], float full[16]) {
    float wvp[16];
    MatMul(world, s.transforms[kTsView].data(), wv);
    MatMul(wv, s.transforms[kTsProjection].data(), wvp);
    const auto& v = s.viewport;
    float sx = float(v.w) / size.w, sy = float(v.h) / size.h;
    float ox = (2.0f * v.x + v.w) / size.w - 1, oy = 1 - (2.0f * v.y + v.h) / size.h;
    float vpm[16] = {sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, v.max_z - v.min_z, 0, ox, oy, v.min_z, 1};
    MatMul(wvp, vpm, full);
}

void ComputeFixedMatrices(const State& s, GuestExtent size, float wv[16], float full[16]) {
    ComputeFixedMatricesWorld(s, s.transforms[kTsWorld].data(), size, wv, full);
}

// Unified screen-normalized projection matrix: maps local (px, py, pz, 1) -> (nx*w, ny*w, nz*w, w),
// where nx in [0, 1] (left->right), ny in [0, 1] (top->bottom), nz in [0, 1] (near->far).
struct ProjScreen {
    float x[4];
    float y[4];
    float z[4];
    float w[4];
};

bool BuildFixedProjScreen(const float full[16], ProjScreen& out) {
    for (int c = 0; c < 4; ++c) {
        const int r = c * 4;
        out.x[c] = 0.5f * (full[r + 0] + full[r + 3]);
        out.y[c] = 0.5f * (full[r + 3] - full[r + 1]);
        out.z[c] = full[r + 2];
        out.w[c] = full[r + 3];
    }
    return std::isfinite(out.w[3]) && std::isfinite(out.x[3]) && std::isfinite(out.y[3]) && std::isfinite(out.z[3]);
}

struct VsMeta {
    uint16_t max_vsc_regs = 192;
    int16_t mvp_cbase = -1;  // >= 0 when 4x4 DP4 MVP on v0 + rcp(w) + optional c[58] + c[59] detected
    bool uses_c58 = false;
};

VsMeta AnalyzeVertexProgram(const std::vector<uint32_t>& prog) {
    VsMeta m{};
    if (prog.size() < 4u) {
        m.max_vsc_regs = 1;
        return m;
    }
    auto fld = [](const uint32_t* t, int sub, int bit, int len) -> uint32_t {
        return (t[sub] >> bit) & ((1u << len) - 1u);
    };
    auto is_ident_swizzle = [](uint32_t s0, uint32_t s1, uint32_t s2, uint32_t s3) -> bool {
        return s0 == 0u && s1 == 1u && s2 == 2u && s3 == 3u;
    };

    uint16_t max_c = 1;
    bool has_relative = false;
    bool bad_c58 = false;
    int dp4_reg = -1;
    int dp4_c[4] = {-1, -1, -1, -1};
    bool dp4_clobbered = false;
    int rcp_reg = -1;
    int scale_reg = -1;
    bool scale_applied_c58 = false;
    bool mad_opos_ok = false;
    bool uses_c58 = false;

    for (size_t n = 0; n + 4u <= prog.size(); n += 4u) {
        const uint32_t* t = &prog[n];
        const uint32_t mac = fld(t, 1, 21, 4);
        const uint32_t ilu = fld(t, 1, 25, 3);
        const uint32_t muxA = fld(t, 2, 26, 2);
        const uint32_t muxB = fld(t, 2, 11, 2);
        const uint32_t muxC = fld(t, 3, 28, 2);
        const bool uses_c = (muxA == 3u || muxB == 3u || muxC == 3u);
        const bool rel = fld(t, 3, 1, 1) != 0u;
        const uint32_t cr = fld(t, 1, 13, 8);
        bool c58_consumed_cleanly = false;
        if (uses_c) {
            if (rel) {
                has_relative = true;
                max_c = 192;
            } else {
                const uint16_t need = uint16_t(std::min<uint32_t>(cr + 1u, 192u));
                if (need > max_c) max_c = need;
            }
        }
        if (mac == 13u) {
            has_relative = true;
            max_c = 192;
        }

        if (!has_relative) {
            const uint32_t r = fld(t, 3, 20, 4);
            const uint32_t mac_mask = (ilu && r == 1u) ? 0u : fld(t, 3, 24, 4);
            const uint32_t ilu_mask = fld(t, 3, 16, 4);
            const uint32_t ir = mac ? 1u : r;

            // Detect DP4 (7) or DPH (6) of v0 with c[cr] into a single lane of temp reg <= 11
            bool matched_dp4 = false;
            if ((mac == 7u || mac == 6u) && !rel && r < 12u &&
                (mac_mask == 8u || mac_mask == 4u || mac_mask == 2u || mac_mask == 1u)) {
                const uint32_t negA = fld(t, 1, 8, 1);
                const uint32_t negB = fld(t, 2, 25, 1);
                const bool idA = !negA && is_ident_swizzle(fld(t, 1, 6, 2), fld(t, 1, 4, 2), fld(t, 1, 2, 2), fld(t, 1, 0, 2));
                const bool idB = !negB && is_ident_swizzle(fld(t, 2, 23, 2), fld(t, 2, 21, 2), fld(t, 2, 19, 2), fld(t, 2, 17, 2));
                const uint32_t vin = fld(t, 1, 9, 4);
                const bool v0_and_c = ((muxA == 2u && vin == 0u && muxB == 3u) ||
                                       (muxB == 2u && vin == 0u && muxA == 3u));
                if (idA && idB && v0_and_c && cr < 192u) {
                    const int lane = (mac_mask == 8u) ? 0 : (mac_mask == 4u) ? 1 : (mac_mask == 2u) ? 2 : 3;
                    if (dp4_reg < 0) dp4_reg = int(r);
                    if (int(r) == dp4_reg && !dp4_clobbered && dp4_c[lane] < 0) {
                        dp4_c[lane] = int(cr);
                        matched_dp4 = true;
                    }
                }
            }

            const bool dp4_done = (dp4_reg >= 0 && dp4_c[0] >= 0 && dp4_c[1] >= 0 && dp4_c[2] >= 0 && dp4_c[3] >= 0);

            // Detect RCP(2) or RCC(3) on dp4_reg.w -> rcp_reg
            if (dp4_done && !dp4_clobbered && (ilu == 2u || ilu == 3u) && muxC == 1u && ilu_mask != 0u && ir < 12u) {
                const uint32_t regC = (fld(t, 2, 0, 2) << 2) | fld(t, 3, 30, 2);
                const uint32_t swC0 = fld(t, 2, 8, 2);
                const uint32_t negC = fld(t, 2, 10, 1);
                if (!negC && int(regC) == dp4_reg && swC0 == 3u) {
                    rcp_reg = int(ir);
                }
            }

            // Detect optional MUL viewport scale:
            //   MUL scale_reg.xyz, rcp_reg.xxxx, c[58]  (followed by MAD oPos.xyz, dp4_reg, scale_reg, c[59])
            //   MUL scale_reg.xyz, dp4_reg.xyz,  c[58]  (followed by MAD oPos.xyz, scale_reg, rcp_reg,   c[59])
            bool matched_mul = false;
            if (dp4_done && !dp4_clobbered && rcp_reg >= 0 && mac == 2u && !rel && cr == 58u &&
                r < 12u && (mac_mask & 0xEu) == 0xEu) {
                const uint32_t regA = fld(t, 2, 28, 4);
                const uint32_t regB = fld(t, 2, 13, 4);
                const uint32_t negA = fld(t, 1, 8, 1);
                const uint32_t negB = fld(t, 2, 25, 1);
                const bool idA = !negA && is_ident_swizzle(fld(t, 1, 6, 2), fld(t, 1, 4, 2), fld(t, 1, 2, 2), fld(t, 1, 0, 2));
                const bool idB = !negB && is_ident_swizzle(fld(t, 2, 23, 2), fld(t, 2, 21, 2), fld(t, 2, 19, 2), fld(t, 2, 17, 2));
                const bool rc_pair = (muxA == 1u && muxB == 3u && !negA && idB);
                const bool cr_pair = (muxB == 1u && muxA == 3u && !negB && idA);
                const int src_r = rc_pair ? int(regA) : (cr_pair ? int(regB) : -1);
                if (src_r == rcp_reg || (src_r == dp4_reg && ((rc_pair && idA) || (cr_pair && idB)))) {
                    scale_reg = int(r);
                    scale_applied_c58 = (src_r == dp4_reg);  // true: dp4*c58 -> expect rcp; false: rcp*c58 -> expect dp4
                    c58_consumed_cleanly = true;
                    matched_mul = true;
                }
            }

            // Detect MAD oPos.xyz, ... + c[59]
            if (dp4_done && !dp4_clobbered && rcp_reg >= 0 && mac == 4u && !rel && cr == 59u) {
                const uint32_t omask = fld(t, 3, 12, 4);
                const bool out_en = fld(t, 3, 11, 1) != 0u;
                const bool use_ilu = fld(t, 3, 2, 1) == 1u;
                const uint32_t o = fld(t, 3, 3, 8) & 0xFu;
                const bool writes_opos_xyz = out_en && !use_ilu && o == 0u && ((omask & 0xEu) == 0xEu);
                if (writes_opos_xyz && muxA == 1u && muxB == 1u && muxC == 3u) {
                    const uint32_t regA = fld(t, 2, 28, 4);
                    const uint32_t regB = fld(t, 2, 13, 4);
                    auto matches_pair = [&](int p, int q) {
                        return (int(regA) == p && int(regB) == q) || (int(regB) == p && int(regA) == q);
                    };
                    if (matches_pair(dp4_reg, rcp_reg)) {
                        mad_opos_ok = true;
                    } else if (scale_reg >= 0 &&
                               matches_pair(scale_applied_c58 ? rcp_reg : dp4_reg, scale_reg)) {
                        mad_opos_ok = true;
                        uses_c58 = true;
                    }
                }
            }

            if (uses_c && !rel && cr == 58u && !c58_consumed_cleanly) {
                bad_c58 = true;
            }

            // Disqualify if dp4_reg / scale_reg overwritten unexpectedly before MAD oPos
            if (!matched_dp4 && !mad_opos_ok && dp4_reg >= 0) {
                const bool wmac = (mac && mac != 13u && mac_mask != 0u);
                const bool wilu = (ilu && ilu_mask != 0u);
                const bool in_place_scale = matched_mul && scale_applied_c58 && int(r) == dp4_reg;
                if ((!in_place_scale && wmac && int(r) == dp4_reg) || (wilu && int(ir) == dp4_reg))
                    dp4_clobbered = true;
                if (!matched_mul && scale_reg >= 0 && ((wmac && int(r) == scale_reg) || (wilu && int(ir) == scale_reg)))
                    scale_reg = -1;
            }
        }

        if (fld(t, 3, 0, 1)) break;
    }

    m.max_vsc_regs = max_c;
    if (!has_relative && !bad_c58 && mad_opos_ok && !dp4_clobbered &&
        dp4_c[0] >= 0 && dp4_c[1] == dp4_c[0] + 1 && dp4_c[2] == dp4_c[0] + 2 && dp4_c[3] == dp4_c[0] + 3 &&
        dp4_c[3] < 192) {
        m.mvp_cbase = int16_t(dp4_c[0]);
        m.uses_c58 = uses_c58;
    }
    return m;
}

bool BuildProgProjScreen(const State& s, GuestExtent size, const VsMeta& meta, ProjScreen& out) {
    if (meta.mvp_cbase < 0 || meta.mvp_cbase + 3 >= 192 || size.w == 0u || size.h == 0u || s.zscale <= 0.0f)
        return false;
    const float* r0 = s.vsc[size_t(meta.mvp_cbase + 0)].data();
    const float* r1 = s.vsc[size_t(meta.mvp_cbase + 1)].data();
    const float* r2 = s.vsc[size_t(meta.mvp_cbase + 2)].data();
    const float* r3 = s.vsc[size_t(meta.mvp_cbase + 3)].data();
    const float* c58 = s.vsc[58].data();
    const float* c59 = s.vsc[59].data();
    const float inv_w = 1.0f / float(size.w);
    const float inv_h = 1.0f / float(size.h);
    const float inv_z = 1.0f / s.zscale;
    const float sx_mul = meta.uses_c58 ? c58[0] : 1.0f;
    const float sy_mul = meta.uses_c58 ? c58[1] : 1.0f;
    const float sz_mul = meta.uses_c58 ? c58[2] : 1.0f;
    for (int c = 0; c < 4; ++c) {
        out.x[c] = (r0[c] * sx_mul + c59[0] * r3[c]) * inv_w;
        out.y[c] = (r1[c] * sy_mul + c59[1] * r3[c]) * inv_h;
        out.z[c] = (r2[c] * sz_mul + c59[2] * r3[c]) * inv_z;
        out.w[c] = r3[c];
    }
    return std::isfinite(out.w[3]) && std::isfinite(out.x[3]) && std::isfinite(out.y[3]) && std::isfinite(out.z[3]);
}

bool HasValidPosStream(const Assembled& a) {
    if (a.vertex_count < 3u || !(a.regs & 1u)) return false;
    const VertexElement& e = a.elements[0];
    if (e.format != DXGI_FORMAT_R32G32B32_FLOAT && e.format != DXGI_FORMAT_R32G32B32A32_FLOAT) return false;
    if (e.buffer >= a.buffer_count) return false;
    const VertexBuffer& vb = a.buffers[e.buffer];
    return vb.src && vb.stride && uint64_t(a.vertex_count) * vb.stride <= vb.bytes;
}

inline void ReadDrawPos(const Assembled& a, uint32_t vtx, float out[3]) {
    const VertexElement& e = a.elements[0];
    const VertexBuffer& vb = a.buffers[e.buffer];
    std::memcpy(out, vb.src + size_t(vtx) * vb.stride + e.offset, sizeof(float) * 3u);
}

inline uint32_t DrawTriCount(const Assembled& a) {
    if (a.topology != Topology::Triangles) return 0u;
    const uint32_t n = a.index_count ? a.index_count : a.draw_count;
    if (a.strip) return (n >= 3u) ? (n - 2u) : 0u;
    return n / 3u;
}

inline bool ReadDrawTriIndices(const Assembled& a, uint32_t tri, uint32_t idx[3]) {
    auto fetch = [&](uint32_t stream_pos, uint32_t& out) -> bool {
        if (!a.index_count) {
            if (stream_pos >= a.vertex_count) return false;
            out = stream_pos;
            return true;
        }
        int64_t v = 0;
        if (a.index16) {
            uint16_t raw = 0;
            std::memcpy(&raw, static_cast<const uint8_t*>(a.index_src) + size_t(stream_pos) * 2u, 2u);
            v = int64_t(raw) + int64_t(a.base_vertex);
        } else {
            uint32_t raw = 0;
            std::memcpy(&raw, static_cast<const uint8_t*>(a.index_src) + size_t(stream_pos) * 4u, 4u);
            v = int64_t(raw) + int64_t(a.base_vertex);
        }
        if (v < 0 || uint64_t(v) >= a.vertex_count) return false;
        out = uint32_t(v);
        return true;
    };
    const uint32_t base = a.strip ? tri : (tri * 3u);
    uint32_t i0 = 0, i1 = 0, i2 = 0;
    if (!fetch(base + 0u, i0) || !fetch(base + 1u, i1) || !fetch(base + 2u, i2)) return false;
    if (a.strip && (tri & 1u)) std::swap(i1, i2);
    if (i0 == i1 || i1 == i2 || i0 == i2) return false;
    idx[0] = i0;
    idx[1] = i1;
    idx[2] = i2;
    return true;
}

struct DrawScreenBounds {
    float nearest_w = 1e30f;
    bool valid = false;
    bool all_front_w = false;
    float min_nx = 0.0f, max_nx = 1.0f;
    float min_ny = 0.0f, max_ny = 1.0f;
    float min_nz = 0.0f;
};

inline bool IsTransientUpVa(uint32_t guest_va) {
    const auto& tel = game::Telemetry();
    const uint32_t va = tel.up_ring_va.load(std::memory_order_acquire);
    const uint32_t sz = tel.up_ring_bytes.load(std::memory_order_relaxed);
    return sz != 0u && guest_va >= va && (guest_va - va) < sz;
}

// Evaluates conservative frustum culling and projects screen-space bounds in a single pass.
// Uses O(1) cached 3D AABBs in static_bufs_ for raw static guest vertex buffers (>= 16 verts).
bool EvaluateDrawBoundsAndFrustumCull(const Assembled& a, const ProjScreen& proj, uint64_t frame_now,
                                      std::unordered_map<uint64_t, StaticBuf>& static_bufs,
                                      size_t max_static_entries, DrawScreenBounds& out_bounds) {
    out_bounds = {};
    if (!HasValidPosStream(a) || a.vertex_count > 65536u) return false;

    const VertexElement& e = a.elements[0];
    const VertexBuffer& vb = a.buffers[e.buffer];
    const bool raw_guest = a.vertices.empty() && (vb.src != a.gathered[e.buffer].data());

    auto project_sample = [&](float px, float py, float pz, uint32_t& all_out) {
        const float cw = px * proj.w[0] + py * proj.w[1] + pz * proj.w[2] + proj.w[3];
        if (cw <= 1e-6f) {
            all_out &= (1u << 4);
            out_bounds.all_front_w = false;
            return;
        }
        const float inv_w = 1.0f / cw;
        const float nx = (px * proj.x[0] + py * proj.x[1] + pz * proj.x[2] + proj.x[3]) * inv_w;
        const float ny = (px * proj.y[0] + py * proj.y[1] + pz * proj.y[2] + proj.y[3]) * inv_w;
        const float nz = (px * proj.z[0] + py * proj.z[1] + pz * proj.z[2] + proj.z[3]) * inv_w;
        uint32_t out = 0u;
        if (nx < -0.06f) out |= (1u << 0);
        if (nx >  1.06f) out |= (1u << 1);
        if (ny < -0.06f) out |= (1u << 2);
        if (ny >  1.06f) out |= (1u << 3);
        if (nz < -0.02f) out |= (1u << 4);
        if (nz >  1.02f) out |= (1u << 5);
        all_out &= out;
        if (cw <= 1e-4f) {
            out_bounds.all_front_w = false;
        } else if (out_bounds.all_front_w) {
            if (cw < out_bounds.nearest_w) out_bounds.nearest_w = cw;
            if (nx < out_bounds.min_nx) out_bounds.min_nx = nx;
            if (nx > out_bounds.max_nx) out_bounds.max_nx = nx;
            if (ny < out_bounds.min_ny) out_bounds.min_ny = ny;
            if (ny > out_bounds.max_ny) out_bounds.max_ny = ny;
            if (nz < out_bounds.min_nz) out_bounds.min_nz = nz;
        }
    };

    auto begin_bounds = [&]() {
        out_bounds.valid = true;
        out_bounds.all_front_w = true;
        out_bounds.min_nx = 1e30f;
        out_bounds.max_nx = -1e30f;
        out_bounds.min_ny = 1e30f;
        out_bounds.max_ny = -1e30f;
        out_bounds.min_nz = 1e30f;
    };

    if (raw_guest && kernel::g_base && a.vertex_count >= 16u) {
        const uintptr_t p_addr = reinterpret_cast<uintptr_t>(vb.src);
        const uintptr_t base = reinterpret_cast<uintptr_t>(kernel::g_base);
        if (p_addr >= base && (p_addr - base) < 0x100000000ull) {
            const uint32_t guest_va = uint32_t(p_addr - base);
            if (!IsTransientUpVa(guest_va)) {
                const uint64_t key = (uint64_t(guest_va) << 32) | uint64_t(vb.bytes);
                auto it = static_bufs.find(key);
                if (it != static_bufs.end() || static_bufs.size() < max_static_entries) {
                    StaticBuf& sb = (it != static_bufs.end()) ? it->second : static_bufs[key];
                    const uint64_t ep = DirtyEpoch(guest_va);
                    if (!sb.has_aabb || sb.bounds_epoch != ep || sb.aabb_stride != vb.stride ||
                        sb.aabb_offset != e.offset || sb.aabb_vcount != a.vertex_count) {
                        float mn[3] = {1e30f, 1e30f, 1e30f};
                        float mx[3] = {-1e30f, -1e30f, -1e30f};
                        for (uint32_t v = 0; v < a.vertex_count; ++v) {
                            float pt[3];
                            ReadDrawPos(a, v, pt);
                            for (int k = 0; k < 3; ++k) {
                                if (pt[k] < mn[k]) mn[k] = pt[k];
                                if (pt[k] > mx[k]) mx[k] = pt[k];
                            }
                        }
                        for (int k = 0; k < 3; ++k) {
                            if (!std::isfinite(mn[k]) || !std::isfinite(mx[k]) || mn[k] > mx[k]) return false;
                        }
                        std::memcpy(sb.min_p, mn, sizeof(mn));
                        std::memcpy(sb.max_p, mx, sizeof(mx));
                        sb.bounds_epoch = ep;
                        sb.aabb_stride = vb.stride;
                        sb.aabb_offset = e.offset;
                        sb.aabb_vcount = a.vertex_count;
                        sb.has_aabb = true;
                    }
                    sb.last_frame = frame_now;
                    begin_bounds();
                    uint32_t all_out = 0x3Fu;
                    for (int i = 0; i < 8; ++i) {
                        const float px = (i & 1) ? sb.max_p[0] : sb.min_p[0];
                        const float py = (i & 2) ? sb.max_p[1] : sb.min_p[1];
                        const float pz = (i & 4) ? sb.max_p[2] : sb.min_p[2];
                        project_sample(px, py, pz, all_out);
                    }
                    return all_out != 0u;
                }
            }
        }
    }

    if (a.vertex_count <= 1024u) {
        begin_bounds();
        uint32_t all_out = 0x3Fu;
        for (uint32_t v = 0; v < a.vertex_count; ++v) {
            float p[3];
            ReadDrawPos(a, v, p);
            project_sample(p[0], p[1], p[2], all_out);
        }
        return all_out != 0u;
    }
    return false;
}

bool CachedUnitTexcoords(const Assembled& a, uint64_t frame_now,
                         std::unordered_map<uint64_t, StaticBuf>& static_bufs,
                         size_t max_static_entries) {
    if (!a.vertex_count || a.vertex_count > 4096u) return false;
    if (a.vertices.empty() && kernel::g_base && a.buffer_count > 0u) {
        uint64_t layout = 0u;
        bool all_raw_vb0 = true;
        for (int r = 1; r < 16; ++r) {
            if (!((a.regs >> r) & 1u)) continue;
            const VertexElement& e = a.elements[size_t(r)];
            if (e.format != DXGI_FORMAT_R32G32_FLOAT && e.format != DXGI_FORMAT_R32G32B32_FLOAT &&
                e.format != DXGI_FORMAT_R32G32B32A32_FLOAT) {
                continue;
            }
            if (e.buffer != 0u) {
                all_raw_vb0 = false;
                break;
            }
            layout ^= (uint64_t(r) | (uint64_t(e.format) << 4) | (uint64_t(e.offset) << 12)) * 0x9E3779B97F4A7C15ull;
            layout = (layout << 7) | (layout >> 57);
        }
        if (!all_raw_vb0) return UnitTexcoords(a);
        if (layout == 0u) return false;
        const VertexBuffer& vb0 = a.buffers[0];
        if (vb0.src && vb0.src != a.gathered[0].data() && vb0.stride &&
            uint64_t(a.vertex_count) * vb0.stride <= vb0.bytes) {
            const uintptr_t p_addr = reinterpret_cast<uintptr_t>(vb0.src);
            const uintptr_t base = reinterpret_cast<uintptr_t>(kernel::g_base);
            if (p_addr >= base && (p_addr - base) < 0x100000000ull) {
                const uint32_t guest_va = uint32_t(p_addr - base);
                if (!IsTransientUpVa(guest_va)) {
                    const uint64_t key = (uint64_t(guest_va) << 32) | uint64_t(vb0.bytes);
                    auto it = static_bufs.find(key);
                    if (it != static_bufs.end() || static_bufs.size() < max_static_entries) {
                        StaticBuf& sb = (it != static_bufs.end()) ? it->second : static_bufs[key];
                        const uint64_t ep = DirtyEpoch(guest_va);
                        if (sb.has_unit_uv && sb.epoch == ep && sb.bytes == vb0.bytes &&
                            sb.unit_uv_stride == vb0.stride && sb.unit_uv_vcount == a.vertex_count &&
                            sb.unit_uv_layout == layout) {
                            sb.last_frame = frame_now;
                            return sb.unit_uv;
                        }
                        const bool uv_unit = UnitTexcoords(a);
                        if (!sb.promoted && (sb.bytes != vb0.bytes || sb.epoch != ep)) {
                            sb.has_aabb = false;
                            sb.has_unit_uv = false;
                            sb.stable_frames = 0;
                            sb.queued = false;
                            sb.fast_sig = 0;
                            sb.bytes = vb0.bytes;
                            sb.epoch = ep;
                        }
                        if (sb.bytes == vb0.bytes && sb.epoch == ep) {
                            sb.unit_uv = uv_unit;
                            sb.unit_uv_stride = vb0.stride;
                            sb.unit_uv_vcount = a.vertex_count;
                            sb.unit_uv_layout = layout;
                            sb.has_unit_uv = true;
                        }
                        sb.last_frame = frame_now;
                        return uv_unit;
                    }
                }
            }
        }
    }
    return UnitTexcoords(a);
}

// Conservative draw-level CPU backface & degenerate culling for small/medium 3D draws.
bool AreAllTrianglesBackfacing(const Assembled& a, const ProjScreen& proj, uint32_t cull_mode) {
    constexpr uint32_t kCullCw = 0x900;
    constexpr uint32_t kCullCcw = 0x901;
    if (cull_mode != kCullCw && cull_mode != kCullCcw) return false;
    if (!HasValidPosStream(a) || a.vertex_count > 192u) return false;
    if (a.index_count && !a.index_src) return false;
    const uint32_t tri_count = DrawTriCount(a);
    if (tri_count == 0u || tri_count > 96u) return false;

    float sx[192], sy[192];
#if defined(__ARM_NEON) || defined(__aarch64__)
    const float32x4_t col0 = {proj.x[0], proj.y[0], proj.z[0], proj.w[0]};
    const float32x4_t col1 = {proj.x[1], proj.y[1], proj.z[1], proj.w[1]};
    const float32x4_t col2 = {proj.x[2], proj.y[2], proj.z[2], proj.w[2]};
    const float32x4_t col3 = {proj.x[3], proj.y[3], proj.z[3], proj.w[3]};
#endif
    for (uint32_t v = 0; v < a.vertex_count; ++v) {
        float p[3];
        ReadDrawPos(a, v, p);
#if defined(__ARM_NEON) || defined(__aarch64__)
        float32x4_t clip = vmlaq_n_f32(col3, col0, p[0]);
        clip = vmlaq_n_f32(clip, col1, p[1]);
        clip = vmlaq_n_f32(clip, col2, p[2]);
        const float cw = vgetq_lane_f32(clip, 3);
        if (cw <= 1e-6f) return false;
        const float inv_w = 1.0f / cw;
        sx[v] = vgetq_lane_f32(clip, 0) * inv_w;
        sy[v] = vgetq_lane_f32(clip, 1) * inv_w;
#else
        const float cw = p[0] * proj.w[0] + p[1] * proj.w[1] + p[2] * proj.w[2] + proj.w[3];
        if (cw <= 1e-6f) return false;
        const float inv_w = 1.0f / cw;
        sx[v] = (p[0] * proj.x[0] + p[1] * proj.x[1] + p[2] * proj.x[2] + proj.x[3]) * inv_w;
        sy[v] = (p[0] * proj.y[0] + p[1] * proj.y[1] + p[2] * proj.y[2] + proj.y[3]) * inv_w;
#endif
    }

    // Backface winding in framebuffer space (+x right, +y down): area2 > 0 is CW, area2 < 0 is CCW.
    // Keep a tiny negative silhouette tolerance so sliver polygons near grazing angles are never dropped.
    constexpr float kCullEps = 1e-9f;
    const bool cull_cw = (cull_mode == kCullCw);
    for (uint32_t t = 0; t < tri_count; ++t) {
        uint32_t idx[3];
        if (!ReadDrawTriIndices(a, t, idx)) {
            if (a.strip) continue;
            return false;
        }
        const float ax = sx[idx[0]], ay = sy[idx[0]];
        const float bx = sx[idx[1]], by = sy[idx[1]];
        const float cx = sx[idx[2]], cy = sy[idx[2]];
        const float area2 = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
        if (cull_cw) {
            if (area2 < kCullEps) return false;
        } else {
            if (area2 > -kCullEps) return false;
        }
    }
    return true;
}

// Conservative software hierarchical depth buffer (96x54 + 24x14 4x4 max pyramid) for early occlusion culling.
// Conservative software hierarchical depth buffer (128x72 + 32x18 4x4 max pyramid) with per-draw
// 4-corner coverage union so shared interior triangle-strip edges stitch without diagonal gaps.
struct CoarseHiZ {
    static constexpr int kW = 128;
    static constexpr int kH = 72;
    static constexpr int kTW = (kW + 3) / 4;  // 32
    static constexpr int kTH = (kH + 3) / 4;  // 18

    bool valid = false;
    bool has_occluders = false;
    bool grid_dirty = true;
    float clear_z_ = 1.0f;
    float l0[kW * kH] = {};
    float l1[kTW * kTH] = {};
    uint8_t occ_mask_[kW * kH] = {};
    float occ_z_[kW * kH] = {};

    void Invalidate() {
        valid = false;
        has_occluders = false;
        grid_dirty = true;
    }

    void Reset(float clear_z = 1.0f) {
        const float z = std::clamp(clear_z, 0.0f, 1.0f);
        has_occluders = false;
        if (z < 0.99f) {
            valid = false;
            grid_dirty = true;
            return;
        }
        // Defer 39 KB l0/l1 fill until an occluder actually rasterizes into this pass.
        clear_z_ = z;
        grid_dirty = true;
        valid = true;
    }

    bool IsOccluded(float min_nx, float max_nx, float min_ny, float max_ny, float min_nz) const {
        if (!valid || !has_occluders) return false;
        if (max_nx < 0.0f || min_nx >= 1.0f || max_ny < 0.0f || min_ny >= 1.0f) return false;
        const int x0 = std::clamp(int(std::floor(min_nx * float(kW) - 1e-3f)), 0, kW - 1);
        const int x1 = std::clamp(int(std::floor(max_nx * float(kW) + 1e-3f)), 0, kW - 1);
        const int y0 = std::clamp(int(std::floor(min_ny * float(kH) - 1e-3f)), 0, kH - 1);
        const int y1 = std::clamp(int(std::floor(max_ny * float(kH) + 1e-3f)), 0, kH - 1);
        if (x1 < x0 || y1 < y0) return false;

        constexpr float kOccEps = 2.5e-4f;
        const float test_z = min_nz - kOccEps;
        if (test_z <= 0.0f) return false;

        const int tx0 = x0 >> 2, tx1 = x1 >> 2;
        const int ty0 = y0 >> 2, ty1 = y1 >> 2;
        bool l1_clear = true;
        for (int ty = ty0; ty <= ty1; ++ty) {
            const int row = ty * kTW;
            for (int tx = tx0; tx <= tx1; ++tx) {
                if (l1[row + tx] >= test_z) {
                    l1_clear = false;
                    break;
                }
            }
            if (!l1_clear) break;
        }
        if (l1_clear) return true;

        const int area = (x1 - x0 + 1) * (y1 - y0 + 1);
        if (area > 512) return false;
        for (int y = y0; y <= y1; ++y) {
            const int row = y * kW;
            for (int x = x0; x <= x1; ++x) {
                if (l0[row + x] >= test_z) return false;
            }
        }
        return true;
    }

    uint32_t RasterizeOccluderDraw(const Assembled& a, const ProjScreen& proj, uint32_t cull_mode) {
        if (!valid || !HasValidPosStream(a) || a.vertex_count > 4096u) return 0u;
        if (a.index_count && !a.index_src) return 0u;
        const uint32_t tri_count = DrawTriCount(a);
        if (tri_count == 0u || tri_count > 1536u) return 0u;
        if (grid_dirty) {
            std::fill(std::begin(l0), std::end(l0), clear_z_);
            std::fill(std::begin(l1), std::end(l1), clear_z_);
            grid_dirty = false;
        }

        const bool cull_cw = (cull_mode == 0x900u);
        float gx[4096], gy[4096], gz[4096], gw[4096];
        float f_minx = float(kW), f_maxx = -1.0f, f_miny = float(kH), f_maxy = -1.0f;
        for (uint32_t v = 0; v < a.vertex_count; ++v) {
            float p[3];
            ReadDrawPos(a, v, p);
            const float w = p[0] * proj.w[0] + p[1] * proj.w[1] + p[2] * proj.w[2] + proj.w[3];
            gw[v] = w;
            if (w > 1e-4f) {
                const float inv_w = 1.0f / w;
                const float vx = (p[0] * proj.x[0] + p[1] * proj.x[1] + p[2] * proj.x[2] + proj.x[3]) * inv_w * float(kW);
                const float vy = (p[0] * proj.y[0] + p[1] * proj.y[1] + p[2] * proj.y[2] + proj.y[3]) * inv_w * float(kH);
                gx[v] = vx;
                gy[v] = vy;
                gz[v] = (p[0] * proj.z[0] + p[1] * proj.z[1] + p[2] * proj.z[2] + proj.z[3]) * inv_w;
                if (vx < f_minx) f_minx = vx;
                if (vx > f_maxx) f_maxx = vx;
                if (vy < f_miny) f_miny = vy;
                if (vy > f_maxy) f_maxy = vy;
            }
        }

        const int draw_x0 = std::max(0, int(std::floor(f_minx)));
        const int draw_x1 = std::min(kW - 1, int(std::floor(f_maxx)));
        const int draw_y0 = std::max(0, int(std::floor(f_miny)));
        const int draw_y1 = std::min(kH - 1, int(std::floor(f_maxy)));
        if (draw_x1 < draw_x0 || draw_y1 < draw_y0) return 0u;

        for (int cy = draw_y0; cy <= draw_y1; ++cy) {
            const int row = cy * kW;
            std::memset(&occ_mask_[row + draw_x0], 0, size_t(draw_x1 - draw_x0 + 1));
            std::memset(&occ_z_[row + draw_x0], 0, size_t(draw_x1 - draw_x0 + 1) * sizeof(float));
        }

        for (uint32_t t = 0; t < tri_count; ++t) {
            uint32_t idx[3];
            if (!ReadDrawTriIndices(a, t, idx)) continue;
            if (gw[idx[0]] <= 1e-4f || gw[idx[1]] <= 1e-4f || gw[idx[2]] <= 1e-4f) continue;

            float x0 = gx[idx[0]], y0 = gy[idx[0]], z0 = gz[idx[0]];
            float x1 = gx[idx[1]], y1 = gy[idx[1]], z1 = gz[idx[1]];
            float x2 = gx[idx[2]], y2 = gy[idx[2]], z2 = gz[idx[2]];

            // Backface reject, then orient front triangles so CW in grid space has area2 > 0.
            float area2 = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
            if (cull_cw) {
                if (area2 >= 0.0f) continue;
                std::swap(x1, x2);
                std::swap(y1, y2);
                std::swap(z1, z2);
                area2 = -area2;
            } else {
                if (area2 <= 0.0f) continue;
            }
            if (area2 < 0.25f) continue;

            const float min_x = std::min({x0, x1, x2}), max_x = std::max({x0, x1, x2});
            const float min_y = std::min({y0, y1, y2}), max_y = std::max({y0, y1, y2});
            const int cx0 = std::max(draw_x0, int(std::floor(min_x)));
            const int cx1 = std::min(draw_x1, int(std::floor(max_x)));
            const int cy0 = std::max(draw_y0, int(std::floor(min_y)));
            const int cy1 = std::min(draw_y1, int(std::floor(max_y)));
            if (cx1 < cx0 || cy1 < cy0) continue;

            const float inv_area = 1.0f / area2;
            const float dzdx = ((z1 - z0) * (y2 - y0) - (z2 - z0) * (y1 - y0)) * inv_area;
            const float dzdy = ((x1 - x0) * (z2 - z0) - (x2 - x0) * (z1 - z0)) * inv_area;
            const float cell_z_span = std::max(0.0f, dzdx) + std::max(0.0f, dzdy) + 1.5e-4f;

            // Edge equations at 4 corners of [cx, cx+1] x [cy, cy+1]; scale-invariant epsilon stitches shared diagonals.
            const float eps = -1.5e-4f * area2;
            const float e0_dx = -(y1 - y0), e0_dy = (x1 - x0);
            const float e1_dx = -(y2 - y1), e1_dy = (x2 - x1);
            const float e2_dx = -(y0 - y2), e2_dy = (x0 - x2);
            const float e0_min = std::min(0.0f, e0_dx) + std::min(0.0f, e0_dy);
            const float e1_min = std::min(0.0f, e1_dx) + std::min(0.0f, e1_dy);
            const float e2_min = std::min(0.0f, e2_dx) + std::min(0.0f, e2_dy);
            const float fx0 = float(cx0), fy0 = float(cy0);
            float e0_row = (x1 - x0) * (fy0 - y0) - (y1 - y0) * (fx0 - x0);
            float e1_row = (x2 - x1) * (fy0 - y1) - (y2 - y1) * (fx0 - x1);
            float e2_row = (x0 - x2) * (fy0 - y2) - (y0 - y2) * (fx0 - x2);
            float z_row = z0 + dzdx * (fx0 - x0) + dzdy * (fy0 - y0) + cell_z_span;

            for (int cy = cy0; cy <= cy1; ++cy) {
                float e0 = e0_row, e1 = e1_row, e2 = e2_row, cz = z_row;
                const int row = cy * kW;
                for (int cx = cx0; cx <= cx1; ++cx) {
                    uint8_t bits = 0u;
                    if (e0 + e0_min >= eps && e1 + e1_min >= eps && e2 + e2_min >= eps) {
                        bits = 0xFu;
                    } else {
                        if (e0 >= eps && e1 >= eps && e2 >= eps) bits |= 1u;
                        if (e0 + e0_dx >= eps && e1 + e1_dx >= eps && e2 + e2_dx >= eps) bits |= 2u;
                        if (e0 + e0_dy >= eps && e1 + e1_dy >= eps && e2 + e2_dy >= eps) bits |= 4u;
                        if (e0 + e0_dx + e0_dy >= eps && e1 + e1_dx + e1_dy >= eps && e2 + e2_dx + e2_dy >= eps)
                            bits |= 8u;
                    }
                    if (bits) {
                        const int idx_cell = row + cx;
                        occ_mask_[idx_cell] |= bits;
                        const float write_z = std::clamp(cz, 0.0f, 1.0f);
                        if (write_z > occ_z_[idx_cell]) occ_z_[idx_cell] = write_z;
                    }
                    e0 += e0_dx;
                    e1 += e1_dx;
                    e2 += e2_dx;
                    cz += dzdx;
                }
                e0_row += e0_dy;
                e1_row += e1_dy;
                e2_row += e2_dy;
                z_row += dzdy;
            }
        }

        int d_x0 = kW, d_x1 = -1, d_y0 = kH, d_y1 = -1;
        uint32_t cells_written = 0u;
        for (int cy = draw_y0; cy <= draw_y1; ++cy) {
            const int row = cy * kW;
            for (int cx = draw_x0; cx <= draw_x1; ++cx) {
                const int i = row + cx;
                if (occ_mask_[i] == 0xFu && occ_z_[i] < l0[i]) {
                    l0[i] = occ_z_[i];
                    ++cells_written;
                    if (cx < d_x0) d_x0 = cx;
                    if (cx > d_x1) d_x1 = cx;
                    if (cy < d_y0) d_y0 = cy;
                    if (cy > d_y1) d_y1 = cy;
                }
            }
        }

        if (d_x1 >= d_x0 && d_y1 >= d_y0) {
            const int tx0 = d_x0 >> 2, tx1 = d_x1 >> 2;
            const int ty0 = d_y0 >> 2, ty1 = d_y1 >> 2;
            for (int ty = ty0; ty <= ty1; ++ty) {
                const int y_beg = ty * 4;
                const int y_end = std::min(kH, y_beg + 4);
                for (int tx = tx0; tx <= tx1; ++tx) {
                    const int x_beg = tx * 4;
                    const int x_end = std::min(kW, x_beg + 4);
                    float m = 0.0f;
                    for (int y = y_beg; y < y_end; ++y) {
                        const float* row_ptr = &l0[y * kW];
                        for (int x = x_beg; x < x_end; ++x) {
                            if (row_ptr[x] > m) m = row_ptr[x];
                        }
                    }
                    l1[ty * kTW + tx] = m;
                }
            }
        }
        if (cells_written > 0u) has_occluders = true;
        return cells_written;
    }
};

void FillTransformConstants(const State& s, const float wv[16], const float full[16], DrawConstants& c) {
    Transpose(full, c.wvp);
    Transpose(wv, c.wv);
    // Cache InverseTranspose3x3 for consecutive submeshes sharing the same world-view matrix (same car/building).
    static bool has_cached_wv = false;
    static float cached_wv[16] = {};
    static float cached_wvn[16] = {};
    if (!has_cached_wv || std::memcmp(cached_wv, wv, sizeof(cached_wv)) != 0) {
        std::memcpy(cached_wv, wv, sizeof(cached_wv));
        float n[16] = {};
        InverseTranspose3x3(wv, n);
        Transpose(n, cached_wvn);
        has_cached_wv = true;
    }
    std::memcpy(c.wvn, cached_wvn, sizeof(cached_wvn));
    for (int t = 0; t < 4; t++) Transpose(s.transforms[kTsTexture0 + size_t(t)].data(), c.tm[t]);
}

void LightToView(const std::array<uint32_t, 26>& l, const float* vm, float (&o)[7][4]) {
    float f[26];
    std::memcpy(f, l.data(), sizeof(f));
    for (int j = 0; j < 4; j++) {
        o[0][j] = f[1 + j];
        o[1][j] = f[5 + j];
        o[2][j] = f[9 + j];
    }
    const float* pos = f + 13;
    const float* dir = f + 16;
    for (int j = 0; j < 3; j++) {
        o[3][j] = pos[0] * vm[j] + pos[1] * vm[4 + j] + pos[2] * vm[8 + j] + vm[12 + j];
        o[4][j] = dir[0] * vm[j] + dir[1] * vm[4 + j] + dir[2] * vm[8 + j];
    }
    o[3][3] = f[19];
    o[4][3] = f[20];
    o[5][0] = f[21];
    o[5][1] = f[22];
    o[5][2] = f[23];
    o[6][0] = std::cos(f[24] * 0.5f);
    o[6][1] = std::cos(f[25] * 0.5f);
}

void FillLightConstants(const State& s, const FixedKey& fk, DrawConstants& c) {
    std::memcpy(c.mat, s.material.data(), sizeof(float) * 16);
    c.mat[4][0] = s.material[16];
    Color(s.rs[kRsAmbient], c.amb);
    const float* vm = s.transforms[kTsView].data();
    for (int i = 0; i < 8; i++)
        if ((fk.types >> (i * 2)) & 3) LightToView(s.lights[size_t(i)], vm, c.lt[i]);
}

struct GuestRect {
    int32_t left, top, right, bottom;
};
GuestRect ReadGuestRect(uint32_t rects, uint32_t i) {
    uint32_t r = rects + i * 16;
    return {int32_t(kernel::R32(r)), int32_t(kernel::R32(r + 4)), int32_t(kernel::R32(r + 8)),
            int32_t(kernel::R32(r + 12))};
}
void ReadGuestPoint(uint32_t points, uint32_t i, int32_t& x, int32_t& y) {
    x = int32_t(kernel::R32(points + i * 8));
    y = int32_t(kernel::R32(points + i * 8 + 4));
}
uint32_t ScaleUnsigned(int32_t v, float sc) { return uint32_t(uint32_t(v) * sc); }

uint64_t TargetMapKey(uint32_t data, bool depth) { return uint64_t(data) << 1 | (depth ? 1 : 0); }

// ---- layouts: the stages and accesses an image's layout stands for

void LayoutMasks(VkImageLayout l, VkPipelineStageFlags& st, VkAccessFlags& ac) {
    switch (l) {
        case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
            st = VK_PIPELINE_STAGE_TRANSFER_BIT;
            ac = VK_ACCESS_TRANSFER_WRITE_BIT;
            break;
        case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
            st = VK_PIPELINE_STAGE_TRANSFER_BIT;
            ac = VK_ACCESS_TRANSFER_READ_BIT;
            break;
        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
            st = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
            ac = VK_ACCESS_SHADER_READ_BIT;
            break;
        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            st = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            ac = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            break;
        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
            st = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
            ac = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            break;
        case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
            st = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
            ac = 0;
            break;
        default:
            st = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
            ac = 0;
            break;
    }
}

bool HasStencil(VkFormat f) {
    return f == VK_FORMAT_D24_UNORM_S8_UINT || f == VK_FORMAT_D32_SFLOAT_S8_UINT || f == VK_FORMAT_D16_UNORM_S8_UINT;
}

class VulkanBackend final : public Backend {
public:
    ~VulkanBackend() override = default;
    bool Init(uint32_t width, uint32_t height) override;
    void Clear(const State& s, uint32_t count, const uint8_t* rects, uint32_t flags, uint32_t color, float z,
               uint32_t stencil) override;
    void Draw(const State& s, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices) override;
    void Copy(const Surface& src, const Surface& dst, uint32_t count, uint32_t src_rects, uint32_t dst_points) override;
    void Present(const Surface& front) override;
    void Sync(uint32_t data, uint32_t size) override;
    void SyncLate(uint32_t data) override;
    bool DeliverLate(uint32_t data) override;
    void RecordLate(uint32_t data) override;
    void Flush() override { Submit(true, false); }
    void SetGamma(const uint8_t* ramp) override {
        std::memcpy(ramp_, ramp, sizeof(ramp_));
        ramp_dirty_ = true;
    }
    void WaitGpuFrame(uint64_t n);
    void FlushShaderCaches(bool sync);
    void RequestLowMemoryTrim();

private:
    struct Alloc {
        VkBuffer buf;
        VkDeviceSize off;
        uint8_t* cpu;
    };
    struct Frame {
        struct CachedBuf {
            Alloc alloc{};
            uint64_t epoch = 0;
            uint64_t sig = 0;
        };
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer cb = VK_NULL_HANDLE;
        VkCommandBuffer present_cb = VK_NULL_HANDLE;
        Buffer upload;
        VkDeviceSize used = 0;
        Alloc dummy_vc{};
        std::array<std::array<float, 4>, 192> last_vsc{};
        size_t last_vsc_bytes = 0;
        Alloc last_vsc_alloc{};
        bool has_last_vsc = false;
        DrawConstants last_dc{};
        Alloc last_dc_alloc{};
        bool has_last_dc = false;
        std::unordered_map<uint64_t, CachedBuf> buf_cache;
        uint64_t value = 0;  // the timeline's value once the GPU is past this frame
        std::vector<Image> images;
        std::vector<Buffer> buffers;
        std::vector<VkDescriptorPool> pools;
        size_t pool_at = 0;  // the descriptor pool sets come from
        size_t total_sets = 0;
        std::unordered_map<uint64_t, VkDescriptorSet> sets;
        struct SetMru {
            uint64_t key = 0;
            VkDescriptorSet set = VK_NULL_HANDLE;
        };
        static constexpr uint32_t kFastSetCache = 64u;
        SetMru set_mru[kFastSetCache] = {};
        std::unordered_map<VkImageView, std::vector<uint64_t>> view_keys;
        VkSemaphore acquire = VK_NULL_HANDLE;
        VkSemaphore scene_done = VK_NULL_HANDLE;
    };
    struct Late {
        Buffer rb[kFrames];
        Image down;
        uint64_t fence[kFrames] = {};
        uint64_t frame[kFrames] = {};
        uint64_t delivered = 0;
        uint32_t gw = 0, gh = 0, next = 0;
    };

    Frame& CurrentFrame() { return frames_[frame_ % kFrames]; }
    VkCommandBuffer Cb() { return active_cb_ ? active_cb_ : CurrentFrame().cb; }

    // Init, in order
    void InitCacheBudgets();
    bool CreateInstance();
    bool CreateSurface();
    bool PickDevice();
    bool CreateDevice();
    bool CreateSwapchain();
    void DestroySwapchain();
    bool CreateLayouts();
    void WarmShaderAndPipelineCache();
    bool CreateFrames();
    bool CreateFixedImages();

    // memory and objects
    bool CreateImage(Image& im, VkFormat fmt, uint32_t w, uint32_t h, uint32_t d, uint32_t layers, uint32_t levels,
                     VkImageUsageFlags usage, VkImageViewType vt, bool cube = false,
                     VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT);
    bool CreateBuffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage, bool host);
    void Destroy(Image& im);
    void Destroy(Buffer& b);
    void Retire(Image& im) {
        if (batch_active_ && (batch_rt_att_ == &im || batch_ds_att_ == &im || batch_rt_res_ == &im)) FlushBatch();
        if (rend_color_ == &im || rend_depth_ == &im || rend_resolve_ == &im) EndRender();
        if (im) CurrentFrame().images.push_back(im);
        im = {};
    }
    void Retire(Buffer& b) {
        if (b.buf) CurrentFrame().buffers.push_back(b);
        b = {};
    }
    Alloc Upload(VkDeviceSize size, VkDeviceSize align = 16);
    Alloc UploadCached(const uint8_t* src, uint32_t bytes, VkDeviceSize align, bool allow_cache);
    Alloc Constants(const void* data, size_t bytes);
    Alloc ConstantsTrimmed(const void* data, size_t bytes);

    // command recording
    void Begin();
    void Submit(bool wait, bool present);
    void SubmitSceneCb(Frame& f);
    void SubmitPresentCb(Frame& f, bool present);
    void WaitValue(uint64_t v);
    uint64_t Completed();
    VkFence SubmitFence(uint64_t value);
    void PollFences();
    void ResetFrame(Frame& f);
    void Transition(Image& im, VkImageLayout to);
    void BeginRender(Image* color, Image* depth, Image* resolve = nullptr, bool dont_care_c = false);
    void BeginRenderClear(Image* color, Image* depth, bool clear_c, const float cc[4], bool clear_z, float z,
                          bool clear_s, uint32_t stencil, Image* resolve = nullptr);
    void EndRender();
    void FlushBatch();
    // without dynamic rendering: render passes that only load and store, and framebuffers per pair of views
    VkRenderPass Pass(VkFormat color, VkFormat depth, bool clear_c = false, bool clear_ds = false,
                      VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT, bool has_resolve = false,
                      bool dont_care_c = false);
    VkFramebuffer Framebuffer(VkFormat color_fmt, VkFormat depth_fmt, VkImageView color, VkImageView depth,
                              uint32_t w, uint32_t h, VkImageView resolve = VK_NULL_HANDLE,
                              VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT);
    void DropFramebuffers(VkImageView v);
    void SetViewport(float x, float y, float w, float h);
    void SetScissor(int32_t x0, int32_t y0, int32_t x1, int32_t y1);
    void BindPipeline(VkPipeline pipe);
    void SetBlend(const float c[4]);
    void SetStencil(uint32_t ref);
    VkDescriptorSet Set(const VkImageView views[4], const VkSampler samplers[4]);
    void BindSet(VkDescriptorSet set, VkDeviceSize vc, VkDeviceSize dc);

    // shaders and pipelines
    VkShaderModule Module(const std::string& src, const char* entry, vkshader::Stage stage, uint64_t& hash);
    VkPipeline FullScreenPipeline(const char* hlsl, const char* ps_entry, VkFormat color, VkFormat depth,
                                  uint32_t blend_mode, uint8_t wmask = 0xF,
                                  VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT, bool has_resolve = false);
    VkPipeline OverlayPipeline(bool sdf, VkFormat color);
    VkPipeline EnsurePipeline(const PsoKey& k, VkShaderModule vs, VkShaderModule ps, bool record = true);
    VkSampler Sampler(const VkSamplerCreateInfo& ci);
    VkSampler StageSampler(const State& s, int i, const DrawTextures& stages, bool clamp, bool fixed);
    VkSampleCountFlagBits DesiredMsaaSamples() const;

    // targets
    Target* FindTarget(const Surface& s, bool depth);
    Target* EnsureTarget(const Surface& s, bool depth);
    void UpgradeTargetSigned(Target& t);
    void ReleaseTarget(std::unordered_map<uint64_t, Target>::iterator it);
    void UploadTarget(Target& t, const Surface& s);
    bool PixelImage(Image& im, const std::vector<uint8_t>& px, uint32_t pitch, uint32_t w, uint32_t h);
    bool Blit(Image& dst, const VkRect2D& to, Image& src, const float uvrect[4], const BlitOptions& o,
              Image* multisample = nullptr);
    void BeginNativeUi(Target& t);
    void ResumeScene(Target& t, bool discard);
    Image* Feedback(Target& t);
    bool DepthCopy(const State& s);
    bool Shrink(Image& src, uint32_t w, uint32_t h, Image& down, uint32_t taps = 1);
    Image* CopySource(Target& t, Image& down);
    bool ReadBack(Image& im, uint32_t w, uint32_t h, std::vector<uint8_t>& out);

    // draws
    void EnsureVertexShader(const State& s, const Assembled& a, DrawShaders& sh);
    void EnsurePixelShader(const PixelKey& pk, DrawShaders& sh, bool signed_src, bool alphatest);
    bool BindStageTextures(const State& s, DrawTextures& stages);
    VkImageView BindTexture(const State& s, int stage, DrawTextures& stages);
    bool GlowComposite(const State& s, const DrawTextures& stages) const;
    VkImageView BindTargetTexture(const State& s, int stage, const TextureDesc& d, Target& t, bool box,
                                  DrawTextures& stages);
    VkImageView BindTargetCubeTexture(int stage, const TextureDesc& d, const FormatInfo& fi, DrawTextures& stages);
    VkImageView BindGuestTexture(const State& s, int stage, const TextureDesc& d, const FormatInfo& fi,
                                 DrawTextures& stages);
    bool CreateTexture(Tex& tx, const TextureDesc& d, const FormatInfo& fi, uint64_t key);
    void UploadTexture(Tex& tx, const TextureDesc& d, const FormatInfo& fi, const uint8_t* p, const uint32_t* colours);
    bool UploadXboxFontPage(Tex& tx, const TextureDesc& d, const uint8_t* p, const uint32_t* colours,
                            const XboxFontPagePatch& patch, uint32_t style);
    void FlushPendingPromotes();
    void BuildPipelineKey(const State& s, const Assembled& a, const DrawShaders& sh, PsoKey& k);
    void KeyDepthStencil(const State& s, const Assembled& a, PsoKey& k);
    void OnDepthCleared(const Target* ds, uint32_t count, const uint8_t* rects, const Viewport& vp, float z);
    bool IsMainScene3dPass(const State& s, const Assembled& a, GuestExtent size) const;
    bool IsHiZOccluderDraw(const State& s, const Assembled& a, const DrawScreenBounds& b) const;
    void ClearTarget(Target& t, const State& s, uint32_t count, const uint8_t* rects, uint32_t flags, uint32_t color,
                     float z, uint32_t stencil);

    // present
    void UpdateWindowFrameRate();
    void CheckSwapchainSuboptimal();
    void PollDisplayTiming();
    bool AcquireImage(uint32_t& index);
    void DrawFrame(Target* t, uint32_t index);
    void PrepareUi(float w, float h);
    void RenderUi();
    void UploadGammaRamp();
    void UploadSkin();
    void UploadXboxButtons();
    void ReleaseOldTextures();
    VkPipeline CompileGraphicsPipeline(const PsoKey& k, VkShaderModule vs, VkShaderModule ps);
    void ApplySettings();
    void SavePipelineCache(bool sync = false);
    void SavePsoKeys(bool sync = false);
    bool EnsurePostFxTargets(uint32_t w, uint32_t h);
    void ApplyScenePostFx();
    bool EnsureCarMaskTargets(uint32_t w, uint32_t h, bool use_msaa, VkSampleCountFlagBits samples);
    VkPipeline EnsureCarMaskPipeline(const PsoKey& k, VkShaderModule vs);
    void BuildCarMask();
    VkImageView MaskBloomSource(VkImageView src_view);

    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    uint32_t surface_epoch_ = 0;
    VkPhysicalDevice pd_ = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties props_{};
    VkPhysicalDeviceFeatures feats_{};
    uint32_t api_ = VK_API_VERSION_1_1;
    uint32_t qfam_ = 0;
    VkDevice dev_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    std::vector<const char*> dev_exts_;
    bool bc_ = false;
    bool is_powervr_ = false;
    bool is_panvk_ = false;
    bool swap_bgra_to_rgba_ = false;
    bool vb_bgra_ok_ = true;
    uint64_t target_draw_gen_ = 1;
    uint32_t acquire_fail_logs_ = 0;
    uint32_t present_fail_logs_ = 0;

    std::filesystem::path PipelineCachePath() const {
        char name[96];
        std::snprintf(name, sizeof(name), "pipelines_%04x_%08x_%08x.bin",
                      props_.vendorID, props_.deviceID, props_.driverVersion);
        return app::ExeDir() / "shadercache" / name;
    }
    VkFormat color_fmt_ = kBgra;
    VkDeviceSize tex_copy_align_ = 16;
    VkDeviceSize tex_row_pitch_align_ = 4;
    VkSampleCountFlags msaa_caps_ = VK_SAMPLE_COUNT_1_BIT;
    VkSampleCountFlags depth_msaa_sample_caps_ = 0;
    VkSampleCountFlagBits msaa_samples_ = VK_SAMPLE_COUNT_1_BIT;
    VkFormat depth_fmt_ = VK_FORMAT_D24_UNORM_S8_UINT;
    VkFormat postfx_fmt_ = VK_FORMAT_R16G16B16A16_SFLOAT;
    bool depth_linear_ = false;
    bool r32f_linear_ = false;
    bool signed_sfloat_checked_ = false;
    bool signed_sfloat_ok_ = false;
    struct SamplerMru {
        uint64_t key = 0;
        VkSampler sampler = VK_NULL_HANDLE;
    };
    static constexpr uint32_t kFastCacheSize = 64u;
    static_assert(kFastCacheSize == 64u, "FastCacheIdx shift assumes 64 slots");
    static uint32_t FastCacheIdx(uint64_t k) {
        return static_cast<uint32_t>((k * 0x9E3779B97F4A7C15ull) >> 58);
    }
    SamplerMru sampler_mru_[kFastCacheSize]{};
    Allocator alloc_;
    PFN_vkCmdBeginRenderingKHR begin_rendering_ = nullptr;
    PFN_vkCmdEndRenderingKHR end_rendering_ = nullptr;
    PFN_vkWaitSemaphoresKHR wait_semaphores_ = nullptr;
    PFN_vkGetSemaphoreCounterValueKHR counter_value_ = nullptr;
    PFN_vkGetRefreshCycleDurationGOOGLE get_refresh_cycle_ = nullptr;
    PFN_vkGetPastPresentationTimingGOOGLE get_past_timing_ = nullptr;
    bool dynamic_ = true;  // dynamic rendering; Vulkan 1.1 drivers (older Adrenos) only have render passes
    bool timeline_ok_ = true;  // without it a fence per submit stands in for the timeline's values
    bool display_timing_ok_ = false;
    struct Pending {
        uint64_t value;
        VkFence fence;
        uint32_t waiters = 0;
    };
    std::mutex fence_lock_;  // the game thread waits on frames too
    std::vector<Pending> pending_;
    std::vector<VkFence> spare_fences_;
    uint64_t fenced_ = 0;  // the highest value whose fence signalled
    std::unordered_map<uint64_t, VkRenderPass> passes_;
    struct Fb {
        VkImageView color, depth, resolve;
        VkFramebuffer fb;
    };
    std::unordered_map<uint64_t, Fb> framebuffers_;

    VkSwapchainKHR swap_ = VK_NULL_HANDLE;
    VkFormat swap_fmt_ = VK_FORMAT_B8G8R8A8_UNORM;
    VkPresentModeKHR present_mode_ = VK_PRESENT_MODE_FIFO_KHR;
    VkExtent2D swap_extent_{};
    VkSurfaceTransformFlagBitsKHR swap_pre_transform_ = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    uint32_t swap_rot_mode_ = 0u;
    uint32_t swap_logical_w_ = 0u, swap_logical_h_ = 0u;
    uint32_t window_resize_epoch_ = 0u;
    void* current_anw_ = nullptr;
    uint64_t display_refresh_ns_ = 0;
    int64_t last_desired_present_ns_ = 0;
    uint32_t present_id_ = 0;
    std::vector<VkImage> swap_images_;
    std::vector<VkImageView> swap_views_;
    std::vector<VkSemaphore> swap_done_;
    bool vsync_ = true;
    bool swap_stale_ = false;
    bool surface_lost_ = false;  // the driver said the window is gone: the surface is made again too
    uint32_t surface_failures_ = 0;  // presents in a row without a surface, for the log
    uint32_t present_index_ = 0;  // the image the frame's submit signals the present of
    VkCommandBuffer active_cb_ = VK_NULL_HANDLE;

    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipelineCache cache_ = VK_NULL_HANDLE;
    size_t cache_saved_ = 0;
    size_t pipelines_created_ = 0;
    size_t pipelines_saved_ = 0;
    uint64_t last_pipe_frame_ = 0;
    uint64_t last_cache_save_frame_ = 0;
    float last_raw_frame_ms_ = 16.67f;
    std::mutex pso_cache_lock_;
    std::vector<PsoKey> pso_records_;
    std::unordered_set<uint64_t> pso_record_hashes_;
    size_t pso_saved_count_ = 0;
    std::atomic<bool> cache_saving_{false};
    std::atomic<bool> pso_saving_{false};
    std::atomic<bool> low_mem_trim_{false};
    uint64_t last_trim_frame_ = 0;
    VkSemaphore timeline_ = VK_NULL_HANDLE;
    std::atomic<uint64_t> value_{0};
    Frame frames_[kFrames];
    uint64_t frame_ = 0;

    // the rendering under way: its attachments and cached CB state
    bool rendering_ = false;
    Image* rend_color_ = nullptr;
    Image* rend_depth_ = nullptr;
    Image* rend_resolve_ = nullptr;
    uint64_t render_seq_ = 1;
    VkPipeline cmd_pipe_ = VK_NULL_HANDLE;
    VkDescriptorSet cmd_set_ = VK_NULL_HANDLE;
    VkDeviceSize cmd_vc_off_ = 0, cmd_dc_off_ = 0;
    uint32_t cmd_vb_count_ = 0;
    VkBuffer cmd_vbufs_[16] = {};
    VkDeviceSize cmd_voffs_[16] = {};
    VkBuffer cmd_ib_ = VK_NULL_HANDLE;
    VkDeviceSize cmd_ib_off_ = 0;
    VkIndexType cmd_ib_type_ = VK_INDEX_TYPE_UINT16;
    VkImageView last_set_views_[4] = {};
    VkSampler last_set_samplers_[4] = {};
    VkDescriptorSet last_set_ = VK_NULL_HANDLE;
    bool has_vp_ = false, has_sc_ = false, has_blend_ = false, has_stencil_ = false;
    VkViewport cmd_vp_{};
    VkRect2D cmd_sc_{};
    float cmd_blend_[4] = {};
    uint32_t cmd_stencil_ = 0;
    std::vector<uint8_t> upload_px_;
    std::vector<uint8_t> upload_decoded_;
    DxtWorkerPool dxt_pool_;
    uint64_t perf_vb_hits_ = 0;
    uint64_t perf_static_buf_hits_ = 0;
    uint64_t perf_vsc_hits_ = 0;
    uint64_t perf_dc_hits_ = 0;
    uint64_t perf_pso_hits_ = 0;
    uint64_t perf_fast_tex_hits_ = 0;
    uint64_t perf_clear_coalesced_ = 0;
    uint64_t perf_frustum_culled_ = 0;
    uint64_t perf_occlusion_culled_ = 0;
    uint64_t perf_backface_culled_ = 0;
    uint64_t perf_scissor_culled_ = 0;
    uint64_t perf_dxt_parallel_ = 0;
    uint64_t perf_hiz_resets_ = 0;
    uint64_t perf_hiz_occ_draws_ = 0;
    uint64_t perf_hiz_tested_ = 0;
    uint64_t perf_hiz_fail_ds_ = 0;
    uint64_t perf_hiz_fail_vp_ = 0;
    uint64_t perf_hiz_fail_st_ = 0;
    uint64_t perf_batch_merged_ = 0;
    CoarseHiZ hiz_;
    uint32_t hiz_ds_data_ = 0;

    // Micro-quad batching state (coalesces consecutive compatible map/light/particle quads)
    bool batch_active_ = false;
    VkPipeline batch_pipe_ = VK_NULL_HANDLE;
    VkDescriptorSet batch_set_ = VK_NULL_HANDLE;
    VkDeviceSize batch_vc_ = 0, batch_dc_ = 0;
    Image* batch_rt_att_ = nullptr;
    Image* batch_ds_att_ = nullptr;
    Image* batch_rt_res_ = nullptr;
    Target* batch_draw_rt_ = nullptr;
    Target* batch_draw_ds_ = nullptr;
    float batch_vp_w_ = 0.0f, batch_vp_h_ = 0.0f;
    int32_t batch_sc_x0_ = 0, batch_sc_y0_ = 0, batch_sc_x1_ = 0, batch_sc_y1_ = 0;
    float batch_bf_[4] = {};
    uint32_t batch_stencil_ = 0;
    uint32_t batch_stride_ = 0;
    uint32_t batch_verts_ = 0;
    bool batch_bake_ = false;  // this batch bakes the fixed world transform into its vertices (city-map sprites)
    std::vector<uint8_t> batch_buf_;

    // Cached batched 2D touch overlay pipelines & pre-pass vertex buffers
    VkPipeline overlay_tex_pipe_ = VK_NULL_HANDLE;
    VkPipeline overlay_sdf_pipe_ = VK_NULL_HANDLE;
    VkFormat overlay_pipe_fmt_ = VK_FORMAT_UNDEFINED;
    std::vector<touch::Quad> ui_quads_;
    std::vector<OverlayTexVert> ui_tex_verts_;
    std::vector<OverlaySdfVert> ui_sdf_verts_;
    std::vector<OverlayRun> ui_runs_;
    Alloc ui_tex_alloc_{};
    struct NavIconDraw {
        int8_t btn_id;
        uint32_t first_vert;
    };
    Alloc nav_trig_alloc_{};
    std::vector<NavIconDraw> nav_icon_draws_;
    Alloc ui_sdf_alloc_{};

    uint64_t mru_vkey_ = 0;
    uint64_t mru_vh_ = 0;
    VkShaderModule mru_vs_ = VK_NULL_HANDLE;
    uint64_t mru_pkey_ = 0;
    uint64_t mru_ph_ = 0;
    VkShaderModule mru_ps_ = VK_NULL_HANDLE;
    uint64_t mru_pso_hash_ = 0;
    VkPipeline mru_pso_pipe_ = VK_NULL_HANDLE;

    std::unordered_map<uint64_t, VkShaderModule> modules_;
    std::unordered_map<uint64_t, uint64_t> shader_src_;
    std::unordered_map<uint64_t, VsMeta> vs_meta_;
    std::unordered_map<uint64_t, VkPipeline> pipelines_;
    std::unordered_map<uint64_t, VkSampler> samplers_;
    std::unordered_map<uint64_t, VkSampler> stage_samplers_;
    std::unordered_map<uint64_t, Target> targets_;
    std::unordered_map<uint64_t, Tex> textures_;
    std::unordered_map<uint64_t, StaticBuf> static_bufs_;
    struct TexMru {
        uint64_t key = 0;
        Tex* ptr = nullptr;
    };
    struct SbufMru {
        uint64_t key = 0;
        StaticBuf* ptr = nullptr;
    };
    TexMru tex_mru_[kFastCacheSize] = {};
    SbufMru sbuf_mru_[kFastCacheSize] = {};
    void ClearTexMru() {
        for (auto& e : tex_mru_) e.ptr = nullptr;
    }
    void ClearSbufMru() {
        for (auto& e : sbuf_mru_) e.ptr = nullptr;
    }
    std::vector<PendingStaticPromote> pending_promotes_;
    VkDeviceSize static_buf_bytes_ = 0;
    VkDeviceSize static_buf_budget_ = 256ull << 20;
    VkDeviceSize tex_budget_ = 384ull << 20;
    VkDeviceSize texture_bytes_ = 0;
    size_t max_static_buf_entries_ = 32768u;
    size_t static_bufs_kept_ = 24576u;
    size_t textures_kept_ = 6144u;
    Image lut_;
    Image dummy_[3];  // 2D, 3D, cube
    VkSampler linear_ = VK_NULL_HANDLE, point_ = VK_NULL_HANDLE;
    uint8_t ramp_[768] = {};
    bool ramp_dirty_ = false;
    Image skin_;  // the touch controls' button skins (touch.cpp), made once
    bool skin_tried_ = false;
    Image xbox_btns_[kBtnStyleCount][kXbBtnCount];  // 64x64 HD prompt icons (0=Xbox, 1=PlayStation)
    std::vector<uint8_t> xbox_btn_rgba_[kBtnStyleCount][kXbBtnCount];  // 64x64 CPU RGBA copies for HD font atlas compositing
    bool gamma_ = false;
    uint64_t present_pipe_key_ = 0;
    VkPipeline present_pipe_ = VK_NULL_HANDLE;
    Target* draw_rt_ = nullptr;
    Target* draw_ds_ = nullptr;
    // While a HUD pass is active the guest target owns the large image. Keep
    // the original attachments here for the next clear or depth-tested draw.
    Target* native_ui_owner_ = nullptr;
    Image ui_color_, saved_msaa_, saved_feedback_;
    bool ui_started_ = false;
    Target* scene_rt_ = nullptr;
    Target* scene_ds_ = nullptr;
    uint32_t scene_3d_draws_ = 0;
    bool scene_postfx_done_ = false;
    uint32_t scene_zfunc_ = 0x203u;
    Image fx_half_a_;
    Image fx_vol_;
    struct CarMaskDraw {
        VkPipeline pipe = VK_NULL_HANDLE;
        VkDescriptorSet set = VK_NULL_HANDLE;
        VkDeviceSize vc_off = 0, dc_off = 0;
        float vp_w = 0, vp_h = 0;
        int32_t sc_x0 = 0, sc_y0 = 0, sc_x1 = 0, sc_y1 = 0;
        uint32_t vb_count = 0;
        VkBuffer vbufs[16] = {};
        VkDeviceSize voffs[16] = {};
        VkBuffer ib = VK_NULL_HANDLE;
        VkDeviceSize ib_off = 0;
        VkIndexType itype = VK_INDEX_TYPE_UINT16;
        uint32_t index_count = 0;
        uint32_t draw_count = 0;
        int32_t base_vertex = 0;
    };
    Image car_mask_;
    Image car_mask_msaa_;
    Image bloom_masked_rt_;
    VkFormat car_mask_fmt_ = VK_FORMAT_R8_UNORM;
    bool car_mask_fmt_checked_ = false;
    VkShaderModule car_mask_ps_ = VK_NULL_HANDLE;
    uint64_t car_mask_ps_hash_ = 0;
    std::vector<CarMaskDraw> car_mask_draws_;
    bool car_mask_built_ = false;
    Target* car_mask_rt_ = nullptr;
    Target* car_mask_ds_ = nullptr;
    uint32_t guest_w_ = 640, guest_h_ = 480;
    float scale_ = 1.0f;
    Assembled asm_;
    std::unordered_map<uint32_t, Late> late_;
    std::mutex late_lock_;
    std::atomic<uint64_t> presents_seen_{0};
    std::atomic<uint64_t> present_value_[kFrames + 1] = {};
    uint64_t presents_ = 0;
    uint32_t frame_draws_ = 0;
    uint64_t frame_verts_ = 0;
    uint32_t frame_culled_ = 0;
    uint32_t frame_buf_lookups_ = 0;
    uint32_t frame_buf_hits_ = 0;
    uint64_t map_3d_verts_ = 0;
    uint64_t map_2d_verts_ = 0;
    uint32_t map_draws_ = 0;
    uint32_t map_frame_streak_ = 0;
    // CityMap hitch diagnostics: per-frame present interval stats while the fullscreen map is up.
    uint32_t map_perf_frames_ = 0;
    double map_perf_ms_sum_ = 0.0;
    float map_perf_worst_ms_ = 0.0f;
    uint32_t map_perf_hitches_ = 0;  // frames slower than 40 ms (below the ~30 fps vsync budget)
    double fps_ = 0;
    float ema_frame_ms_ = 16.67f;
    std::chrono::steady_clock::time_point last_present_t_ = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point fps_t_ = std::chrono::steady_clock::now();
    uint64_t fps_n_ = 0;
};

#define VK_CHECK(x)                                                    \
    do {                                                               \
        VkResult _r = (x);                                             \
        if (_r != VK_SUCCESS) {                                        \
            LOGE("vulkan: %s failed (%d)", #x, int(_r));               \
            vkdrv::LogDriver("[ERROR] %s failed (VkResult=%d)", #x, int(_r)); \
            return false;                                              \
        }                                                              \
    } while (0)

// ---- Init

void VulkanBackend::InitCacheBudgets() {
    uint64_t total_ram_mb = 6144;
    const long pages = sysconf(_SC_PHYS_PAGES);
    const long page_sz = sysconf(_SC_PAGE_SIZE);
    if (pages > 0 && page_sz > 0) {
        total_ram_mb = (uint64_t(pages) * uint64_t(page_sz)) >> 20;
    }
    if (total_ram_mb >= 10000) {
        static_buf_budget_ = 384ull << 20;
        tex_budget_ = 512ull << 20;
        max_static_buf_entries_ = 49152u;
        static_bufs_kept_ = 32768u;
        textures_kept_ = 8192u;
    } else if (total_ram_mb >= 5800) {
        static_buf_budget_ = 256ull << 20;
        tex_budget_ = 384ull << 20;
        max_static_buf_entries_ = 32768u;
        static_bufs_kept_ = 24576u;
        textures_kept_ = 6144u;
    } else {
        static_buf_budget_ = 160ull << 20;
        tex_budget_ = 256ull << 20;
        max_static_buf_entries_ = 20480u;
        static_bufs_kept_ = 14336u;
        textures_kept_ = 4096u;
    }
    static_bufs_.reserve(static_bufs_kept_);
    textures_.reserve(textures_kept_);
    modules_.reserve(512);
    pipelines_.reserve(1024);
    stage_samplers_.reserve(512);
    LOGR("[OK] vulkan: RAM %llu MB -> caches: staticBuf=%llu MB (%zu kept/%zu max), tex=%llu MB (%zu kept)",
         (unsigned long long)total_ram_mb, (unsigned long long)(static_buf_budget_ >> 20),
         static_bufs_kept_, max_static_buf_entries_, (unsigned long long)(tex_budget_ >> 20), textures_kept_);
}

bool VulkanBackend::Init(uint32_t width, uint32_t height) {
    guest_w_ = width;
    guest_h_ = height;
    InitCacheBudgets();
    vkshader::Init(app::ExeDir() / "shadercache");
    if (!vkdrv::InitLoader()) return false;
    if (!CreateInstance() || !CreateSurface() || !PickDevice() || !CreateDevice()) return false;
    alloc_.Init(pd_, dev_);
    if (!CreateLayouts() || !CreateFrames() || !CreateSwapchain() || !CreateFixedImages()) return false;
    vkdrv::MarkBootHealthy();
    Begin();
    scale_ = app::RenderScale(guest_h_);
    LOGI("vulkan: %ux%u guest, %ux%u screen, render scale %.3f", width, height, swap_extent_.width,
         swap_extent_.height, scale_);
    vkdrv::LogDriver("[READY] Render backend ready: guest=%ux%u swapchain=%ux%u scale=%.3f",
                     width, height, swap_extent_.width, swap_extent_.height, scale_);
    return true;
}

bool VulkanBackend::CreateInstance() {
    std::vector<const char*> exts = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_ANDROID_SURFACE_EXTENSION_NAME,
    };
    uint32_t loader = VK_API_VERSION_1_1;
    if (vkEnumerateInstanceVersion) {
        vkEnumerateInstanceVersion(&loader);
    }
    VkApplicationInfo ai{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    ai.pApplicationName = app::kGame.log;
    ai.pEngineName = "XboxXBE-Recomp";
    ai.apiVersion = std::min<uint32_t>(loader, VK_API_VERSION_1_3);
    // Enumerate instance layers and enable any custom driver layers (e.g. VK_LAYER_HELIX, VK_LAYER_VORTEK_XCLIPSE)
    // that the active Vulkan loader discovered via VK_LAYER_PATH.
    std::vector<std::string> requested_layers = vkdrv::GetRequestedLayers();
    std::vector<const char*> enabled_layers;
    if (!requested_layers.empty() && vkEnumerateInstanceLayerProperties) {
        uint32_t layer_cnt = 0;
        std::vector<VkLayerProperties> avail_layers;
        if (vkEnumerateInstanceLayerProperties(&layer_cnt, nullptr) == VK_SUCCESS && layer_cnt > 0) {
            avail_layers.resize(layer_cnt);
            if (vkEnumerateInstanceLayerProperties(&layer_cnt, avail_layers.data()) != VK_SUCCESS) {
                avail_layers.clear();
            }
        }
        std::string avail_str;
        for (size_t i = 0; i < avail_layers.size(); ++i) {
            if (i > 0) avail_str += ", ";
            avail_str += avail_layers[i].layerName;
        }
        vkdrv::LogDriver("[INFO] [LAYER] Loader enumerated %zu instance layers: %s",
                         avail_layers.size(), avail_str.empty() ? "(none)" : avail_str.c_str());
        for (const std::string& req : requested_layers) {
            const bool found = std::any_of(avail_layers.begin(), avail_layers.end(), [&](const VkLayerProperties& lp) {
                return req == lp.layerName;
            });
            if (found) {
                enabled_layers.push_back(req.c_str());
                vkdrv::LogDriver("[OK] [LAYER] Enabling Vulkan instance layer: %s", req.c_str());
            } else {
                vkdrv::LogDriver("[WARN] [LAYER] Requested layer \"%s\" not enumerated by loader (skipped)", req.c_str());
            }
        }
    }

    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &ai;
    ci.enabledLayerCount = uint32_t(enabled_layers.size());
    ci.ppEnabledLayerNames = enabled_layers.empty() ? nullptr : enabled_layers.data();
    ci.enabledExtensionCount = uint32_t(exts.size());
    ci.ppEnabledExtensionNames = exts.data();
    VK_CHECK(vkCreateInstance(&ci, nullptr, &instance_));
    volkLoadInstance(instance_);
    vkdrv::LogDriver("[INSTANCE] VkInstance created (requested API=%u.%u.%u, loader=%u.%u.%u)",
                     VK_API_VERSION_MAJOR(ai.apiVersion), VK_API_VERSION_MINOR(ai.apiVersion),
                     VK_API_VERSION_PATCH(ai.apiVersion),
                     VK_API_VERSION_MAJOR(loader), VK_API_VERSION_MINOR(loader),
                     VK_API_VERSION_PATCH(loader));
    return true;
}

// the epoch is taken only once the surface is made: until then each present tries again
bool VulkanBackend::CreateSurface() {
    uint32_t epoch = host::SurfaceEpoch();
    // Android has not handed the window back yet (resuming, or a surface change): wait for it without asking SDL,
    // which only fails, and log the outage once, not every present
    SDL_PropertiesID props = SDL_GetWindowProperties(host::Window());
    void* anw = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr);
    if (!anw) {
        if (surface_failures_++ == 0) LOGI("vulkan: waiting for Android's window");
        return false;
    }
    VkAndroidSurfaceCreateInfoKHR sci{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    sci.window = static_cast<ANativeWindow*>(anw);
    VkResult sr = vkCreateAndroidSurfaceKHR ? vkCreateAndroidSurfaceKHR(instance_, &sci, nullptr, &surface_)
                                            : VK_ERROR_EXTENSION_NOT_PRESENT;
    if (sr != VK_SUCCESS || surface_ == VK_NULL_HANDLE) {
        surface_ = VK_NULL_HANDLE;
        if (surface_failures_++ == 0) {
            LOGE("vulkan: vkCreateAndroidSurfaceKHR failed (%d)", int(sr));
            vkdrv::LogDriver("[ERROR] vkCreateAndroidSurfaceKHR failed (VkResult=%d)", int(sr));
        }
        return false;
    }
    if (surface_failures_) LOGI("vulkan: surface made after %u tries", surface_failures_ + 1);
    surface_failures_ = 0;
    surface_epoch_ = epoch;
    surface_lost_ = false;
    current_anw_ = anw;
    UpdateWindowFrameRate();
    return true;
}

bool HasExtension(const std::vector<VkExtensionProperties>& list, const char* name) {
    return std::any_of(list.begin(), list.end(), [&](const VkExtensionProperties& e) { return !std::strcmp(e.extensionName, name); });
}

bool VulkanBackend::PickDevice() {
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(instance_, &n, nullptr);
    std::vector<VkPhysicalDevice> pds(n);
    vkEnumeratePhysicalDevices(instance_, &n, pds.data());
    // rejections are reported, not warned: release logs drop warnings and these are what a bug report needs
    if (pds.empty()) LOGE("vulkan: the driver lists no GPU");
    for (VkPhysicalDevice pd : pds) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(pd, &p);
        LOGR("GPU: %s, Vulkan %u.%u.%u, driver %08X", p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion),
             VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion), p.driverVersion);
        if (p.apiVersion < VK_API_VERSION_1_1) {
            LOGE("vulkan: %s is below Vulkan 1.1", p.deviceName);
            continue;
        }
        uint32_t en = 0;
        vkEnumerateDeviceExtensionProperties(pd, nullptr, &en, nullptr);
        std::vector<VkExtensionProperties> ext(en);
        vkEnumerateDeviceExtensionProperties(pd, nullptr, &en, ext.data());
        uint32_t api = std::min<uint32_t>(p.apiVersion, VK_API_VERSION_1_3);
        bool swapchain = HasExtension(ext, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        bool dynamic = api >= VK_API_VERSION_1_3 || HasExtension(ext, VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME);
        if (!swapchain) {
            LOGE("vulkan: %s lacks swapchain", p.deviceName);
            continue;
        }
        uint32_t qn = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, nullptr);
        std::vector<VkQueueFamilyProperties> qs(qn);
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, qs.data());
        for (uint32_t q = 0; q < qn; q++) {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(pd, q, surface_, &present);
            if (!(qs[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !present) continue;
            pd_ = pd;
            props_ = p;
            api_ = api;
            host::SetGpuInfo(p.deviceName, VK_API_VERSION_MAJOR(api), VK_API_VERSION_MINOR(api));
            qfam_ = q;
            dev_exts_ = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
            auto want = [&](const char* name) {
                if (HasExtension(ext, name)) dev_exts_.push_back(name);
            };
            if (api < VK_API_VERSION_1_3) {
                want(VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME);
                want(VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME);
                want(VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME);
            }
            is_panvk_ = IsPanVkGpu(p);
            display_timing_ok_ = !is_panvk_ && HasExtension(ext, VK_GOOGLE_DISPLAY_TIMING_EXTENSION_NAME);
            if (display_timing_ok_) dev_exts_.push_back(VK_GOOGLE_DISPLAY_TIMING_EXTENSION_NAME);
            dynamic_ = dynamic;
            // the 1.1 drivers' timeline extension lost the device on the first submit (Mali-G76),
            // and Mesa PanVK kbase syncobjs have timeline+binary mixed-submit black-screen bugs: use fences there.
            timeline_ok_ = !is_panvk_ && (api >= VK_API_VERSION_1_2);
            if (is_panvk_) {
                LOGR("vulkan: PanVK detected — using fence sync, FIFO present, IDENTITY transform, no display_timing");
                vkdrv::LogDriver("[INFO] [QUIRK] PanVK detected: disabling display_timing & timelineSemaphore; forcing FIFO + IDENTITY preTransform + RGBA8");
            }
            if (!dynamic_) LOGR("vulkan: no dynamic rendering, using render passes");
            if (!timeline_ok_) LOGR("vulkan: using fences for timeline semaphores");
            return true;
        }
        LOGE("vulkan: %s has no graphics queue that can present", p.deviceName);
    }
    LOGE("vulkan: no GPU with Vulkan 1.1 that can present");
    return false;
}

bool VulkanBackend::CreateDevice() {
    VkPhysicalDeviceTimelineSemaphoreFeaturesKHR ts{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES_KHR};
    VkPhysicalDeviceDynamicRenderingFeaturesKHR dr{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES_KHR};
    // the chain holds only what is used: a 1.1 driver may not know the rest
    auto chain = [&]() -> void* {
        ts.pNext = nullptr;
        dr.pNext = timeline_ok_ ? &ts : nullptr;
        return dynamic_ ? (void*)&dr : timeline_ok_ ? (void*)&ts : nullptr;
    };
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, chain()};
    vkGetPhysicalDeviceFeatures2(pd_, &f2);
    if (timeline_ok_ && !ts.timelineSemaphore) {
        LOGR("vulkan: timeline semaphores not supported, using fences");
        timeline_ok_ = false;
    }
    if (dynamic_ && !dr.dynamicRendering) {
        LOGR("vulkan: dynamic rendering listed but not supported, using render passes");
        dynamic_ = false;
    }
    feats_ = {};
    feats_.samplerAnisotropy = f2.features.samplerAnisotropy;
    feats_.fillModeNonSolid = f2.features.fillModeNonSolid;
    feats_.textureCompressionBC = f2.features.textureCompressionBC;
    bc_ = feats_.textureCompressionBC;
    is_powervr_ = IsPowerVrGpu(props_);
    // Enable FP16 (RelaxedPrecision) pixel combiners on GPUs without PowerVR USC channel-mix bugs.
    // Normal/bump/reflection shaders are always kept FP32 in vk_shader.cpp across all GPUs.
    vkshader::SetRelaxedPrecisionEnabled(!is_powervr_);
    {
        VkFormatProperties bgra_fp{};
        vkGetPhysicalDeviceFormatProperties(pd_, kBgra, &bgra_fp);
        constexpr VkFormatFeatureFlags kColorNeed =
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
            VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT |
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        const bool bgra_ok = (bgra_fp.optimalTilingFeatures & kColorNeed) == kColorNeed;
        vb_bgra_ok_ = (bgra_fp.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) != 0u;
        if (is_panvk_ || !bgra_ok) {
            color_fmt_ = VK_FORMAT_R8G8B8A8_UNORM;
            swap_bgra_to_rgba_ = true;
        } else {
            color_fmt_ = kBgra;
            swap_bgra_to_rgba_ = false;
        }
        tex_copy_align_ = std::max<VkDeviceSize>(16, props_.limits.optimalBufferCopyOffsetAlignment);
        // Tightly packed (bufferRowLength = 0) is spec-legal on all GPUs and avoids driver bugs on small
        // mipmaps / LUTs where bufferRowLength > imageExtent.width (both Mali Valhall and PowerVR Rogue).
        tex_row_pitch_align_ = 4;
    }
    LOGR("vulkan: features bc=%d dynamic=%d timeline=%d displayTiming=%d powervr=%d colorFmt=%s vbBgra=%d copyAlign=%llu rowAlign=%llu",
         bc_ ? 1 : 0, dynamic_ ? 1 : 0, timeline_ok_ ? 1 : 0,
         display_timing_ok_ ? 1 : 0, is_powervr_ ? 1 : 0,
         color_fmt_ == VK_FORMAT_R8G8B8A8_UNORM ? "RGBA8" : "BGRA8",
         vb_bgra_ok_ ? 1 : 0,
         (unsigned long long)tex_copy_align_, (unsigned long long)tex_row_pitch_align_);
    VkPhysicalDeviceFeatures2 on{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, chain()};
    on.features = feats_;
    dr.dynamicRendering = VK_TRUE;
    ts.timelineSemaphore = VK_TRUE;
    float prio = 1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = qfam_;
    qi.queueCount = 1;
    qi.pQueuePriorities = &prio;
    VkDeviceCreateInfo ci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &on};
    ci.queueCreateInfoCount = 1;
    ci.pQueueCreateInfos = &qi;
    ci.enabledExtensionCount = uint32_t(dev_exts_.size());
    ci.ppEnabledExtensionNames = dev_exts_.data();
    VK_CHECK(vkCreateDevice(pd_, &ci, nullptr, &dev_));
    volkLoadDevice(dev_);
    vkGetDeviceQueue(dev_, qfam_, 0, &queue_);
    bool core13 = api_ >= VK_API_VERSION_1_3, core12 = api_ >= VK_API_VERSION_1_2;
    begin_rendering_ = reinterpret_cast<PFN_vkCmdBeginRenderingKHR>(
        vkGetDeviceProcAddr(dev_, core13 ? "vkCmdBeginRendering" : "vkCmdBeginRenderingKHR"));
    end_rendering_ = reinterpret_cast<PFN_vkCmdEndRenderingKHR>(
        vkGetDeviceProcAddr(dev_, core13 ? "vkCmdEndRendering" : "vkCmdEndRenderingKHR"));
    wait_semaphores_ = reinterpret_cast<PFN_vkWaitSemaphoresKHR>(
        vkGetDeviceProcAddr(dev_, core12 ? "vkWaitSemaphores" : "vkWaitSemaphoresKHR"));
    counter_value_ = reinterpret_cast<PFN_vkGetSemaphoreCounterValueKHR>(
        vkGetDeviceProcAddr(dev_, core12 ? "vkGetSemaphoreCounterValue" : "vkGetSemaphoreCounterValueKHR"));
    if ((dynamic_ && (!begin_rendering_ || !end_rendering_)) || (timeline_ok_ && (!wait_semaphores_ || !counter_value_))) {
        LOGE("vulkan: device functions missing");
        return false;
    }
    if (display_timing_ok_) {
        get_refresh_cycle_ = reinterpret_cast<PFN_vkGetRefreshCycleDurationGOOGLE>(
            vkGetDeviceProcAddr(dev_, "vkGetRefreshCycleDurationGOOGLE"));
        get_past_timing_ = reinterpret_cast<PFN_vkGetPastPresentationTimingGOOGLE>(
            vkGetDeviceProcAddr(dev_, "vkGetPastPresentationTimingGOOGLE"));
        if (!get_refresh_cycle_ || !get_past_timing_) display_timing_ok_ = false;
    }
    // the depth buffer: 24 bit with stencil as on the console where the GPU has it
    auto usable = [&](VkFormat f) {
        VkFormatProperties fp;
        vkGetPhysicalDeviceFormatProperties(pd_, f, &fp);
        VkFormatFeatureFlags need = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        return (fp.optimalTilingFeatures & need) == need;
    };
    depth_fmt_ = usable(VK_FORMAT_D24_UNORM_S8_UINT) ? VK_FORMAT_D24_UNORM_S8_UINT : VK_FORMAT_D32_SFLOAT_S8_UINT;
    vkdrv::OnPhysicalDeviceSelected(instance_, pd_, props_, api_, dev_exts_, is_powervr_, is_panvk_,
                                    bc_, dynamic_, timeline_ok_, color_fmt_, depth_fmt_);
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(pd_, depth_fmt_, &fp);
    depth_linear_ = fp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    vkGetPhysicalDeviceFormatProperties(pd_, VK_FORMAT_R32_SFLOAT, &fp);
    r32f_linear_ = fp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    vkGetPhysicalDeviceFormatProperties(pd_, VK_FORMAT_R16G16B16A16_SFLOAT, &fp);
    constexpr VkFormatFeatureFlags kFxNeed = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                                             VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                             VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    postfx_fmt_ = ((fp.optimalTilingFeatures & kFxNeed) == kFxNeed) ? VK_FORMAT_R16G16B16A16_SFLOAT : color_fmt_;
    msaa_caps_ = props_.limits.framebufferColorSampleCounts & props_.limits.framebufferDepthSampleCounts;
    VkImageFormatProperties ifp{};
    if (vkGetPhysicalDeviceImageFormatProperties(pd_, depth_fmt_, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                               VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, 0, &ifp) == VK_SUCCESS) {
        msaa_caps_ &= ifp.sampleCounts;
    }
    if (vkGetPhysicalDeviceImageFormatProperties(pd_, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_TYPE_2D,
                                               VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                                               0, &ifp) == VK_SUCCESS) {
        msaa_caps_ &= ifp.sampleCounts;
    }
    if (vkGetPhysicalDeviceImageFormatProperties(pd_, depth_fmt_, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                               VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                               0, &ifp) == VK_SUCCESS) {
        depth_msaa_sample_caps_ = ifp.sampleCounts;
    }
    msaa_samples_ = DesiredMsaaSamples();
    LOGI("vulkan: depth %s, BC textures %s, MSAA caps 0x%x (active %ux)",
         depth_fmt_ == VK_FORMAT_D24_UNORM_S8_UINT ? "D24S8" : "D32S8",
         bc_ ? "on the GPU" : "decoded on the CPU", uint32_t(msaa_caps_), uint32_t(msaa_samples_));
    return true;
}

VkSampleCountFlagBits VulkanBackend::DesiredMsaaSamples() const {
    const uint32_t aa = game::Opt().anti_aliasing;
    if ((aa == 2 || aa == 3) && (msaa_caps_ & VK_SAMPLE_COUNT_2_BIT)) return VK_SAMPLE_COUNT_2_BIT;
    return VK_SAMPLE_COUNT_1_BIT;
}

bool VulkanBackend::CreateSwapchain() {
    if (!surface_) return false;
    VkSurfaceCapabilitiesKHR caps;
    VkResult cr = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(pd_, surface_, &caps);
    if (cr != VK_SUCCESS) {
        if (cr == VK_ERROR_SURFACE_LOST_KHR) surface_lost_ = true;
        LOGE("vulkan: surface capabilities failed (%d)", int(cr));
        return false;
    }
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(pd_, surface_, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(pd_, surface_, &n, formats.data());
    if (formats.empty()) return false;
    VkSurfaceFormatKHR chosen = formats[0];
    const VkFormat pref_swap = swap_bgra_to_rgba_ ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_B8G8R8A8_UNORM;
    bool found_pref = false;
    for (const auto& f : formats) {
        if (f.format == pref_swap && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen = f;
            found_pref = true;
            break;
        }
    }
    if (!found_pref) {
        for (const auto& f : formats)
            if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) &&
                f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                chosen = f;
                break;
            }
    }
    // Honor Android SurfaceFlinger's currentTransform (pre-rotation) with physical panel imageExtent
    // so SurfaceFlinger / HWC uses direct overlay scanout while logical UI & game stay landscape.
    VkSurfaceTransformFlagBitsKHR pre_transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    VkExtent2D phys_extent{};
    uint32_t log_w = 0u, log_h = 0u;
    if (!ResolveSwapGeometry(caps, pre_transform, phys_extent, log_w, log_h, is_panvk_)) return false;
    const uint32_t rot_mode = RotModeFromTransform(pre_transform);
    const int w = int(phys_extent.width);
    const int h = int(phys_extent.height);
    vsync_ = app::Get().vsync;
    uint32_t pn = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(pd_, surface_, &pn, nullptr);
    std::vector<VkPresentModeKHR> modes(pn);
    vkGetPhysicalDeviceSurfacePresentModesKHR(pd_, surface_, &pn, modes.data());
    VkPresentModeKHR mode = vk_perf::PickPresentMode(modes, vsync_, is_panvk_);
    present_mode_ = mode;
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface = surface_;
    // on screen, queued, drawing and recording: GPU bound, Acquire never waits for a vblank flip
    // On PanVK Android WSI, keep image count conservative (3) to avoid gralloc/WSI stalls.
    ci.minImageCount = is_panvk_ ? std::max(caps.minImageCount, 3u) : std::max(caps.minImageCount + 1, 4u);
    if (caps.maxImageCount) ci.minImageCount = std::min(ci.minImageCount, caps.maxImageCount);
    ci.imageFormat = chosen.format;
    ci.imageColorSpace = chosen.colorSpace;
    ci.imageExtent = {uint32_t(w), uint32_t(h)};
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = pre_transform;
    ci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                            ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                            : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    ci.presentMode = mode;
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = swap_;
    // retiring the old chain gives its images back to the window: the GPU must be done drawing them
    if (swap_) vkQueueWaitIdle(queue_);
    VkSwapchainKHR fresh = VK_NULL_HANDLE;
    VkResult sr = vkCreateSwapchainKHR(dev_, &ci, nullptr, &fresh);
    if (sr != VK_SUCCESS) {
        if (sr == VK_ERROR_SURFACE_LOST_KHR || sr == VK_ERROR_NATIVE_WINDOW_IN_USE_KHR) surface_lost_ = true;
        LOGE("vulkan: swap chain %dx%d failed (%d)", w, h, int(sr));
        vkdrv::LogDriver("[ERROR] [SWAPCHAIN] vkCreateSwapchainKHR %dx%d failed (VkResult=%d)", w, h, int(sr));
        return false;
    }
    DestroySwapchain();
    swap_ = fresh;
    swap_fmt_ = chosen.format;
    swap_extent_ = ci.imageExtent;
    vkdrv::OnSwapchainCreated(swap_extent_.width, swap_extent_.height, swap_fmt_, mode,
                              ci.minImageCount, pre_transform, modes);
    swap_pre_transform_ = pre_transform;
    swap_rot_mode_ = rot_mode;
    swap_logical_w_ = log_w;
    swap_logical_h_ = log_h;
    host::SetWindowPixels(int(swap_logical_w_), int(swap_logical_h_));
    window_resize_epoch_ = host::WindowResizeEpoch();
    last_desired_present_ns_ = 0;
    display_refresh_ns_ = 0;
    if (display_timing_ok_ && get_refresh_cycle_) {
        VkRefreshCycleDurationGOOGLE rcd{};
        if (get_refresh_cycle_(dev_, swap_, &rcd) == VK_SUCCESS && rcd.refreshDuration > 0) {
            display_refresh_ns_ = rcd.refreshDuration;
            surface_sync::ReportPresentTiming(0, display_refresh_ns_);
        }
    }
    UpdateWindowFrameRate();
    uint32_t count = 0;
    vkGetSwapchainImagesKHR(dev_, swap_, &count, nullptr);
    swap_images_.resize(count);
    vkGetSwapchainImagesKHR(dev_, swap_, &count, swap_images_.data());
    for (VkImage im : swap_images_) {
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = im;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = swap_fmt_;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkImageView v = VK_NULL_HANDLE;
        vkCreateImageView(dev_, &vi, nullptr, &v);
        swap_views_.push_back(v);
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkSemaphore s = VK_NULL_HANDLE;
        vkCreateSemaphore(dev_, &si, nullptr, &s);
        swap_done_.push_back(s);
    }
    swap_stale_ = false;
    LOGI("vulkan: swap chain %ux%u (logical %ux%u, rot=%u), %u images, %s%s", w, h, swap_logical_w_,
         swap_logical_h_, swap_rot_mode_, count, vsync_ ? "vsync" : "no vsync",
         display_timing_ok_ ? ", display_timing" : "");
    return true;
}

// the old chain's views and semaphores; the chain itself when it is not being replaced
void VulkanBackend::DestroySwapchain() {
    if (!swap_) return;
    vkQueueWaitIdle(queue_);
    for (VkImageView v : swap_views_) {
        DropFramebuffers(v);
        vkDestroyImageView(dev_, v, nullptr);
    }
    for (VkSemaphore s : swap_done_) vkDestroySemaphore(dev_, s, nullptr);
    swap_views_.clear();
    swap_done_.clear();
    swap_images_.clear();
    vkDestroySwapchainKHR(dev_, swap_, nullptr);
    swap_ = VK_NULL_HANDLE;
}

bool VulkanBackend::CreateLayouts() {
    VkDescriptorSetLayoutBinding b[vkshader::kBindings] = {};
    for (uint32_t i = 0; i < vkshader::kBindings; i++) {
        b[i].binding = i;
        b[i].descriptorCount = 1;
        b[i].descriptorType = i < 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC
                              : i < vkshader::kBindingSamplers ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                                               : VK_DESCRIPTOR_TYPE_SAMPLER;
        b[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = vkshader::kBindings;
    li.pBindings = b;
    VK_CHECK(vkCreateDescriptorSetLayout(dev_, &li, nullptr, &set_layout_));
    VkPipelineLayoutCreateInfo pi{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pi.setLayoutCount = 1;
    pi.pSetLayouts = &set_layout_;
    VK_CHECK(vkCreatePipelineLayout(dev_, &pi, nullptr, &layout_));
    // pipelines from earlier runs: scoped per GPU+driver so switching custom drivers never loads a foreign cache;
    // on the stock system driver, fall back to legacy pipelines.bin so users upgrading from v1.2.3 keep warm PSOs.
    std::vector<char> blob;
    std::ifstream f(PipelineCachePath(), std::ios::binary);
    if (!f && !vkdrv::GetStatus().active_is_custom) {
        f.open(app::ExeDir() / "shadercache" / "pipelines.bin", std::ios::binary);
    }
    if (f) blob.assign(std::istreambuf_iterator<char>(f), {});
    VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    ci.initialDataSize = blob.size();
    ci.pInitialData = blob.data();
    if (vkCreatePipelineCache(dev_, &ci, nullptr, &cache_) != VK_SUCCESS) {
        ci.initialDataSize = 0;
        VK_CHECK(vkCreatePipelineCache(dev_, &ci, nullptr, &cache_));
    }
    cache_saved_ = blob.size();
    WarmShaderAndPipelineCache();
    return true;
}

namespace {

constexpr uint32_t kPsoCacheMagic = 0x4B4F5350u;  // 'PSOK'
constexpr uint32_t kPsoCacheVersion = 1u;

struct PsoCacheHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t key_size;
    uint32_t depth_fmt;
    uint32_t vendor_id;
    uint32_t device_id;
    uint32_t driver_ver;
    uint32_t flags;
};

bool ValidWarmRtFormat(uint32_t f) {
    switch (VkFormat(f)) {
        case VK_FORMAT_UNDEFINED:
        case VK_FORMAT_B8G8R8A8_UNORM:
        case VK_FORMAT_R8G8B8A8_UNORM:
        case VK_FORMAT_R16G16B16A16_SFLOAT:
        case VK_FORMAT_R32_SFLOAT:
        case VK_FORMAT_A1R5G5B5_UNORM_PACK16:
        case VK_FORMAT_R5G6B5_UNORM_PACK16:
            return true;
        default:
            return false;
    }
}

}  // namespace

void VulkanBackend::WarmShaderAndPipelineCache() {
    const auto t0 = std::chrono::steady_clock::now();
    // 1. Pre-create VkShaderModules from every SPIR-V shader loaded from shaders_pack_v3.bin
    size_t warmed_mods = 0;
    vkshader::ForEachCached([&](uint64_t hash, const std::vector<uint32_t>& spv) {
        if (spv.empty() || modules_.find(hash) != modules_.end()) return;
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize = spv.size() * 4;
        ci.pCode = spv.data();
        VkShaderModule m = VK_NULL_HANDLE;
        if (vkCreateShaderModule(dev_, &ci, nullptr, &m) == VK_SUCCESS && m != VK_NULL_HANDLE) {
            modules_[hash] = m;
            ++warmed_mods;
        }
    });

    // 2. Pre-warm previously encountered graphics pipelines from pso_cache_v1.bin using VkPipelineCache
    // within a bounded startup budget (no background compilation thread to avoid pso_cache_lock_ priority inversion).
    size_t warmed_pipes = 0;
    size_t total_keys = 0;
    const std::filesystem::path p = app::ExeDir() / "shadercache" / "pso_cache_v1.bin";
    std::ifstream f(p, std::ios::binary);
    if (f) {
        PsoCacheHeader hdr{};
        const uint32_t want_flags = (dynamic_ ? 1u : 0u) | (feats_.fillModeNonSolid ? 2u : 0u) |
                                    (swap_bgra_to_rgba_ ? 4u : 0u);
        if (f.read(reinterpret_cast<char*>(&hdr), sizeof(hdr)) && hdr.magic == kPsoCacheMagic &&
            hdr.version == kPsoCacheVersion && hdr.key_size == sizeof(PsoKey) &&
            hdr.depth_fmt == uint32_t(depth_fmt_) && hdr.vendor_id == props_.vendorID &&
            hdr.device_id == props_.deviceID && hdr.driver_ver == props_.driverVersion &&
            hdr.flags == want_flags) {
            constexpr size_t kMaxWarmPipelines = 4096u;
            PsoKey k{};
            while (total_keys < kMaxWarmPipelines && f.read(reinterpret_cast<char*>(&k), sizeof(k))) {
                ++total_keys;
                if (k.buffers > 16u || k.has_rt > 1u || k.has_ds > 1u || (!k.has_rt && !k.has_ds)) continue;
                if (k.has_rt && !ValidWarmRtFormat(k.rtfmt)) continue;
                const uint32_t smp = k.samples ? k.samples : uint32_t(VK_SAMPLE_COUNT_1_BIT);
                if (smp != uint32_t(VK_SAMPLE_COUNT_1_BIT) && (msaa_caps_ & smp) == 0u) continue;
                auto vit = modules_.find(k.vs);
                auto pit = modules_.find(k.ps);
                if (vit == modules_.end() || pit == modules_.end() || !vit->second || !pit->second) continue;

                const uint64_t h = Hash(&k, sizeof(k));
                if (pso_record_hashes_.insert(h).second) {
                    pso_records_.push_back(k);
                }
                const auto elapsed_ms =
                    std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
                if (elapsed_ms < 1200) {
                    if (EnsurePipeline(k, vit->second, pit->second, false) != VK_NULL_HANDLE) {
                        ++warmed_pipes;
                    }
                }
            }
            pso_saved_count_ = pso_records_.size();
            pipelines_saved_ = pipelines_created_;
        }
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (warmed_mods > 0 || warmed_pipes > 0) {
        LOGR("[OK] vulkan: warmed %zu shader modules and %zu/%zu graphics pipelines from shadercache in %.1f ms",
             warmed_mods, warmed_pipes, total_keys, ms);
    }
}

bool VulkanBackend::CreateFrames() {
    VkSemaphoreTypeCreateInfoKHR ti{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO_KHR};
    ti.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE_KHR;
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &ti};
    if (timeline_ok_) VK_CHECK(vkCreateSemaphore(dev_, &si, nullptr, &timeline_));
    for (Frame& f : frames_) {
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.queueFamilyIndex = qfam_;
        VK_CHECK(vkCreateCommandPool(dev_, &pi, nullptr, &f.pool));
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = f.pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 2;
        VkCommandBuffer cbs[2]{};
        VK_CHECK(vkAllocateCommandBuffers(dev_, &ai, cbs));
        f.cb = cbs[0];
        f.present_cb = cbs[1];
        if (!CreateBuffer(f.upload, kUploadSize,
                          VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                              VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                          true))
            return false;
        VkSemaphoreCreateInfo bi{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VK_CHECK(vkCreateSemaphore(dev_, &bi, nullptr, &f.acquire));
        VK_CHECK(vkCreateSemaphore(dev_, &bi, nullptr, &f.scene_done));
    }
    return true;
}

bool VulkanBackend::CreateFixedImages() {
    constexpr VkImageUsageFlags kSampled = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!CreateImage(lut_, color_fmt_, 256, 1, 1, 1, 1, kSampled, VK_IMAGE_VIEW_TYPE_2D) ||
        !CreateImage(dummy_[0], color_fmt_, 1, 1, 1, 1, 1, kSampled, VK_IMAGE_VIEW_TYPE_2D) ||
        !CreateImage(dummy_[1], color_fmt_, 1, 1, 1, 1, 1, kSampled, VK_IMAGE_VIEW_TYPE_3D) ||
        !CreateImage(dummy_[2], color_fmt_, 1, 1, 1, 6, 1, kSampled, VK_IMAGE_VIEW_TYPE_CUBE, true))
        return false;
    VkSamplerCreateInfo sc{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sc.magFilter = sc.minFilter = VK_FILTER_LINEAR;
    sc.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sc.addressModeU = sc.addressModeV = sc.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sc.maxLod = VK_LOD_CLAMP_NONE;
    linear_ = Sampler(sc);
    sc.magFilter = sc.minFilter = VK_FILTER_NEAREST;
    sc.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    point_ = Sampler(sc);
    // the first frame's commands: the fixed images cleared to black, the ramp the identity
    Begin();
    VkClearColorValue black{};
    for (Image* im : {&lut_, &dummy_[0], &dummy_[1], &dummy_[2]}) {
        Transition(*im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, im->layers};
        vkCmdClearColorImage(Cb(), im->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &r);
        Transition(*im, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    for (int i = 0; i < 768; i++) ramp_[i] = uint8_t(i & 255);
    UploadGammaRamp();
    UploadXboxButtons();
    Submit(true, false);
    // Submit(true) began the next recording; Init begins once more
    vkEndCommandBuffer(Cb());
    vkResetCommandPool(dev_, CurrentFrame().pool, 0);
    return true;
}

// ---- memory and objects

bool VulkanBackend::CreateImage(Image& im, VkFormat fmt, uint32_t w, uint32_t h, uint32_t d, uint32_t layers,
                                uint32_t levels, VkImageUsageFlags usage, VkImageViewType vt, bool cube,
                                VkSampleCountFlagBits samples) {
    im = {};
    im.fmt = fmt;
    im.w = w;
    im.h = h;
    im.d = d;
    im.layers = layers;
    im.levels = levels;
    im.samples = samples;
    im.depth = fmt == depth_fmt_;
    im.stencil = im.depth && HasStencil(fmt);
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    ci.imageType = d > 1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    ci.format = fmt;
    ci.extent = {w, h, d};
    ci.mipLevels = levels;
    ci.arrayLayers = layers;
    ci.samples = samples;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = usage;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(dev_, &ci, nullptr, &im.image) != VK_SUCCESS) return false;
    VkMemoryRequirements r;
    vkGetImageMemoryRequirements(dev_, im.image, &r);
    if (!alloc_.Get(r, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, false, im.mem) ||
        vkBindImageMemory(dev_, im.image, im.mem.mem, im.mem.off) != VK_SUCCESS) {
        Destroy(im);
        return false;
    }
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = im.image;
    vi.viewType = vt;
    vi.format = fmt;
    vi.subresourceRange = {VkImageAspectFlags(im.depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0,
                           levels, 0, layers};
    if ((usage & VK_IMAGE_USAGE_SAMPLED_BIT) && (samples == VK_SAMPLE_COUNT_1_BIT || im.depth))
        vkCreateImageView(dev_, &vi, nullptr, &im.view);
    if (usage & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT)) {
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.subresourceRange = {VkImageAspectFlags(im.depth ? VK_IMAGE_ASPECT_DEPTH_BIT | (im.stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)
                                                           : VK_IMAGE_ASPECT_COLOR_BIT),
                               0, 1, 0, 1};
        vkCreateImageView(dev_, &vi, nullptr, &im.attach);
    }
    return true;
}

bool VulkanBackend::CreateBuffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage, bool host) {
    b = {};
    VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    ci.size = size;
    ci.usage = usage;
    if (vkCreateBuffer(dev_, &ci, nullptr, &b.buf) != VK_SUCCESS) return false;
    VkMemoryRequirements r;
    vkGetBufferMemoryRequirements(dev_, b.buf, &r);
    VkMemoryPropertyFlags want = host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
                                      : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    VkMemoryPropertyFlags nice = host && (usage & VK_BUFFER_USAGE_TRANSFER_DST_BIT) ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : 0;
    if (!alloc_.Get(r, want, nice, true, b.mem) || vkBindBufferMemory(dev_, b.buf, b.mem.mem, b.mem.off) != VK_SUCCESS) {
        Destroy(b);
        return false;
    }
    return true;
}

void VulkanBackend::Destroy(Image& im) {
    if (im.view) {
        if (last_set_) {
            for (int i = 0; i < 4; ++i) {
                if (last_set_views_[i] == im.view) {
                    last_set_ = VK_NULL_HANDLE;
                    break;
                }
            }
        }
        for (Frame& fr : frames_) {
            auto vit = fr.view_keys.find(im.view);
            if (vit != fr.view_keys.end()) {
                for (uint64_t key : vit->second) fr.sets.erase(key);
                for (auto& m : fr.set_mru) m.set = VK_NULL_HANDLE;
                fr.view_keys.erase(vit);
            }
        }
        vkDestroyImageView(dev_, im.view, nullptr);
    }
    DropFramebuffers(im.attach);
    if (im.attach) vkDestroyImageView(dev_, im.attach, nullptr);
    if (im.image) vkDestroyImage(dev_, im.image, nullptr);
    alloc_.Free(im.mem);
    im = {};
}

void VulkanBackend::Destroy(Buffer& b) {
    if (b.buf) vkDestroyBuffer(dev_, b.buf, nullptr);
    alloc_.Free(b.mem);
    b = {};
}

// bytes in this frame's ring; a big upload gets a buffer of its own, released with the frame. A full ring flushes:
// callers upload before they begin rendering and bind
VulkanBackend::Alloc VulkanBackend::Upload(VkDeviceSize size, VkDeviceSize align) {
    if (size > kUploadSize / 4) {
        Buffer b;
        if (!CreateBuffer(b, size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                                       VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                          true))
            return {VK_NULL_HANDLE, 0, nullptr};
        Alloc a{b.buf, 0, b.mem.map};
        CurrentFrame().buffers.push_back(b);
        return a;
    }
    Frame* f = &CurrentFrame();
    VkDeviceSize o = (f->used + align - 1) / align * align;
    if (o + size > kUploadSize) {
        Submit(true, false);
        f = &CurrentFrame();
        o = 0;
    }
    f->used = o + size;
    return {f->upload.buf, o, f->upload.mem.map + o};
}

VulkanBackend::Alloc VulkanBackend::UploadCached(const uint8_t* src, uint32_t bytes, VkDeviceSize align,
                                                 bool allow_cache) {
    const uint32_t alloc_bytes = std::max<uint32_t>(bytes, 4u);
    if (allow_cache && src && bytes >= 128u && bytes <= (kUploadSize / 4) && kernel::g_base) {
        const uintptr_t p = reinterpret_cast<uintptr_t>(src);
        const uintptr_t base = reinterpret_cast<uintptr_t>(kernel::g_base);
        if (p >= base && (p - base) < 0x100000000ull) {
            const uint32_t guest_va = uint32_t(p - base);
            if (!IsTransientUpVa(guest_va)) {
                const uint64_t key = (uint64_t(guest_va) << 32) | uint64_t(bytes);
            const uint64_t ep = DirtyEpoch(guest_va);
            bool have_sig = false;
            uint64_t sig = 0;
            auto get_sig = [&]() -> uint64_t {
                if (!have_sig) {
                    sig = FastBufSig(src, bytes);
                    have_sig = true;
                }
                return sig;
            };

            // 1. Persistent DEVICE_LOCAL Static Object / Geometry Cache (zero per-frame memcpy, fast VRAM reads!)
            // Cap total tracked keys so transient dynamic buffers never bloat static_bufs_, and NEVER split
            // an active render pass on mobile TBDR GPUs: promotions are gently paced outside render passes in FlushPendingPromotes().
            ++frame_buf_lookups_;
            const size_t max_promotes_frame = (last_raw_frame_ms_ > 28.0f) ? 6u : 16u;
            StaticBuf* sb_ptr = nullptr;
            const uint32_t sb_slot = FastCacheIdx(key);
            if (sbuf_mru_[sb_slot].ptr && sbuf_mru_[sb_slot].key == key) {
                sb_ptr = sbuf_mru_[sb_slot].ptr;
            }
            if (!sb_ptr) {
                auto sit = static_bufs_.find(key);
                if (sit != static_bufs_.end()) {
                    sb_ptr = &sit->second;
                } else if (static_bufs_.size() < max_static_buf_entries_) {
                    sb_ptr = &static_bufs_[key];
                }
                if (sb_ptr) {
                    sbuf_mru_[sb_slot] = {key, sb_ptr};
                }
            }
            if (sb_ptr) {
                StaticBuf& sb = *sb_ptr;
                if (sb.promoted && sb.gpu.buf && sb.bytes == bytes && sb.epoch == ep) {
                    // Lazy FastBufSig: same-frame hits and mature static buffers skip cold RAM probes
                    // (re-verified 1-in-32 frames and always guarded by DirtyEpoch every frame).
                    const bool skip_probe =
                        (sb.last_upload_frame == presents_ + 1) ||
                        (sb.stable_frames >= 8u && (((presents_ + (guest_va >> 6)) & 31u) != 0u));
                    if (skip_probe || sb.fast_sig == get_sig()) {
                        if (sb.last_upload_frame != presents_ + 1 && sb.stable_frames < 64u) ++sb.stable_frames;
                        sb.last_frame = sb.last_upload_frame = presents_ + 1;
                        ++perf_static_buf_hits_;
                        ++frame_buf_hits_;
                        return {sb.gpu.buf, 0, nullptr};
                    }
                }
                if (sb.promoted && (sb.bytes != bytes || sb.epoch != ep || sb.fast_sig != get_sig())) {
                    if (sb.gpu.buf) {
                        static_buf_bytes_ -= std::min<VkDeviceSize>(static_buf_bytes_, sb.bytes);
                        Retire(sb.gpu);
                    }
                    sb.promoted = false;
                    sb.queued = false;
                    sb.stable_frames = 0;
                    sb.has_aabb = false;
                    sb.has_unit_uv = false;
                }
                if (!sb.promoted) {
                    const uint64_t cur_sig = get_sig();
                    if (sb.bytes == bytes && sb.epoch == ep && sb.fast_sig == cur_sig) {
                        if (sb.last_upload_frame != presents_ + 1) ++sb.stable_frames;
                    } else {
                        sb.bytes = bytes;
                        sb.epoch = ep;
                        sb.fast_sig = cur_sig;
                        sb.stable_frames = 0;
                        sb.queued = false;
                        sb.has_aabb = false;
                        sb.has_unit_uv = false;
                    }
                    sb.last_frame = sb.last_upload_frame = presents_ + 1;
                    if (sb.stable_frames >= 4u && !sb.queued && bytes <= (8u << 20) &&
                        static_buf_bytes_ + bytes <= static_buf_budget_ &&
                        pending_promotes_.size() < max_promotes_frame) {
                        sb.queued = true;
                        pending_promotes_.push_back({key, guest_va, bytes, ep, cur_sig});
                    }
                }
            }

            // 2. Intra-frame upload ring deduplication cache
            const uint64_t cur_sig = get_sig();
            Frame& f = CurrentFrame();
            auto it = f.buf_cache.find(key);
            if (it != f.buf_cache.end() && it->second.epoch == ep && it->second.sig == cur_sig) {
                ++perf_vb_hits_;
                ++frame_buf_hits_;
                return it->second.alloc;
            }
            Alloc a = Upload(alloc_bytes, align);
            if (a.cpu) {
                std::memcpy(a.cpu, src, bytes);
                // Re-fetch CurrentFrame() in case Upload() flushed & reset the ring.
                CurrentFrame().buf_cache[key] = {a, ep, cur_sig};
            }
            return a;
            }
        }
    }
    Alloc a = Upload(alloc_bytes, align);
    if (a.cpu && src && bytes) std::memcpy(a.cpu, src, bytes);
    return a;
}

VulkanBackend::Alloc VulkanBackend::Constants(const void* data, size_t bytes) {
    Alloc a = Upload(kUboRange, kUboAlign);
    std::memcpy(a.cpu, data, std::min<size_t>(bytes, kUboRange));
    return a;
}

VulkanBackend::Alloc VulkanBackend::ConstantsTrimmed(const void* data, size_t bytes) {
    const size_t copy_bytes = std::min<size_t>(bytes, kUboRange);
    const VkDeviceSize step = std::max<VkDeviceSize>(
        ((VkDeviceSize(copy_bytes) + kUboAlign - 1u) / kUboAlign) * kUboAlign, kUboAlign);
    Frame* f = &CurrentFrame();
    VkDeviceSize o = (f->used + kUboAlign - 1u) / kUboAlign * kUboAlign;
    // Ensure descriptor binding 0 [o, o + kUboRange] stays strictly within kUploadSize
    if (o + kUboRange > kUploadSize) {
        Submit(true, false);
        f = &CurrentFrame();
        o = 0;
    }
    f->used = o + step;
    Alloc a{f->upload.buf, o, f->upload.mem.map + o};
    if (copy_bytes) std::memcpy(a.cpu, data, copy_bytes);
    return a;
}

// ---- command recording

void VulkanBackend::Begin() {
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(Cb(), &bi);
    rendering_ = false;
    rend_color_ = rend_depth_ = nullptr;
    ++render_seq_;
    Frame& f = CurrentFrame();
    f.dummy_vc = {};
    f.has_last_vsc = false;
    f.has_last_dc = false;
    f.buf_cache.clear();
    cmd_pipe_ = VK_NULL_HANDLE;
    cmd_set_ = VK_NULL_HANDLE;
    cmd_vb_count_ = 0;
    cmd_ib_ = VK_NULL_HANDLE;
    last_set_ = VK_NULL_HANDLE;
    has_vp_ = has_sc_ = has_blend_ = has_stencil_ = false;
    batch_active_ = false;
    batch_verts_ = 0;
}

uint64_t VulkanBackend::Completed() {
    if (!timeline_ok_) {
        std::lock_guard lock(fence_lock_);
        PollFences();
        return fenced_;
    }
    uint64_t v = 0;
    counter_value_(dev_, timeline_, &v);
    return v;
}

// the signalled fences, oldest first, back to the spares; called with fence_lock_ held
void VulkanBackend::PollFences() {
    size_t out = 0;
    bool hit_unsignalled = false;
    for (size_t i = 0; i < pending_.size(); ++i) {
        Pending& p = pending_[i];
        if (!hit_unsignalled && vkGetFenceStatus(dev_, p.fence) == VK_SUCCESS) {
            if (p.value > fenced_) fenced_ = p.value;
            if (p.waiters == 0u) {
                vkResetFences(dev_, 1, &p.fence);
                spare_fences_.push_back(p.fence);
                continue;
            }
        } else {
            hit_unsignalled = true;
        }
        if (out != i) pending_[out] = p;
        ++out;
    }
    pending_.resize(out);
}

// the fence the submit of this value signals; called with fence_lock_ held
VkFence VulkanBackend::SubmitFence(uint64_t value) {
    VkFence f = VK_NULL_HANDLE;
    if (!spare_fences_.empty()) {
        f = spare_fences_.back();
        spare_fences_.pop_back();
    } else {
        VkFenceCreateInfo ci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (vkCreateFence(dev_, &ci, nullptr, &f) != VK_SUCCESS) return VK_NULL_HANDLE;
    }
    pending_.push_back({value, f, 0u});
    return f;
}

void VulkanBackend::WaitValue(uint64_t v) {
    if (!v || Completed() >= v) return;
    if (!timeline_ok_) {
        // Pin the target fence with a waiter refcount and drop fence_lock_ across vkWaitForFences
        // so the render thread's Submit() never stalls behind a game-thread wait.
        VkFence target_fence = VK_NULL_HANDLE;
        {
            std::lock_guard lock(fence_lock_);
            PollFences();
            if (fenced_ >= v) return;
            for (Pending& p : pending_) {
                if (p.value >= v) {
                    target_fence = p.fence;
                    ++p.waiters;
                    break;
                }
            }
        }
        if (target_fence != VK_NULL_HANDLE) {
            game::objlog::BumpRenderStat(game::objlog::RenderStat::VkWaitValBlocked);
            vk_perf::RecordWaitValueBlocked();
            vkWaitForFences(dev_, 1, &target_fence, VK_TRUE, UINT64_MAX);
            std::lock_guard lock(fence_lock_);
            for (Pending& p : pending_) {
                if (p.fence == target_fence) {
                    if (p.waiters > 0u) --p.waiters;
                    break;
                }
            }
            PollFences();
        }
        return;
    }
    VkSemaphoreWaitInfoKHR wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO_KHR};
    wi.semaphoreCount = 1;
    wi.pSemaphores = &timeline_;
    wi.pValues = &v;
    game::objlog::BumpRenderStat(game::objlog::RenderStat::VkWaitValBlocked);
    vk_perf::RecordWaitValueBlocked();
    wait_semaphores_(dev_, &wi, UINT64_MAX);
}

// the frame's garbage freed and its pools reset, once the GPU is past it
void VulkanBackend::ResetFrame(Frame& f) {
    WaitValue(f.value);
    for (Image& im : f.images) Destroy(im);
    for (Buffer& b : f.buffers) Destroy(b);
    f.images.clear();
    f.buffers.clear();
    constexpr size_t kMaxCachedFrameSets = 16384;
    if (f.total_sets >= kMaxCachedFrameSets) {
        vk_perf::RecordPoolReset();
        for (VkDescriptorPool p : f.pools) vkResetDescriptorPool(dev_, p, 0);
        f.pool_at = 0;
        f.sets.clear();
        for (auto& m : f.set_mru) m.set = VK_NULL_HANDLE;
        f.view_keys.clear();
        f.total_sets = 0;
    }
    f.used = 0;
    f.dummy_vc = {};
    f.has_last_vsc = false;
    f.has_last_dc = false;
    f.buf_cache.clear();
}

// present: the frame's last commands, waiting on the acquired image and signalling its present semaphore
void VulkanBackend::Submit(bool wait, bool present) {
    EndRender();
    Frame& f = CurrentFrame();
    vkEndCommandBuffer(f.cb);
    uint64_t signal = ++value_;
    // without the timeline only the present semaphore is signalled, and a fence tells when the GPU is past
    VkSemaphore signals[2] = {timeline_, VK_NULL_HANDLE};
    uint64_t values[2] = {signal, 0};
    uint32_t first = timeline_ok_ ? 0 : 1;
    VkTimelineSemaphoreSubmitInfoKHR ti{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO_KHR};
    ti.signalSemaphoreValueCount = present ? 2 : 1;
    ti.pSignalSemaphoreValues = values;
    uint64_t wait_value = 0;
    ti.waitSemaphoreValueCount = present ? 1 : 0;
    ti.pWaitSemaphoreValues = &wait_value;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO, timeline_ok_ ? &ti : nullptr};
    VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    if (present) {
        signals[1] = swap_done_[present_index_];
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &f.acquire;
        si.pWaitDstStageMask = &stage;
    }
    si.commandBufferCount = 1;
    si.pCommandBuffers = &f.cb;
    si.signalSemaphoreCount = (present ? 2 : 1) - first;
    si.pSignalSemaphores = signals + first;
    VkResult r;
    if (timeline_ok_) {
        r = vkQueueSubmit(queue_, 1, &si, VK_NULL_HANDLE);
    } else {
        std::lock_guard lock(fence_lock_);
        r = vkQueueSubmit(queue_, 1, &si, SubmitFence(signal));
    }
    if (r != VK_SUCCESS) {
        LOGE("vulkan: submit %llu%s failed (%d)", (unsigned long long)signal, present ? " (present)" : "", int(r));
        vkdrv::LogDriver("[ERROR] [SUBMIT] vkQueueSubmit %llu%s failed (VkResult=%d)",
                         (unsigned long long)signal, present ? " (present)" : "", int(r));
    }
    f.value = signal;
    if (wait) {
        if (!present) {
            vk_perf::RecordMidSubmit();
            car_mask_draws_.clear();
            car_mask_built_ = false;
        }
        ResetFrame(f);
        vkResetCommandPool(dev_, f.pool, 0);
        Begin();
    }
}

void VulkanBackend::SubmitSceneCb(Frame& f) {
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &f.cb;
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = &f.scene_done;
    VkResult r = vkQueueSubmit(queue_, 1, &si, VK_NULL_HANDLE);
    if (r != VK_SUCCESS) {
        LOGE("vulkan: scene submit failed (%d)", int(r));
        vkdrv::LogDriver("[ERROR] [SUBMIT] scene vkQueueSubmit failed (VkResult=%d)", int(r));
    }
}

void VulkanBackend::SubmitPresentCb(Frame& f, bool present) {
    const uint64_t signal = ++value_;
    VkSemaphore waits[2] = {f.scene_done, f.acquire};
    VkPipelineStageFlags wait_stages[2] = {
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_INPUT_BIT |
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT};
    uint64_t wait_vals[2] = {0, 0};

    VkSemaphore signals[2] = {timeline_, VK_NULL_HANDLE};
    uint64_t sig_vals[2] = {signal, 0};
    const uint32_t first = timeline_ok_ ? 0u : 1u;
    if (present) signals[1] = swap_done_[present_index_];

    VkTimelineSemaphoreSubmitInfoKHR ti{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO_KHR};
    ti.waitSemaphoreValueCount = present ? 2u : 1u;
    ti.pWaitSemaphoreValues = wait_vals;
    ti.signalSemaphoreValueCount = present ? 2u : 1u;
    ti.pSignalSemaphoreValues = sig_vals;

    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO, timeline_ok_ ? &ti : nullptr};
    si.waitSemaphoreCount = present ? 2u : 1u;
    si.pWaitSemaphores = waits;
    si.pWaitDstStageMask = wait_stages;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &f.present_cb;
    si.signalSemaphoreCount = (present ? 2u : 1u) - first;
    si.pSignalSemaphores = signals + first;

    VkResult r;
    if (timeline_ok_) {
        r = vkQueueSubmit(queue_, 1, &si, VK_NULL_HANDLE);
    } else {
        std::lock_guard lock(fence_lock_);
        r = vkQueueSubmit(queue_, 1, &si, SubmitFence(signal));
    }
    if (r != VK_SUCCESS) {
        LOGE("vulkan: present submit %llu%s failed (%d)", (unsigned long long)signal, present ? " (present)" : "",
             int(r));
        vkdrv::LogDriver("[ERROR] [SUBMIT] present vkQueueSubmit %llu%s failed (VkResult=%d)",
                         (unsigned long long)signal, present ? " (present)" : "", int(r));
    }
    f.value = signal;
}

void VulkanBackend::Transition(Image& im, VkImageLayout to) {
    if (im.layout == to) return;
    EndRender();
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    VkPipelineStageFlags src, dst;
    LayoutMasks(im.layout, src, b.srcAccessMask);
    LayoutMasks(to, dst, b.dstAccessMask);
    if (im.layout == VK_IMAGE_LAYOUT_UNDEFINED) src = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    b.oldLayout = im.layout;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = im.image;
    VkImageAspectFlags aspect = im.depth ? VK_IMAGE_ASPECT_DEPTH_BIT | (im.stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)
                                         : VK_IMAGE_ASPECT_COLOR_BIT;
    b.subresourceRange = {aspect, 0, im.levels, 0, im.layers};
    vkCmdPipelineBarrier(Cb(), src, dst, 0, 0, nullptr, 0, nullptr, 1, &b);
    im.layout = to;
    im.cb_render_seq = 0;
}

// a rendering over the whole of the attachments, which keep what they hold; the one under way carries on when it
// has the same ones
void VulkanBackend::BeginRender(Image* color, Image* depth, Image* resolve, bool dont_care_c) {
    if (batch_active_) FlushBatch();
    if (rendering_ && color == rend_color_ && depth == rend_depth_ && resolve == rend_resolve_) return;
    EndRender();
    if (color) Transition(*color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (resolve) Transition(*resolve, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (depth) Transition(*depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    // Emit attachment write->read/write barrier only if any attachment already rendered in this CB without transition.
    if ((color && color->cb_render_seq == render_seq_) ||
        (resolve && resolve->cb_render_seq == render_seq_) ||
        (depth && depth->cb_render_seq == render_seq_)) {
        VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mb.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                           VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        VkPipelineStageFlags st = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                  VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                  VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        vkCmdPipelineBarrier(Cb(), st, st, 0, 1, &mb, 0, nullptr, 0, nullptr);
    }
    if (color) color->cb_render_seq = render_seq_;
    if (resolve) resolve->cb_render_seq = render_seq_;
    if (depth) depth->cb_render_seq = render_seq_;
    rendering_ = true;
    rend_color_ = color;
    rend_depth_ = depth;
    rend_resolve_ = resolve;
    Image* any = color ? color : depth;
    const VkSampleCountFlagBits samples = any ? any->samples : VK_SAMPLE_COUNT_1_BIT;
    const bool has_resolve = (color != nullptr) && (resolve != nullptr) && (samples > VK_SAMPLE_COUNT_1_BIT);
    if (!dynamic_) {
        VkFormat cf = color ? color->fmt : VK_FORMAT_UNDEFINED, df = depth ? depth->fmt : VK_FORMAT_UNDEFINED;
        VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        bi.renderPass = Pass(cf, df, false, false, samples, has_resolve, dont_care_c);
        bi.framebuffer = Framebuffer(cf, df, color ? color->attach : VK_NULL_HANDLE,
                                     depth ? depth->attach : VK_NULL_HANDLE, any->w, any->h,
                                     has_resolve ? resolve->attach : VK_NULL_HANDLE, samples);
        bi.renderArea = {{0, 0}, {any->w, any->h}};
        vkCmdBeginRenderPass(Cb(), &bi, VK_SUBPASS_CONTENTS_INLINE);
        return;
    }
    VkRenderingAttachmentInfoKHR ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR};
    VkRenderingAttachmentInfoKHR da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR};
    VkRenderingInfoKHR ri{VK_STRUCTURE_TYPE_RENDERING_INFO_KHR};
    ri.renderArea = {{0, 0}, {any->w, any->h}};
    ri.layerCount = 1;
    if (color) {
        ca.imageView = color->attach;
        ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ca.loadOp = dont_care_c ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD;
        ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        if (has_resolve) {
            ca.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            ca.resolveImageView = resolve->attach;
            ca.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &ca;
    }
    if (depth) {
        da.imageView = depth->attach;
        da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        ri.pDepthAttachment = &da;
        if (depth->stencil) ri.pStencilAttachment = &da;
    }
    begin_rendering_(Cb(), &ri);
}

void VulkanBackend::BeginRenderClear(Image* color, Image* depth, bool clear_c, const float cc[4], bool clear_z, float z,
                                     bool clear_s, uint32_t stencil, Image* resolve) {
    EndRender();
    if (color) Transition(*color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (resolve) Transition(*resolve, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (depth) Transition(*depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    if ((color && color->cb_render_seq == render_seq_) ||
        (resolve && resolve->cb_render_seq == render_seq_) ||
        (depth && depth->cb_render_seq == render_seq_)) {
        VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mb.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                           VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        VkPipelineStageFlags st = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                  VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                  VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        vkCmdPipelineBarrier(Cb(), st, st, 0, 1, &mb, 0, nullptr, 0, nullptr);
    }
    if (color) color->cb_render_seq = render_seq_;
    if (resolve) resolve->cb_render_seq = render_seq_;
    if (depth) depth->cb_render_seq = render_seq_;
    rendering_ = true;
    rend_color_ = color;
    rend_depth_ = depth;
    rend_resolve_ = resolve;
    Image* any = color ? color : depth;
    const VkSampleCountFlagBits samples = any ? any->samples : VK_SAMPLE_COUNT_1_BIT;
    const bool has_resolve = (color != nullptr) && (resolve != nullptr) && (samples > VK_SAMPLE_COUNT_1_BIT);
    if (!dynamic_) {
        VkFormat cf = color ? color->fmt : VK_FORMAT_UNDEFINED;
        VkFormat df = depth ? depth->fmt : VK_FORMAT_UNDEFINED;
        const bool clear_ds = depth && clear_z && (!depth->stencil || clear_s);
        VkClearValue cvs[3] = {};
        uint32_t cv_count = 0;
        if (color) {
            if (clear_c) std::memcpy(cvs[cv_count].color.float32, cc, sizeof(float) * 4);
            ++cv_count;
            if (has_resolve) ++cv_count;
        }
        if (depth) {
            cvs[cv_count].depthStencil = {std::clamp(z, 0.0f, 1.0f), stencil & 0xFF};
            ++cv_count;
        }
        VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        bi.renderPass = Pass(cf, df, clear_c, clear_ds, samples, has_resolve);
        bi.framebuffer = Framebuffer(cf, df, color ? color->attach : VK_NULL_HANDLE,
                                     depth ? depth->attach : VK_NULL_HANDLE, any->w, any->h,
                                     has_resolve ? resolve->attach : VK_NULL_HANDLE, samples);
        bi.renderArea = {{0, 0}, {any->w, any->h}};
        bi.clearValueCount = cv_count;
        bi.pClearValues = cvs;
        vkCmdBeginRenderPass(Cb(), &bi, VK_SUBPASS_CONTENTS_INLINE);
        if (depth && !clear_ds && (clear_z || (clear_s && depth->stencil))) {
            VkClearAttachment ca{};
            ca.aspectMask = (clear_z ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) |
                            (clear_s && depth->stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
            ca.clearValue.depthStencil = {std::clamp(z, 0.0f, 1.0f), stencil & 0xFF};
            VkClearRect cr{{{0, 0}, {any->w, any->h}}, 0, 1};
            vkCmdClearAttachments(Cb(), 1, &ca, 1, &cr);
        }
        return;
    }
    VkRenderingAttachmentInfoKHR ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR};
    VkRenderingAttachmentInfoKHR da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR};
    VkRenderingAttachmentInfoKHR sa{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR};
    VkRenderingInfoKHR ri{VK_STRUCTURE_TYPE_RENDERING_INFO_KHR};
    ri.renderArea = {{0, 0}, {any->w, any->h}};
    ri.layerCount = 1;
    if (color) {
        ca.imageView = color->attach;
        ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ca.loadOp = clear_c ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        if (clear_c) std::memcpy(ca.clearValue.color.float32, cc, sizeof(float) * 4);
        if (has_resolve) {
            ca.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            ca.resolveImageView = resolve->attach;
            ca.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &ca;
    }
    if (depth) {
        da.imageView = depth->attach;
        da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        da.loadOp = clear_z ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        da.clearValue.depthStencil = {std::clamp(z, 0.0f, 1.0f), stencil & 0xFF};
        ri.pDepthAttachment = &da;
        if (depth->stencil) {
            sa = da;
            sa.loadOp = clear_s ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
            ri.pStencilAttachment = &sa;
        }
    }
    begin_rendering_(Cb(), &ri);
}

void VulkanBackend::FlushBatch() {
    if (!batch_active_ || !batch_verts_ || !batch_stride_) {
        batch_active_ = false;
        batch_verts_ = 0;
        return;
    }
    const VkPipeline pipe = batch_pipe_;
    const VkDescriptorSet set = batch_set_;
    const VkDeviceSize vc = batch_vc_, dc = batch_dc_;
    Image* rt_att = batch_rt_att_;
    Image* ds_att = batch_ds_att_;
    Image* rt_res = batch_rt_res_;
    const float vp_w = batch_vp_w_, vp_h = batch_vp_h_;
    const int32_t sc_x0 = batch_sc_x0_, sc_y0 = batch_sc_y0_, sc_x1 = batch_sc_x1_, sc_y1 = batch_sc_y1_;
    float bf[4];
    std::memcpy(bf, batch_bf_, sizeof(bf));
    const uint32_t stencil = batch_stencil_;
    const uint32_t stride = batch_stride_;
    const uint32_t verts = batch_verts_;
    batch_active_ = false;
    batch_verts_ = 0;

    Alloc vb = Upload(VkDeviceSize(verts) * stride, 16);
    if (!vb.cpu) return;
    std::memcpy(vb.cpu, batch_buf_.data(), size_t(verts) * stride);

    BeginRender(rt_att, ds_att, rt_res);
    BindPipeline(pipe);
    BindSet(set, vc, dc);
    SetViewport(0, 0, vp_w, vp_h);
    SetScissor(sc_x0, sc_y0, sc_x1, sc_y1);
    SetBlend(bf);
    SetStencil(stencil);
    cmd_vb_count_ = 1;
    cmd_vbufs_[0] = vb.buf;
    cmd_voffs_[0] = vb.off;
    vkCmdBindVertexBuffers(Cb(), 0, 1, &vb.buf, &vb.off);
    vkCmdDraw(Cb(), verts, 1, 0, 0);
    ++frame_draws_;
    frame_verts_ += verts;
}

void VulkanBackend::EndRender() {
    if (batch_active_) FlushBatch();
    if (!rendering_) return;
    if (dynamic_)
        end_rendering_(Cb());
    else
        vkCmdEndRenderPass(Cb());
    rendering_ = false;
    rend_color_ = rend_depth_ = rend_resolve_ = nullptr;
    cmd_pipe_ = VK_NULL_HANDLE;
    cmd_set_ = VK_NULL_HANDLE;
    cmd_vb_count_ = 0;
    cmd_ib_ = VK_NULL_HANDLE;
    has_vp_ = has_sc_ = has_blend_ = has_stencil_ = false;
}

// the layouts stay the attachment ones throughout, as with dynamic rendering: barriers outside do the transitions.
// pipelines only need a compatible pass, which load ops are not part of
VkRenderPass VulkanBackend::Pass(VkFormat color, VkFormat depth, bool clear_c, bool clear_ds,
                                 VkSampleCountFlagBits samples, bool has_resolve, bool dont_care_c) {
    const bool resolve = has_resolve && (color != VK_FORMAT_UNDEFINED) && (samples > VK_SAMPLE_COUNT_1_BIT);
    const uint64_t c_op = dont_care_c ? 2ull : (clear_c ? 1ull : 0ull);
    const uint64_t k[6] = {uint64_t(color), uint64_t(depth), c_op, uint64_t(clear_ds),
                           uint64_t(samples), uint64_t(resolve)};
    uint64_t key = Hash(k, sizeof(k));
    if (auto it = passes_.find(key); it != passes_.end()) return it->second;
    VkAttachmentDescription at[3] = {};
    VkAttachmentReference cr{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference rr{VK_ATTACHMENT_UNUSED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference dr{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sp{};
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    uint32_t n = 0;
    if (color != VK_FORMAT_UNDEFINED) {
        const VkAttachmentLoadOp color_load = dont_care_c ? VK_ATTACHMENT_LOAD_OP_DONT_CARE
                                                          : (clear_c ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD);
        at[n] = {0, color, samples, color_load,
                 VK_ATTACHMENT_STORE_OP_STORE, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        cr.attachment = n++;
        sp.colorAttachmentCount = 1;
        sp.pColorAttachments = &cr;
        if (resolve) {
            at[n] = {0, color, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                     VK_ATTACHMENT_STORE_OP_STORE, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
            rr.attachment = n++;
            sp.pResolveAttachments = &rr;
        }
    }
    if (depth != VK_FORMAT_UNDEFINED) {
        const bool has_s = HasStencil(depth);
        at[n] = {0, depth, samples, clear_ds ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD,
                 VK_ATTACHMENT_STORE_OP_STORE,
                 has_s ? (clear_ds ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD)
                       : VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                 has_s ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE,
                 VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        dr.attachment = n++;
        sp.pDepthStencilAttachment = &dr;
    }
    VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    ci.attachmentCount = n;
    ci.pAttachments = at;
    ci.subpassCount = 1;
    ci.pSubpasses = &sp;
    VkRenderPass rp = VK_NULL_HANDLE;
    if (vkCreateRenderPass(dev_, &ci, nullptr, &rp) != VK_SUCCESS) LOGE("vulkan: render pass failed");
    passes_[key] = rp;
    return rp;
}

VkFramebuffer VulkanBackend::Framebuffer(VkFormat color_fmt, VkFormat depth_fmt, VkImageView color, VkImageView depth,
                                         uint32_t w, uint32_t h, VkImageView resolve,
                                         VkSampleCountFlagBits samples) {
    const bool has_resolve = (color != VK_NULL_HANDLE) && (resolve != VK_NULL_HANDLE) && (samples > VK_SAMPLE_COUNT_1_BIT);
    const uint64_t k[6] = {uint64_t(color), uint64_t(depth), uint64_t(has_resolve ? resolve : VK_NULL_HANDLE),
                           uint64_t(samples), w, h};
    uint64_t key = Hash(k, sizeof(k));
    if (auto it = framebuffers_.find(key); it != framebuffers_.end()) return it->second.fb;
    VkImageView views[3];
    uint32_t n = 0;
    if (color) {
        views[n++] = color;
        if (has_resolve) views[n++] = resolve;
    }
    if (depth) views[n++] = depth;
    VkFramebufferCreateInfo ci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    ci.renderPass = Pass(color_fmt, depth_fmt, false, false, samples, has_resolve);
    ci.attachmentCount = n;
    ci.pAttachments = views;
    ci.width = w;
    ci.height = h;
    ci.layers = 1;
    VkFramebuffer fb = VK_NULL_HANDLE;
    if (vkCreateFramebuffer(dev_, &ci, nullptr, &fb) != VK_SUCCESS) LOGE("vulkan: framebuffer %ux%u failed", w, h);
    framebuffers_[key] = {color, depth, has_resolve ? resolve : VK_NULL_HANDLE, fb};
    return fb;
}

// a view's framebuffers go with it, once the GPU is past them
void VulkanBackend::DropFramebuffers(VkImageView v) {
    if (!v || framebuffers_.empty()) return;
    for (auto it = framebuffers_.begin(); it != framebuffers_.end();) {
        if (it->second.color == v || it->second.depth == v || it->second.resolve == v) {
            vkDestroyFramebuffer(dev_, it->second.fb, nullptr);
            it = framebuffers_.erase(it);
        } else {
            ++it;
        }
    }
}

// in the D3D convention, y down from the top: a negative height turns Vulkan's clip space the same way up
void VulkanBackend::SetViewport(float x, float y, float w, float h) {
    VkViewport vp{x, y + h, w, -h, 0, 1};
    if (has_vp_ && std::memcmp(&cmd_vp_, &vp, sizeof(vp)) == 0) return;
    cmd_vp_ = vp;
    has_vp_ = true;
    vkCmdSetViewport(Cb(), 0, 1, &vp);
}

void VulkanBackend::SetScissor(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    VkRect2D r{{std::max(x0, 0), std::max(y0, 0)}, {uint32_t(std::max(x1 - std::max(x0, 0), 0)), uint32_t(std::max(y1 - std::max(y0, 0), 0))}};
    if (has_sc_ && std::memcmp(&cmd_sc_, &r, sizeof(r)) == 0) return;
    cmd_sc_ = r;
    has_sc_ = true;
    vkCmdSetScissor(Cb(), 0, 1, &r);
}

void VulkanBackend::BindPipeline(VkPipeline pipe) {
    if (pipe == cmd_pipe_) return;
    cmd_pipe_ = pipe;
    vkCmdBindPipeline(Cb(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
}

void VulkanBackend::SetBlend(const float c[4]) {
    if (has_blend_ && std::memcmp(cmd_blend_, c, sizeof(cmd_blend_)) == 0) return;
    std::memcpy(cmd_blend_, c, sizeof(cmd_blend_));
    has_blend_ = true;
    vkCmdSetBlendConstants(Cb(), c);
}

void VulkanBackend::SetStencil(uint32_t ref) {
    if (has_stencil_ && cmd_stencil_ == ref) return;
    cmd_stencil_ = ref;
    has_stencil_ = true;
    vkCmdSetStencilReference(Cb(), VK_STENCIL_FACE_FRONT_AND_BACK, ref);
}

// the draw's descriptor set: the ring at b0 and b1 (offsets bound with it), the views and samplers; cached per frame
// and invalidated when a bound VkImageView is destroyed
VkDescriptorSet VulkanBackend::Set(const VkImageView views[4], const VkSampler samplers[4]) {
    if (last_set_ &&
        std::memcmp(last_set_views_, views, sizeof(VkImageView) * 4) == 0 &&
        std::memcmp(last_set_samplers_, samplers, sizeof(VkSampler) * 4) == 0) {
        return last_set_;
    }
    Frame& f = CurrentFrame();
    uint64_t key = Hash(views, sizeof(VkImageView) * 4, Hash(samplers, sizeof(VkSampler) * 4));
    const uint32_t set_slot = FastCacheIdx(key);
    if (f.set_mru[set_slot].set && f.set_mru[set_slot].key == key) {
        std::memcpy(last_set_views_, views, sizeof(VkImageView) * 4);
        std::memcpy(last_set_samplers_, samplers, sizeof(VkSampler) * 4);
        last_set_ = f.set_mru[set_slot].set;
        return last_set_;
    }
    if (auto it = f.sets.find(key); it != f.sets.end()) {
        f.set_mru[set_slot] = {key, it->second};
        std::memcpy(last_set_views_, views, sizeof(VkImageView) * 4);
        std::memcpy(last_set_samplers_, samplers, sizeof(VkSampler) * 4);
        last_set_ = it->second;
        return it->second;
    }
    VkDescriptorSet set = VK_NULL_HANDLE;
    for (;;) {
        if (f.pool_at == f.pools.size()) {
            VkDescriptorPoolSize sizes[3] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, kSetsPerPool * 2},
                                             {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kSetsPerPool * 4},
                                             {VK_DESCRIPTOR_TYPE_SAMPLER, kSetsPerPool * 4}};
            VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            pi.maxSets = kSetsPerPool;
            pi.poolSizeCount = 3;
            pi.pPoolSizes = sizes;
            VkDescriptorPool p = VK_NULL_HANDLE;
            if (vkCreateDescriptorPool(dev_, &pi, nullptr, &p) != VK_SUCCESS) return VK_NULL_HANDLE;
            f.pools.push_back(p);
        }
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = f.pools[f.pool_at];
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &set_layout_;
        if (vkAllocateDescriptorSets(dev_, &ai, &set) == VK_SUCCESS) break;
        f.pool_at++;
    }
    // Write all 10 bindings explicitly (descriptorCount = 1 each, matching CreateLayouts).
    // Avoids consecutive-binding overflow which breaks PowerVR Rogue and several Vulkan 1.1 mobile drivers.
    VkDescriptorBufferInfo bi{f.upload.buf, 0, kUboRange};
    VkDescriptorImageInfo ii[4], si[4];
    VkWriteDescriptorSet w[vkshader::kBindings];
    for (uint32_t i = 0; i < vkshader::kBindings; i++) {
        w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w[i].dstSet = set;
        w[i].dstBinding = i;
        w[i].descriptorCount = 1;
        if (i < 2) {
            w[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
            w[i].pBufferInfo = &bi;
        } else if (i < vkshader::kBindingSamplers) {
            uint32_t s = i - vkshader::kBindingTextures;
            ii[s] = {VK_NULL_HANDLE, views[s] ? views[s] : dummy_[0].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            w[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            w[i].pImageInfo = &ii[s];
        } else {
            uint32_t s = i - vkshader::kBindingSamplers;
            si[s] = {samplers[s] ? samplers[s] : point_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
            w[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
            w[i].pImageInfo = &si[s];
        }
    }
    vkUpdateDescriptorSets(dev_, vkshader::kBindings, w, 0, nullptr);
    f.sets[key] = set;
    f.set_mru[set_slot] = {key, set};
    ++f.total_sets;
    for (int i = 0; i < 4; i++) {
        if (!views[i]) continue;
        bool dup = false;
        for (int j = 0; j < i; ++j) {
            if (views[j] == views[i]) {
                dup = true;
                break;
            }
        }
        if (!dup) f.view_keys[views[i]].push_back(key);
    }
    std::memcpy(last_set_views_, views, sizeof(VkImageView) * 4);
    std::memcpy(last_set_samplers_, samplers, sizeof(VkSampler) * 4);
    last_set_ = set;
    return set;
}

void VulkanBackend::BindSet(VkDescriptorSet set, VkDeviceSize vc, VkDeviceSize dc) {
    if (set == cmd_set_ && vc == cmd_vc_off_ && dc == cmd_dc_off_) return;
    cmd_set_ = set;
    cmd_vc_off_ = vc;
    cmd_dc_off_ = dc;
    uint32_t offs[2] = {uint32_t(vc), uint32_t(dc)};
    vkCmdBindDescriptorSets(Cb(), VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set, 2, offs);
}

// ---- shaders and pipelines

VkShaderModule VulkanBackend::Module(const std::string& src, const char* entry, vkshader::Stage stage, uint64_t& hash) {
    uint64_t seed = Hash(entry, std::strlen(entry), stage == vkshader::Stage::Vertex ? 1 : 2);
    hash = Hash(src.data(), src.size(), seed);
    if (auto it = modules_.find(hash); it != modules_.end()) return it->second;
    std::vector<uint32_t> spirv;
    VkShaderModule m = VK_NULL_HANDLE;
    if (vkshader::Compile(src, entry, stage, hash, spirv)) {
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize = spirv.size() * 4;
        ci.pCode = spirv.data();
        if (vkCreateShaderModule(dev_, &ci, nullptr, &m) != VK_SUCCESS) m = VK_NULL_HANDLE;
    }
    modules_[hash] = m;
    return m;
}

// a full screen pass: the triangle from SV_VertexID, solid, no culling; depth set: writes depth only
// blend_mode: 0=replace, 1=premultiplied over, 2=straight SRC_ALPHA, 3=additive ONE+ONE
VkPipeline VulkanBackend::FullScreenPipeline(const char* hlsl, const char* ps_entry, VkFormat color, VkFormat depth,
                                             uint32_t blend_mode, uint8_t wmask, VkSampleCountFlagBits samples,
                                             bool has_resolve) {
    const uint64_t fflags = uint64_t(blend_mode & 0x3u) | (uint64_t(wmask & 0xFu) << 2) |
                            (has_resolve ? (1ull << 6) : 0ull) | (uint64_t(samples) << 8) |
                            (uint64_t(depth) << 16) | (uint64_t(color) << 32);
    uint64_t key = Hash(hlsl, std::strlen(hlsl), fflags);
    key = Hash(ps_entry, std::strlen(ps_entry), key);
    if (auto it = pipelines_.find(key); it != pipelines_.end()) return it->second;
    uint64_t hv, hp;
    VkShaderModule vs = Module(hlsl, "vs", vkshader::Stage::Vertex, hv);
    VkShaderModule ps = Module(hlsl, ps_entry, vkshader::Stage::Pixel, hp);
    VkPipeline pipe = VK_NULL_HANDLE;
    if (vs && ps) {
        VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
        st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        st[0].module = vs;
        st[0].pName = "main";
        st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        st[1].module = ps;
        st[1].pName = "main";
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.lineWidth = 1;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = samples;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = ds.depthWriteEnable = (color == VK_FORMAT_UNDEFINED) && (depth != VK_FORMAT_UNDEFINED);
        ds.depthCompareOp = VK_COMPARE_OP_ALWAYS;
        VkPipelineColorBlendAttachmentState ba{};
        ba.colorWriteMask = wmask & 0xF;
        if (blend_mode != 0u) {
            ba.blendEnable = VK_TRUE;
            ba.srcColorBlendFactor = (blend_mode == 2u) ? VK_BLEND_FACTOR_SRC_ALPHA : VK_BLEND_FACTOR_ONE;
            ba.dstColorBlendFactor = (blend_mode == 3u) ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
            ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = color != VK_FORMAT_UNDEFINED ? 1 : 0;
        cb.pAttachments = &ba;
        VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 2;
        dy.pDynamicStates = dyn;
        VkPipelineRenderingCreateInfoKHR rinfo{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR};
        rinfo.colorAttachmentCount = cb.attachmentCount;
        rinfo.pColorAttachmentFormats = &color;
        rinfo.depthAttachmentFormat = depth;
        rinfo.stencilAttachmentFormat = HasStencil(depth) ? depth : VK_FORMAT_UNDEFINED;
        VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, dynamic_ ? &rinfo : nullptr};
        if (!dynamic_) pi.renderPass = Pass(color, depth, false, false, samples, has_resolve);
        pi.stageCount = 2;
        pi.pStages = st;
        pi.pVertexInputState = &vi;
        pi.pInputAssemblyState = &ia;
        pi.pViewportState = &vp;
        pi.pRasterizationState = &rs;
        pi.pMultisampleState = &ms;
        pi.pDepthStencilState = &ds;
        pi.pColorBlendState = &cb;
        pi.pDynamicState = &dy;
        pi.layout = layout_;
        {
            std::lock_guard<std::mutex> lk(pso_cache_lock_);
            if (vkCreateGraphicsPipelines(dev_, cache_, 1, &pi, nullptr, &pipe) != VK_SUCCESS) pipe = VK_NULL_HANDLE;
            else if (pipe != VK_NULL_HANDLE) {
                ++pipelines_created_;
                last_pipe_frame_ = presents_;
            }
        }
    }
    pipelines_[key] = pipe;
    return pipe;
}

VkPipeline VulkanBackend::OverlayPipeline(bool sdf, VkFormat color) {
    if (overlay_pipe_fmt_ == color) {
        VkPipeline cached = sdf ? overlay_sdf_pipe_ : overlay_tex_pipe_;
        if (cached != VK_NULL_HANDLE) return cached;
    } else {
        overlay_tex_pipe_ = VK_NULL_HANDLE;
        overlay_sdf_pipe_ = VK_NULL_HANDLE;
        overlay_pipe_fmt_ = color;
    }
    const char* hlsl = sdf ? kOverlaySdfHlsl : kOverlayTexHlsl;
    uint64_t key = Hash(hlsl, std::strlen(hlsl), (uint64_t(color) << 32) | (sdf ? 0x201u : 0x101u));
    if (auto it = pipelines_.find(key); it != pipelines_.end()) {
        if (sdf) overlay_sdf_pipe_ = it->second;
        else overlay_tex_pipe_ = it->second;
        return it->second;
    }
    uint64_t hv, hp;
    VkShaderModule vs = Module(hlsl, "vs", vkshader::Stage::Vertex, hv);
    VkShaderModule ps = Module(hlsl, "psmain", vkshader::Stage::Pixel, hp);
    VkPipeline pipe = VK_NULL_HANDLE;
    if (vs && ps) {
        VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
        st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        st[0].module = vs;
        st[0].pName = "main";
        st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        st[1].module = ps;
        st[1].pName = "main";

        VkVertexInputBindingDescription vb{};
        vb.binding = 0;
        vb.stride = sdf ? sizeof(OverlaySdfVert) : sizeof(OverlayTexVert);
        vb.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

        VkVertexInputAttributeDescription va[6]{};
        uint32_t na = 0;
        if (!sdf) {
            va[0] = {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(OverlayTexVert, x)};
            va[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(OverlayTexVert, u)};
            va[2] = {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(OverlayTexVert, r)};
            na = 3;
        } else {
            va[0] = {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(OverlaySdfVert, x)};
            va[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(OverlaySdfVert, lx)};
            va[2] = {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(OverlaySdfVert, r)};
            va[3] = {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(OverlaySdfVert, gw)};
            va[4] = {4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(OverlaySdfVert, br)};
            va[5] = {5, 0, VK_FORMAT_R32_SFLOAT, offsetof(OverlaySdfVert, mode)};
            na = 6;
        }
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &vb;
        vi.vertexAttributeDescriptionCount = na;
        vi.pVertexAttributeDescriptions = va;

        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.lineWidth = 1;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        VkPipelineColorBlendAttachmentState ba{};
        ba.colorWriteMask = 0xF;
        ba.blendEnable = VK_TRUE;
        ba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &ba;
        VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 2;
        dy.pDynamicStates = dyn;
        VkPipelineRenderingCreateInfoKHR rinfo{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR};
        rinfo.colorAttachmentCount = 1;
        rinfo.pColorAttachmentFormats = &color;
        VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, dynamic_ ? &rinfo : nullptr};
        if (!dynamic_) pi.renderPass = Pass(color, VK_FORMAT_UNDEFINED);
        pi.stageCount = 2;
        pi.pStages = st;
        pi.pVertexInputState = &vi;
        pi.pInputAssemblyState = &ia;
        pi.pViewportState = &vp;
        pi.pRasterizationState = &rs;
        pi.pMultisampleState = &ms;
        pi.pDepthStencilState = &ds;
        pi.pColorBlendState = &cb;
        pi.pDynamicState = &dy;
        pi.layout = layout_;
        {
            std::lock_guard<std::mutex> lk(pso_cache_lock_);
            if (vkCreateGraphicsPipelines(dev_, cache_, 1, &pi, nullptr, &pipe) != VK_SUCCESS) pipe = VK_NULL_HANDLE;
            else if (pipe != VK_NULL_HANDLE) {
                ++pipelines_created_;
                last_pipe_frame_ = presents_;
            }
        }
    }
    pipelines_[key] = pipe;
    if (sdf) overlay_sdf_pipe_ = pipe;
    else overlay_tex_pipe_ = pipe;
    return pipe;
}

VkPipeline VulkanBackend::CompileGraphicsPipeline(const PsoKey& k, VkShaderModule vs, VkShaderModule ps) {
    VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                             {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    st[0].module = vs;
    st[0].pName = "main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[1].module = ps;
    st[1].pName = "main";
    VkVertexInputBindingDescription vb[16];
    VkVertexInputAttributeDescription va[16];
    uint32_t na = 0;
    for (uint32_t i = 0; i < k.buffers; i++) vb[i] = {i, k.strides[i], VK_VERTEX_INPUT_RATE_VERTEX};
    for (uint32_t r = 0; r < 16; r++) {
        if (!((k.regs >> r) & 1)) continue;
        uint32_t e = k.elements[r];
        VkFormat vf = VertexFormat(e & 0xFF);
        if (vf == VK_FORMAT_B8G8R8A8_UNORM && !vb_bgra_ok_) vf = VK_FORMAT_R8G8B8A8_UNORM;
        va[na++] = {r, (e >> 8) & 0xFF, vf, e >> 16};
    }
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount = k.buffers;
    vi.pVertexBindingDescriptions = vb;
    vi.vertexAttributeDescriptionCount = na;
    vi.pVertexAttributeDescriptions = va;
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    Topology topo = Topology(k.topo & 0xF);
    bool strip = k.topo >> 4;
    ia.topology = topo == Topology::Points ? VK_PRIMITIVE_TOPOLOGY_POINT_LIST
                  : topo == Topology::Lines ? (strip ? VK_PRIMITIVE_TOPOLOGY_LINE_STRIP : VK_PRIMITIVE_TOPOLOGY_LINE_LIST)
                                            : (strip ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    constexpr uint32_t kFillWireframe = 0x1B01;
    rs.polygonMode = k.fill == kFillWireframe && feats_.fillModeNonSolid ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
    rs.cullMode = k.cull ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
    rs.frontFace = k.ccw ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
    rs.depthBiasEnable = k.zbias != 0 || k.zslope != 0;
    rs.depthBiasConstantFactor = float(k.zbias);
    rs.depthBiasSlopeFactor = k.zslope;
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    const VkSampleCountFlagBits samples = VkSampleCountFlagBits(k.samples ? k.samples : VK_SAMPLE_COUNT_1_BIT);
    ms.rasterizationSamples = samples;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = k.zen;
    ds.depthWriteEnable = k.zwrite;
    ds.depthCompareOp = Cmp(k.zfunc);
    ds.stencilTestEnable = k.sten;
    VkStencilOpState so{StencilOp(k.sfail), StencilOp(k.spass), StencilOp(k.szfail), Cmp(k.sfunc), k.smask, k.swmask, 0};
    ds.front = ds.back = so;
    VkPipelineColorBlendAttachmentState ba{};
    ba.blendEnable = k.blend;
    ba.srcColorBlendFactor = Blend(k.src, false);
    ba.dstColorBlendFactor = Blend(k.dst, false);
    ba.colorBlendOp = BlendOp(k.op);
    ba.srcAlphaBlendFactor = Blend(k.src, true);
    ba.dstAlphaBlendFactor = Blend(k.dst, true);
    ba.alphaBlendOp = BlendOp(k.op);
    ba.colorWriteMask = k.wmask;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = k.has_rt ? 1 : 0;
    cb.pAttachments = &ba;
    VkDynamicState dyn[4] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS,
                             VK_DYNAMIC_STATE_STENCIL_REFERENCE};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 4;
    dy.pDynamicStates = dyn;
    VkFormat color = VkFormat(k.rtfmt);
    VkPipelineRenderingCreateInfoKHR rinfo{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR};
    rinfo.colorAttachmentCount = cb.attachmentCount;
    rinfo.pColorAttachmentFormats = &color;
    rinfo.depthAttachmentFormat = k.has_ds ? depth_fmt_ : VK_FORMAT_UNDEFINED;
    rinfo.stencilAttachmentFormat = k.has_ds && HasStencil(depth_fmt_) ? depth_fmt_ : VK_FORMAT_UNDEFINED;
    VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, dynamic_ ? &rinfo : nullptr};
    if (!dynamic_) pi.renderPass = Pass(k.has_rt ? color : VK_FORMAT_UNDEFINED,
                                        k.has_ds ? depth_fmt_ : VK_FORMAT_UNDEFINED, false, false,
                                        samples, k.has_resolve != 0);
    pi.stageCount = 2;
    pi.pStages = st;
    pi.pVertexInputState = &vi;
    pi.pInputAssemblyState = &ia;
    pi.pViewportState = &vp;
    pi.pRasterizationState = &rs;
    pi.pMultisampleState = &ms;
    pi.pDepthStencilState = &ds;
    pi.pColorBlendState = &cb;
    pi.pDynamicState = &dy;
    pi.layout = layout_;
    VkPipeline pipe = VK_NULL_HANDLE;
    std::lock_guard<std::mutex> lk(pso_cache_lock_);
    if (vkCreateGraphicsPipelines(dev_, cache_, 1, &pi, nullptr, &pipe) != VK_SUCCESS) {
        LOGE("vulkan: pipeline creation failed");
        return VK_NULL_HANDLE;
    }
    return pipe;
}

VkPipeline VulkanBackend::EnsurePipeline(const PsoKey& k, VkShaderModule vs, VkShaderModule ps, bool record) {
    uint64_t h = Hash(&k, sizeof(k));
    if (mru_pso_pipe_ != VK_NULL_HANDLE && mru_pso_hash_ == h) {
        ++perf_pso_hits_;
        return mru_pso_pipe_;
    }
    if (auto it = pipelines_.find(h); it != pipelines_.end()) {
        mru_pso_hash_ = h;
        mru_pso_pipe_ = it->second;
        return it->second;
    }
    VkPipeline pipe = CompileGraphicsPipeline(k, vs, ps);
    if (pipe != VK_NULL_HANDLE) {
        std::lock_guard<std::mutex> lk(pso_cache_lock_);
        ++pipelines_created_;
        if (record) {
            last_pipe_frame_ = presents_;
            if (pso_records_.size() < 8192u && pso_record_hashes_.insert(h).second) {
                pso_records_.push_back(k);
            }
        }
    }
    pipelines_[h] = pipe;
    mru_pso_hash_ = h;
    mru_pso_pipe_ = pipe;
    return pipe;
}

VkSampler VulkanBackend::Sampler(const VkSamplerCreateInfo& ci) {
    uint64_t key = Hash(&ci.magFilter, sizeof(VkSamplerCreateInfo) - offsetof(VkSamplerCreateInfo, magFilter));
    if (auto it = samplers_.find(key); it != samplers_.end()) return it->second;
    VkSampler s = VK_NULL_HANDLE;
    vkCreateSampler(dev_, &ci, nullptr, &s);
    samplers_[key] = s;
    return s;
}

// fixed border colours only: the console's nearest
VkBorderColor Border(uint32_t argb) {
    if ((argb >> 24) < 128) return VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    uint32_t sum = ((argb >> 16) & 255) + ((argb >> 8) & 255) + (argb & 255);
    return sum >= 384 ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
}

VkSampler VulkanBackend::StageSampler(const State& s, int i, const DrawTextures& stages, bool clamp, bool fixed) {
    const auto& t = s.tss[size_t(i)];
    // Keep wrapping on texture stages with a texture matrix or texgen (XboxXBERecomp 6c63e71).
    if (fixed && ((t[kTssTexCoordIndex] >> 16 & 7) || (t[kTssTextureTransformFlags] & 7))) clamp = false;
    const uint32_t extra_mips = stages.city_mips && t[kTssMipFilter] && stages.levels[i] > 1 &&
        stages.info[i].kind == kTex2D && !stages.rt[i] && !stages.info[i].shadow && !stages.info[i].rect
        ? std::min(stages.city_mips, stages.levels[i] - 1) : 0u;
    const uint32_t user_aniso = extra_mips ? 1u : app::Get().aniso;
    const uint32_t shadow_func = stages.info[i].shadow ? CmpIndex(s.rs[kRsShadowFunc]) : 0u;
    const bool filterable = stages.fmt[i] != VK_FORMAT_R32_SFLOAT || r32f_linear_;
    const uint32_t flags = (clamp ? 1u : 0u) | (filterable ? 2u : 0u) | (stages.rt[i] ? 4u : 0u) |
                           (stages.info[i].shadow ? 8u : 0u) | (stages.info[i].rect ? 16u : 0u) |
                           (uint32_t(stages.info[i].kind & 3u) << 5) | (shadow_func << 8) | (extra_mips << 12);
    const uint32_t sk[12] = {
        t[kTssMagFilter], t[kTssMinFilter], t[kTssMipFilter], t[kTssMaxAnisotropy],
        t[kTssAddressU], t[kTssAddressV], t[kTssAddressW], t[kTssMipLodBias],
        t[kTssMaxMipLevel], t[kTssBorderColor], stages.levels[i], (user_aniso << 16) | flags,
    };
    const uint64_t skey = Hash(sk, sizeof(sk));
    const uint32_t sslot = FastCacheIdx(skey);
    if (sampler_mru_[sslot].sampler && sampler_mru_[sslot].key == skey) {
        return sampler_mru_[sslot].sampler;
    }
    if (auto it = stage_samplers_.find(skey); it != stage_samplers_.end()) {
        sampler_mru_[sslot] = {skey, it->second};
        return it->second;
    }

    VkSamplerCreateInfo sd{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    uint32_t mag = t[kTssMagFilter], min = t[kTssMinFilter], mip = t[kTssMipFilter];
    auto lin = [](uint32_t f) { return f >= kTexfLinear; };
    sd.minFilter = lin(min) && filterable ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sd.magFilter = lin(mag) && filterable ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sd.mipmapMode = mip == kTexfLinear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;

    // Accurate Anisotropic Filtering:
    // Only apply AF to filterable mipped 2D world textures (never UI rects, RTs, cubemaps, or shadow maps).
    // Keep the title's mip filter at <=4x AF so Mali/mid-range TBDR GPUs don't pay a 2x trilinear penalty;
    // force full trilinear AF at >=8x quality settings.
    const bool mipped = mip && stages.levels[i] > 1;
    const bool eligible_af = (stages.info[i].kind == kTex2D) && !stages.rt[i] &&
                             !stages.info[i].shadow && !stages.info[i].rect && filterable && mipped;
    uint32_t an = 1;
    if (!extra_mips && eligible_af && user_aniso > 1 && lin(min)) {
        an = user_aniso;
        sd.minFilter = VK_FILTER_LINEAR;
        sd.magFilter = VK_FILTER_LINEAR;
        if (user_aniso >= 8u) sd.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    } else if (!extra_mips && eligible_af && user_aniso > 0 && (min == kTexfAnisotropic || mag == kTexfAnisotropic)) {
        an = std::max<uint32_t>(t[kTssMaxAnisotropy], 1);
    }
    if (an > 1 && feats_.samplerAnisotropy) {
        sd.anisotropyEnable = VK_TRUE;
        sd.maxAnisotropy = std::min(float(an), props_.limits.maxSamplerAnisotropy);
    } else {
        sd.anisotropyEnable = VK_FALSE;
        sd.maxAnisotropy = 1.0f;
    }

    uint32_t u = t[kTssAddressU], v = t[kTssAddressV];
    sd.addressModeU = Address(clamp && u == kTaddressWrap ? kTaddressClamp : u);
    sd.addressModeV = Address(clamp && v == kTaddressWrap ? kTaddressClamp : v);
    sd.addressModeW = Address(t[kTssAddressW]);
    const float limit = props_.limits.maxSamplerLodBias;
    float bias = mipped ? std::clamp(Bits(t[kTssMipLodBias]), -limit, limit) : 0.0f;
    if (sd.anisotropyEnable) bias = std::clamp(bias, -0.5f, 0.5f);
    sd.mipLodBias = std::clamp(bias + float(extra_mips), -limit, limit);
    sd.minLod = std::min(float(t[kTssMaxMipLevel]), float(stages.levels[i] - 1));
    sd.maxLod = mip ? VK_LOD_CLAMP_NONE : sd.minLod;
    sd.borderColor = Border(t[kTssBorderColor]);
    if (stages.info[i].shadow) {
        // the console tests texel OP r, Vulkan r OP texel
        static const uint8_t swap[8] = {0, 4, 2, 6, 1, 5, 3, 7};
        bool linear = (lin(min) || lin(mag)) && depth_linear_;
        sd.minFilter = sd.magFilter = linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        sd.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sd.compareEnable = VK_TRUE;
        sd.compareOp = VkCompareOp(swap[shadow_func]);
        sd.anisotropyEnable = VK_FALSE;
        sd.maxAnisotropy = 1.0f;
        sd.mipLodBias = 0.0f;
    }
    VkSampler res = Sampler(sd);
    if (stage_samplers_.size() < 16384) stage_samplers_[skey] = res;
    sampler_mru_[sslot] = {skey, res};
    return res;
}

// ---- targets

Target* VulkanBackend::FindTarget(const Surface& s, bool depth) {
    if (!s.header) return nullptr;
    uint32_t data = mem::VirtualFromPhysical(s.data), gw, gh;
    SurfaceSize(s, gw, gh);
    auto it = targets_.find(TargetMapKey(data, depth));
    if (it == targets_.end() || it->second.gw != gw || it->second.gh != gh) return nullptr;
    return &it->second;
}

void VulkanBackend::ReleaseTarget(std::unordered_map<uint64_t, Target>::iterator it) {
    if (native_ui_owner_ == &it->second) ResumeScene(it->second, true);
    if (draw_rt_ == &it->second) draw_rt_ = nullptr;
    if (draw_ds_ == &it->second) draw_ds_ = nullptr;
    if (scene_rt_ == &it->second) scene_rt_ = nullptr;
    if (scene_ds_ == &it->second) scene_ds_ = nullptr;
    if (it->second.depth && it->second.data == hiz_ds_data_) {
        hiz_.Invalidate();
        hiz_ds_data_ = 0;
    }
    Retire(it->second.img);
    Retire(it->second.msaa);
    Retire(it->second.fb);
    targets_.erase(it);
}

Target* VulkanBackend::EnsureTarget(const Surface& s, bool depth) {
    if (!s.header) return nullptr;
    uint32_t data = mem::VirtualFromPhysical(s.data), gw, gh;
    SurfaceSize(s, gw, gh);
    uint64_t key = TargetMapKey(data, depth);
    auto it = targets_.find(key);
    if (it != targets_.end() && it->second.gw == gw && it->second.gh == gh) return &it->second;
    if (it != targets_.end()) ReleaseTarget(it);
    Target t;
    t.depth = depth;
    t.gw = gw;
    t.gh = gh;
    // Scale main-scene targets at full user Render Scale while capping smaller offscreen effect targets
    // (360x240 bloom/glow RGBA16F, 256x256 reflection cubemaps) at 1.0x guest res so 100% scale stays fast on mobile GPUs.
    const bool full_scene_rt = (gw >= guest_w_ && gh >= guest_h_);
    const float target_scale = full_scene_rt ? scale_ : std::min(scale_, 1.0f);
    t.w = std::max(1u, uint32_t(std::lround(gw * target_scale)));
    t.h = std::max(1u, uint32_t(std::lround(gh * target_scale)));
    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                              (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
    if (!CreateImage(t.img, depth ? depth_fmt_ : color_fmt_, t.w, t.h, 1, 1, 1, usage, VK_IMAGE_VIEW_TYPE_2D)) {
        LOGE("vulkan: no %ux%u target", t.w, t.h);
        return nullptr;
    }
    // a new target starts cleared
    Transition(t.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    if (depth) {
        VkClearDepthStencilValue one{1, 0};
        VkImageSubresourceRange r{VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT | (t.img.stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)), 0, 1, 0, 1};
        vkCmdClearDepthStencilImage(Cb(), t.img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &one, 1, &r);
    } else {
        VkClearColorValue black{};
        VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(Cb(), t.img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &r);
    }
    // Companion hardware MSAA 2x/4x attachment for full-size 3D scene color & depth targets
    if (msaa_samples_ > VK_SAMPLE_COUNT_1_BIT && gw >= guest_w_ && gh >= guest_h_) {
        VkImageUsageFlags ms_usage = depth
            ? (VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
               ((depth_msaa_sample_caps_ & msaa_samples_) ? VK_IMAGE_USAGE_SAMPLED_BIT : 0u))
            : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (CreateImage(t.msaa, depth ? depth_fmt_ : color_fmt_, t.w, t.h, 1, 1, 1, ms_usage,
                        VK_IMAGE_VIEW_TYPE_2D, false, msaa_samples_)) {
            const float zero[4] = {0, 0, 0, 0};
            if (depth) {
                BeginRenderClear(nullptr, &t.msaa, false, zero, true, 1.0f, t.msaa.stencil, 0u, nullptr);
            } else {
                BeginRenderClear(&t.msaa, nullptr, true, zero, false, 1.0f, false, 0u, &t.img);
            }
            EndRender();
        }
    }
    t.data = data;
    t.bytes = depth ? gw * gh * 4 : GuestPitch(gw) * gh;
    t.epoch = DirtyEpoch(data);
    t.sig = MemSig(data, t.bytes);
    Target& ref = targets_[key];
    ref = std::move(t);
    return &ref;
}

// Xbox signed blend ops (D3DBLENDOP_REVSUBTRACTSIGNED / ADDSIGNED) accumulate signed values across passes
// (e.g. volumetric headlight front/back face cancellation). UNORM targets clamp negative intermediates to 0,
// so promote the colour target to RGBA16F on first signed blend while preserving its current pixels.
void VulkanBackend::UpgradeTargetSigned(Target& t) {
    if (native_ui_owner_ == &t) ResumeScene(t, false);
    constexpr VkFormat kSignedFmt = VK_FORMAT_R16G16B16A16_SFLOAT;
    if (t.depth || t.img.fmt == kSignedFmt) return;
    if (!signed_sfloat_checked_) {
        signed_sfloat_checked_ = true;
        VkFormatProperties fp{};
        vkGetPhysicalDeviceFormatProperties(pd_, kSignedFmt, &fp);
        constexpr VkFormatFeatureFlags kNeed =
            VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT |
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        signed_sfloat_ok_ = (fp.optimalTilingFeatures & kNeed) == kNeed;
    }
    if (!signed_sfloat_ok_) return;

    Image fresh;
    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                              VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (!CreateImage(fresh, kSignedFmt, t.w, t.h, 1, 1, 1, usage, VK_IMAGE_VIEW_TYPE_2D)) return;
    if (t.drawn) {
        float uv[4] = {0, 0, 1, 1};
        Blit(fresh, {{0, 0}, {t.w, t.h}}, t.img, uv, {.alpha = true});
    } else {
        Transition(fresh, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkClearColorValue zero{};
        VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(Cb(), fresh.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &r);
    }
    EndRender();
    Retire(t.img);
    Retire(t.msaa);
    Retire(t.fb);
    t.img = std::move(fresh);
    if (msaa_samples_ > VK_SAMPLE_COUNT_1_BIT && t.gw >= guest_w_ && t.gh >= guest_h_) {
        if (CreateImage(t.msaa, kSignedFmt, t.w, t.h, 1, 1, 1, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                        VK_IMAGE_VIEW_TYPE_2D, false, msaa_samples_)) {
            const float zero[4] = {0, 0, 0, 0};
            if (t.drawn) {
                float c[8] = {0, 0, 1, 1, 0, 1, 1, 1};
                Alloc cb = Constants(c, sizeof(c));
                VkPipeline pipe = FullScreenPipeline(kBlitHlsl, "psmain", kSignedFmt, VK_FORMAT_UNDEFINED, 0u, 0xF,
                                                     msaa_samples_, false);
                if (pipe) {
                    Transition(t.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                    Transition(lut_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                    const VkImageView views[4] = {t.img.view, lut_.view, VK_NULL_HANDLE, VK_NULL_HANDLE};
                    const VkSampler samplers[4] = {linear_, point_, point_, point_};
                    VkDescriptorSet set = Set(views, samplers);
                    BeginRender(&t.msaa, nullptr);
                    BindPipeline(pipe);
                    BindSet(set, cb.off, cb.off);
                    SetViewport(0, 0, float(t.w), float(t.h));
                    SetScissor(0, 0, int32_t(t.w), int32_t(t.h));
                    vkCmdDraw(Cb(), 3, 1, 0, 0);
                } else {
                    BeginRenderClear(&t.msaa, nullptr, true, zero, false, 1.0f, false, 0u, nullptr);
                }
            } else {
                BeginRenderClear(&t.msaa, nullptr, true, zero, false, 1.0f, false, 0u, nullptr);
            }
            EndRender();
        }
    }
    LOGR("[OK] vulkan: upgraded target 0x%08X (%ux%u) to RGBA16F for signed blend ops", t.data, t.gw, t.gh);
}

// BGRA pixels into a new w x h image, left readable (respects hardware copy alignments & RGBA8 fallback on PowerVR)
bool VulkanBackend::PixelImage(Image& im, const std::vector<uint8_t>& px, uint32_t pitch, uint32_t w, uint32_t h) {
    if (!CreateImage(im, color_fmt_, w, h, 1, 1, 1, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                     VK_IMAGE_VIEW_TYPE_2D))
        return false;
    const uint32_t row_bytes = w * 4u;
    const uint32_t row_align = uint32_t(std::max<VkDeviceSize>(4, tex_row_pitch_align_));
    const uint32_t dst_pitch = ((row_bytes + row_align - 1u) / row_align) * row_align;
    Alloc a = Upload(VkDeviceSize(dst_pitch) * h, tex_copy_align_);
    if (!a.cpu) return false;
    for (uint32_t y = 0; y < h; y++) {
        uint8_t* dst = a.cpu + size_t(y) * dst_pitch;
        CopyPixelsBgraOrSwap(dst, &px[size_t(y) * pitch], w, swap_bgra_to_rgba_);
        if (dst_pitch > row_bytes) std::memset(dst + row_bytes, 0, dst_pitch - row_bytes);
    }
    Transition(im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    const uint32_t buf_row_len = (dst_pitch != row_bytes) ? (dst_pitch / 4u) : 0u;
    VkBufferImageCopy c{a.off, buf_row_len, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {w, h, 1}};
    vkCmdCopyBufferToImage(Cb(), a.buf, im.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    Transition(im, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    return true;
}

// CPU pixels of a colour surface into its target, scaled; after a Sync only the changed ones, over the picture
void VulkanBackend::UploadTarget(Target& t, const Surface& s) {
    TextureDesc d;
    if (!DescribeSurface(s, d) && !Describe(s.header, d)) return;
    if (Format(d.format).depth) return;
    std::vector<uint8_t> px;
    uint32_t pitch;
    bool over = !t.drawn && d.width == t.gw && d.height == t.gh && t.read.size() == size_t(t.gw) * t.gh * 4;
    if (over) {
        pitch = t.gw * 4;
        px = LatchCpuChanges(t);
    } else {
        DecodeLevel(d, 0, 0, static_cast<const uint8_t*>(kernel::HostPtr(d.data)), nullptr, px, pitch);
    }
    Image tex;
    if (!PixelImage(tex, px, pitch, d.width, d.height)) return;
    float uv[4] = {0, 0, 1, 1};
    Blit(t.img, {{0, 0}, {t.w, t.h}}, tex, uv, {.alpha = true, .over = over});
    Retire(tex);
    t.epoch = DirtyEpoch(t.data);
    t.sig = MemSig(t.data, t.bytes);
}

// src over the rect of dst through the blit shader: its constants first, then the rendering
bool VulkanBackend::Blit(Image& dst, const VkRect2D& to, Image& src, const float uvrect[4], const BlitOptions& o,
                         Image* multisample) {
    float c[8] = {uvrect[0], uvrect[1], uvrect[2], uvrect[3], o.gamma ? 1.0f : 0.0f, o.alpha ? 1.0f : 0.0f,
                  float(o.taps), o.mul};
    Alloc cb = Constants(c, sizeof(c));
    VkPipeline pipe = FullScreenPipeline(kBlitHlsl, "psmain", dst.fmt, VK_FORMAT_UNDEFINED, o.over ? 1u : 0u,
                                         0xF, multisample ? multisample->samples : VK_SAMPLE_COUNT_1_BIT,
                                         multisample != nullptr);
    if (!pipe) return false;
    Transition(src, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    Transition(lut_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    const VkImageView views[4] = {src.view, lut_.view, VK_NULL_HANDLE, VK_NULL_HANDLE};
    const VkSampler samplers[4] = {linear_, point_, point_, point_};
    VkDescriptorSet set = Set(views, samplers);
    const bool full_overwrite =
        !o.over && to.offset.x == 0 && to.offset.y == 0 && to.extent.width == dst.w && to.extent.height == dst.h;
    BeginRender(multisample ? multisample : &dst, nullptr, multisample ? &dst : nullptr, full_overwrite);
    BindPipeline(pipe);
    BindSet(set, cb.off, cb.off);
    SetViewport(float(to.offset.x), float(to.offset.y), float(to.extent.width), float(to.extent.height));
    SetScissor(0, 0, int32_t(dst.w), int32_t(dst.h));
    vkCmdDraw(Cb(), 3, 1, 0, 0);
    return true;
}

// a copy of the target to read while drawing to it
Image* VulkanBackend::Feedback(Target& t) {
    if (!t.fb && !CreateImage(t.fb, t.img.fmt, t.w, t.h, 1, 1, 1, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                              VK_IMAGE_VIEW_TYPE_2D))
        return nullptr;
    Transition(t.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    Transition(t.fb, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageAspectFlags aspect = t.depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageCopy c{{aspect, 0, 0, 1}, {0, 0, 0}, {aspect, 0, 0, 1}, {0, 0, 0}, {t.w, t.h, 1}};
    vkCmdCopyImage(Cb(), t.img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.fb.image,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    Transition(t.fb, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    return &t.fb;
}

// a depth buffer drawn as colour into another depth buffer's memory: copied as depth
bool VulkanBackend::DepthCopy(const State& s) {
    TextureDesc d;
    if (!s.rt.header || !s.textures[0] || !Describe(s.textures[0], d) || Format(d.format).depth || d.cube ||
        d.depth != 1)
        return false;
    auto di = targets_.find(TargetMapKey(mem::VirtualFromPhysical(s.rt.data), true));
    auto si = targets_.find(TargetMapKey(d.data, true));
    if (di == targets_.end() || si == targets_.end() || di == si) return false;
    Target& dst = di->second;
    Target& src = si->second;
    Alloc cb = Constants(nullptr, 0);
    VkPipeline pipe = FullScreenPipeline(kDepthHlsl, "psmain", VK_FORMAT_UNDEFINED, depth_fmt_, 0u);
    if (!pipe) return false;
    Transition(src.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    const VkImageView views[4] = {src.img.view, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE};
    const VkSampler samplers[4] = {linear_, point_, point_, point_};
    VkDescriptorSet set = Set(views, samplers);
    BeginRender(nullptr, &dst.img);
    BindPipeline(pipe);
    BindSet(set, cb.off, cb.off);
    SetViewport(0, 0, float(dst.w), float(dst.h));
    SetScissor(0, 0, int32_t(dst.w), int32_t(dst.h));
    vkCmdDraw(Cb(), 3, 1, 0, 0);
    dst.drawn = true;
    return true;
}

// src filtered into a new w x h BGRA image, left as a copy source
bool VulkanBackend::Shrink(Image& src, uint32_t w, uint32_t h, Image& down, uint32_t taps) {
    if (!down || down.w != w || down.h != h) {
        Retire(down);
        if (!CreateImage(down, color_fmt_, w, h, 1, 1, 1,
                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_VIEW_TYPE_2D))
            return false;
    }
    float uv[4] = {0, 0, 1, 1};
    Blit(down, {{0, 0}, {w, h}}, src, uv, {.alpha = true, .taps = taps});
    Transition(down, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    return true;
}

// the target as a guest sized BGRA copy source: itself, or shrunk into down
Image* VulkanBackend::CopySource(Target& t, Image& down) {
    if (t.depth) return nullptr;
    if (t.w != t.gw || t.h != t.gh || t.img.fmt != color_fmt_) {
        uint32_t taps = uint32_t(std::ceil(float(t.w) / t.gw - 1e-3f));
        return Shrink(t.img, t.gw, t.gh, down, std::max(taps, 1u)) ? &down : nullptr;
    }
    Transition(t.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    return &t.img;
}

// a copy source to the CPU, rows packed; waits for the GPU
bool VulkanBackend::ReadBack(Image& im, uint32_t w, uint32_t h, std::vector<uint8_t>& out) {
    Buffer rb;
    if (!CreateBuffer(rb, VkDeviceSize(w) * h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true)) return false;
    VkBufferImageCopy c{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {w, h, 1}};
    vkCmdCopyImageToBuffer(Cb(), im.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb.buf, 1, &c);
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(Cb(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
    Submit(true, false);
    out.assign(rb.mem.map, rb.mem.map + size_t(w) * h * 4);
    if (im.fmt == VK_FORMAT_R8G8B8A8_UNORM) {
        SwapRbInPlace(out.data(), size_t(w) * h);
    }
    Destroy(rb);
    return true;
}

// ---- draws

void VulkanBackend::EnsureVertexShader(const State& s, const Assembled& a, DrawShaders& sh) {
    uint16_t bgra_mask = 0u;
    if (!vb_bgra_ok_) {
        for (int r = 0; r < 16; ++r) {
            if (((a.regs >> r) & 1u) && a.elements[size_t(r)].format == DXGI_FORMAT_B8G8R8A8_UNORM) {
                bgra_mask |= uint16_t(1u << r);
            }
        }
    }
    const uint64_t vkey = bgra_mask ? (sh.vkey ^ (uint64_t(bgra_mask) * 0xBF58476D1CE4E5B9ull)) : sh.vkey;
    if (mru_vs_ != VK_NULL_HANDLE && mru_vkey_ == vkey) {
        sh.vh = mru_vh_;
        sh.vs = mru_vs_;
        return;
    }
    if (auto it = shader_src_.find(vkey); it != shader_src_.end()) {
        sh.vh = it->second;
        sh.vs = modules_[sh.vh];
        mru_vkey_ = vkey;
        mru_vh_ = sh.vh;
        mru_vs_ = sh.vs;
        return;
    }
    std::string src = VertexHlsl(s, a, sh);
    if (bgra_mask) {
        // Fallback for Vulkan drivers without VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT on B8G8R8A8_UNORM.
        for (int r = 0; r < 16; ++r) {
            if (!((bgra_mask >> r) & 1u)) continue;
            const std::string raw_assign = "    i.v" + std::to_string(r) + " = ri.v" + std::to_string(r) + ";";
            const size_t rpos = src.find(raw_assign);
            if (rpos != std::string::npos) {
                src.replace(rpos, raw_assign.size(),
                            "    i.v" + std::to_string(r) + " = ri.v" + std::to_string(r) + ".zyxw;");
                continue;
            }
            const std::string main_sig = "VOut main(VIn i) {\n";
            const size_t mpos = src.find(main_sig);
            if (mpos != std::string::npos) {
                src.insert(mpos + main_sig.size(),
                           "    i.v" + std::to_string(r) + " = i.v" + std::to_string(r) + ".zyxw;\n");
            }
        }
    }
    // Screen-space vertex programs draw with w = 1 (XboxXBERecomp a50a366).
    {
        constexpr char kOldW[] = "p.w = magclamp(p.w);";
        size_t wpos = src.find(kOldW);
        if (wpos != std::string::npos) {
            src.replace(wpos, sizeof(kOldW) - 1, "p.w = p.w == 0 ? 1 : magclamp(p.w);");
        }
    }
    const char* entry = "main";
    if (a.topology == Topology::Points) {
        std::string points = PointsHlsl(src);
        if (!points.empty()) {
            src = std::move(points);
            entry = "main_points";
        }
    }
    sh.vs = Module(src, entry, vkshader::Stage::Vertex, sh.vh);
    shader_src_[vkey] = sh.vh;
}

constexpr uint64_t kSignedPixelSalt = 0x5164E5B1E4D00001ull;
constexpr uint64_t kNoAlphaTestSalt = 0xA1FA7E5700000001ull;

void VulkanBackend::EnsurePixelShader(const PixelKey& pk, DrawShaders& sh, bool signed_src, bool alphatest) {
    uint64_t key = sh.pkey ^ kPixelKeySalt ^ (signed_src ? kSignedPixelSalt : 0ull) ^
                   (alphatest ? 0ull : kNoAlphaTestSalt);
    if (mru_ps_ != VK_NULL_HANDLE && mru_pkey_ == key) {
        sh.ph = mru_ph_;
        sh.ps = mru_ps_;
        return;
    }
    if (auto it = shader_src_.find(key); it != shader_src_.end()) {
        sh.ph = it->second;
        sh.ps = modules_[sh.ph];
        mru_pkey_ = key;
        mru_ph_ = sh.ph;
        mru_ps_ = sh.ps;
        return;
    }
    std::string hlsl = PixelHlsl(pk);
    auto replace_all = [&](const char* from, const char* to) {
        const size_t flen = std::strlen(from);
        const size_t tlen = std::strlen(to);
        size_t pos = 0;
        while ((pos = hlsl.find(from, pos)) != std::string::npos) {
            hlsl.replace(pos, flen, to);
            pos += tlen;
        }
    };
    // Guard against 0/0 NaN in specular reflection vector (PS_TEXTUREMODES_CUBEMAP/REFLECT_SPECULAR) -> black pixels.
    replace_all("/ dot(nrm0, nrm0)", "/ max(dot(nrm0, nrm0), 1e-6)");
    replace_all("/ dot(nrm1, nrm1)", "/ max(dot(nrm1, nrm1), 1e-6)");
    replace_all("/ dot(nrm2, nrm2)", "/ max(dot(nrm2, nrm2), 1e-6)");
    replace_all("/ dot(nrm3, nrm3)", "/ max(dot(nrm3, nrm3), 1e-6)");
    // Clamp v1 and r0 unsigned before V1R0_SUM (NV2A final combiner reads clamped [0,1] registers).
    replace_all("float4(v1.rgb + r0.rgb, 0)", "float4(saturate(v1.rgb) + saturate(r0.rgb), 0)");
    replace_all("float4((1 - v1).rgb + r0.rgb, 0)", "float4((1 - saturate(v1.rgb)) + saturate(r0.rgb), 0)");
    replace_all("float4(v1.rgb + (1 - r0).rgb, 0)", "float4(saturate(v1.rgb) + (1 - saturate(r0.rgb)), 0)");
    replace_all("float4((1 - v1).rgb + (1 - r0).rgb, 0)", "float4((1 - saturate(v1.rgb)) + (1 - saturate(r0.rgb)), 0)");
    // Avoid SPIR-V/GLSL UB when negative r0.a is converted to uint in NV2A combiner MUX.
    replace_all("(uint(r0.a * 255) & 1) == 1", "(uint(saturate(r0.a) * 255.0) & 1u) == 1u");
    // Combiner output clamps before the alpha test (XboxXBERecomp d834100).
    {
        constexpr char kOldComb[] = "float4 outc = float4(lerp(fogin.rgb, r0.rgb, fogin.a), r0.a);";
        size_t cpos = hlsl.find(kOldComb);
        if (cpos != std::string::npos) {
            hlsl.replace(cpos, sizeof(kOldComb) - 1,
                         "float4 outc = float4(lerp(fogin.rgb, saturate(r0.rgb), fogin.a), saturate(r0.a));");
        }
    }
    // Alpha test only when enabled so mobile TBDR GPUs keep hardware Early-Z on opaque draws (XboxXBERecomp 7beac8c).
    if (!alphatest) {
        constexpr char kAtCall[] = "alphatest(outc.a);";
        size_t apos = hlsl.rfind(kAtCall);
        if (apos != std::string::npos) {
            hlsl.erase(apos, sizeof(kAtCall) - 1);
        }
    }
    if (signed_src) {
        // Xbox NV2A D3DBLENDOP_REVSUBTRACTSIGNED (0xF005) and ADDSIGNED (0xF006) reinterpret
        // each 8-bit unsigned fragment output channel as a 2's complement signed byte
        // (0xFF -> -1/255, 0x00 -> 0, 0x7F -> +127/255, 0x80 -> -128/255). With an RGBA16F
        // target, negative outputs pass unclamped into Vulkan blending so MC3D's headlight
        // cones add +1/255 on back faces (0xF005: dst - (-1/255)) and cancel -1/255 on front
        // faces (0xF006: dst + (-1/255)).
        constexpr char kRet[] = "return outc;";
        size_t pos = hlsl.rfind(kRet);
        if (pos != std::string::npos) {
            hlsl.replace(pos, sizeof(kRet) - 1,
                         "{ float4 _u = floor(saturate(outc) * 255.0 + 0.5); "
                         "outc = (_u - step(float4(128.0, 128.0, 128.0, 128.0), _u) * 256.0) / 255.0; } return outc;");
        }
    }
    sh.ps = Module(hlsl, "main", vkshader::Stage::Pixel, sh.ph);
    if (signed_src && sh.ps) {
        static bool logged_signed = false;
        if (!logged_signed) {
            logged_signed = true;
            LOGR("[OK] vulkan: compiled 2s-complement signed-blend pixel shader (hash=%016llX)",
                 (unsigned long long)sh.ph);
        }
    }
    shader_src_[key] = sh.ph;
}

constexpr float kUpscaledMin = 1.01f;

VkImageView VulkanBackend::BindTargetTexture(const State& s, int stage, const TextureDesc& d, Target& t, bool box,
                                             DrawTextures& stages) {
    TexInfo& info = stages.info[stage];
    if (&t == draw_ds_) return VK_NULL_HANDLE;
    bool feedback = &t == draw_rt_;
    stages.rt[stage] = true;
    stages.gw[stage] = t.depth ? 0 : t.gw;
    if (!t.depth && LatchCpuWrite(t)) {
        Surface su;
        su.header = s.textures[size_t(stage)];
        UploadTarget(t, su);
    }
    info.kind = kTex2D;
    Target* rt = draw_rt_;
    float k = float(t.w) / (t.gw * stages.k[stage]);
    bool blur = rt && t.gw < guest_w_ && rt->gw < guest_w_;
    if (!t.depth && box && k > kUpscaledMin && rt && rt != &t && (blur || t.gw > rt->gw || t.gh > rt->gh)) {
        stages.wide[stage] = k;
        stages.blur[stage] = blur;
        info.flags |= kTexWide;
    }
    stages.fmt[stage] = t.img.fmt;
    if (feedback) {
        Image* fb = Feedback(t);
        return fb ? fb->view : VK_NULL_HANDLE;
    }
    if (t.depth) info.shadow = ShadowDepthKind(d.format);
    Transition(t.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    return t.img.view;
}

bool VulkanBackend::CreateTexture(Tex& tx, const TextureDesc& d, const FormatInfo& fi, uint64_t key) {
    texture_bytes_ -= std::min<VkDeviceSize>(texture_bytes_, tx.mem_bytes);
    Retire(tx.img);
    tx = Tex{};
    tx.d = d;
    bool bc = fi.compressed;
    tx.decode = bc && !bc_;
    switch (fi.host) {
        case Host::BC1: tx.fmt = VK_FORMAT_BC1_RGBA_UNORM_BLOCK; break;
        case Host::BC2: tx.fmt = VK_FORMAT_BC2_UNORM_BLOCK; break;
        case Host::BC3: tx.fmt = VK_FORMAT_BC3_UNORM_BLOCK; break;
        case Host::R32F: tx.fmt = VK_FORMAT_R32_SFLOAT; break;
        default: tx.fmt = color_fmt_; break;
    }
    if (tx.decode) tx.fmt = color_fmt_;
    uint32_t w = d.width, h = d.height;
    tx.levels = d.levels;
    if (bc && ((w & 3) || (h & 3))) {
        w = (w + 3) & ~3u;
        h = (h + 3) & ~3u;
        tx.levels = 1;
    }
    VkImageViewType vt = d.cube ? VK_IMAGE_VIEW_TYPE_CUBE : d.depth > 1 ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
    if (!CreateImage(tx.img, tx.fmt, w, h, d.cube ? 1 : d.depth, d.cube ? 6 : 1, tx.levels,
                     VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, vt, d.cube)) {
        ClearTexMru();
        textures_.erase(key);
        return false;
    }
    tx.mem_bytes = tx.img.mem.size;
    texture_bytes_ += tx.mem_bytes;
    return true;
}

void VulkanBackend::UploadTexture(Tex& tx, const TextureDesc& d, const FormatInfo& fi, const uint8_t* p,
                                  const uint32_t* colours) {
    Transition(tx.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    uint32_t faces = d.cube ? 6 : 1;
    std::vector<uint8_t>& px = upload_px_;
    std::vector<uint8_t>& decoded = upload_decoded_;
    bool bc = fi.compressed && !tx.decode;
    uint32_t block = fi.host == Host::BC1 ? 8 : 16;
    for (uint32_t f = 0; f < faces; f++)
        for (uint32_t l = 0; l < tx.levels; l++) {
            uint32_t pitch;
            DecodeLevel(d, l, f, p, colours, px, pitch);
            uint32_t mw = std::max(tx.img.w >> l, 1u), mh = std::max(tx.img.h >> l, 1u), md = std::max(tx.img.d >> l, 1u);
            const std::vector<uint8_t>* src = &px;
            if (tx.decode) {
                if (DecodeDxt(fi.host, px, pitch, mw, mh, md, decoded, &dxt_pool_)) ++perf_dxt_parallel_;
                pitch = mw * 4;
                src = &decoded;
            }
            // rows as Vulkan reads them: block rows for DXT, texel rows else (aligned to HW copy pitch limits!)
            const bool swap_rb = !bc && swap_bgra_to_rgba_ && (tx.fmt == VK_FORMAT_R8G8B8A8_UNORM);
            uint32_t row = bc ? std::max(1u, (mw + 3) / 4) * block : mw * 4;
            uint32_t rows = bc ? std::max(1u, (mh + 3) / 4) : mh;
            const uint32_t pitch_align = bc ? block : uint32_t(std::max<VkDeviceSize>(4, tex_row_pitch_align_));
            const uint32_t dst_row = ((row + pitch_align - 1u) / pitch_align) * pitch_align;
            const uint32_t buf_row_len =
                (dst_row != row) ? (bc ? ((dst_row / block) * 4u) : (dst_row / 4u)) : 0u;
            size_t src_rows = pitch ? src->size() / pitch / md : 0;
            const VkDeviceSize total_bytes = VkDeviceSize(dst_row) * rows * md;
            Alloc a = Upload(total_bytes, tex_copy_align_);
            if (!a.cpu) continue;
            if (!swap_rb && dst_row == row && pitch == row && src_rows >= rows && size_t(total_bytes) <= src->size()) {
                // Single sequential streaming copy saturates ARM64 write-combining buffers.
                std::memcpy(a.cpu, src->data(), size_t(total_bytes));
            } else if (swap_rb && dst_row == row && pitch == row && src_rows >= rows && size_t(total_bytes) <= src->size()) {
                CopyPixelsBgraOrSwap(a.cpu, src->data(), mw * mh * md, true);
            } else {
                for (uint32_t z = 0; z < md; z++)
                    for (uint32_t y = 0; y < rows; y++) {
                        uint8_t* dst = a.cpu + (size_t(z) * rows + y) * dst_row;
                        if (y < src_rows) {
                            const uint32_t copy_b = std::min(pitch, row);
                            if (swap_rb) {
                                CopyPixelsBgraOrSwap(dst, &(*src)[(size_t(z) * src_rows + y) * pitch], copy_b / 4u, true);
                            } else {
                                std::memcpy(dst, &(*src)[(size_t(z) * src_rows + y) * pitch], copy_b);
                            }
                            if (dst_row > copy_b) std::memset(dst + copy_b, 0, dst_row - copy_b);
                        } else {
                            std::memset(dst, 0, dst_row);
                        }
                    }
            }
            VkBufferImageCopy c{a.off, buf_row_len, 0, {VK_IMAGE_ASPECT_COLOR_BIT, l, f, 1}, {0, 0, 0}, {mw, mh, md}};
            vkCmdCopyBufferToImage(Cb(), a.buf, tx.img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        }
    Transition(tx.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

bool VulkanBackend::UploadXboxFontPage(Tex& tx, const TextureDesc& d, const uint8_t* p, const uint32_t* colours,
                                       const XboxFontPagePatch& patch, uint32_t style) {
    if (!p || !colours) return false;
    const uint32_t s = (style < kBtnStyleCount) ? style : 0u;
    uint32_t pitch = 0;
    std::vector<uint8_t>& px = upload_px_;
    DecodeLevel(d, 0, 0, p, colours, px, pitch);
    if (px.size() < 128u * 128u * 4u) return false;

    constexpr uint32_t kSrcDim = 128u;
    constexpr uint32_t kScale = 4u;
    constexpr uint32_t kDstDim = kSrcDim * kScale;  // 512x512 HD font atlas
    constexpr size_t kDstBytes = size_t(kDstDim) * kDstDim * 4u;

    // Always retire and allocate a fresh VkImage when re-uploading (e.g. live Xbox <-> PlayStation toggle)
    // so we never overwrite a font atlas image that may still be referenced by an in-flight command buffer.
    texture_bytes_ -= std::min<VkDeviceSize>(texture_bytes_, tx.mem_bytes);
    tx.mem_bytes = 0;
    Retire(tx.img);
    if (!CreateImage(tx.img, color_fmt_, kDstDim, kDstDim, 1, 1, 1,
                     VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_VIEW_TYPE_2D)) {
        return false;
    }
    tx.mem_bytes = tx.img.mem.size;
    texture_bytes_ += tx.mem_bytes;
    tx.fmt = color_fmt_;
    tx.levels = 1u;

    std::vector<uint8_t> hd(kDstBytes, 0u);
    auto sample_src = [&](float sx, float sy, uint8_t out_bgra[4]) {
        sx = std::clamp(sx, 0.0f, float(kSrcDim - 1u));
        sy = std::clamp(sy, 0.0f, float(kSrcDim - 1u));
        const uint32_t x0 = uint32_t(sx), y0 = uint32_t(sy);
        const uint32_t x1 = std::min(x0 + 1u, kSrcDim - 1u);
        const uint32_t y1 = std::min(y0 + 1u, kSrcDim - 1u);
        const float fx = sx - float(x0), fy = sy - float(y0);
        const uint8_t* p00 = &px[(y0 * kSrcDim + x0) * 4u];
        const uint8_t* p10 = &px[(y0 * kSrcDim + x1) * 4u];
        const uint8_t* p01 = &px[(y1 * kSrcDim + x0) * 4u];
        const uint8_t* p11 = &px[(y1 * kSrcDim + x1) * 4u];
        for (int c = 0; c < 4; ++c) {
            const float top = p00[c] * (1.0f - fx) + p10[c] * fx;
            const float bot = p01[c] * (1.0f - fx) + p11[c] * fx;
            out_bgra[c] = uint8_t(std::clamp(std::lround(top * (1.0f - fy) + bot * fy), 0l, 255l));
        }
    };

    for (uint32_t y = 0; y < kDstDim; ++y) {
        const float sy = (float(y) + 0.5f) / float(kScale) - 0.5f;
        for (uint32_t x = 0; x < kDstDim; ++x) {
            const float sx = (float(x) + 0.5f) / float(kScale) - 0.5f;
            sample_src(sx, sy, &hd[(y * kDstDim + x) * 4u]);
        }
    }

    int patched = 0;
    constexpr uint32_t kIconDim = 64u;
    for (uint32_t si = 0; si < patch.count; ++si) {
        const XboxFontGlyphSlot& sl = patch.slots[si];
        if (sl.btn < 0 || sl.btn >= kXbBtnCount) continue;
        const auto& icon = !xbox_btn_rgba_[s][sl.btn].empty() ? xbox_btn_rgba_[s][sl.btn] : xbox_btn_rgba_[0][sl.btn];
        if (icon.size() != size_t(kIconDim) * kIconDim * 4u) continue;

        const uint32_t rx0 = uint32_t(sl.x) * kScale;
        const uint32_t ry0 = uint32_t(sl.y) * kScale;
        const uint32_t rw = uint32_t(sl.w) * kScale;
        const uint32_t rh = uint32_t(sl.h) * kScale;
        const uint32_t rx1 = std::min(kDstDim, rx0 + rw);
        const uint32_t ry1 = std::min(kDstDim, ry0 + rh);
        for (uint32_t y = ry0; y < ry1; ++y) {
            std::memset(&hd[(y * kDstDim + rx0) * 4u], 0, size_t(rx1 - rx0) * 4u);
        }

        // Aspect-preserving fit centered inside the glyph cell with a 2px safety inset against neighbor bleed.
        const uint32_t pad = 2u;
        const uint32_t avail_w = (rw > pad * 2u) ? (rw - pad * 2u) : rw;
        const uint32_t avail_h = (rh > pad * 2u) ? (rh - pad * 2u) : rh;
        const uint32_t draw_dim = std::min(avail_w, avail_h);
        if (draw_dim == 0u) continue;
        const uint32_t dx0 = rx0 + (rw - draw_dim) / 2u;
        const uint32_t dy0 = ry0 + (rh - draw_dim) / 2u;

        for (uint32_t py = 0; py < draw_dim; ++py) {
            const uint32_t dst_y = dy0 + py;
            if (dst_y >= kDstDim) continue;
            const float v = (float(py) + 0.5f) * float(kIconDim) / float(draw_dim) - 0.5f;
            const float vc = std::clamp(v, 0.0f, float(kIconDim - 1u));
            const uint32_t iy0 = uint32_t(vc);
            const uint32_t iy1 = std::min(iy0 + 1u, kIconDim - 1u);
            const float fy = vc - float(iy0);
            for (uint32_t px_i = 0; px_i < draw_dim; ++px_i) {
                const uint32_t dst_x = dx0 + px_i;
                if (dst_x >= kDstDim) continue;
                const float u = (float(px_i) + 0.5f) * float(kIconDim) / float(draw_dim) - 0.5f;
                const float uc = std::clamp(u, 0.0f, float(kIconDim - 1u));
                const uint32_t ix0 = uint32_t(uc);
                const uint32_t ix1 = std::min(ix0 + 1u, kIconDim - 1u);
                const float fx = uc - float(ix0);
                const uint8_t* i00 = &icon[(iy0 * kIconDim + ix0) * 4u];
                const uint8_t* i10 = &icon[(iy0 * kIconDim + ix1) * 4u];
                const uint8_t* i01 = &icon[(iy1 * kIconDim + ix0) * 4u];
                const uint8_t* i11 = &icon[(iy1 * kIconDim + ix1) * 4u];
                uint8_t rgba[4];
                for (int c = 0; c < 4; ++c) {
                    const float top = i00[c] * (1.0f - fx) + i10[c] * fx;
                    const float bot = i01[c] * (1.0f - fx) + i11[c] * fx;
                    rgba[c] = uint8_t(std::clamp(std::lround(top * (1.0f - fy) + bot * fy), 0l, 255l));
                }
                uint8_t* out = &hd[(dst_y * kDstDim + dst_x) * 4u];
                out[0] = rgba[2];  // B
                out[1] = rgba[1];  // G
                out[2] = rgba[0];  // R
                out[3] = rgba[3];  // A
            }
        }
        ++patched;
    }

    Alloc a = Upload(kDstBytes, tex_copy_align_);
    if (!a.cpu) return false;
    CopyPixelsBgraOrSwap(a.cpu, hd.data(), kDstDim * kDstDim, swap_bgra_to_rgba_);
    Transition(tx.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy c{a.off, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {kDstDim, kDstDim, 1}};
    vkCmdCopyBufferToImage(Cb(), a.buf, tx.img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    Transition(tx.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    LOGI("[OK] vulkan: upgraded Xbox button font atlas %s -> %ux%u HD (%d icons)", patch.name, kDstDim, kDstDim, patched);
    return true;
}

VkImageView VulkanBackend::BindGuestTexture(const State& s, int stage, const TextureDesc& d, const FormatInfo& fi,
                                            DrawTextures& stages) {
    TexInfo& info = stages.info[stage];
    StagePalette palette;
    ReadStagePalette(s, stage, d, palette);
    const uint64_t key = uint64_t(palette.va) << 32 | d.data;
    const uint32_t tslot = FastCacheIdx(key);
    Tex* tx_ptr = nullptr;
    if (tex_mru_[tslot].ptr && tex_mru_[tslot].key == key) {
        tx_ptr = tex_mru_[tslot].ptr;
    }
    if (!tx_ptr) {
        tx_ptr = &textures_[key];
        tex_mru_[tslot] = {key, tx_ptr};
    }
    Tex& tx = *tx_ptr;
    bool same = SameTexture(tx, d);
    if (!same && !CreateTexture(tx, d, fi, key)) return VK_NULL_HANDLE;
    Tex& t = tx;
    if (t.frame != presents_ + 1 || !same || t.palette != palette.hash) {
        const bool pal_changed = (t.palette != palette.hash);
        t.frame = presents_ + 1;
        t.palette = palette.hash;
        const uint64_t ep = DirtyEpoch(d.data);
        const uint32_t total = TotalSize(d);
        const uint32_t rehash_mask =
            (fi.compressed && t.stable_frames >= 8u) ? 255u : (t.stable_frames >= 16u ? 127u : 31u);
        bool need_full = !same || pal_changed || ep != t.epoch || t.stable_frames < 2u ||
                         (((presents_ + (d.data >> 6)) & rehash_mask) == 0u);
        if (!need_full) {
            const uint64_t fsig = FastMemSig(d.data, total);
            if (fsig == t.fast_sig) {
                ++t.stable_frames;
                ++perf_fast_tex_hits_;
            } else {
                need_full = true;
            }
        }
        if (need_full) {
            const uint64_t sig = MemSig(d.data, total) ^ ep ^ palette.hash;
            t.epoch = ep;
            t.fast_sig = FastMemSig(d.data, total);
            if (sig != t.sig || !same) {
                t.sig = sig;
                t.stable_frames = 0;
                const auto* raw_ptr = static_cast<const uint8_t*>(kernel::HostPtr(d.data));
                const uint32_t btn_style = std::min(game::Opt().button_style, kBtnStyleCount - 1u);
                t.xbox_btn = MatchNativeXboxButton(d, fi, raw_ptr);
                t.font_patch = nullptr;
                t.font_patch_style = -1;
                if (t.xbox_btn < 0 || !xbox_btns_[btn_style][t.xbox_btn].view) {
                    const XboxFontPagePatch* font_patch =
                        palette.va ? MatchXboxFontPage(d, raw_ptr) : nullptr;
                    if (font_patch && UploadXboxFontPage(t, d, raw_ptr, palette.colours, *font_patch, btn_style)) {
                        t.font_patch = font_patch;
                        t.font_patch_style = int8_t(btn_style);
                    } else {
                        UploadTexture(t, d, fi, raw_ptr, palette.va ? palette.colours : nullptr);
                    }
                }
            } else {
                ++t.stable_frames;
            }
        }
    }
    const uint32_t btn_style = std::min(game::Opt().button_style, kBtnStyleCount - 1u);
    if (t.font_patch && t.font_patch_style != int8_t(btn_style) && palette.va) {
        const auto* raw_ptr = static_cast<const uint8_t*>(kernel::HostPtr(d.data));
        if (UploadXboxFontPage(t, d, raw_ptr, palette.colours, *t.font_patch, btn_style)) {
            t.font_patch_style = int8_t(btn_style);
        }
    }
    if (t.xbox_btn >= 0 && t.xbox_btn < kXbBtnCount) {
        const Image& btn_img = xbox_btns_[btn_style][t.xbox_btn].view ? xbox_btns_[btn_style][t.xbox_btn]
                                                                      : xbox_btns_[0][t.xbox_btn];
        if (btn_img.view) {
            stages.fmt[stage] = VK_FORMAT_R8G8B8A8_UNORM;
            stages.levels[stage] = 1;
            return btn_img.view;
        }
    }
    Transition(t.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if (fi.depth) info.shadow = ShadowDepthKind(d.format);
    stages.fmt[stage] = t.fmt;
    stages.levels[stage] = t.levels;
    return t.img.view;
}

VkImageView VulkanBackend::BindTargetCubeTexture(int stage, const TextureDesc& d, const FormatInfo& fi,
                                                  DrawTextures& stages) {
    if (!d.cube || d.width == 0 || d.width != d.height || fi.depth || fi.compressed) return VK_NULL_HANDLE;
    const uint32_t face_stride = FaceSize(d);
    Target* face_targets[6] = {};
    bool any_found = false;
    for (uint32_t f = 0; f < 6; ++f) {
        auto tit = targets_.find(TargetMapKey(d.data + f * face_stride, false));
        if (tit != targets_.end() && tit->second.drawn && !tit->second.depth &&
            tit->second.gw == d.width && tit->second.gh == d.height) {
            face_targets[f] = &tit->second;
            any_found = true;
        }
    }
    if (!any_found) return VK_NULL_HANDLE;

    const uint64_t key = uint64_t(d.data);
    const uint32_t tslot = FastCacheIdx(key);
    Tex* tx_ptr = nullptr;
    if (tex_mru_[tslot].ptr && tex_mru_[tslot].key == key) {
        tx_ptr = tex_mru_[tslot].ptr;
    }
    if (!tx_ptr) {
        tx_ptr = &textures_[key];
        tex_mru_[tslot] = {key, tx_ptr};
    }
    Tex& tx = *tx_ptr;

    VkFormatProperties fmt_props{};
    vkGetPhysicalDeviceFormatProperties(pd_, color_fmt_, &fmt_props);
    constexpr VkFormatFeatureFlags kMipFeat =
        VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    const bool mip_blit_ok = (fmt_props.optimalTilingFeatures & kMipFeat) == kMipFeat;
    const uint32_t want_levels = (d.levels > 1 && mip_blit_ok) ? d.levels : 1u;
    const bool same = tx.is_rt_cube && tx.img && tx.fmt == color_fmt_ &&
                      tx.d.width == d.width && tx.d.height == d.height &&
                      tx.levels == want_levels;

    bool created = false;
    if (!same) {
        texture_bytes_ -= std::min<VkDeviceSize>(texture_bytes_, tx.mem_bytes);
        Retire(tx.img);
        tx = Tex{};
        tx.d = d;
        tx.fmt = color_fmt_;
        tx.levels = want_levels;
        tx.is_rt_cube = true;
        const VkImageUsageFlags usage =
            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
            (want_levels > 1u ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0u);
        if (!CreateImage(tx.img, tx.fmt, d.width, d.height, 1, 6, tx.levels, usage,
                         VK_IMAGE_VIEW_TYPE_CUBE, true)) {
            ClearTexMru();
            textures_.erase(key);
            return VK_NULL_HANDLE;
        }
        tx.mem_bytes = tx.img.mem.size;
        texture_bytes_ += tx.mem_bytes;
        created = true;
    }

    tx.frame = presents_ + 1;
    bool need_sync = created;
    if (!need_sync) {
        for (uint32_t f = 0; f < 6; ++f) {
            if (face_targets[f] && face_targets[f] != draw_rt_ &&
                face_targets[f]->draw_gen != tx.face_gen[f]) {
                need_sync = true;
                break;
            }
        }
    }

    if (need_sync) {
        Transition(tx.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        if (created) {
            VkClearColorValue zero{};
            VkImageSubresourceRange clr{VK_IMAGE_ASPECT_COLOR_BIT, 0, tx.levels, 0, 6};
            vkCmdClearColorImage(Cb(), tx.img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &clr);
        }
        for (uint32_t f = 0; f < 6; ++f) {
            Target* ft = face_targets[f];
            if (!ft || ft == draw_rt_) continue;
            if (!created && ft->draw_gen == tx.face_gen[f]) continue;
            Transition(ft->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            if (ft->img.fmt == tx.fmt && ft->w == d.width && ft->h == d.height) {
                VkImageCopy region{};
                region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, f, 1};
                region.extent = {d.width, d.height, 1};
                vkCmdCopyImage(Cb(), ft->img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               tx.img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
            } else {
                VkFormatProperties sfp{};
                vkGetPhysicalDeviceFormatProperties(pd_, ft->img.fmt, &sfp);
                const bool lin_ok = (sfp.optimalTilingFeatures &
                                     (VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)) ==
                                    (VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT);
                VkImageBlit b{};
                b.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                b.srcOffsets[1] = {int32_t(ft->w), int32_t(ft->h), 1};
                b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, f, 1};
                b.dstOffsets[1] = {int32_t(d.width), int32_t(d.height), 1};
                vkCmdBlitImage(Cb(), ft->img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               tx.img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b,
                               lin_ok ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
            }
            if (tx.levels > 1u) {
                int32_t mw = int32_t(d.width);
                int32_t mh = int32_t(d.height);
                for (uint32_t l = 1u; l < tx.levels; ++l) {
                    VkImageMemoryBarrier bm{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                    bm.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                    bm.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                    bm.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                    bm.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                    bm.srcQueueFamilyIndex = bm.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    bm.image = tx.img.image;
                    bm.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, l - 1u, 1, f, 1};
                    vkCmdPipelineBarrier(Cb(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                         0, 0, nullptr, 0, nullptr, 1, &bm);
                    const int32_t nw = std::max(1, mw >> 1);
                    const int32_t nh = std::max(1, mh >> 1);
                    VkImageBlit mb{};
                    mb.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, l - 1u, f, 1};
                    mb.srcOffsets[1] = {mw, mh, 1};
                    mb.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, l, f, 1};
                    mb.dstOffsets[1] = {nw, nh, 1};
                    vkCmdBlitImage(Cb(), tx.img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                   tx.img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &mb, VK_FILTER_LINEAR);
                    mw = nw;
                    mh = nh;
                }
                // Keep all mip levels uniformly in TRANSFER_DST_OPTIMAL until the single exit Transition.
                VkImageMemoryBarrier back{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                back.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                back.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                back.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                back.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                back.srcQueueFamilyIndex = back.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                back.image = tx.img.image;
                back.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, tx.levels - 1u, f, 1};
                vkCmdPipelineBarrier(Cb(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                     0, 0, nullptr, 0, nullptr, 1, &back);
            }
            tx.face_gen[f] = ft->draw_gen;
        }
    }
    Transition(tx.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    stages.fmt[stage] = tx.fmt;
    stages.levels[stage] = tx.levels;
    return tx.img.view;
}

VkImageView VulkanBackend::BindTexture(const State& s, int stage, DrawTextures& stages) {
    TexInfo& info = stages.info[stage];
    info = {};
    stages.valid[stage] = false;
    stages.rt[stage] = false;
    stages.gw[stage] = 0;
    stages.k[stage] = 1;
    stages.wide[stage] = 0;
    stages.fmt[stage] = color_fmt_;
    stages.levels[stage] = 1;
    TextureDesc d;
    if (!s.textures[size_t(stage)] || !Describe(s.textures[size_t(stage)], d)) return VK_NULL_HANDLE;
    stages.desc[stage] = d;
    stages.valid[stage] = true;
    const FormatInfo& fi = Format(d.format);
    info.kind = TextureKind(d);
    info.rect = d.linear;
    auto tit = targets_.find(TargetMapKey(d.data, fi.depth));
    if (tit != targets_.end() && !d.cube && d.depth == 1 && !fi.compressed)
        return BindTargetTexture(s, stage, d, tit->second, true, stages);
    if (d.cube && !fi.depth && !fi.compressed) {
        if (VkImageView cv = BindTargetCubeTexture(stage, d, fi, stages)) return cv;
    }
    return BindGuestTexture(s, stage, d, fi, stages);
}

bool VulkanBackend::BindStageTextures(const State& s, DrawTextures& stages) {
    for (int i = 0; i < 4; i++) stages.view[i] = BindTexture(s, i, stages);
    // a stage without a texture reads a black one of its kind
    for (int i = 0; i < 4; i++) {
        if (stages.view[i]) continue;
        uint8_t kind = stages.info[i].kind;
        stages.view[i] = dummy_[kind == kTex3D ? 1 : kind == kTexCube ? 2 : 0].view;
        if (stages.info[i].shadow) stages.info[i].shadow = 0;
    }
    return true;
}

constexpr float kDepth24Max = 16777215.0f;

void VulkanBackend::KeyDepthStencil(const State& s, const Assembled& a, PsoKey& k) {
    k.zen = s.rs[kRsZEnable] != 0;
    if (k.zen) {
        k.zwrite = SimpleState(s, kMZWriteEnable) != 0;
        k.zfunc = SimpleState(s, kMZFunc);
    }
    k.sten = s.rs[kRsStencilEnable] != 0;
    if (k.sten) {
        k.sfunc = SimpleState(s, kMStencilFunc);
        k.smask = SimpleState(s, kMStencilMask) & 0xFF;
        k.swmask = SimpleState(s, kMStencilWriteMask) & 0xFF;
        k.sfail = s.rs[kRsStencilFail];
        k.szfail = SimpleState(s, kMStencilZFail);
        k.spass = SimpleState(s, kMStencilPass);
    }
    if (a.topology == Topology::Triangles && SimpleState(s, kMSolidOffsetEnable)) {
        k.zbias = int32_t(std::lround(Bits(SimpleState(s, kMDepthOffset)) * kDepth24Max / s.zscale));
        k.zslope = Bits(SimpleState(s, kMSlopeScale)) * (draw_ds_ ? float(draw_ds_->w) / draw_ds_->gw : 1.0f);
    }
}

void VulkanBackend::BuildPipelineKey(const State& s, const Assembled& a, const DrawShaders& sh, PsoKey& k) {
    std::memset(&k, 0, sizeof(k));
    k.vs = sh.vh;
    k.ps = sh.ph;
    k.regs = a.regs;
    for (int r = 0; r < 16; r++)
        if ((a.regs >> r) & 1) {
            const VertexElement& e = a.elements[size_t(r)];
            k.elements[r] = e.format | uint32_t(e.buffer) << 8 | uint32_t(e.offset) << 16;
        }
    k.buffers = a.buffer_count;
    for (uint32_t i = 0; i < a.buffer_count; i++) k.strides[i] = a.buffers[i].stride;
    k.topo = uint32_t(a.topology) | (a.strip ? 0x10 : 0);
    k.has_rt = draw_rt_ != nullptr;
    k.has_ds = draw_ds_ != nullptr;
    k.rtfmt = draw_rt_ ? uint32_t(draw_rt_->img.fmt) : 0;
    const bool use_msaa = (msaa_samples_ > VK_SAMPLE_COUNT_1_BIT) && (draw_rt_ || draw_ds_) &&
                          (!draw_rt_ || bool(draw_rt_->msaa)) && (!draw_ds_ || bool(draw_ds_->msaa));
    k.samples = uint32_t(use_msaa ? msaa_samples_ : VK_SAMPLE_COUNT_1_BIT);
    k.has_resolve = (use_msaa && draw_rt_ != nullptr) ? 1u : 0u;
    KeyBlend(s, k);
    if (k.has_ds) KeyDepthStencil(s, a, k);
    KeyRasterizer(s, a, k);
}

// the glow's last step: a render target at most half the frame's width added (blend ONE onto the frame) over a
// full size target. BLOOM off skips it, the glow passes before it then go unseen. A composite done any other way
// (one pass mixing both, alpha blended) is left alone, so the frame never goes black for it
bool VulkanBackend::GlowComposite(const State& s, const DrawTextures& stages) const {
    constexpr uint32_t kBlendOne = 1;
    if (!draw_rt_ || draw_rt_->gw < guest_w_ || !SimpleState(s, kMBlendEnable) || SimpleState(s, kMDestBlend) != kBlendOne)
        return false;
    for (int i = 0; i < 4; i++) {
        if (!stages.gw[i] || stages.gw[i] * 2 > draw_rt_->gw) continue;
        // each kind once in the log, to tell what it took
        static std::set<uint64_t> seen;
        uint64_t kind = uint64_t(stages.gw[i]) << 32 | SimpleState(s, kMSrcBlend) << 16 | draw_rt_->gw;
        if (seen.size() < 16 && seen.insert(kind).second)
            LOGR("vulkan: bloom off skips %u wide onto %u wide, src blend %u", stages.gw[i], draw_rt_->gw,
                 SimpleState(s, kMSrcBlend));
        return true;
    }
    return false;
}

void VulkanBackend::BeginNativeUi(Target& t) {
    const float aspect = game::Aspect();
    if (!swap_logical_w_ || !swap_logical_h_ || !(aspect > 0.0f) || !std::isfinite(aspect)) return;
    const float width = std::min(float(swap_logical_w_), float(swap_logical_h_) * aspect);
    const auto w = uint32_t(std::lround(width)), h = uint32_t(std::lround(width / aspect));
    if (h <= t.h || !w || t.img.fmt != color_fmt_) return;
    // Preflight the return path before redirecting an MSAA target. A later
    // depth-tested draw needs its original multisample color attachment too.
    if (t.msaa && !FullScreenPipeline(kBlitHlsl, "psmain", t.img.fmt, VK_FORMAT_UNDEFINED,
                                     0u, 0xF, t.msaa.samples, true)) return;
    if (native_ui_owner_) ResumeScene(*native_ui_owner_, !ui_started_);
    if (ui_color_ && (ui_color_.w != w || ui_color_.h != h || ui_color_.fmt != t.img.fmt)) Retire(ui_color_);
    if (!ui_color_) {
        constexpr VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                             VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (!CreateImage(ui_color_, t.img.fmt, w, h, 1, 1, 1, usage, VK_IMAGE_VIEW_TYPE_2D)) return;
    }
    EndRender();
    const float uv[4] = {0, 0, 1, 1};
    if (!Blit(ui_color_, {{0, 0}, {w, h}}, t.img, uv, {.alpha = true})) return;
    EndRender();
    std::swap(t.img, ui_color_);
    std::swap(t.msaa, saved_msaa_);
    std::swap(t.fb, saved_feedback_);
    t.w = w;
    t.h = h;
    native_ui_owner_ = &t;
    ui_started_ = true;
}

void VulkanBackend::ResumeScene(Target& t, bool discard) {
    EndRender();
    Retire(t.fb);
    std::swap(t.fb, saved_feedback_);
    std::swap(t.msaa, saved_msaa_);
    std::swap(t.img, ui_color_);
    t.w = t.img.w;
    t.h = t.img.h;
    native_ui_owner_ = nullptr;
    if (!discard) {
        const float uv[4] = {0, 0, 1, 1};
        Blit(t.img, {{0, 0}, {t.w, t.h}}, ui_color_, uv, {.alpha = true}, t.msaa ? &t.msaa : nullptr);
        EndRender();
    }
}

void VulkanBackend::Draw(const State& s, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices) {
    if (DepthCopy(s)) return;
    Assembled& a = asm_;
    if (!Assemble(s, prim, start, count, indices, a)) return;
    if (s.vs && (s.vs->program_type & 0xE) == 0x4) {
        a.pretransformed = true;
    }

    // the targets, CPU writes to them first
    Target* rt = EnsureTarget(s.rt, false);
    if (rt && rt == native_ui_owner_ && !ui_started_) {
        const auto context = static_cast<game::UiContext>(game::Telemetry().ui_context.load(std::memory_order_relaxed));
        if (context != game::UiContext::MainMenu && context != game::UiContext::Garage &&
            context != game::UiContext::Gameplay) ResumeScene(*rt, true);
    }
    const bool depth_free = !s.rs[kRsZEnable] && !s.rs[kRsStencilEnable];
    if (rt && rt == native_ui_owner_ && !depth_free) ResumeScene(*rt, !ui_started_);
    Target* ds = s.rs[kRsZEnable] || s.rs[kRsStencilEnable] ? EnsureTarget(s.zs, true) : nullptr;
    if (!ds && rt && rendering_ && rend_depth_ && s.zs.header) {
        const bool use_msaa_cur = (msaa_samples_ > VK_SAMPLE_COUNT_1_BIT) && bool(rt->msaa);
        Image* rt_att_cur = use_msaa_cur ? &rt->msaa : &rt->img;
        if (rt_att_cur == rend_color_) {
            Target* cur_ds = FindTarget(s.zs, true);
            if (cur_ds && cur_ds->w == rt->w && cur_ds->h == rt->h) {
                Image* ds_att_cur = (use_msaa_cur && cur_ds->msaa) ? &cur_ds->msaa : &cur_ds->img;
                if (ds_att_cur == rend_depth_) {
                    bool ds_sampled = false;
                    for (int ti = 0; ti < 4; ++ti) {
                        if (s.textures[size_t(ti)]) {
                            TextureDesc td;
                            if (Describe(s.textures[size_t(ti)], td) && td.data == cur_ds->data) {
                                ds_sampled = true;
                                break;
                            }
                        }
                    }
                    if (!ds_sampled) ds = cur_ds;
                }
            }
        }
    }
    if (rt && ds && (rt->w != ds->w || rt->h != ds->h)) ds = nullptr;
    if (!rt && !ds) return;
    if (rt && LatchCpuWrite(*rt)) UploadTarget(*rt, s.rt);
    const bool signed_blend =
        rt && SimpleState(s, kMBlendEnable) && IsSignedBlendOp(SimpleState(s, kMBlendOp));
    if (signed_blend) UpgradeTargetSigned(*rt);
    const bool signed_src = signed_blend && rt->img.fmt == VK_FORMAT_R16G16B16A16_SFLOAT;
    draw_rt_ = rt;
    draw_ds_ = ds;

    // Early zero-area scissor & no-op write culling (before shader/texture/UBO/VB work!)
    Target& bt_pre = draw_rt_ ? *draw_rt_ : *draw_ds_;
    GuestExtent size;
    SurfaceSize(draw_rt_ ? s.rt : s.zs, size.w, size.h);
    if (!size.w || !size.h) return;
    // Render targets round width and height independently. Cull against the
    // same pixel edges that Vulkan will use for the draw.
    const auto pre_w = bt_pre.w, pre_h = bt_pre.h;
    int32_t sc_x0, sc_y0, sc_x1, sc_y1;
    {
        const float sx = float(pre_w) / size.w, sy = float(pre_h) / size.h;
        ScaledScissorBounds(s, sx, sy, int32_t(pre_w), int32_t(pre_h), sc_x0, sc_y0, sc_x1, sc_y1);
        if (sc_x1 <= sc_x0 || sc_y1 <= sc_y0) {
            ++perf_scissor_culled_;
            ++frame_culled_;
            return;
        }
        if (a.pretransformed && !s.rs[kRsVertexBlend] && a.topology != Topology::Points &&
            HasValidPosStream(a) && a.vertex_count <= 256u && sx > 0.0f && sy > 0.0f) {
            const uint8_t fmt = a.elements[0].format;
            if (fmt == DXGI_FORMAT_R32G32B32_FLOAT || fmt == DXGI_FORMAT_R32G32B32A32_FLOAT) {
                float mn_x = 1e30f, mx_x = -1e30f, mn_y = 1e30f, mx_y = -1e30f;
                for (uint32_t v = 0; v < a.vertex_count; ++v) {
                    float p[3];
                    ReadDrawPos(a, v, p);
                    if (p[0] < mn_x) mn_x = p[0];
                    if (p[0] > mx_x) mx_x = p[0];
                    if (p[1] < mn_y) mn_y = p[1];
                    if (p[1] > mx_y) mx_y = p[1];
                }
                const float gx0 = float(sc_x0) / sx, gx1 = float(sc_x1) / sx;
                const float gy0 = float(sc_y0) / sy, gy1 = float(sc_y1) / sy;
                if (std::isfinite(mn_x) && std::isfinite(mn_y) &&
                    (mx_x <= gx0 || mn_x >= gx1 || mx_y <= gy0 || mn_y >= gy1 || mx_x <= mn_x || mx_y <= mn_y)) {
                    ++perf_scissor_culled_;
                    ++frame_culled_;
                    return;
                }
            }
        }
    }

    DrawShaders sh = ClassifyShaders(s, a);
    float fixed_wv[16], fixed_full[16];
    ProjScreen proj{};
    bool has_proj = false;
    if (sh.fixed_transform) {
        ComputeFixedMatrices(s, size, fixed_wv, fixed_full);
        if (!a.pretransformed && s.rs[kRsVertexBlend] == 0 && a.topology != Topology::Points && !s.scissor_count) {
            has_proj = BuildFixedProjScreen(fixed_full, proj);
        }
    }
    VsMeta vs_meta{};
    if (sh.prog) {
        EnsureProgramHash(s);
        auto mit = vs_meta_.find(s.vs->hash);
        if (mit == vs_meta_.end()) {
            vs_meta = AnalyzeVertexProgram(s.vs->program);
            vs_meta_.emplace(s.vs->hash, vs_meta);
        } else {
            vs_meta = mit->second;
        }
        if (vs_meta.mvp_cbase >= 0 && !a.pretransformed && s.rs[kRsVertexBlend] == 0 &&
            a.topology != Topology::Points && !s.scissor_count) {
            has_proj = BuildProgProjScreen(s, size, vs_meta, proj);
        }
    }

    DrawScreenBounds bounds{};
    const bool main_scene_3d = has_proj && IsMainScene3dPass(s, a, size);
    if (has_proj && !main_scene_3d && s.rs[kRsZEnable] && !a.pretransformed &&
        s.rs[kRsVertexBlend] == 0u && a.topology == Topology::Triangles) {
        if (!hiz_.valid || !draw_rt_ || !draw_ds_ || draw_ds_->data != hiz_ds_data_ ||
            draw_rt_->gw < guest_w_ || draw_rt_->gh < guest_h_ ||
            draw_rt_->w != draw_ds_->w || draw_rt_->h != draw_ds_->h) {
            ++perf_hiz_fail_ds_;
        } else if (s.viewport.x != 0u || s.viewport.y != 0u || s.viewport.w < size.w || s.viewport.h < size.h ||
                   s.scissor_count) {
            ++perf_hiz_fail_vp_;
        } else {
            ++perf_hiz_fail_st_;
        }
    }
    const bool in_city_map = game::Telemetry().in_city_map.load(std::memory_order_relaxed);
    if (has_proj) {
        if (EvaluateDrawBoundsAndFrustumCull(a, proj, presents_ + 1, static_bufs_, max_static_buf_entries_, bounds)) {
            ++perf_frustum_culled_;
            ++frame_culled_;
            return;
        }
        const float min_px = in_city_map ? 0.25f : 1.25f;
        if (bounds.valid && bounds.all_front_w &&
            (bounds.max_nx - bounds.min_nx) * float(size.w) < min_px &&
            (bounds.max_ny - bounds.min_ny) * float(size.h) < min_px) {
            ++perf_scissor_culled_;
            ++frame_culled_;
            return;
        }
        if (main_scene_3d && hiz_.has_occluders && bounds.valid && bounds.all_front_w) {
            ++perf_hiz_tested_;
            const float occ_z = SimpleState(s, kMSolidOffsetEnable)
                                    ? std::max(0.0f, bounds.min_nz - 2.5e-4f)
                                    : bounds.min_nz;
            if (hiz_.IsOccluded(bounds.min_nx, bounds.max_nx, bounds.min_ny, bounds.max_ny, occ_z)) {
                ++perf_occlusion_culled_;
                ++frame_culled_;
                return;
            }
        }
        if (a.topology == Topology::Triangles && s.rs[kRsCullMode] != 0u &&
            AreAllTrianglesBackfacing(a, proj, s.rs[kRsCullMode])) {
            ++perf_backface_culled_;
            ++frame_culled_;
            return;
        }
    }
    sh.vkey = VertexKey(s, a, sh);
    EnsureVertexShader(s, a, sh);

    DrawTextures stages;
    const uint32_t city_mode = game::city_detail::draw_mode;
    if (city_mode != 1 && !in_city_map && bounds.valid && bounds.all_front_w && draw_rt_ && draw_ds_ &&
        draw_rt_->gw >= guest_w_ && draw_rt_->gh >= guest_h_ && s.rs[kRsZEnable] && !s.rs[kRsStencilEnable] &&
        !SimpleState(s, kMBlendEnable) && !SimpleState(s, kMAlphaTestEnable) && SimpleState(s, kMZWriteEnable) &&
        a.topology == Topology::Triangles && !s.scissor_count && !a.pretransformed) {
        stages.city_mips = game::city_detail::MipSteps(city_mode, bounds.nearest_w,
            std::max(bounds.max_nx - bounds.min_nx, bounds.max_ny - bounds.min_ny));
    }
    if (!BindStageTextures(s, stages) || (!draw_rt_ && !draw_ds_)) return;
    if (!game::Opt().bloom && GlowComposite(s, stages)) return;
    // mcFbGlow::RenderBloom() Pass 0 extracts bloom from the full-size BackBuffer
    // into half-res WorkArea1. Swap in a copy with car body pixels zeroed so white
    // car paint cannot bloom in either m_useFbAlpha=0 or m_useFbAlpha=1 presets.
    if (game::cheats::IsInBloomPass() && game::Opt().bloom && draw_rt_ && draw_rt_->gw < guest_w_ &&
        stages.rt[0] && stages.gw[0] >= guest_w_ && !car_mask_draws_.empty() && scene_rt_ && scene_ds_) {
        stages.view[0] = MaskBloomSource(stages.view[0]);
    }
    if (game::Opt().volumetric > 0u && !scene_postfx_done_ && scene_rt_ &&
        rt == scene_rt_ && scene_3d_draws_ >= 8u) {
        const bool has_rt_stage = stages.rt[0] || stages.rt[1] || stages.rt[2] || stages.rt[3];
        if (!has_rt_stage && (ds == nullptr || a.pretransformed)) {
            ApplyScenePostFx();
        }
    }
    // The stock HUD and menu text are guest draws. The Android touch overlay
    // already runs at swapchain resolution. Wait for the first screen-space
    // draw after scene effects, then retain normal guest ordering and blending.
    if (rt && rt == draw_rt_ && !ui_started_ && native_ui_owner_ != rt && depth_free &&
        rt->gw == guest_w_ && rt->gh == guest_h_ && !in_city_map && !signed_blend &&
        a.topology == Topology::Triangles && !s.rs[kRsVertexBlend] &&
        !stages.rt[0] && !stages.rt[1] && !stages.rt[2] && !stages.rt[3]) {
        const auto context = static_cast<game::UiContext>(game::Telemetry().ui_context.load(std::memory_order_relaxed));
        const bool menu = context == game::UiContext::MainMenu || context == game::UiContext::Garage;
        const bool hud = context == game::UiContext::Gameplay && scene_3d_draws_ >= 8u;
        const bool ortho = sh.fixed_transform && fixed_full[3] == 0 && fixed_full[7] == 0 &&
                           fixed_full[11] == 0 && fixed_full[15] != 0;
        if ((menu || hud) && (a.pretransformed || ortho)) BeginNativeUi(*rt);
    }
    if (rt && rt == native_ui_owner_) draw_ds_ = nullptr;
    PixelKey pk = MakePixelKey(s, stages.info);
    // Fixed-function stages without a bound texture pass current colour (XboxXBERecomp c9cda4a).
    if (!pk.programmable) {
        auto reads_tex = [](uint32_t op, const uint32_t* args, bool alpha) {
            if (op == 14u || op == 16u) return true;  // D3DTOP_BLENDTEXTUREALPHA / PM
            const bool a1_only = alpha && op >= 18u && op <= 21u;
            const bool u1 = (op != 3u), u2 = (op != 2u) && !a1_only, u0 = (op == 23u || op == 24u);
            auto is_tex = [](uint32_t a) { return (a & 0xFu) == 2u; };
            return (u1 && is_tex(args[0])) || (u2 && is_tex(args[1])) || (u0 && is_tex(args[2]));
        };
        for (int i = 0; i < 4; ++i) {
            if (!stages.info[i].kind) {
                uint32_t* f = pk.ff[i];
                if (f[0] > 1u && reads_tex(f[0], f + 1, false)) { f[0] = 2u; f[1] = 1u; }
                if (f[4] > 1u && reads_tex(f[4], f + 5, true))  { f[4] = 2u; f[5] = 1u; }
            }
            if (pk.ff[i][0] <= 1u) break;
        }
    }
    sh.pkey = Hash(&pk, sizeof(pk));
    const bool alphatest = (s.simple[kMAlphaTestEnable >> 2] != 0u);
    EnsurePixelShader(pk, sh, signed_src, alphatest);
    if (!sh.vs || !sh.ps) return;

    const bool batch_fill_ok = (s.rs[kRsFillMode] == 0u || s.rs[kRsFillMode] == 0x1B02u);
    const bool batch_4strip = (a.topology == Topology::Triangles) && !a.index_count && (a.buffer_count == 1u) &&
                              a.strip && (a.draw_count == 4u) && batch_fill_ok &&
                              (a.buffers[0].src != nullptr) && (a.buffers[0].stride > 0u && a.buffers[0].stride <= 64u);
    const bool batch_trilist = (a.topology == Topology::Triangles) && !a.index_count && (a.buffer_count == 1u) &&
                               !a.strip && a.draw_count >= 3u && a.draw_count <= 96u && (a.draw_count % 3u) == 0u &&
                               (a.buffers[0].src != nullptr) && (a.buffers[0].stride > 0u && a.buffers[0].stride <= 64u);
    const bool is_car_body = game::cheats::IsCarBodyBloomPass();
    const bool can_batch = !is_car_body && (batch_4strip || batch_trilist);

    // Fullscreen city-map sprite quads: bake the fixed-function world transform into the vertices so markers with
    // different world transforms can share one transform-constant block and batch into a single draw. Unlit,
    // unblended fixed-function 4-vertex strips with an XYZ float3 position only; anything else falls back.
    const float* map_world = s.transforms[kTsWorld].data();
    const bool bake_map = game::Opt().map_sprite_batch && in_city_map && batch_4strip && sh.fixed_transform &&
                          (sh.fk.light & 1u) == 0u && s.rs[kRsVertexBlend] == 0u &&
                          (a.elements[0].buffer == 0u) && (a.elements[0].offset == 0u) &&
                          (a.elements[0].format == uint8_t(DXGI_FORMAT_R32G32B32_FLOAT));

    PsoKey k;
    BuildPipelineKey(s, a, sh, k);
    if (batch_4strip) k.topo = uint32_t(Topology::Triangles);
    VkPipeline pipe = EnsurePipeline(k, sh.vs, sh.ps);
    if (!pipe) return;
    if (in_city_map) {
        const uint32_t emit = batch_4strip ? 6u : (a.index_count ? a.index_count : a.draw_count);
        if (a.pretransformed) {
            map_2d_verts_ += emit;
        } else {
            map_3d_verts_ += emit;
        }
        ++map_draws_;
    }
    if (main_scene_3d && IsHiZOccluderDraw(s, a, bounds)) {
        if (hiz_.RasterizeOccluderDraw(a, proj, s.rs[kRsCullMode]) > 0u) {
            ++perf_hiz_occ_draws_;
        }
    }

    // everything uploaded before the rendering: a full ring flushes
    VkDeviceSize need = 2 * kUboRange + 1024;
    for (uint32_t i = 0; i < a.buffer_count; i++) need += a.buffers[i].bytes + 16;
    need += VkDeviceSize(a.index_count) * 4 + 16;
    if (need < kUploadSize / 4 && CurrentFrame().used + need > kUploadSize) Submit(true, false);
    DrawConstants c{};
    FillSurfaceConstants(s, size, c);
    FillFogConstants(s, c);
    FillCombinerConstants(s, c);
    FillTextureConstants(s, stages, c);
    if (sh.fixed_transform) {
        if (bake_map) {
            static const float kMapIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            float map_wv[16], map_full[16];
            ComputeFixedMatricesWorld(s, kMapIdentity, size, map_wv, map_full);
            FillTransformConstants(s, map_wv, map_full, c);
        } else {
            FillTransformConstants(s, fixed_wv, fixed_full, c);
        }
        FillLightConstants(s, sh.fk, c);
    }
    Alloc vc{};
    if (sh.prog) {
        const size_t vsc_bytes = std::clamp<size_t>(size_t(vs_meta.max_vsc_regs) * 16u, 16u, sizeof(s.vsc));
        Frame& cur = CurrentFrame();
        if (cur.has_last_vsc && cur.last_vsc_bytes >= vsc_bytes &&
            std::memcmp(cur.last_vsc.data(), s.vsc.data(), vsc_bytes) == 0) {
            vc = cur.last_vsc_alloc;
            ++perf_vsc_hits_;
        } else {
            vc = ConstantsTrimmed(s.vsc.data(), vsc_bytes);
            Frame& after = CurrentFrame();
            std::memcpy(after.last_vsc.data(), s.vsc.data(), vsc_bytes);
            after.last_vsc_bytes = vsc_bytes;
            after.last_vsc_alloc = vc;
            after.has_last_vsc = true;
        }
    } else {
        Frame& cur = CurrentFrame();
        if (!cur.dummy_vc.cpu) {
            static constexpr float kZeroVsc[4] = {};
            cur.dummy_vc = Constants(kZeroVsc, sizeof(kZeroVsc));
        }
        vc = cur.dummy_vc;
    }
    Alloc dc{};
    {
        Frame& cur = CurrentFrame();
        if (cur.has_last_dc && std::memcmp(&cur.last_dc, &c, sizeof(c)) == 0) {
            dc = cur.last_dc_alloc;
            ++perf_dc_hits_;
        } else {
            dc = Constants(&c, sizeof(c));
            Frame& after = CurrentFrame();
            after.last_dc = c;
            after.last_dc_alloc = dc;
            after.has_last_dc = true;
        }
    }
    const bool clamp_all = AnyStageWraps(s) && CachedUnitTexcoords(a, presents_ + 1, static_bufs_, max_static_buf_entries_);
    const bool fixed = !a.pretransformed && !((s.vs_handle & 1) && s.vs && !s.vs->program.empty());
    const bool audit_log = game::Opt().debug_logging;
    if (audit_log && clamp_all) {
        game::objlog::BumpRenderStat(game::objlog::RenderStat::VkClampUnitUv);
        if (!a.vertices.empty()) {
            game::objlog::LogRenderAuditInfo("VK_CLAMP_INLINE", s.vs_handle,
                                             "pre=%u verts=%u rt0=%u", a.pretransformed ? 1u : 0u,
                                             a.vertex_count, stages.rt[0] ? 1u : 0u);
        }
    }
    VkSampler samplers[4];
    for (int i = 0; i < 4; i++) {
        const bool clamp = clamp_all || (a.pretransformed && stages.rt[i]);
        if (audit_log && s.textures[size_t(i)] && a.pretransformed && stages.rt[i]) {
            game::objlog::BumpRenderStat(game::objlog::RenderStat::VkClampPreRt);
            game::objlog::LogRenderAuditInfo("VK_CLAMP_PRE_RT",
                                             (uint64_t(i) << 32) | (s.ps ? s.ps->handle : 0u),
                                             "st=%d gw=%u ps=0x%X", i, stages.gw[i], s.ps ? s.ps->handle : 0u);
        }
        samplers[i] = s.textures[size_t(i)] ? StageSampler(s, i, stages, clamp, fixed) : point_;
    }
    VkDescriptorSet set = Set(stages.view, samplers);

    const bool use_msaa = (msaa_samples_ > VK_SAMPLE_COUNT_1_BIT) && (draw_rt_ || draw_ds_) &&
                          (!draw_rt_ || bool(draw_rt_->msaa)) && (!draw_ds_ || bool(draw_ds_->msaa));
    Image* rt_att = draw_rt_ ? (use_msaa ? &draw_rt_->msaa : &draw_rt_->img) : nullptr;
    Image* ds_att = draw_ds_ ? (use_msaa ? &draw_ds_->msaa : &draw_ds_->img) : nullptr;
    Image* rt_res = (use_msaa && draw_rt_) ? &draw_rt_->img : nullptr;

    Target& bt = draw_rt_ ? *draw_rt_ : *draw_ds_;
    float W = float(bt.w), H = float(bt.h);
    if (W != float(pre_w) || H != float(pre_h)) {
        ScaledScissorBounds(s, W / size.w, H / size.h, int32_t(W), int32_t(H), sc_x0, sc_y0, sc_x1, sc_y1);
    }
    float bf[4];
    Color(SimpleState(s, kMBlendColor), bf);
    const uint32_t sref = SimpleState(s, kMStencilRef) & 0xFF;

    if (can_batch) {
        const uint32_t stride = a.buffers[0].stride;
        const uint32_t emit_verts = batch_4strip ? 6u : a.draw_count;
        const bool match = batch_active_ && batch_bake_ == bake_map &&
                           batch_pipe_ == pipe && batch_set_ == set &&
                           batch_vc_ == vc.off && batch_dc_ == dc.off &&
                           batch_rt_att_ == rt_att && batch_ds_att_ == ds_att && batch_rt_res_ == rt_res &&
                           batch_vp_w_ == W && batch_vp_h_ == H &&
                           batch_sc_x0_ == sc_x0 && batch_sc_y0_ == sc_y0 &&
                           batch_sc_x1_ == sc_x1 && batch_sc_y1_ == sc_y1 &&
                           std::memcmp(batch_bf_, bf, sizeof(bf)) == 0 &&
                           batch_stencil_ == sref && batch_stride_ == stride &&
                           (batch_verts_ + emit_verts) <= 6144u;
        if (!match) {
            if (batch_active_) FlushBatch();
            batch_active_ = true;
            batch_pipe_ = pipe;
            batch_set_ = set;
            batch_vc_ = vc.off;
            batch_dc_ = dc.off;
            batch_rt_att_ = rt_att;
            batch_ds_att_ = ds_att;
            batch_rt_res_ = rt_res;
            batch_vp_w_ = W;
            batch_vp_h_ = H;
            batch_sc_x0_ = sc_x0;
            batch_sc_y0_ = sc_y0;
            batch_sc_x1_ = sc_x1;
            batch_sc_y1_ = sc_y1;
            std::memcpy(batch_bf_, bf, sizeof(bf));
            batch_stencil_ = sref;
            batch_stride_ = stride;
            batch_bake_ = bake_map;
            batch_verts_ = 0;
        } else {
            ++perf_batch_merged_;
        }
        if (draw_rt_) {
            draw_rt_->drawn = true;
            draw_rt_->draw_gen = ++target_draw_gen_;
        }
        if (draw_ds_) draw_ds_->drawn = true;
        if (!scene_postfx_done_ && !a.pretransformed && draw_rt_ && draw_ds_ &&
            draw_rt_->gw >= guest_w_ && draw_rt_->gh >= guest_h_ &&
            draw_rt_->w == draw_ds_->w && draw_rt_->h == draw_ds_->h && s.rs[kRsZEnable] != 0) {
            scene_rt_ = draw_rt_;
            scene_ds_ = draw_ds_;
            ++scene_3d_draws_;
        }
        const size_t old_bytes = size_t(batch_verts_) * stride;
        const size_t add_bytes = size_t(emit_verts) * stride;
        if (batch_buf_.size() < old_bytes + add_bytes) batch_buf_.resize(std::max<size_t>(old_bytes + add_bytes, 65536u));
        const uint8_t* src_v = a.buffers[0].src;
        uint8_t* dst_v = batch_buf_.data() + old_bytes;
        if (batch_4strip) {
            std::memcpy(dst_v + 0u * stride, src_v + 0u * stride, stride);
            std::memcpy(dst_v + 1u * stride, src_v + 1u * stride, stride);
            std::memcpy(dst_v + 2u * stride, src_v + 2u * stride, stride);
            std::memcpy(dst_v + 3u * stride, src_v + 2u * stride, stride);
            std::memcpy(dst_v + 4u * stride, src_v + 1u * stride, stride);
            std::memcpy(dst_v + 5u * stride, src_v + 3u * stride, stride);
            if (bake_map) {
                auto bake_pos = [&](uint8_t* v) {
                    float px, py, pz;
                    std::memcpy(&px, v + 0, 4);
                    std::memcpy(&py, v + 4, 4);
                    std::memcpy(&pz, v + 8, 4);
                    const float* m = map_world;
                    const float nx = px * m[0] + py * m[4] + pz * m[8] + m[12];
                    const float ny = px * m[1] + py * m[5] + pz * m[9] + m[13];
                    const float nz = px * m[2] + py * m[6] + pz * m[10] + m[14];
                    std::memcpy(v + 0, &nx, 4);
                    std::memcpy(v + 4, &ny, 4);
                    std::memcpy(v + 8, &nz, 4);
                };
                for (uint32_t vi = 0; vi < 6u; ++vi) bake_pos(dst_v + size_t(vi) * stride);
            }
        } else {
            std::memcpy(dst_v, src_v, add_bytes);
        }
        batch_verts_ += emit_verts;
        return;
    }

    if (batch_active_) FlushBatch();

    VkBuffer vbufs[16];
    VkDeviceSize voffs[16];
    const bool raw_guest_verts = a.vertices.empty();
    for (uint32_t i = 0; i < a.buffer_count; i++) {
        const VertexBuffer& b = a.buffers[i];
        const bool can_cache = raw_guest_verts && (b.src != a.gathered[i].data());
        Alloc v = UploadCached(b.src, b.bytes, 16, can_cache);
        vbufs[i] = v.buf;
        voffs[i] = v.off;
    }
    Alloc ib{};
    if (a.index_count) {
        uint32_t ibytes = a.index_count * (a.index16 ? 2 : 4);
        const bool can_cache_ib = a.index16 && a.indices.empty();
        ib = UploadCached(static_cast<const uint8_t*>(a.index_src), ibytes, 4, can_cache_ib);
    }

    // the rendering (bind companion MSAA 2x/4x attachments + automatic hardware resolve when active)
    BeginRender(rt_att, ds_att, rt_res);
    if (draw_rt_) {
        draw_rt_->drawn = true;
        draw_rt_->draw_gen = ++target_draw_gen_;
    }
    if (draw_ds_) draw_ds_->drawn = true;
    if (!scene_postfx_done_ && !a.pretransformed && draw_rt_ && draw_ds_ &&
        draw_rt_->gw >= guest_w_ && draw_rt_->gh >= guest_h_ &&
        draw_rt_->w == draw_ds_->w && draw_rt_->h == draw_ds_->h && s.rs[kRsZEnable] != 0) {
        scene_rt_ = draw_rt_;
        scene_ds_ = draw_ds_;
        ++scene_3d_draws_;
    }
    BindPipeline(pipe);
    BindSet(set, vc.off, dc.off);
    SetViewport(0, 0, W, H);
    SetScissor(sc_x0, sc_y0, sc_x1, sc_y1);
    SetBlend(bf);
    SetStencil(sref);
    if (a.buffer_count) {
        bool same_vb = (cmd_vb_count_ == a.buffer_count) &&
                       std::memcmp(cmd_vbufs_, vbufs, sizeof(VkBuffer) * a.buffer_count) == 0 &&
                       std::memcmp(cmd_voffs_, voffs, sizeof(VkDeviceSize) * a.buffer_count) == 0;
        if (!same_vb) {
            cmd_vb_count_ = a.buffer_count;
            std::memcpy(cmd_vbufs_, vbufs, sizeof(VkBuffer) * a.buffer_count);
            std::memcpy(cmd_voffs_, voffs, sizeof(VkDeviceSize) * a.buffer_count);
            vkCmdBindVertexBuffers(Cb(), 0, a.buffer_count, vbufs, voffs);
        }
    }
    if (a.index_count) {
        const VkIndexType itype = a.index16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
        if (cmd_ib_ != ib.buf || cmd_ib_off_ != ib.off || cmd_ib_type_ != itype) {
            cmd_ib_ = ib.buf;
            cmd_ib_off_ = ib.off;
            cmd_ib_type_ = itype;
            vkCmdBindIndexBuffer(Cb(), ib.buf, ib.off, itype);
        }
        vkCmdDrawIndexed(Cb(), a.index_count, 1, 0, a.base_vertex, 0);
        ++frame_draws_;
        frame_verts_ += a.index_count;
    } else {
        vkCmdDraw(Cb(), a.draw_count, 1, 0, 0);
        ++frame_draws_;
        frame_verts_ += a.draw_count;
    }
    if (is_car_body && !car_mask_built_ && car_mask_draws_.size() < 128u &&
        (game::Opt().bloom || game::Opt().volumetric > 0u) &&
        !a.pretransformed && draw_rt_ && draw_ds_ &&
        draw_rt_->gw >= guest_w_ && draw_rt_->gh >= guest_h_ &&
        draw_rt_->w == draw_ds_->w && draw_rt_->h == draw_ds_->h &&
        s.rs[kRsZEnable] != 0) {
        if (car_mask_rt_ != draw_rt_ || car_mask_ds_ != draw_ds_) {
            car_mask_draws_.clear();
            car_mask_rt_ = draw_rt_;
            car_mask_ds_ = draw_ds_;
        }
        VkPipeline mpipe = EnsureCarMaskPipeline(k, sh.vs);
        if (mpipe) {
            CarMaskDraw md{};
            md.pipe = mpipe;
            md.set = set;
            md.vc_off = vc.off;
            md.dc_off = dc.off;
            md.vp_w = W;
            md.vp_h = H;
            md.sc_x0 = sc_x0;
            md.sc_y0 = sc_y0;
            md.sc_x1 = sc_x1;
            md.sc_y1 = sc_y1;
            md.vb_count = a.buffer_count;
            for (uint32_t i = 0; i < a.buffer_count; ++i) {
                md.vbufs[i] = vbufs[i];
                md.voffs[i] = voffs[i];
            }
            if (a.index_count) {
                md.ib = ib.buf;
                md.ib_off = ib.off;
                md.itype = a.index16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
                md.index_count = a.index_count;
                md.base_vertex = a.base_vertex;
            } else {
                md.draw_count = a.draw_count;
            }
            car_mask_draws_.push_back(md);
        }
    }
}

VkRect2D ScaledRect(const Target& t, int x0, int y0, int x1, int y1) {
    if (!t.gw || !t.gh) return {};
    return ClampScaledRect(float(x0), float(y0), float(x1), float(y1), float(t.w) / t.gw, float(t.h) / t.gh,
                           int32_t(t.w), int32_t(t.h));
}

void VulkanBackend::OnDepthCleared(const Target* ds, uint32_t count, const uint8_t* rects, const Viewport& vp, float z) {
    if (!ds || ds->gw < guest_w_ || ds->gh < guest_h_) return;
    if ((!count || !rects) && vp.x == 0u && vp.y == 0u && vp.w >= ds->gw && vp.h >= ds->gh) {
        hiz_.Reset(z);
        hiz_ds_data_ = hiz_.valid ? ds->data : 0u;
        if (hiz_.valid) ++perf_hiz_resets_;
    } else if (ds->data == hiz_ds_data_) {
        hiz_.Invalidate();
        hiz_ds_data_ = 0u;
    }
}

bool VulkanBackend::IsMainScene3dPass(const State& s, const Assembled& a, GuestExtent size) const {
    if (!hiz_.valid || !draw_rt_ || !draw_ds_ || draw_ds_->data != hiz_ds_data_) return false;
    if (draw_rt_->gw < guest_w_ || draw_rt_->gh < guest_h_) return false;
    if (draw_rt_->w != draw_ds_->w || draw_rt_->h != draw_ds_->h) return false;
    if (s.viewport.x != 0u || s.viewport.y != 0u || s.viewport.w < size.w || s.viewport.h < size.h) return false;
    if (a.pretransformed || s.rs[kRsVertexBlend] != 0u || s.scissor_count || a.topology != Topology::Triangles)
        return false;
    if (!s.rs[kRsZEnable]) return false;
    const uint32_t zfunc = SimpleState(s, kMZFunc);
    return zfunc == 0x201u || zfunc == 0x203u;  // D3DCMP_LESS or D3DCMP_LESSEQUAL
}

bool VulkanBackend::IsHiZOccluderDraw(const State& s, const Assembled& a, const DrawScreenBounds& b) const {
    if (!b.valid || !SimpleState(s, kMZWriteEnable)) return false;
    if (s.rs[kRsStencilEnable] || SimpleState(s, kMSolidOffsetEnable)) return false;
    const uint32_t cull = s.rs[kRsCullMode];
    if (cull != 0x900u && cull != 0x901u) return false;
    if ((SimpleState(s, kMColorWriteEnable) & 0x00FFFFFFu) == 0u) return false;
    if (SimpleState(s, kMBlendEnable)) {
        // Accept mathematically opaque blends (SRC=ONE, DST=ZERO, OP=ADD) common in MC3D world batches.
        if (SimpleState(s, kMSrcBlend) != 1u || SimpleState(s, kMDestBlend) != 0u || SimpleState(s, kMBlendOp) != 0x8006u)
            return false;
    }
    if (SimpleState(s, kMAlphaTestEnable)) {
        const uint32_t afunc = SimpleState(s, kMAlphaFunc);
        const uint32_t aref = SimpleState(s, kMAlphaRef) & 0xFFu;
        if (afunc != 0x207u && !(afunc == 0x206u && aref == 0u)) return false;
    }
    for (int st = 0; st < 4; ++st) {
        if (s.tss[size_t(st)][kTssAlphaKill] == 4u) return false;
    }
    const uint32_t tri_count = DrawTriCount(a);
    if (tri_count == 0u || tri_count > 1536u || a.vertex_count > 4096u) return false;
    if (!b.all_front_w) return tri_count >= 4u;

    const int x0 = std::clamp(int(std::floor(b.min_nx * float(CoarseHiZ::kW))), 0, CoarseHiZ::kW - 1);
    const int x1 = std::clamp(int(std::floor(b.max_nx * float(CoarseHiZ::kW))), 0, CoarseHiZ::kW - 1);
    const int y0 = std::clamp(int(std::floor(b.min_ny * float(CoarseHiZ::kH))), 0, CoarseHiZ::kH - 1);
    const int y1 = std::clamp(int(std::floor(b.max_ny * float(CoarseHiZ::kH))), 0, CoarseHiZ::kH - 1);
    return (x1 - x0 + 1) * (y1 - y0 + 1) >= 6;
}

void VulkanBackend::ClearTarget(Target& t, const State& s, uint32_t count, const uint8_t* rects, uint32_t flags,
                                uint32_t color, float z, uint32_t stencil) {
    std::vector<VkClearRect> rs;
    auto add = [&](const VkRect2D& r) {
        if (r.extent.width && r.extent.height) rs.push_back({r, 0, 1});
    };
    if (count && rects) {
        for (uint32_t i = 0; i < count; i++) {
            int32_t r[4];
            std::memcpy(r, rects + size_t(i) * sizeof(r), sizeof(r));
            const VkRect2D sr = ScaledRect(t, r[0], r[1], r[2], r[3]);
            add(sr);
            if (game::Opt().debug_logging &&
                (sr.offset.x > 0 || sr.offset.y > 0 || sr.extent.width < t.w || sr.extent.height < t.h)) {
                game::objlog::BumpRenderStat(game::objlog::RenderStat::VkSubClears);
                if (t.w != t.gw || t.h != t.gh) {
                    const uint64_t key = (uint64_t(t.w) << 40) ^ (uint64_t(r[0]) << 24) ^ (uint64_t(r[2]) << 8) ^ (flags & 0xFFu);
                    game::objlog::LogRenderAuditInfo(
                        "VK_SUB_CLEAR", key,
                        "tgt=%ux%u->%ux%u guest=(%d,%d,%d,%d) sc=(%d,%d,%u,%u) fl=0x%X col=0x%08X",
                        t.gw, t.gh, t.w, t.h, r[0], r[1], r[2], r[3],
                        sr.offset.x, sr.offset.y, sr.extent.width, sr.extent.height, flags, color);
                }
            }
        }
    } else {
        const auto& v = s.viewport;
        add(ScaledRect(t, int(v.x), int(v.y), int(v.x + v.w), int(v.y + v.h)));
    }
    t.drawn = true;
    if (!t.depth) t.draw_gen = ++target_draw_gen_;
    if (rs.empty()) return;
    VkClearAttachment ca{};
    if (t.depth) {
        ca.aspectMask = ((flags & kClearZ) ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) |
                        ((flags & kClearStencil) && t.img.stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
        if (!ca.aspectMask) return;
        ca.clearValue.depthStencil = {std::clamp(z, 0.0f, 1.0f), stencil & 0xFF};
        BeginRender(nullptr, t.msaa ? &t.msaa : &t.img);
        if (flags & kClearZ) OnDepthCleared(&t, count, rects, s.viewport, z);
    } else {
        // pixels the CPU wrote before this clear go in first, a later upload would paint over the clear
        if (LatchCpuWrite(t)) UploadTarget(t, s.rt);
        // Xbox D3DCLEAR_TARGET_* bits (0x10=R, 0x20=G, 0x40=B, 0x80=A) map 1:1 to Vulkan RGBA write mask bits.
        uint8_t wmask = uint8_t((flags >> 4) & 0xF);
        if (!wmask) return;
        const bool use_msaa = bool(t.msaa);
        Image* rt_att = use_msaa ? &t.msaa : &t.img;
        Image* ds_att = (rendering_ && rend_color_ == rt_att && rend_depth_ &&
                         rend_depth_->w == rt_att->w && rend_depth_->h == rt_att->h &&
                         rend_depth_->samples == rt_att->samples)
                            ? rend_depth_
                            : nullptr;
        if (wmask != 0xF) {
            if (&t == scene_rt_ && !scene_postfx_done_ && scene_3d_draws_ >= 8u &&
                game::Opt().volumetric > 0u) {
                ApplyScenePostFx();
                ds_att = (rendering_ && rend_color_ == rt_att && rend_depth_ &&
                          rend_depth_->w == rt_att->w && rend_depth_->h == rt_att->h &&
                          rend_depth_->samples == rt_att->samples)
                             ? rend_depth_
                             : nullptr;
            }
            float c[4];
            Color(color, c);
            Alloc cb = Constants(c, sizeof(c));
            VkPipeline pipe = FullScreenPipeline(kClearHlsl, "psmain", t.img.fmt,
                                                 ds_att ? ds_att->fmt : VK_FORMAT_UNDEFINED, 0u, wmask,
                                                 use_msaa ? t.msaa.samples : VK_SAMPLE_COUNT_1_BIT, use_msaa);
            if (!pipe) return;
            const VkImageView views[4] = {};
            const VkSampler samplers[4] = {};
            VkDescriptorSet set = Set(views, samplers);
            BeginRender(rt_att, ds_att, use_msaa ? &t.img : nullptr);
            BindPipeline(pipe);
            BindSet(set, cb.off, cb.off);
            SetViewport(0, 0, float(t.w), float(t.h));
            for (const VkClearRect& r : rs) {
                SetScissor(r.rect.offset.x, r.rect.offset.y, r.rect.offset.x + int32_t(r.rect.extent.width),
                           r.rect.offset.y + int32_t(r.rect.extent.height));
                vkCmdDraw(Cb(), 3, 1, 0, 0);
            }
            return;
        }
        if (&t == scene_rt_ && t.gw >= guest_w_ && t.gh >= guest_h_ && count == 0 && !rects) {
            scene_rt_ = nullptr;
            scene_ds_ = nullptr;
            scene_3d_draws_ = 0;
            scene_postfx_done_ = false;
        }
        ca.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        Color(color, ca.clearValue.color.float32);
        BeginRender(rt_att, ds_att, use_msaa ? &t.img : nullptr);
    }
    vkCmdClearAttachments(Cb(), 1, &ca, uint32_t(rs.size()), rs.data());
}

void VulkanBackend::Clear(const State& s, uint32_t count, const uint8_t* rects, uint32_t flags, uint32_t color,
                          float z, uint32_t stencil) {
    Target* rt = (flags & kClearTarget) ? EnsureTarget(s.rt, false) : nullptr;
    if (rt && rt == native_ui_owner_) {
        const auto& v = s.viewport;
        const bool overwrite = ((flags >> 4) & 0xFu) == 0xFu && (!count || !rects) &&
                               v.x == 0 && v.y == 0 && v.w >= rt->gw && v.h >= rt->gh;
        ResumeScene(*rt, overwrite);
    }
    Target* ds = (flags & (kClearZ | kClearStencil)) ? EnsureTarget(s.zs, true) : nullptr;

    // Fast tile-friendly full-screen clear path for Mali-G57: coalesces color + depth/stencil
    // into a single LOAD_OP_CLEAR render pass so the GPU skips full-screen DRAM tile reloads
    // and keeps the render pass open directly for the upcoming Draw() calls.
    const uint8_t wmask = uint8_t((flags >> 4) & 0xF);
    const bool clear_c = (rt != nullptr) && (wmask == 0xF);
    const bool clear_z = (ds != nullptr) && ((flags & kClearZ) != 0);
    const bool clear_s = (ds != nullptr) && ((flags & kClearStencil) != 0) && ds->img.stencil;
    const bool can_coalesce_color = (rt == nullptr) || (wmask == 0xF);
    const bool sizes_match = (!rt || !ds || (rt->w == ds->w && rt->h == ds->h));
    if (((!count && !rects) || (count == 1u && rects)) && can_coalesce_color && sizes_match &&
        (clear_c || clear_z || clear_s)) {
        Target* ref_t = rt ? rt : ds;
        VkRect2D full{};
        if (count == 1u && rects) {
            int32_t r[4];
            std::memcpy(r, rects, sizeof(r));
            full = ScaledRect(*ref_t, r[0], r[1], r[2], r[3]);
        } else {
            const auto& v = s.viewport;
            full = ScaledRect(*ref_t, int(v.x), int(v.y), int(v.x + v.w), int(v.y + v.h));
        }
        if (full.offset.x == 0 && full.offset.y == 0 &&
            full.extent.width == ref_t->w && full.extent.height == ref_t->h) {
            Target* bind_rt = rt;
            if (!bind_rt && ds && s.rt.header) {
                if (Target* cur_rt = FindTarget(s.rt, false);
                    cur_rt && cur_rt->w == ds->w && cur_rt->h == ds->h && DirtyEpoch(cur_rt->data) <= cur_rt->epoch) {
                    bind_rt = cur_rt;
                }
            }
            if (clear_c) {
                rt->epoch = DirtyEpoch(rt->data);
                rt->read.clear();
                rt->drawn = true;
                rt->draw_gen = ++target_draw_gen_;
                if (rt->gw >= guest_w_ && rt->gh >= guest_h_) {
                    scene_rt_ = nullptr;
                    scene_ds_ = nullptr;
                    scene_3d_draws_ = 0;
                    scene_postfx_done_ = false;
                }
            }
            if (clear_z || clear_s) ds->drawn = true;
            float cc[4] = {};
            if (clear_c) Color(color, cc);
            const bool use_msaa = (msaa_samples_ > VK_SAMPLE_COUNT_1_BIT) &&
                                  (!bind_rt || bool(bind_rt->msaa)) &&
                                  (!(clear_z || clear_s) || bool(ds->msaa));
            Image* c_att = bind_rt ? (use_msaa ? &bind_rt->msaa : &bind_rt->img) : nullptr;
            Image* d_att = (clear_z || clear_s) ? (use_msaa ? &ds->msaa : &ds->img) : nullptr;
            Image* c_res = (use_msaa && bind_rt) ? &bind_rt->img : nullptr;
            BeginRenderClear(c_att, d_att, clear_c, cc, clear_z, z, clear_s, stencil, c_res);
            if (clear_z) {
                OnDepthCleared(ds, 0, nullptr,
                               (count == 1u && rects) ? Viewport{0, 0, ds->gw, ds->gh} : s.viewport, z);
            }
            ++perf_clear_coalesced_;
            return;
        }
    }

    for (Target* t : {rt, ds})
        if (t) ClearTarget(*t, s, count, rects, flags, color, z, stencil);
}

void VulkanBackend::Copy(const Surface& src, const Surface& dst, uint32_t count, uint32_t src_rects,
                         uint32_t dst_points) {
    Target* src_t = FindTarget(src, false);
    // pixels the CPU made: the copy happens in memory, textures and targets pick it up from there
    if (!src_t || !src_t->drawn) {
        if (!CopySurfaceMemory(src, dst, count, src_rects, dst_points)) {
            LOG_FIRST(8, "vulkan: CopyRects %08X to %08X skipped", src.data, dst.data);
        } else if (Target* dst_t = FindTarget(dst, false)) {
            UploadTarget(*dst_t, dst);
        }
        return;
    }
    Target* dst_t = EnsureTarget(dst, false);
    src_t = FindTarget(src, false);
    if (!dst_t || !src_t || src_t == dst_t) return;
    Transition(src_t->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    Transition(dst_t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    const float src_scale = float(src_t->w) / float(std::max(1u, src_t->gw));
    const float dst_scale = float(dst_t->w) / float(std::max(1u, dst_t->gw));
    bool listed = count && src_rects;
    uint32_t n = listed ? count : 1;
    const bool same_scale = (src_t->w == dst_t->w && src_t->h == dst_t->h &&
                             src_t->gw == dst_t->gw && src_t->gh == dst_t->gh);
    if (src_t->img.fmt == dst_t->img.fmt && same_scale) {
        std::vector<VkImageCopy> regions;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t l = 0, t = 0, r = std::min(src_t->w, dst_t->w), b = std::min(src_t->h, dst_t->h), dx = 0, dy = 0;
            if (listed) {
                GuestRect g = ReadGuestRect(src_rects, i);
                l = ScaleUnsigned(g.left, dst_scale);
                t = ScaleUnsigned(g.top, dst_scale);
                r = std::min(ScaleUnsigned(g.right, dst_scale), src_t->w);
                b = std::min(ScaleUnsigned(g.bottom, dst_scale), src_t->h);
                dx = l;
                dy = t;
                if (dst_points) {
                    int32_t px, py;
                    ReadGuestPoint(dst_points, i, px, py);
                    dx = ScaleUnsigned(px, dst_scale);
                    dy = ScaleUnsigned(py, dst_scale);
                }
            }
            if (r <= l || b <= t || dx >= dst_t->w || dy >= dst_t->h) continue;
            r = std::min(r, l + dst_t->w - dx);
            b = std::min(b, t + dst_t->h - dy);
            regions.push_back({{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                               {int32_t(l), int32_t(t), 0},
                               {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                               {int32_t(dx), int32_t(dy), 0},
                               {r - l, b - t, 1}});
        }
        if (!regions.empty()) {
            vkCmdCopyImage(Cb(), src_t->img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst_t->img.image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(regions.size()), regions.data());
        }
    } else {
        std::vector<VkImageBlit> blits;
        blits.reserve(n);
        for (uint32_t i = 0; i < n; i++) {
            uint32_t sl = 0, st = 0, sr = src_t->w, sb = src_t->h;
            uint32_t dl = 0, dt = 0, dr = dst_t->w, db = dst_t->h;
            if (listed) {
                GuestRect g = ReadGuestRect(src_rects, i);
                sl = ScaleUnsigned(g.left, src_scale);
                st = ScaleUnsigned(g.top, src_scale);
                sr = std::min(ScaleUnsigned(g.right, src_scale), src_t->w);
                sb = std::min(ScaleUnsigned(g.bottom, src_scale), src_t->h);
                uint32_t dw = ScaleUnsigned(std::max<int32_t>(0, g.right - g.left), dst_scale);
                uint32_t dh = ScaleUnsigned(std::max<int32_t>(0, g.bottom - g.top), dst_scale);
                dl = ScaleUnsigned(g.left, dst_scale);
                dt = ScaleUnsigned(g.top, dst_scale);
                if (dst_points) {
                    int32_t px, py;
                    ReadGuestPoint(dst_points, i, px, py);
                    dl = ScaleUnsigned(px, dst_scale);
                    dt = ScaleUnsigned(py, dst_scale);
                }
                dr = std::min(dl + dw, dst_t->w);
                db = std::min(dt + dh, dst_t->h);
            }
            if (sr <= sl || sb <= st || dr <= dl || db <= dt) continue;
            VkImageBlit b{};
            b.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            b.srcOffsets[0] = {int32_t(sl), int32_t(st), 0};
            b.srcOffsets[1] = {int32_t(sr), int32_t(sb), 1};
            b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            b.dstOffsets[0] = {int32_t(dl), int32_t(dt), 0};
            b.dstOffsets[1] = {int32_t(dr), int32_t(db), 1};
            blits.push_back(b);
        }
        if (!blits.empty()) {
            vkCmdBlitImage(Cb(), src_t->img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst_t->img.image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(blits.size()), blits.data(),
                           same_scale ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
        }
    }
    dst_t->drawn = true;
    dst_t->draw_gen = ++target_draw_gen_;
}

// ---- read-backs

void VulkanBackend::Sync(uint32_t data, uint32_t) {
    auto it = targets_.find(TargetMapKey(data, false));
    if (it == targets_.end() || !it->second.drawn) return;
    Target& t = it->second;
    Image down;
    Image* src = CopySource(t, down);
    std::vector<uint8_t> px;
    bool ok = src && ReadBack(*src, t.gw, t.gh, px);
    Destroy(down);  // ReadBack waited for the GPU
    if (!ok) return;
    uint32_t pitch = GuestPitch(t.gw);
    uint8_t* guest = static_cast<uint8_t*>(kernel::HostPtr(data));
    for (uint32_t y = 0; y < t.gh; y++) std::memcpy(guest + size_t(y) * pitch, &px[size_t(y) * t.gw * 4], t.gw * 4);
    t.read = std::move(px);
    t.drawn = false;
    t.sig = MemSig(t.data, t.bytes);
}

void VulkanBackend::SyncLate(uint32_t data) {
    if (!DeliverLate(data)) Sync(data, 0);
    RecordLate(data);
}

bool VulkanBackend::DeliverLate(uint32_t data) {
    std::lock_guard lock(late_lock_);
    auto it = late_.find(data);
    if (it == late_.end()) return false;
    Late& l = it->second;
    uint64_t done = Completed(), now = presents_seen_.load();
    int best = -1;
    for (int i = 0; i < kFrames; i++) {
        bool finished = l.fence[i] && l.fence[i] <= done;
        bool recent = now - l.frame[i] <= uint64_t(kFrames) + 1;
        if (finished && recent && (best < 0 || l.fence[i] > l.fence[best])) best = i;
    }
    if (best < 0) return false;
    if (l.fence[best] > l.delivered) {
        const uint8_t* p = l.rb[best].mem.map;
        uint32_t pitch = GuestPitch(l.gw);
        uint8_t* dst = static_cast<uint8_t*>(kernel::HostPtr(data));
        for (uint32_t y = 0; y < l.gh; y++) std::memcpy(dst + size_t(y) * pitch, p + size_t(y) * l.gw * 4, l.gw * 4);
        l.delivered = l.fence[best];
    }
    return true;
}

void VulkanBackend::RecordLate(uint32_t data) {
    auto it = targets_.find(TargetMapKey(data, false));
    if (it == targets_.end()) return;
    Target& t = it->second;
    t.sig = MemSig(t.data, t.bytes);
    t.read.clear();
    std::lock_guard lock(late_lock_);
    Late& l = late_[data];
    if (l.gw != t.gw || l.gh != t.gh) {
        for (Buffer& b : l.rb) Retire(b);
        Retire(l.down);
        l = Late{};
        l.gw = t.gw;
        l.gh = t.gh;
    }
    uint32_t slot = l.next;
    if (l.fence[slot] > Completed()) return;
    Image* src = CopySource(t, l.down);
    if (!src) return;
    if (!l.rb[slot].buf && !CreateBuffer(l.rb[slot], VkDeviceSize(t.gw) * t.gh * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true))
        return;
    EndRender();
    VkBufferImageCopy c{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {t.gw, t.gh, 1}};
    vkCmdCopyImageToBuffer(Cb(), src->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, l.rb[slot].buf, 1, &c);
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(Cb(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
    l.fence[slot] = value_ + 1;  // the next Submit carries it
    l.frame[slot] = presents_;
    l.next = (slot + 1) % kFrames;
}

// ---- present

// the swap chain made again when Android gave a new window, the size or vsync changed; the surface too when the
// window is new, lost, or could not be made last time. false: nothing to show on, the frame is dropped
void VulkanBackend::UpdateWindowFrameRate() {
    if (!current_anw_) return;
    const uint32_t cap = app::Get().fps_cap;
    const float display_hz = host::DisplayRefreshHz();
    float want_hz = 60.0f;
    bool fixed = true;
    if (cap == app::kFpsCapRefresh) {
        want_hz = (display_hz > 1.0f) ? display_hz : 60.0f;
    } else if (cap > 0u) {
        want_hz = float(cap);
    } else {
        want_hz = (display_hz >= 60.0f) ? display_hz : 120.0f;
        fixed = false;
    }
    surface_sync::NotifyWindow(current_anw_, want_hz, fixed);
}

void VulkanBackend::CheckSwapchainSuboptimal() {
    if (!surface_) return;
    VkSurfaceCapabilitiesKHR caps{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(pd_, surface_, &caps) != VK_SUCCESS) return;
    VkSurfaceTransformFlagBitsKHR pre_transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    VkExtent2D phys_extent{};
    uint32_t log_w = 0u, log_h = 0u;
    if (!ResolveSwapGeometry(caps, pre_transform, phys_extent, log_w, log_h)) return;
    if (pre_transform != swap_pre_transform_ || phys_extent.width != swap_extent_.width ||
        phys_extent.height != swap_extent_.height) {
        swap_stale_ = true;
    }
}

void VulkanBackend::PollDisplayTiming() {
    if (!display_timing_ok_ || !get_past_timing_ || !swap_) return;
    uint32_t count = 0;
    if (get_past_timing_(dev_, swap_, &count, nullptr) != VK_SUCCESS || count == 0u) return;
    std::array<VkPastPresentationTimingGOOGLE, 16> timings{};
    uint32_t n = std::min<uint32_t>(count, uint32_t(timings.size()));
    if (get_past_timing_(dev_, swap_, &n, timings.data()) == VK_SUCCESS && n > 0u) {
        const VkPastPresentationTimingGOOGLE& latest = timings[n - 1u];
        surface_sync::ReportPresentTiming(latest.actualPresentTime, display_refresh_ns_);
    }
}

bool VulkanBackend::AcquireImage(uint32_t& index) {
    if (!host::Foreground()) return false;
    if (!surface_ || surface_lost_ || host::SurfaceEpoch() != surface_epoch_) {
        if (surface_) LOGI("vulkan: new surface (%s)", surface_lost_ ? "lost" : "new window");
        DestroySwapchain();
        if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
        current_anw_ = nullptr;
        swap_logical_w_ = swap_logical_h_ = 0u;
        if (!CreateSurface()) return false;
        swap_stale_ = true;
    }
    int w, h;
    host::WindowPixels(w, h);
    const uint32_t resize_epoch = host::WindowResizeEpoch();
    if (swap_ && !swap_stale_ &&
        (resize_epoch != window_resize_epoch_ || (presents_ < 60u && (presents_ % 20u) == 0u))) {
        window_resize_epoch_ = resize_epoch;
        VkSurfaceCapabilitiesKHR caps{};
        if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(pd_, surface_, &caps) == VK_SUCCESS) {
            VkSurfaceTransformFlagBitsKHR pre_transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
            VkExtent2D phys_extent{};
            uint32_t log_w = 0u, log_h = 0u;
            if (ResolveSwapGeometry(caps, pre_transform, phys_extent, log_w, log_h, is_panvk_) &&
                (pre_transform != swap_pre_transform_ || phys_extent.width != swap_extent_.width ||
                 phys_extent.height != swap_extent_.height)) {
                w = int(log_w);
                h = int(log_h);
                swap_stale_ = true;
            }
        }
    }
    if (!swap_ || swap_stale_ || uint32_t(w) != swap_logical_w_ || uint32_t(h) != swap_logical_h_ ||
        app::Get().vsync != vsync_) {
        if (!CreateSwapchain()) return false;
    }
    // a bounded wait: a window Android is taking away may never hand an image back
    constexpr uint64_t kAcquireTimeout = 500'000'000;
    for (int tries = 0; tries < 2; tries++) {
        VkResult r = vkAcquireNextImageKHR(dev_, swap_, kAcquireTimeout, CurrentFrame().acquire, VK_NULL_HANDLE, &index);
        if (r == VK_SUCCESS) return true;
        if (r == VK_SUBOPTIMAL_KHR) {
            CheckSwapchainSuboptimal();
            return true;
        }
        if (r == VK_TIMEOUT || r == VK_NOT_READY) {
            if (acquire_fail_logs_ < 16u || (acquire_fail_logs_ % 60u) == 0u) {
                vkdrv::LogDriver("[WARN] [ACQUIRE] vkAcquireNextImageKHR returned %d (count=%u)",
                                 int(r), acquire_fail_logs_ + 1u);
            }
            ++acquire_fail_logs_;
            return false;
        }
        if (r == VK_ERROR_SURFACE_LOST_KHR) {
            vkdrv::LogDriver("[WARN] [ACQUIRE] VK_ERROR_SURFACE_LOST_KHR — scheduling surface recreate");
            surface_lost_ = true;
            return false;
        }
        if (r != VK_ERROR_OUT_OF_DATE_KHR) {
            vkdrv::LogDriver("[ERROR] [ACQUIRE] vkAcquireNextImageKHR failed (VkResult=%d)", int(r));
            return false;
        }
        if (!CreateSwapchain()) return false;
    }
    return false;
}

bool VulkanBackend::EnsurePostFxTargets(uint32_t w, uint32_t h) {
    // Cap volumetric PostFX targets at <= 240p / 120p so native 100% scale keeps crisp 3D/HUD
    // without paying 5x-10x fragment shader fillrate for blurry radial light shafts.
    uint32_t hw = std::max(1u, w / 2u);
    uint32_t hh = std::max(1u, h / 2u);
    if (hh > 240u) {
        hw = std::max(1u, uint32_t(std::lround(double(hw) * (240.0 / double(hh)))));
        hh = 240u;
    }
    const VkImageUsageFlags fx_usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (!fx_half_a_ || fx_half_a_.w != hw || fx_half_a_.h != hh || fx_half_a_.fmt != postfx_fmt_) {
        Retire(fx_half_a_);
        if (!CreateImage(fx_half_a_, postfx_fmt_, hw, hh, 1, 1, 1, fx_usage, VK_IMAGE_VIEW_TYPE_2D)) return false;
    }
    const uint32_t qw = std::max(1u, hw / 2u);
    const uint32_t qh = std::max(1u, hh / 2u);
    if (!fx_vol_ || fx_vol_.w != qw || fx_vol_.h != qh || fx_vol_.fmt != color_fmt_) {
        Retire(fx_vol_);
        if (!CreateImage(fx_vol_, color_fmt_, qw, qh, 1, 1, 1, fx_usage, VK_IMAGE_VIEW_TYPE_2D)) return false;
    }
    return true;
}

bool VulkanBackend::EnsureCarMaskTargets(uint32_t w, uint32_t h, bool use_msaa, VkSampleCountFlagBits samples) {
    if (!car_mask_fmt_checked_) {
        car_mask_fmt_checked_ = true;
        VkFormatProperties fp{};
        vkGetPhysicalDeviceFormatProperties(pd_, VK_FORMAT_R8_UNORM, &fp);
        constexpr VkFormatFeatureFlags kNeed =
            VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        car_mask_fmt_ = ((fp.optimalTilingFeatures & kNeed) == kNeed) ? VK_FORMAT_R8_UNORM : color_fmt_;
    }
    const VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (!car_mask_ || car_mask_.w != w || car_mask_.h != h || car_mask_.fmt != car_mask_fmt_) {
        Retire(car_mask_);
        if (!CreateImage(car_mask_, car_mask_fmt_, w, h, 1, 1, 1, usage, VK_IMAGE_VIEW_TYPE_2D)) return false;
    }
    if (use_msaa) {
        if (!car_mask_msaa_ || car_mask_msaa_.w != w || car_mask_msaa_.h != h ||
            car_mask_msaa_.fmt != car_mask_fmt_ || car_mask_msaa_.samples != samples) {
            Retire(car_mask_msaa_);
            if (!CreateImage(car_mask_msaa_, car_mask_fmt_, w, h, 1, 1, 1,
                             VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_VIEW_TYPE_2D, false, samples))
                return false;
        }
    } else if (car_mask_msaa_) {
        Retire(car_mask_msaa_);
    }
    return true;
}

VkPipeline VulkanBackend::EnsureCarMaskPipeline(const PsoKey& k, VkShaderModule vs) {
    if (!car_mask_fmt_checked_) {
        car_mask_fmt_checked_ = true;
        VkFormatProperties fp{};
        vkGetPhysicalDeviceFormatProperties(pd_, VK_FORMAT_R8_UNORM, &fp);
        constexpr VkFormatFeatureFlags kNeed =
            VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        car_mask_fmt_ = ((fp.optimalTilingFeatures & kNeed) == kNeed) ? VK_FORMAT_R8_UNORM : color_fmt_;
    }
    if (!car_mask_ps_) {
        car_mask_ps_ = Module(kCarMaskPsHlsl, "main", vkshader::Stage::Pixel, car_mask_ps_hash_);
        if (!car_mask_ps_) return VK_NULL_HANDLE;
    }
    PsoKey mk = k;
    mk.ps = car_mask_ps_hash_;
    mk.rtfmt = uint32_t(car_mask_fmt_);
    mk.has_rt = 1;
    mk.has_ds = 1;
    mk.blend = 0;
    mk.wmask = (car_mask_fmt_ == VK_FORMAT_R8_UNORM) ? 0x1u : 0xFu;
    mk.zen = 1;
    mk.zwrite = 0;
    mk.zfunc = 0x202u;  // D3DCMP_EQUAL against scene_ds_
    mk.sten = 0;
    return EnsurePipeline(mk, vs, car_mask_ps_, false);
}

void VulkanBackend::BuildCarMask() {
    if (car_mask_built_ || car_mask_draws_.empty() || !scene_rt_ || !scene_ds_) return;
    if (car_mask_rt_ != scene_rt_ || car_mask_ds_ != scene_ds_) return;
    Image* ds_att = (msaa_samples_ > VK_SAMPLE_COUNT_1_BIT && scene_ds_->msaa) ? &scene_ds_->msaa : &scene_ds_->img;
    const bool use_msaa = (ds_att->samples > VK_SAMPLE_COUNT_1_BIT);
    if (!EnsureCarMaskTargets(scene_rt_->w, scene_rt_->h, use_msaa, ds_att->samples)) return;
    Image* mask_att = use_msaa ? &car_mask_msaa_ : &car_mask_;
    Image* mask_res = use_msaa ? &car_mask_ : nullptr;
    EndRender();
    const float zero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    BeginRenderClear(mask_att, ds_att, true, zero, false, 1.0f, false, 0u, mask_res);
    for (const CarMaskDraw& d : car_mask_draws_) {
        BindPipeline(d.pipe);
        BindSet(d.set, d.vc_off, d.dc_off);
        SetViewport(0, 0, d.vp_w, d.vp_h);
        SetScissor(d.sc_x0, d.sc_y0, d.sc_x1, d.sc_y1);
        if (d.vb_count) {
            cmd_vb_count_ = 0;
            vkCmdBindVertexBuffers(Cb(), 0, d.vb_count, d.vbufs, d.voffs);
        }
        if (d.index_count) {
            cmd_ib_ = VK_NULL_HANDLE;
            vkCmdBindIndexBuffer(Cb(), d.ib, d.ib_off, d.itype);
            vkCmdDrawIndexed(Cb(), d.index_count, 1, 0, d.base_vertex, 0);
        } else {
            vkCmdDraw(Cb(), d.draw_count, 1, 0, 0);
        }
    }
    EndRender();
    Transition(car_mask_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    car_mask_built_ = true;
}

VkImageView VulkanBackend::MaskBloomSource(VkImageView src_view) {
    BuildCarMask();
    if (!car_mask_built_ || !car_mask_.view || !scene_rt_) return src_view;
    const uint32_t w = scene_rt_->w;
    const uint32_t h = scene_rt_->h;
    const VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (!bloom_masked_rt_ || bloom_masked_rt_.w != w || bloom_masked_rt_.h != h ||
        bloom_masked_rt_.fmt != scene_rt_->img.fmt) {
        Retire(bloom_masked_rt_);
        if (!CreateImage(bloom_masked_rt_, scene_rt_->img.fmt, w, h, 1, 1, 1, usage, VK_IMAGE_VIEW_TYPE_2D)) {
            return src_view;
        }
    }
    EndRender();
    VkPipeline pipe = FullScreenPipeline(kCarMaskCopyHlsl, "psmain", bloom_masked_rt_.fmt, VK_FORMAT_UNDEFINED, 0u);
    if (!pipe) return src_view;
    const VkImageView views[4] = {src_view, car_mask_.view, VK_NULL_HANDLE, VK_NULL_HANDLE};
    const VkSampler samplers[4] = {linear_, point_, point_, point_};
    VkDescriptorSet set = Set(views, samplers);
    float pc[8] = {0, 0, 1, 1, 0, 0, 0, 0};
    Alloc cb = Constants(pc, sizeof(pc));
    BeginRender(&bloom_masked_rt_, nullptr, nullptr, true);
    BindPipeline(pipe);
    BindSet(set, cb.off, cb.off);
    SetViewport(0, 0, float(w), float(h));
    SetScissor(0, 0, int32_t(w), int32_t(h));
    vkCmdDraw(Cb(), 3, 1, 0, 0);
    EndRender();
    Transition(bloom_masked_rt_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    return bloom_masked_rt_.view;
}

void VulkanBackend::ApplyScenePostFx() {
    if (!scene_rt_ || !scene_ds_ || scene_3d_draws_ < 8u || scene_postfx_done_) return;
    scene_postfx_done_ = true;

    const auto ctx = static_cast<game::UiContext>(game::Telemetry().ui_context.load(std::memory_order_relaxed));
    if (ctx == game::UiContext::Loading || ctx == game::UiContext::FmvUnskippable ||
        ctx == game::UiContext::FmvSkippable ||
        game::Telemetry().in_city_map.load(std::memory_order_relaxed)) {
        return;
    }

    const uint32_t vol = std::min(game::Opt().volumetric, 2u);
    if (vol == 0u) return;

    Image& depth_src = (scene_ds_->msaa && scene_ds_->msaa.view) ? scene_ds_->msaa : scene_ds_->img;
    if (!scene_rt_->img.view || !depth_src.view) return;
    const bool msaa_depth = (depth_src.samples > VK_SAMPLE_COUNT_1_BIT);

    if (!EnsurePostFxTargets(scene_rt_->w, scene_rt_->h)) return;
    if (!car_mask_draws_.empty()) BuildCarMask();
    const VkImageView car_mask_view = (car_mask_built_ && car_mask_.view) ? car_mask_.view : dummy_[0].view;
    game::objlog::BumpRenderStat(game::objlog::RenderStat::VkPostFxPasses);
    vk_perf::RecordPostFxPass();

    EndRender();
    Transition(scene_rt_->img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    Transition(depth_src, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    // 1. Shared half-res scene + depth capture pass (car body color zeroed, depth preserved for occlusion)
    {
        float pc[8] = {0, 0, 1, 1, float(depth_src.w), float(depth_src.h), 0, 0};
        Alloc cb = Constants(pc, sizeof(pc));
        VkPipeline prep = FullScreenPipeline(msaa_depth ? kPostPrepareMsaaHlsl : kPostPrepare1xHlsl, "psmain",
                                             fx_half_a_.fmt, VK_FORMAT_UNDEFINED, 0u);
        if (!prep) return;
        const VkImageView views[4] = {scene_rt_->img.view, depth_src.view, car_mask_view, VK_NULL_HANDLE};
        const VkSampler samplers[4] = {linear_, point_, point_, point_};
        VkDescriptorSet set = Set(views, samplers);
        BeginRender(&fx_half_a_, nullptr, nullptr, true);
        BindPipeline(prep);
        BindSet(set, cb.off, cb.off);
        SetViewport(0, 0, float(fx_half_a_.w), float(fx_half_a_.h));
        SetScissor(0, 0, int32_t(fx_half_a_.w), int32_t(fx_half_a_.h));
        vkCmdDraw(Cb(), 3, 1, 0, 0);
    }

    const bool rt_msaa = bool(scene_rt_->msaa);
    Image* rt_att = rt_msaa ? &scene_rt_->msaa : &scene_rt_->img;
    Image* rt_res = rt_msaa ? &scene_rt_->img : nullptr;
    const VkSampleCountFlagBits rt_samples = rt_msaa ? scene_rt_->msaa.samples : VK_SAMPLE_COUNT_1_BIT;

    // 2. Volumetric Lighting (quarter-res depth-occluded crepuscular shafts + night haze -> additive composite)
    {
        const bool high_vol = (vol >= 2u);
        Transition(fx_half_a_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        const float secs = std::fmod(
            std::chrono::duration<float>(std::chrono::steady_clock::now().time_since_epoch()).count(), 1000.0f);
        float vc[8] = {0, 0, 1, 1, 1.0f / float(fx_half_a_.w), 1.0f / float(fx_half_a_.h),
                       high_vol ? 1.00f : 0.72f, secs};
        Alloc cb = Constants(vc, sizeof(vc));
        const std::string& vsrc = VolumetricHlsl(high_vol);
        VkPipeline vpipe = FullScreenPipeline(vsrc.c_str(), "psmain", fx_vol_.fmt, VK_FORMAT_UNDEFINED, 0u);
        if (vpipe) {
            const VkImageView views[4] = {fx_half_a_.view, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE};
            const VkSampler samplers[4] = {linear_, point_, point_, point_};
            VkDescriptorSet set = Set(views, samplers);
            BeginRender(&fx_vol_, nullptr, nullptr, true);
            BindPipeline(vpipe);
            BindSet(set, cb.off, cb.off);
            SetViewport(0, 0, float(fx_vol_.w), float(fx_vol_.h));
            SetScissor(0, 0, int32_t(fx_vol_.w), int32_t(fx_vol_.h));
            vkCmdDraw(Cb(), 3, 1, 0, 0);

            Transition(fx_vol_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            float cc[8] = {0, 0, 1, 1, 1.0f / float(fx_vol_.w), 1.0f / float(fx_vol_.h), 0, 0};
            Alloc ccb = Constants(cc, sizeof(cc));
            VkPipeline cpipe = FullScreenPipeline(kVolCompositeHlsl, "psmain", scene_rt_->img.fmt,
                                                  VK_FORMAT_UNDEFINED, 3u, 0xF, rt_samples, rt_msaa);
            if (cpipe) {
                const VkImageView cviews[4] = {fx_vol_.view, car_mask_view, VK_NULL_HANDLE, VK_NULL_HANDLE};
                VkDescriptorSet cset = Set(cviews, samplers);
                BeginRender(rt_att, nullptr, rt_res);
                BindPipeline(cpipe);
                BindSet(cset, ccb.off, ccb.off);
                SetViewport(0, 0, float(scene_rt_->w), float(scene_rt_->h));
                SetScissor(0, 0, int32_t(scene_rt_->w), int32_t(scene_rt_->h));
                vkCmdDraw(Cb(), 3, 1, 0, 0);
            }
        }
    }

    EndRender();
}

void VulkanBackend::DrawFrame(Target* t, uint32_t index) {
    // Build & upload batched 2D touch overlay vertex buffers BEFORE swapchain barrier & render pass!
    const float w = float(swap_logical_w_), h = float(swap_logical_h_);
    PrepareUi(w, h);
    VkCommandBuffer cb = Cb();
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = swap_images_[index];
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &b);
    // the frame letterboxed to the game's aspect over black
    float aspect = game::Aspect();
    float vw = std::min(w, h * aspect), vh = vw / aspect;
    uint32_t filter = std::min(game::Opt().screen_filter, 8u);
    uint32_t crt = filter <= 2 ? filter : 0;
    bool fxaa = game::Opt().anti_aliasing == 1, ssaa = game::Opt().anti_aliasing == 4;
    // opts.z: the taps a side over each screen pixel, 2 averaging SSAA's samples
    float c[24] = {0, 0, 1, 1, gamma_ ? 1.0f : 0.0f, 0, ssaa ? 2.0f : 1.0f, 1};
    c[20] = 0.0f;
    c[21] = fxaa ? 1.0f : 0.0f;
    if (t) {
        // a texel of the frame, seconds that wrap before a float loses them, the colour look (4 vibrant on)
        using clock = std::chrono::steady_clock;
        float secs = std::fmod(std::chrono::duration<float>(clock::now().time_since_epoch()).count(), 1000.0f);
        float src[4] = {1.0f / float(t->img.w), 1.0f / float(t->img.h), secs, float(filter >= 4 ? filter - 4 : 0)};
        std::memcpy(c + 16, src, sizeof(src));
    }
    if (crt) {
        // light, then strong: the gaps' darkness, the curve, the mask's dimming, the corners' shade
        constexpr float kGap[] = {0.35f, 0.6f};
        constexpr float kCurve[] = {0.02f, 0.045f};
        constexpr float kMask[] = {0.15f, 0.3f};
        constexpr float kCorner[] = {0.1f, 0.2f};
        int k = int(crt) - 1;
        // the game's lines, as many screen pixels each as come nearest
        float per = std::max(1.0f, std::round(vh / float(guest_h_)));
        float lines = std::floor(vh / per);
        // on average a line keeps 1 - gap / 2 and the mask 1 - 2 mask / 3: that much taken back, most of it
        float kept = (1 - kGap[k] / 2) * (1 - 2 * kMask[k] / 3);
        float rest[8] = {lines, kGap[k], kCurve[k], kMask[k], kCorner[k], 1 + (1 / kept - 1) * 0.8f, 0, 0};
        std::memcpy(c + 8, rest, sizeof(rest));
    }
    Alloc cbuf = Constants(c, sizeof(c));
    VkPipeline pipe = VK_NULL_HANDLE;
    if (t) {
        const bool use_filter = (filter != 0u || fxaa);
        const uint32_t kind = use_filter ? (crt ? 1u : (filter == 3 ? 2u : (filter ? 3u : 0u))) : 4u;
        const uint32_t mode = filter >= 4 ? (filter - 4) : 0u;
        const uint64_t fkey = uint64_t(swap_fmt_) << 16 | kind | (mode << 4) |
                              (gamma_ ? 0x100u : 0u) | (ssaa ? 0x200u : 0u) | (fxaa ? 0x400u : 0u) |
                              (uint64_t(swap_rot_mode_) << 12);
        if (present_pipe_ != VK_NULL_HANDLE && present_pipe_key_ == fkey) {
            pipe = present_pipe_;
        } else {
            if (use_filter) {
                const std::string& fsrc = FilterHlsl(kind, mode, gamma_, fxaa, swap_rot_mode_);
                pipe = FullScreenPipeline(fsrc.c_str(), "psmain", swap_fmt_, VK_FORMAT_UNDEFINED, 0u);
            } else {
                const std::string& bsrc = SwapBlitHlsl(swap_rot_mode_, ssaa, gamma_);
                pipe = FullScreenPipeline(bsrc.c_str(), "psmain", swap_fmt_, VK_FORMAT_UNDEFINED, 0u);
            }
            present_pipe_key_ = fkey;
            present_pipe_ = pipe;
        }
    }
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (pipe) {
        Transition(t->img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        Transition(lut_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        const VkImageView views[4] = {t->img.view, lut_.view, VK_NULL_HANDLE, VK_NULL_HANDLE};
        const VkSampler samplers[4] = {linear_, point_, point_, point_};
        set = Set(views, samplers);
    }
    const bool full_cover = (pipe != VK_NULL_HANDLE) && (vw >= w - 1.0f) && (vh >= h - 1.0f);
    VkRenderingAttachmentInfoKHR ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR};
    ca.imageView = swap_views_[index];
    ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = full_cover ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_CLEAR;
    ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    ca.clearValue.color = {{0, 0, 0, 1}};
    VkRenderingInfoKHR ri{VK_STRUCTURE_TYPE_RENDERING_INFO_KHR};
    ri.renderArea = {{0, 0}, swap_extent_};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &ca;
    if (dynamic_) {
        begin_rendering_(cb, &ri);
    } else {
        VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        bi.renderPass = Pass(swap_fmt_, VK_FORMAT_UNDEFINED, !full_cover, false, VK_SAMPLE_COUNT_1_BIT, false, full_cover);
        bi.framebuffer = Framebuffer(swap_fmt_, VK_FORMAT_UNDEFINED, swap_views_[index], VK_NULL_HANDLE,
                                     swap_extent_.width, swap_extent_.height);
        bi.renderArea = ri.renderArea;
        bi.clearValueCount = full_cover ? 0u : 1u;
        bi.pClearValues = full_cover ? nullptr : &ca.clearValue;
        vkCmdBeginRenderPass(cb, &bi, VK_SUBPASS_CONTENTS_INLINE);
    }
    if (pipe) {
        float px = 0.0f, py = 0.0f, pw = vw, ph = vh;
        RotateSwapRect(swap_rot_mode_, w, h, (w - vw) * 0.5f, (h - vh) * 0.5f, vw, vh, px, py, pw, ph);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        BindSet(set, cbuf.off, cbuf.off);
        SetViewport(px, py, pw, ph);
        SetScissor(0, 0, int32_t(swap_extent_.width), int32_t(swap_extent_.height));
        vkCmdDraw(cb, 3, 1, 0, 0);
    }
    RenderUi();
    if (dynamic_)
        end_rendering_(cb);
    else
        vkCmdEndRenderPass(cb);
    b.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    b.dstAccessMask = 0;
    b.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0,
                         nullptr, 0, nullptr, 1, &b);
}

void VulkanBackend::PrepareUi(float w, float h) {
    if (app::kGame.ui) app::kGame.ui(fps_);
    ui_quads_.clear();
    ui_tex_verts_.clear();
    ui_sdf_verts_.clear();
    ui_runs_.clear();
    ui_tex_alloc_ = {};
    ui_sdf_alloc_ = {};
    nav_trig_alloc_ = {};
    nav_icon_draws_.clear();

    // Prepare HD Xbox/PlayStation icon quads for any navsys_x.xbck vector prompt buttons captured this frame.
    {
        auto& tel = game::Telemetry();
        std::vector<game::TouchTelemetry::NavVectorIcon> icons;
        {
            std::lock_guard<std::mutex> lock(tel.nav_icons_lock);
            icons.swap(tel.nav_icons);
        }
        if (!icons.empty() && w > 1.0f && h > 1.0f) {
            const float aspect = game::Aspect();
            const float vw = std::min(w, h * aspect);
            const float vh = vw / aspect;
            const float vp_x = (w - vw) * 0.5f;
            const float vp_y = (h - vh) * 0.5f;
            const float inv_w = 2.0f / w;
            const float inv_h = 2.0f / h;
            std::vector<OverlayTexVert> verts;
            verts.reserve(icons.size() * 12u);
            auto push_quad = [&](int8_t bid, float qx0, float qy0, float qx1, float qy1) {
                const uint32_t first = uint32_t(verts.size());
                const float nx0 = qx0 * inv_w - 1.0f;
                const float nx1 = qx1 * inv_w - 1.0f;
                const float ny0 = 1.0f - qy0 * inv_h;
                const float ny1 = 1.0f - qy1 * inv_h;
                auto emit = [&](float lx, float ly, float u, float v) {
                    float rx = 0.0f, ry = 0.0f;
                    RotateNdc(swap_rot_mode_, lx, ly, rx, ry);
                    verts.push_back({rx, ry, u, v, 1.0f, 1.0f, 1.0f, 1.0f});
                };
                emit(nx0, ny0, 0.0f, 0.0f);
                emit(nx1, ny0, 1.0f, 0.0f);
                emit(nx0, ny1, 0.0f, 1.0f);
                emit(nx1, ny0, 1.0f, 0.0f);
                emit(nx1, ny1, 1.0f, 1.0f);
                emit(nx0, ny1, 0.0f, 1.0f);
                nav_icon_draws_.push_back({bid, first});
            };
            for (const auto& ic : icons) {
                const float sx0 = vp_x + (ic.nx0 * 0.5f + 0.5f) * vw;
                const float sx1 = vp_x + (ic.nx1 * 0.5f + 0.5f) * vw;
                const float sy0 = vp_y + (0.5f - ic.ny1 * 0.5f) * vh;
                const float sy1 = vp_y + (0.5f - ic.ny0 * 0.5f) * vh;
                const float box_w = sx1 - sx0;
                const float box_h = sy1 - sy0;
                const float cx = (sx0 + sx1) * 0.5f;
                const float cy = (sy0 + sy1) * 0.5f;
                if (ic.btn_id2 >= 0) {
                    const float icon_sz = std::max(box_h * 1.15f, std::min(box_w * 0.48f, box_h * 1.35f));
                    const float gap = icon_sz * 0.10f;
                    push_quad(ic.btn_id, cx - gap * 0.5f - icon_sz, cy - icon_sz * 0.5f, cx - gap * 0.5f, cy + icon_sz * 0.5f);
                    push_quad(ic.btn_id2, cx + gap * 0.5f, cy - icon_sz * 0.5f, cx + gap * 0.5f + icon_sz, cy + icon_sz * 0.5f);
                } else {
                    const float icon_sz = std::clamp(std::max(box_w, box_h) * 1.12f, vh * 0.030f, vh * 0.065f);
                    push_quad(ic.btn_id, cx - icon_sz * 0.5f, cy - icon_sz * 0.5f, cx + icon_sz * 0.5f, cy + icon_sz * 0.5f);
                }
            }
            if (!verts.empty()) {
                const size_t bytes = verts.size() * sizeof(OverlayTexVert);
                nav_trig_alloc_ = Upload(bytes, 16);
                if (nav_trig_alloc_.cpu) std::memcpy(nav_trig_alloc_.cpu, verts.data(), bytes);
            }
        }
    }

    touch::BuildOverlay(ui_quads_, w, h);
    if (ui_quads_.empty() || w <= 1.0f || h <= 1.0f) return;

    const float inv_w = 2.0f / w;
    const float inv_h = 2.0f / h;
    for (const touch::Quad& q : ui_quads_) {
        const float qw = q.x1 - q.x0;
        const float qh = q.y1 - q.y0;
        if (qw <= 0.5f || qh <= 0.5f) continue;

        const float nx0 = q.x0 * inv_w - 1.0f;
        const float nx1 = q.x1 * inv_w - 1.0f;
        const float ny0 = 1.0f - q.y0 * inv_h;
        const float ny1 = 1.0f - q.y1 * inv_h;
        float x00 = 0, y00 = 0, x10 = 0, y10 = 0, x01 = 0, y01 = 0, x11 = 0, y11 = 0;
        RotateNdc(swap_rot_mode_, nx0, ny0, x00, y00);
        RotateNdc(swap_rot_mode_, nx1, ny0, x10, y10);
        RotateNdc(swap_rot_mode_, nx0, ny1, x01, y01);
        RotateNdc(swap_rot_mode_, nx1, ny1, x11, y11);
        const bool is_sdf = (q.mode != 0u);

        if (!is_sdf) {
            const uint32_t first = uint32_t(ui_tex_verts_.size());
            ui_tex_verts_.push_back({x00, y00, q.u0, q.v0, q.r, q.g, q.b, q.a});
            ui_tex_verts_.push_back({x10, y10, q.u1, q.v0, q.r, q.g, q.b, q.a});
            ui_tex_verts_.push_back({x01, y01, q.u0, q.v1, q.r, q.g, q.b, q.a});
            ui_tex_verts_.push_back({x10, y10, q.u1, q.v0, q.r, q.g, q.b, q.a});
            ui_tex_verts_.push_back({x11, y11, q.u1, q.v1, q.r, q.g, q.b, q.a});
            ui_tex_verts_.push_back({x01, y01, q.u0, q.v1, q.r, q.g, q.b, q.a});
            if (!ui_runs_.empty() && !ui_runs_.back().sdf) {
                ui_runs_.back().count += 6u;
            } else {
                ui_runs_.push_back({false, first, 6u});
            }
        } else {
            const uint32_t first = uint32_t(ui_sdf_verts_.size());
            const float fm = float(q.mode);
            ui_sdf_verts_.push_back({x00, y00, 0.0f, 0.0f, q.r, q.g, q.b, q.a, qw, qh, q.radius_px, q.border_px, q.br, q.bg, q.bb, q.ba, fm});
            ui_sdf_verts_.push_back({x10, y10, 1.0f, 0.0f, q.r, q.g, q.b, q.a, qw, qh, q.radius_px, q.border_px, q.br, q.bg, q.bb, q.ba, fm});
            ui_sdf_verts_.push_back({x01, y01, 0.0f, 1.0f, q.r, q.g, q.b, q.a, qw, qh, q.radius_px, q.border_px, q.br, q.bg, q.bb, q.ba, fm});
            ui_sdf_verts_.push_back({x10, y10, 1.0f, 0.0f, q.r, q.g, q.b, q.a, qw, qh, q.radius_px, q.border_px, q.br, q.bg, q.bb, q.ba, fm});
            ui_sdf_verts_.push_back({x11, y11, 1.0f, 1.0f, q.r, q.g, q.b, q.a, qw, qh, q.radius_px, q.border_px, q.br, q.bg, q.bb, q.ba, fm});
            ui_sdf_verts_.push_back({x01, y01, 0.0f, 1.0f, q.r, q.g, q.b, q.a, qw, qh, q.radius_px, q.border_px, q.br, q.bg, q.bb, q.ba, fm});
            if (!ui_runs_.empty() && ui_runs_.back().sdf) {
                ui_runs_.back().count += 6u;
            } else {
                ui_runs_.push_back({true, first, 6u});
            }
        }
    }

    const VkDeviceSize tex_bytes = ui_tex_verts_.size() * sizeof(OverlayTexVert);
    const VkDeviceSize sdf_bytes = ui_sdf_verts_.size() * sizeof(OverlaySdfVert);
    const VkDeviceSize need_ui = tex_bytes + sdf_bytes + kUboRange + 1024;
    if (!active_cb_ && need_ui < kUploadSize / 4 && CurrentFrame().used + need_ui > kUploadSize) {
        Submit(true, false);
    }
    if (tex_bytes > 0) {
        ui_tex_alloc_ = Upload(tex_bytes, 16);
        if (ui_tex_alloc_.cpu) std::memcpy(ui_tex_alloc_.cpu, ui_tex_verts_.data(), size_t(tex_bytes));
    }
    if (sdf_bytes > 0) {
        ui_sdf_alloc_ = Upload(sdf_bytes, 16);
        if (ui_sdf_alloc_.cpu) std::memcpy(ui_sdf_alloc_.cpu, ui_sdf_verts_.data(), size_t(sdf_bytes));
    }
}

void VulkanBackend::RenderUi() {
    VkCommandBuffer cb = Cb();
    if (nav_trig_alloc_.buf && !nav_icon_draws_.empty()) {
        const uint32_t btn_style = std::min(game::Opt().button_style, kBtnStyleCount - 1u);
        VkPipeline pipe = OverlayPipeline(false, swap_fmt_);
        if (pipe) {
            SetViewport(0, 0, float(swap_extent_.width), float(swap_extent_.height));
            SetScissor(0, 0, int32_t(swap_extent_.width), int32_t(swap_extent_.height));
            BindPipeline(pipe);
            vkCmdBindVertexBuffers(cb, 0, 1, &nav_trig_alloc_.buf, &nav_trig_alloc_.off);
            cmd_vb_count_ = 0;
            const VkSampler samplers[4] = {linear_, point_, point_, point_};
            for (const auto& d : nav_icon_draws_) {
                if (d.btn_id < 0 || d.btn_id >= kXbBtnCount) continue;
                const Image& img = xbox_btns_[btn_style][d.btn_id].view ? xbox_btns_[btn_style][d.btn_id]
                                                                        : xbox_btns_[0][d.btn_id];
                if (!img.view) continue;
                const VkImageView views[4] = {img.view, dummy_[0].view, VK_NULL_HANDLE, VK_NULL_HANDLE};
                BindSet(Set(views, samplers), 0, 0);
                vkCmdDraw(cb, 6u, 1u, d.first_vert, 0u);
            }
        }
    }
    if (ui_runs_.empty()) return;

    VkImageView atlas_view = skin_.view ? skin_.view : dummy_[0].view;
    const VkImageView views[4] = {atlas_view, dummy_[0].view, VK_NULL_HANDLE, VK_NULL_HANDLE};
    const VkSampler samplers[4] = {linear_, point_, point_, point_};
    VkDescriptorSet set = Set(views, samplers);

    SetViewport(0, 0, float(swap_extent_.width), float(swap_extent_.height));
    SetScissor(0, 0, int32_t(swap_extent_.width), int32_t(swap_extent_.height));
    BindSet(set, 0, 0);

    VkBuffer bound_vb = VK_NULL_HANDLE;
    VkDeviceSize bound_off = 0;
    for (const OverlayRun& run : ui_runs_) {
        const Alloc& a = run.sdf ? ui_sdf_alloc_ : ui_tex_alloc_;
        if (!a.buf || run.count == 0u) continue;
        VkPipeline pipe = OverlayPipeline(run.sdf, swap_fmt_);
        if (!pipe) continue;
        BindPipeline(pipe);
        if (bound_vb != a.buf || bound_off != a.off) {
            bound_vb = a.buf;
            bound_off = a.off;
            vkCmdBindVertexBuffers(cb, 0, 1, &a.buf, &a.off);
            cmd_vb_count_ = 0;
        }
        vkCmdDraw(cb, run.count, 1, run.first, 0);
    }
}

void VulkanBackend::UploadGammaRamp() {
    ramp_dirty_ = false;
    Alloc a = Upload(256 * 4, tex_copy_align_);
    bool identity = true;
    for (int i = 0; i < 256; i++) {
        uint8_t* p = a.cpu + i * 4;
        if (swap_bgra_to_rgba_) {
            p[0] = ramp_[i];
            p[1] = ramp_[256 + i];
            p[2] = ramp_[512 + i];
        } else {
            p[0] = ramp_[512 + i];
            p[1] = ramp_[256 + i];
            p[2] = ramp_[i];
        }
        p[3] = 255;
        identity &= ramp_[i] == i && ramp_[256 + i] == i && ramp_[512 + i] == i;
    }
    gamma_ = !identity;
    Transition(lut_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy c{a.off, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {256, 1, 1}};
    vkCmdCopyBufferToImage(Cb(), a.buf, lut_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    Transition(lut_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

// Rasterized SVG button skins + built-in crisp UI font uploaded directly as a native Vulkan texture
void VulkanBackend::UploadSkin() {
    skin_tried_ = true;
    std::vector<uint8_t> rgba;
    uint32_t w = 0, h = 0;
    if (!touch::LoadSkin(rgba, w, h)) return;
    constexpr VkImageUsageFlags kSampled = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!CreateImage(skin_, VK_FORMAT_R8G8B8A8_UNORM, w, h, 1, 1, 1, kSampled, VK_IMAGE_VIEW_TYPE_2D)) return;
    const uint32_t row_bytes = w * 4u;
    const uint32_t row_align = uint32_t(std::max<VkDeviceSize>(4, tex_row_pitch_align_));
    const uint32_t dst_pitch = ((row_bytes + row_align - 1u) / row_align) * row_align;
    Alloc a = Upload(VkDeviceSize(dst_pitch) * h, tex_copy_align_);
    if (!a.cpu) {
        Destroy(skin_);
        return;
    }
    if (dst_pitch == row_bytes) {
        std::memcpy(a.cpu, rgba.data(), rgba.size());
    } else {
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* dst = a.cpu + size_t(y) * dst_pitch;
            std::memcpy(dst, rgba.data() + size_t(y) * row_bytes, row_bytes);
            std::memset(dst + row_bytes, 0, dst_pitch - row_bytes);
        }
    }
    Transition(skin_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    const uint32_t buf_row_len = (dst_pitch != row_bytes) ? (dst_pitch / 4u) : 0u;
    VkBufferImageCopy c{a.off, buf_row_len, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {w, h, 1}};
    vkCmdCopyBufferToImage(Cb(), a.buf, skin_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    Transition(skin_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    touch::SetSkinReady(true);
}

void VulkanBackend::UploadXboxButtons() {
    constexpr uint32_t kBtnDim = 64u;
    constexpr size_t kBtnBytes = size_t(kBtnDim) * kBtnDim * 4u;
    constexpr VkImageUsageFlags kSampled = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    constexpr const char* kDirs[kBtnStyleCount] = {"xbox_button/", "playstation_button/"};
    const char* const* kFiles[kBtnStyleCount] = {kXboxBtnFiles, kPsBtnFiles};
    for (uint32_t st = 0; st < kBtnStyleCount; ++st) {
        int loaded = 0;
        for (int i = 0; i < kXbBtnCount; ++i) {
            const std::string asset = std::string(kDirs[st]) + kFiles[st][i] + ".rgba";
            size_t sz = 0;
            void* data = SDL_LoadFile(asset.c_str(), &sz);
            if (!data || sz != kBtnBytes) {
                if (data) SDL_free(data);
                LOGW("vulkan: missing or invalid %s (%zu bytes)", asset.c_str(), sz);
                continue;
            }
            if (!CreateImage(xbox_btns_[st][i], VK_FORMAT_R8G8B8A8_UNORM, kBtnDim, kBtnDim, 1, 1, 1, kSampled,
                             VK_IMAGE_VIEW_TYPE_2D)) {
                SDL_free(data);
                continue;
            }
            Alloc a = Upload(kBtnBytes, tex_copy_align_);
            if (!a.cpu) {
                Destroy(xbox_btns_[st][i]);
                SDL_free(data);
                continue;
            }
            std::memcpy(a.cpu, data, kBtnBytes);
            xbox_btn_rgba_[st][i].assign(static_cast<const uint8_t*>(data),
                                         static_cast<const uint8_t*>(data) + kBtnBytes);
            SDL_free(data);
            Transition(xbox_btns_[st][i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy c{a.off, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {kBtnDim, kBtnDim, 1}};
            vkCmdCopyBufferToImage(Cb(), a.buf, xbox_btns_[st][i].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
            Transition(xbox_btns_[st][i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            ++loaded;
        }
        LOGI("[OK] vulkan: loaded %d/%d %s prompt icons", loaded, int(kXbBtnCount), st == 0 ? "Xbox" : "PlayStation");
    }
}

void VulkanBackend::FlushPendingPromotes() {
    if (pending_promotes_.empty() || !kernel::g_base) {
        pending_promotes_.clear();
        return;
    }
    // Always runs outside any render pass (right after Begin() in Present()) so mobile TBDR GPUs
    // never suffer mid-frame render-pass splits when city/map geometry streams in.
    // Relaxed pacing: cap staging bytes per frame (512 KiB, or 128 KiB after a heavy frame) so
    // collecting city geometry never causes frame-time spikes while still filling VRAM smoothly.
    const bool in_city_map = game::Telemetry().in_city_map.load(std::memory_order_relaxed);
    const VkDeviceSize max_promote_bytes = vk_perf::PromoteBudgetBytes(last_raw_frame_ms_, in_city_map);
    VkDeviceSize promoted_this_frame = 0;
    std::vector<VkBufferMemoryBarrier> barriers;
    barriers.reserve(pending_promotes_.size());
    for (const PendingStaticPromote& req : pending_promotes_) {
        auto it = static_bufs_.find(req.key);
        if (it == static_bufs_.end()) continue;
        StaticBuf& sb = it->second;
        sb.queued = false;
        if (sb.promoted || sb.bytes != req.bytes || sb.epoch != req.epoch || sb.fast_sig != req.fast_sig) continue;
        if (static_buf_bytes_ + req.bytes > static_buf_budget_) continue;
        if (promoted_this_frame > 0 && promoted_this_frame + req.bytes > max_promote_bytes) continue;
        const uint8_t* src = static_cast<const uint8_t*>(kernel::HostPtr(req.guest_va));
        if (!src || DirtyEpoch(req.guest_va) != req.epoch || FastBufSig(src, req.bytes) != req.fast_sig) continue;
        const uint32_t alloc_bytes = std::max<uint32_t>(req.bytes, 4u);
        Buffer dev_buf;
        if (!CreateBuffer(dev_buf, alloc_bytes,
                          VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                              VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                          false)) {
            continue;
        }
        Alloc stg = Upload(alloc_bytes, 16);
        if (!stg.cpu) {
            Destroy(dev_buf);
            continue;
        }
        std::memcpy(stg.cpu, src, req.bytes);
        VkBufferCopy cp{stg.off, 0, alloc_bytes};
        vkCmdCopyBuffer(Cb(), stg.buf, dev_buf.buf, 1, &cp);
        VkBufferMemoryBarrier bb{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
        bb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        bb.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
        bb.srcQueueFamilyIndex = bb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        bb.buffer = dev_buf.buf;
        bb.offset = 0;
        bb.size = alloc_bytes;
        barriers.push_back(bb);
        sb.gpu = dev_buf;
        sb.promoted = true;
        static_buf_bytes_ += req.bytes;
        promoted_this_frame += req.bytes;
    }
    if (!barriers.empty()) {
        vkCmdPipelineBarrier(Cb(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 0, nullptr,
                             uint32_t(barriers.size()), barriers.data(), 0, nullptr);
        vk_perf::RecordPromote(uint64_t(promoted_this_frame));
    }
    pending_promotes_.clear();
}

void VulkanBackend::ReleaseOldTextures() {
    bool emergency_trim = low_mem_trim_.exchange(false, std::memory_order_acq_rel);
    if (emergency_trim && last_trim_frame_ != 0u && presents_ < last_trim_frame_ + 600u) {
        emergency_trim = false;
    }
    constexpr uint64_t kSweepEvery = 240;
    if (!emergency_trim && (presents_ % kSweepEvery != 0)) return;
    if (emergency_trim) last_trim_frame_ = presents_;

    // Keep city models, objects, and textures resident for long play sessions (~10-20 minutes idle)
    // and only evict oldest-used entries when memory or entry counts actually approach the RAM budget.
    constexpr uint64_t kIdleFrames = 36000;
    constexpr uint64_t kUnpromotedIdleFrames = 300;
    constexpr uint64_t kRecentGuardFrames = 60;
    bool erased_tex = false;
    bool erased_buf = false;

    // 1. Always prune transient unpromoted buffers (particles/HUD/streaming dynamic verts)
    for (auto it = static_bufs_.begin(); it != static_bufs_.end();) {
        if (!it->second.promoted && !it->second.queued &&
            it->second.last_frame + kUnpromotedIdleFrames < presents_) {
            it = static_bufs_.erase(it);
            erased_buf = true;
        } else {
            ++it;
        }
    }

    // 2. Texture cache retention & oldest-first LRU eviction only when over budget or low-memory
    const size_t tex_hi_cnt = emergency_trim ? (textures_kept_ / 2u) : textures_kept_;
    const VkDeviceSize tex_hi_bytes = emergency_trim ? (tex_budget_ / 2u) : ((tex_budget_ * 7u) / 8u);
    const bool tex_pressure = (textures_.size() > tex_hi_cnt) || (texture_bytes_ > tex_hi_bytes);
    if (tex_pressure) {
        const size_t tex_lo_cnt = (tex_hi_cnt * 3u) / 4u;
        const VkDeviceSize tex_lo_bytes = (tex_hi_bytes * 3u) / 4u;
        const uint64_t min_idle = emergency_trim ? 600u : kRecentGuardFrames;
        std::vector<std::pair<uint64_t, uint64_t>> victims;  // (last_frame, key)
        victims.reserve(textures_.size());
        for (const auto& [k, tx] : textures_) {
            if (tx.frame + min_idle < presents_) victims.emplace_back(tx.frame, k);
        }
        std::sort(victims.begin(), victims.end());
        for (const auto& [fr, k] : victims) {
            if (!emergency_trim && textures_.size() <= tex_lo_cnt && texture_bytes_ <= tex_lo_bytes &&
                fr + kIdleFrames >= presents_) {
                break;
            }
            if (emergency_trim && textures_.size() <= tex_lo_cnt && texture_bytes_ <= tex_lo_bytes) break;
            auto it = textures_.find(k);
            if (it != textures_.end()) {
                texture_bytes_ -= std::min<VkDeviceSize>(texture_bytes_, it->second.mem_bytes);
                Retire(it->second.img);
                textures_.erase(it);
                erased_tex = true;
            }
        }
    } else if (textures_.size() > (textures_kept_ / 2u)) {
        for (auto it = textures_.begin(); it != textures_.end();) {
            if (it->second.frame + kIdleFrames < presents_) {
                texture_bytes_ -= std::min<VkDeviceSize>(texture_bytes_, it->second.mem_bytes);
                Retire(it->second.img);
                it = textures_.erase(it);
                erased_tex = true;
            } else {
                ++it;
            }
        }
    }

    // 3. Promoted DEVICE_LOCAL static geometry / object buffer retention & oldest-first LRU eviction
    const size_t buf_hi_cnt = emergency_trim ? (static_bufs_kept_ / 2u) : static_bufs_kept_;
    const VkDeviceSize buf_hi_bytes = emergency_trim ? (static_buf_budget_ / 2u) : ((static_buf_budget_ * 7u) / 8u);
    const bool buf_pressure = (static_bufs_.size() > buf_hi_cnt) || (static_buf_bytes_ > buf_hi_bytes);
    if (buf_pressure) {
        const size_t buf_lo_cnt = (buf_hi_cnt * 3u) / 4u;
        const VkDeviceSize buf_lo_bytes = (buf_hi_bytes * 3u) / 4u;
        const uint64_t min_idle = emergency_trim ? 600u : kRecentGuardFrames;
        std::vector<std::pair<uint64_t, uint64_t>> victims;  // (last_frame, key)
        victims.reserve(static_bufs_.size());
        for (const auto& [k, sb] : static_bufs_) {
            if (sb.promoted && sb.last_frame + min_idle < presents_) victims.emplace_back(sb.last_frame, k);
        }
        std::sort(victims.begin(), victims.end());
        for (const auto& [fr, k] : victims) {
            if (!emergency_trim && static_bufs_.size() <= buf_lo_cnt && static_buf_bytes_ <= buf_lo_bytes &&
                fr + kIdleFrames >= presents_) {
                break;
            }
            if (emergency_trim && static_bufs_.size() <= buf_lo_cnt && static_buf_bytes_ <= buf_lo_bytes) break;
            auto it = static_bufs_.find(k);
            if (it != static_bufs_.end()) {
                if (it->second.gpu.buf) {
                    static_buf_bytes_ -= std::min<VkDeviceSize>(static_buf_bytes_, it->second.bytes);
                    Retire(it->second.gpu);
                }
                static_bufs_.erase(it);
                erased_buf = true;
            }
        }
    } else if (static_bufs_.size() > (static_bufs_kept_ / 2u)) {
        for (auto it = static_bufs_.begin(); it != static_bufs_.end();) {
            if (it->second.promoted && it->second.last_frame + kIdleFrames < presents_) {
                if (it->second.gpu.buf) {
                    static_buf_bytes_ -= std::min<VkDeviceSize>(static_buf_bytes_, it->second.bytes);
                    Retire(it->second.gpu);
                }
                it = static_bufs_.erase(it);
                erased_buf = true;
            } else {
                ++it;
            }
        }
    }

    if (erased_tex) ClearTexMru();
    if (erased_buf) ClearSbufMru();

    if (emergency_trim && (erased_tex || erased_buf)) {
        LOGR("[WARN] vulkan: low-memory trim -> tex=%zu (%llu MB) objBufs=%zu (%llu MB)",
             textures_.size(), (unsigned long long)(texture_bytes_ >> 20),
             static_bufs_.size(), (unsigned long long)(static_buf_bytes_ >> 20));
    }
}

void VulkanBackend::ApplySettings() {
    const float want = app::RenderScale(guest_h_);
    const VkSampleCountFlagBits want_msaa = DesiredMsaaSamples();
    if (std::fabs(want - scale_) <= 1e-4f && want_msaa == msaa_samples_) return;
    if (native_ui_owner_) ResumeScene(*native_ui_owner_, true);
    Retire(ui_color_);
    Submit(true, false);
    for (auto& [key, t] : targets_) {
        Retire(t.img);
        Retire(t.msaa);
        Retire(t.fb);
    }
    targets_.clear();
    Retire(fx_half_a_);
    Retire(fx_vol_);
    Retire(car_mask_);
    Retire(car_mask_msaa_);
    Retire(bloom_masked_rt_);
    car_mask_draws_.clear();
    car_mask_built_ = false;
    car_mask_rt_ = car_mask_ds_ = nullptr;
    draw_rt_ = draw_ds_ = scene_rt_ = scene_ds_ = nullptr;
    scene_3d_draws_ = 0;
    scene_postfx_done_ = false;
    scene_zfunc_ = 0x203u;
    hiz_.Invalidate();
    hiz_ds_data_ = 0;
    scale_ = want;
    msaa_samples_ = want_msaa;
    LOGI("vulkan: render scale %.3f, MSAA %ux", scale_, uint32_t(msaa_samples_));
}

void VulkanBackend::SavePipelineCache(bool sync) {
    if (!dev_ || !cache_) return;
    if (!sync && cache_saving_.load(std::memory_order_relaxed)) return;
    std::vector<char> blob;
    {
        std::lock_guard<std::mutex> lk(pso_cache_lock_);
        // Skip driver serialization completely when no new pipelines were built since the last save.
        if (pipelines_created_ == pipelines_saved_ && cache_saved_ != 0) return;
        size_t size = 0;
        if (vkGetPipelineCacheData(dev_, cache_, &size, nullptr) != VK_SUCCESS || size == 0) return;
        if (size == cache_saved_ && pipelines_created_ == pipelines_saved_) return;
        blob.resize(size);
        if (vkGetPipelineCacheData(dev_, cache_, &size, blob.data()) != VK_SUCCESS || size == 0) return;
        blob.resize(size);
        cache_saved_ = size;
        pipelines_saved_ = pipelines_created_;
    }
    const std::filesystem::path p = PipelineCachePath();
    auto write_fn = [p, data = std::move(blob)]() mutable {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
        std::filesystem::path tmp = p;
        tmp += ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (f) {
                f.write(data.data(), std::streamsize(data.size()));
                f.flush();
            }
        }
        std::filesystem::rename(tmp, p, ec);
    };
    if (sync) {
        write_fn();
        return;
    }
    cache_saving_.store(true, std::memory_order_relaxed);
    std::thread([this, fn = std::move(write_fn)]() mutable {
        setpriority(PRIO_PROCESS, 0, 10);
        fn();
        cache_saving_.store(false, std::memory_order_relaxed);
    }).detach();
}

void VulkanBackend::SavePsoKeys(bool sync) {
    if (!dev_) return;
    if (!sync && pso_saving_.load(std::memory_order_relaxed)) return;
    std::vector<PsoKey> snap;
    {
        std::lock_guard<std::mutex> lk(pso_cache_lock_);
        if (pso_records_.empty() || pso_records_.size() == pso_saved_count_) return;
        snap = pso_records_;
        pso_saved_count_ = snap.size();
    }
    PsoCacheHeader hdr{};
    hdr.magic = kPsoCacheMagic;
    hdr.version = kPsoCacheVersion;
    hdr.key_size = uint32_t(sizeof(PsoKey));
    hdr.depth_fmt = uint32_t(depth_fmt_);
    hdr.vendor_id = props_.vendorID;
    hdr.device_id = props_.deviceID;
    hdr.driver_ver = props_.driverVersion;
    hdr.flags = (dynamic_ ? 1u : 0u) | (feats_.fillModeNonSolid ? 2u : 0u) |
                (swap_bgra_to_rgba_ ? 4u : 0u);

    const std::filesystem::path p = app::ExeDir() / "shadercache" / "pso_cache_v1.bin";
    auto write_fn = [p, hdr, keys = std::move(snap)]() mutable {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
        std::filesystem::path tmp = p;
        tmp += ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (f) {
                f.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
                f.write(reinterpret_cast<const char*>(keys.data()),
                        std::streamsize(keys.size() * sizeof(PsoKey)));
                f.flush();
            }
        }
        std::filesystem::rename(tmp, p, ec);
    };
    if (sync) {
        write_fn();
        return;
    }
    pso_saving_.store(true, std::memory_order_relaxed);
    std::thread([this, fn = std::move(write_fn)]() mutable {
        setpriority(PRIO_PROCESS, 0, 10);
        fn();
        pso_saving_.store(false, std::memory_order_relaxed);
    }).detach();
}

void VulkanBackend::FlushShaderCaches(bool sync) {
    vkshader::Flush();
    SavePipelineCache(sync);
    SavePsoKeys(sync);
}

void VulkanBackend::RequestLowMemoryTrim() {
    low_mem_trim_.store(true, std::memory_order_release);
}

void VulkanBackend::Present(const Surface& front) {
    UpdateWindowFrameRate();
    Target* t = EnsureTarget(front, false);
    ui_started_ = false;
    if (t && LatchCpuWrite(*t)) UploadTarget(*t, front);
    if (ramp_dirty_) UploadGammaRamp();
    if (!skin_tried_) UploadSkin();
    if (t && t == scene_rt_ && !scene_postfx_done_ && scene_3d_draws_ >= 8u &&
        game::Opt().volumetric > 0u) {
        ApplyScenePostFx();
    }
    EndRender();
    // Leave 512 KiB in f.upload before sealing f.cb so DrawFrame's UI & blit constants never overflow.
    if (CurrentFrame().used > kUploadSize - (512u << 10)) {
        Submit(true, false);
    }
    if (t) {
        Transition(t->img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        Transition(lut_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    scene_rt_ = scene_ds_ = nullptr;
    scene_3d_draws_ = 0;
    scene_postfx_done_ = false;
    scene_zfunc_ = 0x203u;
    car_mask_draws_.clear();
    car_mask_built_ = false;
    car_mask_rt_ = car_mask_ds_ = nullptr;
    hiz_.Invalidate();
    hiz_ds_data_ = 0;

    Frame& cur = CurrentFrame();
    vkEndCommandBuffer(cur.cb);
    SubmitSceneCb(cur);

    PollDisplayTiming();
    uint32_t index = 0;
    const bool shown = AcquireImage(index);

    VkCommandBufferBeginInfo pbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    pbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cur.present_cb, &pbi);
    active_cb_ = cur.present_cb;
    cmd_pipe_ = VK_NULL_HANDLE;
    cmd_set_ = VK_NULL_HANDLE;
    cmd_vb_count_ = 0;
    cmd_ib_ = VK_NULL_HANDLE;
    has_vp_ = has_sc_ = has_blend_ = has_stencil_ = false;
    if (shown) {
        present_index_ = index;
        DrawFrame(t, index);
    }
    active_cb_ = VK_NULL_HANDLE;
    vkEndCommandBuffer(cur.present_cb);
    SubmitPresentCb(cur, shown);

    present_value_[presents_ % (kFrames + 1)].store(value_);
    if (shown) {
        VkPresentTimeGOOGLE pt{};
        VkPresentTimesInfoGOOGLE pti{VK_STRUCTURE_TYPE_PRESENT_TIMES_INFO_GOOGLE};
        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &swap_done_[index];
        pi.swapchainCount = 1;
        pi.pSwapchains = &swap_;
        pi.pImageIndices = &index;
        if (display_timing_ok_) {
            const uint32_t cap = app::Get().fps_cap;
            if (vk_perf::ShouldUseDesiredPresentTime(display_timing_ok_, vsync_, cap, present_mode_)) {
                pt.presentID = ++present_id_;
                uint32_t eff_cap = cap;
                if (cap == app::kFpsCapRefresh) {
                    const uint32_t hz = uint32_t(std::lround(host::DisplayRefreshHz()));
                    eff_cap = (hz > 33u) ? (hz - 3u) : 60u;
                }
                pt.desiredPresentTime = surface_sync::NextAlignedPresentNs(
                    surface_sync::MonoNowNs(), 1000000000ull / std::max(eff_cap, 30u), last_desired_present_ns_);
                pti.swapchainCount = 1;
                pti.pTimes = &pt;
                pi.pNext = &pti;
            }
        }
        VkResult r = vkQueuePresentKHR(queue_, &pi);
        if (r == VK_ERROR_OUT_OF_DATE_KHR) {
            vkdrv::LogDriver("[WARN] [PRESENT] VK_ERROR_OUT_OF_DATE_KHR at present=%llu", (unsigned long long)presents_);
            swap_stale_ = true;
        } else if (r == VK_SUBOPTIMAL_KHR) {
            CheckSwapchainSuboptimal();
        } else if (r == VK_ERROR_SURFACE_LOST_KHR) {
            vkdrv::LogDriver("[WARN] [PRESENT] VK_ERROR_SURFACE_LOST_KHR at present=%llu", (unsigned long long)presents_);
            surface_lost_ = true;
        } else if (r != VK_SUCCESS) {
            if (present_fail_logs_ < 16u || (present_fail_logs_ % 60u) == 0u) {
                vkdrv::LogDriver("[ERROR] [PRESENT] vkQueuePresentKHR failed (VkResult=%d, present=%llu)",
                                 int(r), (unsigned long long)presents_);
            }
            ++present_fail_logs_;
        }
    }
    presents_++;
    if (presents_ == 1u || presents_ == 5u || presents_ == 30u || presents_ == 120u || (presents_ % 1800u) == 0u) {
        vkdrv::LogDriver("[INFO] [RUNTIME] present=%llu shown=%d swap=%ux%u(log=%ux%u,rot=%u) fps=%.1f pipes=%zu tex=%zu",
                         (unsigned long long)presents_, shown ? 1 : 0,
                         swap_extent_.width, swap_extent_.height,
                         swap_logical_w_, swap_logical_h_, swap_rot_mode_,
                         fps_, pipelines_.size(), textures_.size());
    }
    presents_seen_.store(presents_);
    frame_++;
    Frame& next = CurrentFrame();
    const auto wait_t0 = std::chrono::steady_clock::now();
    ResetFrame(next);
    const auto wait_t1 = std::chrono::steady_clock::now();
    const float gpu_wait_ms = std::chrono::duration<float, std::milli>(wait_t1 - wait_t0).count();
    vk_perf::RecordGpuWaitMs(gpu_wait_ms);
    vkResetCommandPool(dev_, next.pool, 0);
    Begin();
    FlushPendingPromotes();
    ReleaseOldTextures();
    fps_n_++;
    auto now = std::chrono::steady_clock::now();
    const float raw_frame_ms = std::chrono::duration<float, std::milli>(now - last_present_t_).count();
    last_present_t_ = now;
    if (raw_frame_ms > 0.2f && raw_frame_ms < 250.0f) {
        last_raw_frame_ms_ = raw_frame_ms;
        ema_frame_ms_ = ema_frame_ms_ * 0.85f + raw_frame_ms * 0.15f;
    }
    double el = std::chrono::duration<double>(now - fps_t_).count();
    if (el >= 0.5) {
        fps_ = fps_n_ / el;
        fps_n_ = 0;
        fps_t_ = now;
    }
    host::DisplayLogsFrame dlf{};
    dlf.fps = float(fps_);
    dlf.frame_ms = ema_frame_ms_;
    dlf.raw_frame_ms = raw_frame_ms;
    dlf.gpu_wait_ms = gpu_wait_ms;
    dlf.draws = frame_draws_;
    dlf.vertices = frame_verts_;
    dlf.culled = frame_culled_;
    dlf.tex_count = uint32_t(textures_.size());
    dlf.obj_hit_pct = frame_buf_lookups_ ? std::min<uint32_t>(100u, (frame_buf_hits_ * 100u) / frame_buf_lookups_) : 0u;
    dlf.render_w = t ? t->w : uint32_t(std::lround(float(guest_w_) * scale_));
    dlf.render_h = t ? t->h : uint32_t(std::lround(float(guest_h_) * scale_));
    host::UpdateDisplayLogs(dlf);
    if (game::Telemetry().in_city_map.load(std::memory_order_relaxed)) {
        if (++map_frame_streak_ == 3u) {
            LOGI("[INFO] CityMap frame breakdown: total=%llu 3d=%llu 2d=%llu draws=%u culled=%u",
                 (unsigned long long)frame_verts_, (unsigned long long)map_3d_verts_,
                 (unsigned long long)map_2d_verts_, map_draws_, frame_culled_);
        }
        // Frame-interval stats while the map is up: a high average FPS can still hide hitches that make map
        // panning feel laggy, so report worst-case intervals and how many frames blew the ~30 fps budget.
        if (raw_frame_ms > 0.2f && raw_frame_ms < 2000.0f) {
            ++map_perf_frames_;
            map_perf_ms_sum_ += raw_frame_ms;
            if (raw_frame_ms > map_perf_worst_ms_) map_perf_worst_ms_ = raw_frame_ms;
            if (raw_frame_ms > 40.0f) ++map_perf_hitches_;
            if (map_perf_frames_ >= 150u) {
                LOGI("[INFO] CityMap perf: frames=%u avg=%.1fms worst=%.1fms hitches>40ms=%u draws=%u",
                     map_perf_frames_, float(map_perf_ms_sum_ / map_perf_frames_), map_perf_worst_ms_,
                     map_perf_hitches_, frame_draws_);
                map_perf_frames_ = 0;
                map_perf_ms_sum_ = 0.0;
                map_perf_worst_ms_ = 0.0f;
                map_perf_hitches_ = 0;
            }
        }
    } else {
        map_frame_streak_ = 0;
        if (map_perf_frames_ >= 20u) {
            LOGI("[INFO] CityMap perf: frames=%u avg=%.1fms worst=%.1fms hitches>40ms=%u draws=%u (on close)",
                 map_perf_frames_, float(map_perf_ms_sum_ / map_perf_frames_), map_perf_worst_ms_,
                 map_perf_hitches_, frame_draws_);
        }
        map_perf_frames_ = 0;
        map_perf_ms_sum_ = 0.0;
        map_perf_worst_ms_ = 0.0f;
        map_perf_hitches_ = 0;
    }
    if (game::Opt().debug_logging) {
        game::objlog::BumpRenderStat(game::objlog::RenderStat::VkDraws, frame_draws_);
        game::objlog::BumpRenderStat(game::objlog::RenderStat::VkCulled, frame_culled_);
        game::objlog::BumpRenderStat(game::objlog::RenderStat::VkScene3dDraws, scene_3d_draws_);
    }
    map_3d_verts_ = 0;
    map_2d_verts_ = 0;
    map_draws_ = 0;
    frame_draws_ = 0;
    frame_verts_ = 0;
    frame_culled_ = 0;
    frame_buf_lookups_ = 0;
    frame_buf_hits_ = 0;
    // Relaxed shader/pipeline cache saving: wait until pipeline creation has been quiet for >= 180 frames
    // (~3-6s) and space periodic saves to >= 1800 frames (~30-60s) so collecting cache never stalls gameplay.
    // Background/exit hooks (FlushShaderCaches) still guarantee immediate synchronous persistence.
    const bool first_save_due = (last_cache_save_frame_ == 0 && presents_ >= 300);
    const bool periodic_due = (last_cache_save_frame_ != 0 && presents_ >= last_cache_save_frame_ + 1800);
    const bool pipe_quiet = (presents_ >= last_pipe_frame_ + 180);
    if ((first_save_due || periodic_due) && pipe_quiet && (presents_ % 240 != 0)) {
        last_cache_save_frame_ = presents_;
        SavePipelineCache(false);
        SavePsoKeys(false);
    }
    if (presents_ == 180 || presents_ % 600 == 0) {
        LOGR("[INFO] vkPerf: frame=%llu fps=%.1f msaa=%ux tex=%zu(%lluMB) objBufs=%zu(%lluMB) pipes=%zu mods=%zu objHits=%llu vbHits=%llu vscHits=%llu dcHits=%llu psoHits=%llu fastTex=%llu clearCoalesce=%llu frustumCull=%llu occCull=%llu bfCull=%llu scissorCull=%llu dxtPar=%llu batchMerged=%llu hiz=(rst:%llu,occ:%llu,tst:%llu,ds:%llu,vp:%llu,st:%llu)",
             (unsigned long long)presents_, fps_, uint32_t(msaa_samples_),
             textures_.size(), (unsigned long long)(texture_bytes_ >> 20),
             static_bufs_.size(), (unsigned long long)(static_buf_bytes_ >> 20),
             pipelines_.size(), modules_.size(),
             (unsigned long long)perf_static_buf_hits_,
             (unsigned long long)perf_vb_hits_, (unsigned long long)perf_vsc_hits_,
             (unsigned long long)perf_dc_hits_, (unsigned long long)perf_pso_hits_,
             (unsigned long long)perf_fast_tex_hits_, (unsigned long long)perf_clear_coalesced_,
             (unsigned long long)perf_frustum_culled_, (unsigned long long)perf_occlusion_culled_,
             (unsigned long long)perf_backface_culled_, (unsigned long long)perf_scissor_culled_,
             (unsigned long long)perf_dxt_parallel_, (unsigned long long)perf_batch_merged_,
             (unsigned long long)perf_hiz_resets_, (unsigned long long)perf_hiz_occ_draws_,
             (unsigned long long)perf_hiz_tested_, (unsigned long long)perf_hiz_fail_ds_,
             (unsigned long long)perf_hiz_fail_vp_, (unsigned long long)perf_hiz_fail_st_);
        vk_perf::LogIntervalSummary(presents_, present_mode_, vsync_);
    }
    dynres::Frame();
    ApplySettings();
}

// the slot is not reused before the caller's wait: the title runs at most one present ahead
void VulkanBackend::WaitGpuFrame(uint64_t n) { WaitValue(present_value_[n % (kFrames + 1)].load()); }

VulkanBackend* g_vulkan = nullptr;

}  // namespace

std::unique_ptr<Backend> CreateBackend() {
    auto backend = std::make_unique<VulkanBackend>();
    g_vulkan = backend.get();
    return backend;
}

void WaitGpuFrame(uint64_t n) {
    if (g_vulkan) g_vulkan->WaitGpuFrame(n);
}

void FlushShaderCaches() {
    if (g_vulkan) g_vulkan->FlushShaderCaches(true);
    else vkshader::Flush();
}

void RequestLowMemoryTrim() {
    if (g_vulkan) g_vulkan->RequestLowMemoryTrim();
}

}  // namespace gpu

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeOnTrimMemory(JNIEnv*, jclass, jint level) {
    gpu::RequestLowMemoryTrim();
    vkdrv::OnTrimMemory(static_cast<int>(level));
}
