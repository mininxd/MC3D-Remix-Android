#include "game/mod_hud.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <mutex>

#include "cpu/x86_context.h"
#include "game/guest_mem_safe.h"

extern "C" {
void sub_002BD910(X86Context& ctx, uint8_t* base);  // playerMgr::GetPlayer(idx) (__thiscall, ret 4)
void sub_000EA750(X86Context& ctx, uint8_t* base);  // strStringTable::Find(key) (__thiscall, ret 4)
void sub_000B4B10(X86Context& ctx, uint8_t* base);  // hudSplashManager::SetText(id, wchar_t16*) (__thiscall, ret 8)
void sub_000B6330(X86Context& ctx, uint8_t* base);  // hudSplashManager::Show(id, unk0, unk1) (__thiscall, ret 0xC)
}

namespace game::mods::hud {
namespace {

constexpr uint32_t kFakeRetAddr = 0x00DEAD01u;
struct NativeBannerState {
    std::string title;
    std::string subtitle;
    uint32_t title_argb = 0xFFF6C84Cu;
    uint32_t sub_argb = 0xFFFFFFFFu;
    uint64_t start_ms = 0;
    uint64_t duration_ms = 0;
};

std::mutex banner_lock;
std::array<NativeBannerState, 3> banners;
constexpr Position positions[] = {Position::Left, Position::Center, Position::Right};

std::u16string Utf8AsciiToUtf16(const std::string& s, size_t max_chars) {
    std::u16string out;
    out.reserve(std::min(s.size(), max_chars));
    for (size_t i = 0; i < s.size() && out.size() < max_chars; ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        out.push_back(static_cast<char16_t>(c < 0x80u ? c : '?'));
    }
    return out;
}

}  // namespace

void Clear() {
    std::lock_guard lock(banner_lock);
    banners = {};
}

void ShowNativeBanner(const std::string& title, const std::string& subtitle,
                      float duration_sec, uint32_t title_argb, uint32_t sub_argb, Position position) {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const auto start = std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
    if (!std::isfinite(duration_sec)) duration_sec = 2.0f;
    const auto duration = static_cast<uint64_t>(std::clamp(duration_sec, 0.5f, 15.0f) * 1000.0f);
    std::lock_guard lock(banner_lock);
    const size_t slot = position == Position::Left ? 0 : position == Position::Center ? 1 : 2;
    auto& b = banners[slot];
    // A counter refreshed every tick must be allowed to finish fading in.
    const auto now_ms = static_cast<uint64_t>(start);
    const bool visible = !b.title.empty() && now_ms >= b.start_ms && now_ms - b.start_ms < b.duration_ms;
    const auto since = visible ? b.start_ms : now_ms;
    b = {title.substr(0, 64), subtitle.substr(0, 72), title_argb, sub_argb,
         since, now_ms - since + duration};
}

std::vector<Line> ActiveLines(uint64_t now_ms) {
    std::vector<Line> lines;
    std::lock_guard lock(banner_lock);
    for (size_t i = 0; i < banners.size(); ++i) {
        const auto& b = banners[i];
        if (b.title.empty() || now_ms < b.start_ms) continue;
        const auto age = now_ms - b.start_ms;
        if (age >= b.duration_ms) continue;
        const float fade = std::min({1.0f, age / 120.0f, (b.duration_ms - age) / 350.0f});
        auto append = [&](const std::string& text, uint32_t color, float y, float scale) {
            const auto alpha = static_cast<uint32_t>((color >> 24) * fade);
            if (!text.empty() && alpha >= 8u) {
                lines.push_back({positions[i], y, scale, (alpha << 24) | (color & 0xFFFFFFu), text});
            }
        };
        append(b.title, b.title_argb, 152.0f, 0.88f);
        append(b.subtitle, b.sub_argb, 182.0f, 0.56f);
    }
    return lines;
}

bool TriggerCollectibleSplash(X86Context& caller, uint8_t* base,
                              int32_t count, int32_t total,
                              const std::string& custom_text) {
    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    if (!base || !safe_mem::CanAccess(car_mgr, 12u)) return false;

    // SetText copies the UTF-16 string synchronously via 0x2DB9BF.
    X86Context ctx = caller;
    if (ctx.esp < 0x1200u) return false;
    const uint32_t utf16_va = (ctx.esp - 384u) & ~0xFu;
    const uint32_t call_esp = utf16_va;
    if (!safe_mem::CanAccess(call_esp - 4096u, 4352u)) return false;

    // Resolve live hudSplashManager via sub_001A1760's exact pointer chain:
    // [[0x00558814] -> sub_002BD910(0) + 0x58] -> [+0x50]
    ctx.esp = call_esp;
    ctx.ecx = car_mgr;
    ctx.esp -= 4u; kernel::W32(ctx.esp, 0u);
    ctx.esp -= 4u; kernel::W32(ctx.esp, kFakeRetAddr);
    sub_002BD910(ctx, base);  // __thiscall ret 4
    const uint32_t ply_obj = ctx.eax;
    if (!ply_obj || !safe_mem::CanAccess(ply_obj + 0x58u, 4u)) return false;

    const uint32_t hud_obj = safe_mem::Read32(ply_obj + 0x58u, 0u);
    if (!hud_obj || !safe_mem::CanAccess(hud_obj + 0x50u, 4u)) return false;

    const uint32_t splash_mgr = safe_mem::Read32(hud_obj + 0x50u, 0u);
    constexpr uint32_t kSplashCollectableId = 0x1Du;
    if (!splash_mgr ||
        !safe_mem::CanAccess(splash_mgr + 0x84u, 4u) ||
        safe_mem::Read8(splash_mgr + 0x84u, 0u) == 0u ||
        !safe_mem::CanAccess(splash_mgr + kSplashCollectableId * 4u + 0x0Cu, 4u)) {
        return false;
    }
    const uint32_t slot_obj = safe_mem::Read32(splash_mgr + kSplashCollectableId * 4u + 0x0Cu, 0u);
    if (!safe_mem::CanAccess(slot_obj, 0x88u)) return false;
    const auto destination = safe_mem::Read32(slot_obj + 0x84u);
    const auto vtable = safe_mem::Read32(slot_obj);
    if (!safe_mem::CanAccess(vtable, 0x34u) || !safe_mem::Read32(vtable + 0x2Cu) ||
        !safe_mem::Read32(vtable + 0x30u)) return false;

    std::u16string wmsg;
    if (custom_text.empty() && total > 0) {
        // Query MC3's localized "splash_collected %d of %d" template at 0x00466034.
        ctx.esp = call_esp;
        ctx.ecx = 0x00507E08u;
        ctx.esp -= 4u; kernel::W32(ctx.esp, 0x00466034u);
        ctx.esp -= 4u; kernel::W32(ctx.esp, kFakeRetAddr);
        sub_000EA750(ctx, base);  // __thiscall ret 4
        const uint32_t loc_entry = ctx.eax;
        const uint32_t fmt_va = (loc_entry && safe_mem::CanAccess(loc_entry + 0x08u, 4u))
                                    ? safe_mem::Read32(loc_entry + 0x08u, 0u)
                                    : 0u;
        std::u16string wfmt;
        if (fmt_va && safe_mem::CanAccess(fmt_va, 4u)) {
            for (size_t i = 0; i < 120u; ++i) {
                if (!safe_mem::CanAccess(fmt_va + static_cast<uint32_t>(i * 2u), 2u)) break;
                const char16_t ch = static_cast<char16_t>(kernel::R16(fmt_va + static_cast<uint32_t>(i * 2u)));
                if (ch == u'\0') break;
                wfmt.push_back(ch);
            }
        }
        if (wfmt.empty()) {
            wfmt = u"COLLECTED %d OF %d";
        }
        const std::u16string c_str = Utf8AsciiToUtf16(std::to_string(count), 16u);
        const std::u16string t_str = Utf8AsciiToUtf16(std::to_string(total), 16u);
        int arg_idx = 0;
        for (size_t i = 0; i < wfmt.size(); ++i) {
            if (wfmt[i] == u'%' && i + 1u < wfmt.size() && wfmt[i + 1u] == u'd') {
                wmsg += (arg_idx == 0) ? c_str : t_str;
                ++arg_idx;
                ++i;
            } else {
                wmsg.push_back(wfmt[i]);
            }
        }
    } else {
        wmsg = Utf8AsciiToUtf16(custom_text, 120u);
    }

    if (wmsg.empty()) return false;
    if (wmsg.size() > 120u) wmsg.resize(120u);
    const auto bytes = static_cast<uint32_t>((wmsg.size() + 1) * sizeof(char16_t));
    if (!safe_mem::CanAccess(destination, bytes)) return false;

    for (size_t i = 0; i < wmsg.size(); ++i) {
        kernel::W16(utf16_va + static_cast<uint32_t>(i * 2u), static_cast<uint16_t>(wmsg[i]));
    }
    kernel::W16(utf16_va + static_cast<uint32_t>(wmsg.size() * 2u), 0u);

    // hudSplashManager::SetText(0x1D, utf16_va) (__thiscall ret 8)
    ctx.esp = call_esp;
    ctx.ecx = splash_mgr;
    ctx.esp -= 4u; kernel::W32(ctx.esp, utf16_va);
    ctx.esp -= 4u; kernel::W32(ctx.esp, kSplashCollectableId);
    ctx.esp -= 4u; kernel::W32(ctx.esp, kFakeRetAddr);
    sub_000B4B10(ctx, base);

    // hudSplashManager::Show(0x1D, 0, 0) (__thiscall ret 0xC)
    ctx.esp = call_esp;
    ctx.ecx = splash_mgr;
    ctx.esp -= 4u; kernel::W32(ctx.esp, 0u);
    ctx.esp -= 4u; kernel::W32(ctx.esp, 0u);
    ctx.esp -= 4u; kernel::W32(ctx.esp, kSplashCollectableId);
    ctx.esp -= 4u; kernel::W32(ctx.esp, kFakeRetAddr);
    sub_000B6330(ctx, base);
    return true;
}

}  // namespace game::mods::hud
