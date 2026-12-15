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

// Reads local player's full mcVehicleData appearance (model, paint, rims, and full 234-byte customization blob).
bool ReadAppearanceFromVData(uint32_t vdata_va, online::VehicleAppearance& out);

// Applies a peer's custom_b64 blob (supports both 234-byte v2 and 215-byte legacy v1) into guest mcVehicleData*
// when Options::online_show_mods is enabled. Returns true if full custom blob was applied.
bool ApplyCustomBlobToVData(uint8_t* base, uint32_t vdata_va, const std::string& custom_b64);

// Applies live visual updates (paint finish/color + mcVehicleData sync) onto an already-spawned online mcRacer
// slot ONLY when Options::online_show_mods is enabled and the slot's loaded model matches peer_veh.model.
bool SyncLiveRemoteSlotVData(uint8_t* base, uint32_t slot_vdata_va,
                             const std::string& slot_model,
                             const online::VehicleAppearance& peer_veh,
                             std::string& slot_applied_sig,
                             uint32_t player_id);

}  // namespace online_visuals
}  // namespace game
