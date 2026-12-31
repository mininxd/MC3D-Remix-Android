#include "game/mod_scale.h"

#include <atomic>
#include <cstring>
#include <mutex>

#include "common/online_client.h"
#include "cpu/x86_ops.h"
#include "game/cheats_hook.h"
#include "game/mod_cars.h"
#include "game/mod_media.h"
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
    Matrix34 source, destination, original, scaled;
    bool relocated = false, changed = false;
};

// Keep a car part at the same local offset and orientation while its frame
// moves from the driven traffic instance to the saved parked transform.
void Relocate(Matrix34& part, const Matrix34& source, const Matrix34& destination) {
    const auto local = [&source](const float* v, float out[3]) {
        for (int axis = 0; axis < 3; ++axis) {
            const float* row = source.data() + 3 * axis;
            out[axis] = v[0] * row[0] + v[1] * row[1] + v[2] * row[2];
        }
    };
    const auto world = [&destination](const float in[3], float out[3]) {
        for (int k = 0; k < 3; ++k) {
            out[k] = in[0] * destination[0 + k] + in[1] * destination[3 + k] +
                     in[2] * destination[6 + k];
        }
    };
    Matrix34 result = part;
    for (int row = 0; row < 9; row += 3) {
        float l[3], w[3];
        local(part.data() + row, l);
        world(l, w);
        std::memcpy(result.data() + row, w, sizeof(w));
    }
    const float delta[3] = {part[9] - source[9], part[10] - source[10], part[11] - source[11]};
    float l[3], w[3];
    local(delta, l);
    world(l, w);
    result[9] = destination[9] + w[0];
    result[10] = destination[10] + w[1];
    result[11] = destination[11] + w[2];
    part = result;
}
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

// vehCarModel::Draw tests car+0x20 before the rider pass at 0xFE7FB.
// Detach only for this draw. Simulation and garage selection still own the rider.
class RiderScope {
    uint32_t car, rider;
public:
    explicit RiderScope(uint32_t id) : car(id), rider(safe_mem::Read32(id+0x20)) {
        if (rider) kernel::W32(car+0x20,0);
    }
    ~RiderScope() {
        if (rider && !safe_mem::Read32(car+0x20)) kernel::W32(car+0x20,rider);
    }
};

void DrawCarModel(X86Context& ctx, uint8_t* base) {
    const uint32_t car = ctx.ecx >= 4 ? safe_mem::Read32(ctx.ecx - 4) : 0;
    if (!current_draw && player::Active() && media::Replaced(car)) {
        ctx.esp += 8;
        return;
    }
    const bool hidden = !current_draw && player::HasHiddenVehicle() && player::HideVehicle(car);
    Matrix34 parked;
    if (hidden && !player::ParkedFrame(car, parked.data())) {
        ctx.esp += 8;
        return;
    }
    const bool rider = !current_draw && player::Active() && media::HideRider(car);
    if (rider && !hidden && safe_mem::Read32(ctx.esp+4)==0x100 && safe_mem::CanAccess(ctx.ecx+0x98,sizeof(Matrix34))) {
        Matrix34 pose;
        std::memcpy(pose.data(), base+ctx.ecx+0x98, sizeof(pose));
        media::RiderRenderPose(car, pose.data());
    }
    if (!current_draw && !hidden && cars::HasVehicles() && cars::Draw(ctx, base)) {
        ctx.esp += 8; // vehCarModel::Draw returns with ret 4.
        return;
    }
    if (!rider && !current_draw && !hidden && !g_enabled.load(std::memory_order_acquire)) {
        __imp__sub_000FDC60(ctx, base);
        return;
    }
    CarDraw draw;
    CarDraw* previous = current_draw;
    current_draw = nullptr;
    if (hidden) {
        if (!PlayerFrame(ctx.ecx, draw.source)) {
            ctx.esp += 8;
            return;
        }
        draw.destination = parked;
        draw.relocated = true;
        draw.transform.frame = parked;
        draw.transform.scale = GetScale();
        current_draw = &draw;
    } else if (g_enabled.load(std::memory_order_acquire) && PlayerFrame(ctx.ecx, draw.transform.frame)) {
        draw.transform.scale = GetScale();
        current_draw = &draw;
    }
    if (rider) {
        RiderScope draw_without_rider(car);
        __imp__sub_000FDC60(ctx, base);
    } else {
        __imp__sub_000FDC60(ctx, base);
    }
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
                if (draw.relocated) Relocate(draw.scaled, draw.source, draw.destination);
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
