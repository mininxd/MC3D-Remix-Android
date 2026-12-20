#include "game/mp_spawn_logger.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "game/guest_mem_safe.h"
#include "game/log_severity.h"
#include "game/object_logger.h"
#include "game/object_logger_io.h"
#include "kernel/kernel.h"

namespace game {
namespace mp_spawn_log {

namespace {

uint32_t g_logged_gen_load = 0u;
uint32_t g_logged_gen_countdown = 0u;

const char* StageName(Stage s) {
    return (s == Stage::LoadRelease) ? "LOAD_RELEASE" : "COUNTDOWN_START";
}

bool ReadPosAt(uint32_t mat34_va, float out[3]) {
    if (!mat34_va || !safe_mem::CanAccess(mat34_va, 48u)) return false;
    std::memcpy(&out[0], kernel::HostPtr(mat34_va + 36u), 4u);
    std::memcpy(&out[1], kernel::HostPtr(mat34_va + 40u), 4u);
    std::memcpy(&out[2], kernel::HostPtr(mat34_va + 44u), 4u);
    return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
}

void LogSingleCar(const char* stage,
                  uint16_t race_id,
                  uint32_t session_gen,
                  int local_grid_slot,
                  uint32_t race_state,
                  const CarSnapshot& car) {
    const uint32_t veh_va = car.veh_va;
    const uint32_t veh_sim = (veh_va && safe_mem::CanAccess(veh_va + 0x0Cu, 4u))
                                 ? safe_mem::Read32(veh_va + 0x08u, 0u)
                                 : 0u;
    const uint32_t veh_mat = (veh_va && safe_mem::CanAccess(veh_va + 0x20u, 4u))
                                 ? safe_mem::Read32(veh_va + 0x1Cu, 0u)
                                 : 0u;
    const uint32_t collider = (veh_sim && safe_mem::CanAccess(veh_sim + 0x6Cu, 4u))
                                  ? safe_mem::Read32(veh_sim + 0x68u, 0u)
                                  : 0u;
    const uint32_t col_inst = (collider && safe_mem::CanAccess(collider + 0x08u, 4u))
                                  ? safe_mem::Read32(collider + 0x04u, 0u)
                                  : 0u;
    const uint32_t ics = (collider && safe_mem::CanAccess(collider + 0x14u, 4u))
                             ? safe_mem::Read32(collider + 0x10u, 0u)
                             : 0u;

    float inst_xyz[3]{};
    float ics_xyz[3]{};
    float col_xyz[3]{};
    float last_xyz[3]{};
    const bool has_inst = veh_mat && ReadPosAt(veh_mat + 0x10u, inst_xyz);
    const bool has_ics = ics && ReadPosAt(ics + 0x5Cu, ics_xyz);
    const bool has_col = col_inst && ReadPosAt(col_inst + 0x10u, col_xyz);
    const bool has_last = collider && ReadPosAt(collider + 0x18u, last_xyz);

    const float dy_inst_ics = (has_inst && has_ics) ? (inst_xyz[1] - ics_xyz[1]) : 0.0f;
    const char* safe_nick = (car.nickname && car.nickname[0]) ? car.nickname : "-";
    const char* safe_model = (car.model && car.model[0]) ? car.model : "-";

    objlog::detail::WriteFormatted(
        logfmt::Severity::Warn, true,
        "[MP_SPAWN] stage=%s race=%u gen=%u state=%u grid=%d role=%s pid=%u slot=%d nick=\"%s\" model=\"%s\" "
        "veh=0x%08X racer=0x%08X "
        "inst=(%.3f,%.3f,%.3f)%s ics=(%.3f,%.3f,%.3f)%s col=(%.3f,%.3f,%.3f)%s lastY=%.3f dy=%.3f",
        stage, static_cast<unsigned>(race_id), session_gen, race_state, local_grid_slot,
        car.role ? car.role : "REMOTE", car.player_id, car.slot_idx, safe_nick, safe_model,
        veh_va, car.racer_va,
        inst_xyz[0], inst_xyz[1], inst_xyz[2], has_inst ? "" : "!",
        ics_xyz[0], ics_xyz[1], ics_xyz[2], has_ics ? "" : "!",
        col_xyz[0], col_xyz[1], col_xyz[2], has_col ? "" : "!",
        has_last ? last_xyz[1] : 0.0f, dy_inst_ics);
}

}  // namespace

void ResetIfIdle(bool in_online_race, uint32_t session_gen) {
    if (!in_online_race || session_gen == 0u) {
        g_logged_gen_load = 0u;
        g_logged_gen_countdown = 0u;
    }
}

void LogRaceStartCars(Stage stage,
                      uint16_t race_id,
                      uint32_t session_gen,
                      int local_grid_slot,
                      uint32_t race_state,
                      uint32_t local_veh_va,
                      const char* local_model,
                      const CarSnapshot* remotes,
                      uint32_t remote_count) {
    if (session_gen == 0u) return;
    uint32_t& latch = (stage == Stage::LoadRelease) ? g_logged_gen_load : g_logged_gen_countdown;
    if (latch == session_gen) return;
    latch = session_gen;

    objlog::Init();
    const char* stage_name = StageName(stage);
    CarSnapshot local{};
    local.role = "LOCAL";
    local.slot_idx = local_grid_slot;
    local.veh_va = local_veh_va;
    local.nickname = "self";
    local.model = local_model ? local_model : "";
    LogSingleCar(stage_name, race_id, session_gen, local_grid_slot, race_state, local);

    if (!remotes) return;
    for (uint32_t i = 0u; i < remote_count; ++i) {
        if (remotes[i].veh_va == 0u) continue;
        LogSingleCar(stage_name, race_id, session_gen, local_grid_slot, race_state, remotes[i]);
    }
}

}  // namespace mp_spawn_log
}  // namespace game
