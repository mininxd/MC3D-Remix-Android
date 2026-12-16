#pragma once
// Modular Online Vehicle Visual Customization Sync:
// Captures and applies full mcVehicleData visual modifications (paint finish, paint color/brightness/pearl,
// rims, wheel size/width/tires, brakes, exhausts, bodykits, spoilers, hoods, vinyls, decals, neon, window tint,
// hydraulics, and license plate) with backward compatibility for legacy 215-byte blobs, gated by
// Options::online_show_mods ("Show player modifications", OFF by default).

#include <cstdint>
#include <string>

#include "common/online_client.h"

namespace game {
namespace online_visuals {

// Legacy v1 blob: +0x0C..+0xE2 (215 bytes).
// Full v2 blob:   +0x08..+0xE2 (219 bytes, includes exact dirty/installed-parts bitmask at +0x08)
//               + +0xF9..+0x107 (15 tail bytes after the 22-byte model name at +0xE3..+0xF8) = 234 bytes total.
constexpr uint32_t kV1Offset = 0x0Cu;
constexpr uint32_t kV1Size = 0xD7u;          // 215 bytes
constexpr uint32_t kV2HeadOffset = 0x08u;
constexpr uint32_t kV2HeadSize = 0xDBu;      // 219 bytes (+0x08..+0xE2)
constexpr uint32_t kV2TailOffset = 0xF9u;
constexpr uint32_t kV2TailSize = 0x0Fu;      // 15 bytes (+0xF9..+0x107)
constexpr uint32_t kV2TotalSize = kV2HeadSize + kV2TailSize;  // 234 bytes

struct VisualSyncResult {
    bool changed = false;
    uint32_t dirty_mask = 0u;
    bool bodykit_changed = false;
};

// Reads local player's full mcVehicleData appearance (model, paint, rims, and full 234-byte customization blob).
// Zeroes the volatile dirty-mask dword (+0x08..+0x0B) so runtime dirty-flag flips never cause fake rev changes.
bool ReadAppearanceFromVData(uint32_t vdata_va, online::VehicleAppearance& out);

// Zero-allocation fast-path for per-frame Cruise ticks: hashes normalized raw mcVehicleData bytes first and
// only builds strings / Base64 encodes when the player's actual vehicle appearance changes (or force == true).
bool ReadAppearanceFromVDataIfChanged(uint32_t vdata_va, uint64_t& in_out_hash,
                                      online::VehicleAppearance& out, bool force = false);

// Applies a peer's custom_b64 blob (supports both 234-byte v2 and 215-byte legacy v1) into guest mcVehicleData*
// when Options::online_show_mods is enabled. Returns true if full custom blob was applied.
bool ApplyCustomBlobToVData(uint8_t* base, uint32_t vdata_va, const std::string& custom_b64);

// Applies live visual updates onto an already-spawned online mcRacer slot when the slot's loaded model
// matches peer_veh.model, computing the minimal MC3 dirty bitmask (verified against sub_00272020)
// so paint/rim-only edits skip expensive full bodykit/vinyl rebuilds.
VisualSyncResult SyncLiveRemoteSlotVData(uint8_t* base, uint32_t slot_vdata_va,
                                         const std::string& slot_model,
                                         const online::VehicleAppearance& peer_veh,
                                         std::string& slot_applied_sig,
                                         uint32_t player_id);

// Applies safe model-independent cosmetics (paint finish/color, front/rear rims, window tint/neon)
// onto a fallback remote slot whose preloaded car model differs from peer_veh.model, NEVER touching
// model-specific bodykit/bumper indices (+0x24..+0x32) so exterior geometry stays 100% intact.
VisualSyncResult SyncSafePartialCosmetics(uint8_t* base, uint32_t slot_vdata_va,
                                          const online::VehicleAppearance& peer_veh,
                                          uint8_t& slot_paint_finish,
                                          uint8_t& slot_paint_color,
                                          uint16_t& slot_rim_id,
                                          std::string& slot_partial_sig);

}  // namespace online_visuals
}  // namespace game
