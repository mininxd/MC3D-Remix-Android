#include "game/mod_scale.h"

#include <atomic>
#include <cstring>
#include <mutex>

#include "common/online_client.h"
#include "cpu/x86_ops.h"
#include "game/cheats_hook.h"
#include "game/mod_cars.h"
#include "game/mod_player.h"
#include "game/guest_mem_safe.h"
#include "game/touch_context.h"

X86_EXTERN_FUNC(__imp__sub_000FDC60);
X86_EXTERN_FUNC(__imp__sub_000E32A0);

namespace game::mods::vehicle {
namespace {

std::mutex g_scale_mu;
Scale3 g_scale;
std::atomic<bool> g_enabled{false};

struct CarDraw {
    CarScale transform;
    Matrix34 original, scaled;
    bool changed = false;
};
thread_local CarDraw* current_draw = nullptr;

bool PlayerFrame(uint32_t model, Matrix34& frame) {
    if (model < 4u || static_cast<UiContext>(Telemetry().ui_context.load()) != UiContext::Gameplay) return false;
    const uint32_t mgr = safe_mem::Read32(0x00558814u);
    const uint32_t player = mgr ? safe_mem::Read32(mgr + 8u) : 0u;
    const uint32_t car = player ? safe_mem::Read32(player + 0x14u) : 0u;
    if (!car || safe_mem::Read32(model - 4u) != car || cheats::IsOnlineCruiseActive() ||
        online::IsInOnlineRaceSession() || cheats::IsNativeReplayPlaybackActive()) return false;
    const uint32_t inst = safe_mem::Read32(car + 0x1Cu);
    if (!safe_mem::CanAccess(inst, 0x40u)) return false;
    std::memcpy(frame.data(), kernel::HostPtr(inst + 0x10u), sizeof(frame));
    for (int i = 0; i < 9; i += 3) {
        const float* v = &frame[i];
        const float norm = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
        if (!(norm > 0.98f && norm < 1.02f)) return false;
    }
    return true;
}

// Submit a temporary cdecl argument below the live guest stack. The original
// setter updates both D3D's world matrix and the vertex shader constants.
bool SubmitWorld(X86Context& ctx, uint8_t* base, const Matrix34& matrix) {
    if (ctx.esp < 4224u || !safe_mem::CanAccess(ctx.esp - 4224u, 4224u)) return false;
    const uint32_t saved_esp = ctx.esp;
    const uint32_t scratch = (saved_esp - 64u) & ~15u;
    std::memcpy(base + scratch, matrix.data(), sizeof(matrix));
    ctx.esp = scratch;
    X86_PUSH32(scratch);
    X86_PUSH32(0u);
    __imp__sub_000E32A0(ctx, base);
    ctx.esp = saved_esp;
    return true;
}

constexpr uint32_t kPipelineWorld = 0x00507BB0u;
constexpr uint32_t kDeviceWorld = 0x005597D8u;

bool DeviceUses(uint8_t* base, const Matrix34& scaled) {
    for (int row = 0; row < 4; ++row) {
        if (std::memcmp(base + kDeviceWorld + 16 * row, scaled.data() + 3 * row, 12) != 0) return false;
    }
    return true;
}

void RestoreWorld(const CarDraw& draw, const X86Context& ctx, uint8_t* base) {
    // Reflections can replace the device matrix independently of the packed
    // pipeline matrix. Keep any later writes to either copy.
    Matrix34 packed;
    std::memcpy(packed.data(), base + kPipelineWorld, sizeof(packed));
    const bool ours = packed == draw.scaled;
    if (DeviceUses(base, draw.scaled)) {
        X86Context restore = ctx;
        if (SubmitWorld(restore, base, draw.original)) {
            if (!ours) std::memcpy(base + kPipelineWorld, packed.data(), sizeof(packed));
            return;
        }
    }
    if (ours) std::memcpy(base + kPipelineWorld, draw.original.data(), sizeof(packed));
}

}  // namespace

bool SetScale(Scale3 scale) {
    if (!scale.Validate()) return false;
    std::lock_guard<std::mutex> lock(g_scale_mu);
    g_scale = scale;
    g_enabled.store(scale.x != 1 || scale.y != 1 || scale.z != 1, std::memory_order_release);
    return true;
}

Scale3 GetScale() {
    std::lock_guard<std::mutex> lock(g_scale_mu);
    return g_scale;
}

void DrawCarModel(X86Context& ctx, uint8_t* base) {
    if (!current_draw && player::HasHiddenVehicle() && ctx.ecx >= 4 &&
        player::HideVehicle(safe_mem::Read32(ctx.ecx - 4))) {
        ctx.esp += 8;
        return;
    }
    if (!current_draw && cars::HasVehicles() && cars::Draw(ctx, base)) {
        ctx.esp += 8; // vehCarModel::Draw returns with ret 4.
        return;
    }
    if (!current_draw && !g_enabled.load(std::memory_order_acquire)) {
        __imp__sub_000FDC60(ctx, base);
        return;
    }
    CarDraw draw;
    CarDraw* previous = current_draw;
    current_draw = nullptr;
    if (g_enabled.load(std::memory_order_acquire) && PlayerFrame(ctx.ecx, draw.transform.frame)) {
        draw.transform.scale = GetScale();
        current_draw = &draw;
    }
    __imp__sub_000FDC60(ctx, base);
    current_draw = previous;
    if (draw.changed) RestoreWorld(draw, ctx, base);
}

}  // namespace game::mods::vehicle

X86_FUNC(sub_000E32A0) {
    using namespace game::mods::vehicle;
    if (current_draw) {
        const uint32_t pc = game::safe_mem::Read32(ctx.esp);
        // Rigid parts, individual LOD parts, and the auxiliary car draw.
        if (pc == 0x000E9450u || pc == 0x000E94EAu || pc == 0x001B5E66u || pc == 0x00106226u) {
            const uint32_t src = game::safe_mem::Read32(ctx.esp + 4u);
            if (game::safe_mem::CanAccess(src, sizeof(game::mods::Matrix34))) {
                auto& draw = *current_draw;
                std::memcpy(draw.original.data(), base + src, sizeof(draw.original));
                draw.scaled = draw.original;
                if (draw.transform.Transform(draw.scaled) && SubmitWorld(ctx, base, draw.scaled)) {
                    draw.changed = true;
                    ctx.esp += 4u;
                    return;
                }
            }
        }
        current_draw->changed = false;
    }
    __imp__sub_000E32A0(ctx, base);
}
