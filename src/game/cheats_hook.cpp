#include "game/cheats_hook.h"
#include "game/touch_context.h"

#include "app/app.h"
#include "common/aspect.h"
#include "common/mouse_keyboard.h"
#include "common/online_client.h"
#include "common/options.h"
#include "core/log.h"
#include "cpu/x86_ops.h"
#include "game/guest_mem_safe.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

X86_EXTERN_FUNC(sub_00326FE0);
X86_EXTERN_FUNC(sub_00327A20);

X86_EXTERN_FUNC(__imp__sub_000197C0);
X86_EXTERN_FUNC(__imp__sub_001923B0);
X86_EXTERN_FUNC(__imp__sub_00292CD0);
X86_EXTERN_FUNC(__imp__sub_00153510);
X86_EXTERN_FUNC(__imp__sub_00269220);
X86_EXTERN_FUNC(__imp__sub_00029337);
X86_EXTERN_FUNC(__imp__sub_00029690);
X86_EXTERN_FUNC(__imp__sub_00327830);
X86_EXTERN_FUNC(__imp__sub_001D4F20);
X86_EXTERN_FUNC(__imp__sub_001015E0);
X86_EXTERN_FUNC(__imp__sub_00329060);
X86_EXTERN_FUNC(__imp__sub_0010B320);
X86_EXTERN_FUNC(__imp__sub_0010B370);
X86_EXTERN_FUNC(__imp__sub_002BF920);
X86_EXTERN_FUNC(__imp__sub_001422D0);
X86_EXTERN_FUNC(__imp__sub_001442A0);
X86_EXTERN_FUNC(__imp__sub_00144B70);
X86_EXTERN_FUNC(__imp__sub_002C5C80);
X86_EXTERN_FUNC(__imp__sub_00144C90);
X86_EXTERN_FUNC(__imp__sub_001474A0);
X86_EXTERN_FUNC(__imp__sub_0014E300);
X86_EXTERN_FUNC(__imp__sub_000B2F80);
X86_EXTERN_FUNC(__imp__sub_000FF320);
X86_EXTERN_FUNC(__imp__sub_00269720);
X86_EXTERN_FUNC(__imp__sub_0026BD10);
X86_EXTERN_FUNC(__imp__sub_00065950);
X86_EXTERN_FUNC(__imp__sub_000659D0);
X86_EXTERN_FUNC(__imp__sub_00209000);
X86_EXTERN_FUNC(__imp__sub_002090A0);
X86_EXTERN_FUNC(__imp__sub_002C4A10);
X86_EXTERN_FUNC(__imp__sub_001DB0D0);
X86_EXTERN_FUNC(__imp__sub_001DB557);
X86_EXTERN_FUNC(__imp__sub_00206400);
X86_EXTERN_FUNC(__imp__sub_002071C0);
X86_EXTERN_FUNC(__imp__sub_00350120);

namespace game::cheats {
namespace {

constexpr uint32_t kSaveMgrGlobalPtrAddr = 0x004CB690u;
constexpr uint32_t kSaveMgrNameOffset = 0x334B4u;
constexpr uint32_t kProfileMgrPtrAddr = 0x00557F0Cu;
constexpr uint32_t kProfileCashOffset = 0xACCu;
constexpr uint32_t kRaceSettingsPtrAddr = 0x0053F2E0u;
constexpr uint32_t kRaceSettingsShadowPtrAddr = 0x0053F2E4u;
constexpr uint32_t kUnlockAllCitiesFlag1 = 0x0053F2ECu;
constexpr uint32_t kUnlockAllCitiesFlag2 = 0x0053F2EDu;
constexpr uint32_t kTrafficGlobal1 = 0x004B36C8u;
constexpr uint32_t kTrafficGlobal2 = 0x004B36CCu;
constexpr uint32_t kNativeSpecialAddr = 0x004B361Cu;
constexpr uint32_t kNativeHeadAddr = 0x004B39D8u;
constexpr uint32_t kNativeNoDamageAddr = 0x00509F80u;
constexpr uint32_t kNativeFireHeadAddr = 0x00557F08u;
constexpr uint32_t kNativeHyperAgroAddr = 0x00558818u;
constexpr uint32_t kHeadFireHwVal = 0xFFFFFFFEu;
constexpr uint32_t kVehicleListPtrAddr = 0x00557EB0u;
constexpr uint32_t kVehicleListCountAddr = 0x00557EB4u;

}  // namespace

std::atomic<uint32_t> g_full_map_obj{0};
std::atomic<bool> g_full_map_open{false};
std::atomic<uint32_t> g_button_prompts_table_va{0};
std::atomic<uint64_t> g_flash_challenge_ms{0};

bool IsControllerPromptClip(uint32_t name_va) {
    if (!name_va || !safe_mem::CanAccess(name_va, 2u)) return false;
    const auto* src = static_cast<const char*>(kernel::HostPtr(name_va));
    char low[36];
    size_t len = 0;
    for (; len < 35u; ++len) {
        if (!safe_mem::CanAccess(name_va + static_cast<uint32_t>(len), 1u)) break;
        const unsigned char c = static_cast<unsigned char>(src[len]);
        if (c == 0u) break;
        if (c < 0x20u || c >= 0x7Fu) return false;
        low[len] = static_cast<char>((c >= 'A' && c <= 'Z') ? (c + ('a' - 'A')) : c);
    }
    low[len] = '\0';
    if (len < 4u) return false;
    if (std::strstr(low, "prompt") != nullptr) return true;
    return std::strcmp(low, "triggers") == 0 ||
           std::strcmp(low, "btn_tri") == 0 ||
           std::strcmp(low, "rstick") == 0 ||
           std::strcmp(low, "slotok") == 0 ||
           std::strcmp(low, "slotback") == 0 ||
           std::strcmp(low, "slotchangerace") == 0 ||
           std::strcmp(low, "slotnavsys") == 0 ||
           std::strcmp(low, "slottutorials") == 0;
}

void SyncPromptVisibility(X86Context&, uint8_t*) {
    // Visibility of controller prompts (both button icons and text labels) is handled cleanly
    // at draw time in sub_000659D0 / sub_002090A0 / sub_002C4A10 so Flash string/int variables
    // stay 100% intact when switching between touchscreen and an external controller.
}

namespace {
constexpr uint32_t kGameStateAddr = 0x0053F2D4u;

enum class CheatId : int {
    Cash5000 = 0,
    FullThrottle = 1,
    SecretDealer = 2,
    NoTraffic = 3,
    ZeroCost = 4,
    Arcade = 5,
    Delivery = 6,
    BetaVer = 7,
    Count = 8,
};

enum class CollectBit : int {
    Cash5000 = 0,
    FullThrottle = 1,
    SecretDealer = 2,
    NoTraffic = 3,
    ZeroCost = 4,
    Arcade = 5,
    Delivery = 6,
    Roadtrip = 7,
    NoDamage = 8,
    HeadFire = 9,
    HyperAgro = 10,
    CashPlus1 = 11,
    CashMinus1 = 12,
    SpecialZone = 13,
    SpecialAgro = 14,
    SpecialRoar = 15,
    HeadSmiley = 16,
    HeadPumpkin = 17,
    HeadBunny = 18,
    HeadSnowman = 19,
    BetaVer = 20,
    Count = 21,
};

struct CollectEntryDef {
    CollectBit bit;
    const char* code;
};

constexpr CollectEntryDef kCollectEntries[] = {
    {CollectBit::Cash5000, "amssrblhgshark"},
    {CollectBit::FullThrottle, "fullthrottle"},
    {CollectBit::SecretDealer, "secretdealer"},
    {CollectBit::NoTraffic, "ghosttown"},
    {CollectBit::ZeroCost, "zerocost"},
    {CollectBit::Arcade, "arcade"},
    {CollectBit::Delivery, "delivery"},
    {CollectBit::Roadtrip, "roadtrip"},
    {CollectBit::NoDamage, "ontheroad"},
    {CollectBit::HeadFire, "trythisathome"},
    {CollectBit::HyperAgro, "hyperagro"},
    {CollectBit::CashPlus1, "kubmir"},
    {CollectBit::CashMinus1, "rimbuk"},
    {CollectBit::SpecialZone, "allin"},
    {CollectBit::SpecialAgro, "dfens"},
    {CollectBit::SpecialRoar, "Rjnr"},
    {CollectBit::HeadSmiley, "getheadj"},
    {CollectBit::HeadPumpkin, "getheadk"},
    {CollectBit::HeadBunny, "getheadl"},
    {CollectBit::HeadSnowman, "getheadm"},
    {CollectBit::BetaVer, "betaver"},
};

struct CheatState {
    std::atomic<bool> full_throttle{false};
    std::atomic<bool> secret_dealer{false};
    std::atomic<bool> no_traffic{false};
    std::atomic<bool> zero_cost{false};
    std::atomic<bool> arcade_powerups{false};
    std::atomic<bool> delivery{false};
    std::atomic<bool> beta_ver{false};
    std::atomic<bool> native_roadtrip{false};

    bool powerup_hud_loaded_by_cheat = false;
    bool saved_traffic_valid = false;
    uint32_t saved_traffic_1 = 4u;
    uint32_t saved_traffic_2 = 4u;
};

CheatState g_state;
thread_local int g_zero_cost_depth = 0;

std::mutex g_save_mutex;
std::string g_synced_save_name;
std::atomic<bool> g_legacy_db_cleaned{false};

std::mutex g_collection_mutex;
std::atomic<bool> g_collection_loaded{false};
std::atomic<uint32_t> g_collected_mask{0u};

constexpr int kRowIdBase = 1000;
enum CollectionRowId : int {
    kRowEmpty = kRowIdBase,
    kRowCash5000,
    kRowCashPlus1,
    kRowCashMinus1,
    kRowFullThrottle,
    kRowSecretDealer,
    kRowNoTraffic,
    kRowZeroCost,
    kRowArcade,
    kRowDelivery,
    kRowBetaVer,
    kRowRoadtrip,
    kRowNoDamage,
    kRowHyperAgro,
    kRowSpecialSingle,
    kRowSpecialGroup,
    kRowHeadSingle,
    kRowHeadGroup,
    kRowIdEnd,
};

constexpr uint32_t BitMask(CollectBit b) {
    return 1u << static_cast<int>(b);
}

void WriteByteFlag(uint32_t addr, uint8_t value) {
    if (safe_mem::CanAccess(addr, 1u)) {
        *static_cast<uint8_t*>(kernel::HostPtr(addr)) = value;
    }
}

void SyncUnlockAllCitiesFlags() {
    const uint8_t flag = (g_state.delivery.load(std::memory_order_relaxed) ||
                          g_state.native_roadtrip.load(std::memory_order_relaxed)) ? 1u : 0u;
    WriteByteFlag(kUnlockAllCitiesFlag1, flag);
    WriteByteFlag(kUnlockAllCitiesFlag2, flag);
}

const char* GetCheatCodeName(CheatId id) {
    switch (id) {
        case CheatId::Cash5000:     return "AMSSRBLHGSHARK";
        case CheatId::FullThrottle: return "FULLTHROTTLE";
        case CheatId::SecretDealer: return "SECRETDEALER";
        case CheatId::NoTraffic:    return "GHOSTTOWN";
        case CheatId::ZeroCost:     return "ZEROCOST";
        case CheatId::Arcade:       return "ARCADE";
        case CheatId::Delivery:     return "DELIVERY";
        case CheatId::BetaVer:      return "BETAVER";
        default:                    return "UNKNOWN";
    }
}

CollectBit BitForCustomCheat(CheatId id) {
    switch (id) {
        case CheatId::Cash5000:     return CollectBit::Cash5000;
        case CheatId::FullThrottle: return CollectBit::FullThrottle;
        case CheatId::SecretDealer: return CollectBit::SecretDealer;
        case CheatId::NoTraffic:    return CollectBit::NoTraffic;
        case CheatId::ZeroCost:     return CollectBit::ZeroCost;
        case CheatId::Arcade:       return CollectBit::Arcade;
        case CheatId::Delivery:     return CollectBit::Delivery;
        case CheatId::BetaVer:      return CollectBit::BetaVer;
        default:                    return CollectBit::Cash5000;
    }
}

std::string UpperTrim(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if (!std::isspace(c)) out.push_back(static_cast<char>(std::toupper(c)));
    }
    return out;
}

std::string TrimString(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

// Mirrors native sub_00192350 cipher: c_enc = ((c + esi - 0x41) % 0x3A) + 0x41, esi = 0x45 + idx.
std::string ObfuscateNativeCheat(const std::string& raw) {
    const std::string s = TrimString(raw);
    std::string out;
    out.reserve(s.size());
    uint32_t esi = 0x45u;
    for (unsigned char uc : s) {
        const uint32_t val = static_cast<uint32_t>(uc) + esi - 0x41u;
        const char ch = static_cast<char>((val % 0x3Au) + 0x41u);
        out.push_back(ch);
        ++esi;
    }
    return out;
}

bool ParseNativeCheatCode(const std::string& raw, CollectBit* out_bit) {
    struct NativeEncEntry {
        const char* enc;
        CollectBit bit;
    };
    static constexpr NativeEncEntry kTable[] = {
        {"CAnrIHzH", CollectBit::Roadtrip},               // roadtrip
        {"nDBGHsFMGNMU", CollectBit::Roadtrip},           // crosscountry
        {"FDooCIGJtQG", CollectBit::Roadtrip},            // urbansprawl
        {"sKCsGqxJH", CollectBit::HyperAgro},             // hyperagro
        {"orrBH", CollectBit::SpecialAgro},               // dfens
        {"lxywC", CollectBit::SpecialZone},               // allin
        {"]vAF", CollectBit::SpecialRoar},                // Rjnr
        {"zzGvtHFsw", CollectBit::NoDamage},              // ontheroad
        {"CuzpJA", CollectBit::CashMinus1},               // rimbuk
        {"vGoAxH", CollectBit::CashPlus1},                // kubmir
        {"EDLHwyJsMBJIB", CollectBit::HeadFire},          // trythisathome
        {"rqGvtquB", CollectBit::HeadSmiley},             // getheadj / gethead0
        {"rqGvtquC", CollectBit::HeadPumpkin},            // getheadk / gethead1
        {"rqGvtquD", CollectBit::HeadBunny},              // getheadl / gethead2
        {"rqGvtquE", CollectBit::HeadSnowman},            // getheadm / gethead3
    };
    const std::string enc = ObfuscateNativeCheat(raw);
    for (const auto& entry : kTable) {
        if (enc == entry.enc) {
            *out_bit = entry.bit;
            return true;
        }
    }
    return false;
}

std::filesystem::path HiddenCollectionPath() {
    return app::ExeDir() / "shadercache" / "shader_stages.bin";
}

uint32_t ParseCollectionStream(std::istream& in) {
    uint32_t mask = 0u;
    std::string line;
    while (std::getline(in, line)) {
        const std::string code = TrimString(line);
        if (code.empty() || code[0] == '#') continue;
        for (const auto& e : kCollectEntries) {
            if (code == e.code) {
                mask |= BitMask(e.bit);
                break;
            }
        }
    }
    return mask;
}

void SaveCollectionLocked(uint32_t mask);

uint32_t ReadCollectionFromDiskLocked() {
    const auto hidden_path = HiddenCollectionPath();
    std::ifstream in(hidden_path);
    if (in.is_open()) {
        return ParseCollectionStream(in);
    }

    // Silently migrate and remove older plaintext cheat_collection.db if present.
    const auto legacy_path = app::ExeDir() / "cheat_collection.db";
    std::ifstream legacy_in(legacy_path);
    if (!legacy_in.is_open()) return 0u;
    const uint32_t mask = ParseCollectionStream(legacy_in);
    legacy_in.close();
    SaveCollectionLocked(mask);
    std::error_code ec;
    std::filesystem::remove(legacy_path, ec);
    auto legacy_tmp = legacy_path;
    legacy_tmp += ".tmp";
    std::filesystem::remove(legacy_tmp, ec);
    return mask;
}

uint32_t EnsureCollectionLoaded() {
    if (g_collection_loaded.load(std::memory_order_acquire)) {
        return g_collected_mask.load(std::memory_order_relaxed);
    }
    std::lock_guard<std::mutex> lock(g_collection_mutex);
    if (!g_collection_loaded.load(std::memory_order_relaxed)) {
        g_collected_mask.store(ReadCollectionFromDiskLocked(), std::memory_order_relaxed);
        g_collection_loaded.store(true, std::memory_order_release);
    }
    return g_collected_mask.load(std::memory_order_relaxed);
}

void SaveCollectionLocked(uint32_t mask) {
    const auto db_path = HiddenCollectionPath();
    std::error_code dir_ec;
    std::filesystem::create_directories(db_path.parent_path(), dir_ec);
    auto tmp_path = db_path;
    tmp_path += ".tmp";
    {
        std::ofstream out(tmp_path, std::ios::trunc);
        if (!out.is_open()) {
            LOGE("[ERR] cheats: failed to open %s for writing", tmp_path.c_str());
            return;
        }
        for (const auto& e : kCollectEntries) {
            if ((mask & BitMask(e.bit)) != 0u) {
                out << e.code << '\n';
            }
        }
        out.flush();
        if (!out.good()) {
            LOGE("[ERR] cheats: failed writing %s", tmp_path.c_str());
            return;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp_path, db_path, ec);
    if (ec) {
        std::error_code ec2;
        std::filesystem::remove(db_path, ec2);
        ec.clear();
        std::filesystem::rename(tmp_path, db_path, ec);
    }
}

void RecordCollectedBit(CollectBit bit) {
    const uint32_t add = BitMask(bit);
    std::lock_guard<std::mutex> lock(g_collection_mutex);
    if (!g_collection_loaded.load(std::memory_order_relaxed)) {
        g_collected_mask.store(ReadCollectionFromDiskLocked(), std::memory_order_relaxed);
        g_collection_loaded.store(true, std::memory_order_release);
    }
    const uint32_t prev = g_collected_mask.load(std::memory_order_relaxed);
    const uint32_t next = prev | add;
    if (next != prev) {
        g_collected_mask.store(next, std::memory_order_relaxed);
        SaveCollectionLocked(next);
    }
}

std::atomic<bool> g_back_delete_hold[2] = {false, false};
std::atomic<uint64_t> g_back_delete_cooldown_ms{0};
thread_local bool t_back_forced_backspace = false;

uint32_t FindActiveKeyboardVa(bool* out_has_text) {
    if (out_has_text) *out_has_text = false;
    const uint32_t mgr = safe_mem::Read32(0x0050F148u, 0u);
    const uint32_t host = mgr ? safe_mem::Read32(mgr + 0x0Cu, 0u) : 0u;
    const uint32_t kbd = host ? safe_mem::Read32(host + 0x130u, 0u) : 0u;
    if (!kbd || !safe_mem::CanAccess(kbd, 0x240u)) return 0u;
    if (safe_mem::Read32(kbd, 0u) != 0x004A3A38u) return 0u;
    if ((safe_mem::Read8(kbd + 0x44u, 0u) & 0x01u) == 0u) return 0u;
    if (safe_mem::Read8(kbd + 0x4Bu, 0u) != 0u || safe_mem::Read8(kbd + 0x4Cu, 0u) != 0u) return 0u;
    if (out_has_text) {
        const uint32_t buf_va = safe_mem::Read32(kbd + 0x23Cu, 0u);
        *out_has_text = (buf_va != 0u && safe_mem::Read8(buf_va, 0u) != 0u);
    }
    return kbd;
}

bool ParseCheatName(const std::string& raw, CheatId* out_id) {
    const std::string code = UpperTrim(raw);
    if (code == "AMSSRBLHGSHARK") { *out_id = CheatId::Cash5000; return true; }
    if (code == "FULLTHROTTLE") { *out_id = CheatId::FullThrottle; return true; }
    if (code == "SECRETDEALER") { *out_id = CheatId::SecretDealer; return true; }
    if (code == "GHOSTTOWN" || code == "GENOSIDA") { *out_id = CheatId::NoTraffic; return true; }
    if (code == "ZEROCOST") { *out_id = CheatId::ZeroCost; return true; }
    if (code == "ARCADE") { *out_id = CheatId::Arcade; return true; }
    if (code == "DELIVERY") { *out_id = CheatId::Delivery; return true; }
    if (code == "BETAVER") { *out_id = CheatId::BetaVer; return true; }
    return false;
}

void DeleteLegacyCheatDbOnce() {
    if (g_legacy_db_cleaned.exchange(true, std::memory_order_relaxed)) return;
    std::error_code ec;
    const auto db_path = app::ExeDir() / "saves_cheat.db";
    if (std::filesystem::remove(db_path, ec)) {
        LOGI("[OK] cheats: removed legacy dedicated saved cheat file saves_cheat.db");
    }
    ec.clear();
    auto tmp_path = db_path;
    tmp_path += ".tmp";
    std::filesystem::remove(tmp_path, ec);
}

void DisableOnlineIfBetaOff() {
    if (g_state.beta_ver.load(std::memory_order_relaxed)) return;
    game::Options& o = game::Opt();
    if (o.online_mode || online::IsConnected() || online::CurrentState() != online::State::Offline) {
        o.online_mode = false;
        online::SyncConfig(false, o.online_server, EffectiveOnlineNickname(), o.online_room);
    }
}

void ClearAllSessionCheats() {
    g_state.full_throttle.store(false, std::memory_order_relaxed);
    g_state.secret_dealer.store(false, std::memory_order_relaxed);
    g_state.no_traffic.store(false, std::memory_order_relaxed);
    g_state.zero_cost.store(false, std::memory_order_relaxed);
    g_state.arcade_powerups.store(false, std::memory_order_relaxed);
    g_state.delivery.store(false, std::memory_order_relaxed);
    g_state.beta_ver.store(false, std::memory_order_relaxed);
    g_state.native_roadtrip.store(false, std::memory_order_relaxed);
    if (safe_mem::CanAccess(kNativeSpecialAddr, 4u)) kernel::W32(kNativeSpecialAddr, 0xFFFFFFFFu);
    if (safe_mem::CanAccess(kNativeHeadAddr, 4u)) kernel::W32(kNativeHeadAddr, 0xFFFFFFFFu);
    WriteByteFlag(kNativeNoDamageAddr, 0u);
    WriteByteFlag(kNativeFireHeadAddr, 0u);
    WriteByteFlag(kNativeHyperAgroAddr, 0u);
    WriteByteFlag(kUnlockAllCitiesFlag1, 0u);
    WriteByteFlag(kUnlockAllCitiesFlag2, 0u);
    DisableOnlineIfBetaOff();
}

std::string ReadGuestActiveSaveName() {
    const uint32_t mgr = safe_mem::Read32(kSaveMgrGlobalPtrAddr, 0u);
    if (!mgr) return {};
    if (!safe_mem::CanAccess(mgr + kSaveMgrNameOffset, 4u)) return {};
    return TrimString(safe_mem::ReadSanitizedCString(mgr + kSaveMgrNameOffset, 64));
}

// Session-only cheats: never persisted across restarts, and automatically cleared when switching/unloading saves.
void ResetCheatsOnSaveSwitch() {
    DeleteLegacyCheatDbOnce();
    const std::string active_save = ReadGuestActiveSaveName();
    std::lock_guard<std::mutex> lock(g_save_mutex);
    if (active_save == g_synced_save_name) return;

    const std::string prev_save = g_synced_save_name;
    g_synced_save_name = active_save;
    if (active_save.empty() || !prev_save.empty()) {
        ClearAllSessionCheats();
        LOGI("[OK] cheats: save changed ('%s' -> '%s'), all session cheats reset OFF",
             prev_save.c_str(), active_save.c_str());
    }
}

uint32_t GetProfilePtr() {
    const uint32_t mgr = safe_mem::Read32(kProfileMgrPtrAddr, 0u);
    if (!mgr) return 0u;
    return safe_mem::Read32(mgr + 0x0Cu, 0u);
}

bool AddCash(int32_t delta) {
    const uint32_t prof = GetProfilePtr();
    if (!prof || !safe_mem::CanAccess(prof + kProfileCashOffset, 4u)) return false;
    const int32_t cur = static_cast<int32_t>(kernel::R32(prof + kProfileCashOffset));
    const int64_t next = static_cast<int64_t>(cur) + static_cast<int64_t>(delta);
    const int32_t clamped = next < 0 ? 0 : (next > 999999999 ? 999999999 : static_cast<int32_t>(next));
    kernel::W32(prof + kProfileCashOffset, static_cast<uint32_t>(clamped));
    return true;
}

// Vehicle list entries at [0x00557EB0] (stride 0x28) store bool SpecialEdition at +0x14
// (set by sub_0026A390 when "SpecialEdition" is present on REMIX/special prize vehicles).
bool IsSpecialEditionVehicle(uint32_t veh_id) {
    const uint16_t count = safe_mem::Read16(kVehicleListCountAddr, 0u);
    const uint32_t arr = safe_mem::Read32(kVehicleListPtrAddr, 0u);
    if (!arr || veh_id >= count) return false;
    const uint32_t entry = arr + veh_id * 0x28u;
    return safe_mem::Read8(entry + 0x14u, 0u) != 0u;
}

void ApplyTrafficSettings() {
    if (!g_state.no_traffic.load(std::memory_order_relaxed)) return;
    if (!g_state.saved_traffic_valid) {
        const uint32_t t1 = safe_mem::Read32(kTrafficGlobal1, 4u);
        const uint32_t t2 = safe_mem::Read32(kTrafficGlobal2, 4u);
        g_state.saved_traffic_1 = t1 ? t1 : 4u;
        g_state.saved_traffic_2 = t2 ? t2 : 4u;
        g_state.saved_traffic_valid = true;
    }
    if (safe_mem::CanAccess(kTrafficGlobal1, 4u)) kernel::W32(kTrafficGlobal1, 0u);
    if (safe_mem::CanAccess(kTrafficGlobal2, 4u)) kernel::W32(kTrafficGlobal2, 0u);
    for (uint32_t ptr_va : {kRaceSettingsPtrAddr, kRaceSettingsShadowPtrAddr}) {
        const uint32_t rs = safe_mem::Read32(ptr_va, 0u);
        if (rs && safe_mem::CanAccess(rs + 0x0Cu, 8u)) {
            kernel::W32(rs + 0x0Cu, 0u);
            kernel::W32(rs + 0x10u, 0u);
        }
    }
}

void RestoreTrafficSettings() {
    const uint32_t t1 = g_state.saved_traffic_valid ? g_state.saved_traffic_1 : 4u;
    const uint32_t t2 = g_state.saved_traffic_valid ? g_state.saved_traffic_2 : 4u;
    if (safe_mem::CanAccess(kTrafficGlobal1, 4u)) kernel::W32(kTrafficGlobal1, t1);
    if (safe_mem::CanAccess(kTrafficGlobal2, 4u)) kernel::W32(kTrafficGlobal2, t2);
}

void ApplyArcadeSettings() {
    if (!g_state.arcade_powerups.load(std::memory_order_relaxed)) return;
    for (uint32_t ptr_va : {kRaceSettingsPtrAddr, kRaceSettingsShadowPtrAddr}) {
        const uint32_t rs = safe_mem::Read32(ptr_va, 0u);
        if (rs && safe_mem::CanAccess(rs + 0x1Cu, 4u)) {
            kernel::W32(rs + 0x1Cu, 1u);
        }
    }
}

void RestoreArcadeSettings() {
    for (uint32_t ptr_va : {kRaceSettingsPtrAddr, kRaceSettingsShadowPtrAddr}) {
        const uint32_t rs = safe_mem::Read32(ptr_va, 0u);
        if (rs && safe_mem::CanAccess(rs + 0x18u, 8u)) {
            const uint32_t mode = kernel::R32(rs + 0x18u);
            if (safe_mem::Read32(kGameStateAddr, 0u) != 1u || (mode != 0x12u && mode != 0x15u)) {
                kernel::W32(rs + 0x1Cu, 0u);
            }
        }
    }
}

bool IsValidPowerupType(uint32_t type) {
    if (type >= 15u) return false;
    const uint32_t mgr = safe_mem::Read32(0x00533E38u, 0u);
    if (!mgr) return false;
    const uint32_t arr = safe_mem::Read32(mgr + 0x0Cu, 0u);
    if (!arr) return false;
    return safe_mem::Read32(arr + type * 4u, 0u) != 0u;
}

uint32_t PickValidPowerupType(uint32_t seed) {
    const uint32_t mgr = safe_mem::Read32(0x00533E38u, 0u);
    const uint32_t arr = mgr ? safe_mem::Read32(mgr + 0x0Cu, 0u) : 0u;
    if (!arr) return 0u;
    for (uint32_t off = 0; off < 13u; ++off) {
        const uint32_t cand = (seed + off) % 13u;
        if (safe_mem::Read32(arr + cand * 4u, 0u) != 0u) return cand;
    }
    return 0u;
}

void SpawnRandomArcadePowerupsForRaceMgr(X86Context& ctx, uint8_t* base, uint32_t race_mgr) {
    if (!g_state.arcade_powerups.load(std::memory_order_relaxed)) return;
    if (!race_mgr || !safe_mem::CanAccess(race_mgr + 0x24u, 8u) ||
        !safe_mem::CanAccess(race_mgr + 0x80u, 0x10u)) {
        return;
    }
    const uint16_t cur_count = safe_mem::Read16(race_mgr + 0x80u + 0x08u, 0u);
    if (cur_count > 0u) return;

    const int32_t num_checkpoints = static_cast<int32_t>(safe_mem::Read32(race_mgr + 0x24u, 0u));
    const uint32_t checkpoints_ptr = safe_mem::Read32(race_mgr + 0x28u, 0u);
    if (num_checkpoints <= 0 || num_checkpoints > 128 || !checkpoints_ptr) return;
    if (!safe_mem::CanAccess(checkpoints_ptr, static_cast<uint32_t>(num_checkpoints) * 0x120u)) return;

    // Select 1 checkpoint every 3 checkpoints (up to 32 selected checkpoints) and clamp width
    // to 15.0f so sub_00329850 spawns 3 pickups per selected checkpoint: ((15 - 3 - 3) / 3 = 3).
    int32_t selected[32];
    int32_t sel_count = 0;
    if (num_checkpoints <= 3) {
        selected[sel_count++] = num_checkpoints / 2;
    } else {
        int32_t idx = 2;
        while (idx < num_checkpoints && sel_count < 32) {
            selected[sel_count++] = idx;
            idx += 3;
        }
    }
    if (sel_count <= 0) return;

    const uint32_t orig_esp = ctx.esp;
    const uint32_t orig_eax = ctx.eax;
    const uint32_t orig_ecx = ctx.ecx;
    const uint32_t orig_edx = ctx.edx;

    const uint32_t tmp_bytes = static_cast<uint32_t>(sel_count) * 0x120u;
    ctx.esp = (ctx.esp - tmp_bytes) & ~0xFu;
    const uint32_t tmp_cp_va = ctx.esp;
    const float target_width = 15.0f;
    uint32_t target_width_bits = 0u;
    std::memcpy(&target_width_bits, &target_width, sizeof(target_width_bits));

    for (int32_t i = 0; i < sel_count; ++i) {
        const uint32_t src_va = checkpoints_ptr + static_cast<uint32_t>(selected[i]) * 0x120u;
        const uint32_t dst_va = tmp_cp_va + static_cast<uint32_t>(i) * 0x120u;
        std::memcpy(kernel::HostPtr(dst_va), kernel::HostPtr(src_va), 0x120u);
        kernel::W32(dst_va + 0x110u, target_width_bits);
    }

    ctx.ecx = race_mgr + 0x80u;
    X86_PUSH32(0u);
    X86_PUSH32(tmp_cp_va);
    X86_PUSH32(static_cast<uint32_t>(sel_count));
    X86_PUSH32(0x001D5999u);
    sub_00326FE0(ctx, base);

    ctx.esp = orig_esp;
    ctx.eax = orig_eax;
    ctx.ecx = orig_ecx;
    ctx.edx = orig_edx;

    // Sanitize all spawned pickup types so none reference NULL slots (13/14) in mcPowerUpMgr.
    const uint32_t pickups_ptr = safe_mem::Read32(race_mgr + 0x80u + 0x04u, 0u);
    const uint16_t spawned = safe_mem::Read16(race_mgr + 0x80u + 0x08u, 0u);
    if (pickups_ptr && spawned > 0u) {
        for (uint16_t i = 0; i < spawned; ++i) {
            const uint32_t p = pickups_ptr + static_cast<uint32_t>(i) * 0x4Cu;
            if (!safe_mem::CanAccess(p + 0x10u, 4u)) break;
            const uint32_t ptype = kernel::R32(p + 0x10u);
            if (!IsValidPowerupType(ptype)) {
                kernel::W32(p + 0x10u, PickValidPowerupType(i + ptype));
            }
        }
    }
    LOGI("[OK] cheats: ARCADE spawned %u randomized powerups across %d/%d checkpoints (~3 per 3 cp)",
         unsigned(spawned), sel_count, num_checkpoints);
}

void ApplyUnlockFlags() {
    if (g_state.delivery.load(std::memory_order_relaxed) ||
        g_state.native_roadtrip.load(std::memory_order_relaxed)) {
        SyncUnlockAllCitiesFlags();
    }
}

void ApplyFullThrottleNos() {
    if (!g_state.full_throttle.load(std::memory_order_relaxed)) return;
    if (safe_mem::Read32(kGameStateAddr, 0u) != 2u) return;
    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    if (!car_mgr) return;
    const uint32_t player_car = safe_mem::Read32(car_mgr + 0x08u, 0u);
    if (!player_car) return;
    const uint32_t veh_p14 = safe_mem::Read32(player_car + 0x14u, 0u);
    if (!veh_p14) return;
    const uint32_t veh_phys = safe_mem::Read32(veh_p14 + 0x08u, 0u);
    if (!veh_phys) return;
    const uint32_t nitro = safe_mem::Read32(veh_phys + 0x180u, 0u);
    if (!nitro || !safe_mem::CanAccess(nitro + 0x04u, 0x10u)) return;
    // Match MC3D's vehNitro::Refill (sub_00128C20, checkpoint refill):
    // refill only up to the car's equipped stock nitros (min(*[nitro+0x04], [nitro+0x10])), never 5.
    const uint32_t stock_ptr = safe_mem::Read32(nitro + 0x04u, 0u);
    if (!stock_ptr || !safe_mem::CanAccess(stock_ptr, 2u)) return;
    const int16_t stock_nos = static_cast<int16_t>(kernel::R16(stock_ptr));
    const int16_t cap_nos = static_cast<int16_t>(kernel::R16(nitro + 0x10u));
    const int16_t target_nos = std::min(stock_nos, cap_nos);
    const int16_t cur_nos = static_cast<int16_t>(kernel::R16(nitro + 0x12u));
    if (target_nos > 0 && cur_nos <= 0) {
        kernel::W16(nitro + 0x12u, static_cast<uint16_t>(target_nos));
    }
}

std::atomic<bool>* FlagForCheat(CheatId id) {
    switch (id) {
        case CheatId::FullThrottle: return &g_state.full_throttle;
        case CheatId::SecretDealer: return &g_state.secret_dealer;
        case CheatId::NoTraffic:    return &g_state.no_traffic;
        case CheatId::ZeroCost:     return &g_state.zero_cost;
        case CheatId::Arcade:       return &g_state.arcade_powerups;
        case CheatId::Delivery:     return &g_state.delivery;
        case CheatId::BetaVer:      return &g_state.beta_ver;
        default:                    return nullptr;
    }
}

bool TryHandleCheatCode(const std::string& raw) {
    ResetCheatsOnSaveSwitch();
    CheatId id;
    if (!ParseCheatName(raw, &id)) return false;

    RecordCollectedBit(BitForCustomCheat(id));

    if (id == CheatId::Cash5000) {
        const bool ok = AddCash(5000);
        LOGI("[OK] cheats: AMSSRBLHGSHARK -> +5000 cash (%s)", ok ? "applied" : "no-profile");
        return true;
    }

    auto* flag = FlagForCheat(id);
    if (!flag) return false;
    const bool on = !flag->load(std::memory_order_relaxed);
    flag->store(on, std::memory_order_relaxed);
    if (on) {
        if (id == CheatId::NoTraffic) ApplyTrafficSettings();
        else if (id == CheatId::Arcade) ApplyArcadeSettings();
        else if (id == CheatId::Delivery) ApplyUnlockFlags();
    } else {
        if (id == CheatId::NoTraffic) RestoreTrafficSettings();
        else if (id == CheatId::Arcade) RestoreArcadeSettings();
        else if (id == CheatId::Delivery) SyncUnlockAllCitiesFlags();
    }
    LOGI("[OK] cheats: %s -> %s (session-only)", GetCheatCodeName(id), on ? "ON" : "OFF");
    return true;
}

template <typename Fn>
void RunWithZeroCost(X86Context& ctx, uint8_t* base, Fn orig_fn) {
    if (!g_state.zero_cost.load(std::memory_order_relaxed)) {
        orig_fn(ctx, base);
        return;
    }
    const bool outer = (g_zero_cost_depth == 0);
    ++g_zero_cost_depth;
    const uint32_t prof = outer ? GetProfilePtr() : 0u;
    uint32_t saved_cash = 0u;
    bool patched = false;
    if (outer && prof && safe_mem::CanAccess(prof + kProfileCashOffset, 4u)) {
        saved_cash = kernel::R32(prof + kProfileCashOffset);
        kernel::W32(prof + kProfileCashOffset, 99999999u);
        patched = true;
    }
    orig_fn(ctx, base);
    if (patched && safe_mem::CanAccess(prof + kProfileCashOffset, 4u)) {
        kernel::W32(prof + kProfileCashOffset, saved_cash);
    }
    --g_zero_cost_depth;
}

struct SimpleRowDef {
    CollectBit bit;
    app::rows::Kind kind;
    int row_id;
    const char* label;
};

constexpr SimpleRowDef kSimpleRowDefs[] = {
    {CollectBit::Cash5000, app::rows::Kind::Action, kRowCash5000, "+$5,000 Cash"},
    {CollectBit::CashPlus1, app::rows::Kind::Action, kRowCashPlus1, "+$1 Cash"},
    {CollectBit::CashMinus1, app::rows::Kind::Action, kRowCashMinus1, "-$1 Cash"},
    {CollectBit::FullThrottle, app::rows::Kind::Value, kRowFullThrottle, "NOS Auto Refill"},
    {CollectBit::SecretDealer, app::rows::Kind::Value, kRowSecretDealer, "Unlock REMIX Cars"},
    {CollectBit::NoTraffic, app::rows::Kind::Value, kRowNoTraffic, "No Traffic"},
    {CollectBit::ZeroCost, app::rows::Kind::Value, kRowZeroCost, "Free Shop"},
    {CollectBit::Arcade, app::rows::Kind::Value, kRowArcade, "Career Powerups"},
    {CollectBit::Delivery, app::rows::Kind::Value, kRowDelivery, "Unlock All Cities"},
    {CollectBit::BetaVer, app::rows::Kind::Value, kRowBetaVer, "Beta Features"},
    {CollectBit::Roadtrip, app::rows::Kind::Value, kRowRoadtrip, "Unlock All Cities & Events"},
    {CollectBit::NoDamage, app::rows::Kind::Value, kRowNoDamage, "No Damage"},
    {CollectBit::HyperAgro, app::rows::Kind::Value, kRowHyperAgro, "Hyper Agro Physics"},
};

struct GroupOptionDef {
    CollectBit bit;
    uint32_t hw_val;
    const char* single_label;
    const char* short_name;
};

constexpr GroupOptionDef kSpecialOptions[] = {
    {CollectBit::SpecialZone, 0u, "Force Use Zone", "Zone"},
    {CollectBit::SpecialAgro, 1u, "Force Use Agro", "Agro"},
    {CollectBit::SpecialRoar, 2u, "Force Use Roar", "Roar"},
};

constexpr GroupOptionDef kHeadOptions[] = {
    {CollectBit::HeadFire, kHeadFireHwVal, "Flaming Head", "Flaming"},
    {CollectBit::HeadSmiley, 0u, "Rider Head as Smiley", "Smiley"},
    {CollectBit::HeadPumpkin, 1u, "Rider Head as Pumpkin", "Pumpkin"},
    {CollectBit::HeadBunny, 2u, "Rider Head as Bunny", "Bunny"},
    {CollectBit::HeadSnowman, 3u, "Rider Head as Snowman", "Snowman"},
};

template <size_t N>
void AppendGroupRow(std::vector<app::rows::Row>& out, uint32_t mask, const GroupOptionDef (&opts)[N],
                    int single_row_id, int group_row_id, const char* group_label) {
    size_t collected = 0;
    const GroupOptionDef* first = nullptr;
    for (size_t i = 0; i < N; ++i) {
        if ((mask & BitMask(opts[i].bit)) != 0u) {
            if (!first) first = &opts[i];
            ++collected;
        }
    }
    if (collected == 0u) return;
    if (collected == 1u) {
        out.push_back({app::rows::Kind::Value, single_row_id, first->single_label});
    } else {
        out.push_back({app::rows::Kind::Value, group_row_id, group_label});
    }
}

template <size_t N>
std::string StepGroupValue(uint32_t addr, const GroupOptionDef (&opts)[N], uint32_t mask,
                           bool single_mode, int step, uint32_t fire_flag_addr = 0u) {
    struct Choice {
        uint32_t hw_val;
        const char* label;
    };
    Choice choices[N + 1u]{};
    size_t count = 0;
    choices[count++] = {0xFFFFFFFFu, "Off"};
    for (size_t i = 0; i < N; ++i) {
        if ((mask & BitMask(opts[i].bit)) != 0u) {
            choices[count++] = {opts[i].hw_val, single_mode ? "On" : opts[i].short_name};
        }
    }
    uint32_t cur = safe_mem::Read32(addr, 0xFFFFFFFFu);
    if (fire_flag_addr != 0u && cur == 0xFFFFFFFFu && safe_mem::Read8(fire_flag_addr, 0u) != 0u) {
        cur = kHeadFireHwVal;
    }
    int idx = 0;
    for (size_t i = 0; i < count; ++i) {
        if (choices[i].hw_val == cur) {
            idx = static_cast<int>(i);
            break;
        }
    }
    if (step != 0 && count > 1u) {
        const int n = static_cast<int>(count);
        idx = ((idx + step) % n + n) % n;
        const uint32_t next_val = choices[idx].hw_val;
        if (fire_flag_addr != 0u) {
            if (next_val == kHeadFireHwVal) {
                WriteByteFlag(fire_flag_addr, 1u);
                if (safe_mem::CanAccess(addr, 4u)) kernel::W32(addr, 0xFFFFFFFFu);
            } else {
                WriteByteFlag(fire_flag_addr, 0u);
                if (safe_mem::CanAccess(addr, 4u)) kernel::W32(addr, next_val);
            }
        } else if (safe_mem::CanAccess(addr, 4u)) {
            kernel::W32(addr, next_val);
        }
    }
    return choices[idx].label;
}

const char* StepByteToggle(uint32_t addr, int step) {
    bool on = safe_mem::Read8(addr, 0u) != 0u;
    if (step != 0) {
        on = !on;
        WriteByteFlag(addr, on ? 1u : 0u);
    }
    return on ? "On" : "Off";
}

const char* StepAtomicToggle(std::atomic<bool>& flag, int step) {
    bool on = flag.load(std::memory_order_relaxed);
    if (step != 0) {
        on = !on;
        flag.store(on, std::memory_order_relaxed);
    }
    return on ? "On" : "Off";
}

}  // namespace

bool IsCollectionRow(int row_id) {
    return row_id >= kRowIdBase && row_id < kRowIdEnd;
}

const app::rows::Row* CollectionRows(size_t* count) {
    static std::vector<app::rows::Row> s_rows;
    s_rows.clear();
    const uint32_t mask = EnsureCollectionLoaded();
    for (const auto& def : kSimpleRowDefs) {
        if ((mask & BitMask(def.bit)) != 0u) {
            s_rows.push_back({def.kind, def.row_id, def.label});
        }
    }
    AppendGroupRow(s_rows, mask, kSpecialOptions, kRowSpecialSingle, kRowSpecialGroup, "Special Mode");
    AppendGroupRow(s_rows, mask, kHeadOptions, kRowHeadSingle, kRowHeadGroup, "Rider Head");
    if (s_rows.empty()) {
        s_rows.push_back({app::rows::Kind::Action, kRowEmpty, "No Cheats Collected Yet"});
    }
    if (count) *count = s_rows.size();
    return s_rows.data();
}

std::string FormatCollectionRowValue(int row_id, int step) {
    const uint32_t mask = EnsureCollectionLoaded();
    switch (row_id) {
        case kRowEmpty:
            return "";
        case kRowCash5000:
            if (step != 0) AddCash(5000);
            return "";
        case kRowCashPlus1:
            if (step != 0) {
                const uint32_t prof = GetProfilePtr();
                if (prof && safe_mem::CanAccess(prof + kProfileCashOffset, 4u)) {
                    const uint32_t cur = kernel::R32(prof + kProfileCashOffset);
                    if (cur < 0x186A0u) kernel::W32(prof + kProfileCashOffset, cur + 1u);
                }
            }
            return "";
        case kRowCashMinus1:
            if (step != 0) {
                const uint32_t prof = GetProfilePtr();
                if (prof && safe_mem::CanAccess(prof + kProfileCashOffset, 4u)) {
                    const uint32_t cur = kernel::R32(prof + kProfileCashOffset);
                    if (cur > 0u) kernel::W32(prof + kProfileCashOffset, cur - 1u);
                }
            }
            return "";
        case kRowFullThrottle:
            return StepAtomicToggle(g_state.full_throttle, step);
        case kRowSecretDealer:
            return StepAtomicToggle(g_state.secret_dealer, step);
        case kRowNoTraffic: {
            const char* res = StepAtomicToggle(g_state.no_traffic, step);
            if (step != 0) {
                if (g_state.no_traffic.load(std::memory_order_relaxed)) ApplyTrafficSettings();
                else RestoreTrafficSettings();
            }
            return res;
        }
        case kRowZeroCost:
            return StepAtomicToggle(g_state.zero_cost, step);
        case kRowArcade: {
            const char* res = StepAtomicToggle(g_state.arcade_powerups, step);
            if (step != 0) {
                if (g_state.arcade_powerups.load(std::memory_order_relaxed)) ApplyArcadeSettings();
                else RestoreArcadeSettings();
            }
            return res;
        }
        case kRowDelivery: {
            const char* res = StepAtomicToggle(g_state.delivery, step);
            if (step != 0) SyncUnlockAllCitiesFlags();
            return res;
        }
        case kRowBetaVer: {
            const char* res = StepAtomicToggle(g_state.beta_ver, step);
            if (step != 0 && !g_state.beta_ver.load(std::memory_order_relaxed)) {
                DisableOnlineIfBetaOff();
            }
            return res;
        }
        case kRowRoadtrip: {
            bool on = g_state.native_roadtrip.load(std::memory_order_relaxed) ||
                      (safe_mem::Read8(kUnlockAllCitiesFlag1, 0u) != 0u &&
                       !g_state.delivery.load(std::memory_order_relaxed));
            if (step != 0) {
                on = !on;
                g_state.native_roadtrip.store(on, std::memory_order_relaxed);
                SyncUnlockAllCitiesFlags();
            }
            return on ? "On" : "Off";
        }
        case kRowNoDamage:
            return StepByteToggle(kNativeNoDamageAddr, step);
        case kRowHyperAgro:
            return StepByteToggle(kNativeHyperAgroAddr, step);
        case kRowSpecialSingle:
            return StepGroupValue(kNativeSpecialAddr, kSpecialOptions, mask, true, step);
        case kRowSpecialGroup:
            return StepGroupValue(kNativeSpecialAddr, kSpecialOptions, mask, false, step);
        case kRowHeadSingle:
            return StepGroupValue(kNativeHeadAddr, kHeadOptions, mask, true, step, kNativeFireHeadAddr);
        case kRowHeadGroup:
            return StepGroupValue(kNativeHeadAddr, kHeadOptions, mask, false, step, kNativeFireHeadAddr);
        default:
            return "";
    }
}

bool BetaFeaturesActive() {
    return g_state.beta_ver.load(std::memory_order_relaxed);
}

std::string ActiveSaveName() {
    // 1) Career profile save name at 0x0053F308 + 0x2E8 = 0x0053F5F0 (set by sub_0026BE70 on both New and Load Save).
    if (safe_mem::CanAccess(0x0053F5F0u, 16u)) {
        const std::string prof_name = TrimString(safe_mem::ReadSanitizedCString(0x0053F5F0u, 16));
        if (!prof_name.empty()) return prof_name;
    }
    // 2) Fallback: Save Manager active save name at [[0x004CB690] + 0x334B4].
    const std::string mgr_name = ReadGuestActiveSaveName();
    if (!mgr_name.empty()) return mgr_name;
    return {};
}

std::string EffectiveOnlineNickname() {
    const std::string& custom = game::Opt().online_nickname;
    if (!custom.empty() && custom != "Player") return custom;
    const std::string save_name = ActiveSaveName();
    if (!save_name.empty()) return save_name;
    return "Player";
}

uint64_t SteadyNowMs() {
    auto since = std::chrono::steady_clock::now().time_since_epoch();
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(since).count()) + 1u;
}

bool IsUnskippableMovieName(const std::string& raw_name) {
    if (raw_name.empty()) return false;
    const size_t slash = raw_name.find_last_of("\\/");
    std::string name = (slash == std::string::npos) ? raw_name : raw_name.substr(slash + 1u);
    for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return name.find("rockstar") != std::string::npos ||
           name.find("sdlogo") != std::string::npos ||
           name.find("sandiego") != std::string::npos ||
           name.find("legal") != std::string::npos ||
           name.find("esrb") != std::string::npos;
}

void UpdateTouchTelemetry() {
    auto& tel = game::Telemetry();

    const uint64_t now_ms = SteadyNowMs();
    const uint64_t last_fmv = tel.fmv_frame_ms.load(std::memory_order_relaxed);
    const bool fmv_recent = (last_fmv != 0u) && (now_ms >= last_fmv) && ((now_ms - last_fmv) < 220u);

    const uint32_t state_mgr = safe_mem::Read32(0x00557ED0u, 0u);
    const uint32_t app_state = state_mgr ? safe_mem::Read32(state_mgr + 0x04u, 0u) : 0u;

    // Live movie name directly from MC3D's MovieManager ([0x0053F2E4] + 0xE8) used by sub_0015ACB0
    // ("rockstar", "sdlogo", "mc3intro", story cutscenes, etc.).
    bool fmv_unskippable = tel.fmv_unskippable.load(std::memory_order_relaxed);
    if (app_state == 0x04u || fmv_recent) {
        const uint32_t movie_mgr = safe_mem::Read32(0x0053F2E4u, 0u);
        if (movie_mgr != 0u && safe_mem::CanAccess(movie_mgr + 0xE8u, 4u)) {
            const std::string live_movie = safe_mem::ReadSanitizedCString(movie_mgr + 0xE8u, 64u);
            if (!live_movie.empty()) {
                fmv_unskippable = IsUnskippableMovieName(live_movie);
                tel.fmv_unskippable.store(fmv_unskippable, std::memory_order_relaxed);
            }
        }
    }

    const uint32_t menu_mgr = safe_mem::Read32(0x0050F148u, 0u);
    const uint32_t menu_obj = menu_mgr ? safe_mem::Read32(menu_mgr + 0x0Cu, 0u) : 0u;
    const uint32_t menu_owner = menu_obj ? safe_mem::Read32(menu_obj + 0x0Cu, 0u) : 0u;
    const bool menu_visible = menu_owner && ((safe_mem::Read8(menu_owner + 0x44u, 0u) & 0x01u) != 0u);

    // Exact MC3D in-game Pause flags verified from sub_00154550 (PauseGame) & sub_001545C0 (ResumeGame):
    //   [state_mgr + 0x09] = sim paused, [0x0050F159] = global UI pause, [menu_mgr + 0x04] = mcUiManager paused
    const bool is_paused =
        (state_mgr != 0u && safe_mem::Read8(state_mgr + 0x09u, 0u) != 0u) ||
        (safe_mem::Read8(0x0050F159u, 0u) != 0u) ||
        (menu_mgr != 0u && safe_mem::Read8(menu_mgr + 0x04u, 0u) != 0u) ||
        menu_visible;

    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    const uint32_t player_car = car_mgr ? safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;

    // Live Full City Map state (NavSys sub_000B2F80 + [ [nav_mgr + 0x1F0] + 0x28 ] is_open flag)
    bool in_city_map = false;
    if ((app_state == 0x02u || app_state == 0x03u) &&
        game::cheats::g_full_map_open.load(std::memory_order_relaxed)) {
        const uint32_t fm = game::cheats::g_full_map_obj.load(std::memory_order_relaxed);
        const uint32_t nav_ui = fm ? safe_mem::Read32(fm + 0x1F0u, 0u) : 0u;
        if (nav_ui != 0u && safe_mem::Read8(nav_ui + 0x28u, 0u) != 0u) {
            in_city_map = true;
        } else {
            game::cheats::g_full_map_open.store(false, std::memory_order_relaxed);
        }
    } else if (app_state != 0x02u && app_state != 0x03u) {
        game::cheats::g_full_map_open.store(false, std::memory_order_relaxed);
    }

    // Verified from default.xbe jump table @ 0x0001FEDC:
    //   0x01 = Boot/Idle, 0x02/0x03 = In-Game Driving/Pause, 0x04 = FMV/Movie,
    //   0x05 = Garage/Showroom (0x0050F12C), 0x06/0x07 = Frontend / Main Menu / Title / Options
    UiContext ctx = UiContext::Loading;
    if (app_state == 0x04u || (fmv_recent && app_state <= 0x01u)) {
        ctx = fmv_unskippable ? UiContext::FmvUnskippable : UiContext::FmvSkippable;
    } else if (app_state == 0x05u) {
        ctx = UiContext::Garage;
    } else if (app_state == 0x06u || app_state == 0x07u) {
        ctx = UiContext::MainMenu;
    } else if (app_state == 0x02u || app_state == 0x03u) {
        if (is_paused || in_city_map) ctx = UiContext::MainMenu;
        else if (player_car != 0u) ctx = UiContext::Gameplay;
        else ctx = UiContext::Loading;
    } else {
        ctx = UiContext::Loading;
    }
    tel.ui_context.store(static_cast<uint8_t>(ctx), std::memory_order_relaxed);

    // Load/Save Profile screen detection (bg_savegame.swf: flash_bg_id == 4 or screen_id 0x28 / 0x29)
    const uint32_t screen_id = menu_owner ? safe_mem::Read32(menu_owner + 0xD8u, 0u) : 0u;
    const uint32_t parent_screen = menu_owner ? safe_mem::Read32(menu_owner + 0xE0u, 0u) : 0u;
    const uint32_t flash_root = safe_mem::Read32(0x0050F15Cu, 0u);
    const uint32_t flash_bg_id = flash_root ? safe_mem::Read32(flash_root + 0xFA8u, 0u) : 0u;
    const bool in_save_screen = (ctx == UiContext::MainMenu) && !in_city_map &&
                                (screen_id == 0x28u || screen_id == 0x29u || flash_bg_id == 4u);
    const bool pause_cam_allowed =
        (app_state == 0x02u || app_state == 0x03u) && is_paused && !in_city_map && !in_save_screen &&
        player_car != 0u && menu_owner != 0u &&
        (menu_mgr == 0u || safe_mem::Read8(menu_mgr + 0x04u, 0u) == 0u) &&
        ((parent_screen == 1u && screen_id != 0x0Cu) || screen_id == 0x25u || parent_screen == 0x25u);
    tel.in_save_screen.store(in_save_screen, std::memory_order_relaxed);
    tel.in_city_map.store(in_city_map, std::memory_order_relaxed);
    tel.in_game_pause.store(pause_cam_allowed, std::memory_order_relaxed);
    if (ctx != UiContext::Garage) {
        tel.in_garage_custom_color.store(false, std::memory_order_relaxed);
    }

    bool has_nos = false;
    bool turbo_ready = false;
    bool special_ready = false;
    bool special_full = false;
    int8_t special_type = -1;
    float speed_kmh = 0.0f;
    bool is_bike = false;
    bool race_intro = false;
    bool race_countdown = false;

    if (ctx == UiContext::Gameplay && player_car != 0u) {
        const uint32_t veh_p14 = safe_mem::Read32(player_car + 0x14u, 0u);
        const uint32_t veh_phys = veh_p14 ? safe_mem::Read32(veh_p14 + 0x08u, 0u) : 0u;
        if (veh_phys && safe_mem::CanAccess(veh_phys + 0xB0u, 4u)) {
            const uint32_t speed_bits = kernel::R32(veh_phys + 0xB0u);
            float speed_mps = 0.0f;
            std::memcpy(&speed_mps, &speed_bits, sizeof(speed_mps));
            if (std::isfinite(speed_mps)) {
                speed_kmh = std::fabs(speed_mps) * 3.6f;
            }
        }

        // Exact MC3D IsMotorcycle() check (sub_000FF200): [[[player_car + 0x14] + 0x4C] + 0x08] + 0x3808 == 2 wheels.
        // Works for 100% of Choppers and Sport Bikes across all game modes.
        const uint32_t veh_p4c = veh_p14 ? safe_mem::Read32(veh_p14 + 0x4Cu, 0u) : 0u;
        const uint32_t veh_p08 = veh_p4c ? safe_mem::Read32(veh_p4c + 0x08u, 0u) : 0u;
        is_bike = (veh_p08 != 0u) && (safe_mem::Read32(veh_p08 + 0x3808u, 0u) == 2u);

        // Exact MC3D race start intro & 3-2-1 countdown detection verified from sub_002C4A10 & sub_001C20E0:
        // race_timer = [0x00557EEC]; [race_timer + 0x04]:
        //   - 2 = pre-race cinematic camera preview (skippable via B)
        //   - 4 = 3-2-1 staging countdown (flips to 5 on the exact GO! frame)
        const uint32_t race_timer = safe_mem::Read32(0x00557EECu, 0u);
        const uint32_t race_state = race_timer ? safe_mem::Read32(race_timer + 0x04u, 0u) : 0u;
        race_intro = (race_timer != 0u && race_state == 0x02u);
        if (race_timer != 0u && race_state == 0x04u &&
            safe_mem::Read8(race_timer + 0x24u, 0u) != 0u) {
            float t_sec = 0.0f;
            if (safe_mem::CanAccess(race_timer + 0x0Cu, 4u)) {
                const uint32_t tbits = kernel::R32(race_timer + 0x0Cu);
                std::memcpy(&t_sec, &tbits, sizeof(t_sec));
            }
            race_countdown = std::isfinite(t_sec) && (t_sec < -0.02f) && (t_sec >= -10.0f) && (speed_kmh < 8.0f);
        }

        // NOS: only show when player has purchased nitrous on this vehicle (max_nos > 0).
        const uint32_t nitro = veh_phys ? safe_mem::Read32(veh_phys + 0x180u, 0u) : 0u;
        if (nitro && safe_mem::CanAccess(nitro + 0x0Eu, 2u)) {
            const int16_t max_nos = static_cast<int16_t>(kernel::R16(nitro + 0x0Eu));
            has_nos = (max_nos > 0);
        }

        // Slipstream Turbo: only show when filled from slipstream (ready && speed >= 10 km/h, never during burnout).
        const uint32_t turbo = veh_phys ? safe_mem::Read32(veh_phys + 0x184u, 0u) : 0u;
        if (turbo && safe_mem::CanAccess(turbo + 0x24u, 8u)) {
            const uint32_t fill_bits = kernel::R32(turbo + 0x24u);
            float fill = 0.0f;
            std::memcpy(&fill, &fill_bits, sizeof(fill));
            const uint8_t firing = safe_mem::Read8(turbo + 0x28u, 0u);
            const uint8_t avail = safe_mem::Read8(turbo + 0x29u, 0u);
            turbo_ready = (avail != 0u) && (firing == 0u) && std::isfinite(fill) && (fill >= 0.99f) && (speed_kmh >= 10.0f);
        }

        // Special Ability (0 = Zone, 1 = Agro, 2 = Roar): always show whenever the car has an
        // ability unlocked/equipped (just like NOS with max_nos > 0); keep special_full for full-charge highlight.
        if (safe_mem::CanAccess(player_car + 0xD4u, 0x28u)) {
            const int32_t stype = static_cast<int32_t>(kernel::R32(player_car + 0xF8u));
            const int32_t sstate = static_cast<int32_t>(kernel::R32(player_car + 0xF4u));
            const uint32_t sfill_bits = kernel::R32(player_car + 0xD4u);
            float sfill = 0.0f;
            std::memcpy(&sfill, &sfill_bits, sizeof(sfill));
            if (stype >= 0 && stype <= 2) {
                special_type = static_cast<int8_t>(stype);
                special_ready = true;
                special_full = (sstate != 3) && std::isfinite(sfill) && (sfill >= 0.99f);
            }
        }

        // Arcade / Multiplayer Powerup (Pulse, Disruptor, Shield, Freeze, etc.):
        // Exact MC3D HasPowerupReady() check (sub_00100F30 on [veh_p14 + 0x44]):
        //   [powerup + 0x3C] < 0x10 (0x10 = none), [powerup + 0x78] == 0, [powerup + 0x80] == 0.
        // Uses the same MC3D IN_ZONE (0x23) action as the Special button (sub_002C8DC0).
        const uint32_t powerup = veh_p14 ? safe_mem::Read32(veh_p14 + 0x44u, 0u) : 0u;
        if (powerup != 0u && safe_mem::CanAccess(powerup + 0x3Cu, 0x48u)) {
            const uint32_t held_id = safe_mem::Read32(powerup + 0x3Cu, 0x10u);
            const uint32_t active1 = safe_mem::Read32(powerup + 0x78u, 0u);
            const uint32_t active2 = safe_mem::Read32(powerup + 0x80u, 0u);
            if (held_id < 0x10u && active1 == 0u && active2 == 0u) {
                special_ready = true;
                special_full = true;
                special_type = -1;  // Show generic Special icon while a pickup powerup is armed
            }
        }
    }

    tel.has_nos.store(has_nos, std::memory_order_relaxed);
    tel.turbo_ready.store(turbo_ready, std::memory_order_relaxed);
    tel.special_ready.store(special_ready, std::memory_order_relaxed);
    tel.special_full.store(special_full, std::memory_order_relaxed);
    tel.special_type.store(special_type, std::memory_order_relaxed);
    tel.speed_kmh.store(speed_kmh, std::memory_order_relaxed);
    tel.is_bike.store(is_bike, std::memory_order_relaxed);
    tel.race_intro.store(race_intro, std::memory_order_relaxed);
    tel.race_countdown.store(race_countdown, std::memory_order_relaxed);
    static uint64_t s_gameplay_enter_ms = 0u;
    if (ctx != UiContext::Gameplay || race_intro || race_countdown) {
        s_gameplay_enter_ms = 0u;
        g_flash_challenge_ms.store(0u, std::memory_order_relaxed);
    } else if (s_gameplay_enter_ms == 0u) {
        s_gameplay_enter_ms = now_ms;
    }
    const bool cruise_settled = (s_gameplay_enter_ms != 0u) && (now_ms >= s_gameplay_enter_ms + 2500u);
    const uint64_t last_flash_ms = g_flash_challenge_ms.load(std::memory_order_relaxed);
    const bool flash_challenge_ready = cruise_settled &&
                                       (last_flash_ms != 0u) && (now_ms >= last_flash_ms) &&
                                       ((now_ms - last_flash_ms) < 250u);
    tel.flash_challenge_ready.store(flash_challenge_ready, std::memory_order_relaxed);

    // Sync active in-game Controller Configuration / Custom Remap table so remapped controls
    // automatically mirror onto touch buttons (sub_002693D0 -> [profile_mgr + 0x114 + 0x18], table @ 0x00558848).
    const uint32_t profile_mgr = safe_mem::Read32(0x0053F2E0u, 0u);
    if (profile_mgr != 0u) {
        const uint32_t config_idx = safe_mem::Read32(profile_mgr + 0x12Cu, 0xFFFFFFFFu);
        if (config_idx < 16u) {
            const uint32_t cfg_base = 0x00558848u + config_idx * 0x140u;
            static constexpr uint32_t kMc3dActionId[static_cast<size_t>(GameAction::Count)] = {
                0x00u,  // SteerAxis
                0x02u,  // Gas
                0x03u,  // Brake
                0x07u,  // Handbrake
                0x08u,  // WeightTransfer (WEIGHT_XFER)
                0x09u,  // Nitro
                0x0Au,  // LookBack
                0x0Bu,  // Camera (CAM_UP)
                0x0Du,  // Map
                0x10u,  // FlashLights (HEADLIGHTS)
                0x12u,  // Pause
                0x14u,  // RadioNext (MUSIC_UP)
                0x15u,  // RadioPrev (MUSIC_DOWN)
                0x23u,  // Special (IN_ZONE)
            };
            for (size_t i = 0; i < static_cast<size_t>(GameAction::Count); ++i) {
                uint32_t aid = kMc3dActionId[i];
                uint32_t dev = safe_mem::Read32(cfg_base + aid * 8u, 0u);
                uint32_t key = safe_mem::Read32(cfg_base + aid * 8u + 4u, 0u);
                if (i == static_cast<size_t>(GameAction::Gas) && (dev == 0u || config_idx == 9u)) {
                    const uint32_t alt_dev = safe_mem::Read32(cfg_base + 0x04u * 8u, 0u);
                    const uint32_t alt_key = safe_mem::Read32(cfg_base + 0x04u * 8u + 4u, 0u);
                    if (alt_dev != 0u) {
                        dev = alt_dev;
                        key = alt_key;
                    }
                }
                tel.bindings[i].dev.store(dev, std::memory_order_relaxed);
                tel.bindings[i].key.store(key, std::memory_order_relaxed);
            }
        }
    }
}

struct HijackedRemoteCar {
    uint32_t player_id = 0u;
    uint32_t slot_idx = 0u;
    uint32_t veh_car_va = 0u;
    uint32_t veh_mat_va = 0u;
    float smoothed_mat34[12]{};
    bool initialized = false;
};

std::mutex g_remote_cars_mu;
std::unordered_map<uint32_t, HijackedRemoteCar> g_peer_cars;       // player_id -> hijacked roaming car
std::unordered_map<uint32_t, uint32_t> g_veh_car_to_peer;          // veh_car_va -> player_id

void ReadMat34(uint32_t veh_mat_va, float out[12]) {
    for (uint32_t i = 0; i < 12u; ++i) {
        const uint32_t bits = safe_mem::Read32(veh_mat_va + 0x10u + i * 4u, 0u);
        std::memcpy(&out[i], &bits, sizeof(float));
    }
}

void WriteMat34(uint32_t veh_mat_va, const float in[12]) {
    if (!veh_mat_va || !safe_mem::CanAccess(veh_mat_va + 0x10u, 48u)) return;
    for (uint32_t i = 0; i < 12u; ++i) {
        uint32_t bits = 0u;
        std::memcpy(&bits, &in[i], sizeof(float));
        kernel::W32(veh_mat_va + 0x10u + i * 4u, bits);
    }
}

void OrthonormalizeBasis(float m[12]) {
    // Re-orthonormalize rows a (0..2), b (3..5), c (6..8) after linear interpolation
    auto norm3 = [](float* v, float fx, float fy, float fz) {
        const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (l > 1e-4f && std::isfinite(l)) {
            v[0] /= l; v[1] /= l; v[2] /= l;
        } else {
            v[0] = fx; v[1] = fy; v[2] = fz;
        }
    };
    norm3(&m[6], 0.0f, 0.0f, 1.0f);
    norm3(&m[3], 0.0f, 1.0f, 0.0f);
    // a = b x c
    m[0] = m[4] * m[8] - m[5] * m[7];
    m[1] = m[5] * m[6] - m[3] * m[8];
    m[2] = m[3] * m[7] - m[4] * m[6];
    norm3(&m[0], 1.0f, 0.0f, 0.0f);
    // b = c x a
    m[3] = m[7] * m[2] - m[8] * m[1];
    m[4] = m[8] * m[0] - m[6] * m[2];
    m[5] = m[6] * m[1] - m[7] * m[0];
    norm3(&m[3], 0.0f, 1.0f, 0.0f);
}

void ClearRemoteCarBindings() {
    std::lock_guard<std::mutex> lock(g_remote_cars_mu);
    g_peer_cars.clear();
    g_veh_car_to_peer.clear();
}

void SyncRemoteCarsToRoamingPool(bool in_career_cruise) {
    if (!in_career_cruise) {
        ClearRemoteCarBindings();
        return;
    }

    static thread_local std::vector<online::RemoteVehicleState> s_peers;
    online::CollectRemoteVehicles(s_peers);
    if (s_peers.empty()) {
        ClearRemoteCarBindings();
        return;
    }

    const uint32_t roam_mgr = safe_mem::Read32(0x00534074u, 0u);
    const int32_t roam_count_raw = roam_mgr ? static_cast<int32_t>(safe_mem::Read32(roam_mgr, 0u)) : 0;
    const uint32_t roam_entries = roam_mgr ? safe_mem::Read32(roam_mgr + 0x08u, 0u) : 0u;
    if (!roam_mgr || roam_count_raw <= 0 || !roam_entries) {
        ClearRemoteCarBindings();
        return;
    }
    const uint32_t roam_count = std::min<uint32_t>(static_cast<uint32_t>(roam_count_raw), 16u);

    std::lock_guard<std::mutex> lock(g_remote_cars_mu);

    // Release slots whose remote peer is no longer present
    for (auto it = g_peer_cars.begin(); it != g_peer_cars.end();) {
        bool still_here = false;
        for (const auto& p : s_peers) {
            if (p.player_id == it->first) {
                still_here = true;
                break;
            }
        }
        if (!still_here) {
            online::LogNet("INFO", "PHASE2", "Released roaming slot #%u from peer #%u",
                           it->second.slot_idx, it->first);
            g_veh_car_to_peer.erase(it->second.veh_car_va);
            it = g_peer_cars.erase(it);
        } else {
            ++it;
        }
    }

    // Bind & smoothly drive each active remote player using an available roaming racer car
    for (const auto& peer : s_peers) {
        auto it = g_peer_cars.find(peer.player_id);
        if (it == g_peer_cars.end()) {
            // Pick first valid roaming slot not already bound to another remote player
            for (uint32_t slot = 0; slot < roam_count; ++slot) {
                bool used = false;
                for (const auto& [other_pid, hc] : g_peer_cars) {
                    if (hc.slot_idx == slot) {
                        used = true;
                        break;
                    }
                }
                if (used) continue;

                const uint32_t entry = roam_entries + slot * 0x43Cu;
                const uint32_t veh_car = safe_mem::Read32(entry + 0x20u, 0u);
                const uint32_t veh_mat = veh_car ? safe_mem::Read32(veh_car + 0x1Cu, 0u) : 0u;
                if (!veh_car || !veh_mat || !safe_mem::CanAccess(veh_mat + 0x10u, 48u)) continue;

                HijackedRemoteCar hc{};
                hc.player_id = peer.player_id;
                hc.slot_idx = slot;
                hc.veh_car_va = veh_car;
                hc.veh_mat_va = veh_mat;
                std::memcpy(hc.smoothed_mat34, peer.mat34, sizeof(hc.smoothed_mat34));
                hc.initialized = true;

                auto [ins_it, ok] = g_peer_cars.emplace(peer.player_id, hc);
                g_veh_car_to_peer[veh_car] = peer.player_id;
                it = ins_it;
                online::LogNet("INFO", "PHASE2",
                               "Bound remote peer #%u -> roaming slot #%u (veh_car=0x%08X veh_mat=0x%08X pos=(%.1f,%.1f,%.1f))",
                               peer.player_id, slot, veh_car, veh_mat,
                               peer.mat34[9], peer.mat34[10], peer.mat34[11]);
                break;
            }
        }

        if (it == g_peer_cars.end()) continue;
        HijackedRemoteCar& hc = it->second;

        // Refresh pointers in case MC3 recycled the slot
        const uint32_t entry = roam_entries + hc.slot_idx * 0x43Cu;
        const uint32_t veh_car = safe_mem::Read32(entry + 0x20u, 0u);
        const uint32_t veh_mat = veh_car ? safe_mem::Read32(veh_car + 0x1Cu, 0u) : 0u;
        if (!veh_car || !veh_mat || !safe_mem::CanAccess(veh_mat + 0x10u, 48u)) continue;
        if (veh_car != hc.veh_car_va) {
            g_veh_car_to_peer.erase(hc.veh_car_va);
            hc.veh_car_va = veh_car;
            g_veh_car_to_peer[veh_car] = peer.player_id;
        }
        hc.veh_mat_va = veh_mat;

        const float dx = peer.mat34[9] - hc.smoothed_mat34[9];
        const float dy = peer.mat34[10] - hc.smoothed_mat34[10];
        const float dz = peer.mat34[11] - hc.smoothed_mat34[11];
        const float dist_sq = dx * dx + dy * dy + dz * dz;
        if (!hc.initialized || dist_sq > 625.0f) {  // > 25m -> snap cleanly
            std::memcpy(hc.smoothed_mat34, peer.mat34, sizeof(hc.smoothed_mat34));
            hc.initialized = true;
        } else {
            constexpr float kAlpha = 0.28f;
            for (int k = 0; k < 12; ++k) {
                hc.smoothed_mat34[k] += (peer.mat34[k] - hc.smoothed_mat34[k]) * kAlpha;
            }
            OrthonormalizeBasis(hc.smoothed_mat34);
        }

        WriteMat34(hc.veh_mat_va, hc.smoothed_mat34);

        // Keep roaming car marked visible/active
        const uint32_t veh_ai = safe_mem::Read32(veh_car + 0x0Cu, 0u);
        if (veh_ai && safe_mem::CanAccess(veh_ai + 0x12Du, 1u)) {
            WriteByteFlag(veh_ai + 0x12Du, 1u);
        }
    }
}

void ReapplyHijackedCarPostUpdate(uint32_t veh_car_va) {
    if (!veh_car_va || !game::Opt().online_mode) return;
    uint32_t mat_va = 0u;
    float mat[12]{};
    {
        std::lock_guard<std::mutex> lock(g_remote_cars_mu);
        auto map_it = g_veh_car_to_peer.find(veh_car_va);
        if (map_it == g_veh_car_to_peer.end()) return;
        auto car_it = g_peer_cars.find(map_it->second);
        if (car_it == g_peer_cars.end() || !car_it->second.initialized) return;
        mat_va = car_it->second.veh_mat_va;
        std::memcpy(mat, car_it->second.smoothed_mat34, sizeof(mat));
    }
    WriteMat34(mat_va, mat);
}

void TickOnlineCruise() {
    if (!BetaFeaturesActive()) {
        DisableOnlineIfBetaOff();
        ClearRemoteCarBindings();
        return;
    }
    if (!game::Opt().online_mode) {
        ClearRemoteCarBindings();
        return;
    }

    // Keep default username synced when the active savefile name loads or switches.
    static std::string s_last_effective_nick;
    const std::string eff_nick = EffectiveOnlineNickname();
    if (eff_nick != s_last_effective_nick) {
        s_last_effective_nick = eff_nick;
        const game::Options& o = game::Opt();
        online::SyncConfig(true, o.online_server, eff_nick, o.online_room);
    }

    const bool in_career = (safe_mem::Read32(kGameStateAddr, 0u) == 2u);
    const bool in_gameplay =
        (static_cast<game::UiContext>(game::Telemetry().ui_context.load(std::memory_order_relaxed)) ==
         game::UiContext::Gameplay) &&
        !game::Telemetry().in_city_map.load(std::memory_order_relaxed) &&
        !game::Telemetry().in_game_pause.load(std::memory_order_relaxed);

    const uint32_t race_timer = safe_mem::Read32(0x00557EECu, 0u);
    const uint32_t race_state = race_timer ? safe_mem::Read32(race_timer + 0x04u, 0u) : 0u;
    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    const uint32_t player_car = car_mgr ? safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    const uint32_t veh_p14 = player_car ? safe_mem::Read32(player_car + 0x14u, 0u) : 0u;
    const uint32_t veh_phys = veh_p14 ? safe_mem::Read32(veh_p14 + 0x08u, 0u) : 0u;
    const uint32_t veh_mat = veh_p14 ? safe_mem::Read32(veh_p14 + 0x1Cu, 0u) : 0u;

    const bool not_in_race = (veh_phys != 0u) &&
                             ((safe_mem::Read8(veh_phys + 0x15Cu, 0u) & 0x02u) == 0u) &&
                             (race_state != 2u) && (race_state != 4u) && (race_state < 7u);

    const uint32_t rs = safe_mem::Read32(kRaceSettingsPtrAddr, 0u);
    const uint32_t city_id = rs ? safe_mem::Read32(rs, 0u) : 0u;

    bool has_car = false;
    float mat34[12]{};
    float yaw = 0.0f;
    if (veh_mat != 0u && safe_mem::CanAccess(veh_mat + 0x10u, 48u)) {
        ReadMat34(veh_mat, mat34);
        const float px = mat34[9];
        const float py = mat34[10];
        const float pz = mat34[11];
        const float fx = -mat34[6];
        const float fz = -mat34[8];
        if (std::isfinite(px) && std::isfinite(py) && std::isfinite(pz)) {
            has_car = true;
            if (std::isfinite(fx) && std::isfinite(fz) && (fx * fx + fz * fz) > 1e-4f) {
                yaw = std::atan2(fx, fz);
            }
        }
    }

    const bool in_career_cruise = in_career && in_gameplay && not_in_race && has_car;
    const float speed_mps = game::Telemetry().speed_kmh.load(std::memory_order_relaxed) / 3.6f;
    online::TickCruise(in_career_cruise, city_id, has_car, mat34, yaw, speed_mps);
    SyncRemoteCarsToRoamingPool(in_career_cruise);
}

void OnFrameTick() {
    UpdateTouchTelemetry();
    ResetCheatsOnSaveSwitch();
    ApplyUnlockFlags();
    ApplyTrafficSettings();
    ApplyArcadeSettings();
    ApplyFullThrottleNos();
    TickOnlineCruise();
}

}  // namespace game::cheats

namespace game {

void UpdateTouchTelemetry() {
    cheats::UpdateTouchTelemetry();
}

void NotifyFmvOpen(const char* raw_name) {
    auto& tel = Telemetry();
    const std::string name = raw_name ? raw_name : "";
    const bool unskippable = cheats::IsUnskippableMovieName(name);
    tel.fmv_unskippable.store(unskippable, std::memory_order_relaxed);
    tel.fmv_frame_ms.store(cheats::SteadyNowMs(), std::memory_order_relaxed);
    cheats::UpdateTouchTelemetry();
    LOGI("[OK] fmv: opened '%s' (%s)", name.c_str(), unskippable ? "unskippable-hide-all" : "skippable-hold-start");
}

void NotifyFmvFrame() {
    Telemetry().fmv_frame_ms.store(cheats::SteadyNowMs(), std::memory_order_relaxed);
    cheats::UpdateTouchTelemetry();
}

}  // namespace game

// Roaming vehicle update hook (__thiscall void sub_000FF320() [ret 0]):
// Re-apply interpolated Matrix34 right after vehCar::Update on any roaming slot hijacked by an online player.
X86_FUNC(sub_000FF320) {
    const uint32_t veh_car_va = ctx.ecx;
    __imp__sub_000FF320(ctx, base);
    game::cheats::ReapplyHijackedCarPostUpdate(veh_car_va);
}

// Active savegame name setter: __thiscall void sub_000197C0(const char* name) [ret 0x04].
// Reset session cheats cleanly whenever switching or unloading saves.
X86_FUNC(sub_000197C0) {
    __imp__sub_000197C0(ctx, base);
    game::cheats::ResetCheatsOnSaveSwitch();
}

// Cheat code input dispatcher: __stdcall int sub_001923B0(const char* input) [ret 0x04].
X86_FUNC(sub_001923B0) {
    const uint32_t input_va = X86_MEM32(ctx.esp + 4u);
    std::string input;
    if (input_va) {
        input = game::safe_mem::ReadSanitizedCString(input_va, 64);
        if (!input.empty() && game::cheats::TryHandleCheatCode(input)) {
            ctx.eax = 0xFFFFFFFFu;
            ctx.esp += 8u;
            return;
        }
    }
    __imp__sub_001923B0(ctx, base);
    if (ctx.eax == 0xFFFFFFFFu && !input.empty()) {
        game::cheats::CollectBit bit{};
        if (game::cheats::ParseNativeCheatCode(input, &bit)) {
            game::cheats::RecordCollectedBit(bit);
            if (bit == game::cheats::CollectBit::Roadtrip) {
                game::cheats::g_state.native_roadtrip.store(true, std::memory_order_relaxed);
            } else if (bit == game::cheats::CollectBit::HeadFire) {
                if (game::safe_mem::CanAccess(game::cheats::kNativeHeadAddr, 4u)) {
                    kernel::W32(game::cheats::kNativeHeadAddr, 0xFFFFFFFFu);
                }
            } else if (bit == game::cheats::CollectBit::HeadSmiley ||
                       bit == game::cheats::CollectBit::HeadPumpkin ||
                       bit == game::cheats::CollectBit::HeadBunny ||
                       bit == game::cheats::CollectBit::HeadSnowman) {
                game::cheats::WriteByteFlag(game::cheats::kNativeFireHeadAddr, 0u);
            }
        }
    }
}

// UI button-to-event lookup: __stdcall uint32_t sub_00206400(uint32_t btn_idx) [ret 0x04].
// Button indices: 1=B (0xC0000BB9), 3=Back (0xC0000BCD), 7=DPadRight (0xC0000BBD), 9=X (0xC0000BEB).
// While typing in uiKeyboard (Cheat Codes or Name Entry), pressing Back/B deletes text via X
// (0xC0000BEB) until empty, and only triggers Back after release + brief cooldown on an empty field.
X86_FUNC(sub_00206400) {
    const uint32_t btn_idx = game::safe_mem::Read32(ctx.esp + 4u, 0xFFFFFFFFu);
    if (btn_idx == 1u || btn_idx == 3u) {
        const size_t slot = (btn_idx == 1u) ? 0u : 1u;
        bool has_text = false;
        if (game::cheats::FindActiveKeyboardVa(&has_text) != 0u) {
            const uint64_t now_ms = game::cheats::SteadyNowMs();
            if (has_text) {
                game::cheats::g_back_delete_hold[slot].store(true, std::memory_order_relaxed);
                game::cheats::g_back_delete_cooldown_ms.store(now_ms + 350ull, std::memory_order_relaxed);
                game::cheats::t_back_forced_backspace = true;
                ctx.eax = 0xC0000BEBu;
                ctx.esp += 8u;
                return;
            }
            if (game::cheats::g_back_delete_hold[slot].load(std::memory_order_relaxed) ||
                now_ms < game::cheats::g_back_delete_cooldown_ms.load(std::memory_order_relaxed)) {
                ctx.eax = 0u;
                ctx.esp += 8u;
                return;
            }
        }
    } else if (btn_idx == 9u) {
        game::cheats::t_back_forced_backspace = false;
    }
    __imp__sub_00206400(ctx, base);
}

// UI input poller: __thiscall void sub_002071C0() [ret 0].
// Clears the Back-delete hold latch only once an active uiInput sees B (0xC5) or Back (0xC7) released.
X86_FUNC(sub_002071C0) {
    const uint32_t ui_input_va = ctx.ecx;
    __imp__sub_002071C0(ctx, base);
    game::cheats::t_back_forced_backspace = false;
    if (game::cheats::FindActiveKeyboardVa(nullptr) == 0u) {
        game::cheats::g_back_delete_hold[0].store(false, std::memory_order_relaxed);
        game::cheats::g_back_delete_hold[1].store(false, std::memory_order_relaxed);
        game::cheats::g_back_delete_cooldown_ms.store(0ull, std::memory_order_relaxed);
    } else if (ui_input_va != 0u && game::safe_mem::CanAccess(ui_input_va + 0xD0u, 1u) &&
               (game::safe_mem::Read8(ui_input_va + 0x44u, 0u) & 0x01u) != 0u) {
        if (game::safe_mem::Read8(ui_input_va + 0xC4u + 1u, 0u) == 0u) {
            game::cheats::g_back_delete_hold[0].store(false, std::memory_order_relaxed);
        }
        if (game::safe_mem::Read8(ui_input_va + 0xC4u + 3u, 0u) == 0u) {
            game::cheats::g_back_delete_hold[1].store(false, std::memory_order_relaxed);
        }
    }
}

// uiKeyboard::OnMessage: __thiscall void sub_00350120(arg0, msgId, arg2) [ret 0x0C].
// Ensure Back->X backspace still runs even if cursor was moved onto the side action column ([kbd+0x4D]!=0).
X86_FUNC(sub_00350120) {
    const uint32_t kbd = ctx.ecx;
    const uint32_t msg_id = game::safe_mem::Read32(ctx.esp + 8u, 0u);
    if (game::cheats::t_back_forced_backspace && msg_id == 0xC0000BEBu &&
        kbd != 0u && game::safe_mem::CanAccess(kbd + 0x5Cu, 1u)) {
        const uint8_t side_before = X86_MEM8(kbd + 0x4Du);
        const uint8_t key_before = X86_MEM8(kbd + 0x5Bu);
        if (side_before != 0u) {
            X86_MEM8(kbd + 0x4Du) = 0u;
            __imp__sub_00350120(ctx, base);
            if (X86_MEM8(kbd + 0x5Bu) == key_before) {
                X86_MEM8(kbd + 0x4Du) = side_before;
            }
            return;
        }
    }
    __imp__sub_00350120(ctx, base);
}

// Unlock check: __thiscall bool sub_00292CD0(uint32_t type, uint32_t id, uint32_t def) [ret 0x0C].
X86_FUNC(sub_00292CD0) {
    const uint32_t type = X86_MEM32(ctx.esp + 4u);
    const uint32_t id = X86_MEM32(ctx.esp + 8u);
    if (type == 5u && game::cheats::g_state.delivery.load(std::memory_order_relaxed)) {
        ctx.eax = (ctx.eax & 0xFFFFFF00u) | 1u;
        ctx.esp += 16u;
        return;
    }
    // SECRETDEALER: only unlock locked REMIX (SpecialEdition) cars, never regular locked cars.
    if ((type == 1u || type == 2u) &&
        game::cheats::g_state.secret_dealer.load(std::memory_order_relaxed) &&
        game::cheats::IsSpecialEditionVehicle(id)) {
        ctx.eax = (ctx.eax & 0xFFFFFF00u) | 1u;
        ctx.esp += 16u;
        return;
    }
    __imp__sub_00292CD0(ctx, base);
}

// Showroom vehicle filter: __thiscall bool sub_00153510(car_entry, filter, allow_special_edition) [ret 0x0C].
// In stock Showroom, allow_special_edition == 0 hides SpecialEdition (REMIX) cars so they can't be bought.
X86_FUNC(sub_00153510) {
    if (game::cheats::g_state.secret_dealer.load(std::memory_order_relaxed)) {
        X86_MEM32(ctx.esp + 0x0Cu) = 1u;
    }
    __imp__sub_00153510(ctx, base);
}

// Race settings sync before race load.
X86_FUNC(sub_00269220) {
    __imp__sub_00269220(ctx, base);
    game::cheats::ApplyTrafficSettings();
    game::cheats::ApplyArcadeSettings();
}

// Race initialization (spawns HUD, powerup pickups, traffic for both Career and Arcade).
X86_FUNC(sub_00029337) {
    game::cheats::ApplyTrafficSettings();
    if (game::cheats::g_state.arcade_powerups.load(std::memory_order_relaxed)) {
        game::cheats::ApplyArcadeSettings();
        game::cheats::g_state.powerup_hud_loaded_by_cheat = true;
    }
    __imp__sub_00029337(ctx, base);
}

// Guard sub_00327830 against double-loading powerup assets into the fixed Xbox heap.
X86_FUNC(sub_00327830) {
    if (game::safe_mem::Read8(0x00563730u, 0u) != 0u) {
        ctx.esp += 4u;
        return;
    }
    __imp__sub_00327830(ctx, base);
}

// Race unload: stock sub_00029690 only calls sub_00327A20 (unload powerup models/textures)
// when [0x0053F2D4] == 1 (Arcade). Unload in Career too so the fixed Xbox heap doesn't overrun.
X86_FUNC(sub_00029690) {
    if (game::cheats::g_state.powerup_hud_loaded_by_cheat) {
        const uint32_t rs = game::safe_mem::Read32(game::cheats::kRaceSettingsPtrAddr, 0u);
        if (rs && game::safe_mem::CanAccess(rs + 0x1Cu, 4u)) {
            kernel::W32(rs + 0x1Cu, 1u);
        }
        game::cheats::g_state.powerup_hud_loaded_by_cheat = false;
    }
    __imp__sub_00029690(ctx, base);
    if (game::safe_mem::Read8(0x00563730u, 0u) != 0u) {
        const uint32_t orig_esp = ctx.esp;
        const uint32_t orig_eax = ctx.eax;
        const uint32_t orig_ecx = ctx.ecx;
        const uint32_t orig_edx = ctx.edx;
        X86_PUSH32(0x000296CFu);
        sub_00327A20(ctx, base);
        ctx.esp = orig_esp;
        ctx.eax = orig_eax;
        ctx.ecx = orig_ecx;
        ctx.edx = orig_edx;
        LOGI("[OK] cheats: unloaded Career powerup assets via sub_00327A20");
    }
    if (!game::cheats::g_state.arcade_powerups.load(std::memory_order_relaxed)) {
        game::cheats::RestoreArcadeSettings();
    }
}

// Race file loader: __thiscall bool sub_001D4F20(a1, a2) [ret 0x08].
// After checkpoints are loaded, spawn Paint-style randomized powerup pickups if ARCADE is active.
X86_FUNC(sub_001D4F20) {
    const uint32_t race_mgr = ctx.ecx;
    __imp__sub_001D4F20(ctx, base);
    if ((ctx.eax & 0xFFu) != 0u) {
        game::cheats::SpawnRandomArcadePowerupsForRaceMgr(ctx, base, race_mgr);
    }
}

// Guard powerup pickup handler against NULL component, NULL vehicle, or NULL powerup slot (13/14).
// Signature: __thiscall bool sub_001015E0(uint32_t type, uint32_t flag, uint32_t pos_ptr) [ret 0x0C].
X86_FUNC(sub_001015E0) {
    const uint32_t comp = ctx.ecx;
    const uint32_t ptype = X86_MEM32(ctx.esp + 4u);
    if (!comp || !game::safe_mem::CanAccess(comp + 0x04u, 0x80u) ||
        game::safe_mem::Read32(comp + 0x04u, 0u) == 0u) {
        ctx.eax &= 0xFFFFFF00u;
        ctx.esp += 16u;
        return;
    }
    if (ptype != 0u && !game::cheats::IsValidPowerupType(ptype)) {
        ctx.eax &= 0xFFFFFF00u;
        ctx.esp += 16u;
        return;
    }
    __imp__sub_001015E0(ctx, base);
}

// Sanitize respawned random powerup types so pickups never roll NULL slots (13/14).
// Signature: __thiscall void sub_00329060(uint32_t rand_seed) [ret 0x04].
X86_FUNC(sub_00329060) {
    const uint32_t pickup = ctx.ecx;
    const uint32_t seed = X86_MEM32(ctx.esp + 4u);
    __imp__sub_00329060(ctx, base);
    if (pickup && game::safe_mem::CanAccess(pickup + 0x10u, 4u)) {
        const uint32_t chosen = kernel::R32(pickup + 0x10u);
        if (chosen < 16u && !game::cheats::IsValidPowerupType(chosen)) {
            kernel::W32(pickup + 0x10u, game::cheats::PickValidPowerupType(seed + chosen));
        }
    }
}

// Guard powerup HUD display notifications against NULL HUD pointers in Career races.
// Both sub_0010B320 and sub_0010B370 are __thiscall [ret 0x04].
X86_FUNC(sub_0010B320) {
    if (!ctx.ecx || !game::safe_mem::CanAccess(ctx.ecx + 0x48u, 8u)) {
        ctx.esp += 8u;
        return;
    }
    __imp__sub_0010B320(ctx, base);
}

X86_FUNC(sub_0010B370) {
    if (!ctx.ecx || !game::safe_mem::CanAccess(ctx.ecx + 0x48u, 8u)) {
        ctx.esp += 8u;
        return;
    }
    __imp__sub_0010B370(ctx, base);
}

// Keep Zone/Agro/Roar special ability enabled in Career Races & Career Cruise when ARCADE cheat is ON.
// sub_002BF920 sets [mcSpecialAbility + 0x30] = -1 whenever [[0x0053F2E0] + 0x1C] == 1.
// Signature: __thiscall void sub_002BF920(void* player_car) [ret 0x04].
X86_FUNC(sub_002BF920) {
    if (game::cheats::g_state.arcade_powerups.load(std::memory_order_relaxed)) {
        const uint32_t rs = game::safe_mem::Read32(game::cheats::kRaceSettingsPtrAddr, 0u);
        if (rs && game::safe_mem::CanAccess(rs + 0x18u, 8u)) {
            const uint32_t mode = kernel::R32(rs + 0x18u);
            const uint32_t powerups = kernel::R32(rs + 0x1Cu);
            if (powerups == 1u && (game::safe_mem::Read32(game::cheats::kGameStateAddr, 0u) != 1u ||
                                   (mode != 0x12u && mode != 0x15u))) {
                kernel::W32(rs + 0x1Cu, 0u);
                __imp__sub_002BF920(ctx, base);
                kernel::W32(rs + 0x1Cu, 1u);
                return;
            }
        }
    }
    __imp__sub_002BF920(ctx, base);
}

// Shop / Garage purchase hooks for ZEROCOST.
X86_FUNC(sub_001422D0) { game::cheats::RunWithZeroCost(ctx, base, __imp__sub_001422D0); }

// sub_00144C90(__thiscall void AddUpgradeSpentToCarResaleValue(int32_t old_cash)) [ret 0x04].
// Under ZEROCOST, items cost $0 so skip adding (cur_cash - old_cash) to the car's resale price
// (previously wrapping this with 99,999,999 inflated car resale prices to ~100 million!).
X86_FUNC(sub_00144C90) {
    if (game::cheats::g_state.zero_cost.load(std::memory_order_relaxed)) {
        ctx.esp += 8u;
        return;
    }
    __imp__sub_00144C90(ctx, base);
}

X86_FUNC(sub_001474A0) { game::cheats::RunWithZeroCost(ctx, base, __imp__sub_001474A0); }
X86_FUNC(sub_0014E300) { game::cheats::RunWithZeroCost(ctx, base, __imp__sub_0014E300); }

// Track active Garage custom-color brightness/opacity slider (L2/R2) every frame in mcGarage::UpdateCamera.
// Verified from sub_0014D950 & sub_001519D0:
//  - Entering "custom" (id 0x44) increments depth d = [garage + 0x448] so parent name is [garage + d*40 + 0x1A0]
//    ("custom") and parent menu ID is [garage + d*4 + 0x1AC] (0x44).
//  - L2/R2 controls color1A/color2A/colorA specifically for Vinyls (0x3B/0x3C), ColorShift (0x32),
//    Window Tint (0x0F), Rim Color (0x37), Exhaust (0x39), Decals Chrome (0x3E), Trim (0x3F), 0x31, 0x77.
X86_FUNC(sub_00144B70) {
    const uint32_t garage = ctx.ecx;
    bool custom_color_slider = false;
    if (garage != 0u && game::safe_mem::CanAccess(garage + 0x1A0u, 0x860u)) {
        const bool garage_ui = game::safe_mem::Read8(garage + 0x708u, 1u) == 0u &&
                               game::safe_mem::Read8(garage + 0x9FDu, 1u) == 0u &&
                               game::safe_mem::Read8(garage + 0x774u, 5u) != 5u;
        if (garage_ui) {
            const int32_t d = static_cast<int32_t>(game::safe_mem::Read32(garage + 0x448u, 0u));
            if (d > 0 && d < 10) {
                const uint32_t parent_id = game::safe_mem::Read32(garage + static_cast<uint32_t>(d) * 4u + 0x1ACu, 0u);
                const std::string parent_name =
                    game::safe_mem::ReadSanitizedCString(garage + static_cast<uint32_t>(d) * 40u + 0x1A0u, 32u);
                const bool in_custom = (parent_id == 0x44u) || (parent_name == "custom");
                if (in_custom) {
                    const uint32_t id0 = game::safe_mem::Read32(garage + 0x1B0u, 0u);
                    const uint32_t id1 = game::safe_mem::Read32(garage + 0x1B4u, 0u);
                    const uint32_t gp_id = (d >= 2)
                        ? game::safe_mem::Read32(garage + static_cast<uint32_t>(d) * 4u + 0x1A8u, 0u)
                        : 0u;
                    const bool has_l2r2_slider =
                        (gp_id == 0x3Bu || gp_id == 0x3Cu || gp_id == 0x32u) ||
                        (id1 == 0x3Bu || id1 == 0x3Cu || id1 == 0x31u || id1 == 0x37u || id1 == 0x3Eu) ||
                        (id0 == 0x0Fu || id0 == 0x39u || id0 == 0x3Fu || id0 == 0x77u);
                    custom_color_slider = has_l2r2_slider;
                }
            }
        }
    }
    const bool prev = game::Telemetry().in_garage_custom_color.exchange(custom_color_slider, std::memory_order_relaxed);
    if (prev != custom_color_slider) {
        LOGI("[OK] garage: color brightness/opacity +/- %s", custom_color_slider ? "SHOWN" : "HIDDEN");
    }
    __imp__sub_00144B70(ctx, base);
}

// Native direct-touch Garage Polar Camera orbit & pinch-zoom hook on mcGarage::UpdateCameraOrbit()
// (__thiscall void sub_001442A0() [ret]). Directly updates [cam + 0xA0] (yaw), [cam + 0xA4] (pitch),
// and [garage + 0x92C] (FOV zoom) right before cam->Update(), bypassing Right-Stick analog simulation.
X86_FUNC(sub_001442A0) {
    const uint32_t garage = ctx.ecx;
    float dyaw = 0.0f, dpitch = 0.0f, dzoom = 0.0f;
    const bool has_delta = game::ConsumeGarageTouchOrbit(dyaw, dpitch, dzoom);
    const bool touching = game::Telemetry().garage_orbit_touching.load(std::memory_order_relaxed);

    if (garage && (touching || has_delta)) {
        // Keep MC3D's idle showcase timer [0x004B23F0] reset while touch orbiting
        if (game::safe_mem::CanAccess(0x004B23F0u, 4u)) {
            kernel::W32(0x004B23F0u, 0u);
        }
        // Cancel idle auto-showcase mode ([garage + 0x9FD]) immediately on touch drag
        if (touching && game::safe_mem::CanAccess(garage + 0x9FCu, 2u) &&
            game::safe_mem::Read8(garage + 0x9FDu, 0u) != 0u) {
            *static_cast<uint8_t*>(kernel::HostPtr(garage + 0x9FCu)) = 1u;
            *static_cast<uint8_t*>(kernel::HostPtr(garage + 0x9FDu)) = 0u;
            if (game::safe_mem::CanAccess(garage + 0x708u, 1u)) {
                *static_cast<uint8_t*>(kernel::HostPtr(garage + 0x708u)) = 0u;
            }
        }
    }

    __imp__sub_001442A0(ctx, base);

    if (!garage || !has_delta) return;
    if (game::safe_mem::Read8(garage + 0x708u, 0u) != 0u) return;

    const uint32_t cam = game::safe_mem::Read32(garage + 0x0Cu, 0u);
    if (!cam || !game::safe_mem::CanAccess(cam + 0x84u, 0x28u)) return;

    auto read_f32 = [](uint32_t va, float def) -> float {
        if (!game::safe_mem::CanAccess(va, 4u)) return def;
        const uint32_t bits = kernel::R32(va);
        float v = def;
        std::memcpy(&v, &bits, sizeof(v));
        return std::isfinite(v) ? v : def;
    };
    auto write_f32 = [](uint32_t va, float v) {
        if (!std::isfinite(v) || !game::safe_mem::CanAccess(va, 4u)) return;
        uint32_t bits = 0u;
        std::memcpy(&bits, &v, sizeof(bits));
        kernel::W32(va, bits);
    };

    const uint32_t cam_mode = game::safe_mem::Read32(garage + 0x4D4u, 10u);

    // 1. Direct 1:1 Yaw ([cam + 0xA0]) matching MC3D's exact sign & mode bounds (sub_001442A0:27477-27565)
    if (std::fabs(dyaw) > 1e-6f) {
        const float yaw_sign = (read_f32(0x0044D068u, 1.0f) < 0.0f) ? -1.0f : 1.0f;
        float yaw = read_f32(cam + 0xA0u, 0.0f) + dyaw * yaw_sign;
        if (cam_mode == 10u) {
            constexpr float kPi = 3.14159265f;
            constexpr float kTwoPi = 6.28318530f;
            while (yaw > kPi) yaw -= kTwoPi;
            while (yaw < -kPi) yaw += kTwoPi;
        } else {
            const float base_yaw = read_f32(garage + 0x7A8u, yaw);
            const float span = std::fabs(read_f32(0x0044DB28u, 1.2f));
            yaw = std::clamp(yaw, base_yaw - span, base_yaw + span);
        }
        write_f32(cam + 0xA0u, yaw);
    }

    // 2. Direct 1:1 Pitch ([cam + 0xA4]) with MC3D's exact bounds & floor clearance check (sub_001442A0:27585-27680)
    if (std::fabs(dpitch) > 1e-6f) {
        const float old_pitch = read_f32(cam + 0xA4u, 0.25f);
        float pitch = old_pitch + dpitch;

        const float max_pitch = std::min(read_f32(0x004549FCu, 1.2f), read_f32(0x00459D50u, 1.2f));
        const float min_pitch = (cam_mode == 6u || cam_mode == 7u) ? 0.0f : read_f32(0x00459D54u, 0.02f);
        if (max_pitch >= min_pitch) {
            pitch = std::clamp(pitch, min_pitch, max_pitch);
        }

        const float dist = read_f32(cam + 0x9Cu, 4.0f);
        const uint32_t car_idx = game::safe_mem::Read32(garage + 0x72Cu, 0u);
        if (cam_mode < 20u && car_idx < 4u) {
            const float base_y = read_f32(garage + cam_mode * 12u + 0x5F0u, 0.0f);
            const uint32_t car = game::safe_mem::Read32(garage + car_idx * 4u + 0x714u, 0u);
            const uint32_t node = car ? game::safe_mem::Read32(car + 0x1Cu, 0u) : 0u;
            if (node != 0u) {
                const float floor_y = read_f32(node + 0x38u, 0.0f) + read_f32(0x00459D4Cu, 0.25f);
                if (std::sin(pitch) * dist + base_y <= floor_y) {
                    pitch = old_pitch;
                }
            }
        }
        const float min_guard = read_f32(0x00459D48u, 0.01f);
        if (pitch < min_guard) {
            pitch = read_f32(0x0045537Cu, min_guard);
        }
        write_f32(cam + 0xA4u, pitch);
    }

    // 3. Direct 2-finger pinch-to-zoom ([garage + 0x92C] -> [cam + 0x84])
    if (std::fabs(dzoom) > 1e-6f && game::safe_mem::CanAccess(garage + 0x924u, 0x0Cu)) {
        const float cur_fov = read_f32(garage + 0x92Cu, 45.0f);
        const float min_fov = std::min(read_f32(0x0044A7F0u, 22.0f), read_f32(0x00448E0Cu, 22.0f));
        const float max_fov = read_f32(0x0044CE8Cu, 65.0f);
        if (max_fov > min_fov) {
            const float next_fov = std::clamp(cur_fov - dzoom, min_fov, max_fov);
            write_f32(garage + 0x92Cu, next_fov);
            const float base_fov = read_f32(garage + 0x924u, next_fov);
            const float blend = read_f32(0x0044AAECu, 0.0f);
            write_f32(cam + 0x84u, next_fov + (base_fov - next_fov) * blend);
        }
    }
}

// Native direct-touch Pause Polar Camera orbit & pinch-zoom hook on mcCamMgr::UpdatePauseCamera()
// (__thiscall void sub_002C5C80() [ret]). Reuses the same 1-finger orbit / 2-finger pinch / fling-inertia
// pipeline as Garage (sub_001442A0): wakes MC3D's native Pause Camera ([cam_mgr + 0x64], screen 0x25) on
// touch drag/pinch and directly drives yaw ([polar + 0x08]), pitch ([polar + 0x0C]), and FOV zoom
// ([polar + 0x10] / [pause_cam + 0x144]) while honoring MC3D's own wall/ground collision mask.
X86_FUNC(sub_002C5C80) {
    const uint32_t cam_mgr = ctx.ecx;
    float dyaw = 0.0f, dpitch = 0.0f, dzoom = 0.0f;
    const bool has_delta = game::ConsumeGarageTouchOrbit(dyaw, dpitch, dzoom);
    const bool touching = game::Telemetry().garage_orbit_touching.load(std::memory_order_relaxed);

    const uint32_t menu_mgr = game::safe_mem::Read32(0x0050F148u, 0u);
    const uint32_t menu_obj = menu_mgr ? game::safe_mem::Read32(menu_mgr + 0x0Cu, 0u) : 0u;
    const uint32_t menu_owner = menu_obj ? game::safe_mem::Read32(menu_obj + 0x0Cu, 0u) : 0u;
    const uint32_t screen_id = menu_owner ? game::safe_mem::Read32(menu_owner + 0xD8u, 0u) : 0u;
    const uint32_t parent_id = menu_owner ? game::safe_mem::Read32(menu_owner + 0xE0u, 0u) : 0u;
    const bool in_pause_cam_screen = (screen_id == 0x25u || parent_id == 0x25u);
    const bool cam_active = cam_mgr != 0u && game::safe_mem::Read8(cam_mgr + 0x68u, 0u) != 0u;

    auto read_f32 = [](uint32_t va, float def) -> float {
        if (!game::safe_mem::CanAccess(va, 4u)) return def;
        const uint32_t bits = kernel::R32(va);
        float v = def;
        std::memcpy(&v, &bits, sizeof(v));
        return std::isfinite(v) ? v : def;
    };
    auto write_f32 = [](uint32_t va, float v) {
        if (!std::isfinite(v) || !game::safe_mem::CanAccess(va, 4u)) return;
        uint32_t bits = 0u;
        std::memcpy(&bits, &v, sizeof(bits));
        kernel::W32(va, bits);
    };

    // Temporarily nudge Right-Stick X past MC3D's 0.25 deadzone on the wake frame so MC3D executes its
    // own pause-camera activation, bumper-cam body visibility restore, camera blend, and UI hide (0x25).
    uint32_t nudged_rx_va = 0u;
    uint8_t saved_rx = 0x80u;
    uint32_t saved_yaw_va = 0u;
    float saved_yaw = 0.0f;

    if (cam_mgr && has_delta && (!cam_active || !in_pause_cam_screen) && menu_owner) {
        const int32_t slot = static_cast<int8_t>(game::safe_mem::Read8(menu_owner + 0x224u, 0u));
        const uint32_t net_mgr = game::safe_mem::Read32(0x0053F2E0u, 0u);
        if (slot >= 0 && slot < 8 && net_mgr != 0u) {
            const int32_t pad_idx = static_cast<int32_t>(
                game::safe_mem::Read32(net_mgr + static_cast<uint32_t>(slot) * 0x2Cu + 0x124u, 0xFFFFFFFFu));
            if (pad_idx >= 0 && pad_idx < 4) {
                const uint32_t rx_va = 0x004AFD90u + static_cast<uint32_t>(pad_idx) * 0x38u + 0x2Au;
                if (game::safe_mem::CanAccess(rx_va, 1u)) {
                    saved_rx = *static_cast<uint8_t*>(kernel::HostPtr(rx_va));
                    const int rx_delta = static_cast<int>(saved_rx) - 128;
                    if (rx_delta > -40 && rx_delta < 40) {
                        *static_cast<uint8_t*>(kernel::HostPtr(rx_va)) = 0xC0u;
                        nudged_rx_va = rx_va;
                        const uint32_t pcam = game::safe_mem::Read32(cam_mgr + 0x64u, 0u);
                        const uint32_t polar = pcam ? game::safe_mem::Read32(pcam + 0x1C8u, 0u) : 0u;
                        if (cam_active && polar && game::safe_mem::CanAccess(polar + 0x08u, 4u)) {
                            saved_yaw_va = polar + 0x08u;
                            saved_yaw = read_f32(saved_yaw_va, 0.0f);
                        }
                    }
                }
            }
        }
    }

    __imp__sub_002C5C80(ctx, base);

    if (nudged_rx_va != 0u) {
        *static_cast<uint8_t*>(kernel::HostPtr(nudged_rx_va)) = saved_rx;
        if (saved_yaw_va != 0u) {
            write_f32(saved_yaw_va, saved_yaw);
        }
    }

    if (!cam_mgr || game::safe_mem::Read8(cam_mgr + 0x68u, 0u) == 0u) return;
    if (touching || has_delta) {
        write_f32(0x004B4D50u, 1.0f);
    }
    if (!has_delta) return;

    const uint32_t cur_screen = menu_owner ? game::safe_mem::Read32(menu_owner + 0xD8u, 0u) : 0u;
    const uint32_t cur_parent = menu_owner ? game::safe_mem::Read32(menu_owner + 0xE0u, 0u) : 0u;
    if (cur_screen != 0x25u && cur_parent != 0x25u) return;

    const uint32_t pause_cam = game::safe_mem::Read32(cam_mgr + 0x64u, 0u);
    if (!pause_cam || !game::safe_mem::CanAccess(pause_cam + 0x144u, 0x118u)) return;
    const uint32_t polar = game::safe_mem::Read32(pause_cam + 0x1C8u, 0u);
    if (!polar || !game::safe_mem::CanAccess(polar + 0x08u, 0x0Cu)) return;

    const uint32_t col = game::safe_mem::Read32(pause_cam + 0x218u, 0u);

    // 1. Direct 1:1 Yaw ([polar + 0x08]) respecting MC3D's collision mask (0x20 + 0x10/0x08)
    if (std::fabs(dyaw) > 1e-6f) {
        const bool blocked = ((col & 0x20u) != 0u) &&
                             (((col & 0x10u) != 0u && dyaw > 0.0f) ||
                              ((col & 0x08u) != 0u && dyaw < 0.0f));
        if (!blocked) {
            write_f32(polar + 0x08u, read_f32(polar + 0x08u, 0.0f) + dyaw);
        }
    }

    // 2. Direct 1:1 Pitch ([polar + 0x0C]) with MC3D's exact bounds & collision mask (0x20 + 0x04/0x02)
    if (std::fabs(dpitch) > 1e-6f) {
        const bool blocked = ((col & 0x20u) != 0u) &&
                             (((col & 0x04u) != 0u && dpitch < 0.0f) ||
                              ((col & 0x02u) != 0u && dpitch > 0.0f));
        if (!blocked) {
            const float min_pitch = read_f32(0x0044D084u, -0.7853982f);
            const float max_pitch = read_f32(0x004766C8u, 1.2566371f);
            const float pitch = std::clamp(read_f32(polar + 0x0Cu, 0.25f) + dpitch, min_pitch, max_pitch);
            write_f32(polar + 0x0Cu, pitch);
        }
    }

    // 3. Direct 2-finger pinch-to-zoom ([polar + 0x10] & [pause_cam + 0x144] FOV offset)
    if (std::fabs(dzoom) > 1e-6f && col == 0u) {
        const float span = std::fabs(read_f32(pause_cam + 0x258u, 65.0f) - read_f32(pause_cam + 0x254u, 45.0f));
        if (span > 0.5f) {
            const float next_fov_off = std::clamp(read_f32(polar + 0x10u, 0.0f) - dzoom, -span, span);
            write_f32(polar + 0x10u, next_fov_off);
            write_f32(pause_cam + 0x144u, next_fov_off);
        }
    }
}

// Full City Map open/close hook (NavSys::SetOpen, __thiscall void sub_000B2F80(bool open) [ret 0x04]).
X86_FUNC(sub_000B2F80) {
    const uint32_t nav_mgr = ctx.ecx;
    const bool open = game::safe_mem::CanAccess(ctx.esp + 4u, 4u) &&
                      (game::safe_mem::Read8(ctx.esp + 4u, 0u) != 0u);
    if (nav_mgr != 0u) {
        game::cheats::g_full_map_obj.store(nav_mgr, std::memory_order_relaxed);
        game::cheats::g_full_map_open.store(open, std::memory_order_relaxed);
    }
    __imp__sub_000B2F80(ctx, base);
}

namespace {
struct Ps2DefaultBinding {
    uint32_t action_id;
    uint32_t dev;
    uint32_t key;
};

// Official Midnight Club 3: DUB Edition / Remix PS2 DualShock 2 Default driving layout.
// Verified MC3D Xbox dev=6 bitmask (see native/touch.cpp:2783-2790):
//   0x0001=LB(L1/White), 0x0002=RB(R1/Black), 0x0004=LT(L2), 0x0008=RT(R2),
//   0x0010=Y(Triangle), 0x0020=B(Circle), 0x0040=A(Cross), 0x0080=X(Square), 0x0200=L3.
constexpr Ps2DefaultBinding kPs2DefaultBindings[] = {
    {0x02u, 6u, 0x0040u},  // GAS: Cross (A)
    {0x03u, 6u, 0x0080u},  // BRAKE: Square (X)
    {0x04u, 0u, 0x0000u},  // REDUNDANT_GAS: unbound (avoid conflicting with GAS or NITRO/RT)
    {0x07u, 6u, 0x0002u},  // HANDBRAKE: R1 (RB / Black)
    {0x08u, 6u, 0x0001u},  // WEIGHT_XFER: L1 (LB / White)
    {0x09u, 6u, 0x0008u},  // NITRO: R2 (RT)
    {0x0Au, 6u, 0x0004u},  // LOOKBACK: L2 (LT)
    {0x0Bu, 6u, 0x0010u},  // CAM_UP (Change Camera): Triangle (Y)
    {0x10u, 6u, 0x0020u},  // HEADLIGHTS (Flash / Challenge): Circle (B)
    {0x23u, 6u, 0x0200u},  // IN_ZONE (Special Ability): L3
};

void ApplyPs2DefaultLayoutToSlot(uint32_t slot_va) {
    if (slot_va == 0u || !game::safe_mem::CanAccess(slot_va, 0x140u)) return;
    for (const auto& b : kPs2DefaultBindings) {
        kernel::W32(slot_va + b.action_id * 8u, b.dev);
        kernel::W32(slot_va + b.action_id * 8u + 4u, b.key);
    }
}

bool ShouldMigrateToPs2Default(uint32_t slot_va) {
    if (slot_va == 0u || !game::safe_mem::CanAccess(slot_va, 0x140u)) return false;
    const uint32_t gas_dev = kernel::R32(slot_va + 0x02u * 8u);
    const uint32_t gas_key = kernel::R32(slot_va + 0x02u * 8u + 4u);
    const uint32_t brk_dev = kernel::R32(slot_va + 0x03u * 8u);
    const uint32_t brk_key = kernel::R32(slot_va + 0x03u * 8u + 4u);
    const uint32_t hbk_dev = kernel::R32(slot_va + 0x07u * 8u);
    const uint32_t hbk_key = kernel::R32(slot_va + 0x07u * 8u + 4u);
    const uint32_t nit_dev = kernel::R32(slot_va + 0x09u * 8u);
    const uint32_t nit_key = kernel::R32(slot_va + 0x09u * 8u + 4u);
    // 1. Stock Xbox Default: GAS = analog RT (8, 0x0009) or digital RT (6, 0x0008),
    //    BRAKE = analog LT (8, 0x0008) or digital LT (6, 0x0004), HANDBRAKE = A (6, 0x0040)
    const bool is_stock_xbox =
        ((gas_dev == 8u && gas_key == 0x0009u) || (gas_dev == 6u && gas_key == 0x0008u)) &&
        ((brk_dev == 8u && brk_key == 0x0008u) || (brk_dev == 6u && brk_key == 0x0004u)) &&
        (hbk_dev == 6u && hbk_key == 0x0040u);
    // 2. Previous inverted PS2 preset (build 9e11e38): GAS = A, HANDBRAKE = RT (0x0008), NITRO = RB (0x0002)
    const bool is_prev_inverted_ps2 =
        (gas_dev == 6u && gas_key == 0x0040u) &&
        (brk_dev == 6u && brk_key == 0x0080u) &&
        (hbk_dev == 6u && hbk_key == 0x0008u) &&
        (nit_dev == 6u && nit_key == 0x0002u);
    return is_stock_xbox || is_prev_inverted_ps2;
}

thread_local uint32_t t_hi_fps_swf_tick = 0u;
thread_local bool t_in_swf_frame_update = false;

bool IsHighFpsOptionsArrowClip(uint32_t name_va) {
    if (name_va == 0u || !game::safe_mem::CanAccess(name_va, 1u)) return false;
    char buf[24];
    size_t i = 0;
    for (; i + 1 < sizeof(buf); ++i) {
        if (!game::safe_mem::CanAccess(name_va + static_cast<uint32_t>(i), 1u)) break;
        const char c = static_cast<char>(game::safe_mem::Read8(name_va + static_cast<uint32_t>(i), 0u));
        buf[i] = c;
        if (c == '\0') break;
    }
    buf[i] = '\0';
    return std::strcmp(buf, "twoside_left") == 0 ||
           std::strcmp(buf, "twoside_right") == 0 ||
           std::strcmp(buf, "leftArrow") == 0 ||
           std::strcmp(buf, "rightArrow") == 0 ||
           std::strcmp(buf, "RightArrow") == 0 ||
           std::strcmp(buf, "animarrow") == 0;
}
}  // namespace

// Controller Preset Manager Load: __thiscall void sub_00269720() [ret 0].
// Patch Preset 0 ("Default") from stock Xbox layout to the official PS2 DualShock 2 layout
// so new profiles and Control Options -> Default always use PS2 controls regardless of Button Style.
X86_FUNC(sub_00269720) {
    const uint32_t preset_mgr = ctx.ecx;
    __imp__sub_00269720(ctx, base);
    if (preset_mgr != 0u && game::safe_mem::CanAccess(preset_mgr + 0x04u, 8u)) {
        const uint32_t presets_arr = kernel::R32(preset_mgr + 0x04u);
        const uint32_t preset_count = kernel::R32(preset_mgr + 0x08u);
        if (presets_arr != 0u && preset_count > 0u) {
            ApplyPs2DefaultLayoutToSlot(presets_arr);
            LOGR("[OK] controls: patched Default preset (0) to PS2 layout");
        }
    }
}

// Profile Load: __thiscall void sub_0026BD10(const void* src) [ret 0x04].
// If an existing save file still holds the untouched stock Xbox Default controls, migrate it
// automatically to the PS2 Default layout (leaving custom user remaps untouched).
X86_FUNC(sub_0026BD10) {
    const uint32_t dst = ctx.ecx;
    __imp__sub_0026BD10(ctx, base);
    if (dst == 0x0053F308u) {
        for (uint32_t slot = 0u; slot < 2u; ++slot) {
            const uint32_t slot_va = dst + slot * 0x140u;
            if (ShouldMigrateToPs2Default(slot_va)) {
                ApplyPs2DefaultLayoutToSlot(slot_va);
                LOGR("[OK] controls: migrated save slot %u to PS2 Default layout", slot);
            }
        }
    }
}

// Flash swfINSTANCE::AdvanceFrame: __thiscall void sub_00065950() [ret 0].
// pause_x.xbck is authored at 60 FPS (frameRate = 0x3C00) while reusing the same 25-frame
// option-arrow pulse sprites from 15 FPS bg_options.xbck (frameRate = 0x0F00), causing the
// left/right arrows in Pause Options to blink 4x too fast (~2.4 Hz). Throttle arrow sprites
// in >30 FPS SWF movies to 1/4 rate (15 FPS) so they pulse smoothly like Main Menu Options.
// IMPORTANT: Never throttle during initial movie load (sub_00064670, ret_va=0x64713) or before
// a clip's children ([ecx+0x74]) are initialized, otherwise ActionScript dereferences NULL.
X86_FUNC(sub_00065950) {
    if (ctx.ecx != 0u) {
        const uint32_t swf_file_va = game::safe_mem::Read32(0x00501418u, 0u);
        if (swf_file_va != 0u && game::safe_mem::CanAccess(swf_file_va + 0x28u, 2u)) {
            const uint16_t frame_rate = kernel::R16(swf_file_va + 0x28u);
            if (frame_rate > 0x1E00u) {  // > 30.0 FPS (e.g., 60 FPS pause_x.xbck = 0x3C00)
                const uint32_t root_va = game::safe_mem::Read32(0x00501424u, 0u);
                if (ctx.ecx == root_va) {
                    const uint32_t ret_va = game::safe_mem::Read32(ctx.esp, 0u);
                    t_in_swf_frame_update = (ret_va == 0x00064874u);  // sub_000647A0 normal update only
                    if (t_in_swf_frame_update) {
                        ++t_hi_fps_swf_tick;
                    }
                    __imp__sub_00065950(ctx, base);
                    t_in_swf_frame_update = false;
                    return;
                } else if (t_in_swf_frame_update && (t_hi_fps_swf_tick & 3u) != 0u &&
                           game::safe_mem::CanAccess(ctx.ecx + 0x74u, 12u)) {
                    const uint32_t first_child = kernel::R32(ctx.ecx + 0x74u);
                    const uint32_t name_va = kernel::R32(ctx.ecx + 0x7Cu);
                    if (first_child != 0u && IsHighFpsOptionsArrowClip(name_va)) {
                        ctx.esp += 4u;  // __thiscall ret 0
                        return;
                    }
                }
            }
        }
    }
    __imp__sub_00065950(ctx, base);
}

// Inspect a Flash swfINSTANCE (swfSPRITE) to detect navsys button sprites (triggers, A, B, X, Y).
// In navsys_x.xbck / navsys_x_t.xbck / navsys_inrace_x.xbck, A/B/X buttons are child sprites
// (often unnamed, e.g. SPRITE[83]='b', SPRITE[85]='a', SPRITE[87]='x') composed of a colored
// circle sprite + a single-letter swfEDITTEXT ('a','b','x','y'). Matching the direct children
// works across every navsys*.xbck variant and leaves labels & D-pad arrows untouched.
static bool DetectNavButtonSprite(uint32_t inst_va, uint32_t name_va, int8_t& out_b1, int8_t& out_b2) {
    out_b1 = -1;
    out_b2 = -1;
    if (name_va != 0u && game::safe_mem::CanAccess(name_va, 4u)) {
        char clip[16];
        size_t clen = 0;
        for (; clen + 1 < sizeof(clip); ++clen) {
            if (!game::safe_mem::CanAccess(name_va + static_cast<uint32_t>(clen), 1u)) break;
            const char c = static_cast<char>(game::safe_mem::Read8(name_va + static_cast<uint32_t>(clen), 0u));
            clip[clen] = c;
            if (c == '\0') break;
        }
        clip[clen] = '\0';
        if (std::strcmp(clip, "triggers") == 0) {
            out_b1 = 6;
            out_b2 = 7;  // LT + RT (L2 + R2)
            return true;
        }
    }

    if (!game::safe_mem::CanAccess(inst_va + 0x04u, 4u) || !game::safe_mem::CanAccess(inst_va + 0x74u, 4u)) {
        return false;
    }
    const uint32_t obj_va = kernel::R32(inst_va + 0x04u);
    if (obj_va == 0u || !game::safe_mem::CanAccess(obj_va + 0x04u, 1u) ||
        game::safe_mem::Read8(obj_va + 0x04u, 0u) != 2u) {
        return false;  // only match swfSPRITE containers
    }

    bool has_shape_or_circle = false;
    int8_t letter_btn = -1;
    int child_count = 0;
    uint32_t child = kernel::R32(inst_va + 0x74u);
    while (child != 0u && child_count < 6) {
        ++child_count;
        if (!game::safe_mem::CanAccess(child + 0x04u, 4u) || !game::safe_mem::CanAccess(child + 0x78u, 4u)) break;
        const uint32_t cobj = kernel::R32(child + 0x04u);
        if (cobj != 0u && game::safe_mem::CanAccess(cobj + 0x04u, 1u)) {
            const uint8_t ctype = game::safe_mem::Read8(cobj + 0x04u, 0u);
            if (ctype == 1u || ctype == 2u) {
                has_shape_or_circle = true;
            } else if (ctype == 7u && game::safe_mem::CanAccess(cobj + 0x08u, 4u)) {
                const uint32_t txt_va = kernel::R32(cobj + 0x08u);
                if (txt_va != 0u && game::safe_mem::CanAccess(txt_va, 2u)) {
                    const char c0 = static_cast<char>(game::safe_mem::Read8(txt_va, 0u));
                    const char c1 = static_cast<char>(game::safe_mem::Read8(txt_va + 1u, 0u));
                    if (c1 == '\0') {
                        if (c0 == 'a' || c0 == 'A') letter_btn = 0;
                        else if (c0 == 'b' || c0 == 'B') letter_btn = 1;
                        else if (c0 == 'x' || c0 == 'X') letter_btn = 2;
                        else if (c0 == 'y' || c0 == 'Y') letter_btn = 3;
                    }
                }
            }
        }
        child = kernel::R32(child + 0x78u);
    }

    if (child_count <= 4 && has_shape_or_circle && letter_btn >= 0) {
        out_b1 = letter_btn;
        return true;
    }
    return false;
}

// Flash swfINSTANCE::Draw: __thiscall void sub_000659D0(swfDRAWSTATE* state) [ret 0x04].
// Skips drawing ALL Xbox controller button icons & prompt clips (A/B/X/Y/L/R/triggers/RStick/prompt*)
// across Main Menu, Save/Load, Options, Pause, Garage, Vinyl, and Full City Map while touchscreen is active.
// Restores immediately on the next frame whenever an external controller button is pressed.
X86_FUNC(sub_000659D0) {
    if (ctx.ecx != 0u && game::safe_mem::CanAccess(ctx.ecx + 0x7Cu, 4u)) {
        const uint32_t name_va = kernel::R32(ctx.ecx + 0x7Cu);
        if (name_va != 0u && input::TouchActive() && game::cheats::IsControllerPromptClip(name_va)) {
            ctx.esp += 8u;  // __thiscall ret 0x04
            return;
        }
        auto& tel = game::Telemetry();
        if (!input::TouchActive() &&
            tel.in_city_map.load(std::memory_order_relaxed) &&
            !tel.nav_triggers_capture.load(std::memory_order_relaxed) &&
            game::safe_mem::CanAccess(ctx.ecx + 0x6Cu, 1u) &&
            (game::safe_mem::Read8(ctx.ecx + 0x6Cu, 0u) & 0x20u) != 0u) {
            int8_t b1 = -1, b2 = -1;
            if (DetectNavButtonSprite(ctx.ecx, name_va, b1, b2)) {
                tel.nav_triggers_valid.store(false, std::memory_order_relaxed);
                tel.nav_triggers_nx0.store(1e9f, std::memory_order_relaxed);
                tel.nav_triggers_ny0.store(1e9f, std::memory_order_relaxed);
                tel.nav_triggers_nx1.store(-1e9f, std::memory_order_relaxed);
                tel.nav_triggers_ny1.store(-1e9f, std::memory_order_relaxed);
                tel.nav_triggers_capture.store(true, std::memory_order_relaxed);
                __imp__sub_000659D0(ctx, base);
                tel.nav_triggers_capture.store(false, std::memory_order_relaxed);
                if (tel.nav_triggers_valid.exchange(false, std::memory_order_relaxed)) {
                    const float nx0 = tel.nav_triggers_nx0.load(std::memory_order_relaxed);
                    const float ny0 = tel.nav_triggers_ny0.load(std::memory_order_relaxed);
                    const float nx1 = tel.nav_triggers_nx1.load(std::memory_order_relaxed);
                    const float ny1 = tel.nav_triggers_ny1.load(std::memory_order_relaxed);
                    const float bw = nx1 - nx0;
                    const float bh = ny1 - ny0;
                    if (bw > 0.005f && bh > 0.005f && bw < 0.45f && bh < 0.25f) {
                        static std::atomic<uint32_t> logged_mask{0};
                        const uint32_t bit = (b1 >= 0 && b1 < 16) ? (1u << uint32_t(b1)) : 0u;
                        if (bit && (logged_mask.fetch_or(bit, std::memory_order_relaxed) & bit) == 0u) {
                            LOGI("[OK] navsys: replaced button sprite btn=%d/%d bounds=(%.3f,%.3f)-(%.3f,%.3f)",
                                 int(b1), int(b2), nx0, ny0, nx1, ny1);
                        }
                        std::lock_guard<std::mutex> lock(tel.nav_icons_lock);
                        if (tel.nav_icons.size() < 16u) {
                            tel.nav_icons.push_back({b1, b2, nx0, ny0, nx1, ny1});
                        }
                    }
                }
                return;
            }
        }
    }
    __imp__sub_000659D0(ctx, base);
}

// Track Lobby/UI CMenuTable instance named "ButtonPromptsTable" (0x0045CCF8).
X86_FUNC(sub_00209000) {
    if (ctx.ecx != 0u && game::safe_mem::CanAccess(ctx.esp + 4u, 4u)) {
        const uint32_t name_va = X86_MEM32(ctx.esp + 4u);
        if (name_va == 0x0045CCF8u) {
            game::cheats::g_button_prompts_table_va.store(ctx.ecx, std::memory_order_relaxed);
        }
    }
    __imp__sub_00209000(ctx, base);
}

// Hide non-Flash ButtonPromptsTable widget on touchscreen; restore on external controller press.
// Signature: __thiscall void sub_002090A0() [ret 0].
X86_FUNC(sub_002090A0) {
    if (input::TouchActive() && ctx.ecx != 0u &&
        ctx.ecx == game::cheats::g_button_prompts_table_va.load(std::memory_order_relaxed)) {
        ctx.esp += 4u;  // __thiscall ret 0
        return;
    }
    __imp__sub_002090A0(ctx, base);
}

// Hide pre-race cinematic camera preview "Press B to skip" / "Pause camera" HUD prompt on touchscreen.
// Signature: __thiscall void sub_002C4A10() [ret 0].
X86_FUNC(sub_002C4A10) {
    if (input::TouchActive()) {
        ctx.esp += 4u;  // __thiscall ret 0
        return;
    }
    __imp__sub_002C4A10(ctx, base);
}

namespace {
thread_local bool t_flash_box_candidate = false;
}  // namespace

// Detect when MC3D is actively rendering the 3D world "flash to begin" mini-box (via sub_001DB557 after
// clipping & alpha checks pass) directly in front of the player car's headlights for either an eligible
// roaming racer (0x1D7ECC) or an optional Free Cruise city/club race currently in activation range (0x1D821B).
X86_FUNC(sub_001DB557) {
    if (t_flash_box_candidate) {
        t_flash_box_candidate = false;
        game::cheats::g_flash_challenge_ms.store(game::cheats::SteadyNowMs(), std::memory_order_relaxed);
    }
    __imp__sub_001DB557(ctx, base);
}

X86_FUNC(sub_001DB0D0) {
    const uint32_t entry_esp = ctx.esp;
    const uint32_t ret_va = game::safe_mem::Read32(entry_esp, 0u);
    const bool is_roaming_racer = (ret_va == 0x1D7ECCu);
    const bool is_optional_race = (ret_va == 0x1D821Bu);

    auto read_f32 = [](uint32_t va, uint32_t offset) -> float {
        const uint32_t bits = game::safe_mem::Read32(va, offset);
        float out = 0.0f;
        std::memcpy(&out, &bits, sizeof(out));
        return out;
    };

    bool eligible = false;
    if ((is_roaming_racer || is_optional_race) &&
        game::safe_mem::Read32(game::cheats::kGameStateAddr, 0u) == 2u &&
        game::safe_mem::Read8(0x005341A0u, 0u) != 0u) {
        const uint32_t hookmen_wrap = game::safe_mem::Read32(0x00533E24u, 0u);
        const uint32_t hookmen = hookmen_wrap ? game::safe_mem::Read32(hookmen_wrap + 0x04u, 0u) : 0u;
        const uint32_t race_timer = game::safe_mem::Read32(0x00557EECu, 0u);
        const uint32_t race_state = race_timer ? game::safe_mem::Read32(race_timer + 0x04u, 0u) : 0u;
        const uint32_t car_mgr = game::safe_mem::Read32(0x00558814u, 0u);
        const uint32_t player_car = car_mgr ? game::safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
        const uint32_t veh_p14 = player_car ? game::safe_mem::Read32(player_car + 0x14u, 0u) : 0u;
        const uint32_t veh_phys = veh_p14 ? game::safe_mem::Read32(veh_p14 + 0x08u, 0u) : 0u;
        const uint32_t veh_mat = veh_p14 ? game::safe_mem::Read32(veh_p14 + 0x1Cu, 0u) : 0u;

        bool circle_mode = false;
        const uint32_t veh_p04 = veh_p14 ? game::safe_mem::Read32(veh_p14 + 0x04u, 0u) : 0u;
        const uint32_t cfg_holder = veh_p04 ? game::safe_mem::Read32(veh_p04 + 0x64u, 0u) : 0u;
        const uint32_t cfg_idx = cfg_holder ? game::safe_mem::Read32(cfg_holder + 0x04u, 0u) : 0xFFFFFFFFu;
        if (cfg_idx < 16u) {
            const uint32_t cfg_entry = 0x00558848u + cfg_idx * 0x140u;
            circle_mode = (game::safe_mem::Read32(cfg_entry + 0x80u, 0u) == 6u) &&
                          (game::safe_mem::Read32(cfg_entry + 0x84u, 0u) == 1u);
        }

        const bool not_in_race = (veh_phys != 0u) &&
                                 ((game::safe_mem::Read8(veh_phys + 0x15Cu, 0u) & 0x02u) == 0u) &&
                                 (race_state != 2u) && (race_state != 4u) && (race_state < 7u);
        const bool hookmen_ready = (hookmen != 0u) && (game::safe_mem::Read8(hookmen + 0x0Du, 0u) == 0u);
        const int32_t opt_idx = hookmen ? static_cast<int32_t>(game::safe_mem::Read32(hookmen + 0x125Cu, 0xFFFFFFFFu)) : -1;

        if (!circle_mode && not_in_race && hookmen_ready && veh_mat != 0u &&
            (!is_optional_race || opt_idx >= 0)) {
            const uint32_t target_pos_va = game::safe_mem::Read32(entry_esp, 0x08u);
            const uint32_t player_pos_va = game::safe_mem::Read32(entry_esp, 0x0Cu);
            if (target_pos_va != 0u && player_pos_va != 0u) {
                const float tx = read_f32(target_pos_va, 0x00u);
                const float ty = read_f32(target_pos_va, 0x04u);
                const float tz = read_f32(target_pos_va, 0x08u);
                const float px = read_f32(player_pos_va, 0x00u);
                const float py = read_f32(player_pos_va, 0x04u);
                const float pz = read_f32(player_pos_va, 0x08u);
                const float fx = -read_f32(veh_mat, 0x28u);
                const float fz = -read_f32(veh_mat, 0x30u);
                const float dx = tx - px;
                const float dy = ty - py;
                const float dz = tz - pz;
                const float dist_xz_sq = dx * dx + dz * dz;
                const float max_r = is_roaming_racer ? 22.0f : 20.0f;
                const float fwd_len = std::hypot(fx, fz);
                if (std::isfinite(dx) && std::isfinite(dy) && std::isfinite(dz) &&
                    std::isfinite(fx) && std::isfinite(fz) && fwd_len > 0.01f &&
                    std::fabs(dy) <= 5.0f && dist_xz_sq >= 2.25f && dist_xz_sq <= max_r * max_r) {
                    const float cos_angle = (fx * dx + fz * dz) / (fwd_len * std::sqrt(dist_xz_sq));
                    eligible = (cos_angle >= 0.50f);
                }
            }
        }
    }

    t_flash_box_candidate = eligible;
    __imp__sub_001DB0D0(ctx, base);
    t_flash_box_candidate = false;
}
