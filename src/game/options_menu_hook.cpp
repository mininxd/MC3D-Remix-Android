#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "common/menu.h"
#include "common/mouse_keyboard.h"
#include "common/online_client.h"
#include "common/options.h"
#include "core/log.h"
#include "cpu/x86_context.h"
#include "cpu/x86_ops.h"
#include "game/cheats_hook.h"
#include "game/guest_mem_safe.h"
#include "game/mod_sdk.h"
#include "kernel/memory.h"

namespace host {
struct VerifyStatusSnapshot {
    int state = 0;           // 0=Idle, 1=Listing, 2=Verifying, 3=Downloading, 4=Complete, 5=Error
    int checked_files = 0;
    int total_files = 0;
    int missing_files = 0;
    int repaired_files = 0;
    uint64_t bytes_done = 0;
    uint64_t bytes_total = 0;
    float speed_mbps = 0.0f;
    uint64_t updated_ms = 0;
    bool screen_open = false;
    bool configured = false;
    std::string current_file;
    std::string message;
};
void StartVerifyFiles();
void SetVerifyScreenOpen(bool open);
bool IsVerifyScreenOpen();
VerifyStatusSnapshot GetVerifyStatus();
void OpenAdvancedOptions();
void CloseAdvancedOptions();
}  // namespace host

extern "C" void __imp__sub_00154E40(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0018C770(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0018CAD0(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0018D590(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0018D610(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00163830(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00163C40(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_001642C0(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0016A810(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0016BFA0(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_001880B0(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0018DD50(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0018DB10(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0018E940(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0018F160(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0018F0B0(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00186A30(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00186A80(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_001869D0(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00200C00(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_000EAE40(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00348BE0(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00348D70(X86Context& ctx, uint8_t* base);

extern "C" void sub_00139520(X86Context& ctx, uint8_t* base);
extern "C" void sub_001395E0(X86Context& ctx, uint8_t* base);
extern "C" void sub_00160B90(X86Context& ctx, uint8_t* base);
extern "C" void sub_002D3FD0(X86Context& ctx, uint8_t* base);
extern "C" void sub_00348950(X86Context& ctx, uint8_t* base);
extern "C" void sub_00348AF0(X86Context& ctx, uint8_t* base);
extern "C" void sub_00349A40(X86Context& ctx, uint8_t* base);
extern "C" void sub_0018D610(X86Context& ctx, uint8_t* base);

namespace {

constexpr uint32_t kMenuMgrGlobalPtr = 0x0050F148u;
constexpr uint32_t kFlashRootGlobalPtr = 0x0050F15Cu;
constexpr uint32_t kFlashVarTitle = 0x0045B9F8u;             // "title"
constexpr uint32_t kFlashVarSectionName = 0x0045772Cu;       // "sectionName"
constexpr uint32_t kFlashVarMenuOptionScreen = 0x00457C1Cu;  // "MenuOptionScreen"
constexpr uint32_t kFlashVarShowCredits = 0x0045BA04u;  // "Showcredits"
constexpr uint32_t kFlashEmptyString = 0x0045BA0Fu;     // "" (NUL terminator of "Showcredits")
constexpr uint32_t kFlashVarSystem = 0x00457A04u;       // "system"
constexpr uint32_t kFlashValXbox = 0x00457A0Cu;         // "xbox"
constexpr uint32_t kFlashVarVideo = 0x004618BCu;        // "video"
constexpr uint32_t kFlashValNtsc = 0x004618C4u;         // "ntsc"
constexpr uint32_t kFlashValPal = 0x004618CCu;          // "pal"
constexpr uint32_t kGlobalPalFlag = 0x00559960u;
constexpr uint32_t kActionOptionsRoot = 0x07u;
constexpr uint32_t kActionAudioOptions = 0x09u;
constexpr uint32_t kActionControllerOptions = 0x0Cu;
constexpr uint32_t kActionGameOptions = 0x41u;
constexpr uint32_t kActionCredits = 0x42u;
constexpr uint32_t kActionDisplayOptions = 0x7F4Bu;
constexpr uint32_t kActionQualityOptions = 0x7F4Cu;
constexpr uint32_t kActionTouchOptions = 0x7F4Eu;
constexpr uint32_t kActionCheatCollections = 0x7F4Fu;
constexpr uint32_t kActionServerStatus = 0x7F50u;
constexpr uint32_t kActionOnlineOptions = 0x7F51u;
constexpr uint32_t kActionVerifyFiles = 0x7F52u;
constexpr uint32_t kActionAdvancedOptions = 0x7F53u;
constexpr uint32_t kActionModBase = 0x7F80u;
constexpr uint32_t kMaxModButtons = 16u;
constexpr uint32_t kFnMenuAction = 0x00163830u;
constexpr uint32_t kFnSettingCallback = 0x0018DB10u;
constexpr uint32_t kFnAudioOptionCallback = 0x0018F0B0u;
constexpr uint32_t kMaxListItems = 16u;
constexpr uint32_t kMaxRootListItems = 20u;
constexpr uint32_t kScratchBytes = 192u;
constexpr uint32_t kListStructMinBytes = 0x270u;

enum class NativePage : int {
    None = 0,
    Display = 1,
    Quality = 2,
    Touch = 4,
    CheatCollections = 5,
    Networking = 6,
    ServerStatus = 7,
    OnlineOptions = 8,
    VerifyFiles = 9,
};

std::atomic<int> g_native_page{static_cast<int>(NativePage::None)};
std::atomic<bool> g_entering_networking{false};
std::atomic<bool> g_options_show_controller{false};
std::atomic<int32_t> g_options_controller_idx{-1};
uint32_t g_last_mm_status_widget = 0u;
std::string g_last_mm_status_text;
bool g_server_status_credits_active = false;

thread_local bool g_in_main_menu_populate = false;
thread_local uint32_t g_main_menu_shift = 0u;
thread_local bool g_inserted_advanced_options = false;
thread_local uint32_t g_mm_options_handle = 0u;
thread_local uint32_t g_mm_options_list_va = 0u;
thread_local uint32_t g_mm_options_owner_va = 0u;

thread_local bool g_in_options_populate = false;
thread_local bool g_skipped_controller = false;
thread_local uint32_t g_options_shift = 0u;
thread_local bool g_inserted_audio_subitems = false;
thread_local bool g_inserted_cheat_collections = false;
thread_local bool g_inserted_verify_files = false;
thread_local uint32_t g_audio_handle = 0u;
thread_local uint32_t g_audio_list_va = 0u;
thread_local uint32_t g_audio_owner_va = 0u;
thread_local bool g_rebuilding_options = false;
thread_local bool g_backing_to_networking = false;
thread_local bool g_in_audio_options_populate = false;
thread_local bool g_inserted_audio_engine = false;
thread_local uint32_t g_audio_options_screen_va = 0u;
std::atomic<uint32_t> g_audio_engine_list_va{0u};
std::atomic<uint32_t> g_audio_engine_screen_va{0u};
std::atomic<uint32_t> g_audio_engine_handle{0u};
std::atomic<uint32_t> g_audio_engine_idx{UINT32_MAX};

struct ScopedMainMenuPopulate {
    ScopedMainMenuPopulate() {
        g_in_main_menu_populate = true;
        g_main_menu_shift = 0u;
        g_inserted_advanced_options = false;
        g_mm_options_handle = 0u;
        g_mm_options_list_va = 0u;
        g_mm_options_owner_va = 0u;
    }
    ~ScopedMainMenuPopulate() {
        g_in_main_menu_populate = false;
        g_main_menu_shift = 0u;
        g_inserted_advanced_options = false;
        g_mm_options_handle = 0u;
        g_mm_options_list_va = 0u;
        g_mm_options_owner_va = 0u;
    }
};

struct ScopedOptionsMenuPopulate {
    ScopedOptionsMenuPopulate() {
        g_in_options_populate = true;
        g_skipped_controller = false;
        g_options_shift = 0u;
        g_inserted_audio_subitems = false;
        g_inserted_cheat_collections = false;
        g_inserted_verify_files = false;
        g_audio_handle = 0u;
        g_audio_list_va = 0u;
        g_audio_owner_va = 0u;
    }
    ~ScopedOptionsMenuPopulate() {
        g_in_options_populate = false;
        g_skipped_controller = false;
        g_inserted_cheat_collections = false;
        g_inserted_verify_files = false;
        g_audio_handle = 0u;
        g_audio_list_va = 0u;
        g_audio_owner_va = 0u;
    }
};

struct NativeEntry {
    app::rows::Row row{};
    uint32_t handle = 0u;
};

NativeEntry g_entries[kMaxListItems]{};
uint32_t g_entry_count = 0u;
uint32_t g_entries_list_va = 0u;
uint32_t g_entries_owner_va = 0u;

void ClearNativeEntries() {
    g_entry_count = 0u;
    g_entries_list_va = 0u;
    g_entries_owner_va = 0u;
}

bool IsValidMenuItemHandle(uint32_t handle) {
    if (!handle || handle == 0xCDCDCDCDu || handle == 0xDDDDDDDDu || handle == 0xFEEEFEEEu) return false;
    if (!game::safe_mem::CanAccess(handle, 0x10u)) return false;
    // __imp__sub_00348D70 (CMenuList::SetItemText) reads [handle + 0x08] -> column array,
    // then [cols_ptr + col_idx * 8] (col_idx = 2 -> +0x10) -> UTF-16 destination buffer.
    // Note: [handle + 0x00] is the row index integer (0, 1, 2...), NOT a pointer!
    const uint32_t cols_ptr = game::safe_mem::Read32(handle + 0x08u, 0u);
    if (!cols_ptr || cols_ptr == 0xCDCDCDCDu || cols_ptr == 0xDDDDDDDDu || cols_ptr == 0xFEEEFEEEu) return false;
    if (!game::safe_mem::CanAccess(cols_ptr + 0x10u, 4u)) return false;
    const uint32_t str_buf = game::safe_mem::Read32(cols_ptr + 0x10u, 0u);
    if (!str_buf || str_buf == 0xCDCDCDCDu || str_buf == 0xDDDDDDDDu || str_buf == 0xFEEEFEEEu) return false;
    if (!game::safe_mem::CanAccess(str_buf, 4u)) return false;
    return true;
}

constexpr uint32_t kStockGameOptionBaseIdx = 3u;
NativeEntry g_stock_game_entries[kMaxListItems]{};
uint32_t g_stock_game_entry_count = 0u;
uint32_t g_stock_hud_base_idx = 0u;
uint32_t g_stock_hud_list_va = 0u;
uint32_t g_stock_hud_screen_va = 0u;
NativeEntry g_stock_hud_entries[kMaxListItems]{};
uint32_t g_stock_hud_entry_count = 0u;

void ClearStockHudEntries() {
    g_stock_hud_entry_count = 0u;
    g_stock_hud_base_idx = 0u;
    g_stock_hud_list_va = 0u;
    g_stock_hud_screen_va = 0u;
}

struct SavedRegs {
    uint32_t esp, eax, ebx, ecx, edx, esi, edi, ebp;

    static SavedRegs Save(const X86Context& ctx) {
        return {ctx.esp, ctx.eax, ctx.ebx, ctx.ecx, ctx.edx, ctx.esi, ctx.edi, ctx.ebp};
    }

    void Restore(X86Context& ctx) const {
        ctx.esp = esp;
        ctx.eax = eax;
        ctx.ebx = ebx;
        ctx.ecx = ecx;
        ctx.edx = edx;
        ctx.esi = esi;
        ctx.edi = edi;
        ctx.ebp = ebp;
    }
};

void WriteGuestUtf16Ascii(uint32_t guest_va, const char* text, size_t max_chars) {
    auto* dst = static_cast<uint16_t*>(kernel::HostPtr(guest_va));
    size_t out = 0;
    const auto* src = reinterpret_cast<const unsigned char*>(text);
    for (size_t i = 0; src[i] != 0 && out + 1 < max_chars;) {
        uint32_t cp = src[i];
        if ((cp & 0x80u) == 0) {
            i += 1;
        } else if ((cp & 0xE0u) == 0xC0u && src[i + 1]) {
            cp = ((cp & 0x1Fu) << 6) | (src[i + 1] & 0x3Fu);
            i += 2;
        } else if ((cp & 0xF0u) == 0xE0u && src[i + 1] && src[i + 2]) {
            cp = ((cp & 0x0Fu) << 12) | ((src[i + 1] & 0x3Fu) << 6) | (src[i + 2] & 0x3Fu);
            i += 3;
        } else {
            cp = '?';
            i += 1;
        }
        dst[out++] = static_cast<uint16_t>(cp <= 0xFFFFu ? cp : '?');
    }
    dst[out] = 0u;
}

uint32_t GetOptionScreenList(uint32_t* out_owner = nullptr) {
    const uint32_t mgr_va = game::safe_mem::Read32(kMenuMgrGlobalPtr, 0u);
    const uint32_t menu_obj_va = mgr_va ? game::safe_mem::Read32(mgr_va + 0x0Cu, 0u) : 0u;
    const uint32_t list_va = menu_obj_va ? game::safe_mem::Read32(menu_obj_va + 0xFCu, 0u) : 0u;
    const uint32_t owner_va = menu_obj_va ? game::safe_mem::Read32(menu_obj_va + 0x0Cu, 0u) : 0u;
    if (out_owner) *out_owner = owner_va;
    if (!list_va || !game::safe_mem::CanAccess(list_va, kListStructMinBytes)) return 0u;
    return list_va;
}

std::string FormatEntryLabel(const NativeEntry& e) {
    const std::string val = app::rows::Value(e.row, 0);
    if (val.empty()) return std::string(e.row.label);
    return std::string(e.row.label) + ": " + val;
}

void UpdateListRowText(X86Context& ctx, uint8_t* base, uint32_t list_va, uint32_t handle, const std::string& text) {
    if (!list_va || !game::safe_mem::CanAccess(list_va + 0x244u, 4u) || !IsValidMenuItemHandle(handle)) return;
    const uint32_t col_defs = game::safe_mem::Read32(list_va + 0x244u, 0u);
    if (!col_defs || !game::safe_mem::CanAccess(col_defs + 0x1Cu, 4u)) return;
    if (ctx.esp <= kScratchBytes + 64u) return;

    const SavedRegs saved = SavedRegs::Save(ctx);
    const uint32_t scratch_va = saved.esp - kScratchBytes;
    if (!game::safe_mem::CanAccess(scratch_va, kScratchBytes)) return;

    ctx.esp = scratch_va;
    WriteGuestUtf16Ascii(scratch_va, text.c_str(), kScratchBytes / 2u);
    X86_PUSH32(scratch_va);
    X86_PUSH32(2u);
    X86_PUSH32(handle);
    ctx.ecx = list_va;
    X86_PUSH32(0u);
    __imp__sub_00348D70(ctx, base);

    saved.Restore(ctx);
}

void CallWidgetVtblU32(X86Context& ctx, uint8_t* base, uint32_t widget_va, uint32_t vtbl_off, uint32_t arg) {
    if (!widget_va || !game::safe_mem::CanAccess(widget_va, 4u)) return;
    const uint32_t vtbl_va = game::safe_mem::Read32(widget_va, 0u);
    if (!vtbl_va || !game::safe_mem::CanAccess(vtbl_va + vtbl_off, 4u)) return;
    const uint32_t fn_va = game::safe_mem::Read32(vtbl_va + vtbl_off, 0u);
    if (!fn_va) return;

    const SavedRegs saved = SavedRegs::Save(ctx);
    X86_PUSH32(arg);
    ctx.ecx = widget_va;
    X86_PUSH32(0u);
    x86_icall(ctx, base, fn_va);
    saved.Restore(ctx);
}

// Note: CMenuList vtable slots (verified on 0x462C78): +0x9C = Show/Activate, +0xA0 = Hide/Deactivate, +0xB0 = Reset.
void CallWidgetSetVisible(X86Context& ctx, uint8_t* base, uint32_t widget_va, uint32_t arg) {
    CallWidgetVtblU32(ctx, base, widget_va, 0xB0u, arg);
}

void CallWidgetShow(X86Context& ctx, uint8_t* base, uint32_t widget_va) {
    CallWidgetVtblU32(ctx, base, widget_va, 0x9Cu, 1u);
}

uint32_t GetOptionsFlashMc() {
    const uint32_t flash_root = game::safe_mem::Read32(kFlashRootGlobalPtr, 0u);
    const uint32_t flash_mc = flash_root ? game::safe_mem::Read32(flash_root + 0xFACu, 0u) : 0u;
    if (!flash_mc || !game::safe_mem::CanAccess(flash_mc, 0x10u)) return 0u;
    return flash_mc;
}

void SetFlashIntVar(X86Context& ctx, uint8_t* base, uint32_t flash_mc, uint32_t name_va, uint32_t value) {
    if (!flash_mc || ctx.esp <= 64u) return;
    const SavedRegs saved = SavedRegs::Save(ctx);
    X86_PUSH32(value);
    X86_PUSH32(name_va);
    ctx.ecx = flash_mc;
    X86_PUSH32(0u);
    sub_00139520(ctx, base);
    saved.Restore(ctx);
}

void SetFlashStrVar(X86Context& ctx, uint8_t* base, uint32_t flash_mc, uint32_t name_va, uint32_t value_va) {
    if (!flash_mc || ctx.esp <= 64u) return;
    const SavedRegs saved = SavedRegs::Save(ctx);
    X86_PUSH32(value_va);
    X86_PUSH32(name_va);
    ctx.ecx = flash_mc;
    X86_PUSH32(0u);
    sub_001395E0(ctx, base);
    saved.Restore(ctx);
}

void AppendRootOptionItem(X86Context& ctx, uint8_t* base, uint32_t list_va, uint32_t owner_va,
                          uint32_t action_id, const char* label) {
    const uint32_t active_list = game::safe_mem::Read32(list_va + 0x258u, 0xFFFFFFFFu);
    if (active_list >= 4u) return;

    const uint32_t item_idx = game::safe_mem::Read32(list_va + active_list * 4u + 0x238u, kMaxRootListItems);
    if (item_idx >= kMaxRootListItems || ctx.esp <= kScratchBytes + 64u) return;

    const SavedRegs saved = SavedRegs::Save(ctx);
    const uint32_t scratch_va = saved.esp - kScratchBytes;
    if (!game::safe_mem::CanAccess(scratch_va, kScratchBytes)) return;

    ctx.esp = scratch_va;
    WriteGuestUtf16Ascii(scratch_va, label, kScratchBytes / 2u);

    // mcCallback layout (matches sub_0020ED00 with flag=0): { obj, fn, stored_param, cb_type=2 }
    X86_PUSH32(2u);
    X86_PUSH32(action_id);
    X86_PUSH32(kFnMenuAction);
    X86_PUSH32(owner_va);
    X86_PUSH32(0u);
    X86_PUSH32(0u);
    X86_PUSH32(item_idx);
    ctx.ecx = list_va;
    X86_PUSH32(0u);
    __imp__sub_00348BE0(ctx, base);

    const uint32_t item_handle = ctx.eax;
    if (item_handle != 0u && game::safe_mem::CanAccess(item_handle, 16u)) {
        X86_PUSH32(scratch_va);
        X86_PUSH32(2u);
        X86_PUSH32(item_handle);
        ctx.ecx = list_va;
        X86_PUSH32(0u);
        __imp__sub_00348D70(ctx, base);
    }

    saved.Restore(ctx);
}

bool IsFrontendOptionsMenu() {
    const uint32_t state_mgr_va = game::safe_mem::Read32(0x00557ED0u, 0u);
    return state_mgr_va != 0u && game::safe_mem::Read32(state_mgr_va + 0x04u, 0u) == 7u;
}

void AppendCustomOptionsFallback(X86Context& ctx, uint8_t* base) {
    uint32_t owner_va = 0u;
    const uint32_t list_va = GetOptionScreenList(&owner_va);
    if (!list_va || !owner_va || !game::safe_mem::CanAccess(owner_va, 4u)) return;

    if (!g_inserted_audio_subitems) {
        AppendRootOptionItem(ctx, base, list_va, owner_va, kActionDisplayOptions, "Display Options");
        AppendRootOptionItem(ctx, base, list_va, owner_va, kActionQualityOptions, "Quality Options");
        AppendRootOptionItem(ctx, base, list_va, owner_va, kActionTouchOptions, "Touchscreen Options");
        if (!IsFrontendOptionsMenu() && game::Opt().online_mode) {
            AppendRootOptionItem(ctx, base, list_va, owner_va, kActionOnlineOptions, "Online Options");
        }
    }
    if (!g_inserted_cheat_collections && IsFrontendOptionsMenu()) {
        AppendRootOptionItem(ctx, base, list_va, owner_va, kActionCheatCollections, "Cheat Collections");
    }
    if (!g_inserted_verify_files && IsFrontendOptionsMenu()) {
        AppendRootOptionItem(ctx, base, list_va, owner_va, kActionVerifyFiles, "Verify Files");
    }
}

int ToAppPage(NativePage page) {
    if (page == NativePage::Quality) return app::rows::kQualityPage;
    if (page == NativePage::Touch) return app::rows::kTouchPage;
    if (page == NativePage::CheatCollections) return app::rows::kCheatCollectionsPage;
    if (page == NativePage::Networking) return app::rows::kNetworkingPage;
    if (page == NativePage::ServerStatus) return app::rows::kServerStatusPage;
    if (page == NativePage::OnlineOptions) return app::rows::kOnlineOptionsPage;
    return app::rows::kDisplayPage;
}

void PopulateNativeOptionsList(X86Context& ctx, uint8_t* base, uint32_t screen_va, NativePage page) {
    uint32_t owner_va = 0u;
    const uint32_t list_va = GetOptionScreenList(&owner_va);
    if (!list_va || !screen_va || ctx.esp <= kScratchBytes + 128u) return;

    // Match __imp__sub_0018DD50 preamble: ensure list widget is visible and clear sentinel flag.
    CallWidgetSetVisible(ctx, base, list_va, 1u);
    if (owner_va && game::safe_mem::CanAccess(owner_va + 0x224u, 1u) &&
        X86_MEM8(owner_va + 0x224u) == 0xFFu) {
        X86_MEM8(owner_va + 0x224u) = 0u;
    }

    const SavedRegs saved = SavedRegs::Save(ctx);

    // Reset CMenuList rows for column 0 via CMenuList::Reset(1) without touching list layout/padding.
    ctx.ecx = list_va;
    X86_PUSH32(1u);
    X86_PUSH32(0u);
    sub_00348950(ctx, base);

    const uint32_t list_cap = std::min<uint32_t>(
        kMaxListItems, std::max<uint32_t>(1u, game::safe_mem::Read32(list_va + 0x230u, kMaxListItems)));

    g_entry_count = 0u;
    g_entries_list_va = list_va;
    g_entries_owner_va = owner_va;
    size_t total = 0;
    const app::rows::Row* rows = app::rows::Page(ToAppPage(page), &total);
    for (size_t i = 0; i < total && g_entry_count < list_cap; ++i) {
        if (rows[i].kind == app::rows::Kind::Value || rows[i].kind == app::rows::Kind::Action) {
            NativeEntry entry{};
            entry.row = rows[i];
            g_entries[g_entry_count++] = entry;
        }
    }

    const uint32_t scratch_va = saved.esp - kScratchBytes;
    if (game::safe_mem::CanAccess(scratch_va, kScratchBytes)) {
        for (uint32_t r = 0; r < g_entry_count; ++r) {
            NativeEntry& e = g_entries[r];
            const bool opens_server_status =
                (page == NativePage::Networking && owner_va != 0u &&
                 e.row.label != nullptr && std::strcmp(e.row.label, "Server Status") == 0);
            // row_type=0 triggers callback on A-button click; row_type=2 enables Left (-1) / Right (+1).
            const uint32_t row_type = (e.row.kind == app::rows::Kind::Action) ? 0u : 2u;
            ctx.esp = scratch_va;
            X86_PUSH32(2u);
            X86_PUSH32(opens_server_status ? kActionServerStatus : 1u);
            X86_PUSH32(opens_server_status ? kFnMenuAction : kFnSettingCallback);
            X86_PUSH32(opens_server_status ? owner_va : screen_va);
            X86_PUSH32(row_type);
            X86_PUSH32(0u);
            X86_PUSH32(r);
            ctx.ecx = list_va;
            X86_PUSH32(0u);
            __imp__sub_00348BE0(ctx, base);

            e.handle = ctx.eax;
            if (e.handle != 0u && game::safe_mem::CanAccess(e.handle, 16u)) {
                ctx.esp = scratch_va;
                const std::string text = FormatEntryLabel(e);
                WriteGuestUtf16Ascii(scratch_va, text.c_str(), kScratchBytes / 2u);
                X86_PUSH32(scratch_va);
                X86_PUSH32(2u);
                X86_PUSH32(e.handle);
                ctx.ecx = list_va;
                X86_PUSH32(0u);
                __imp__sub_00348D70(ctx, base);
            }
        }
    }

    saved.Restore(ctx);
}

void RefreshVisibleRows(X86Context& ctx, uint8_t* base) {
    if (g_entry_count == 0u) return;
    uint32_t active_owner = 0u;
    const uint32_t list_va = GetOptionScreenList(&active_owner);
    if (!list_va || list_va != g_entries_list_va) return;
    if (g_entries_owner_va != 0u && active_owner != g_entries_owner_va) return;
    // CMenuList double-buffers its columns: +0x258 is the back/populate buffer and +0x25C is the visible
    // front buffer (they swap when the screen transition finishes, leaving +0x258 at 0 items!).
    const uint32_t front_list = game::safe_mem::Read32(list_va + 0x25Cu, 0xFFFFFFFFu);
    const uint32_t back_list = game::safe_mem::Read32(list_va + 0x258u, 0xFFFFFFFFu);
    const uint32_t front_count = (front_list < 4u) ? game::safe_mem::Read32(list_va + front_list * 4u + 0x238u, 0u) : 0u;
    const uint32_t back_count = (back_list < 4u) ? game::safe_mem::Read32(list_va + back_list * 4u + 0x238u, 0u) : 0u;
    if (std::max(front_count, back_count) < g_entry_count) return;
    for (uint32_t i = 0; i < g_entry_count; ++i) {
        if (IsValidMenuItemHandle(g_entries[i].handle)) {
            UpdateListRowText(ctx, base, list_va, g_entries[i].handle, FormatEntryLabel(g_entries[i]));
        }
    }
    if (game::safe_mem::CanAccess(list_va + 0x331u, 1u)) {
        X86_MEM8(list_va + 0x331u) = 1u;
    }
}

void AppendStockGameOptionRows(X86Context& ctx, uint8_t* base, uint32_t screen_va) {
    const uint32_t list_va = GetOptionScreenList();
    if (!list_va || !screen_va || ctx.esp <= kScratchBytes + 128u) return;

    const SavedRegs saved = SavedRegs::Save(ctx);
    const uint32_t list_cap = std::min<uint32_t>(
        kMaxListItems, std::max<uint32_t>(1u, game::safe_mem::Read32(list_va + 0x230u, kMaxListItems)));

    g_stock_game_entry_count = 0u;
    size_t total = 0;
    const app::rows::Row* rows = app::rows::Page(app::rows::kGameOptionsPage, &total);
    for (size_t i = 0; i < total && (kStockGameOptionBaseIdx + g_stock_game_entry_count) < list_cap; ++i) {
        if (rows[i].kind == app::rows::Kind::Value || rows[i].kind == app::rows::Kind::Action) {
            NativeEntry entry{};
            entry.row = rows[i];
            g_stock_game_entries[g_stock_game_entry_count++] = entry;
        }
    }

    const uint32_t scratch_va = saved.esp - kScratchBytes;
    if (game::safe_mem::CanAccess(scratch_va, kScratchBytes)) {
        for (uint32_t i = 0; i < g_stock_game_entry_count; ++i) {
            NativeEntry& e = g_stock_game_entries[i];
            const uint32_t row_idx = kStockGameOptionBaseIdx + i;
            const uint32_t row_type = (e.row.kind == app::rows::Kind::Action) ? 0u : 2u;
            ctx.esp = scratch_va;
            X86_PUSH32(2u);
            X86_PUSH32(1u);
            X86_PUSH32(kFnSettingCallback);
            X86_PUSH32(screen_va);
            X86_PUSH32(row_type);
            X86_PUSH32(0u);
            X86_PUSH32(row_idx);
            ctx.ecx = list_va;
            X86_PUSH32(0u);
            __imp__sub_00348BE0(ctx, base);

            e.handle = ctx.eax;
            if (e.handle != 0u && game::safe_mem::CanAccess(e.handle, 16u)) {
                ctx.esp = scratch_va;
                const std::string text = FormatEntryLabel(e);
                WriteGuestUtf16Ascii(scratch_va, text.c_str(), kScratchBytes / 2u);
                X86_PUSH32(scratch_va);
                X86_PUSH32(2u);
                X86_PUSH32(e.handle);
                ctx.ecx = list_va;
                X86_PUSH32(0u);
                __imp__sub_00348D70(ctx, base);
            }
        }
    }

    saved.Restore(ctx);
}

void AppendStockHudOptionRows(X86Context& ctx, uint8_t* base, uint32_t screen_va) {
    const uint32_t list_va = GetOptionScreenList();
    ClearStockHudEntries();
    if (!list_va || !screen_va || ctx.esp <= kScratchBytes + 128u) return;

    const uint32_t back_list = game::safe_mem::Read32(list_va + 0x258u, 0xFFFFFFFFu);
    const uint32_t front_list = game::safe_mem::Read32(list_va + 0x25Cu, 0xFFFFFFFFu);
    const uint32_t back_count = (back_list < 4u) ? game::safe_mem::Read32(list_va + back_list * 4u + 0x238u, 0u) : 0u;
    const uint32_t front_count = (front_list < 4u) ? game::safe_mem::Read32(list_va + front_list * 4u + 0x238u, 0u) : 0u;
    const uint32_t base_idx = (back_list < 4u) ? back_count : front_count;

    const SavedRegs saved = SavedRegs::Save(ctx);
    const uint32_t list_cap = std::min<uint32_t>(
        kMaxListItems, std::max<uint32_t>(1u, game::safe_mem::Read32(list_va + 0x230u, kMaxListItems)));

    size_t total = 0;
    const app::rows::Row* rows = app::rows::Page(app::rows::kHudOptionsPage, &total);
    for (size_t i = 0; i < total && (base_idx + g_stock_hud_entry_count) < list_cap; ++i) {
        if (rows[i].kind == app::rows::Kind::Value || rows[i].kind == app::rows::Kind::Action) {
            NativeEntry entry{};
            entry.row = rows[i];
            g_stock_hud_entries[g_stock_hud_entry_count++] = entry;
        }
    }

    const uint32_t scratch_va = saved.esp - kScratchBytes;
    if (g_stock_hud_entry_count > 0u && game::safe_mem::CanAccess(scratch_va, kScratchBytes)) {
        g_stock_hud_base_idx = base_idx;
        g_stock_hud_list_va = list_va;
        g_stock_hud_screen_va = screen_va;
        for (uint32_t i = 0; i < g_stock_hud_entry_count; ++i) {
            NativeEntry& e = g_stock_hud_entries[i];
            const uint32_t row_idx = base_idx + i;
            const uint32_t row_type = (e.row.kind == app::rows::Kind::Action) ? 0u : 2u;
            ctx.esp = scratch_va;
            X86_PUSH32(2u);
            X86_PUSH32(1u);
            X86_PUSH32(kFnSettingCallback);
            X86_PUSH32(screen_va);
            X86_PUSH32(row_type);
            X86_PUSH32(0u);
            X86_PUSH32(row_idx);
            ctx.ecx = list_va;
            X86_PUSH32(0u);
            __imp__sub_00348BE0(ctx, base);

            e.handle = ctx.eax;
            if (e.handle != 0u && game::safe_mem::CanAccess(e.handle, 16u)) {
                ctx.esp = scratch_va;
                const std::string text = FormatEntryLabel(e);
                WriteGuestUtf16Ascii(scratch_va, text.c_str(), kScratchBytes / 2u);
                X86_PUSH32(scratch_va);
                X86_PUSH32(2u);
                X86_PUSH32(e.handle);
                ctx.ecx = list_va;
                X86_PUSH32(0u);
                __imp__sub_00348D70(ctx, base);
            }
        }
    }

    saved.Restore(ctx);
}

void ApplyNativeScreenTitle(X86Context& ctx, uint8_t* base, NativePage page) {
    if (page == NativePage::None || ctx.esp <= 64u) return;

    const uint32_t mgr_va = game::safe_mem::Read32(kMenuMgrGlobalPtr, 0u);
    const uint32_t cur_menu_va = mgr_va ? game::safe_mem::Read32(mgr_va + 0x0Cu, 0u) : 0u;
    const uint32_t owner_va = cur_menu_va ? game::safe_mem::Read32(cur_menu_va + 0x0Cu, 0u) : 0u;
    if (!owner_va) return;

    const uint32_t title_buf_va = owner_va + 0x60u;
    if (!game::safe_mem::CanAccess(title_buf_va, 0x78u)) return;

    const uint32_t flash_root_va = game::safe_mem::Read32(kFlashRootGlobalPtr, 0u);
    // In Main Menu (bg_options.xbck), the narrow uppercase title slot wraps two-word titles.
    // Use single-word titles in Main Menu and full titles in Pause Menu.
    const char* title = nullptr;
    if (flash_root_va) {
        if (page == NativePage::Display) title = "Display";
        else if (page == NativePage::Quality) title = "Quality";
        else if (page == NativePage::CheatCollections) title = "Cheats";
        else if (page == NativePage::Networking) title = "Network";
        else if (page == NativePage::ServerStatus) title = "Status";
        else if (page == NativePage::OnlineOptions) title = "Online";
        else if (page == NativePage::VerifyFiles) title = "Verify";
        else title = "Touch";
    } else {
        if (page == NativePage::Display) title = "Display Options";
        else if (page == NativePage::Quality) title = "Quality Options";
        else if (page == NativePage::CheatCollections) title = "Cheat Collections";
        else if (page == NativePage::Networking) title = "Networking";
        else if (page == NativePage::ServerStatus) title = "Server Status";
        else if (page == NativePage::OnlineOptions) title = "Online Options";
        else if (page == NativePage::VerifyFiles) title = "Verify Files";
        else title = "Touchscreen";
    }

    auto* dst = static_cast<char*>(kernel::HostPtr(title_buf_va));
    const size_t len = std::min<size_t>(std::strlen(title), 0x77u);
    std::memcpy(dst, title, len);
    dst[len] = '\0';

    uint32_t target_flash_va = 0u;
    uint32_t var_name_va = 0u;
    if (flash_root_va) {
        target_flash_va = game::safe_mem::Read32(flash_root_va + 0xFACu, 0u);
        var_name_va = kFlashVarTitle;
    } else {
        target_flash_va = game::safe_mem::Read32(owner_va + 0x1E8u, 0u);
        var_name_va = kFlashVarSectionName;
    }
    if (!target_flash_va || !game::safe_mem::CanAccess(target_flash_va, 0x10u)) return;

    const SavedRegs saved = SavedRegs::Save(ctx);
    X86_PUSH32(title_buf_va);
    X86_PUSH32(var_name_va);
    ctx.ecx = target_flash_va;
    X86_PUSH32(0u);
    sub_001395E0(ctx, base);
    saved.Restore(ctx);
}

}  // namespace

// Override screen header title setter so custom Options screens never flash "GAME OPTIONS".
extern "C" void sub_00154E40(X86Context& ctx, uint8_t* base) {
    const auto page = static_cast<NativePage>(g_native_page.load());
    if (page != NativePage::None) {
        ApplyNativeScreenTitle(ctx, base, page);
        ctx.esp += 4u;  // __cdecl ret 0
        return;
    }
    __imp__sub_00154E40(ctx, base);
}

// Intercept Main Menu "Networking" click: open our native Networking screen via Options (0x07) without Xbox Live login.
extern "C" void sub_0018C5A0(X86Context& ctx, uint8_t* base) {
    const uint32_t mgr_va = game::safe_mem::Read32(kMenuMgrGlobalPtr, 0u);
    const uint32_t menu_obj_va = mgr_va ? game::safe_mem::Read32(mgr_va + 0x0Cu, 0u) : 0u;
    const uint32_t owner_va = menu_obj_va ? game::safe_mem::Read32(menu_obj_va + 0x0Cu, 0u) : 0u;
    if (!owner_va) {
        ctx.esp += 4u;
        return;
    }
    ClearNativeEntries();
    g_entering_networking.store(true, std::memory_order_relaxed);
    g_native_page.store(static_cast<int>(NativePage::Networking), std::memory_order_relaxed);
    LOGI("[OK] options_menu: entering native Networking screen via Options (0x07)");
    const SavedRegs saved = SavedRegs::Save(ctx);
    X86_PUSH32(kActionOptionsRoot);
    ctx.ecx = owner_va;
    X86_PUSH32(0u);
    __imp__sub_00163830(ctx, base);
    saved.Restore(ctx);
    ctx.esp += 4u;  // __thiscall ret 0
}

// Hide Networking item from Main Menu list unless "betaver" beta features cheat is active.
extern "C" void sub_0018C770(X86Context& ctx, uint8_t* base) {
    ClearNativeEntries();
    g_native_page.store(static_cast<int>(NativePage::None), std::memory_order_relaxed);
    g_entering_networking.store(false, std::memory_order_relaxed);
    g_server_status_credits_active = false;
    online::SetServerStatusScreenOpen(false);
    host::SetVerifyScreenOpen(false);
    g_last_mm_status_widget = 0u;
    g_last_mm_status_text.clear();
    ScopedMainMenuPopulate guard;
    game::mods::FireEvent("main_menu");
    __imp__sub_0018C770(ctx, base);
}

constexpr uint32_t kFnPausePostAction = 0x001642C0u;
constexpr uint32_t kFnChangeVehRestartNewCar = 0x001880B0u;
constexpr uint32_t kActionPauseRestartRace = 0x0Cu;
constexpr uint32_t kActionPauseRestartTournament = 0x0Du;
constexpr uint32_t kActionPostRaceRestart = 0x33u;
thread_local uint32_t g_mp_restart_skipped_list_va = 0u;
thread_local uint32_t g_mp_restart_skipped_count = 0u;

// Block MC3's Restart Race action callback (sub_001642C0: __thiscall ret 0x04) during active 2+ player
// multiplayer races so players cannot desync or reset the race independently (solo races work normally).
extern "C" void sub_001642C0(X86Context& ctx, uint8_t* base) {
    const uint32_t action_param = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    if (online::IsInOnlineRaceSession() &&
        (action_param == kActionPauseRestartRace ||
         action_param == kActionPauseRestartTournament ||
         action_param == kActionPostRaceRestart)) {
        online::PushLocalSystemChat("Restart Race is disabled in multiplayer");
        ctx.esp += 8u;  // __thiscall ret 0x04
        return;
    }
    __imp__sub_001642C0(ctx, base);
}

// Ironclad backstop on MC3's native Restart Race executor (sub_0016A810: __thiscall ret 0) so no
// confirmation dialog or hotkey path can restart a live 2+ player multiplayer race.
extern "C" void sub_0016A810(X86Context& ctx, uint8_t* base) {
    if (online::IsInOnlineRaceSession()) {
        online::PushLocalSystemChat("Restart Race is disabled in multiplayer");
        ctx.esp += 4u;  // __thiscall ret 0
        return;
    }
    __imp__sub_0016A810(ctx, base);
}

// Block Change Vehicle's "Restart Race with New Car" callback (sub_001880B0: __thiscall ret 0) in MP races.
extern "C" void sub_001880B0(X86Context& ctx, uint8_t* base) {
    if (online::IsInOnlineRaceSession()) {
        online::PushLocalSystemChat("Restart Race is disabled in multiplayer");
        ctx.esp += 4u;  // __thiscall ret 0
        return;
    }
    __imp__sub_001880B0(ctx, base);
}

// Hook mcMenuRaceOver::Populate (sub_0016BFA0: __thiscall ret 0x04) so MC3 natively omits every
// Post-Race "Restart Race" and "Restart Tournament" button in 2+ player multiplayer races by
// temporarily zeroing [[0x0050F148] + 0x98] + 0x05 (allow_restart_race) and +0x07 (allow_restart_tournament).
extern "C" void sub_0016BFA0(X86Context& ctx, uint8_t* base) {
    uint32_t cfg_va = 0u;
    uint8_t saved_restart_race = 0u;
    uint8_t saved_restart_tourn = 0u;
    bool patched = false;
    if (online::IsInOnlineRaceSession()) {
        const uint32_t menu_mgr = game::safe_mem::Read32(kMenuMgrGlobalPtr, 0u);
        cfg_va = (menu_mgr != 0u && game::safe_mem::CanAccess(menu_mgr + 0x98u, 4u))
                     ? game::safe_mem::Read32(menu_mgr + 0x98u, 0u)
                     : 0u;
        if (cfg_va != 0u && game::safe_mem::CanAccess(cfg_va + 0x05u, 3u)) {
            saved_restart_race = base[cfg_va + 0x05u];
            saved_restart_tourn = base[cfg_va + 0x07u];
            base[cfg_va + 0x05u] = 0u;
            base[cfg_va + 0x07u] = 0u;
            patched = true;
        }
    }
    __imp__sub_0016BFA0(ctx, base);
    if (patched) {
        base[cfg_va + 0x05u] = saved_restart_race;
        base[cfg_va + 0x07u] = saved_restart_tourn;
    }
}

// Intercept CMenuList::AddItem (sub_00348BE0: __thiscall ret 0x1C):
//  - Main Menu: Networking is always visible (graduated out of Beta Features).
//  - Options Menu: track Audio Options (0x09) and Cheat Codes (0x32) so custom submenus
//    insert cleanly underneath them with contiguous row indices.
extern "C" void sub_00348BE0(X86Context& ctx, uint8_t* base) {
    if (g_in_main_menu_populate) {
        const uint32_t cb_obj = game::safe_mem::Read32(ctx.esp + 16u, 0u);
        const uint32_t cb_fn = game::safe_mem::Read32(ctx.esp + 20u, 0u);
        const uint32_t stored_param = game::safe_mem::Read32(ctx.esp + 24u, 0u);
        const uint32_t list_va = ctx.ecx;
        if (g_main_menu_shift > 0u && game::safe_mem::CanAccess(ctx.esp + 4u, 4u)) {
            X86_MEM32(ctx.esp + 4u) = X86_MEM32(ctx.esp + 4u) + g_main_menu_shift;
        }
        __imp__sub_00348BE0(ctx, base);
        if (cb_fn == kFnMenuAction && stored_param == kActionOptionsRoot && ctx.eax != 0u) {
            g_mm_options_handle = ctx.eax;
            g_mm_options_list_va = list_va;
            g_mm_options_owner_va = cb_obj;
        }
        return;
    }
    if (g_in_audio_options_populate) {
        const uint32_t list_va = ctx.ecx;
        if (!g_inserted_audio_engine && list_va != 0u && g_audio_options_screen_va != 0u &&
            ctx.esp > kScratchBytes + 64u) {
            g_inserted_audio_engine = true;
            const SavedRegs saved = SavedRegs::Save(ctx);
            const uint32_t scratch_va = saved.esp - kScratchBytes;
            if (game::safe_mem::CanAccess(scratch_va, kScratchBytes)) {
                ctx.esp = scratch_va;
                X86_PUSH32(4u);
                X86_PUSH32(0u);
                X86_PUSH32(kFnAudioOptionCallback);
                X86_PUSH32(g_audio_options_screen_va);
                X86_PUSH32(2u);
                X86_PUSH32(0u);
                X86_PUSH32(0u);  // index 0: very top of Audio Options
                ctx.ecx = list_va;
                X86_PUSH32(0u);
                __imp__sub_00348BE0(ctx, base);

                const uint32_t handle = ctx.eax;
                if (handle != 0u && game::safe_mem::CanAccess(handle, 16u)) {
                    const std::string label = "Audio Engine: " + app::rows::AudioEngineValue(0);
                    ctx.esp = scratch_va;
                    WriteGuestUtf16Ascii(scratch_va, label.c_str(), kScratchBytes / 2u);
                    X86_PUSH32(scratch_va);
                    X86_PUSH32(2u);
                    X86_PUSH32(handle);
                    ctx.ecx = list_va;
                    X86_PUSH32(0u);
                    __imp__sub_00348D70(ctx, base);

                    g_audio_engine_list_va.store(list_va, std::memory_order_relaxed);
                    g_audio_engine_screen_va.store(g_audio_options_screen_va, std::memory_order_relaxed);
                    g_audio_engine_handle.store(handle, std::memory_order_relaxed);
                    g_audio_engine_idx.store(0u, std::memory_order_relaxed);
                }
            }
            saved.Restore(ctx);
        }
        if (g_inserted_audio_engine && game::safe_mem::CanAccess(ctx.esp + 4u, 4u)) {
            X86_MEM32(ctx.esp + 4u) = X86_MEM32(ctx.esp + 4u) + 1u;
        }
        __imp__sub_00348BE0(ctx, base);
        return;
    }
    if (g_in_options_populate) {
        const uint32_t cb_obj = game::safe_mem::Read32(ctx.esp + 16u, 0u);
        const uint32_t cb_fn = game::safe_mem::Read32(ctx.esp + 20u, 0u);
        const uint32_t stored_param = game::safe_mem::Read32(ctx.esp + 24u, 0u);
        const uint32_t list_va = ctx.ecx;
        if (cb_fn == kFnMenuAction && stored_param == kActionControllerOptions) {
            const int32_t orig_idx = game::safe_mem::CanAccess(ctx.esp + 4u, 4u)
                ? static_cast<int32_t>(X86_MEM32(ctx.esp + 4u))
                : 0;
            g_options_controller_idx.store(orig_idx, std::memory_order_relaxed);
            if (!g_options_show_controller.load(std::memory_order_relaxed)) {
                g_skipped_controller = true;
                ctx.eax = 0u;
                ctx.esp += 32u;  // return address + 0x1C args
                return;
            }
        }
        if (cb_fn == kFnMenuAction && stored_param == kActionCredits &&
            list_va != 0u && cb_obj != 0u) {
            if (IsFrontendOptionsMenu() && !g_inserted_cheat_collections) {
                AppendRootOptionItem(ctx, base, list_va, cb_obj, kActionCheatCollections, "Cheat Collections");
                g_inserted_cheat_collections = true;
                ++g_options_shift;
            }
            if (IsFrontendOptionsMenu() && !g_inserted_verify_files) {
                AppendRootOptionItem(ctx, base, list_va, cb_obj, kActionVerifyFiles, "Verify Files");
                g_inserted_verify_files = true;
                ++g_options_shift;
            }
        }
        if (game::safe_mem::CanAccess(ctx.esp + 4u, 4u)) {
            const int32_t idx = static_cast<int32_t>(X86_MEM32(ctx.esp + 4u));
            const int32_t net_shift = static_cast<int32_t>(g_options_shift) - (g_skipped_controller ? 1 : 0);
            const int32_t shifted = idx + net_shift;
            if (shifted >= 0) {
                X86_MEM32(ctx.esp + 4u) = static_cast<uint32_t>(shifted);
            }
        }
        __imp__sub_00348BE0(ctx, base);
        if (cb_fn == kFnMenuAction && ctx.eax != 0u && stored_param == kActionAudioOptions) {
            g_audio_handle = ctx.eax;
            g_audio_list_va = list_va;
            g_audio_owner_va = cb_obj;
        }
        return;
    }
    // Hide "Restart Race" / "Restart Tournament" from BOTH the in-race Pause Menu and Post-Race menu
    // during 2+ player multiplayer races (MC3 pushes cb_fn = 0x001642C0 for Pause/Post-Race actions).
    {
        const uint32_t list_va = ctx.ecx;
        const uint32_t cb_fn = game::safe_mem::Read32(ctx.esp + 20u, 0u);
        const uint32_t stored_param = game::safe_mem::Read32(ctx.esp + 24u, 0u);
        const uint32_t raw_idx = game::safe_mem::Read32(ctx.esp + 4u, 0u);
        if (raw_idx == 0u || (list_va != 0u && list_va != g_mp_restart_skipped_list_va)) {
            if (raw_idx == 0u && list_va == g_mp_restart_skipped_list_va) {
                g_mp_restart_skipped_list_va = 0u;
                g_mp_restart_skipped_count = 0u;
            }
        }
        const bool is_restart_cb = (cb_fn == kFnPausePostAction || cb_fn == kFnMenuAction);
        const bool is_restart_param = (stored_param == kActionPauseRestartRace ||
                                       stored_param == kActionPauseRestartTournament ||
                                       stored_param == kActionPostRaceRestart);
        const bool is_restart_new_car = (cb_fn == kFnChangeVehRestartNewCar);
        if (online::IsInOnlineRaceSession() &&
            ((is_restart_cb && is_restart_param) || is_restart_new_car)) {
            if (g_mp_restart_skipped_list_va != list_va) {
                g_mp_restart_skipped_list_va = list_va;
                g_mp_restart_skipped_count = 0u;
            }
            ++g_mp_restart_skipped_count;
            ctx.eax = 0u;
            ctx.esp += 32u;  // return address + 0x1C args
            return;
        }
        if (list_va != 0u && list_va == g_mp_restart_skipped_list_va &&
            g_mp_restart_skipped_count > 0u && raw_idx >= g_mp_restart_skipped_count &&
            game::safe_mem::CanAccess(ctx.esp + 4u, 4u)) {
            X86_MEM32(ctx.esp + 4u) = raw_idx - g_mp_restart_skipped_count;
        }
    }
    __imp__sub_00348BE0(ctx, base);
}

// Intercept CMenuList::SetItemText (sub_00348D70: __thiscall ret 0x0C):
//  - Main Menu: skip label assignment for filtered Networking handle.
//  - Options Menu: skip the label for a filtered Control Options row; right after Audio Options
//    insert Display Options, Quality Options, Touchscreen Options.
//  - Multiplayer Race Pause Menu: skip label assignment for filtered Restart Race handle.
extern "C" void sub_00348D70(X86Context& ctx, uint8_t* base) {
    const uint32_t handle = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    if ((g_in_main_menu_populate || g_in_options_populate ||
         (ctx.ecx != 0u && ctx.ecx == g_mp_restart_skipped_list_va)) &&
        handle == 0u) {
        ctx.esp += 16u;  // return address + 0x0C args
        return;
    }
    __imp__sub_00348D70(ctx, base);

    if (g_in_main_menu_populate && !g_inserted_advanced_options &&
        g_mm_options_handle != 0u && handle == g_mm_options_handle) {
        g_mm_options_handle = 0u;
        if (g_mm_options_list_va && g_mm_options_owner_va) {
            // Modloader now launches via its own "mc3dr mods" app icon; keep real Lua mod buttons on Main Menu.
            const auto mod_buttons = game::mods::GetMainMenuButtonLabels();
            for (size_t i = 0; i < mod_buttons.size() && i < kMaxModButtons; ++i) {
                AppendRootOptionItem(ctx, base, g_mm_options_list_va, g_mm_options_owner_va,
                                     kActionModBase + static_cast<uint32_t>(i),
                                     mod_buttons[i].c_str());
                g_main_menu_shift += 1u;
            }
            g_inserted_advanced_options = true;
        }
    }

    if (g_in_options_populate && !g_inserted_audio_subitems &&
        g_audio_handle != 0u && handle == g_audio_handle) {
        g_audio_handle = 0u;
        if (g_audio_list_va && g_audio_owner_va) {
            AppendRootOptionItem(ctx, base, g_audio_list_va, g_audio_owner_va,
                                 kActionDisplayOptions, "Display Options");
            AppendRootOptionItem(ctx, base, g_audio_list_va, g_audio_owner_va,
                                 kActionQualityOptions, "Quality Options");
            AppendRootOptionItem(ctx, base, g_audio_list_va, g_audio_owner_va,
                                 kActionTouchOptions, "Touchscreen Options");
            g_options_shift += 3u;
            if (!IsFrontendOptionsMenu() && game::Opt().online_mode) {
                AppendRootOptionItem(ctx, base, g_audio_list_va, g_audio_owner_va,
                                     kActionOnlineOptions, "Online Options");
                g_options_shift += 1u;
            }
            g_inserted_audio_subitems = true;
        }
    }
}

// Main Menu Xbox Live sign-in status widget ([this + 0x1C0]):
// Hide unless Online Mode is ON; when ON, display live online player count
// persistently in that exact native slot without wiping it on subsequent frames.
extern "C" void sub_0018CAD0(X86Context& ctx, uint8_t* base) {
    const uint32_t status_widget_va = game::safe_mem::Read32(ctx.ecx + 0x1C0u, 0u);
    const bool show_online = game::Opt().online_mode;
    if (!show_online || !status_widget_va) {
        if (status_widget_va && game::safe_mem::CanAccess(status_widget_va, kListStructMinBytes)) {
            const uint32_t cur_items = game::safe_mem::Read32(status_widget_va + 0x238u, 0u);
            if (cur_items > 0u || g_last_mm_status_widget != 0u) {
                CallWidgetSetVisible(ctx, base, status_widget_va, 1u);  // CMenuList::Reset(1) clears text
                if (game::safe_mem::CanAccess(status_widget_va + 0x331u, 1u)) {
                    X86_MEM8(status_widget_va + 0x331u) = 1u;
                }
            }
        }
        g_last_mm_status_widget = 0u;
        g_last_mm_status_text.clear();
        ctx.esp += 4u;  // __thiscall ret 0
        return;
    }

    if (game::safe_mem::CanAccess(status_widget_va + 0x44u, 1u) &&
        (game::safe_mem::Read8(status_widget_va + 0x44u, 0u) & 0x01u) == 0u) {
        CallWidgetShow(ctx, base, status_widget_va);
    }

    const uint32_t cur_items = game::safe_mem::CanAccess(status_widget_va, kListStructMinBytes)
        ? game::safe_mem::Read32(status_widget_va + 0x238u, 0u)
        : 0u;
    const std::string status = online::MainMenuStatusText();
    if ((cur_items == 0u || status_widget_va != g_last_mm_status_widget || status != g_last_mm_status_text) &&
        ctx.esp > kScratchBytes + 64u) {
        g_last_mm_status_widget = status_widget_va;
        g_last_mm_status_text = status;
        // Only Reset(1) right before re-adding item 0 (calling Reset every frame wiped the widget on frame 2!).
        CallWidgetSetVisible(ctx, base, status_widget_va, 1u);
        const SavedRegs saved = SavedRegs::Save(ctx);
        const uint32_t scratch_va = saved.esp - kScratchBytes;
        if (game::safe_mem::CanAccess(scratch_va, kScratchBytes)) {
            ctx.esp = scratch_va;
            WriteGuestUtf16Ascii(scratch_va, status.c_str(), kScratchBytes / 2u);
            const uint32_t cb0 = game::safe_mem::Read32(0x00534E10u, 0u);
            const uint32_t cb1 = game::safe_mem::Read32(0x00534E14u, 0u);
            const uint32_t cb2 = game::safe_mem::Read32(0x00534E18u, 0u);
            const uint32_t cb3 = game::safe_mem::Read32(0x00534E1Cu, 0u);
            X86_PUSH32(scratch_va);
            X86_PUSH32(0u);
            X86_PUSH32(cb3);
            X86_PUSH32(cb2);
            X86_PUSH32(cb1);
            X86_PUSH32(cb0);
            X86_PUSH32(1u);
            X86_PUSH32(0u);
            X86_PUSH32(0u);
            ctx.ecx = status_widget_va;
            X86_PUSH32(0u);
            sub_00349A40(ctx, base);
            if (game::safe_mem::CanAccess(status_widget_va + 0x331u, 1u)) {
                X86_MEM8(status_widget_va + 0x331u) = 1u;
            }
        }
        saved.Restore(ctx);
    }
    ctx.esp += 4u;  // __thiscall ret 0
}

// Override Options menu populate: keep Control Options available for connected controllers,
// and insert Display/Quality/Touchscreen Options underneath Audio Options.
extern "C" void sub_0018D610(X86Context& ctx, uint8_t* base) {
    if (g_entering_networking.load(std::memory_order_relaxed)) {
        g_native_page.store(static_cast<int>(NativePage::Networking), std::memory_order_relaxed);
        (void)app::rows::SyncNetworkingEdits();
        PopulateNativeOptionsList(ctx, base, ctx.ecx, NativePage::Networking);
        ApplyNativeScreenTitle(ctx, base, NativePage::Networking);
        ctx.esp += 4u;  // __thiscall ret 0
        return;
    }
    ClearNativeEntries();
    g_native_page.store(static_cast<int>(NativePage::None));
    g_options_controller_idx.store(-1, std::memory_order_relaxed);
    g_options_show_controller.store(input::ControllerOptionsAvailable(), std::memory_order_relaxed);
    bool inserted_audio = false;
    bool inserted_cheats = false;
    bool inserted_verify = false;
    {
        ScopedOptionsMenuPopulate guard;
        __imp__sub_0018D610(ctx, base);
        inserted_audio = g_inserted_audio_subitems;
        inserted_cheats = g_inserted_cheat_collections;
        inserted_verify = g_inserted_verify_files;
    }
    g_inserted_audio_subitems = inserted_audio;
    g_inserted_cheat_collections = inserted_cheats;
    g_inserted_verify_files = inserted_verify;
    AppendCustomOptionsFallback(ctx, base);
    g_inserted_audio_subitems = false;
    g_inserted_cheat_collections = false;
    g_inserted_verify_files = false;
}

// Rebuild the root Options list if the controller row changes while Options is open,
// and refresh native Networking rows when Android dialog text edits arrive.
extern "C" void sub_0018D590(X86Context& ctx, uint8_t* base) {
    if (g_native_page.load(std::memory_order_relaxed) == static_cast<int>(NativePage::Networking) &&
        g_entry_count > 0u && ctx.ecx != 0u &&
        (game::safe_mem::Read8(ctx.ecx + 0x44u, 0u) & 0x01u) != 0u) {
        uint32_t active_owner = 0u;
        const uint32_t list_va = GetOptionScreenList(&active_owner);
        if (list_va != 0u && list_va == g_entries_list_va && active_owner == ctx.ecx) {
            const bool edits_changed = app::rows::SyncNetworkingEdits();
            const bool status_changed = online::ConsumeStatusChanged();
            if (edits_changed || status_changed) {
                RefreshVisibleRows(ctx, base);
            }
        }
    }
    if (!g_rebuilding_options &&
        g_native_page.load(std::memory_order_relaxed) == static_cast<int>(NativePage::None) &&
        ctx.ecx != 0u && (game::safe_mem::Read8(ctx.ecx + 0x44u, 0u) & 0x01u) != 0u) {
        // MC3 tests the current menu action at 0x18D5A4. The callback owner
        // and the Options widget receiving this update are different objects.
        uint32_t active_owner = 0u;
        const uint32_t list_va = GetOptionScreenList(&active_owner);
        const int32_t ctrl_idx = g_options_controller_idx.load(std::memory_order_relaxed);
        const bool was_visible = g_options_show_controller.load(std::memory_order_relaxed);
        if (list_va && active_owner && ctrl_idx >= 0 &&
            game::safe_mem::Read32(active_owner + 0xD8u) == kActionOptionsRoot &&
            input::ControllerOptionsAvailable() != was_visible && ctx.esp > kScratchBytes + 128u) {
            g_rebuilding_options = true;
            const SavedRegs saved = SavedRegs::Save(ctx);
            const uint32_t active_list = game::safe_mem::Read32(list_va + 0x258u, 0u);
            const uint32_t col = game::safe_mem::Read32(list_va + 0x25Cu, 0u);
            const uint32_t old_sel = (col < 4u) ? game::safe_mem::Read32(list_va + (col << 4) + 0x268u, 0u) : 0u;
            // The native populate function resets the list itself (0x18D629).
            X86_PUSH32(0u);
            sub_0018D610(ctx, base);

            const uint32_t new_count = (active_list < 4u)
                ? game::safe_mem::Read32(list_va + active_list * 4u + 0x238u, 0u)
                : 0u;
            uint32_t new_sel = old_sel;
            const auto row = static_cast<uint32_t>(ctrl_idx);
            const bool visible = g_options_show_controller.load(std::memory_order_relaxed);
            if (was_visible && !visible && old_sel > row) --new_sel;
            if (!was_visible && visible && old_sel >= row) ++new_sel;
            if (new_count > 0u) {
                if (new_sel >= new_count) new_sel = new_count - 1u;
                ctx.ecx = list_va;
                X86_PUSH32(0xFFFFFFFFu);
                X86_PUSH32(new_sel);
                X86_PUSH32(0u);
                sub_00348AF0(ctx, base);
            }
            if (game::safe_mem::CanAccess(list_va + 0x331u, 1u)) {
                X86_MEM8(list_va + 0x331u) = 1u;
            }
            saved.Restore(ctx);
            g_rebuilding_options = false;
        }
    }
    __imp__sub_0018D590(ctx, base);
}

// Route custom Options pages through mcMenuGameOptions host screen (0x41).
extern "C" void sub_00163830(X86Context& ctx, uint8_t* base) {
    const uint32_t action = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    if (action == kActionAdvancedOptions) {
        host::OpenAdvancedOptions();
        LOGI("[OK] options_menu: opening Modloader overlay");
        ctx.esp += 8u;  // __thiscall ret 0x04
        return;
    }
    if (action >= kActionModBase && action < kActionModBase + kMaxModButtons) {
        game::mods::TriggerMainMenuButton(static_cast<size_t>(action - kActionModBase));
        ctx.esp += 8u;  // __thiscall ret 0x04
        return;
    }
    if (action == kActionDisplayOptions) {
        g_native_page.store(static_cast<int>(NativePage::Display));
        if (game::safe_mem::CanAccess(ctx.esp + 4u, 4u)) X86_MEM32(ctx.esp + 4u) = kActionGameOptions;
        LOGI("[OK] options_menu: entering native Display Options screen");
    } else if (action == kActionQualityOptions) {
        g_native_page.store(static_cast<int>(NativePage::Quality));
        if (game::safe_mem::CanAccess(ctx.esp + 4u, 4u)) X86_MEM32(ctx.esp + 4u) = kActionGameOptions;
        LOGI("[OK] options_menu: entering native Quality Options screen");
    } else if (action == kActionTouchOptions) {
        g_native_page.store(static_cast<int>(NativePage::Touch));
        if (game::safe_mem::CanAccess(ctx.esp + 4u, 4u)) X86_MEM32(ctx.esp + 4u) = kActionGameOptions;
        LOGI("[OK] options_menu: entering native Touchscreen Options screen");
    } else if (action == kActionCheatCollections) {
        g_native_page.store(static_cast<int>(NativePage::CheatCollections));
        if (game::safe_mem::CanAccess(ctx.esp + 4u, 4u)) X86_MEM32(ctx.esp + 4u) = kActionGameOptions;
        LOGI("[OK] options_menu: entering native Cheat Collections screen");
    } else if (action == kActionOnlineOptions) {
        g_native_page.store(static_cast<int>(NativePage::OnlineOptions));
        if (game::safe_mem::CanAccess(ctx.esp + 4u, 4u)) X86_MEM32(ctx.esp + 4u) = kActionGameOptions;
        LOGI("[OK] options_menu: entering native Online Options screen");
    } else if (action == kActionServerStatus) {
        g_native_page.store(static_cast<int>(NativePage::ServerStatus));
        online::RequestCityStats();
        if (game::safe_mem::CanAccess(ctx.esp + 4u, 4u)) X86_MEM32(ctx.esp + 4u) = kActionCredits;
        LOGI("[OK] options_menu: entering native Credits screen (0x42) for Server Status");
    } else if (action == kActionVerifyFiles) {
        g_native_page.store(static_cast<int>(NativePage::VerifyFiles));
        host::StartVerifyFiles();
        if (game::safe_mem::CanAccess(ctx.esp + 4u, 4u)) X86_MEM32(ctx.esp + 4u) = kActionCredits;
        LOGI("[OK] options_menu: entering native Credits screen (0x42) for Verify Files");
    } else if ((action == kActionOptionsRoot || action == kActionGameOptions || action == kActionCredits) &&
               !g_backing_to_networking) {
        g_entering_networking.store(false, std::memory_order_relaxed);
        ClearNativeEntries();
        g_native_page.store(static_cast<int>(NativePage::None));
        online::SetServerStatusScreenOpen(false);
        host::SetVerifyScreenOpen(false);
    }
    __imp__sub_00163830(ctx, base);
}

// Reset custom screen mode when backing out of child screens.
extern "C" void sub_00163C40(X86Context& ctx, uint8_t* base) {
    const auto cur = static_cast<NativePage>(g_native_page.load(std::memory_order_relaxed));
    if (cur == NativePage::ServerStatus) {
        ClearNativeEntries();
        online::SetServerStatusScreenOpen(false);
        g_entering_networking.store(true, std::memory_order_relaxed);
        g_native_page.store(static_cast<int>(NativePage::Networking), std::memory_order_relaxed);
        g_backing_to_networking = true;
        __imp__sub_00163C40(ctx, base);
        g_backing_to_networking = false;
        return;
    }
    ClearNativeEntries();
    online::SetServerStatusScreenOpen(false);
    host::SetVerifyScreenOpen(false);
    g_entering_networking.store(false, std::memory_order_relaxed);
    g_native_page.store(static_cast<int>(NativePage::None), std::memory_order_relaxed);
    __imp__sub_00163C40(ctx, base);
}

// Native Credits screen (mcMenuCredits, action 0x42) overrides for Server Status & Verify Files:
// Leaves CMenuList empty (exact same as Credits), triggers bg_options.xbck Credits layout
// (MenuOptionScreen=4, Showcredits=1, video=""), and enables our small 2-column left/right-aligned
// Credits-style overlay renderer in the exact Credits display area without touching Options -> Credits.
// mcMenuCredits::OnEnter (__thiscall ret 0x04)
extern "C" void sub_00186A30(X86Context& ctx, uint8_t* base) {
    const auto page = static_cast<NativePage>(g_native_page.load());
    if (page != NativePage::ServerStatus && page != NativePage::VerifyFiles) {
        online::SetServerStatusScreenOpen(false);
        host::SetVerifyScreenOpen(false);
        __imp__sub_00186A30(ctx, base);
        return;
    }
    // Clear Flash "video" before Credits enters so bg_options.xbck stays on blank frame 1 instead of playing allcreditsX.
    if (const uint32_t flash_mc = GetOptionsFlashMc()) {
        SetFlashStrVar(ctx, base, flash_mc, kFlashVarVideo, kFlashEmptyString);
    }
    __imp__sub_00186A30(ctx, base);  // native mcMenuCredits::OnEnter clears CMenuList (no selection cursor)
    g_server_status_credits_active = true;
    if (const uint32_t flash_mc = GetOptionsFlashMc()) {
        SetFlashStrVar(ctx, base, flash_mc, kFlashVarSystem, kFlashValXbox);
        SetFlashStrVar(ctx, base, flash_mc, kFlashVarVideo, kFlashEmptyString);
        // Keep MC3's native Options screen (MenuOptionScreen=1) with its real red title bar for both Server Status & Verify Files!
        SetFlashIntVar(ctx, base, flash_mc, kFlashVarShowCredits, 0u);
        SetFlashIntVar(ctx, base, flash_mc, kFlashVarMenuOptionScreen, 1u);
    }
    ApplyNativeScreenTitle(ctx, base, page);
}

// mcMenuCredits::Update (__thiscall ret 0)
extern "C" void sub_00186A80(X86Context& ctx, uint8_t* base) {
    const auto page = static_cast<NativePage>(g_native_page.load());
    if (page != NativePage::ServerStatus && page != NativePage::VerifyFiles) {
        online::SetServerStatusScreenOpen(false);
        host::SetVerifyScreenOpen(false);
        __imp__sub_00186A80(ctx, base);
        return;
    }
    const uint32_t screen_va = ctx.ecx;
    if (!screen_va || (game::safe_mem::Read8(screen_va + 0x44u, 0u) & 0x01u) == 0u) {
        online::SetServerStatusScreenOpen(false);
        host::SetVerifyScreenOpen(false);
        ctx.esp += 4u;  // __thiscall ret 0
        return;
    }

    const uint32_t mgr_va = game::safe_mem::Read32(kMenuMgrGlobalPtr, 0u);
    const uint32_t menu_obj_va = mgr_va ? game::safe_mem::Read32(mgr_va + 0x0Cu, 0u) : 0u;
    const uint32_t owner_va = menu_obj_va ? game::safe_mem::Read32(menu_obj_va + 0x0Cu, 0u) : 0u;
    const uint32_t flash_mc = GetOptionsFlashMc();

    if (!owner_va || game::safe_mem::Read32(owner_va + 0xD8u, 0u) != kActionCredits) {
        online::SetServerStatusScreenOpen(false);
        host::SetVerifyScreenOpen(false);
        CallWidgetVtblU32(ctx, base, screen_va, 0x64u, 0u);
        if (flash_mc) SetFlashIntVar(ctx, base, flash_mc, kFlashVarShowCredits, 0u);
        ctx.esp += 4u;  // __thiscall ret 0
        return;
    }

    const bool ready_to_show = (game::safe_mem::Read8(owner_va + 0x222u, 1u) == 0u);
    if (flash_mc) {
        SetFlashStrVar(ctx, base, flash_mc, kFlashVarSystem, kFlashValXbox);
        SetFlashStrVar(ctx, base, flash_mc, kFlashVarVideo, kFlashEmptyString);
        SetFlashIntVar(ctx, base, flash_mc, kFlashVarShowCredits, 0u);
        SetFlashIntVar(ctx, base, flash_mc, kFlashVarMenuOptionScreen, 1u);
    }
    ApplyNativeScreenTitle(ctx, base, page);
    if (page == NativePage::ServerStatus) {
        online::SetServerStatusScreenOpen(ready_to_show);
        host::SetVerifyScreenOpen(false);
    } else {
        online::SetServerStatusScreenOpen(false);
        host::SetVerifyScreenOpen(ready_to_show);
    }

    // Tail-call base mcMenuScreen::Update (identical to __imp__sub_00186A80).
    sub_00160B90(ctx, base);
}

// mcMenuCredits::OnExit (__thiscall ret 0x04)
extern "C" void sub_001869D0(X86Context& ctx, uint8_t* base) {
    online::SetServerStatusScreenOpen(false);
    host::SetVerifyScreenOpen(false);
    const auto page = static_cast<NativePage>(g_native_page.load());
    if (g_server_status_credits_active || g_backing_to_networking ||
        page == NativePage::ServerStatus || page == NativePage::VerifyFiles) {
        g_server_status_credits_active = false;
        if (const uint32_t flash_mc = GetOptionsFlashMc()) {
            const uint32_t video_val = game::safe_mem::Read8(kGlobalPalFlag, 0u) ? kFlashValPal : kFlashValNtsc;
            SetFlashStrVar(ctx, base, flash_mc, kFlashVarVideo, video_val);
        }
    }
    __imp__sub_001869D0(ctx, base);
}

namespace {
uint32_t MenuFloatToBits(float v) {
    uint32_t bits = 0u;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
}

std::string ToUpperAscii(const std::string& in) {
    std::string out = in;
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

uint32_t FindNativeMenu2dFont() {
    if (const uint32_t list_va = GetOptionScreenList()) {
        if (game::safe_mem::CanAccess(list_va + 0x254u, 4u)) {
            const uint32_t font_va = game::safe_mem::Read32(list_va + 0x254u, 0u);
            if (font_va != 0u && game::safe_mem::CanAccess(font_va, 0x64u) &&
                game::safe_mem::Read8(font_va + 0x60u, 0u) != 0u &&
                game::safe_mem::Read16(font_va + 0x04u, 0u) > 0u) {
                return font_va;
            }
        }
    }
    uint32_t node = game::safe_mem::Read32(0x00507E3Cu, 0u);
    for (int i = 0; i < 48 && node != 0u; ++i) {
        if (!game::safe_mem::CanAccess(node, 0x178u)) break;
        if (game::safe_mem::Read8(node + 0x60u, 0u) != 0u &&
            game::safe_mem::Read16(node + 0x04u, 0u) > 0u) {
            return node;
        }
        node = game::safe_mem::Read32(node + 0x174u, 0u);
    }
    return 0u;
}

// Render Networking -> Server Status 100% natively into MC3's 512x480 options render target
// directly underneath MC3's own native red title bar (MenuOptionScreen=1 + ApplyNativeScreenTitle),
// with pure left-aligned labels and right-aligned values and tap-to-copy User ID feedback.
void DrawNativeServerStatusScreen(X86Context& ctx, uint8_t* base) {
    const uint32_t font_va = FindNativeMenu2dFont();
    if (!font_va) return;

    const SavedRegs saved = SavedRegs::Save(ctx);
    const uint32_t scratch_va = (saved.esp - 384u) & ~0xFu;
    const uint32_t call_esp = (scratch_va - 32u) & ~0xFu;
    if (call_esp < 0x10000u || !game::safe_mem::CanAccess(call_esp - 0x1200u, 0x1400u)) {
        return;
    }

    const uint32_t style_va = scratch_va + 0x00u;
    const uint32_t shadow_va = scratch_va + 0x40u;
    const uint32_t text_va = scratch_va + 0x80u;  // up to 96 UTF-16 chars (192 bytes)

    // Bind MC3's native 2D alpha-blended state before drawing text.
    ctx.esp = call_esp;
    X86_PUSH32(0u);
    sub_002D3FD0(ctx, base);

    auto draw_text = [&](float x, float y, float scale, uint32_t flags, uint32_t box_w,
                         uint32_t argb, const char* text) {
        if (!text || !text[0]) return;
        WriteGuestUtf16Ascii(text_va, text, 96u);
        const uint32_t s_bits = MenuFloatToBits(scale);

        // Subtle 1px dark drop shadow
        std::memset(base + shadow_va, 0, 0x40u);
        kernel::W32(shadow_va + 0x00u, flags);
        kernel::W32(shadow_va + 0x10u, 48u);
        kernel::W32(shadow_va + 0x18u, box_w);
        kernel::W16(shadow_va + 0x1Cu, 0u);
        kernel::W32(shadow_va + 0x20u, 0x7FFFFFFFu);
        kernel::W32(shadow_va + 0x30u, MenuFloatToBits(1.0f));
        kernel::W32(shadow_va + 0x34u, MenuFloatToBits(1.0f));
        kernel::W32(shadow_va + 0x38u, 0xB8000000u);
        ctx.esp = call_esp;
        X86_PUSH32(0u);
        X86_PUSH32(0u);
        X86_PUSH32(shadow_va);
        X86_PUSH32(s_bits);
        X86_PUSH32(s_bits);
        X86_PUSH32(text_va);
        X86_PUSH32(MenuFloatToBits(y + 1.0f));
        X86_PUSH32(MenuFloatToBits(x + 1.0f));
        ctx.ecx = font_va;
        X86_PUSH32(0u);
        __imp__sub_000EAE40(ctx, base);

        // Foreground native MC3 text
        std::memset(base + style_va, 0, 0x40u);
        kernel::W32(style_va + 0x00u, flags);
        kernel::W32(style_va + 0x10u, 48u);
        kernel::W32(style_va + 0x18u, box_w);
        kernel::W16(style_va + 0x1Cu, 0u);
        kernel::W32(style_va + 0x20u, 0x7FFFFFFFu);
        kernel::W32(style_va + 0x30u, MenuFloatToBits(1.0f));
        kernel::W32(style_va + 0x34u, MenuFloatToBits(1.0f));
        kernel::W32(style_va + 0x38u, argb);
        ctx.esp = call_esp;
        X86_PUSH32(0u);
        X86_PUSH32(0u);
        X86_PUSH32(style_va);
        X86_PUSH32(s_bits);
        X86_PUSH32(s_bits);
        X86_PUSH32(text_va);
        X86_PUSH32(MenuFloatToBits(y));
        X86_PUSH32(MenuFloatToBits(x));
        ctx.ecx = font_va;
        X86_PUSH32(0u);
        __imp__sub_000EAE40(ctx, base);
    };

    const online::CityStats st = online::CurrentCityStats();
    const std::string status = ToUpperAscii(online::StatusText());
    const std::string raw_uid = online::LocalUserId();
    const std::string my_uid = std::string("#") + raw_uid;
    const std::string eff_room = game::cheats::EffectiveOnlineRoom();
    const bool cheat_room = (eff_room == "PublicCheat");
    const std::string room = ToUpperAscii(eff_room.empty() ? "PUBLIC" : eff_room);
    const bool recently_copied = online::WasUserIdRecentlyCopied();

    char total_buf[32], sd_buf[32], atl_buf[32], det_buf[32], tok_buf[32];
    std::snprintf(total_buf, sizeof(total_buf), "%u", st.total);
    std::snprintf(sd_buf, sizeof(sd_buf), "%u", st.sandiego);
    std::snprintf(atl_buf, sizeof(atl_buf), "%u", st.atlanta);
    std::snprintf(det_buf, sizeof(det_buf), "%u", st.detroit);
    std::snprintf(tok_buf, sizeof(tok_buf), "%u", st.tokyo);

    const online::State st_enum = online::CurrentState();
    uint32_t status_col = 0xFFA2AAB6u;
    if (st_enum == online::State::Connected) status_col = 0xFF7CD99Eu;
    else if (st_enum == online::State::Connecting) status_col = 0xFFE6C86Eu;
    else if (st_enum == online::State::Error) status_col = 0xFFE07A7Au;

    // Pure Left <-> Right aligned rows directly beneath MC3's native red title bar:
    // Left labels start at x=28, right values right-align flush to x=484 (184 + 300).
    constexpr float kLeftX = 28.0f;
    constexpr float kRightBoxX = 184.0f;
    constexpr uint32_t kRightBoxW = 300u;
    constexpr float kBodyScale = 0.56f;
    constexpr float kRowStep = 26.0f;
    constexpr uint32_t kLeftColColor = 0xFFD4DAE2u;
    constexpr uint32_t kRightColColor = 0xFFF2F5FAu;
    constexpr uint32_t kHintColor = 0xFF98A0ACu;
    constexpr uint32_t kCopiedColor = 0xFF7CD99Eu;

    float y = 122.0f;
    auto draw_pair = [&](const char* label, const char* val, uint32_t val_col) {
        draw_text(kLeftX, y, kBodyScale, 0x00u, 0u, kLeftColColor, label);
        draw_text(kRightBoxX, y, kBodyScale, 0x04u, kRightBoxW, val_col, val);
        y += kRowStep;
    };

    draw_pair("CONNECTION", status.c_str(), status_col);
    draw_pair("USER ID", my_uid.c_str(), recently_copied ? kCopiedColor : kRightColColor);
    draw_pair("ROOM", room.c_str(), cheat_room ? 0xFFE6C86Eu : kRightColColor);
    draw_pair("TOTAL ONLINE", total_buf, kRightColColor);

    draw_text(kLeftX, 240.0f, 0.62f, 0x00u, 0u, 0xFFF4F6FAu, "ACTIVE PLAYERS BY CITY");

    y = 270.0f;
    draw_pair("SAN DIEGO", sd_buf, kRightColColor);
    draw_pair("ATLANTA", atl_buf, kRightColColor);
    draw_pair("DETROIT", det_buf, kRightColColor);
    draw_pair("TOKYO", tok_buf, kRightColColor);

    if (recently_copied) {
        const std::string copied_msg = std::string("COPIED USER ID #") + raw_uid;
        draw_text(kLeftX, 386.0f, 0.50f, 0x00u, 0u, kCopiedColor, copied_msg.c_str());
    } else {
        draw_text(kLeftX, 386.0f, 0.50f, 0x00u, 0u, kHintColor, "TAP WINDOW TO COPY USER ID");
    }

    saved.Restore(ctx);
}

// Render Main Menu -> Options -> Verify Files 100% natively into MC3's 512x480 options render target
// directly underneath MC3's own native red "Verify Files" title bar (MenuOptionScreen=1), zero overlays!
void DrawNativeVerifyFilesScreen(X86Context& ctx, uint8_t* base) {
    const uint32_t font_va = FindNativeMenu2dFont();
    if (!font_va) return;

    const SavedRegs saved = SavedRegs::Save(ctx);
    const uint32_t scratch_va = (saved.esp - 384u) & ~0xFu;
    const uint32_t call_esp = (scratch_va - 32u) & ~0xFu;
    if (call_esp < 0x10000u || !game::safe_mem::CanAccess(call_esp - 0x1200u, 0x1400u)) {
        return;
    }

    const uint32_t style_va = scratch_va + 0x00u;
    const uint32_t shadow_va = scratch_va + 0x40u;
    const uint32_t text_va = scratch_va + 0x80u;  // up to 96 UTF-16 chars (192 bytes)

    ctx.esp = call_esp;
    X86_PUSH32(0u);
    sub_002D3FD0(ctx, base);

    auto draw_text = [&](float x, float y, float scale, uint32_t flags, uint32_t box_w,
                         uint32_t argb, const char* text) {
        if (!text || !text[0]) return;
        WriteGuestUtf16Ascii(text_va, text, 96u);
        const uint32_t s_bits = MenuFloatToBits(scale);

        std::memset(base + shadow_va, 0, 0x40u);
        kernel::W32(shadow_va + 0x00u, flags);
        kernel::W32(shadow_va + 0x10u, 48u);
        kernel::W32(shadow_va + 0x18u, box_w);
        kernel::W16(shadow_va + 0x1Cu, 0u);
        kernel::W32(shadow_va + 0x20u, 0x7FFFFFFFu);
        kernel::W32(shadow_va + 0x30u, MenuFloatToBits(1.0f));
        kernel::W32(shadow_va + 0x34u, MenuFloatToBits(1.0f));
        kernel::W32(shadow_va + 0x38u, 0xB8000000u);
        ctx.esp = call_esp;
        X86_PUSH32(0u);
        X86_PUSH32(0u);
        X86_PUSH32(shadow_va);
        X86_PUSH32(s_bits);
        X86_PUSH32(s_bits);
        X86_PUSH32(text_va);
        X86_PUSH32(MenuFloatToBits(y + 1.0f));
        X86_PUSH32(MenuFloatToBits(x + 1.0f));
        ctx.ecx = font_va;
        X86_PUSH32(0u);
        __imp__sub_000EAE40(ctx, base);

        std::memset(base + style_va, 0, 0x40u);
        kernel::W32(style_va + 0x00u, flags);
        kernel::W32(style_va + 0x10u, 48u);
        kernel::W32(style_va + 0x18u, box_w);
        kernel::W16(style_va + 0x1Cu, 0u);
        kernel::W32(style_va + 0x20u, 0x7FFFFFFFu);
        kernel::W32(style_va + 0x30u, MenuFloatToBits(1.0f));
        kernel::W32(style_va + 0x34u, MenuFloatToBits(1.0f));
        kernel::W32(style_va + 0x38u, argb);
        ctx.esp = call_esp;
        X86_PUSH32(0u);
        X86_PUSH32(0u);
        X86_PUSH32(style_va);
        X86_PUSH32(s_bits);
        X86_PUSH32(s_bits);
        X86_PUSH32(text_va);
        X86_PUSH32(MenuFloatToBits(y));
        X86_PUSH32(MenuFloatToBits(x));
        ctx.ecx = font_va;
        X86_PUSH32(0u);
        __imp__sub_000EAE40(ctx, base);
    };

    auto format_bytes = [](uint64_t bytes, char* buf, size_t n) {
        if (bytes >= (1024ull * 1024ull * 1024ull)) {
            std::snprintf(buf, n, "%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
        } else {
            std::snprintf(buf, n, "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
        }
    };

    const host::VerifyStatusSnapshot st = host::GetVerifyStatus();
    const char* status_text = "IDLE";
    uint32_t status_col = 0xFFA2AAB6u;
    if (st.state == 1) {
        status_text = "CONNECTING TO SERVER";
        status_col = 0xFFE6C86Eu;
    } else if (st.state == 2) {
        status_text = "VERIFYING FILES";
        status_col = 0xFF7CD4FAu;
    } else if (st.state == 3) {
        status_text = "DOWNLOADING FILES";
        status_col = 0xFF7CD99Eu;
    } else if (st.state == 4) {
        status_text = (st.repaired_files > 0) ? "REPAIRED OK" : "ALL FILES OK";
        status_col = 0xFF7CD99Eu;
    } else if (st.state == 5) {
        status_text = "FAILED";
        status_col = 0xFFE07A7Au;
    }

    char prog_buf[32], files_buf[48], miss_buf[48], bytes_buf[64], speed_buf[32], file_buf[48];
    if (st.state == 4) {
        std::snprintf(prog_buf, sizeof(prog_buf), "100%%");
    } else if (st.state == 3 && st.bytes_total > 0ull) {
        const int pct = std::clamp(static_cast<int>((static_cast<double>(st.bytes_done) * 100.0) /
                                                    static_cast<double>(st.bytes_total)),
                                   0, 100);
        std::snprintf(prog_buf, sizeof(prog_buf), "%d%%", pct);
    } else if (st.state == 2 && st.total_files > 0) {
        const int pct = std::clamp((st.checked_files * 100) / st.total_files, 0, 100);
        std::snprintf(prog_buf, sizeof(prog_buf), "%d%%", pct);
    } else {
        std::snprintf(prog_buf, sizeof(prog_buf), "--");
    }

    if (st.total_files > 0) {
        std::snprintf(files_buf, sizeof(files_buf), "%d / %d", st.checked_files, st.total_files);
    } else {
        std::snprintf(files_buf, sizeof(files_buf), "%d", st.checked_files);
    }
    std::snprintf(miss_buf, sizeof(miss_buf), "%d / %d", st.repaired_files, st.missing_files);
    if (st.bytes_total > 0ull) {
        char b1[24], b2[24];
        format_bytes(st.bytes_done, b1, sizeof(b1));
        format_bytes(st.bytes_total, b2, sizeof(b2));
        std::snprintf(bytes_buf, sizeof(bytes_buf), "%s / %s", b1, b2);
    } else {
        std::snprintf(bytes_buf, sizeof(bytes_buf), "--");
    }
    if (st.state == 3 && st.speed_mbps > 0.01f) {
        std::snprintf(speed_buf, sizeof(speed_buf), "%.1f MB/S", static_cast<double>(st.speed_mbps));
    } else {
        std::snprintf(speed_buf, sizeof(speed_buf), "--");
    }
    if (!st.current_file.empty()) {
        std::string cf = st.current_file;
        if (cf.size() > 26u) cf = "..." + cf.substr(cf.size() - 23u);
        std::snprintf(file_buf, sizeof(file_buf), "%s", ToUpperAscii(cf).c_str());
    } else {
        std::snprintf(file_buf, sizeof(file_buf), "--");
    }

    constexpr float kLeftX = 28.0f;
    constexpr float kRightBoxX = 184.0f;
    constexpr uint32_t kRightBoxW = 300u;
    constexpr float kBodyScale = 0.56f;
    constexpr float kRowStep = 26.0f;
    constexpr uint32_t kLeftColColor = 0xFFD4DAE2u;
    constexpr uint32_t kRightColColor = 0xFFF2F5FAu;
    constexpr uint32_t kHintColor = 0xFF98A0ACu;

    float y = 122.0f;
    auto draw_pair = [&](const char* label, const char* val, uint32_t val_col) {
        draw_text(kLeftX, y, kBodyScale, 0x00u, 0u, kLeftColColor, label);
        draw_text(kRightBoxX, y, kBodyScale, 0x04u, kRightBoxW, val_col, val);
        y += kRowStep;
    };

    draw_pair("STATUS", status_text, status_col);
    draw_pair("PROGRESS", prog_buf, status_col);
    draw_pair("FILES CHECKED", files_buf, kRightColColor);
    draw_pair("REPAIRED / MISSING", miss_buf, st.missing_files > 0 ? 0xFFE6C86Eu : 0xFF7CD99Eu);
    draw_pair("DOWNLOADED", bytes_buf, kRightColColor);
    draw_pair("SPEED", speed_buf, 0xFF7CD4FAu);
    draw_pair("CURRENT FILE", file_buf, 0xFFDCE4EEu);

    if (!st.message.empty()) {
        std::string msg = ToUpperAscii(st.message);
        if (msg.size() > 54u) msg = msg.substr(0u, 51u) + "...";
        draw_text(kLeftX, 344.0f, 0.50f, 0x00u, 0u, status_col, msg.c_str());
    }

    const bool running = (st.state >= 1 && st.state <= 3);
    draw_text(kLeftX, 386.0f, 0.50f, 0x00u, 0u, kHintColor,
              running ? "PRESS B TO CONTINUE IN BACKGROUND" : "TAP WINDOW TO RE-VERIFY");

    saved.Restore(ctx);
}
}  // namespace

// uiScreen::Draw (__thiscall ret 0, vtable +0x20 on mcMenuCredits 0x004617B8):
// Draws native MC3 Server Status & Verify Files text directly inside the menu render pass without Flash or overlays.
extern "C" void sub_00200C00(X86Context& ctx, uint8_t* base) {
    const uint32_t screen_va = ctx.ecx;
    __imp__sub_00200C00(ctx, base);
    if (screen_va != 0u &&
        game::safe_mem::Read32(screen_va, 0u) == 0x004617B8u &&
        (game::safe_mem::Read8(screen_va + 0x44u, 0u) & 0x01u) != 0u) {
        if (online::IsServerStatusScreenOpen()) {
            DrawNativeServerStatusScreen(ctx, base);
        } else if (host::IsVerifyScreenOpen()) {
            DrawNativeVerifyFilesScreen(ctx, base);
        }
    }
}

// Populate mcMenuGameOptions with Display, Quality, or Touchscreen Options rows when active,
// or append custom Game Options rows (e.g. Difficulty) under MC3's stock Game Options rows.
extern "C" void sub_0018DD50(X86Context& ctx, uint8_t* base) {
    const auto page = static_cast<NativePage>(g_native_page.load());
    if (page == NativePage::None) {
        ClearStockHudEntries();
        const uint32_t screen_va = ctx.ecx;
        __imp__sub_0018DD50(ctx, base);
        AppendStockGameOptionRows(ctx, base, screen_va);
        return;
    }
    ClearStockHudEntries();
    PopulateNativeOptionsList(ctx, base, ctx.ecx, page);
    ApplyNativeScreenTitle(ctx, base, page);
    ctx.esp += 4u;  // __thiscall ret 0
}

// Append custom HUD Options rows (e.g. Modified HUD) under MC3's stock HUD Options rows.
extern "C" void sub_0018E940(X86Context& ctx, uint8_t* base) {
    g_stock_game_entry_count = 0u;
    const uint32_t screen_va = ctx.ecx;
    __imp__sub_0018E940(ctx, base);
    AppendStockHudOptionRows(ctx, base, screen_va);
}

// Handle Left (-1) / Right (+1) adjustment or A-button click (+1) on custom Options rows.
extern "C" void sub_0018DB10(X86Context& ctx, uint8_t* base) {
    const auto page = static_cast<NativePage>(g_native_page.load());
    if (page == NativePage::None) {
        const uint32_t screen_va = ctx.ecx;
        const uint32_t list_va = GetOptionScreenList();
        if (list_va && g_stock_hud_entry_count > 0u &&
            screen_va == g_stock_hud_screen_va && list_va == g_stock_hud_list_va) {
            const uint32_t col = game::safe_mem::Read32(list_va + 0x25Cu, 0u);
            const uint32_t sel_idx = (col < 4u) ? game::safe_mem::Read32(list_va + (col << 4) + 0x268u, 0u) : 0u;
            if (sel_idx >= g_stock_hud_base_idx &&
                sel_idx < g_stock_hud_base_idx + g_stock_hud_entry_count) {
                const int32_t raw_dir = static_cast<int32_t>(game::safe_mem::Read32(ctx.esp + 4u, 1u));
                const int step = (raw_dir < 0) ? -1 : 1;
                const NativeEntry& entry = g_stock_hud_entries[sel_idx - g_stock_hud_base_idx];
                (void)app::rows::Value(entry.row, step);
                if (IsValidMenuItemHandle(entry.handle)) {
                    UpdateListRowText(ctx, base, list_va, entry.handle, FormatEntryLabel(entry));
                }
                if (game::safe_mem::CanAccess(list_va + 0x331u, 1u)) {
                    X86_MEM8(list_va + 0x331u) = 1u;
                }
                ctx.esp += 8u;  // __thiscall ret 0x04
                return;
            }
        }
        if (list_va && g_stock_game_entry_count > 0u) {
            const uint32_t col = game::safe_mem::Read32(list_va + 0x25Cu, 0u);
            const uint32_t sel_idx = (col < 4u) ? game::safe_mem::Read32(list_va + (col << 4) + 0x268u, 0u) : 0u;
            if (sel_idx >= kStockGameOptionBaseIdx &&
                sel_idx < kStockGameOptionBaseIdx + g_stock_game_entry_count) {
                const int32_t raw_dir = static_cast<int32_t>(game::safe_mem::Read32(ctx.esp + 4u, 1u));
                const int step = (raw_dir < 0) ? -1 : 1;
                const NativeEntry& entry = g_stock_game_entries[sel_idx - kStockGameOptionBaseIdx];
                (void)app::rows::Value(entry.row, step);
                if (entry.handle) {
                    UpdateListRowText(ctx, base, list_va, entry.handle, FormatEntryLabel(entry));
                }
                if (game::safe_mem::CanAccess(list_va + 0x331u, 1u)) {
                    X86_MEM8(list_va + 0x331u) = 1u;
                }
                ctx.esp += 8u;  // __thiscall ret 0x04
                return;
            }
        }
        __imp__sub_0018DB10(ctx, base);
        return;
    }

    const int32_t raw_dir = static_cast<int32_t>(game::safe_mem::Read32(ctx.esp + 4u, 1u));
    const int step = (raw_dir < 0) ? -1 : 1;

    const uint32_t list_va = GetOptionScreenList();
    if (list_va && g_entry_count > 0u) {
        const uint32_t col = game::safe_mem::Read32(list_va + 0x25Cu, 0u);
        const uint32_t sel_idx = (col < 4u) ? game::safe_mem::Read32(list_va + (col << 4) + 0x268u, 0u) : 0u;
        if (sel_idx < g_entry_count) {
            const NativeEntry& entry = g_entries[sel_idx];
            (void)app::rows::Value(entry.row, step);

            // Rebuild native rows immediately if an action added/removed a dynamic row (e.g. "Reset hint").
            size_t new_total = 0;
            const app::rows::Row* new_rows = app::rows::Page(ToAppPage(page), &new_total);
            uint32_t new_visible = 0;
            for (size_t i = 0; i < new_total; ++i) {
                if (new_rows[i].kind == app::rows::Kind::Value || new_rows[i].kind == app::rows::Kind::Action) {
                    ++new_visible;
                }
            }
            if (new_visible != g_entry_count) {
                PopulateNativeOptionsList(ctx, base, ctx.ecx, page);
                if (game::safe_mem::CanAccess(list_va + 0x331u, 1u)) {
                    X86_MEM8(list_va + 0x331u) = 1u;
                }
            } else {
                RefreshVisibleRows(ctx, base);
            }
        }
    }

    ctx.esp += 8u;  // __thiscall ret 0x04 (matches cb_type=2 tail-jump from sub_0020ED50)
}

// Populate MC3 native Audio Options screen (sub_0018F160: __thiscall ret 0) with "Audio Engine" at row 0 (very top).
extern "C" void sub_0018F160(X86Context& ctx, uint8_t* base) {
    g_audio_engine_list_va.store(0u, std::memory_order_relaxed);
    g_audio_engine_screen_va.store(0u, std::memory_order_relaxed);
    g_audio_engine_handle.store(0u, std::memory_order_relaxed);
    g_audio_engine_idx.store(UINT32_MAX, std::memory_order_relaxed);
    g_in_audio_options_populate = true;
    g_inserted_audio_engine = false;
    g_audio_options_screen_va = ctx.ecx;
    __imp__sub_0018F160(ctx, base);
    g_in_audio_options_populate = false;
    g_inserted_audio_engine = false;
    g_audio_options_screen_va = 0u;
}

// Handle Left (-1) / Right (+1) / A-button click on row 0 ("Audio Engine") inside Audio Options;
// forward all other rows cleanly to MC3's stock Player Vehicle Volume callback (__imp__sub_0018F0B0).
extern "C" void sub_0018F0B0(X86Context& ctx, uint8_t* base) {
    const uint32_t screen_va = ctx.ecx;
    const uint32_t expected_list = g_audio_engine_list_va.load(std::memory_order_relaxed);
    const uint32_t expected_idx = g_audio_engine_idx.load(std::memory_order_relaxed);
    const uint32_t handle = g_audio_engine_handle.load(std::memory_order_relaxed);

    if (screen_va != 0u && screen_va == g_audio_engine_screen_va.load(std::memory_order_relaxed) &&
        expected_list != 0u && expected_idx != UINT32_MAX) {
        const uint32_t list_va = GetOptionScreenList();
        if (list_va == expected_list) {
            const uint32_t col = game::safe_mem::Read32(list_va + 0x25Cu, 0u);
            const uint32_t sel_idx = (col < 4u)
                ? game::safe_mem::Read32(list_va + (col << 4) + 0x268u, UINT32_MAX)
                : UINT32_MAX;
            if (sel_idx == expected_idx) {
                const int32_t raw_dir = static_cast<int32_t>(game::safe_mem::Read32(ctx.esp + 4u, 1u));
                const int step = (raw_dir < 0) ? -1 : 1;
                const std::string label = "Audio Engine: " + app::rows::AudioEngineValue(step);
                if (handle != 0u && IsValidMenuItemHandle(handle)) {
                    UpdateListRowText(ctx, base, list_va, handle, label);
                }
                if (game::safe_mem::CanAccess(list_va + 0x331u, 1u)) {
                    X86_MEM8(list_va + 0x331u) = 1u;
                }
                ctx.esp += 8u;  // __thiscall ret 0x04
                return;
            }
        }
    }

    __imp__sub_0018F0B0(ctx, base);
}
