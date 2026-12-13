#include "game/online_net_sync.h"

#include "cpu/x86_ops.h"
#include "game/guest_mem_safe.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>

X86_EXTERN_FUNC(__imp__sub_000FB880);
X86_EXTERN_FUNC(sub_002A35A0);  // phCollider::SetMatrix(const Matrix34*)
X86_EXTERN_FUNC(sub_003432B0);  // phInertialCS::SetVel(const Vector3*)

namespace game {
namespace online_net_sync {
namespace {

struct SavedRegs {
    uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, xflags;
    static SavedRegs Save(const X86Context& ctx) {
        return {ctx.eax, ctx.ecx, ctx.edx, ctx.ebx, ctx.esp, ctx.ebp, ctx.esi, ctx.edi, ctx.xflags};
    }
    void Restore(X86Context& ctx) const {
        ctx.eax = eax;
        ctx.ecx = ecx;
        ctx.edx = edx;
        ctx.ebx = ebx;
        ctx.esp = esp;
        ctx.ebp = ebp;
        ctx.esi = esi;
        ctx.edi = edi;
        ctx.xflags = xflags;
    }
};

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

float ReadGuestFloat(uint32_t va, float fallback) {
    if (!va || !safe_mem::CanAccess(va, 4u)) return fallback;
    const uint32_t bits = safe_mem::Read32(va, 0u);
    float val = fallback;
    std::memcpy(&val, &bits, sizeof(val));
    return std::isfinite(val) ? val : fallback;
}

void WriteGuestFloat(uint32_t va, float val) {
    if (!va || !std::isfinite(val) || !safe_mem::CanAccess(va, 4u)) return;
    uint32_t bits = 0u;
    std::memcpy(&bits, &val, sizeof(bits));
    kernel::W32(va, bits);
}

void WriteGuestByte(uint32_t va, uint8_t val) {
    if (!va || !safe_mem::CanAccess(va, 1u)) return;
    std::memcpy(kernel::HostPtr(va), &val, 1u);
}

bool ReadRawMat34(uint32_t va, float out[12]) {
    if (!va || !safe_mem::CanAccess(va, 48u)) return false;
    for (int i = 0; i < 12; ++i) {
        const uint32_t bits = safe_mem::Read32(va + static_cast<uint32_t>(i * 4), 0u);
        std::memcpy(&out[i], &bits, sizeof(float));
        if (!std::isfinite(out[i])) return false;
    }
    return true;
}

void WriteRawMat34(uint32_t va, const float mat[12]) {
    if (!va || !safe_mem::CanAccess(va, 48u)) return;
    for (int i = 0; i < 12; ++i) {
        if (!std::isfinite(mat[i])) return;
    }
    for (int i = 0; i < 12; ++i) {
        uint32_t bits = 0u;
        std::memcpy(&bits, &mat[i], sizeof(bits));
        kernel::W32(va + static_cast<uint32_t>(i * 4), bits);
    }
}

void OrthonormalizeMat34(float m[12]) {
    // AGE Matrix34 layout: a (right) = m[0..2], b (up) = m[3..5], c (back/-fwd) = m[6..8], d (pos) = m[9..11].
    float bx = m[3], by = m[4], bz = m[5];
    float blen = std::sqrt(bx * bx + by * by + bz * bz);
    if (!std::isfinite(blen) || blen < 1e-4f) {
        bx = 0.0f; by = 1.0f; bz = 0.0f;
    } else {
        bx /= blen; by /= blen; bz /= blen;
    }
    float cx = m[6], cy = m[7], cz = m[8];
    const float dot_cb = cx * bx + cy * by + cz * bz;
    cx -= dot_cb * bx;
    cy -= dot_cb * by;
    cz -= dot_cb * bz;
    float clen = std::sqrt(cx * cx + cy * cy + cz * cz);
    if (!std::isfinite(clen) || clen < 1e-4f) {
        cx = 0.0f; cy = 0.0f; cz = -1.0f;
    } else {
        cx /= clen; cy /= clen; cz /= clen;
    }
    // Right-handed: a = b x c
    float ax = by * cz - bz * cy;
    float ay = bz * cx - bx * cz;
    float az = bx * cy - by * cx;
    float alen = std::sqrt(ax * ax + ay * ay + az * az);
    if (std::isfinite(alen) && alen > 1e-4f) {
        ax /= alen; ay /= alen; az /= alen;
    } else {
        ax = 1.0f; ay = 0.0f; az = 0.0f;
    }
    m[0] = ax; m[1] = ay; m[2] = az;
    m[3] = bx; m[4] = by; m[5] = bz;
    m[6] = cx; m[7] = cy; m[8] = cz;
}

Quat NormalizeQuat(Quat q) {
    const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!std::isfinite(len) || len < 1e-6f) return {0.0f, 0.0f, 0.0f, 1.0f};
    const float inv = 1.0f / len;
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

// Converts row-basis AGE Matrix34 (rows a, b, c) into a unit quaternion.
Quat Mat34ToQuat(const float m[12]) {
    // Matrix columns for standard column-vector convention R = [a^T | b^T | c^T]^T -> transpose of rows:
    // r00=m[0], r01=m[3], r02=m[6]
    // r10=m[1], r11=m[4], r12=m[7]
    // r20=m[2], r21=m[5], r22=m[8]
    const float r00 = m[0], r01 = m[3], r02 = m[6];
    const float r10 = m[1], r11 = m[4], r12 = m[7];
    const float r20 = m[2], r21 = m[5], r22 = m[8];
    const float trace = r00 + r11 + r22;
    Quat q{};
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (r21 - r12) / s;
        q.y = (r02 - r20) / s;
        q.z = (r10 - r01) / s;
    } else if (r00 > r11 && r00 > r22) {
        const float s = std::sqrt(std::max(1e-6f, 1.0f + r00 - r11 - r22)) * 2.0f;
        q.w = (r21 - r12) / s;
        q.x = 0.25f * s;
        q.y = (r01 + r10) / s;
        q.z = (r02 + r20) / s;
    } else if (r11 > r22) {
        const float s = std::sqrt(std::max(1e-6f, 1.0f + r11 - r00 - r22)) * 2.0f;
        q.w = (r02 - r20) / s;
        q.x = (r01 + r10) / s;
        q.y = 0.25f * s;
        q.z = (r12 + r21) / s;
    } else {
        const float s = std::sqrt(std::max(1e-6f, 1.0f + r22 - r00 - r11)) * 2.0f;
        q.w = (r10 - r01) / s;
        q.x = (r02 + r20) / s;
        q.y = (r12 + r21) / s;
        q.z = 0.25f * s;
    }
    return NormalizeQuat(q);
}

void QuatToMat34Basis(Quat q, float m[12]) {
    q = NormalizeQuat(q);
    const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    const float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    const float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;

    // Columns of R become rows a, b, c of AGE Matrix34:
    m[0] = 1.0f - 2.0f * (yy + zz);
    m[1] = 2.0f * (xy + wz);
    m[2] = 2.0f * (xz - wy);

    m[3] = 2.0f * (xy - wz);
    m[4] = 1.0f - 2.0f * (xx + zz);
    m[5] = 2.0f * (yz + wx);

    m[6] = 2.0f * (xz + wy);
    m[7] = 2.0f * (yz - wx);
    m[8] = 1.0f - 2.0f * (xx + yy);
}

float QuatAngularErrorRad(Quat a, Quat b) {
    float dot = std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
    dot = std::clamp(dot, 0.0f, 1.0f);
    return 2.0f * std::acos(dot);
}

Quat QuatSlerp(Quat a, Quat b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (dot < 0.0f) {
        dot = -dot;
        b.x = -b.x; b.y = -b.y; b.z = -b.z; b.w = -b.w;
    }
    if (dot > 0.9995f) {
        return NormalizeQuat({
            a.x + (b.x - a.x) * t,
            a.y + (b.y - a.y) * t,
            a.z + (b.z - a.z) * t,
            a.w + (b.w - a.w) * t,
        });
    }
    const float theta_0 = std::acos(std::clamp(dot, -1.0f, 1.0f));
    const float sin_theta_0 = std::sin(theta_0);
    if (sin_theta_0 < 1e-5f) return NormalizeQuat(a);
    const float theta = theta_0 * t;
    const float s0 = std::sin(theta_0 - theta) / sin_theta_0;
    const float s1 = std::sin(theta) / sin_theta_0;
    return NormalizeQuat({
        a.x * s0 + b.x * s1,
        a.y * s0 + b.y * s1,
        a.z * s0 + b.z * s1,
        a.w * s0 + b.w * s1,
    });
}

}  // namespace

void SyncVehCarModelMatrix(uint32_t veh_car_va, const float mat34[12]) {
    if (!veh_car_va || !safe_mem::CanAccess(veh_car_va + 0x10u, 4u)) return;
    const uint32_t veh_model = safe_mem::Read32(veh_car_va + 0x0Cu, 0u);
    if (!veh_model || !safe_mem::CanAccess(veh_model + 0xA0u, 48u)) return;
    WriteRawMat34(veh_model + 0xA0u, mat34);
    // Clear hidden flag ([vehCarModel + 0x26D], checked at sub_000FDC60 +0x265 on vehCarModel+8).
    if (safe_mem::CanAccess(veh_model + 0x26Du, 1u)) {
        WriteGuestByte(veh_model + 0x26Du, 0u);
    }
}

void ForceVehCarModelVisible(uint32_t veh_model_va, uint32_t vp_idx) {
    if (!veh_model_va || vp_idx >= 16u) return;
    const uint32_t vis_va = veh_model_va + vp_idx * 4u + 0x40u;
    if (safe_mem::CanAccess(vis_va, 4u)) {
        kernel::W32(vis_va, 1u);
    }
    if (safe_mem::CanAccess(veh_model_va + 0x26Du, 1u)) {
        WriteGuestByte(veh_model_va + 0x26Du, 0u);
    }
}

void CommitTransformNative(X86Context& ctx, uint8_t* base,
                           uint32_t veh_car_va, uint32_t veh_mat_va,
                           const float mat34[12], const float vel[3],
                           float yaw_rate, bool damp_pitch_roll) {
    if (!veh_car_va || !safe_mem::CanAccess(veh_car_va + 0x20u, 4u)) return;

    const uint32_t veh_sim = safe_mem::Read32(veh_car_va + 0x08u, 0u);
    const uint32_t collider = (veh_sim && safe_mem::CanAccess(veh_sim + 0x6Cu, 4u))
                                  ? safe_mem::Read32(veh_sim + 0x68u, 0u)
                                  : 0u;
    const uint32_t ics = (collider && safe_mem::CanAccess(collider + 0x14u, 4u))
                             ? safe_mem::Read32(collider + 0x10u, 0u)
                             : 0u;

    const SavedRegs saved = SavedRegs::Save(ctx);
    // Reserve guest scratch stack space for Matrix34 (48 bytes) + Vector3 (12 bytes) + call frame.
    const uint32_t scratch_base = (saved.esp - 256u) & ~0xFu;
    const bool scratch_ok = (scratch_base >= 0x10000u && safe_mem::CanAccess(scratch_base - 256u, 512u));

    bool used_native_collider = false;
    if (scratch_ok && collider && safe_mem::CanAccess(collider, 0x18u)) {
        const uint32_t col_inst = safe_mem::Read32(collider + 0x04u, 0u);
        const uint32_t col_vtbl = safe_mem::Read32(collider, 0u);
        if (col_inst && col_vtbl && safe_mem::CanAccess(col_inst + 0x10u, 48u) &&
            safe_mem::CanAccess(col_vtbl, 0x10u)) {
            const uint32_t mat_buf_va = scratch_base + 16u;
            WriteRawMat34(mat_buf_va, mat34);
            ctx.esp = scratch_base;
            X86_PUSH32(mat_buf_va);
            ctx.ecx = collider;
            X86_PUSH32(0u);
            sub_002A35A0(ctx, base);
            used_native_collider = true;
        }
    }

    if (!used_native_collider && veh_mat_va && safe_mem::CanAccess(veh_mat_va + 0x10u, 48u)) {
        WriteRawMat34(veh_mat_va + 0x10u, mat34);
        if (ics && safe_mem::CanAccess(ics + 0x5Cu, 48u)) {
            WriteRawMat34(ics + 0x5Cu, mat34);
        }
    }

    if (scratch_ok && ics && safe_mem::CanAccess(ics, 0x8Cu)) {
        const uint32_t vel_buf_va = scratch_base + 80u;
        WriteGuestFloat(vel_buf_va + 0u, std::isfinite(vel[0]) ? vel[0] : 0.0f);
        WriteGuestFloat(vel_buf_va + 4u, std::isfinite(vel[1]) ? vel[1] : 0.0f);
        WriteGuestFloat(vel_buf_va + 8u, std::isfinite(vel[2]) ? vel[2] : 0.0f);
        ctx.esp = scratch_base;
        X86_PUSH32(vel_buf_va);
        ctx.ecx = ics;
        X86_PUSH32(0u);
        sub_003432B0(ctx, base);

        // Stabilize angular velocity: dampen runaway pitch/roll while preserving smooth yaw rate.
        const float cur_wx = ReadGuestFloat(ics + 0x50u, 0.0f);
        const float cur_wy = ReadGuestFloat(ics + 0x54u, 0.0f);
        const float cur_wz = ReadGuestFloat(ics + 0x58u, 0.0f);
        const float target_wy = std::isfinite(yaw_rate) ? std::clamp(yaw_rate, -6.0f, 6.0f) : 0.0f;
        if (damp_pitch_roll) {
            WriteGuestFloat(ics + 0x50u, cur_wx * 0.55f);
            WriteGuestFloat(ics + 0x54u, cur_wy + (target_wy - cur_wy) * 0.45f);
            WriteGuestFloat(ics + 0x58u, cur_wz * 0.55f);
        } else {
            WriteGuestFloat(ics + 0x50u, 0.0f);
            WriteGuestFloat(ics + 0x54u, target_wy);
            WriteGuestFloat(ics + 0x58u, 0.0f);
            WriteGuestFloat(ics + 0x38u, 0.0f);
            WriteGuestFloat(ics + 0x3Cu, 0.0f);
            WriteGuestFloat(ics + 0x40u, 0.0f);
        }
    }

    saved.Restore(ctx);

    // Ensure phInst + 0x10 (if distinct from collider->inst) and vehCarModel + 0xA0..+0xCC stay locked in phase.
    if (veh_mat_va && safe_mem::CanAccess(veh_mat_va + 0x10u, 48u)) {
        WriteRawMat34(veh_mat_va + 0x10u, mat34);
    }
    SyncVehCarModelMatrix(veh_car_va, mat34);
}

void ReconcileRemoteVehCar(X86Context& ctx, uint8_t* base,
                           const ReconcileParams& params,
                           float out_mat34[12], float out_vel[3],
                           bool& io_initialized) {
    if (!params.peer) return;
    const online::RemoteVehicleState& peer = *params.peer;
    const float dt = std::clamp(params.dt, 0.001f, 0.08f);

    // 1. Dead-reckon authoritative target pose from latest snapshot (tapered past 75ms to prevent braking overshoot).
    const float raw_age_s = std::max(0.0f, static_cast<float>(peer.rx_age_ms) * 0.001f);
    const float lead_s = (raw_age_s <= 0.075f)
                             ? raw_age_s
                             : (0.075f + std::min(raw_age_s - 0.075f, 0.075f) * 0.45f);

    const float nvx = std::isfinite(peer.vel[0]) ? peer.vel[0] : 0.0f;
    const float nvy = std::isfinite(peer.vel[1]) ? peer.vel[1] : 0.0f;
    const float nvz = std::isfinite(peer.vel[2]) ? peer.vel[2] : 0.0f;

    float target_mat[12]{};
    std::memcpy(target_mat, peer.mat34, sizeof(target_mat));
    target_mat[9]  += nvx * lead_s;
    target_mat[10] += nvy * lead_s;
    target_mat[11] += nvz * lead_s;

    if (std::isfinite(peer.yaw_rate) && std::fabs(peer.yaw_rate) > 0.01f && lead_s > 0.001f) {
        const float dyaw = std::clamp(peer.yaw_rate * lead_s, -0.25f, 0.25f);
        const float cy = std::cos(dyaw);
        const float sy = std::sin(dyaw);
        const float ax = target_mat[0], ay = target_mat[1], az = target_mat[2];
        const float cx = target_mat[6], cy_v = target_mat[7], cz = target_mat[8];
        target_mat[0] = ax * cy - cx * sy;
        target_mat[1] = ay * cy - cy_v * sy;
        target_mat[2] = az * cy - cz * sy;
        target_mat[6] = cx * cy + ax * sy;
        target_mat[7] = cy_v * cy + ay * sy;
        target_mat[8] = cz * cy + az * sy;
    }
    OrthonormalizeMat34(target_mat);
    const Quat target_q = Mat34ToQuat(target_mat);

    // 2. Read current simulated pose & velocity (from live physics when cooperative, or last smoothed state).
    float cur_mat[12]{};
    float cur_vel[3] = {out_vel[0], out_vel[1], out_vel[2]};
    bool have_cur = io_initialized;

    if (have_cur && params.cooperative_physics && params.veh_mat_va != 0u) {
        if (ReadRawMat34(params.veh_mat_va + 0x10u, cur_mat)) {
            OrthonormalizeMat34(cur_mat);
            // Guard against corrupt/underground physics state (e.g. first frame after unparking from y = -500).
            if (cur_mat[10] < -100.0f || cur_mat[4] < 0.15f) {
                have_cur = false;
            }
        } else {
            std::memcpy(cur_mat, out_mat34, sizeof(cur_mat));
        }

        const uint32_t veh_sim = safe_mem::CanAccess(params.veh_car_va + 0x0Cu, 4u)
                                     ? safe_mem::Read32(params.veh_car_va + 0x08u, 0u)
                                     : 0u;
        const uint32_t collider = (veh_sim && safe_mem::CanAccess(veh_sim + 0x6Cu, 4u))
                                      ? safe_mem::Read32(veh_sim + 0x68u, 0u)
                                      : 0u;
        const uint32_t ics = (collider && safe_mem::CanAccess(collider + 0x14u, 4u))
                                 ? safe_mem::Read32(collider + 0x10u, 0u)
                                 : 0u;
        if (ics && safe_mem::CanAccess(ics + 0x44u, 12u)) {
            cur_vel[0] = ReadGuestFloat(ics + 0x44u, cur_vel[0]);
            cur_vel[1] = ReadGuestFloat(ics + 0x48u, cur_vel[1]);
            cur_vel[2] = ReadGuestFloat(ics + 0x4Cu, cur_vel[2]);
        }
    } else if (have_cur) {
        std::memcpy(cur_mat, out_mat34, sizeof(cur_mat));
        // Kinematic advance for distant/sleeping cars so motion has zero steady-state lag.
        cur_mat[9]  += cur_vel[0] * dt;
        cur_mat[10] += cur_vel[1] * dt;
        cur_mat[11] += cur_vel[2] * dt;
    }

    const float dx = target_mat[9] - cur_mat[9];
    const float dy = target_mat[10] - cur_mat[10];
    const float dz = target_mat[11] - cur_mat[11];
    const float err_xz = std::sqrt(dx * dx + dz * dz);

    const float dvx = nvx - cur_vel[0];
    const float dvy = nvy - cur_vel[1];
    const float dvz = nvz - cur_vel[2];
    const float dv_xz = std::sqrt(dvx * dvx + dvz * dvz);

    // 3. Rockstar sub_002C0540 / sub_001B3A80 thresholds: hard-snap on >20m XZ, >6m Y, or uninitialized.
    if (!have_cur || err_xz > 20.0f || std::fabs(dy) > 6.0f) {
        std::memcpy(out_mat34, target_mat, sizeof(target_mat));
        out_vel[0] = nvx;
        out_vel[1] = nvy;
        out_vel[2] = nvz;
        io_initialized = true;
        CommitTransformNative(ctx, base, params.veh_car_va, params.veh_mat_va,
                              out_mat34, out_vel, peer.yaw_rate, false);
        return;
    }

    // 4. Smooth Rockstar-style proportional position, velocity, and Quaternion SLERP reconciliation.
    float next_mat[12]{};
    std::memcpy(next_mat, cur_mat, sizeof(next_mat));

    if (params.cooperative_physics) {
        // Gentle proportional spring pull that lets real wheel/suspension physics absorb bumps smoothly
        // while keeping tight lane/corner accuracy at 30 Hz.
        const float k_pos = std::min(22.0f, 7.5f + err_xz * 2.2f);
        const float t_pos = 1.0f - std::exp(-k_pos * dt);
        // Rockstar's vertical blend (t + 0.2) keeps tires planted on hills without floating.
        const float t_y = std::clamp(t_pos + 0.18f * (dt * 60.0f), 0.12f, 0.70f);
        next_mat[9]  = cur_mat[9]  + dx * t_pos;
        next_mat[10] = cur_mat[10] + dy * t_y;
        next_mat[11] = cur_mat[11] + dz * t_pos;

        if (dv_xz > 20.0f) {
            out_vel[0] = nvx;
            out_vel[1] = nvy;
            out_vel[2] = nvz;
        } else {
            const float k_vel = std::min(24.0f, 10.0f + dv_xz * 1.4f);
            const float t_vel = 1.0f - std::exp(-k_vel * dt);
            const float t_vy = 1.0f - std::exp(-16.0f * dt);
            out_vel[0] = cur_vel[0] + dvx * t_vel;
            out_vel[1] = cur_vel[1] + dvy * t_vy;
            out_vel[2] = cur_vel[2] + dvz * t_vel;
        }

        const Quat cur_q = Mat34ToQuat(cur_mat);
        const float ang = QuatAngularErrorRad(cur_q, target_q);
        if (ang > 1.0f) {
            QuatToMat34Basis(target_q, next_mat);
        } else if (ang > 0.002f) {
            // Rockstar sub_001B3A80 scales SLERP by angular error so small suspension pitch stays smooth.
            const float k_rot = std::min(24.0f, 11.0f + ang * 10.0f);
            const float t_rot = 1.0f - std::exp(-k_rot * dt);
            QuatToMat34Basis(QuatSlerp(cur_q, target_q, t_rot), next_mat);
        }
    } else {
        const float k_pos = (err_xz > 1.0f) ? std::min(26.0f, 15.0f + (err_xz - 1.0f) * 2.5f) : 15.0f;
        const float t_pos = 1.0f - std::exp(-k_pos * dt);
        const float t_y = 1.0f - std::exp(-22.0f * dt);
        const float t_vel = 1.0f - std::exp(-24.0f * dt);
        const float t_rot = 1.0f - std::exp(-20.0f * dt);

        next_mat[9]  = cur_mat[9]  + dx * t_pos;
        next_mat[10] = cur_mat[10] + dy * t_y;
        next_mat[11] = cur_mat[11] + dz * t_pos;

        out_vel[0] = cur_vel[0] + dvx * t_vel;
        out_vel[1] = cur_vel[1] + dvy * t_vel;
        out_vel[2] = cur_vel[2] + dvz * t_vel;

        const Quat cur_q = Mat34ToQuat(cur_mat);
        const float ang = QuatAngularErrorRad(cur_q, target_q);
        if (ang > 1.0f) {
            QuatToMat34Basis(target_q, next_mat);
        } else {
            QuatToMat34Basis(QuatSlerp(cur_q, target_q, t_rot), next_mat);
        }
    }

    OrthonormalizeMat34(next_mat);
    std::memcpy(out_mat34, next_mat, sizeof(next_mat));
    io_initialized = true;

    CommitTransformNative(ctx, base, params.veh_car_va, params.veh_mat_va,
                          out_mat34, out_vel, peer.yaw_rate, params.cooperative_physics);
}

bool SanitizeRemoteSmokeState(uint32_t veh_car_va,
                              bool burnout_on, bool handbrake_on,
                              bool braking_on, bool wrecked_on,
                              float damage_norm) {
    if (!veh_car_va || !safe_mem::CanAccess(veh_car_va + 0x18u, 4u)) return false;

    bool dmg_clamped = false;
    // 1. Engine smoke guard (sub_00115AB0 emits engineSmoke above 0.6364 * max_dmg and engineFire above 0.8182).
    // Never let local physics/reconciliation bumps push a healthy remote car over the engine-smoke threshold.
    const uint32_t veh_dmg = safe_mem::Read32(veh_car_va + 0x14u, 0u);
    if (veh_dmg && safe_mem::CanAccess(veh_dmg, 0x30u)) {
        const uint32_t dmg_cfg = safe_mem::Read32(veh_dmg + 0x0Cu, 0u);
        if (dmg_cfg && safe_mem::CanAccess(dmg_cfg + 0x0Cu, 4u)) {
            const float max_dmg = ReadGuestFloat(dmg_cfg + 0x0Cu, 0.0f);
            if (std::isfinite(max_dmg) && max_dmg > 1.0f) {
                float eff_norm = 0.0f;
                if (wrecked_on) {
                    eff_norm = std::max(damage_norm, 0.90f);
                } else if (damage_norm >= 0.65f) {
                    eff_norm = std::clamp(damage_norm, 0.65f, 0.80f);
                } else if (damage_norm >= 0.15f) {
                    // Keep cosmetic damage safely below the 0.6364 engine-smoke threshold.
                    eff_norm = std::min(damage_norm, 0.52f);
                }
                const float target_dmg = std::clamp(eff_norm, 0.0f, 0.95f) * max_dmg;
                const float prev_dmg = ReadGuestFloat(veh_dmg + 0x24u, 0.0f);
                if (target_dmg < 0.05f && std::isfinite(prev_dmg) && prev_dmg > 0.05f) {
                    dmg_clamped = true;
                }
                WriteGuestFloat(veh_dmg + 0x24u, target_dmg);
                WriteGuestFloat(veh_dmg + 0x28u, target_dmg);
            }
        }
    }

    // 2. Tire slip smoke guard (sub_001155B0 reads [vehWheel + 0x15C] slip intensity on [vehCarSim + 0xD8..+0xE4]).
    // When the remote peer is cruising normally (not doing a burnout, handbrake drift, or hard braking),
    // cap excessive reconciliation-induced wheel slip so cars don't spew constant tire smoke while driving straight.
    if (!burnout_on && !handbrake_on && !braking_on) {
        const uint32_t veh_sim = safe_mem::Read32(veh_car_va + 0x08u, 0u);
        if (veh_sim && safe_mem::CanAccess(veh_sim + 0xD8u, 16u)) {
            for (uint32_t w = 0u; w < 4u; ++w) {
                const uint32_t wheel_va = safe_mem::Read32(veh_sim + 0xD8u + w * 4u, 0u);
                if (wheel_va && safe_mem::CanAccess(wheel_va + 0x15Cu, 4u)) {
                    const float slip = ReadGuestFloat(wheel_va + 0x15Cu, 0.0f);
                    if (slip > 0.25f) {
                        WriteGuestFloat(wheel_va + 0x15Cu, 0.0f);
                    }
                }
            }
        }
    }

    return dmg_clamped;
}

namespace {
std::mutex g_anti_cull_mu;
std::array<uint32_t, 32> g_anti_cull_models{};
size_t g_anti_cull_count = 0u;

bool IsAntiCullModel(uint32_t veh_model_va) {
    if (!veh_model_va) return false;
    std::lock_guard<std::mutex> lock(g_anti_cull_mu);
    for (size_t i = 0u; i < g_anti_cull_count; ++i) {
        if (g_anti_cull_models[i] == veh_model_va) return true;
    }
    return false;
}
}  // namespace

void SetAntiCullModels(const uint32_t* models, size_t count) {
    std::lock_guard<std::mutex> lock(g_anti_cull_mu);
    const size_t n = (models != nullptr) ? std::min(count, g_anti_cull_models.size()) : 0u;
    for (size_t i = 0u; i < n; ++i) {
        g_anti_cull_models[i] = models[i];
    }
    g_anti_cull_count = n;
}

}  // namespace online_net_sync
}  // namespace game

// Override vehCarModel::UpdateVisibility (sub_000FB880, __thiscall ret 0x08):
// Keeps bound remote online vehicles within kAntiCullOverrideMaxDist visible across sector bounds.
X86_FUNC(sub_000FB880) {
    const uint32_t veh_model_va = ctx.ecx;
    const uint32_t vp_idx = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    __imp__sub_000FB880(ctx, base);
    if (game::online_net_sync::IsAntiCullModel(veh_model_va)) {
        game::online_net_sync::ForceVehCarModelVisible(veh_model_va, vp_idx);
    }
}
