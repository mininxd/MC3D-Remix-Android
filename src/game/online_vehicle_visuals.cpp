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

// Map a changed mcVehicleData guest byte offset to its exact dirty bitmask (verified in sub_00272020).
uint32_t DirtyBitForGuestOffset(uint32_t off) {
    if (off >= 0x24u && off <= 0x30u) return 0x0002u;  // bodykit / bumpers / skirts / hood / spoiler
    if (off == 0x32u) return 0x0002u;                  // bodykit / aero
    if (off == 0x31u) return 0x2000u;
    if (off >= 0x20u && off <= 0x23u) return 0x0004u;  // paint pearl / trim
    if (off >= 0x33u && off <= 0x35u) return 0x0008u;  // vinyl / livery
    if (off >= 0x36u && off <= 0x3Eu) return 0x0010u;  // vinyl / accent colors
    if (off == 0x3Fu || off == 0x40u) return 0x0100u;  // primary paint finish & color
    if ((off >= 0x65u && off <= 0x7Fu) || off == 0x96u) return 0x0020u;  // rims / wheels / tires / brakes
    if (off == 0x94u || off == 0x95u) return 0x0040u;  // exhaust / special accessory
    if ((off >= 0x16u && off <= 0x1Du) || (off >= 0x56u && off <= 0x64u)) return 0x0081u;  // stance / hydraulics
    if (off == 0xAAu || off == 0xACu) return 0x0800u;
    if (off == 0xABu) return 0x0400u;
    if (off == 0xAEu) return 0x1000u;
    if (off >= 0xA1u && off <= 0xAFu) return 0x0200u;  // neon / tint / interior / plate
    return 0x3FFFu;
}

uint32_t ComputeMinimalDirtyMask(const std::vector<uint8_t>& prev_blob,
                                 const std::vector<uint8_t>& next_blob) {
    if (prev_blob.size() != next_blob.size()) {
        return 0x3FFFu;
    }
    uint32_t mask = 0u;
    if (next_blob.size() == kV2TotalSize) {
        // Skip +0x08..+0x0B (the dirty mask dword itself) when diffing actual appearance bytes.
        for (uint32_t i = 4u; i < kV2HeadSize; ++i) {
            if (prev_blob[i] != next_blob[i]) {
                mask |= DirtyBitForGuestOffset(kV2HeadOffset + i);
            }
        }
        for (uint32_t i = 0u; i < 13u; ++i) {
            if (prev_blob[kV2HeadSize + i] != next_blob[kV2HeadSize + i]) {
                mask |= 0x3FFFu;
                break;
            }
        }
    } else if (next_blob.size() == kV1Size) {
        for (uint32_t i = 0u; i < kV1Size; ++i) {
            if (prev_blob[i] != next_blob[i]) {
                mask |= DirtyBitForGuestOffset(kV1Offset + i);
            }
        }
    } else {
        return 0x3FFFu;
    }
    return mask & 0x3FFFu;
}

bool ReadNormalizedRawVData(uint32_t vdata_va, uint8_t raw[kV2TotalSize], bool& any_nonzero) {
    any_nonzero = false;
    // Skip +0x08..+0x0B (raw[0..3]): MC3 toggles this dirty-mask dword dynamically during gameplay,
    // which otherwise produced spurious hash/rev changes and redundant VEH_INFO uploads every few seconds.
    raw[0] = raw[1] = raw[2] = raw[3] = 0u;
    for (uint32_t i = 4u; i < kV2HeadSize; ++i) {
        const uint8_t b = safe_mem::Read8(vdata_va + kV2HeadOffset + i, 0u);
        raw[i] = b;
        if (b != 0u) any_nonzero = true;
    }
    for (uint32_t i = 0u; i < kV2TailSize; ++i) {
        const uint8_t b = safe_mem::Read8(vdata_va + kV2TailOffset + i, 0u);
        raw[kV2HeadSize + i] = b;
        if (b != 0u) any_nonzero = true;
    }
    return true;
}

uint64_t HashRawAppearance(uint32_t vdata_va, const uint8_t raw[kV2TotalSize]) {
    uint64_t h = 14695981039346656037ull;
    auto mix = [&](uint8_t b) {
        h ^= static_cast<uint64_t>(b);
        h *= 1099511628211ull;
    };
    for (uint32_t i = 0u; i < 22u; ++i) {
        const uint8_t ch = safe_mem::Read8(vdata_va + 0xE3u + i, 0u);
        mix(ch);
        if (ch == 0u) break;
    }
    for (uint32_t i = 0u; i < kV2TotalSize; ++i) {
        mix(raw[i]);
    }
    return h ? h : 1ull;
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
    ReadNormalizedRawVData(vdata_va, raw, any_nonzero);
    out.custom_b64 = any_nonzero ? EncodeBase64(raw, kV2TotalSize) : std::string{};
    return true;
}

bool ReadAppearanceFromVDataIfChanged(uint32_t vdata_va, uint64_t& in_out_hash,
                                      online::VehicleAppearance& out, bool force) {
    if (!vdata_va || !safe_mem::CanAccess(vdata_va, 0x108u)) return false;
    if (safe_mem::Read8(vdata_va + 0xE3u, 0u) == 0u) return false;

    uint8_t raw[kV2TotalSize]{};
    bool any_nonzero = false;
    ReadNormalizedRawVData(vdata_va, raw, any_nonzero);
    const uint64_t h = HashRawAppearance(vdata_va, raw);
    if (!force && in_out_hash == h) {
        return false;
    }

    const std::string model = safe_mem::ReadSanitizedCString(vdata_va + 0xE3u, 22);
    if (model.empty()) return false;

    in_out_hash = h;
    out.model = model;
    out.paint_finish = safe_mem::Read8(vdata_va + 0x3Fu, 0u);
    out.paint_color = safe_mem::Read8(vdata_va + 0x40u, 0u);
    out.rim_id = safe_mem::Read16(vdata_va + 0x78u, 0u);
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

VisualSyncResult SyncLiveRemoteSlotVData(uint8_t* base, uint32_t slot_vdata_va,
                                         const std::string& slot_model,
                                         const online::VehicleAppearance& peer_veh,
                                         std::string& slot_applied_sig,
                                         uint32_t player_id) {
    VisualSyncResult res{};
    if (!game::Opt().online_show_mods) return res;
    if (!base || !slot_vdata_va || peer_veh.custom_b64.empty() || !safe_mem::CanAccess(slot_vdata_va, 0x108u)) {
        return res;
    }
    // CRITICAL: Never apply a peer's bodykit/bumper customization blob to a slot holding a DIFFERENT car model!
    if (slot_model.empty() || peer_veh.model.empty() || slot_model != peer_veh.model) return res;
    if (slot_applied_sig == peer_veh.custom_b64) return res;

    std::vector<uint8_t> next_decoded;
    if (!DecodeBase64(peer_veh.custom_b64, next_decoded)) return res;
    if (next_decoded.size() != kV2TotalSize && next_decoded.size() != kV1Size) return res;

    uint32_t dirty_mask = 0x3FFFu;
    if (!slot_applied_sig.empty()) {
        std::vector<uint8_t> prev_decoded;
        if (DecodeBase64(slot_applied_sig, prev_decoded)) {
            dirty_mask = ComputeMinimalDirtyMask(prev_decoded, next_decoded);
        }
    }
    if (dirty_mask == 0u) {
        slot_applied_sig = peer_veh.custom_b64;
        return res;
    }

    if (next_decoded.size() == kV2TotalSize) {
        std::memcpy(base + slot_vdata_va + kV2HeadOffset, next_decoded.data(), kV2HeadSize);
        std::memcpy(base + slot_vdata_va + kV2TailOffset, next_decoded.data() + kV2HeadSize, 13u);
    } else {
        std::memcpy(base + slot_vdata_va + kV1Offset, next_decoded.data(), kV1Size);
    }
    kernel::W32(slot_vdata_va + 0x08u, dirty_mask);
    slot_applied_sig = peer_veh.custom_b64;

    res.changed = true;
    res.dirty_mask = dirty_mask;
    res.bodykit_changed = (dirty_mask & 0x0002u) != 0u;

    game::objlog::LogOnlineEvent(
        false, "VEH_MODS", (static_cast<uint64_t>(player_id) << 16) ^ static_cast<uint64_t>(dirty_mask),
        "pid=%u model=%s finish=%u color=%u rim=%u dirty=0x%04X bodykit=%d",
        player_id, peer_veh.model.c_str(), peer_veh.paint_finish, peer_veh.paint_color,
        peer_veh.rim_id, dirty_mask, res.bodykit_changed ? 1 : 0);
    return res;
}

VisualSyncResult SyncSafePartialCosmetics(uint8_t* base, uint32_t slot_vdata_va,
                                          const online::VehicleAppearance& peer_veh,
                                          uint8_t& slot_paint_finish,
                                          uint8_t& slot_paint_color,
                                          uint16_t& slot_rim_id,
                                          std::string& slot_partial_sig) {
    VisualSyncResult res{};
    if (!base || !slot_vdata_va || !safe_mem::CanAccess(slot_vdata_va, 0x108u)) return res;

    uint32_t dirty_mask = 0u;
    if (slot_paint_finish != peer_veh.paint_finish || slot_paint_color != peer_veh.paint_color) {
        base[slot_vdata_va + 0x3Fu] = peer_veh.paint_finish;
        base[slot_vdata_va + 0x40u] = peer_veh.paint_color;
        slot_paint_finish = peer_veh.paint_finish;
        slot_paint_color = peer_veh.paint_color;
        dirty_mask |= 0x0100u;
    }

    if (game::Opt().online_show_mods) {
        if (peer_veh.rim_id > 0u && slot_rim_id != peer_veh.rim_id) {
            base[slot_vdata_va + 0x65u] = 0u;
            base[slot_vdata_va + 0x66u] = 0u;
            kernel::W16(slot_vdata_va + 0x78u, peer_veh.rim_id);
            kernel::W16(slot_vdata_va + 0x7Au, peer_veh.rim_id);
            slot_rim_id = peer_veh.rim_id;
            dirty_mask |= 0x0020u;
        }
        if (!peer_veh.custom_b64.empty() && slot_partial_sig != peer_veh.custom_b64) {
            std::vector<uint8_t> decoded;
            if (DecodeBase64(peer_veh.custom_b64, decoded) &&
                (decoded.size() == kV2TotalSize || decoded.size() == kV1Size)) {
                const uint32_t base_off = (decoded.size() == kV2TotalSize) ? kV2HeadOffset : kV1Offset;
                // Safely sync universal non-bodykit cosmetics: window tint / neon / interior (+0xA1..+0xAF)
                // and rear rim ID (+0x7A) — NEVER touch model-specific bodykit bytes (+0x24..+0x32)!
                const uint32_t nt_idx = 0xA1u - base_off;
                if (nt_idx + 15u <= decoded.size()) {
                    if (std::memcmp(base + slot_vdata_va + 0xA1u, decoded.data() + nt_idx, 15u) != 0) {
                        std::memcpy(base + slot_vdata_va + 0xA1u, decoded.data() + nt_idx, 15u);
                        dirty_mask |= 0x0200u | 0x0400u | 0x0800u | 0x1000u;
                    }
                }
                const uint32_t rrim_idx = 0x7Au - base_off;
                if (rrim_idx + 2u <= decoded.size()) {
                    const uint16_t rrim = static_cast<uint16_t>(decoded[rrim_idx]) |
                                          (static_cast<uint16_t>(decoded[rrim_idx + 1u]) << 8);
                    if (rrim > 0u && safe_mem::Read16(slot_vdata_va + 0x7Au, 0u) != rrim) {
                        kernel::W16(slot_vdata_va + 0x7Au, rrim);
                        dirty_mask |= 0x0020u;
                    }
                }
            }
            slot_partial_sig = peer_veh.custom_b64;
        }
    }

    if (dirty_mask != 0u) {
        kernel::W32(slot_vdata_va + 0x08u, dirty_mask);
        res.changed = true;
        res.dirty_mask = dirty_mask;
        res.bodykit_changed = false;
    }
    return res;
}

}  // namespace online_visuals
}  // namespace game
