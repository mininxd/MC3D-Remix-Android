#include "game/online_vehicle_visuals.h"

#include "common/options.h"
#include "game/guest_mem_safe.h"
#include "game/object_logger.h"
#include "kernel/kernel.h"

#include <cstring>
#include <vector>

namespace game {
namespace online_visuals {

namespace {

std::string EncodeBase64(const uint8_t* data, size_t len) {
    static constexpr char kTab[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2u) / 3u) * 4u);
    for (size_t i = 0; i < len; i += 3u) {
        const uint32_t b0 = data[i];
        const uint32_t b1 = (i + 1u < len) ? data[i + 1u] : 0u;
        const uint32_t b2 = (i + 2u < len) ? data[i + 2u] : 0u;
        const uint32_t tri = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kTab[(tri >> 18) & 0x3Fu]);
        out.push_back(kTab[(tri >> 12) & 0x3Fu]);
        out.push_back((i + 1u < len) ? kTab[(tri >> 6) & 0x3Fu] : '=');
        out.push_back((i + 2u < len) ? kTab[tri & 0x3Fu] : '=');
    }
    return out;
}

bool DecodeBase64(const std::string& b64, std::vector<uint8_t>& out) {
    out.clear();
    if (b64.empty() || (b64.size() & 3u) != 0u) return false;
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    out.reserve((b64.size() / 4u) * 3u);
    for (size_t i = 0; i < b64.size(); i += 4u) {
        const int v0 = val(b64[i]);
        const int v1 = val(b64[i + 1u]);
        const bool p2 = (b64[i + 2u] == '=');
        const bool p3 = (b64[i + 3u] == '=');
        const int v2 = p2 ? 0 : val(b64[i + 2u]);
        const int v3 = p3 ? 0 : val(b64[i + 3u]);
        if (v0 < 0 || v1 < 0 || v2 < 0 || v3 < 0) return false;
        const uint32_t tri = (uint32_t(v0) << 18) | (uint32_t(v1) << 12) | (uint32_t(v2) << 6) | uint32_t(v3);
        out.push_back(static_cast<uint8_t>((tri >> 16) & 0xFFu));
        if (!p2) out.push_back(static_cast<uint8_t>((tri >> 8) & 0xFFu));
        if (!p3) out.push_back(static_cast<uint8_t>(tri & 0xFFu));
    }
    return !out.empty();
}

}  // namespace

bool ReadAppearanceFromVData(uint32_t vdata_va, online::VehicleAppearance& out) {
    if (!vdata_va || !safe_mem::CanAccess(vdata_va, 0x108u)) return false;
    const std::string model = safe_mem::ReadSanitizedCString(vdata_va + 0xE3u, 22);
    if (model.empty()) return false;

    out.model = model;
    out.paint_finish = safe_mem::Read8(vdata_va + 0x3Fu, 0u);
    out.paint_color = safe_mem::Read8(vdata_va + 0x40u, 0u);
    out.rim_id = safe_mem::Read16(vdata_va + 0x78u, 0u);

    uint8_t raw[kV2TotalSize]{};
    bool any_nonzero = false;
    for (uint32_t i = 0u; i < kV2HeadSize; ++i) {
        const uint8_t b = safe_mem::Read8(vdata_va + kV2HeadOffset + i, 0u);
        raw[i] = b;
        if (b != 0u) any_nonzero = true;
    }
    for (uint32_t i = 0u; i < kV2TailSize; ++i) {
        const uint8_t b = safe_mem::Read8(vdata_va + kV2TailOffset + i, 0u);
        raw[kV2HeadSize + i] = b;
        if (b != 0u) any_nonzero = true;
    }
    out.custom_b64 = any_nonzero ? EncodeBase64(raw, kV2TotalSize) : std::string{};
    return true;
}

bool ApplyCustomBlobToVData(uint8_t* base, uint32_t vdata_va, const std::string& custom_b64) {
    if (!game::Opt().online_show_mods) return false;
    if (!base || !vdata_va || custom_b64.empty() || !safe_mem::CanAccess(vdata_va, 0x108u)) return false;

    std::vector<uint8_t> decoded;
    if (!DecodeBase64(custom_b64, decoded)) return false;

    if (decoded.size() == kV2TotalSize) {
        std::memcpy(base + vdata_va + kV2HeadOffset, decoded.data(), kV2HeadSize);
        // Copy exact 13 tail bytes (+0xF9..+0x105) matching mcVehicleData::operator= (sub_00271E20 @ 00271E60..00271E7F).
        std::memcpy(base + vdata_va + kV2TailOffset, decoded.data() + kV2HeadSize, 13u);
        // Match mcVehicleData::operator= exact dirty mask 0x3FFF (00271E82) — never set bits 14..31 (0xFFFFFFFF)!
        kernel::W32(vdata_va + 0x08u, 0x3FFFu);
        return true;
    }
    if (decoded.size() == kV1Size) {
        std::memcpy(base + vdata_va + kV1Offset, decoded.data(), kV1Size);
        kernel::W32(vdata_va + 0x08u, 0x3FFFu);
        return true;
    }
    return false;
}

bool SyncLiveRemoteSlotVData(uint8_t* base, uint32_t slot_vdata_va,
                             const std::string& slot_model,
                             const online::VehicleAppearance& peer_veh,
                             std::string& slot_applied_sig,
                             uint32_t player_id) {
    if (!game::Opt().online_show_mods) return false;
    if (!base || !slot_vdata_va || peer_veh.custom_b64.empty()) return false;
    // CRITICAL: Never apply a peer's bodykit/bumper customization blob to a slot holding a DIFFERENT car model!
    if (slot_model.empty() || peer_veh.model.empty() || slot_model != peer_veh.model) return false;
    if (slot_applied_sig == peer_veh.custom_b64) return false;

    if (!ApplyCustomBlobToVData(base, slot_vdata_va, peer_veh.custom_b64)) return false;
    slot_applied_sig = peer_veh.custom_b64;

    game::objlog::LogOnlineEvent(
        false, "VEH_MODS", (static_cast<uint64_t>(player_id) << 16) ^ static_cast<uint64_t>(peer_veh.rim_id),
        "pid=%u model=%s finish=%u color=%u rim=%u blobLen=%zu",
        player_id, peer_veh.model.c_str(), peer_veh.paint_finish, peer_veh.paint_color,
        peer_veh.rim_id, peer_veh.custom_b64.size());
    return true;
}

}  // namespace online_visuals
}  // namespace game
