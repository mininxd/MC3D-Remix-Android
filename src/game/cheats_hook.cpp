#include "game/cheats_hook.h"
#include "game/touch_context.h"

#include "app/app.h"
#include "common/aspect.h"
#include "common/menu.h"
#include "common/mouse_keyboard.h"
#include "common/online_client.h"
#include "common/options.h"
#include "core/input.h"
#include "core/log.h"
#include "cpu/x86_ops.h"
#include "game/city_map_guard.h"
#include "game/guest_mem_safe.h"
#include "game/mod_world.h"
#include "game/mp_spawn_logger.h"
#include "game/object_logger.h"
#include "game/online_session_state.h"
#include "game/online_vehicle_visuals.h"
#include "game/race_orbit_cam.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <vector>

X86_EXTERN_FUNC(sub_00326FE0);
X86_EXTERN_FUNC(sub_00327A20);
X86_EXTERN_FUNC(sub_000BB310);
X86_EXTERN_FUNC(sub_002AA2A0);
X86_EXTERN_FUNC(sub_001A5530);
X86_EXTERN_FUNC(sub_002B74B0);
X86_EXTERN_FUNC(sub_00073340);
X86_EXTERN_FUNC(sub_000FF320);
X86_EXTERN_FUNC(sub_001E4840);
X86_EXTERN_FUNC(sub_0029D210);
X86_EXTERN_FUNC(sub_000398B0);
X86_EXTERN_FUNC(sub_002B8D00);
X86_EXTERN_FUNC(sub_0006CC90);
X86_EXTERN_FUNC(sub_0001ED00);
X86_EXTERN_FUNC(sub_001E4EC0);
X86_EXTERN_FUNC(sub_0021E160);
X86_EXTERN_FUNC(sub_000F8100);
X86_EXTERN_FUNC(sub_000F96C0);
X86_EXTERN_FUNC(sub_00120B00);
X86_EXTERN_FUNC(sub_001D6750);
X86_EXTERN_FUNC(sub_00277990);
X86_EXTERN_FUNC(sub_001CFD10);
X86_EXTERN_FUNC(sub_001B3B90);
X86_EXTERN_FUNC(sub_001B3C00);
X86_EXTERN_FUNC(sub_00271D20);
X86_EXTERN_FUNC(sub_00272020);
X86_EXTERN_FUNC(sub_00272FA0);
X86_EXTERN_FUNC(sub_002C8370);
X86_EXTERN_FUNC(sub_000FF200);
X86_EXTERN_FUNC(sub_00111060);
X86_EXTERN_FUNC(sub_0011D450);
X86_EXTERN_FUNC(sub_00128100);
X86_EXTERN_FUNC(sub_001CF8B0);
X86_EXTERN_FUNC(sub_002A73C0);
X86_EXTERN_FUNC(sub_002C84D0);

X86_EXTERN_FUNC(__imp__sub_000197C0);
X86_EXTERN_FUNC(__imp__sub_0001EDB0);
X86_EXTERN_FUNC(__imp__sub_0001F400);
X86_EXTERN_FUNC(__imp__sub_0006CC90);
X86_EXTERN_FUNC(__imp__sub_00080C10);
X86_EXTERN_FUNC(__imp__sub_00080D10);
X86_EXTERN_FUNC(__imp__sub_000BFFB0);
X86_EXTERN_FUNC(__imp__sub_000FDC60);
X86_EXTERN_FUNC(__imp__sub_00113500);
X86_EXTERN_FUNC(__imp__sub_00122A80);
X86_EXTERN_FUNC(__imp__sub_00124FF0);
X86_EXTERN_FUNC(__imp__sub_0012C6B0);
X86_EXTERN_FUNC(__imp__sub_00154B10);
X86_EXTERN_FUNC(__imp__sub_001C11C0);
X86_EXTERN_FUNC(__imp__sub_001C20E0);
X86_EXTERN_FUNC(__imp__sub_001E43C0);
X86_EXTERN_FUNC(__imp__sub_001E4710);
X86_EXTERN_FUNC(__imp__sub_001EE1A0);
X86_EXTERN_FUNC(__imp__sub_00297CB0);
X86_EXTERN_FUNC(__imp__sub_002A0F90);
X86_EXTERN_FUNC(__imp__sub_002A39B0);
X86_EXTERN_FUNC(__imp__sub_002A4410);
X86_EXTERN_FUNC(__imp__sub_002A45C0);
X86_EXTERN_FUNC(__imp__sub_002A7700);
X86_EXTERN_FUNC(__imp__sub_002A7A30);
X86_EXTERN_FUNC(__imp__sub_002AA2A0);
X86_EXTERN_FUNC(__imp__sub_002AAA60);
X86_EXTERN_FUNC(__imp__sub_002C0C60);
X86_EXTERN_FUNC(__imp__sub_002BE7A0);
X86_EXTERN_FUNC(__imp__sub_002C1040);
X86_EXTERN_FUNC(__imp__sub_002C1520);
X86_EXTERN_FUNC(__imp__sub_002C79E0);
X86_EXTERN_FUNC(__imp__sub_00344720);
X86_EXTERN_FUNC(sub_00344350);
X86_EXTERN_FUNC(__imp__sub_00344350);
X86_EXTERN_FUNC(sub_00128E50);
X86_EXTERN_FUNC(sub_002A37B0);
X86_EXTERN_FUNC(__imp__sub_001923B0);
X86_EXTERN_FUNC(__imp__sub_00292CD0);
X86_EXTERN_FUNC(__imp__sub_00153510);
X86_EXTERN_FUNC(__imp__sub_00269220);
X86_EXTERN_FUNC(__imp__sub_00029337);
X86_EXTERN_FUNC(__imp__sub_00029690);
X86_EXTERN_FUNC(__imp__sub_00061970);
X86_EXTERN_FUNC(__imp__sub_001D1870);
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
X86_EXTERN_FUNC(__imp__sub_00269720);
X86_EXTERN_FUNC(__imp__sub_0026BD10);
X86_EXTERN_FUNC(__imp__sub_0026BD30);
X86_EXTERN_FUNC(__imp__sub_0026C0C0);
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
X86_EXTERN_FUNC(__imp__sub_001118C0);
X86_EXTERN_FUNC(__imp__sub_00184770);
X86_EXTERN_FUNC(__imp__sub_00269CA0);
X86_EXTERN_FUNC(__imp__sub_00264730);
X86_EXTERN_FUNC(__imp__sub_000EAE40);
X86_EXTERN_FUNC(__imp__sub_000BBA40);
X86_EXTERN_FUNC(__imp__sub_000BE9C0);
X86_EXTERN_FUNC(__imp__sub_000C02C0);
X86_EXTERN_FUNC(__imp__sub_000C1080);
X86_EXTERN_FUNC(__imp__sub_000C2040);
X86_EXTERN_FUNC(__imp__sub_001C7860);
X86_EXTERN_FUNC(__imp__sub_001D1550);
X86_EXTERN_FUNC(__imp__sub_001D71C0);
X86_EXTERN_FUNC(__imp__sub_001D7F00);
X86_EXTERN_FUNC(__imp__sub_001D8F20);
X86_EXTERN_FUNC(__imp__sub_002C8DC0);
X86_EXTERN_FUNC(__imp__sub_000D29E0);
X86_EXTERN_FUNC(__imp__sub_001E4EC0);
X86_EXTERN_FUNC(__imp__sub_002698C0);
X86_EXTERN_FUNC(__imp__sub_002774B0);
X86_EXTERN_FUNC(__imp__sub_00277530);
X86_EXTERN_FUNC(__imp__sub_00277AE0);
X86_EXTERN_FUNC(__imp__sub_0027F030);
X86_EXTERN_FUNC(__imp__sub_00128BE0);
X86_EXTERN_FUNC(__imp__sub_00128C20);
X86_EXTERN_FUNC(sub_001CA410);
X86_EXTERN_FUNC(sub_002D3FD0);

static_assert(mem::kPhysicalSize == (128u << 20), "Expected 128 MB Android DevKit RAM override in src/kernel/memory.h");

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
// Timestamp of the last Full City Map renderer call (sub_000C4530). The map can be opened through paths that do
// not call NavSys::SetOpen (e.g. the touch Back-button shortcut), so this renderer latch is the reliable signal.
std::atomic<uint64_t> g_city_map_render_ms{0};
// The renderer latch may only be trusted while a map session is open. NavSys::SetOpen(false) clears this so a
// closing map's fade-out frames no longer suppress the 3D world (which used to leave the screen blank).
std::atomic<bool> g_city_map_latch_enabled{true};
std::atomic<uint32_t> g_button_prompts_table_va{0};
std::atomic<uint64_t> g_flash_challenge_ms{0};
extern std::atomic<bool> g_online_cruise_active;
std::string EffectiveOnlineRoom();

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
    ImTheCops = 8,
    Count = 9,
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
    ImTheCops = 21,
    Count = 22,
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
    {CollectBit::ImTheCops, "imthecops"},
};

struct CheatState {
    std::atomic<bool> full_throttle{false};
    std::atomic<bool> secret_dealer{false};
    std::atomic<bool> no_traffic{false};
    std::atomic<bool> zero_cost{false};
    std::atomic<bool> arcade_powerups{false};
    std::atomic<bool> delivery{false};
    std::atomic<bool> beta_ver{false};
    std::atomic<bool> im_the_cops{false};
    std::atomic<bool> native_roadtrip{false};

    bool powerup_hud_loaded_by_cheat = false;
    bool saved_traffic_valid = false;
    uint32_t saved_traffic_1 = 4u;
    uint32_t saved_traffic_2 = 4u;
};

CheatState g_state;
thread_local int g_zero_cost_depth = 0;
thread_local int g_bypass_cop_career_depth = 0;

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
    kRowImTheCops,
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
        case CheatId::ImTheCops:    return "IMTHECOPS";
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
        case CheatId::ImTheCops:    return CollectBit::ImTheCops;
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
    if (code == "IMTHECOPS") { *out_id = CheatId::ImTheCops; return true; }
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

void ClearAllSessionCheats() {
    g_state.full_throttle.store(false, std::memory_order_relaxed);
    g_state.secret_dealer.store(false, std::memory_order_relaxed);
    g_state.no_traffic.store(false, std::memory_order_relaxed);
    g_state.zero_cost.store(false, std::memory_order_relaxed);
    g_state.arcade_powerups.store(false, std::memory_order_relaxed);
    g_state.delivery.store(false, std::memory_order_relaxed);
    g_state.beta_ver.store(game::Opt().beta_features, std::memory_order_relaxed);
    g_state.im_the_cops.store(false, std::memory_order_relaxed);
    g_state.native_roadtrip.store(false, std::memory_order_relaxed);
    if (safe_mem::CanAccess(kNativeSpecialAddr, 4u)) kernel::W32(kNativeSpecialAddr, 0xFFFFFFFFu);
    if (safe_mem::CanAccess(kNativeHeadAddr, 4u)) kernel::W32(kNativeHeadAddr, 0xFFFFFFFFu);
    WriteByteFlag(kNativeNoDamageAddr, 0u);
    WriteByteFlag(kNativeFireHeadAddr, 0u);
    WriteByteFlag(kNativeHyperAgroAddr, 0u);
    WriteByteFlag(kUnlockAllCitiesFlag1, 0u);
    WriteByteFlag(kUnlockAllCitiesFlag2, 0u);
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

// Vehicle list entries at [0x00557EB0] (stride 0x28) store vehicle type_id at +0x08:
// 9 = copcar, 10 = copbike (matches native IsCopVehicle sub_00269CA0).
bool IsCopVehicleId(uint32_t veh_id) {
    const uint16_t count = safe_mem::Read16(kVehicleListCountAddr, 0u);
    const uint32_t arr = safe_mem::Read32(kVehicleListPtrAddr, 0u);
    if (!arr || veh_id >= count) return false;
    const uint32_t entry = arr + veh_id * 0x28u;
    const uint32_t type_id = safe_mem::Read32(entry + 0x08u, 0u);
    return type_id == 9u || type_id == 10u;
}

bool IsCopVehicleShowroomEntry(uint32_t car_entry_va) {
    if (!car_entry_va || !safe_mem::CanAccess(car_entry_va + 0xE3u, 2u)) return false;
    const std::string target = UpperTrim(safe_mem::ReadSanitizedCString(car_entry_va + 0xE3u, 32));
    if (target.empty()) return false;
    const uint16_t count = safe_mem::Read16(kVehicleListCountAddr, 0u);
    const uint32_t arr = safe_mem::Read32(kVehicleListPtrAddr, 0u);
    if (!arr || count == 0u || count > 512u) return false;
    for (uint16_t i = 0; i < count; ++i) {
        const uint32_t entry = arr + static_cast<uint32_t>(i) * 0x28u;
        if (!safe_mem::CanAccess(entry, 0x28u)) break;
        const uint32_t name_va = safe_mem::Read32(entry, 0u);
        if (!name_va) continue;
        if (UpperTrim(safe_mem::ReadSanitizedCString(name_va, 32)) == target) {
            const uint32_t type_id = safe_mem::Read32(entry + 0x08u, 0u);
            return type_id == 9u || type_id == 10u;
        }
    }
    return false;
}

// Native MC3 Zone-class check (matches sub_00269BA0 exactly):
// Vehicle table entries at [0x00557EB0] (stride 0x28):
//   +0x08 type_id: 0=Tuner, 1=Luxury, 2=Exotic, 3=SUV/Truck, 4=Muscle, 5=Chopper, 6=SportBike, 9=CopCar, 10=CopBike
//   +0x0E zone_override flag
// Zone cars: type_id in {0, 2, 6} or +0x0E != 0.
// Agro cars: type_id in {1, 3, 9} (and +0x0E == 0).
// Roar cars: type_id in {4, 5}.
bool IsVehicleInfoZoneClass(uint32_t entry_va) {
    if (!entry_va || !safe_mem::CanAccess(entry_va, 0x10u)) return false;
    if (safe_mem::Read8(entry_va + 0x0Eu, 0u) != 0u) return true;
    const uint32_t type_id = safe_mem::Read32(entry_va + 0x08u, 0xFFFFFFFFu);
    return (type_id == 0u || type_id == 2u || type_id == 6u);
}

bool IsVehicleIdZoneClass(uint32_t veh_id) {
    const uint16_t count = safe_mem::Read16(kVehicleListCountAddr, 0u);
    const uint32_t arr = safe_mem::Read32(kVehicleListPtrAddr, 0u);
    if (!arr || veh_id >= count) return false;
    return IsVehicleInfoZoneClass(arr + veh_id * 0x28u);
}

bool IsVehicleModelZoneClass(const std::string& model) {
    if (model.empty()) return false;
    const uint16_t count = safe_mem::Read16(kVehicleListCountAddr, 0u);
    const uint32_t arr = safe_mem::Read32(kVehicleListPtrAddr, 0u);
    if (!arr || count == 0u || count > 512u) return false;
    const std::string target = UpperTrim(model);
    for (uint16_t i = 0; i < count; ++i) {
        const uint32_t entry = arr + static_cast<uint32_t>(i) * 0x28u;
        if (!safe_mem::CanAccess(entry, 0x10u)) break;
        const uint32_t name_va = safe_mem::Read32(entry, 0u);
        if (!name_va) continue;
        if (UpperTrim(safe_mem::ReadSanitizedCString(name_va, 32)) == target) {
            return IsVehicleInfoZoneClass(entry);
        }
    }
    return false;
}

bool IsLocalCarZoneSpecial(uint32_t player_car) {
    const uint32_t cheat_spec = safe_mem::Read32(kNativeSpecialAddr, 0xFFFFFFFFu);
    if (cheat_spec != 0xFFFFFFFFu) {
        return cheat_spec == 0u;  // 0=Force Zone, 1=Force Agro, 2=Force Roar
    }
    if (player_car && safe_mem::CanAccess(player_car + 0xF8u, 4u)) {
        const int32_t stype = static_cast<int32_t>(safe_mem::Read32(player_car + 0xF8u, 0xFFFFFFFFu));
        if (stype == 0) return true;
        if (stype == 1 || stype == 2) return false;  // Agro or Roar
    }
    if (player_car && safe_mem::CanAccess(player_car + 0x10u, 4u)) {
        const uint32_t vdata = safe_mem::Read32(player_car + 0x10u, 0u);
        if (vdata && safe_mem::CanAccess(vdata + 0x04u, 4u)) {
            return IsVehicleIdZoneClass(safe_mem::Read32(vdata + 0x04u, 0xFFFFFFFFu));
        }
    }
    return false;
}

bool IsLocalPlayerDrivingCopVehicle() {
    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    const uint32_t local_player = car_mgr ? safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    const uint32_t vdata = local_player ? safe_mem::Read32(local_player + 0x10u, 0u) : 0u;
    if (!vdata || !safe_mem::CanAccess(vdata + 0x04u, 4u)) return false;
    return IsCopVehicleId(safe_mem::Read32(vdata + 0x04u, 0u));
}

void RestoreTrafficSettings();

bool IsNoTrafficEffective() {
    const bool local_nt = g_state.no_traffic.load(std::memory_order_relaxed);
    const bool in_public_cheat =
        game::Opt().online_mode && online::IsConnected() && (EffectiveOnlineRoom() == "PublicCheat");
    return online::GetEffectiveOnlineNoTraffic(local_nt, in_public_cheat);
}

void ApplyTrafficSettings() {
    static bool s_no_traffic_applied = false;
    if (!IsNoTrafficEffective()) {
        if (s_no_traffic_applied) {
            s_no_traffic_applied = false;
            RestoreTrafficSettings();
        }
        return;
    }
    if (!g_state.saved_traffic_valid) {
        const uint32_t t1 = safe_mem::Read32(kTrafficGlobal1, 4u);
        const uint32_t t2 = safe_mem::Read32(kTrafficGlobal2, 4u);
        g_state.saved_traffic_1 = t1 ? t1 : 4u;
        g_state.saved_traffic_2 = t2 ? t2 : 4u;
        g_state.saved_traffic_valid = true;
    }
    s_no_traffic_applied = true;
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

bool IsArcadeCheatEffective() {
    // In live multiplayer races, "arcade" is controlled strictly by the race room host:
    // if the host created an Arcade Mode race, powerups activate for everyone in that race;
    // otherwise guests' local "arcade" cheat has no effect.
    if (online::IsInOnlineRaceSession()) {
        return online::IsOnlineRaceArcadeMode();
    }
    if (!g_state.arcade_powerups.load(std::memory_order_relaxed)) return false;
    // In Online Career Cruise (multiplayer session), only the room/city host activates "arcade".
    if (game::Opt().online_mode && online::IsConnected() &&
        g_online_cruise_active.load(std::memory_order_relaxed)) {
        return online::IsBotAuthority();
    }
    return true;
}

void RestoreArcadeSettings();

void ApplyArcadeSettings() {
    if (!IsArcadeCheatEffective()) {
        RestoreArcadeSettings();
        return;
    }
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
    if (!IsArcadeCheatEffective()) return;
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
        case CheatId::ImTheCops:    return &g_state.im_the_cops;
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
    if (id == CheatId::BetaVer) {
        game::Opt().beta_features = on;
        app::Save();
        LOGI("[OK] cheats: %s -> %s (persisted)", GetCheatCodeName(id), on ? "ON" : "OFF");
        return true;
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
    {CollectBit::ImTheCops, app::rows::Kind::Value, kRowImTheCops, "Cop Cars in Career"},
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
            if (step != 0) {
                game::Opt().beta_features = g_state.beta_ver.load(std::memory_order_relaxed);
                app::Save();
            }
            return res;
        }
        case kRowImTheCops:
            return StepAtomicToggle(g_state.im_the_cops, step);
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

void SyncPersistedBetaCheat() {
    const bool on = game::Opt().beta_features;
    g_state.beta_ver.store(on, std::memory_order_relaxed);
    if (on) {
        RecordCollectedBit(CollectBit::BetaVer);
    }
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

bool IsLocalArcadeCheatEnabled() {
    return g_state.arcade_powerups.load(std::memory_order_relaxed);
}

bool HasGameplayCheatsActive() {
    if (g_state.full_throttle.load(std::memory_order_relaxed)) return true;
    if (g_state.no_traffic.load(std::memory_order_relaxed)) return true;
    // "arcade" (Career Powerups) is excluded from PublicCheat so players can host Arcade Mode races in Public.
    if (safe_mem::Read8(kNativeNoDamageAddr, 0u) != 0u) return true;
    if (safe_mem::Read8(kNativeHyperAgroAddr, 0u) != 0u) return true;
    if (safe_mem::Read32(kNativeSpecialAddr, 0xFFFFFFFFu) != 0xFFFFFFFFu) return true;
    return false;
}

bool IsPublicRoomName(const std::string& raw) {
    const std::string t = TrimString(raw);
    if (t.empty()) return true;
    return UpperTrim(t) == "PUBLIC";
}

std::string EffectiveOnlineRoom() {
    const std::string raw = TrimString(game::Opt().online_room);
    if (HasGameplayCheatsActive()) {
        // Lock players with active gameplay cheats out of the default Public room,
        // while still allowing them to join any custom-named room.
        if (IsPublicRoomName(raw)) {
            return "PublicCheat";
        }
        return raw;
    }
    if (IsPublicRoomName(raw)) {
        return {};
    }
    return raw;
}

uint64_t SteadyNowMs() {
    auto since = std::chrono::steady_clock::now().time_since_epoch();
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(since).count()) + 1u;
}

void NoteCityMapRendered() {
    g_city_map_render_ms.store(SteadyNowMs(), std::memory_order_relaxed);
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

bool IsNativeReplayPlaybackActive() {
    if (safe_mem::Read32(0x00534AC4u, 0u) != 0u && safe_mem::Read8(0x00534A9Cu, 0u) != 0u) {
        return true;
    }
    const uint32_t state_mgr = safe_mem::Read32(0x00557ED0u, 0u);
    if (state_mgr != 0u && safe_mem::CanAccess(state_mgr + 0x04u, 4u) &&
        safe_mem::Read32(state_mgr + 0x04u, 0u) == 0x03u) {
        return true;
    }
    return false;
}

bool IsLocalSpecialDisabledInOnlineRace() {
    if (!online::IsInOnlineRaceSession()) return false;
    if (online::IsOnlineRaceAllSpecialsDisabled()) return true;
    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    const uint32_t player_car = car_mgr ? safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    return IsLocalCarZoneSpecial(player_car);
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

    // Renderer latch: sub_000C4530 (Full City Map outer renderer) runs every frame while the map is up, including
    // paths that never call NavSys::SetOpen. Treat a recent map render as the map being open so the 3D world is
    // skipped and the map sprite batch applies. Disabled as soon as NavSys::SetOpen(false) fires so the map's
    // close fade does not keep the world hidden.
    if (!in_city_map && (app_state == 0x02u || app_state == 0x03u) &&
        game::cheats::g_city_map_latch_enabled.load(std::memory_order_relaxed)) {
        const uint64_t map_render_ms = game::cheats::g_city_map_render_ms.load(std::memory_order_relaxed);
        if (map_render_ms != 0u && now_ms >= map_render_ms && (now_ms - map_render_ms) < 250u) {
            in_city_map = true;
        }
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

    if ((app_state == 0x06u || app_state == 0x07u) && !in_save_screen) {
        online::NotifyMainMenuEntered(game::EffectiveOnlineServer(game::Opt()), EffectiveOnlineNickname());
    }

    bool has_nos = false;
    bool has_hydraulics = false;
    bool hydraulics_active = false;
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

        // Hydraulics: exact MC3D check (sub_001277C0 reads [vehHydraulics + 0x0C], active flag at +0x10).
        const uint32_t hyd = veh_phys ? safe_mem::Read32(veh_phys + 0x18Cu, 0u) : 0u;
        if (hyd && safe_mem::CanAccess(hyd + 0x0Cu, 8u)) {
            has_hydraulics = (safe_mem::Read8(hyd + 0x0Cu, 0u) != 0u);
            hydraulics_active = has_hydraulics && (safe_mem::Read32(hyd + 0x10u, 0u) != 0u);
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
            const bool special_blocked = IsLocalSpecialDisabledInOnlineRace();
            if (stype >= 0 && stype <= 2 && !special_blocked) {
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
    tel.has_hydraulics.store(has_hydraulics, std::memory_order_relaxed);
    tel.hydraulics_active.store(hydraulics_active, std::memory_order_relaxed);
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
                0x1Au,  // Hydraulics toggle (HYDRAULICS)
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

struct SavedGuestRegs {
    uint32_t esp, eax, ebx, ecx, edx, esi, edi, ebp;
    X86Xmm xmm[8];

    static SavedGuestRegs Save(const X86Context& ctx) {
        SavedGuestRegs s{ctx.esp, ctx.eax, ctx.ebx, ctx.ecx, ctx.edx, ctx.esi, ctx.edi, ctx.ebp, {}};
        std::memcpy(s.xmm, ctx.xmm, sizeof(s.xmm));
        return s;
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
        std::memcpy(ctx.xmm, xmm, sizeof(xmm));
    }
};

struct HijackedAmbientCar {
    uint32_t player_id = 0u;
    uint32_t slot_idx = 0u;
    bool is_racer = false;              // true = tuned mcRacer (vehCar) race car; false = ambient city car fallback
    uint32_t amb_va = 0u;               // mcRacer* when is_racer, aiVehicleAmbient* when !is_racer
    uint32_t veh_car_va = 0u;           // vehCar* when is_racer
    uint32_t veh_mat_va = 0u;           // phInst/vehMat* when is_racer
    float smoothed_mat34[12]{};
    float smoothed_vel[3]{};
    bool initialized = false;
    bool native_ai_driven = false;      // true for --autobot on physics authority: MC3 native AI drives on real roads
    bool host_static_anchored = false;  // true for --bot on physics authority: parked on real road with gravity
    bool grounded = false;
    bool nos_fx_active = false;
    bool horn_fx_active = false;
    bool headlight_fx_active = false;
    bool siren_fx_active = false;
    bool hydraulics_fx_active = false;
    bool brake_fx_active = false;
    bool brake_fx_inited = false;
    float last_steer = 0.0f;
    float last_throttle = 0.0f;
    float last_brake = 0.0f;
    float last_handbrake = 0.0f;
    bool last_braking = false;
    bool ghost_active = false;
    bool occluded_state = false;
    uint8_t occluded_streak = 0u;
    float vel_y = 0.0f;
    uint64_t crash_start_ms = 0ull;
    uint64_t last_update_ms = 0ull;
    uint64_t last_seen_peer_ms = 0ull;
};

constexpr uint32_t kAmbientStride = 0x21Cu;
constexpr uint32_t kRacerStride = 0x43Cu;
constexpr uint32_t kRacerMgrGlobalPtr = 0x00534074u;
constexpr uint32_t kPhLevelGlobalPtr = 0x005580F0u;
constexpr uint32_t kRenderVisGridPtr = 0x005587D8u;
constexpr float kMaxArrowCullDistM = 128.0f;
constexpr float kMaxArrowCullDistSq = kMaxArrowCullDistM * kMaxArrowCullDistM;

std::mutex g_remote_cars_mu;
std::unordered_map<uint32_t, HijackedAmbientCar> g_peer_cars;  // player_id -> hijacked mcRacer or ambient car
std::unordered_map<uint32_t, uint32_t> g_amb_to_peer;          // amb_va -> player_id (ambient cars only)
std::unordered_map<uint32_t, uint32_t> g_racer_to_peer;        // racer_va -> player_id (mcRacer race cars)
std::atomic<bool> g_has_hijacked_cars{false};
std::atomic<bool> g_online_cruise_active{false};

bool IsOnlineCruiseActive() {
    return game::Opt().online_mode && g_online_cruise_active.load(std::memory_order_relaxed);
}
std::atomic<float> g_online_local_zone_scale_atomic{1.0f};
std::atomic<bool> g_local_car_valid{false};
std::atomic<float> g_local_car_x{0.0f};
std::atomic<float> g_local_car_y{0.0f};
std::atomic<float> g_local_car_z{0.0f};

void WriteGuestFloat(uint32_t va, float v);
uint32_t FloatToBits(float v);

// Extra same-class MC3 race cars (mcRacer / vehCar) injected into Career Cruise mcRacerManager
// so online bots and remote players ALWAYS drive real tuned MC3 cars even when 0-3 Hookmen exist!
struct OnlineCruiseRacerPatch {
    bool active = false;
    bool is_online_race_session = false;
    uint32_t ev_va = 0u;
    uint32_t cfg_va = 0u;
    uint32_t orig_count = 0u;
    uint32_t online_slot_start = 0u;
    uint32_t total_count = 0u;
    uint32_t orig_opps_va = 0u;
    uint32_t orig_stats_va = 0u;
    uint8_t orig_has_opp = 0u;
    uint32_t alloc_opps_raw_va = 0u;
    uint32_t alloc_vdata_va = 0u;
    uint32_t alloc_stats_raw_va = 0u;
    std::string local_player_model;
    std::string slot_models[32];
    bool slot_is_suv[32]{};
    uint8_t slot_paint_finish[32]{};
    uint8_t slot_paint_color[32]{};
    uint16_t slot_rim_id[32]{};
    std::string slot_custom_b64[32];
    std::string slot_partial_sig[32];
    bool slot_visual_pending[32]{};
    bool slot_visual_needs_bodykit[32]{};
    bool slot_masks_inited[32]{};
    uint32_t slot_visual_dirty_mask[32]{};
    std::string slot_applied_name[32];
};
OnlineCruiseRacerPatch g_online_racer_patch{};

float ReadGuestFloat(uint32_t va, float fallback = 0.0f) {
    if (!va || !safe_mem::CanAccess(va, 4u)) return fallback;
    const uint32_t bits = safe_mem::Read32(va, 0u);
    float v = fallback;
    std::memcpy(&v, &bits, sizeof(float));
    return std::isfinite(v) ? v : fallback;
}

bool IsPlayableModelInTable(const std::string& model) {
    if (model.size() < 4 || model.size() > 21) return false;
    if (model.rfind("va_", 0) == 0) return false;
    const uint32_t veh_table = safe_mem::Read32(0x00557EB0u, 0u);
    const uint16_t veh_total = safe_mem::Read16(0x00557EB4u, 0u);
    if (!veh_table || veh_total == 0u || veh_total > 512u) return false;
    for (uint16_t i = 0; i < veh_total; ++i) {
        const uint32_t info = veh_table + static_cast<uint32_t>(i) * 0x28u;
        if (!safe_mem::CanAccess(info, 0x28u)) break;
        const uint32_t name_va = safe_mem::Read32(info, 0u);
        if (!name_va) continue;
        if (safe_mem::ReadSanitizedCString(name_va, 22) == model) {
            return true;
        }
    }
    return false;
}

uint32_t GuestMalloc(X86Context& ctx, uint8_t* base, uint32_t size) {
    if (size == 0u) return 0u;
    const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
    const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
    if (scratch_va < 0x10000u || !safe_mem::CanAccess(scratch_va - 256u, 384u)) return 0u;
    ctx.esp = scratch_va;
    X86_PUSH32(size);
    X86_PUSH32(0u);
    sub_001B3B90(ctx, base);
    const uint32_t ptr = ctx.eax;
    saved.Restore(ctx);
    return ptr;
}

void GuestFree(X86Context& ctx, uint8_t* base, uint32_t ptr) {
    if (!ptr) return;
    const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
    const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
    if (scratch_va < 0x10000u || !safe_mem::CanAccess(scratch_va - 256u, 384u)) return;
    ctx.esp = scratch_va;
    X86_PUSH32(ptr);
    X86_PUSH32(0u);
    sub_001B3C00(ctx, base);
    saved.Restore(ctx);
}

void ResetOnlineExtraSlotTable();
void MarkOnlineExtraSlotsSleeping();
void RefreshOnlineExtraSlotTable();
bool IsModelSuvOrHeavyLuxury(const std::string& model);
uint8_t ComputeDynamicAmbientRemoteLod(float dist_player, float remote_speed_kmh);

std::atomic<uint64_t> g_online_ics_sync_count{0};
std::atomic<uint64_t> g_online_collider_skip_count{0};
std::atomic<uint64_t> g_online_dmg_clamp_count{0};
std::atomic<uint64_t> g_online_up_anomaly_count{0};

void ResetOptionalRaceRoomUiState(X86Context& ctx, uint8_t* base);

// Set MC3's native mcRacerStats display name ([ev+0x658] + slot*0x60, vtable 0x004698F8, SetName sub_001CA410)
// so Race Finish / Standings / Results tables show real online player nicknames instead of random AI bot names!
void SetRacerStatsDisplayName(X86Context& ctx, uint8_t* base, uint32_t stats_arr_va,
                              uint32_t slot, uint32_t total_count, const std::string& nickname) {
    if (!base || !stats_arr_va || slot >= 32u || slot >= total_count || nickname.empty()) return;
    if (g_online_racer_patch.slot_applied_name[slot] == nickname) return;
    const uint32_t st_va = stats_arr_va + slot * 0x60u;
    if (!safe_mem::CanAccess(st_va, 0x60u)) return;

    const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
    const uint32_t buf_va = (saved.esp - 160u) & ~0xFu;
    const uint32_t scratch_va = (buf_va - 64u) & ~0xFu;
    if (scratch_va >= 0x10000u && safe_mem::CanAccess(scratch_va - 256u, 512u)) {
        const size_t max_chars = 31u;
        size_t wlen = 0u;
        for (size_t i = 0u; i < nickname.size() && wlen < max_chars; ++i) {
            const unsigned char ch = static_cast<unsigned char>(nickname[i]);
            if (ch >= 0x20u && ch <= 0x7Eu) {
                kernel::W16(buf_va + static_cast<uint32_t>(wlen * 2u), static_cast<uint16_t>(ch));
                ++wlen;
            }
        }
        kernel::W16(buf_va + static_cast<uint32_t>(wlen * 2u), 0u);
        if (wlen > 0u) {
            ctx.esp = scratch_va;
            X86_PUSH32(buf_va);
            ctx.ecx = st_va;
            X86_PUSH32(0u);
            sub_001CA410(ctx, base);
            g_online_racer_patch.slot_applied_name[slot] = nickname;
        }
    }
    saved.Restore(ctx);
}

void CleanupOnlineCruiseRacerPatch(X86Context& ctx, uint8_t* base) {
    ResetOptionalRaceRoomUiState(ctx, base);
    ResetOnlineExtraSlotTable();
    if (!g_online_racer_patch.active) return;
    const OnlineCruiseRacerPatch p = g_online_racer_patch;
    g_online_racer_patch = OnlineCruiseRacerPatch{};
    // Free any mcRacerStats UTF-16 display name strings allocated via sub_001CA410 before freeing new_stats_raw_va.
    if (p.alloc_stats_raw_va != 0u && p.total_count > p.online_slot_start && p.total_count <= 32u) {
        const uint32_t stats_arr_va = p.alloc_stats_raw_va + 4u;
        for (uint32_t slot = p.online_slot_start; slot < p.total_count; ++slot) {
            const uint32_t st_va = stats_arr_va + slot * 0x60u;
            if (!safe_mem::CanAccess(st_va, 0x60u)) continue;
            if (safe_mem::Read32(st_va + 0x5Cu, 0u) != 0u) {
                const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
                const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
                if (scratch_va >= 0x10000u && safe_mem::CanAccess(scratch_va - 256u, 384u)) {
                    ctx.esp = scratch_va;
                    X86_PUSH32(0u);
                    ctx.ecx = st_va;
                    X86_PUSH32(0u);
                    sub_001CA410(ctx, base);
                }
                saved.Restore(ctx);
            }
        }
    }
    if (p.ev_va != 0u && safe_mem::CanAccess(p.ev_va, 0x660u)) {
        kernel::W32(p.ev_va + 0x18u, p.orig_count);
        kernel::W32(p.ev_va + 0x2Cu, p.orig_opps_va);
        kernel::W32(p.ev_va + 0x658u, p.orig_stats_va);
    }
    if (p.cfg_va != 0u && safe_mem::CanAccess(p.cfg_va + 0x10Du, 1u)) {
        WriteByteFlag(p.cfg_va + 0x10Du, p.orig_has_opp);
    }
    if (p.alloc_opps_raw_va != 0u) GuestFree(ctx, base, p.alloc_opps_raw_va);
    if (p.alloc_vdata_va != 0u) GuestFree(ctx, base, p.alloc_vdata_va);
    if (p.alloc_stats_raw_va != 0u) GuestFree(ctx, base, p.alloc_stats_raw_va);
}

bool IsOnlineExtraRacerPtr(uint32_t racer_va) {
    if (!g_online_racer_patch.active || !racer_va) return false;
    const uint32_t city_mgr = safe_mem::Read32(0x00533E24u, 0u);
    const uint32_t cur_ev = (city_mgr && safe_mem::CanAccess(city_mgr, 0x08u))
                                ? safe_mem::Read32(city_mgr + 0x04u, 0u)
                                : 0u;
    if (cur_ev != g_online_racer_patch.ev_va || !cur_ev || !safe_mem::CanAccess(cur_ev, 0x20u)) return false;
    const uint32_t ev_mode = safe_mem::Read32(cur_ev + 0x10u, 0u);
    if (ev_mode != 1u && !online::IsInOnlineRaceSession()) return false;
    const uint32_t safe_first_slot =
        g_online_racer_patch.is_online_race_session
            ? g_online_racer_patch.online_slot_start
            : std::max(g_online_racer_patch.orig_count,
                       safe_mem::Read32(cur_ev + 0x18u, g_online_racer_patch.orig_count));
    const uint32_t roam_mgr = safe_mem::Read32(kRacerMgrGlobalPtr, 0u);
    if (!roam_mgr) return false;
    const int32_t count = static_cast<int32_t>(safe_mem::Read32(roam_mgr, 0u));
    const uint32_t entries = safe_mem::Read32(roam_mgr + 0x08u, 0u);
    if (count <= 0 || count > 32 || !entries) return false;
    if (racer_va < entries) return false;
    const uint32_t off = racer_va - entries;
    if ((off % kRacerStride) != 0u) return false;
    const uint32_t slot = off / kRacerStride;
    return (slot >= safe_first_slot && slot < static_cast<uint32_t>(count));
}

void PrepareOnlineCruiseRacers(X86Context& ctx, uint8_t* base) {
    CleanupOnlineCruiseRacerPatch(ctx, base);
    if (!game::Opt().online_mode) return;
    if (IsNativeReplayPlaybackActive()) return;  // Never modify race roster during native Replay playback
    if (safe_mem::Read32(0x0053F2D4u, 0u) != 2u) return;  // Career mode only

    const uint32_t cfg = safe_mem::Read32(0x0053F2E0u, 0u);
    const uint32_t city_mgr = safe_mem::Read32(0x00533E24u, 0u);
    if (!cfg || !city_mgr || !safe_mem::CanAccess(cfg, 0x140u) || !safe_mem::CanAccess(city_mgr, 0x10u)) return;
    const uint32_t ev = safe_mem::Read32(city_mgr + 0x04u, 0u);
    if (!ev || !safe_mem::CanAccess(ev, 0x660u)) return;
    const uint32_t ev_mode = safe_mem::Read32(ev + 0x10u, 0u);
    const bool is_online_race_session = (ev_mode != 1u && online::IsInOnlineRaceSession());
    if (ev_mode != 1u && !is_online_race_session) return;  // Cruise mode or launched online optional race only

    const uint8_t orig_has_opp = safe_mem::Read8(cfg + 0x10Du, 0u);
    const uint32_t orig_count = safe_mem::Read32(ev + 0x18u, 0u);
    const uint32_t orig_opps = safe_mem::Read32(ev + 0x2Cu, 0u);
    const uint32_t orig_stats = safe_mem::Read32(ev + 0x658u, 0u);
    if (orig_count > 16u) return;

    // Dynamically size dedicated online-only same-class MC3 race cars based on LIVE Career Challenger count (orig_count)
    // and player count so completing/unlocking Career Challengers NEVER overflows MC3's 10-car sub_0002FC80 stack buffer
    // ([esp+0x9C..0xC3] = 10 slots total = num_players + orig_count + extra_count <= 10) and NEVER hijacks Challengers!
    const uint32_t cfg_players = safe_mem::Read32(cfg + 0x4Cu, 1u);
    const uint32_t num_players = std::clamp<uint32_t>(cfg_players > 0u ? cfg_players : 1u, 1u, 4u);
    const uint32_t max_total_racers = (num_players < 10u) ? (10u - num_players) : 0u;
    const uint32_t player_limit = std::clamp<uint32_t>(game::Opt().online_player_limit, 2u, 32u);

    // In 2+ player online races, DISABLE ALL stock MC3 AI bots (effective_orig_count = 0) and spawn ONLY
    // the exact number of joined remote human players on the start grid! This keeps multiplayer races 100%
    // human-vs-human AND prevents heap OOM crashes from stacking AI bots + online cars together.
    const uint32_t effective_orig_count = is_online_race_session ? 0u : orig_count;
    const uint32_t max_online_extra =
        (effective_orig_count < max_total_racers) ? (max_total_racers - effective_orig_count) : 0u;
    uint32_t extra_count = 0u;
    if (is_online_race_session) {
        const uint32_t other_humans = static_cast<uint32_t>(online::GetOnlineRaceOtherPlayerCount());
        const uint32_t desired_humans = (other_humans > 0u) ? other_humans : 1u;
        extra_count = std::min<uint32_t>(desired_humans, std::min<uint32_t>(player_limit, max_online_extra));
    } else {
        extra_count = std::min<uint32_t>(player_limit, max_online_extra);
    }

    // Guard MC3's resource heap ([0x0052B488] sysMemSimpleAllocator: +0x0C cap, +0x10 used):
    // With our 128 MB Android DevKit RAM + 96 MB main heap upgrade, MC3 has ~55 MB free here, allowing
    // every single online slot (up to 9 racers) to load its real unique car model + full bodykits/vinyls!
    // Keep conservative safety thresholds in case a device/city ever runs tight.
    uint32_t heap_free_bytes = 0u;
    uint32_t max_unique_extra_models = extra_count;
    const uint32_t sys_alloc = safe_mem::Read32(0x0052B488u, 0u);
    if (sys_alloc && safe_mem::CanAccess(sys_alloc, 0x18u)) {
        const uint32_t heap_cap = safe_mem::Read32(sys_alloc + 0x0Cu, 0u);
        const uint32_t heap_used = safe_mem::Read32(sys_alloc + 0x10u, 0u);
        if (heap_cap > heap_used) {
            heap_free_bytes = heap_cap - heap_used;
            const uint32_t min_city_load_reserve =
                is_online_race_session ? (1536u * 1024u) : (2200u * 1024u);
            const uint32_t bytes_per_unique_car =
                is_online_race_session ? (1150u * 1024u) : (1250u * 1024u);
            if (heap_free_bytes <= min_city_load_reserve) {
                // Critically tight heap: reuse already-loaded player_model (with distinct stock paint) to prevent OOM.
                max_unique_extra_models = 0u;
                extra_count = std::min<uint32_t>(extra_count, 3u);
            } else {
                const uint32_t budget_models = (heap_free_bytes - min_city_load_reserve) / bytes_per_unique_car;
                const uint32_t cap_models = (heap_free_bytes >= 12u * 1024u * 1024u) ? extra_count : 3u;
                max_unique_extra_models = std::min<uint32_t>(cap_models, std::max<uint32_t>(1u, budget_models));
                if (!is_online_race_session) {
                    if (heap_free_bytes < 7u * 1024u * 1024u) {
                        extra_count = std::min<uint32_t>(extra_count, 4u);
                    } else if (heap_free_bytes < 14u * 1024u * 1024u) {
                        extra_count = std::min<uint32_t>(extra_count, 5u);
                    }
                }
            }
        }
    }
    if (extra_count == 0u) return;
    const uint32_t target_count = effective_orig_count + extra_count;

    // Determine the player's current vehicle class & category (car vs bike)
    const uint32_t player_vdata = safe_mem::Read32(cfg + 0x120u, 0u);
    if (!player_vdata || !safe_mem::CanAccess(player_vdata, 0x108u)) return;
    online::VehicleAppearance local_veh{};
    if (!game::online_visuals::ReadAppearanceFromVData(player_vdata, local_veh)) return;
    const std::string& player_model = local_veh.model;
    online::SetLocalVehicleInfo(local_veh);

    // Gather already-known same-room peers' car models & paint (e.g. when launching a multiplayer race
    // from an already-joined room — never prefetch/download all players before joining a room!).
    std::vector<online::VehicleAppearance> peer_veh_targets;
    {
        std::vector<online::VehicleAppearance> raw_peer_vehs;
        online::CollectKnownPeerVehicles(raw_peer_vehs);
        for (const auto& pv : raw_peer_vehs) {
            if (IsPlayableModelInTable(pv.model)) {
                peer_veh_targets.push_back(pv);
            }
        }
    }

    uint32_t player_class = 0u;
    bool player_is_bike = false;
    {
        const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
        const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
        if (scratch_va >= 0x10000u && safe_mem::CanAccess(scratch_va - 256u, 384u)) {
            ctx.esp = scratch_va;
            ctx.ecx = player_vdata;
            X86_PUSH32(0u);
            sub_00272FA0(ctx, base);
            const uint32_t pinfo = ctx.eax;
            if (pinfo && safe_mem::CanAccess(pinfo, 0x28u)) {
                player_class = safe_mem::Read32(pinfo + 0x04u, 0u);
                const uint32_t ptype = safe_mem::Read32(pinfo + 0x08u, 0u);
                player_is_bike = (ptype == 9u || ptype == 10u);
            }
        }
        saved.Restore(ctx);
    }

    // Collect playable MC3 race cars matching the player's exact class & car/bike category
    std::vector<std::string> candidates;
    std::vector<std::string> fallback_same_class;
    const uint32_t veh_table = safe_mem::Read32(0x00557EB0u, 0u);
    const uint16_t veh_total = safe_mem::Read16(0x00557EB4u, 0u);
    if (veh_table && veh_total > 0u && veh_total <= 512u) {
        for (uint16_t i = 0; i < veh_total; ++i) {
            const uint32_t info = veh_table + static_cast<uint32_t>(i) * 0x28u;
            if (!safe_mem::CanAccess(info, 0x28u)) break;
            if (safe_mem::Read8(info + 0x14u, 1u) != 0u) continue;  // skip hidden/special/non-playable
            const uint32_t name_va = safe_mem::Read32(info, 0u);
            if (!name_va) continue;
            const std::string name = safe_mem::ReadSanitizedCString(name_va, 22);
            if (name.size() < 4 || name.size() > 21) continue;
            if (name.rfind("va_", 0) == 0 || name.rfind("vp_cop", 0) == 0 || name.rfind("vp_pol", 0) == 0) continue;
            const uint32_t vclass = safe_mem::Read32(info + 0x04u, 0xFFFFFFFFu);
            const uint32_t vtype = safe_mem::Read32(info + 0x08u, 0u);
            const bool is_bike = (vtype == 9u || vtype == 10u);
            if (vclass == player_class) {
                fallback_same_class.push_back(name);
                if (is_bike == player_is_bike) {
                    candidates.push_back(name);
                }
            }
        }
    }
    if (candidates.empty()) candidates = fallback_same_class;
    if (candidates.empty()) candidates.push_back(player_model);

    // Allocate expanded [ev + 0x2C] (0x88-byte opponents) and [ev + 0x658] (0x60-byte mcRacerStats),
    // both prefixed with MSVC new[] 4-byte element-count cookies to match MC3's native layout.
    const uint32_t opps_bytes = 4u + target_count * 0x88u;
    const uint32_t stats_bytes = 4u + target_count * 0x60u;
    const uint32_t new_opps_raw_va = GuestMalloc(ctx, base, opps_bytes);
    const uint32_t new_vdata_va = (extra_count > 0u) ? GuestMalloc(ctx, base, extra_count * 0x108u) : 0u;
    const uint32_t new_stats_raw_va = GuestMalloc(ctx, base, stats_bytes);
    if (!new_opps_raw_va || !new_stats_raw_va || (extra_count > 0u && !new_vdata_va) ||
        !safe_mem::CanAccess(new_opps_raw_va, opps_bytes) ||
        !safe_mem::CanAccess(new_stats_raw_va, stats_bytes) ||
        (extra_count > 0u && !safe_mem::CanAccess(new_vdata_va, extra_count * 0x108u))) {
        if (new_opps_raw_va) GuestFree(ctx, base, new_opps_raw_va);
        if (new_vdata_va) GuestFree(ctx, base, new_vdata_va);
        if (new_stats_raw_va) GuestFree(ctx, base, new_stats_raw_va);
        return;
    }

    kernel::W32(new_opps_raw_va, target_count);
    const uint32_t new_opps_va = new_opps_raw_va + 4u;
    std::memset(base + new_opps_va, 0, target_count * 0x88u);
    if (effective_orig_count > 0u && orig_opps != 0u && safe_mem::CanAccess(orig_opps, effective_orig_count * 0x88u)) {
        std::memcpy(base + new_opps_va, base + orig_opps, effective_orig_count * 0x88u);
    }

    // Expand ev->m_pRacerStats ([ev + 0x658], stride 0x60, vtable 0x004698F8) so sub_001D1870 (mcRace::Reset),
    // sub_001CC6B9, and sub_001E02A4 stay strictly in-bounds across all roam_mgr->count (target_count) racers!
    kernel::W32(new_stats_raw_va, target_count);
    const uint32_t new_stats_va = new_stats_raw_va + 4u;
    std::memset(base + new_stats_va, 0, target_count * 0x60u);
    if (effective_orig_count > 0u && orig_stats != 0u && safe_mem::CanAccess(orig_stats, effective_orig_count * 0x60u)) {
        std::memcpy(base + new_stats_va, base + orig_stats, effective_orig_count * 0x60u);
    }
    const uint32_t neg_one_bits = safe_mem::Read32(0x00448DF4u, FloatToBits(-1.0f));
    for (uint32_t slot = effective_orig_count; slot < target_count; ++slot) {
        const uint32_t st = new_stats_va + slot * 0x60u;
        kernel::W32(st + 0x00u, 0x004698F8u);  // mcRacerStats vtable (verified from sub_001D2D90 @ 001D3704)
        WriteByteFlag(st + 0x07u, 1u);
        kernel::W32(st + 0x0Cu, neg_one_bits);
        kernel::W32(st + 0x24u, neg_one_bits);
        kernel::W32(st + 0x28u, neg_one_bits);
        kernel::W32(st + 0x2Cu, neg_one_bits);
        kernel::W16(st + 0x34u, 0xFFFFu);
        kernel::W32(st + 0x3Cu, neg_one_bits);
        kernel::W32(st + 0x40u, neg_one_bits);
    }

    // Construct clean same-class mcVehicleData + roaming Hookman/Cruise AI entries for extra slots
    // (prioritizing known online peers' exact car models & paint when already present in the city,
    // while capping unique extra models to max_unique_extra_models so MC3's fixed Xbox heap never OOMs).
    // NEVER clone local_veh.custom_b64 onto extra slots, and prefer distinct car models != player_model
    // so remote players never appear as identical clones of the local player's customized car!
    std::vector<std::string> distinct_candidates;
    distinct_candidates.reserve(candidates.size());
    for (const auto& c : candidates) {
        if (c != player_model) {
            distinct_candidates.push_back(c);
        }
    }
    if (distinct_candidates.empty()) {
        distinct_candidates = candidates;
    }

    std::vector<std::string> unique_extra_models;
    auto is_model_loaded = [&](const std::string& m) -> bool {
        if (m == player_model) return true;
        return std::find(unique_extra_models.begin(), unique_extra_models.end(), m) != unique_extra_models.end();
    };
    const bool keep_stock_player_model_last_slot =
        (!is_online_race_session && extra_count >= 3u && max_unique_extra_models >= 2u &&
         peer_veh_targets.size() + 1u < extra_count);
    for (uint32_t e = 0; e < extra_count; ++e) {
        const uint32_t slot = effective_orig_count + e;
        const uint32_t vdata_va = new_vdata_va + e * 0x108u;
        const uint32_t opp_va = new_opps_va + slot * 0x88u;

        std::string model;
        std::string custom_b64;
        uint32_t paint_finish = (e + 1u) & 1u;
        uint32_t paint_color = (local_veh.paint_color + e * 2u + 1u) % 7u;
        uint32_t rim_id = 0u;
        if (e < peer_veh_targets.size()) {
            const std::string& pm = peer_veh_targets[e].model;
            if (is_model_loaded(pm) || unique_extra_models.size() < max_unique_extra_models) {
                model = pm;
                paint_finish = peer_veh_targets[e].paint_finish;
                paint_color = peer_veh_targets[e].paint_color;
                rim_id = peer_veh_targets[e].rim_id;
                custom_b64 = peer_veh_targets[e].custom_b64;
            } else {
                model = unique_extra_models.empty()
                            ? player_model
                            : unique_extra_models[e % unique_extra_models.size()];
                paint_finish = peer_veh_targets[e].paint_finish;
                paint_color = peer_veh_targets[e].paint_color;
            }
        } else if (keep_stock_player_model_last_slot && (e + 1u == extra_count)) {
            // Keep one clean STOCK player_model slot (distinct neutral paint, NEVER local_veh.custom_b64)
            // so if a friend actually drives the same car model, SyncLiveRemoteSlotVData applies THEIR mods!
            model = player_model;
        } else {
            const std::string& cand = distinct_candidates[(e * 3u + 1u) % distinct_candidates.size()];
            if (is_model_loaded(cand) || unique_extra_models.size() < max_unique_extra_models) {
                model = cand;
            } else {
                model = unique_extra_models.empty()
                            ? player_model
                            : unique_extra_models[e % unique_extra_models.size()];
            }
        }
        if (!is_model_loaded(model)) {
            unique_extra_models.push_back(model);
        }

        std::memset(base + vdata_va, 0, 0x108u);
        {
            const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
            const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
            if (scratch_va >= 0x10000u && safe_mem::CanAccess(scratch_va - 256u, 384u)) {
                ctx.esp = scratch_va;
                ctx.ecx = vdata_va;
                X86_PUSH32(0u);
                sub_00271D20(ctx, base);
            }
            saved.Restore(ctx);
        }
        // Write NUL-terminated model name at +0xE3 (max 22 bytes)
        std::memset(base + vdata_va + 0xE3u, 0, 22u);
        const size_t nlen = std::min<size_t>(model.size(), 21u);
        std::memcpy(base + vdata_va + 0xE3u, model.data(), nlen);

        // Apply full mcVehicleData customization blob (+0x08..+0xE2 and +0xF9..+0x107: paint/pearl/brightness,
        // rims/wheel size/tires/brakes, bodykits/bumpers/hoods/spoilers/exhausts, vinyls/decals, neon, tint,
        // hydraulics, plate) when "Show player modifications" is ON; otherwise keep stock geometry + paint.
        const bool show_mods = game::Opt().online_show_mods;
        const bool applied_custom =
            game::online_visuals::ApplyCustomBlobToVData(base, vdata_va, custom_b64);
        if (!applied_custom) {
            const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
            const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
            if (scratch_va >= 0x10000u && safe_mem::CanAccess(scratch_va - 256u, 384u)) {
                ctx.esp = scratch_va;
                X86_PUSH32(0u);
                X86_PUSH32(paint_finish);
                X86_PUSH32(0u);
                X86_PUSH32(4u);
                ctx.ecx = vdata_va;
                X86_PUSH32(0u);
                sub_00272020(ctx, base);

                ctx.esp = scratch_va;
                X86_PUSH32(0u);
                X86_PUSH32(paint_color);
                X86_PUSH32(0u);
                X86_PUSH32(5u);
                ctx.ecx = vdata_va;
                X86_PUSH32(0u);
                sub_00272020(ctx, base);

                if (show_mods && rim_id > 0u) {
                    for (uint32_t axle = 0u; axle < 2u; ++axle) {
                        ctx.esp = scratch_va;
                        X86_PUSH32(0u);
                        X86_PUSH32(rim_id);
                        X86_PUSH32(axle);
                        X86_PUSH32(1u);
                        ctx.ecx = vdata_va;
                        X86_PUSH32(0u);
                        sub_00272020(ctx, base);
                    }
                }
            }
            saved.Restore(ctx);
        }
        if (slot < 32u) {
            g_online_racer_patch.slot_models[slot] = model;
            g_online_racer_patch.slot_is_suv[slot] = IsModelSuvOrHeavyLuxury(model);
            g_online_racer_patch.slot_paint_finish[slot] = static_cast<uint8_t>(paint_finish & 0xFFu);
            g_online_racer_patch.slot_paint_color[slot] = static_cast<uint8_t>(paint_color & 0xFFu);
            g_online_racer_patch.slot_rim_id[slot] = static_cast<uint16_t>(rim_id & 0xFFFFu);
            g_online_racer_patch.slot_custom_b64[slot] = applied_custom ? custom_b64 : std::string{};
            g_online_racer_patch.slot_partial_sig[slot].clear();
            g_online_racer_patch.slot_visual_pending[slot] = false;
            g_online_racer_patch.slot_visual_needs_bodykit[slot] = false;
            g_online_racer_patch.slot_masks_inited[slot] = false;
            g_online_racer_patch.slot_visual_dirty_mask[slot] = 0u;
        }

        if (orig_count > 0u && orig_opps != 0u) {
            const uint32_t tmpl_opp = orig_opps + (is_online_race_session ? (e % orig_count) * 0x88u : 0u);
            if (safe_mem::CanAccess(tmpl_opp, 0x88u)) {
                std::memcpy(base + opp_va, base + tmpl_opp, 0x88u);
            }
        } else {
            // Mirror MC3's exact native opponent constructor (sub_001D2D90 @ 001D3550..001D3617)
            // so cities with 0 remaining Career Challengers (after completing all challengers) spawn cleanly!
            const uint32_t neg_bits = safe_mem::Read32(0x00448DF4u, FloatToBits(-1.0f));
            const uint32_t one_bits = safe_mem::Read32(0x00447C1Cu, FloatToBits(1.0f));
            WriteByteFlag(opp_va + 0x01u, 1u);
            WriteByteFlag(opp_va + 0x08u, 0xFFu);
            WriteByteFlag(opp_va + 0x09u, 1u);
            kernel::W32(opp_va + 0x0Cu, one_bits);
            std::memset(base + opp_va + 0x50u, 0xFF, 10u);
            for (uint32_t off : {0x14u, 0x18u, 0x1Cu, 0x20u, 0x24u, 0x28u, 0x2Cu, 0x30u, 0x34u,
                                 0x68u, 0x6Cu, 0x70u, 0x74u, 0x78u, 0x7Cu, 0x80u, 0x84u}) {
                kernel::W32(opp_va + off, neg_bits);
            }
            WriteGuestFloat(opp_va + 0x38u, 12.0f * float(e + 1u));
            WriteGuestFloat(opp_va + 0x3Cu, 5.0f);
            WriteGuestFloat(opp_va + 0x40u, 12.0f * float(e + 1u));
            WriteGuestFloat(opp_va + 0x44u, 0.0f);
        }
        // In Career Cruise, use aiBase free-roam cruiser AI (type 3) instead of type 2 (aiPolice!).
        // In 2+ player online races, preserve the copied race opponent type from orig_opps (type 0) so
        // MC3's race grid, checkpoints, standings & finish screen treat them as real race competitors!
        if (!is_online_race_session || orig_count == 0u || orig_opps == 0u) {
            WriteByteFlag(opp_va + 0x00u, is_online_race_session ? 0u : 3u);
        }
        for (uint32_t flag_off = 0x02u; flag_off <= 0x07u; ++flag_off) {
            WriteByteFlag(opp_va + flag_off, 0u);
        }
        kernel::W32(opp_va + 0x64u, vdata_va);

        // Pre-populate mcRacerStats native display name with the known peer's real online nickname
        // so MC3's mcRace::AssignRacerNames (001D1694) skips generating random AI bot names!
        if (is_online_race_session && e < peer_veh_targets.size() && !peer_veh_targets[e].nickname.empty()) {
            SetRacerStatsDisplayName(ctx, base, new_stats_va, slot, target_count, peer_veh_targets[e].nickname);
        }
    }

    WriteByteFlag(cfg + 0x10Du, 1u);
    kernel::W32(ev + 0x18u, target_count);
    kernel::W32(ev + 0x2Cu, new_opps_va);
    kernel::W32(ev + 0x658u, new_stats_va);

    g_online_racer_patch.active = true;
    g_online_racer_patch.is_online_race_session = is_online_race_session;
    g_online_racer_patch.ev_va = ev;
    g_online_racer_patch.cfg_va = cfg;
    g_online_racer_patch.orig_count = orig_count;
    g_online_racer_patch.online_slot_start = effective_orig_count;
    g_online_racer_patch.total_count = target_count;
    g_online_racer_patch.orig_opps_va = orig_opps;
    g_online_racer_patch.orig_stats_va = orig_stats;
    g_online_racer_patch.orig_has_opp = orig_has_opp;
    g_online_racer_patch.alloc_opps_raw_va = new_opps_raw_va;
    g_online_racer_patch.alloc_vdata_va = new_vdata_va;
    g_online_racer_patch.alloc_stats_raw_va = new_stats_raw_va;
    g_online_racer_patch.local_player_model = player_model;
    game::objlog::LogOnlineEvent(
        false, "PREP_RACERS",
        (static_cast<uint64_t>(orig_count) << 16) ^ (static_cast<uint64_t>(extra_count) << 8) ^
            static_cast<uint64_t>(unique_extra_models.size()),
        "orig=%u extra=%u uniq=%zu maxUniq=%u peers=%zu race=%d heapFree=%uKB playerModel=%s",
        orig_count, extra_count, unique_extra_models.size(), max_unique_extra_models,
        peer_veh_targets.size(), is_online_race_session ? 1 : 0,
        heap_free_bytes / 1024u, player_model.c_str());

    online::LogNet("INFO", "RACER",
                   "Spawned %u extra same-class MC3 race cars (total=%u, orig=%u, limit=%u, player='%s', class=%u, bike=%d, pool=%zu)",
                   extra_count, target_count, orig_count, player_limit, player_model.c_str(), player_class,
                   player_is_bike ? 1 : 0, candidates.size());
}

void PostInitOnlineCruiseRacers() {
    if (!g_online_racer_patch.active) return;
    // In 2+ player online races, keep ev->num_racers == target_count (ONLY the joined human racers, 0 AI bots!)
    // until CleanupOnlineCruiseRacerPatch restores the original pointers on race exit.
    if (g_online_racer_patch.is_online_race_session) return;
    // In Career Cruise, immediately restore ev->num_racers (orig_count) and cfg->bHasOpponents so
    // mcRaceHookmen::Init (sub_001D7AB0) only indexes the real Career Hookmen races (0..orig_count-1).
    if (g_online_racer_patch.ev_va != 0u && safe_mem::CanAccess(g_online_racer_patch.ev_va + 0x18u, 4u)) {
        kernel::W32(g_online_racer_patch.ev_va + 0x18u, g_online_racer_patch.orig_count);
    }
    if (g_online_racer_patch.cfg_va != 0u && safe_mem::CanAccess(g_online_racer_patch.cfg_va + 0x10Du, 1u)) {
        WriteByteFlag(g_online_racer_patch.cfg_va + 0x10Du, g_online_racer_patch.orig_has_opp);
    }
}

void ReadMat34(uint32_t veh_mat_va, float out[12]) {
    for (uint32_t i = 0; i < 12u; ++i) {
        const uint32_t bits = safe_mem::Read32(veh_mat_va + 0x10u + i * 4u, 0u);
        std::memcpy(&out[i], &bits, sizeof(float));
    }
}

void ReadRawMat34(uint32_t raw_mat_va, float out[12]) {
    for (uint32_t i = 0; i < 12u; ++i) {
        const uint32_t bits = safe_mem::Read32(raw_mat_va + i * 4u, 0u);
        std::memcpy(&out[i], &bits, sizeof(float));
    }
}

void WriteRawMat34(uint32_t raw_mat_va, const float in[12]) {
    if (!raw_mat_va || !safe_mem::CanAccess(raw_mat_va, 48u)) return;
    for (uint32_t i = 0; i < 12u; ++i) {
        uint32_t bits = 0u;
        std::memcpy(&bits, &in[i], sizeof(float));
        kernel::W32(raw_mat_va + i * 4u, bits);
    }
}

// Exact AGE phCollider::UpdateMatrixFromICS (sub_002A37B0) CG offset math:
//   phBound = [collider + 0x0C]; if ([phBound + 0x07] != 0):
//     world_cg = R * phBound->m_CGOffset (+0x2C, +0x30, +0x34)
//     inst->m_Matrix.d = ics->m_Matrix.d - world_cg   (and conversely ics = inst + world_cg)
// Writing inst->m_Matrix directly into ics+0x5C without +world_cg lowered the physics CG by ~0.4-0.6m,
// causing remote wheels/suspension to collapse and cars to sink into the asphalt!
bool ReadColliderCgOffset(uint32_t collider_va, float out_cg[3]) {
    out_cg[0] = out_cg[1] = out_cg[2] = 0.0f;
    if (!collider_va || !safe_mem::CanAccess(collider_va + 0x10u, 4u)) return false;
    const uint32_t bound_va = safe_mem::Read32(collider_va + 0x0Cu, 0u);
    if (!bound_va || !safe_mem::CanAccess(bound_va, 0x38u)) return false;
    if (safe_mem::Read8(bound_va + 0x07u, 0u) == 0u) return false;
    const uint32_t bx = safe_mem::Read32(bound_va + 0x2Cu, 0u);
    const uint32_t by = safe_mem::Read32(bound_va + 0x30u, 0u);
    const uint32_t bz = safe_mem::Read32(bound_va + 0x34u, 0u);
    std::memcpy(&out_cg[0], &bx, sizeof(float));
    std::memcpy(&out_cg[1], &by, sizeof(float));
    std::memcpy(&out_cg[2], &bz, sizeof(float));
    if (!std::isfinite(out_cg[0]) || !std::isfinite(out_cg[1]) || !std::isfinite(out_cg[2])) {
        out_cg[0] = out_cg[1] = out_cg[2] = 0.0f;
        return false;
    }
    return true;
}

void ComputeIcsMatFromInstMat(uint32_t collider_va, const float inst_mat[12], float out_ics_mat[12]) {
    std::memcpy(out_ics_mat, inst_mat, 12u * sizeof(float));
    float cg[3]{};
    if (!ReadColliderCgOffset(collider_va, cg)) return;
    // Matches sub_002A37B0 (x86_recomp.39.cpp:42455-42533) row-vector transform:
    //   wx = m[0]*cg.x + m[3]*cg.y + m[6]*cg.z
    //   wy = m[1]*cg.x + m[4]*cg.y + m[7]*cg.z
    //   wz = m[2]*cg.x + m[5]*cg.y + m[8]*cg.z
    const float wx = inst_mat[0] * cg[0] + inst_mat[3] * cg[1] + inst_mat[6] * cg[2];
    const float wy = inst_mat[1] * cg[0] + inst_mat[4] * cg[1] + inst_mat[7] * cg[2];
    const float wz = inst_mat[2] * cg[0] + inst_mat[5] * cg[1] + inst_mat[8] * cg[2];
    out_ics_mat[9]  += wx;
    out_ics_mat[10] += wy;
    out_ics_mat[11] += wz;
}

void ComputeInstMatFromIcsMat(uint32_t collider_va, const float ics_mat[12], float out_inst_mat[12]) {
    std::memcpy(out_inst_mat, ics_mat, 12u * sizeof(float));
    float cg[3]{};
    if (!ReadColliderCgOffset(collider_va, cg)) return;
    const float wx = ics_mat[0] * cg[0] + ics_mat[3] * cg[1] + ics_mat[6] * cg[2];
    const float wy = ics_mat[1] * cg[0] + ics_mat[4] * cg[1] + ics_mat[7] * cg[2];
    const float wz = ics_mat[2] * cg[0] + ics_mat[5] * cg[1] + ics_mat[8] * cg[2];
    out_inst_mat[9]  -= wx;
    out_inst_mat[10] -= wy;
    out_inst_mat[11] -= wz;
}

float ReadVehInstRestClearance(uint32_t veh_sim_va, uint32_t collider_va) {
    float cg[3]{};
    const bool has_cg = ReadColliderCgOffset(collider_va, cg);
    float sim_h = 0.0f;
    if (veh_sim_va && safe_mem::CanAccess(veh_sim_va + 0x58u, 4u)) {
        const uint32_t bits = safe_mem::Read32(veh_sim_va + 0x54u, 0u);
        std::memcpy(&sim_h, &bits, sizeof(float));
    }
    if (std::isfinite(sim_h) && sim_h > 0.05f && sim_h < 2.5f) {
        const float rest = has_cg ? (sim_h - cg[1]) : sim_h;
        if (std::isfinite(rest) && rest >= 0.05f && rest <= 1.6f) {
            return rest;
        }
    }
    return 0.30f;
}

// Atomically move BOTH a mcRacer's visual matrix (veh_mat+0x10) AND its rigid-body physics ICS
// ([collider+0x10]+0x5C, including exact phBound->m_CGOffset) while zeroing linear/angular velocity
// so phCollider::Update (sub_002A37B0) never snaps or sinks the car on the next frame!
void TeleportVehCarPhysicsAndMat(uint32_t veh_car_va, uint32_t veh_mat_va, const float mat34[12]) {
    if (veh_mat_va != 0u) {
        WriteRawMat34(veh_mat_va + 0x10u, mat34);
    }
    if (!veh_car_va || !safe_mem::CanAccess(veh_car_va + 0x0Cu, 4u)) return;
    const uint32_t veh_phys = safe_mem::Read32(veh_car_va + 0x08u, 0u);
    const uint32_t collider = (veh_phys && safe_mem::CanAccess(veh_phys + 0x6Cu, 4u))
                                  ? safe_mem::Read32(veh_phys + 0x68u, 0u)
                                  : 0u;
    const uint32_t ics = (collider && safe_mem::CanAccess(collider + 0x14u, 4u))
                             ? safe_mem::Read32(collider + 0x10u, 0u)
                             : 0u;
    if (collider && safe_mem::CanAccess(collider + 0x48u, 48u)) {
        const uint32_t col_inst = safe_mem::Read32(collider + 0x04u, 0u);
        if (col_inst != 0u && col_inst != veh_mat_va && safe_mem::CanAccess(col_inst + 0x10u, 48u)) {
            WriteRawMat34(col_inst + 0x10u, mat34);
        }
        WriteRawMat34(collider + 0x18u, mat34);
    }
    if (ics && safe_mem::CanAccess(ics + 0x2Cu, 0x60u)) {
        for (uint32_t off = 0x2Cu; off < 0x5Cu; off += 4u) {
            WriteGuestFloat(ics + off, 0.0f);
        }
        float ics_mat[12]{};
        ComputeIcsMatFromInstMat(collider, mat34, ics_mat);
        WriteRawMat34(ics + 0x5Cu, ics_mat);
    }
}

void WriteGuestFloat(uint32_t va, float v) {
    if (!va || !safe_mem::CanAccess(va, 4u)) return;
    uint32_t bits = 0u;
    std::memcpy(&bits, &v, sizeof(float));
    kernel::W32(va, bits);
}

uint32_t FloatToBits(float v) {
    uint32_t bits = 0u;
    std::memcpy(&bits, &v, sizeof(float));
    return bits;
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

void SetVehCarNosFlames(uint32_t veh_car_va, bool enable) {
    if (!veh_car_va || !safe_mem::CanAccess(veh_car_va + 0x10u, 4u)) return;
    const uint32_t veh_model = safe_mem::Read32(veh_car_va + 0x0Cu, 0u);
    if (veh_model && safe_mem::CanAccess(veh_model + 0x20Cu, 4u) &&
        safe_mem::Read32(veh_model + 0x9Cu, 0u) != 0u) {
        const uint32_t nos_fx = safe_mem::Read32(veh_model + 0x208u, 0u);
        if (nos_fx && safe_mem::CanAccess(nos_fx + 0x94u, 2u)) {
            if (enable) {
                // Exact sub_00116A50: enable exhaust NOS flame emitter
                WriteByteFlag(nos_fx + 0x92u, 1u);
                WriteByteFlag(nos_fx + 0x91u, 1u);
            } else {
                // Exact sub_00113F10: disable exhaust NOS flame emitter
                WriteByteFlag(nos_fx + 0x92u, 0u);
            }
        }
    }
    const uint32_t veh_sim = safe_mem::Read32(veh_car_va + 0x08u, 0u);
    if (veh_sim && safe_mem::CanAccess(veh_sim + 0x184u, 4u)) {
        const uint32_t nitro = safe_mem::Read32(veh_sim + 0x180u, 0u);
        if (nitro && safe_mem::CanAccess(nitro + 0x24u, 4u)) {
            WriteByteFlag(nitro + 0x20u, enable ? 1u : 0u);
            WriteGuestFloat(nitro + 0x1Cu, enable ? 1.0f : 0.0f);
        }
    }
}

void ResetRemoteVehCarTransientFx(uint32_t veh_car_va) {
    if (!veh_car_va || !safe_mem::CanAccess(veh_car_va + 0x14u, 4u)) return;
    SetVehCarNosFlames(veh_car_va, false);
    const uint32_t veh_model = safe_mem::Read32(veh_car_va + 0x0Cu, 0u);
    if (veh_model && safe_mem::CanAccess(veh_model + 0x2F8u, 4u)) {
        WriteByteFlag(veh_model + 0x132u, 0u);
        const uint32_t hl = safe_mem::Read32(veh_model + 0x2F4u, 0u);
        if (hl && safe_mem::CanAccess(hl + 0x125u, 1u)) {
            WriteByteFlag(hl + 0x124u, 0u);
        }
        const uint32_t siren_vis = safe_mem::Read32(veh_model + 0x288u, 0u);
        if (siren_vis && safe_mem::CanAccess(siren_vis + 0x31u, 1u)) {
            WriteByteFlag(siren_vis + 0x30u, 0u);
        }
    }
    const uint32_t veh_audio = safe_mem::Read32(veh_car_va + 0x10u, 0u);
    if (veh_audio && safe_mem::CanAccess(veh_audio + 0x7Cu, 4u)) {
        const uint32_t horn_obj = safe_mem::Read32(veh_audio + 0x64u, 0u);
        if (horn_obj && safe_mem::CanAccess(horn_obj + 0x0Du, 1u)) {
            WriteByteFlag(horn_obj + 0x0Cu, 0u);
        }
        const uint32_t siren_obj = safe_mem::Read32(veh_audio + 0x78u, 0u);
        if (siren_obj && safe_mem::CanAccess(siren_obj + 0x0Du, 1u)) {
            WriteByteFlag(siren_obj + 0x0Cu, 0u);
        }
    }
}

void ClearRemoteCarBindings() {
    std::lock_guard<std::mutex> lock(g_remote_cars_mu);
    for (const auto& [pid, hc] : g_peer_cars) {
        if (hc.is_racer && hc.veh_car_va != 0u) {
            ResetRemoteVehCarTransientFx(hc.veh_car_va);
        }
    }
    g_peer_cars.clear();
    g_amb_to_peer.clear();
    g_racer_to_peer.clear();
    g_has_hijacked_cars.store(false, std::memory_order_relaxed);
    // Keep extra online slots sleeping (never drop g_online_extra_slot_count to 0 while the online racer
    // patch is still active, or unbound mcRacer slots would immediately wake up as AI NPC racers!).
    if (!g_online_racer_patch.active) {
        ResetOnlineExtraSlotTable();
    } else {
        MarkOnlineExtraSlotsSleeping();
    }
}

// Drive remote peer's live steering, brake lights, throttle, burnout smoke, horn, headlight flash,
// police siren/lightbar, hydraulics, visual damage, wheel momentum, and blue NOS exhaust flames!
// Verified from MC3's native sub_002C9260 (vehInput -> vehSim), sub_000F6BD0/sub_0011D450 (lights/siren),
// sub_0010B2C0 (horn/siren audio), sub_002C8C40/sub_00128100 (hydraulics), sub_001027D0 (vehCarDamage),
// sub_003432B0 (phInertialCS::SetVel), and sub_00128D00 / sub_00128D30 (vehNitro flame emitter).
void ApplyRemoteVehCarVisuals(X86Context& ctx, uint8_t* base, uint32_t veh_car_va,
                              const online::RemoteVehicleState& peer,
                              const float smoothed_vel[3], HijackedAmbientCar& hc,
                              bool is_far) {
    if (!veh_car_va || !safe_mem::CanAccess(veh_car_va + 0x20u, 4u)) return;

    const float steer = std::clamp(std::isfinite(peer.steer) ? peer.steer : 0.0f, -1.0f, 1.0f);
    const float brake_amt = online::UnpackBrakeAmount(peer.visual_flags);
    const float throttle_amt = online::UnpackThrottleAmount(peer.visual_flags);
    const bool braking = ((peer.visual_flags & online::kVehFlagBraking) != 0u) || (brake_amt > 0.08f);
    const bool handbrake = (peer.visual_flags & online::kVehFlagHandbrake) != 0u;
    const bool nos_on = (peer.visual_flags & online::kVehFlagNosActive) != 0u;
    const bool ghost_on = (peer.visual_flags & online::kVehFlagGhost) != 0u;
    const bool horn_on = (peer.visual_flags & online::kVehFlagHorn) != 0u;
    const bool headlights_on = (peer.visual_flags & online::kVehFlagHeadlights) != 0u;
    const bool siren_on = (peer.visual_flags & online::kVehFlagSiren) != 0u;
    const bool hydraulics_on = (peer.visual_flags & online::kVehFlagHydraulics) != 0u;
    const bool burnout_on = (peer.visual_flags & online::kVehFlagBurnout) != 0u;
    const bool wrecked_on = (peer.visual_flags & online::kVehFlagWrecked) != 0u;
    const float damage_norm = online::UnpackDamageNormalized(peer.visual_flags);

    hc.ghost_active = ghost_on;

    // Never apply simultaneous brake + throttle unless burnout is explicitly active (prevents phantom tire smoke).
    const float eff_brake = braking ? std::max(brake_amt, 0.65f) : (burnout_on ? 0.85f : 0.0f);
    const float eff_handbrake = handbrake ? 1.0f : 0.0f;
    const float eff_throttle = burnout_on
                                   ? 1.0f
                                   : (braking
                                          ? 0.0f
                                          : ((peer.visual_flags & online::kVehFlagThrottle)
                                                 ? std::max(throttle_amt, 0.25f)
                                                 : throttle_amt));

    hc.last_steer = steer;
    hc.last_throttle = eff_throttle;
    hc.last_brake = eff_brake;
    hc.last_handbrake = eff_handbrake;
    hc.last_braking = braking;

    const uint32_t veh_input = safe_mem::Read32(veh_car_va + 0x18u, 0u);
    if (veh_input && safe_mem::CanAccess(veh_input, 4u)) {
        // Release any leftover online-pause brake lock (vtbl+0x28) ONCE when a slot transitions from parked to live!
        // NEVER call fn_brake(1) on live remote human players: vtbl+0x28 engages Rockstar's permanent brake/handbrake lock.
        if (!hc.brake_fx_inited) {
            const uint32_t vtbl = safe_mem::Read32(veh_input, 0u);
            if (vtbl && safe_mem::CanAccess(vtbl, 0x30u)) {
                const uint32_t fn_clear = safe_mem::Read32(vtbl + 0x04u, 0u);
                const uint32_t fn_brake = safe_mem::Read32(vtbl + 0x28u, 0u);
                const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
                const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
                if (scratch_va >= 0x10000u && safe_mem::CanAccess(scratch_va - 256u, 384u)) {
                    if (fn_clear != 0u) {
                        ctx.esp = scratch_va;
                        X86_PUSH32(0u);
                        ctx.ecx = veh_input;
                        X86_PUSH32(0u);
                        x86_icall(ctx, base, fn_clear);
                    }
                    if (fn_brake != 0u) {
                        ctx.esp = scratch_va;
                        X86_PUSH32(0u);
                        ctx.ecx = veh_input;
                        X86_PUSH32(0u);
                        x86_icall(ctx, base, fn_brake);
                    }
                }
                saved.Restore(ctx);
            }
            hc.brake_fx_active = false;
            hc.brake_fx_inited = true;
        }
        if (safe_mem::CanAccess(veh_input + 0x0Cu, 0x10u)) {
            WriteGuestFloat(veh_input + 0x0Cu, eff_throttle);
            WriteGuestFloat(veh_input + 0x10u, eff_brake);
            WriteGuestFloat(veh_input + 0x14u, eff_handbrake);
            WriteGuestFloat(veh_input + 0x18u, steer);
        }
    }

    const uint32_t veh_sim = safe_mem::Read32(veh_car_va + 0x08u, 0u);
    if (veh_sim && safe_mem::CanAccess(veh_sim + 0x6Cu, 0x14u)) {
        // Clear MC3's forced brake/handbrake override mask (+0x16C) and staging burnout-lock bits (+0x15C & 0x0D)
        // so sub_00122A80 (vehCarSim::Update) never overwrites live remote inputs back to 1.0f!
        if (safe_mem::CanAccess(veh_sim + 0x15Cu, 0x14u)) {
            kernel::W32(veh_sim + 0x15Cu, safe_mem::Read32(veh_sim + 0x15Cu, 0u) & ~0x0Du);
            kernel::W32(veh_sim + 0x16Cu, 0u);
        }
        WriteGuestFloat(veh_sim + 0x6Cu, steer);
        WriteGuestFloat(veh_sim + 0x70u, eff_throttle);
        WriteGuestFloat(veh_sim + 0x74u, eff_brake);
        WriteGuestFloat(veh_sim + 0x78u, eff_handbrake);

        const float vx = std::isfinite(smoothed_vel[0]) ? smoothed_vel[0] : 0.0f;
        const float vy = std::isfinite(smoothed_vel[1]) ? smoothed_vel[1] : 0.0f;
        const float vz = std::isfinite(smoothed_vel[2]) ? smoothed_vel[2] : 0.0f;
        const float vel_mag = std::sqrt(vx * vx + vy * vy + vz * vz);
        const float scalar_speed_mps = std::max(
            std::isfinite(peer.speed_mps) ? std::fabs(peer.speed_mps) : 0.0f,
            std::isfinite(vel_mag) ? vel_mag : 0.0f);
        // Sync scalar forward speed (m/s) into vehCarSim+0xB0 so MC3's native vehTurbo::CalcDraftStrength
        // (sub_00111060) lets players slipstream-draft behind online players and bots while cruising!
        if (safe_mem::CanAccess(veh_sim + 0xB0u, 4u)) {
            WriteGuestFloat(veh_sim + 0xB0u, scalar_speed_mps);
        }

        // Sync full phInertialCS transform (+0x5C..+0x8B) + linear velocity/momentum + yaw rate (and zero pitch/roll
        // angular velocity/momentum) so MC3's wheel/suspension/collision queries match the network transform with
        // zero fighting, zero bouncing, and zero phantom tire/engine smoke.
        const uint32_t collider = safe_mem::Read32(veh_sim + 0x68u, 0u);
        const uint32_t ics = (collider && safe_mem::CanAccess(collider + 0x10u, 4u))
                                 ? safe_mem::Read32(collider + 0x10u, 0u)
                                 : 0u;
        if (ics && safe_mem::CanAccess(ics, 0x8Cu)) {
            const float mass = ReadGuestFloat(ics + 0x04u, 1200.0f);
            WriteGuestFloat(ics + 0x2Cu, vx * mass);
            WriteGuestFloat(ics + 0x30u, vy * mass);
            WriteGuestFloat(ics + 0x34u, vz * mass);
            WriteGuestFloat(ics + 0x38u, 0.0f);
            WriteGuestFloat(ics + 0x3Cu, 0.0f);
            WriteGuestFloat(ics + 0x40u, 0.0f);
            WriteGuestFloat(ics + 0x44u, vx);
            WriteGuestFloat(ics + 0x48u, vy);
            WriteGuestFloat(ics + 0x4Cu, vz);
            WriteGuestFloat(ics + 0x50u, 0.0f);
            WriteGuestFloat(ics + 0x54u, std::isfinite(peer.yaw_rate) ? peer.yaw_rate : 0.0f);
            WriteGuestFloat(ics + 0x58u, 0.0f);
            float ics_mat[12]{};
            ComputeIcsMatFromInstMat(collider, hc.smoothed_mat34, ics_mat);
            WriteRawMat34(ics + 0x5Cu, ics_mat);
            g_online_ics_sync_count.fetch_add(1u, std::memory_order_relaxed);
        }

        if (hc.smoothed_mat34[4] < 0.35f) {
            g_online_up_anomaly_count.fetch_add(1u, std::memory_order_relaxed);
            game::objlog::LogOnlineEvent(
                true, "UP_ANOMALY", (static_cast<uint64_t>(peer.player_id) << 8) ^ 0x11u,
                "pid=%u name='%s' up=(%.2f,%.2f,%.2f) pos=(%.1f,%.1f,%.1f) spd=%.1f dmg=%.2f",
                peer.player_id, peer.nickname.c_str(),
                hc.smoothed_mat34[3], hc.smoothed_mat34[4], hc.smoothed_mat34[5],
                hc.smoothed_mat34[9], hc.smoothed_mat34[10], hc.smoothed_mat34[11],
                scalar_speed_mps * 3.6f, damage_norm);
        }

        // Sync Hydraulics / Air-Ride lift & hop (sub_002C8C40 / sub_00128100 on [vehCarSim + 0x18C])
        if (hydraulics_on != hc.hydraulics_fx_active && safe_mem::CanAccess(veh_sim + 0x18Cu, 4u)) {
            const uint32_t hyd = safe_mem::Read32(veh_sim + 0x18Cu, 0u);
            if (hyd && safe_mem::CanAccess(hyd, 0x60u)) {
                kernel::W32(hyd + 0x10u, hydraulics_on ? 1u : 0u);
                WriteByteFlag(hyd + 0x58u, 1u);
                WriteByteFlag(hyd + 0x59u, 1u);
                WriteByteFlag(hyd + 0x5Au, 1u);
                WriteByteFlag(hyd + 0x5Bu, 1u);
                const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
                const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
                if (scratch_va >= 0x10000u && safe_mem::CanAccess(scratch_va - 256u, 384u)) {
                    ctx.esp = scratch_va;
                    ctx.ecx = hyd;
                    X86_PUSH32(0u);
                    sub_00128100(ctx, base);
                }
                saved.Restore(ctx);
            }
            hc.hydraulics_fx_active = hydraulics_on;
        }
    }

    // Sync Headlight Flash & Police Lightbar (sub_000F6BD0 / sub_0011D450 on [vehCar + 0x0C])
    const uint32_t veh_model = safe_mem::Read32(veh_car_va + 0x0Cu, 0u);
    if (veh_model && safe_mem::CanAccess(veh_model + 0x2F8u, 4u)) {
        if (headlights_on != hc.headlight_fx_active) {
            WriteByteFlag(veh_model + 0x132u, headlights_on ? 1u : 0u);
            const uint32_t hl = safe_mem::Read32(veh_model + 0x2F4u, 0u);
            if (hl && safe_mem::CanAccess(hl + 0x125u, 1u)) {
                WriteByteFlag(hl + 0x124u, headlights_on ? 1u : 0u);
            }
            hc.headlight_fx_active = headlights_on;
        }
        if (siren_on != hc.siren_fx_active) {
            const uint32_t siren_vis = safe_mem::Read32(veh_model + 0x288u, 0u);
            if (siren_vis && safe_mem::CanAccess(siren_vis, 0x380u)) {
                const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
                const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
                if (scratch_va >= 0x10000u && safe_mem::CanAccess(scratch_va - 256u, 384u)) {
                    ctx.esp = scratch_va;
                    X86_PUSH32(siren_on ? 1u : 0u);
                    ctx.ecx = siren_vis;
                    X86_PUSH32(0u);
                    sub_0011D450(ctx, base);
                }
                saved.Restore(ctx);
            }
        }
    }

    // Sync Horn & Police Siren Audio (sub_0010B2C0 on [vehCar + 0x10])
    const uint32_t veh_audio = safe_mem::Read32(veh_car_va + 0x10u, 0u);
    if (veh_audio && safe_mem::CanAccess(veh_audio + 0x7Cu, 4u)) {
        if (horn_on != hc.horn_fx_active) {
            const uint32_t horn_obj = safe_mem::Read32(veh_audio + 0x64u, 0u);
            if (horn_obj && safe_mem::CanAccess(horn_obj + 0x0Du, 1u)) {
                WriteByteFlag(horn_obj + 0x0Cu, horn_on ? 1u : 0u);
            }
            hc.horn_fx_active = horn_on;
        }
        if (siren_on != hc.siren_fx_active) {
            const uint32_t siren_obj = safe_mem::Read32(veh_audio + 0x78u, 0u);
            if (siren_obj && safe_mem::CanAccess(siren_obj + 0x0Du, 1u)) {
                WriteByteFlag(siren_obj + 0x0Cu, siren_on ? 1u : 0u);
            }
        }
    }
    hc.siren_fx_active = siren_on;

    // Sync Visual Damage / Engine Smoke level ([vehCar + 0x14] vehCarDamage)
    const uint32_t veh_dmg = safe_mem::Read32(veh_car_va + 0x14u, 0u);
    if (veh_dmg && safe_mem::CanAccess(veh_dmg, 0x30u)) {
        const uint32_t dmg_cfg = safe_mem::Read32(veh_dmg + 0x0Cu, 0u);
        if (dmg_cfg && safe_mem::CanAccess(dmg_cfg + 0x0Cu, 4u)) {
            const float max_dmg = ReadGuestFloat(dmg_cfg + 0x0Cu, 0.0f);
            if (std::isfinite(max_dmg) && max_dmg > 1.0f) {
                const float eff_norm = wrecked_on
                                           ? std::max(damage_norm, 0.90f)
                                           : ((damage_norm < 0.15f) ? 0.0f : damage_norm);
                const float target_dmg = std::clamp(eff_norm, 0.0f, 0.95f) * max_dmg;
                const float prev_dmg = ReadGuestFloat(veh_dmg + 0x24u, 0.0f);
                if (target_dmg == 0.0f && std::isfinite(prev_dmg) && prev_dmg > 0.05f) {
                    g_online_dmg_clamp_count.fetch_add(1u, std::memory_order_relaxed);
                }
                WriteGuestFloat(veh_dmg + 0x24u, target_dmg);
                WriteGuestFloat(veh_dmg + 0x28u, target_dmg);
            }
        }
    }

    // Toggle authentic blue NOS exhaust flames on state change (or keep lit while active)
    if (nos_on) {
        SetVehCarNosFlames(veh_car_va, true);
        hc.nos_fx_active = true;
    } else if (hc.nos_fx_active) {
        SetVehCarNosFlames(veh_car_va, false);
        hc.nos_fx_active = false;
    }
}

// Velocity-extrapolated dead reckoning + frame-rate-independent critically-damped blending
// tuned for tight 30 Hz lane/corner/jump accuracy with minimal braking overshoot.
void ExtrapolateAndBlendRemoteMat34(HijackedAmbientCar& hc, const online::RemoteVehicleState& peer, float dt) {
    const float raw_age_s = std::max(0.0f, static_cast<float>(peer.rx_age_ms) * 0.001f);
    const bool braking_or_hb =
        ((peer.visual_flags & (online::kVehFlagBraking | online::kVehFlagHandbrake)) != 0u);
    const float abs_yaw = std::isfinite(peer.yaw_rate) ? std::fabs(peer.yaw_rate) : 0.0f;
    // Tight, jitter-free velocity lead: up to 55ms on straights, attenuated to 25ms during hard turns
    // or braking so cars stay glued to the real road line without corner/braking overshoot!
    const float max_lead_s = (braking_or_hb || abs_yaw > 0.75f) ? 0.025f : 0.055f;
    const float lead_s = std::min(raw_age_s, max_lead_s);
    const float vx = std::isfinite(peer.vel[0]) ? peer.vel[0] : 0.0f;
    const float vy = std::isfinite(peer.vel[1]) ? peer.vel[1] : 0.0f;
    const float vz = std::isfinite(peer.vel[2]) ? peer.vel[2] : 0.0f;

    float pred_mat[12];
    std::memcpy(pred_mat, peer.mat34, sizeof(pred_mat));
    pred_mat[9]  += vx * lead_s;
    pred_mat[10] += vy * lead_s;
    pred_mat[11] += vz * lead_s;

    if (std::isfinite(peer.yaw_rate) && abs_yaw > 0.01f && lead_s > 0.001f) {
        const float dyaw = std::clamp(peer.yaw_rate * lead_s, -0.15f, 0.15f);
        const float cy = std::cos(dyaw);
        const float sy = std::sin(dyaw);
        const float ax = pred_mat[0], ay = pred_mat[1], az = pred_mat[2];
        const float cx = pred_mat[6], cy_v = pred_mat[7], cz = pred_mat[8];
        pred_mat[0] = ax * cy - cx * sy;
        pred_mat[1] = ay * cy - cy_v * sy;
        pred_mat[2] = az * cy - cz * sy;
        pred_mat[6] = cx * cy + ax * sy;
        pred_mat[7] = cy_v * cy + ay * sy;
        pred_mat[8] = cz * cy + az * sy;
    }

    const float dx = pred_mat[9] - hc.smoothed_mat34[9];
    const float dy = pred_mat[10] - hc.smoothed_mat34[10];
    const float dz = pred_mat[11] - hc.smoothed_mat34[11];
    const float dist_sq = dx * dx + dy * dy + dz * dz;

    if (!hc.initialized || dist_sq > 144.0f) {  // > 12m -> instant clean snap (zero rubber-band trail)
        std::memcpy(hc.smoothed_mat34, pred_mat, sizeof(hc.smoothed_mat34));
        OrthonormalizeBasis(hc.smoothed_mat34);
        hc.smoothed_vel[0] = vx;
        hc.smoothed_vel[1] = vy;
        hc.smoothed_vel[2] = vz;
        hc.initialized = true;
        hc.vel_y = 0.0f;
        hc.grounded = false;
        return;
    }

    const float alpha_vel = 1.0f - std::exp(-28.0f * dt);
    hc.smoothed_vel[0] += (vx - hc.smoothed_vel[0]) * alpha_vel;
    hc.smoothed_vel[1] += (vy - hc.smoothed_vel[1]) * alpha_vel;
    hc.smoothed_vel[2] += (vz - hc.smoothed_vel[2]) * alpha_vel;

    // Advance rendered position by its smoothed velocity first so high-speed motion has ZERO steady-state lag!
    hc.smoothed_mat34[9]  += hc.smoothed_vel[0] * dt;
    hc.smoothed_mat34[10] += hc.smoothed_vel[1] * dt;
    hc.smoothed_mat34[11] += hc.smoothed_vel[2] * dt;

    const float ex = pred_mat[9] - hc.smoothed_mat34[9];
    const float ey = pred_mat[10] - hc.smoothed_mat34[10];
    const float ez = pred_mat[11] - hc.smoothed_mat34[11];
    const float err = std::sqrt(ex * ex + ey * ey + ez * ez);
    const float k_pos = (err > 0.5f) ? std::min(36.0f, 18.0f + (err - 0.5f) * 6.0f) : 18.0f;
    const float alpha_pos = 1.0f - std::exp(-k_pos * dt);
    const float alpha_y = 1.0f - std::exp(-24.0f * dt);
    const float alpha_rot = 1.0f - std::exp(-24.0f * dt);

    for (int k = 0; k < 9; ++k) {
        hc.smoothed_mat34[k] += (pred_mat[k] - hc.smoothed_mat34[k]) * alpha_rot;
    }
    hc.smoothed_mat34[9]  += ex * alpha_pos;
    hc.smoothed_mat34[10] += ey * alpha_y;
    hc.smoothed_mat34[11] += ez * alpha_pos;
    OrthonormalizeBasis(hc.smoothed_mat34);
}

// Overwrite AI driver throttle/brake/handbrake/steer on a bound remote human player's vehCar with
// their REAL synced network inputs (NEVER call vtbl+0x28 brake-lock, which forces permanent handbrake/burnout!).
void ApplyRemoteVehCarControlOverride(X86Context& ctx, uint8_t* base, const HijackedAmbientCar& hc) {
    (void)ctx;
    (void)base;
    const uint32_t veh_car_va = hc.veh_car_va;
    if (!veh_car_va || !safe_mem::CanAccess(veh_car_va + 0x20u, 4u)) return;
    const uint32_t veh_input = safe_mem::Read32(veh_car_va + 0x18u, 0u);
    if (veh_input && safe_mem::CanAccess(veh_input + 0x0Cu, 0x10u)) {
        WriteGuestFloat(veh_input + 0x0Cu, hc.last_throttle);
        WriteGuestFloat(veh_input + 0x10u, hc.last_brake);
        WriteGuestFloat(veh_input + 0x14u, hc.last_handbrake);
        WriteGuestFloat(veh_input + 0x18u, hc.last_steer);
    }
    const uint32_t veh_sim = safe_mem::Read32(veh_car_va + 0x08u, 0u);
    if (veh_sim && safe_mem::CanAccess(veh_sim + 0x6Cu, 0x14u)) {
        if (safe_mem::CanAccess(veh_sim + 0x15Cu, 0x14u)) {
            kernel::W32(veh_sim + 0x15Cu, safe_mem::Read32(veh_sim + 0x15Cu, 0u) & ~0x0Du);
            kernel::W32(veh_sim + 0x16Cu, 0u);
        }
        WriteGuestFloat(veh_sim + 0x6Cu, hc.last_steer);
        WriteGuestFloat(veh_sim + 0x70u, hc.last_throttle);
        WriteGuestFloat(veh_sim + 0x74u, hc.last_brake);
        WriteGuestFloat(veh_sim + 0x78u, hc.last_handbrake);
    }
}

// Rockstar's exact online-pause vehCar input lock (verified from sub_002BDEC0 @ 002BE048..002BE059):
// zeroes throttle/steering and engages brakes so a vehCar coasts safely to a stop under live physics.
void ApplyVehCarBrakeLock(X86Context& ctx, uint8_t* base, uint32_t veh_car_va) {
    if (!veh_car_va || !safe_mem::CanAccess(veh_car_va + 0x18u, 4u)) return;
    const uint32_t veh_input = safe_mem::Read32(veh_car_va + 0x18u, 0u);
    if (!veh_input || !safe_mem::CanAccess(veh_input, 4u)) return;
    const uint32_t vtbl = safe_mem::Read32(veh_input, 0u);
    if (!vtbl || !safe_mem::CanAccess(vtbl, 0x30u)) return;
    const uint32_t fn_clear = safe_mem::Read32(vtbl + 0x04u, 0u);
    const uint32_t fn_brake = safe_mem::Read32(vtbl + 0x28u, 0u);

    const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
    const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
    if (scratch_va < 0x10000u || !safe_mem::CanAccess(scratch_va - 256u, 384u)) {
        return;
    }
    if (fn_clear != 0u) {
        ctx.esp = scratch_va;
        X86_PUSH32(0u);
        ctx.ecx = veh_input;
        X86_PUSH32(0u);
        x86_icall(ctx, base, fn_clear);
    }
    if (fn_brake != 0u) {
        ctx.esp = scratch_va;
        X86_PUSH32(1u);
        ctx.ecx = veh_input;
        X86_PUSH32(0u);
        x86_icall(ctx, base, fn_brake);
    }
    saved.Restore(ctx);
}

bool IsRacerHookmanActive(X86Context& ctx, uint8_t* base, uint32_t racer_va) {
    if (!racer_va || !safe_mem::CanAccess(racer_va + 0x6Cu, 4u)) return false;
    if (safe_mem::Read32(racer_va + 0x68u, 0u) != 3u) return true;
    const uint32_t ai_opp = safe_mem::Read32(racer_va + 0x5Cu, 0u);
    if (!ai_opp || !safe_mem::CanAccess(ai_opp, 4u)) return false;
    const uint32_t vtbl = safe_mem::Read32(ai_opp, 0u);
    const uint32_t fn_active = (vtbl && safe_mem::CanAccess(vtbl + 0x28u, 4u))
                                   ? safe_mem::Read32(vtbl + 0x28u, 0u)
                                   : 0u;
    if (!fn_active) return false;

    const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
    const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
    if (scratch_va < 0x10000u || !safe_mem::CanAccess(scratch_va - 256u, 384u)) {
        return false;
    }
    ctx.esp = scratch_va;
    ctx.ecx = ai_opp;
    X86_PUSH32(0u);
    x86_icall(ctx, base, fn_active);
    const bool active = (ctx.eax != 0u);
    saved.Restore(ctx);
    return active;
}

bool IsAmbientHijacked(uint32_t amb_va) {
    if (!amb_va || !g_has_hijacked_cars.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lock(g_remote_cars_mu);
    return g_amb_to_peer.find(amb_va) != g_amb_to_peer.end();
}

bool ShouldSkipAmbientAiUpdate(uint32_t amb_va) {
    if (!amb_va || !g_has_hijacked_cars.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lock(g_remote_cars_mu);
    auto mit = g_amb_to_peer.find(amb_va);
    if (mit == g_amb_to_peer.end()) return false;
    auto cit = g_peer_cars.find(mit->second);
    if (cit == g_peer_cars.end()) return false;
    // Let MC3's native road AI & physics drive --autobot cars on the physics-authority host!
    return !cit->second.native_ai_driven;
}

// Cast a static-world (FIXED buildings/roads only, stateIncludeFlags=0x04) probe via phLevelSimple::TestProbe.
bool CastStaticWorldRay(X86Context& ctx, uint8_t* base,
                        float ax, float ay, float az,
                        float bx, float by, float bz,
                        float out_hit_pos[3],
                        float out_hit_normal[3]) {
    if (!std::isfinite(ax) || !std::isfinite(ay) || !std::isfinite(az) ||
        !std::isfinite(bx) || !std::isfinite(by) || !std::isfinite(bz)) {
        return false;
    }
    const float dx = bx - ax, dy = by - ay, dz = bz - az;
    if (dx * dx + dy * dy + dz * dz < 1e-4f) return false;

    const uint32_t ph_level = safe_mem::Read32(kPhLevelGlobalPtr, 0u);
    if (!ph_level || !safe_mem::CanAccess(ph_level, 0x30u)) return false;

    const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
    const uint32_t scratch_va = (saved.esp - 256u) & ~0xFu;
    if (scratch_va < 0x10000u || !safe_mem::CanAccess(scratch_va - 256u, 512u)) {
        return false;
    }

    const bool need_isect = (out_hit_pos != nullptr || out_hit_normal != nullptr);
    const uint32_t seg_va = scratch_va;
    const uint32_t isect_va = need_isect ? (scratch_va + 0x20u) : 0u;
    WriteGuestFloat(seg_va + 0x00u, ax);
    WriteGuestFloat(seg_va + 0x04u, ay);
    WriteGuestFloat(seg_va + 0x08u, az);
    WriteGuestFloat(seg_va + 0x0Cu, bx);
    WriteGuestFloat(seg_va + 0x10u, by);
    WriteGuestFloat(seg_va + 0x14u, bz);

    if (isect_va != 0u) {
        ctx.esp = scratch_va;
        ctx.ecx = isect_va;
        X86_PUSH32(0u);
        sub_001A5530(ctx, base);
    }

    ctx.esp = scratch_va;
    X86_PUSH32(0x04u);        // stateIncludeFlags: state 2 (FIXED static buildings/roads only)
    X86_PUSH32(0xFFFFFFFFu);  // typeFlags
    X86_PUSH32(0xFFFFFFFFu);  // includeFlags
    X86_PUSH32(0x00000000u);  // excludeInst
    X86_PUSH32(isect_va);     // phIntersection* (NULL for fast boolean occlusion)
    X86_PUSH32(seg_va);       // const phSegment*
    ctx.ecx = ph_level;
    X86_PUSH32(0u);
    sub_002AA2A0(ctx, base);

    bool hit = ((ctx.eax & 0xFFu) != 0u);
    if (hit && isect_va != 0u) {
        auto read_f = [&](uint32_t off) {
            const uint32_t bits = safe_mem::Read32(isect_va + off, 0u);
            float f = 0.0f;
            std::memcpy(&f, &bits, sizeof(float));
            return f;
        };
        const float hx = read_f(0x04u);
        const float hy = read_f(0x08u);
        const float hz = read_f(0x0Cu);
        const float nx = read_f(0x10u);
        const float ny = read_f(0x14u);
        const float nz = read_f(0x18u);
        const float min_y = std::min(ay, by) - 1.5f;
        const float max_y = std::max(ay, by) + 1.5f;
        if (std::isfinite(hx) && std::isfinite(hy) && std::isfinite(hz) && hy >= min_y && hy <= max_y) {
            if (out_hit_pos) {
                out_hit_pos[0] = hx;
                out_hit_pos[1] = hy;
                out_hit_pos[2] = hz;
            }
            if (out_hit_normal) {
                const float nlen = std::sqrt(nx * nx + ny * ny + nz * nz);
                if (std::isfinite(nlen) && nlen > 0.1f) {
                    out_hit_normal[0] = nx / nlen;
                    out_hit_normal[1] = ny / nlen;
                    out_hit_normal[2] = nz / nlen;
                } else {
                    out_hit_normal[0] = 0.0f;
                    out_hit_normal[1] = 1.0f;
                    out_hit_normal[2] = 0.0f;
                }
            }
        } else {
            hit = false;
        }
    }

    saved.Restore(ctx);
    return hit;
}

// Enforce real gravity (9.81 m/s^2), road surface normal alignment, and horizontal building/wall collision
// on non-native-AI bot vehicles so they NEVER fly, clip through buildings, or teleport onto roofs.
void EnforceGravityAndBuildingCollision(X86Context& ctx, uint8_t* base,
                                        HijackedAmbientCar& hc,
                                        float prev_x, float prev_y, float prev_z,
                                        float dt) {
    float& nx = hc.smoothed_mat34[9];
    float& ny = hc.smoothed_mat34[10];
    float& nz = hc.smoothed_mat34[11];

    // 1. Horizontal building/wall sweep check (prev -> next + 2.3m bumper margin at chassis height +0.95m)
    const float hdx = nx - prev_x;
    const float hdz = nz - prev_z;
    const float hlen = std::sqrt(hdx * hdx + hdz * hdz);
    if (hlen > 0.04f && hlen < 22.0f) {
        constexpr float kCarRadius = 2.3f;
        const float dir_x = hdx / hlen;
        const float dir_z = hdz / hlen;
        const float probe_y = prev_y + 0.95f;
        float wall_pos[3]{}, wall_nrm[3]{};
        if (CastStaticWorldRay(ctx, base,
                               prev_x, probe_y, prev_z,
                               nx + dir_x * kCarRadius, probe_y, nz + dir_z * kCarRadius,
                               wall_pos, wall_nrm)) {
            // Static wall/building hit (mostly horizontal normal): stop cleanly outside the wall
            if (std::fabs(wall_nrm[1]) < 0.55f) {
                nx = wall_pos[0] + wall_nrm[0] * kCarRadius;
                nz = wall_pos[2] + wall_nrm[2] * kCarRadius;
            }
        }
    }

    // 2. Real gravity + short downward road probe (ONLY +1.5m above current chassis so roofs are NEVER hit!)
    constexpr float kGravity = 9.81f;
    hc.vel_y = std::max(hc.vel_y - kGravity * dt, -35.0f);
    ny = prev_y + hc.vel_y * dt;

    float gnd_pos[3]{}, gnd_nrm[3]{};
    const float ray_top = prev_y + 1.5f;
    const float ray_bot = std::min(prev_y, ny) - 12.0f;
    if (CastStaticWorldRay(ctx, base, nx, ray_top, nz, nx, ray_bot, nz, gnd_pos, gnd_nrm) &&
        gnd_nrm[1] >= 0.55f) {
        const float snap_margin = hc.grounded ? 0.45f : 0.08f;
        if (ny <= gnd_pos[1] + snap_margin) {
            ny = gnd_pos[1] + 0.04f;
            hc.vel_y = 0.0f;
            hc.grounded = true;

            // Smoothly tilt vehicle up-vector to match the road slope normal
            hc.smoothed_mat34[3] += (gnd_nrm[0] - hc.smoothed_mat34[3]) * 0.35f;
            hc.smoothed_mat34[4] += (gnd_nrm[1] - hc.smoothed_mat34[4]) * 0.35f;
            hc.smoothed_mat34[5] += (gnd_nrm[2] - hc.smoothed_mat34[5]) * 0.35f;
            OrthonormalizeBasis(hc.smoothed_mat34);
        } else {
            hc.grounded = false;
        }
    } else {
        hc.grounded = false;
    }
}

// Keep a network-driven remote player's mcRacer solid and collidable in MC3's native phLevel/phSimulator:
// 1. Unbound slots parked at Y=-500 go to sleep (phSleep->state=2) and get deactivated in phLevel (ph_states=2).
//    Reactivate them via phLevel::ActivateObject (sub_002A73C0) whenever a live player is bound nearby.
// 2. Skipping phCollider::Update (sub_002A45C0) left m_LastMatrix (+0x18..+0x44), m_LastVel (+0x48..+0x5C),
//    m_MaxDisp (+0x60), and flags (+0x74..+0x76) stale, causing phSimulator::CheckActiveVsActive / phImpact::TestPair
//    to miss collisions. Sync those exact fields + keep phSleep awake so local vs remote impacts resolve solidly!
void SyncRemoteColliderForSolidCollision(X86Context& ctx, uint8_t* base,
                                         uint32_t ph_level, uint32_t ph_states,
                                         uint32_t veh_car_va, uint32_t veh_mat_va,
                                         const float prev_mat34[12], const float cur_mat34[12],
                                         const float vel[3], float yaw_rate,
                                         bool ghost_active, bool is_far) {
    if (!veh_mat_va || !safe_mem::CanAccess(veh_mat_va + 0x10u, 48u)) return;
    WriteRawMat34(veh_mat_va + 0x10u, cur_mat34);

    if (!veh_car_va || !safe_mem::CanAccess(veh_car_va + 0x0Cu, 4u)) return;
    const uint32_t veh_sim = safe_mem::Read32(veh_car_va + 0x08u, 0u);
    const uint32_t collider = (veh_sim && safe_mem::CanAccess(veh_sim + 0x6Cu, 4u))
                                  ? safe_mem::Read32(veh_sim + 0x68u, 0u)
                                  : 0u;
    if (!collider || !safe_mem::CanAccess(collider, 0x78u)) return;

    const uint32_t col_inst = safe_mem::Read32(collider + 0x04u, 0u);
    if (col_inst != 0u && col_inst != veh_mat_va && safe_mem::CanAccess(col_inst + 0x10u, 48u)) {
        WriteRawMat34(col_inst + 0x10u, cur_mat34);
    }
    const uint32_t ics = safe_mem::Read32(collider + 0x10u, 0u);
    if (ics && safe_mem::CanAccess(ics + 0x5Cu, 48u)) {
        float ics_mat[12]{};
        ComputeIcsMatFromInstMat(collider, cur_mat34, ics_mat);
        WriteRawMat34(ics + 0x5Cu, ics_mat);
    }

    auto sync_collider_state = [&]() {
        const float dx = cur_mat34[9] - prev_mat34[9];
        const float dy = cur_mat34[10] - prev_mat34[10];
        const float dz = cur_mat34[11] - prev_mat34[11];
        const float disp = std::sqrt(dx * dx + dy * dy + dz * dz);
        const bool snap = (!std::isfinite(disp) || disp > 5.0f);
        WriteRawMat34(collider + 0x18u, snap ? cur_mat34 : prev_mat34);

        const float vx = std::isfinite(vel[0]) ? vel[0] : 0.0f;
        const float vy = std::isfinite(vel[1]) ? vel[1] : 0.0f;
        const float vz = std::isfinite(vel[2]) ? vel[2] : 0.0f;
        const float wy = std::isfinite(yaw_rate) ? yaw_rate : 0.0f;
        WriteGuestFloat(collider + 0x48u, vx);
        WriteGuestFloat(collider + 0x4Cu, vy);
        WriteGuestFloat(collider + 0x50u, vz);
        WriteGuestFloat(collider + 0x54u, 0.0f);
        WriteGuestFloat(collider + 0x58u, wy);
        WriteGuestFloat(collider + 0x5Cu, 0.0f);
        WriteGuestFloat(collider + 0x60u, snap ? 0.0f : std::min(disp, 4.0f));
        WriteGuestFloat(collider + 0x68u, 0.0f);
        kernel::W32(collider + 0x6Cu, 0u);
        kernel::W32(collider + 0x70u, 0u);
        WriteByteFlag(collider + 0x74u, 0u);
        // Setting +0x75 = 0 forces phSimulator::CheckActiveVsActive (sub_0029D5C0) to run full narrowphase
        // phImpact::TestPair (sub_002A0F90) rather than taking the asleep/static skip fast-path.
        WriteByteFlag(collider + 0x75u, 0u);
        WriteByteFlag(collider + 0x76u, 0u);

        const uint32_t sleep_obj = safe_mem::Read32(collider + 0x64u, 0u);
        if (sleep_obj && safe_mem::CanAccess(sleep_obj, 0x18u)) {
            if (!is_far && !ghost_active) {
                kernel::W32(sleep_obj + 0x04u, 1u);   // phSleep::AWAKE
                WriteByteFlag(sleep_obj + 0x14u, 1u); // prevent phSimulator::Update from deactivating
            } else {
                WriteByteFlag(sleep_obj + 0x14u, 0u);
            }
        }
    };

    sync_collider_state();

    // Reactivate in phLevel if MC3 previously put this mcRacer slot to sleep (state == 2 INACTIVE).
    if (!is_far && !ghost_active && ph_level != 0u && ph_states != 0u) {
        const uint16_t level_idx = safe_mem::Read16(veh_mat_va + 0x08u, 0xFFFFu);
        if (level_idx != 0xFFFFu && safe_mem::CanAccess(ph_states + level_idx, 1u)) {
            const uint8_t ph_state = safe_mem::Read8(ph_states + level_idx, 0xFFu);
            if (ph_state == 2u) {
                const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
                const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
                if (scratch_va >= 0x10000u && safe_mem::CanAccess(scratch_va - 256u, 384u)) {
                    ctx.esp = scratch_va;
                    X86_PUSH32(0u);  // always_active = false
                    X86_PUSH32(collider);
                    X86_PUSH32(static_cast<uint32_t>(level_idx));
                    ctx.ecx = ph_level;
                    X86_PUSH32(0u);
                    sub_002A73C0(ctx, base);
                }
                saved.Restore(ctx);
                sync_collider_state();
            }
        }
    }
}

void UpdateAmbientCollisionAndVis(X86Context& ctx, uint8_t* base,
                                  uint32_t ph_level, uint32_t vis_grid,
                                  uint32_t amb_va, uint16_t level_idx) {
    const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
    const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
    if (scratch_va < 0x10000u || !safe_mem::CanAccess(scratch_va - 256u, 384u)) {
        return;
    }

    // 1. Update PHLEVEL broadphase collision location so vehicle-vs-vehicle collisions work solidly
    if (ph_level != 0u && level_idx != 0xFFFFu && safe_mem::CanAccess(ph_level, 4u)) {
        const uint32_t vtbl = safe_mem::Read32(ph_level, 0u);
        const uint32_t fn_update_obj = (vtbl && safe_mem::CanAccess(vtbl + 0x20u, 4u))
                                           ? safe_mem::Read32(vtbl + 0x20u, 0u)
                                           : 0u;
        if (fn_update_obj != 0u) {
            ctx.esp = scratch_va;
            X86_PUSH32(static_cast<uint32_t>(level_idx));
            ctx.ecx = ph_level;
            X86_PUSH32(0u);
            x86_icall(ctx, base, fn_update_obj);
        }
    }

    // 2. Update MC3's spatial render visibility sector so the 3D car renders in any city block
    if (vis_grid != 0u && safe_mem::CanAccess(vis_grid, 4u)) {
        ctx.esp = scratch_va;
        X86_PUSH32(amb_va);
        ctx.ecx = vis_grid;
        X86_PUSH32(0u);
        sub_002B74B0(ctx, base);
    }

    saved.Restore(ctx);
}

void ReleaseAmbientCrashCollider(X86Context& ctx, uint8_t* base, uint32_t amb_va) {
    const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
    const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
    if (scratch_va < 0x10000u || !safe_mem::CanAccess(scratch_va - 256u, 384u)) {
        return;
    }
    ctx.esp = scratch_va;
    ctx.ecx = amb_va;
    X86_PUSH32(0u);
    sub_00073340(ctx, base);
    saved.Restore(ctx);
}

// Immediately park a released/disconnected online mcRacer slot far below the map (Y=-500) with zero
// velocity, cleared transient FX, and updated PHLEVEL/vis-grid so it disappears cleanly and NEVER stays
// on the road or wakes up as an AI NPC racer!
void ParkReleasedOnlineRacerSlot(X86Context& ctx, uint8_t* base,
                                 uint32_t ph_level, uint32_t vis_grid,
                                 uint32_t racer_va, uint32_t veh_car_va, uint32_t veh_mat_va) {
    if (veh_car_va != 0u) {
        ResetRemoteVehCarTransientFx(veh_car_va);
    }
    static constexpr float kHiddenMat[12] = {
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 1.0f,
        0.0f, -500.0f, 0.0f
    };
    TeleportVehCarPhysicsAndMat(veh_car_va, veh_mat_va, kHiddenMat);
    if (racer_va != 0u && veh_mat_va != 0u && safe_mem::CanAccess(veh_mat_va + 0x08u, 2u)) {
        const uint16_t level_idx = safe_mem::Read16(veh_mat_va + 0x08u, 0xFFFFu);
        UpdateAmbientCollisionAndVis(ctx, base, ph_level, vis_grid, racer_va + 0x0Cu, level_idx);
    }
}

void SyncRemoteCarsToAmbientPool(X86Context& ctx, uint8_t* base, uint32_t amb_mgr) {
    if (!g_online_cruise_active.load(std::memory_order_relaxed) || !game::Opt().online_mode) {
        if (g_has_hijacked_cars.load(std::memory_order_relaxed)) {
            ClearRemoteCarBindings();
        }
        return;
    }

    const uint32_t ph_level_pre = safe_mem::Read32(kPhLevelGlobalPtr, 0u);
    const uint32_t vis_grid_pre = safe_mem::Read32(kRenderVisGridPtr, 0u);

    static thread_local std::vector<online::RemoteVehicleState> s_peers;
    static thread_local std::unordered_map<uint32_t, std::string> s_peer_checked_zone_model;
    online::CollectRemoteVehicles(s_peers);
    for (const auto& p : s_peers) {
        if (p.bot_mode >= 0 || p.player_id == 0u || p.vehicle.model.empty()) continue;
        auto it = s_peer_checked_zone_model.find(p.player_id);
        if (it == s_peer_checked_zone_model.end() || it->second != p.vehicle.model) {
            s_peer_checked_zone_model[p.player_id] = p.vehicle.model;
            online::ReportPeerVehicleZoneClass(p.player_id, IsVehicleModelZoneClass(p.vehicle.model));
        }
    }
    if (online::IsInOnlineRaceSession() && !s_peers.empty()) {
        s_peers.erase(
            std::remove_if(s_peers.begin(), s_peers.end(),
                           [](const online::RemoteVehicleState& p) {
                               return (p.bot_mode >= 0) || !online::IsPeerInActiveOnlineRace(p.player_id);
                           }),
            s_peers.end());
    }
    if (s_peers.empty()) {
        std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> to_park;
        if (g_has_hijacked_cars.load(std::memory_order_relaxed)) {
            {
                std::lock_guard<std::mutex> lock(g_remote_cars_mu);
                for (const auto& [pid, hc] : g_peer_cars) {
                    if (hc.is_racer && hc.amb_va != 0u) {
                        to_park.emplace_back(hc.amb_va, hc.veh_car_va, hc.veh_mat_va);
                    }
                }
            }
            ClearRemoteCarBindings();
            for (const auto& [rva, vc, vm] : to_park) {
                ParkReleasedOnlineRacerSlot(ctx, base, ph_level_pre, vis_grid_pre, rva, vc, vm);
            }
        }
        RefreshOnlineExtraSlotTable();
        return;
    }

    const int16_t amb_count_raw = amb_mgr ? static_cast<int16_t>(safe_mem::Read16(amb_mgr + 0x12Cu, 0u)) : 0;
    const uint32_t amb_array = amb_mgr ? safe_mem::Read32(amb_mgr + 0x130u, 0u) : 0u;
    const uint32_t ph_level = safe_mem::Read32(kPhLevelGlobalPtr, 0u);
    const uint32_t ph_states = ph_level ? safe_mem::Read32(ph_level + 0x20u, 0u) : 0u;
    const uint32_t vis_grid = safe_mem::Read32(kRenderVisGridPtr, 0u);

    const uint32_t roam_mgr = safe_mem::Read32(kRacerMgrGlobalPtr, 0u);
    const int32_t roam_count_raw = roam_mgr ? static_cast<int32_t>(safe_mem::Read32(roam_mgr, 0u)) : 0;
    const uint32_t roam_entries = roam_mgr ? safe_mem::Read32(roam_mgr + 0x08u, 0u) : 0u;
    const bool racer_pool_ready = (roam_mgr != 0u && roam_count_raw > 0 && roam_count_raw <= 32 && roam_entries != 0u);
    const uint32_t racer_count = racer_pool_ready ? static_cast<uint32_t>(roam_count_raw) : 0u;
    const uint32_t racer_end = racer_pool_ready ? (roam_entries + racer_count * kRacerStride) : 0u;

    const bool pool_ready = (amb_count_raw > 0 && amb_count_raw <= 128 && amb_array != 0u &&
                             ph_level != 0u && ph_states != 0u);
    const uint32_t amb_count = pool_ready ? static_cast<uint32_t>(amb_count_raw) : 0u;
    const uint32_t amb_end = pool_ready ? (amb_array + amb_count * kAmbientStride) : 0u;

    const bool have_local = g_local_car_valid.load(std::memory_order_relaxed);
    const float lx = g_local_car_x.load(std::memory_order_relaxed);
    const float ly = g_local_car_y.load(std::memory_order_relaxed);
    const float lz = g_local_car_z.load(std::memory_order_relaxed);
    float cam_eye[3]{};
    const bool have_cam_eye = online::GetCameraEye(cam_eye);
    const bool bot_authority = online::IsBotAuthority();
    const uint64_t now_ms = SteadyNowMs();

    // Probe active flags for loaded mcRacer (vehCar) race cars outside g_remote_cars_mu (never hold mutex across guest calls!)
    bool racer_active[32]{};
    if (racer_pool_ready) {
        for (uint32_t slot = 0; slot < racer_count; ++slot) {
            const uint32_t r = roam_entries + slot * kRacerStride;
            racer_active[slot] = IsRacerHookmanActive(ctx, base, r);
        }
    }

    // 1. Prune stale bindings and allocate slots under g_remote_cars_mu
    //    Priority 1: ONLY our dedicated online-only tuned MC3 race cars (slot >= max(orig_count, live ev->num_racers)) —
    //                NEVER hijack real Career Challengers / Hookmen even if challenge count changes mid-session!
    //    Priority 2: Ambient traffic pool fallback when more bots/players exist than dedicated online race cars
    const uint32_t live_city_mgr = safe_mem::Read32(0x00533E24u, 0u);
    const uint32_t live_ev = (live_city_mgr && safe_mem::CanAccess(live_city_mgr, 0x08u))
                                 ? safe_mem::Read32(live_city_mgr + 0x04u, 0u)
                                 : 0u;
    const bool live_cruise_ev_match =
        (live_ev != 0u && live_ev == g_online_racer_patch.ev_va && safe_mem::CanAccess(live_ev, 0x20u) &&
         (safe_mem::Read32(live_ev + 0x10u, 0u) == 1u || online::IsInOnlineRaceSession()));
    const uint32_t live_orig_count =
        live_cruise_ev_match
            ? (g_online_racer_patch.is_online_race_session
                   ? g_online_racer_patch.online_slot_start
                   : std::max(g_online_racer_patch.orig_count,
                              safe_mem::Read32(live_ev + 0x18u, g_online_racer_patch.orig_count)))
            : racer_count;
    const bool online_racer_slots_ready =
        racer_pool_ready && g_online_racer_patch.active && live_cruise_ev_match && live_orig_count < racer_count;
    const uint32_t first_online_racer_slot =
        online_racer_slots_ready ? live_orig_count : racer_count;
    std::vector<std::pair<uint32_t, uint32_t>> teleported_racers;  // (racer_va, veh_mat_va) needing vis-grid update
    std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> released_racers;  // (racer_va, veh_car_va, veh_mat_va) to park
    if (online_racer_slots_ready || pool_ready) {
        std::lock_guard<std::mutex> lock(g_remote_cars_mu);
        std::vector<uint32_t> used_road_ambs;

        // Always process real human players BEFORE AI bots so humans have top priority for MC3 race car slots.
        std::stable_sort(s_peers.begin(), s_peers.end(),
                         [](const online::RemoteVehicleState& a, const online::RemoteVehicleState& b) {
                             return (a.bot_mode < 0) > (b.bot_mode < 0);
                         });

        for (auto it = g_peer_cars.begin(); it != g_peer_cars.end();) {
            bool still_here = false;
            for (const auto& p : s_peers) {
                if (p.player_id == it->first) {
                    still_here = true;
                    break;
                }
            }
            if (still_here) {
                it->second.last_seen_peer_ms = now_ms;
            }
            const uint32_t a = it->second.amb_va;
            bool valid_ptr = false;
            if (it->second.is_racer) {
                valid_ptr = online_racer_slots_ready &&
                            (a >= roam_entries + first_online_racer_slot * kRacerStride && a < racer_end &&
                             ((a - roam_entries) % kRacerStride) == 0u);
            } else {
                valid_ptr = pool_ready && (a >= amb_array && a < amb_end && ((a - amb_array) % kAmbientStride) == 0u);
            }
            // Allow a 400ms grace window on transient packet/sort misses so cars & radar never flicker!
            const bool expired = !still_here && (now_ms > it->second.last_seen_peer_ms + 400ull);
            if (expired || !valid_ptr) {
                if (it->second.is_racer && it->second.veh_car_va != 0u) {
                    released_racers.emplace_back(a, it->second.veh_car_va, it->second.veh_mat_va);
                }
                online::LogNet("INFO", it->second.is_racer ? "RACER" : "AMBIENT",
                               "Released %s slot #%u (0x%08X) from peer #%u",
                               it->second.is_racer ? "mcRacer" : "ambient", it->second.slot_idx, a, it->first);
                if (it->second.is_racer) g_racer_to_peer.erase(a);
                else g_amb_to_peer.erase(a);
                it = g_peer_cars.erase(it);
            } else {
                ++it;
            }
        }

        // Helper to pick a distinct nearby road lane from an active ambient traffic car for MC3 race car road spawn
        auto find_distinct_road_lane = [&](float out_mat[12]) -> bool {
            if (!pool_ready || !have_local) return false;
            float best_road_score = -1e9f;
            uint32_t best_road_amb = 0u;
            bool found_road = false;
            for (uint32_t aslot = 0; aslot < amb_count; ++aslot) {
                const uint32_t amb = amb_array + aslot * kAmbientStride;
                if (g_amb_to_peer.find(amb) != g_amb_to_peer.end()) continue;
                if (std::find(used_road_ambs.begin(), used_road_ambs.end(), amb) != used_road_ambs.end()) continue;
                if (!safe_mem::CanAccess(amb, kAmbientStride)) continue;
                const uint16_t lidx = safe_mem::Read16(amb + 0x2Cu, 0xFFFFu);
                if (lidx == 0xFFFFu || safe_mem::Read32(amb + 0xFCu, 0u) == 0u) continue;
                float am[12]{};
                ReadRawMat34(amb + 0x34u, am);
                if (!std::isfinite(am[9]) || !std::isfinite(am[10]) || !std::isfinite(am[11])) continue;
                const float adx = am[9] - lx;
                const float adz = am[11] - lz;
                const float adist = std::sqrt(adx * adx + adz * adz);
                const float rscore = (adist >= 35.0f && adist <= 220.0f)
                                         ? (1000.0f - std::fabs(adist - 95.0f))
                                         : -std::fabs(adist - 95.0f);
                if (rscore > best_road_score) {
                    best_road_score = rscore;
                    best_road_amb = amb;
                    std::memcpy(out_mat, am, sizeof(am));
                    found_road = true;
                }
            }
            if (found_road) {
                used_road_ambs.push_back(best_road_amb);
                out_mat[10] += 0.45f;
            }
            return found_road;
        };

        for (const auto& peer : s_peers) {
            const bool is_host_bot = (bot_authority && peer.bot_mode >= 0);
            auto existing = g_peer_cars.find(peer.player_id);
            if (existing != g_peer_cars.end()) {
                const bool was_host_bot = existing->second.native_ai_driven || existing->second.host_static_anchored;
                existing->second.native_ai_driven = (bot_authority && peer.bot_mode == 1);
                existing->second.host_static_anchored = (bot_authority && peer.bot_mode == 0);
                // If an already-bound mcRacer just promoted from guest -> host bot authority (BOT_AUTH 1 arrived),
                // ensure both its visual matrix AND physics ICS are on a real nearby road once.
                if (existing->second.is_racer && !was_host_bot && is_host_bot &&
                    existing->second.veh_mat_va != 0u && safe_mem::CanAccess(existing->second.veh_mat_va + 0x10u, 48u)) {
                    float cur_m[12]{};
                    ReadMat34(existing->second.veh_mat_va, cur_m);
                    bool need_tp = !std::isfinite(cur_m[10]) || cur_m[10] < -100.0f;
                    if (!need_tp && have_local) {
                        const float rdx = cur_m[9] - lx;
                        const float rdz = cur_m[11] - lz;
                        if (rdx * rdx + rdz * rdz > 320.0f * 320.0f) need_tp = true;
                    }
                    if (need_tp) {
                        float road_mat[12]{};
                        if (find_distinct_road_lane(road_mat)) {
                            std::memcpy(existing->second.smoothed_mat34, road_mat, sizeof(road_mat));
                            TeleportVehCarPhysicsAndMat(existing->second.veh_car_va, existing->second.veh_mat_va, road_mat);
                            teleported_racers.push_back({existing->second.amb_va, existing->second.veh_mat_va});
                        }
                    }
                }
                // Upgrade ambient fallback -> dedicated online MC3 race car, OR upgrade a real player onto a free
                // online MC3 race car slot whose loaded model matches their exact synced car model!
                bool should_upgrade = false;
                if (online_racer_slots_ready) {
                    if (!existing->second.is_racer) {
                        for (uint32_t slot = first_online_racer_slot; slot < racer_count; ++slot) {
                            const uint32_t r = roam_entries + slot * kRacerStride;
                            if (g_racer_to_peer.find(r) != g_racer_to_peer.end()) continue;
                            if (!safe_mem::CanAccess(r, kRacerStride)) continue;
                            const uint32_t vc = safe_mem::Read32(r + 0x20u, 0u);
                            const uint32_t vm = vc ? safe_mem::Read32(vc + 0x1Cu, 0u) : 0u;
                            const uint32_t vp = vc ? safe_mem::Read32(vc + 0x08u, 0u) : 0u;
                            if (vc && vm && vp && safe_mem::CanAccess(vm + 0x10u, 48u)) {
                                should_upgrade = true;
                                break;
                            }
                        }
                    } else if (peer.bot_mode < 0 && !peer.vehicle.model.empty() &&
                               existing->second.slot_idx < 32u &&
                               g_online_racer_patch.slot_models[existing->second.slot_idx] != peer.vehicle.model) {
                        for (uint32_t slot = first_online_racer_slot; slot < racer_count && slot < 32u; ++slot) {
                            if (g_online_racer_patch.slot_models[slot] != peer.vehicle.model) continue;
                            const uint32_t r = roam_entries + slot * kRacerStride;
                            if (g_racer_to_peer.find(r) != g_racer_to_peer.end()) continue;
                            if (!safe_mem::CanAccess(r, kRacerStride)) continue;
                            const uint32_t vc = safe_mem::Read32(r + 0x20u, 0u);
                            const uint32_t vm = vc ? safe_mem::Read32(vc + 0x1Cu, 0u) : 0u;
                            const uint32_t vp = vc ? safe_mem::Read32(vc + 0x08u, 0u) : 0u;
                            if (vc && vm && vp && safe_mem::CanAccess(vm + 0x10u, 48u)) {
                                should_upgrade = true;
                                break;
                            }
                        }
                    }
                }
                if (!should_upgrade) {
                    continue;
                }
                if (existing->second.is_racer) {
                    if (existing->second.veh_car_va != 0u) {
                        ResetRemoteVehCarTransientFx(existing->second.veh_car_va);
                    }
                    g_racer_to_peer.erase(existing->second.amb_va);
                } else {
                    g_amb_to_peer.erase(existing->second.amb_va);
                }
                g_peer_cars.erase(existing);
            }

            // If a real human player arrives and all mcRacer slots are taken by bots, free one bot slot for the human.
            if (online_racer_slots_ready && peer.bot_mode < 0) {
                bool any_free_racer = false;
                for (uint32_t slot = first_online_racer_slot; slot < racer_count; ++slot) {
                    const uint32_t r = roam_entries + slot * kRacerStride;
                    if (g_racer_to_peer.find(r) == g_racer_to_peer.end()) {
                        any_free_racer = true;
                        break;
                    }
                }
                if (!any_free_racer) {
                    for (auto bit = g_peer_cars.begin(); bit != g_peer_cars.end(); ++bit) {
                        if (!bit->second.is_racer) continue;
                        bool is_bot_peer = false;
                        for (const auto& sp : s_peers) {
                            if (sp.player_id == bit->first && sp.bot_mode >= 0) {
                                is_bot_peer = true;
                                break;
                            }
                        }
                        if (is_bot_peer) {
                            if (bit->second.veh_car_va != 0u) {
                                ResetRemoteVehCarTransientFx(bit->second.veh_car_va);
                            }
                            g_racer_to_peer.erase(bit->second.amb_va);
                            g_peer_cars.erase(bit);
                            break;
                        }
                    }
                }
            }

            // Priority 1: Bind ONLY our dedicated online-only MC3 race cars (never Career Challengers!)
            bool bound = false;
            if (online_racer_slots_ready) {
                uint32_t best_slot = 0xFFFFFFFFu;
                uint32_t best_racer = 0u;
                uint32_t best_veh_car = 0u;
                uint32_t best_veh_mat = 0u;
                float best_score = -1e9f;

                for (uint32_t slot = first_online_racer_slot; slot < racer_count; ++slot) {
                    const uint32_t r = roam_entries + slot * kRacerStride;
                    if (g_racer_to_peer.find(r) != g_racer_to_peer.end()) continue;
                    if (!safe_mem::CanAccess(r, kRacerStride)) continue;
                    const uint32_t vc = safe_mem::Read32(r + 0x20u, 0u);
                    const uint32_t vm = vc ? safe_mem::Read32(vc + 0x1Cu, 0u) : 0u;
                    const uint32_t vp = vc ? safe_mem::Read32(vc + 0x08u, 0u) : 0u;
                    if (!vc || !vm || !vp || !safe_mem::CanAccess(vm + 0x10u, 48u)) continue;

                    float score = 20000.0f;
                    // Strongly prefer slots whose loaded MC3 car model & paint match the remote player's VEH_INFO!
                    // If a peer drives a DIFFERENT car from the local player, penalize local_player_model slots
                    // so they pick another distinct preloaded car instead of looking like the player's own car.
                    if (peer.bot_mode < 0 && !peer.vehicle.model.empty() && slot < 32u) {
                        if (g_online_racer_patch.slot_models[slot] == peer.vehicle.model) {
                            score += 50000.0f;
                            if (!peer.vehicle.custom_b64.empty() &&
                                g_online_racer_patch.slot_custom_b64[slot] == peer.vehicle.custom_b64) {
                                score += 15000.0f;
                            }
                            if (g_online_racer_patch.slot_paint_color[slot] == peer.vehicle.paint_color) {
                                score += 5000.0f;
                            }
                            if (g_online_racer_patch.slot_paint_finish[slot] == peer.vehicle.paint_finish) {
                                score += 2000.0f;
                            }
                        } else if (!g_online_racer_patch.local_player_model.empty() &&
                                   peer.vehicle.model != g_online_racer_patch.local_player_model &&
                                   g_online_racer_patch.slot_models[slot] == g_online_racer_patch.local_player_model) {
                            score -= 15000.0f;
                        }
                    }
                    if (have_local) {
                        float cur_mat[12]{};
                        ReadMat34(vm, cur_mat);
                        const float dx = cur_mat[9] - lx;
                        const float dz = cur_mat[11] - lz;
                        const float dist = std::sqrt(dx * dx + dz * dz);
                        score -= is_host_bot ? std::fabs(dist - 110.0f) : -dist;
                    }
                    if (score > best_score) {
                        best_score = score;
                        best_slot = slot;
                        best_racer = r;
                        best_veh_car = vc;
                        best_veh_mat = vm;
                    }
                }

                if (best_racer != 0u) {
                    HijackedAmbientCar hc{};
                    hc.player_id = peer.player_id;
                    hc.slot_idx = best_slot;
                    hc.is_racer = true;
                    hc.amb_va = best_racer;
                    hc.veh_car_va = best_veh_car;
                    hc.veh_mat_va = best_veh_mat;
                    hc.native_ai_driven = (bot_authority && peer.bot_mode == 1);
                    hc.host_static_anchored = (bot_authority && peer.bot_mode == 0);
                    if (is_host_bot) {
                        ReadMat34(best_veh_mat, hc.smoothed_mat34);
                        // If this online-spawned race car was parked out of sight (y < -100) or too far,
                        // move BOTH its visual matrix AND its rigid-body physics ICS onto a distinct road lane!
                        bool needs_road_spawn = !std::isfinite(hc.smoothed_mat34[10]) || hc.smoothed_mat34[10] < -100.0f;
                        if (!needs_road_spawn && have_local) {
                            const float rdx = hc.smoothed_mat34[9] - lx;
                            const float rdz = hc.smoothed_mat34[11] - lz;
                            if (rdx * rdx + rdz * rdz > 280.0f * 280.0f) needs_road_spawn = true;
                        }
                        if (needs_road_spawn) {
                            float best_road_mat[12]{};
                            if (find_distinct_road_lane(best_road_mat)) {
                                std::memcpy(hc.smoothed_mat34, best_road_mat, sizeof(best_road_mat));
                                TeleportVehCarPhysicsAndMat(best_veh_car, best_veh_mat, hc.smoothed_mat34);
                                teleported_racers.push_back({best_racer, best_veh_mat});
                            }
                        }
                        hc.grounded = true;
                    } else {
                        std::memcpy(hc.smoothed_mat34, peer.mat34, sizeof(hc.smoothed_mat34));
                    }
                    hc.initialized = true;
                    hc.last_update_ms = now_ms;
                    hc.last_seen_peer_ms = now_ms;
                    g_peer_cars.emplace(peer.player_id, hc);
                    g_racer_to_peer[best_racer] = peer.player_id;
                    bound = true;
                    online::LogNet("INFO", "RACER",
                                   "Bound peer #%u ('%s', bot_mode=%d, auth=%d) -> RACE CAR mcRacer slot #%u (racer=0x%08X veh_car=0x%08X active=%d pos=(%.1f,%.1f,%.1f))",
                                   peer.player_id, peer.nickname.c_str(), peer.bot_mode, bot_authority ? 1 : 0,
                                   best_slot, best_racer, best_veh_car, racer_active[best_slot] ? 1 : 0,
                                   hc.smoothed_mat34[9], hc.smoothed_mat34[10], hc.smoothed_mat34[11]);
                }
            }

            // NEVER convert AI bots into normal ambient traffic cars when MC3 race car slots are active!
            // Real human players still keep ambient fallback if >9 humans join the same city simultaneously.
            if (bound || !pool_ready || (online_racer_slots_ready && peer.bot_mode >= 0)) continue;

            // Priority 2: Fallback to ambient traffic pool for overflow real human players only
            uint32_t best_slot = 0xFFFFFFFFu;
            uint32_t best_amb = 0u;
            float best_score = -1e9f;

            for (uint32_t slot = 0; slot < amb_count; ++slot) {
                const uint32_t amb = amb_array + slot * kAmbientStride;
                if (g_amb_to_peer.find(amb) != g_amb_to_peer.end()) continue;
                if (std::find(used_road_ambs.begin(), used_road_ambs.end(), amb) != used_road_ambs.end()) continue;
                if (!safe_mem::CanAccess(amb, kAmbientStride)) continue;

                const uint16_t level_idx = safe_mem::Read16(amb + 0x2Cu, 0xFFFFu);
                if (level_idx == 0xFFFFu) continue;
                const uint32_t amb_type = safe_mem::Read32(amb + 0x138u, 0u);
                if (!amb_type || !safe_mem::CanAccess(amb_type + 0x294u, 4u)) continue;
                if (safe_mem::Read32(amb_type + 0x294u, 0u) == 6u) continue;
                if (safe_mem::Read32(amb + 0xECu, 0u) != 0u) continue;
                if (safe_mem::Read32(amb + 0x13Cu, 0u) != 0u) continue;

                const uint8_t ph_state = safe_mem::Read8(ph_states + level_idx, 0xFFu);
                const uint32_t lane = safe_mem::Read32(amb + 0xFCu, 0u);
                if (ph_state > 2u || lane == 0u) continue;

                float score = 1.0f;
                if (have_local) {
                    float cur_mat[12]{};
                    ReadRawMat34(amb + 0x34u, cur_mat);
                    const float dx = cur_mat[9] - lx;
                    const float dz = cur_mat[11] - lz;
                    const float dist = std::sqrt(dx * dx + dz * dz);
                    if (is_host_bot) {
                        if (dist >= 30.0f && dist <= 180.0f) {
                            score = 1000.0f - std::fabs(dist - 90.0f);
                        } else {
                            score = -std::fabs(dist - 90.0f);
                        }
                    } else {
                        score = dist;
                    }
                }
                if (score > best_score) {
                    best_score = score;
                    best_slot = slot;
                    best_amb = amb;
                }
            }

            if (best_amb != 0u) {
                HijackedAmbientCar hc{};
                hc.player_id = peer.player_id;
                hc.slot_idx = best_slot;
                hc.is_racer = false;
                hc.amb_va = best_amb;
                hc.native_ai_driven = (bot_authority && peer.bot_mode == 1);
                hc.host_static_anchored = (bot_authority && peer.bot_mode == 0);
                if (is_host_bot) {
                    ReadRawMat34(best_amb + 0x34u, hc.smoothed_mat34);
                    hc.grounded = true;
                } else {
                    std::memcpy(hc.smoothed_mat34, peer.mat34, sizeof(hc.smoothed_mat34));
                }
                hc.initialized = true;
                hc.last_update_ms = now_ms;
                hc.last_seen_peer_ms = now_ms;
                g_peer_cars.emplace(peer.player_id, hc);
                g_amb_to_peer[best_amb] = peer.player_id;
                online::LogNet("INFO", "AMBIENT",
                               "Bound peer #%u ('%s', bot_mode=%d, auth=%d) -> ambient fallback slot #%u (amb=0x%08X pos=(%.1f,%.1f,%.1f))",
                               peer.player_id, peer.nickname.c_str(), peer.bot_mode, bot_authority ? 1 : 0,
                               best_slot, best_amb,
                               hc.smoothed_mat34[9], hc.smoothed_mat34[10], hc.smoothed_mat34[11]);
            }
        }
        g_has_hijacked_cars.store(!g_peer_cars.empty(), std::memory_order_relaxed);
    }

    // Park any released/disconnected mcRacer slots immediately below the map so they vanish cleanly.
    for (const auto& [rva, vc, vm] : released_racers) {
        ParkReleasedOnlineRacerSlot(ctx, base, ph_level, vis_grid, rva, vc, vm);
    }
    // Sweep any unbound online mcRacer slots that are still sitting above Y=-200 (e.g. left behind after
    // disconnect or race grid reset) and park them cleanly underground so they never linger as NPCs!
    if (online_racer_slots_ready) {
        std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> stray_unbound;
        {
            std::lock_guard<std::mutex> lock(g_remote_cars_mu);
            for (uint32_t slot = first_online_racer_slot; slot < racer_count; ++slot) {
                const uint32_t rva = roam_entries + slot * kRacerStride;
                if (g_racer_to_peer.find(rva) != g_racer_to_peer.end()) continue;
                if (!safe_mem::CanAccess(rva + 0x18u, 4u)) continue;
                const uint32_t vc = safe_mem::Read32(rva + 0x14u, 0u);
                const uint32_t vm = (vc && safe_mem::CanAccess(vc + 0x20u, 4u)) ? safe_mem::Read32(vc + 0x1Cu, 0u) : 0u;
                if (vm && safe_mem::CanAccess(vm + 0x38u, 4u)) {
                    const float ry = ReadGuestFloat(vm + 0x38u, -500.0f);
                    if (std::isfinite(ry) && ry > -200.0f) {
                        stray_unbound.emplace_back(rva, vc, vm);
                    }
                }
            }
        }
        for (const auto& [rva, vc, vm] : stray_unbound) {
            ParkReleasedOnlineRacerSlot(ctx, base, ph_level, vis_grid, rva, vc, vm);
        }
    }

    // Update physics broadphase + render visibility grid for any newly road-teleported mcRacer outside the mutex.
    for (const auto& [racer_va, vm_va] : teleported_racers) {
        const uint16_t level_idx = safe_mem::Read16(vm_va + 0x08u, 0xFFFFu);
        UpdateAmbientCollisionAndVis(ctx, base, ph_level, vis_grid, racer_va + 0x0Cu, level_idx);
    }

    // 2. Drive each bound race car / ambient car with real gravity & building collision + occlusion raycasts.
    // Batch g_peer_cars snapshot & write-back into 2 lock acquisitions total instead of 3*N per frame.
    static thread_local std::unordered_map<uint32_t, HijackedAmbientCar> s_peer_cars_snap;
    s_peer_cars_snap.clear();
    {
        std::lock_guard<std::mutex> lock(g_remote_cars_mu);
        for (const auto& peer : s_peers) {
            auto it = g_peer_cars.find(peer.player_id);
            if (it != g_peer_cars.end()) {
                s_peer_cars_snap.emplace(peer.player_id, it->second);
            }
        }
    }

    static thread_local std::vector<std::pair<uint32_t, HijackedAmbientCar>> s_peer_cars_dirty;
    s_peer_cars_dirty.clear();

    // Apply up to 4 remote cars per frame so entering a crowded city or race start renders all
    // bumpers and bodykit parts immediately without visible multi-frame pop-in delay.
    int visual_applies_this_frame = 0;
    constexpr int kMaxVisualAppliesPerFrame = 4;

    for (const auto& peer : s_peers) {
        HijackedAmbientCar hc{};
        bool has_car = false;
        auto snap_it = s_peer_cars_snap.find(peer.player_id);
        if (snap_it != s_peer_cars_snap.end()) {
            hc = snap_it->second;
            has_car = true;
        }
        bool car_dirty = false;

        float render_x = peer.mat34[9];
        float render_y = peer.mat34[10];
        float render_z = peer.mat34[11];

        if (has_car && hc.is_racer && hc.amb_va != 0u && hc.veh_mat_va != 0u &&
            safe_mem::CanAccess(hc.veh_mat_va + 0x10u, 48u)) {
            const float dt = std::clamp(
                (now_ms > hc.last_update_ms) ? float(now_ms - hc.last_update_ms) * 0.001f : (1.0f / 60.0f),
                0.001f, 0.08f);
            hc.last_update_ms = now_ms;
            car_dirty = true;

            if (hc.native_ai_driven || hc.host_static_anchored) {
                // Host-authority mcRacer (vehCar):
                // - --autobot: MC3's native street-racer AI (aiVehicleOpponent) drives the tuned vehCar on real roads!
                // - --bot: brake-locked under MC3's native vehSim gravity, suspension, and crash physics!
                if (hc.host_static_anchored) {
                    ApplyVehCarBrakeLock(ctx, base, hc.veh_car_va);
                }
                float live_mat[12]{};
                ReadMat34(hc.veh_mat_va, live_mat);
                if (std::isfinite(live_mat[9]) && std::isfinite(live_mat[10]) && std::isfinite(live_mat[11])) {
                    const float ddx = live_mat[9] - hc.smoothed_mat34[9];
                    const float ddz = live_mat[11] - hc.smoothed_mat34[11];
                    const float est_speed = hc.host_static_anchored
                                                ? 0.0f
                                                : std::clamp(std::sqrt(ddx * ddx + ddz * ddz) / dt, 0.0f, 95.0f);
                    std::memcpy(hc.smoothed_mat34, live_mat, sizeof(live_mat));
                    hc.initialized = true;
                    hc.grounded = true;
                    hc.vel_y = 0.0f;
                    online::SendBotState(peer.player_id, peer.city_id, live_mat, est_speed);
                    render_x = live_mat[9];
                    render_y = live_mat[10];
                    render_z = live_mat[11];
                }
            } else {
                // Guest client or remote human player bound to a tuned mcRacer (vehCar):
                // Dead-reckoned velocity extrapolation + live steering, brake lights, wheel momentum & NOS flames!
                float prev_mat34[12]{};
                const bool had_prev_mat = hc.initialized;
                if (had_prev_mat) {
                    std::memcpy(prev_mat34, hc.smoothed_mat34, sizeof(prev_mat34));
                }
                const float prev_x = hc.smoothed_mat34[9];
                const float prev_y = hc.smoothed_mat34[10];
                const float prev_z = hc.smoothed_mat34[11];
                ExtrapolateAndBlendRemoteMat34(hc, peer, dt);
                if (!had_prev_mat) {
                    std::memcpy(prev_mat34, hc.smoothed_mat34, sizeof(prev_mat34));
                }
                if (peer.bot_mode >= 0) {
                    EnforceGravityAndBuildingCollision(ctx, base, hc, prev_x, prev_y, prev_z, dt);
                } else {
                    // Floor-only road anti-sink guard for remote human cars: compensates for fallback-model
                    // CG/wheel height differences, slope extrapolation, and bridge decks without ever pulling
                    // airborne/jumping cars downward!
                    const uint32_t vsim = safe_mem::Read32(hc.veh_car_va + 0x08u, 0u);
                    const uint32_t vcol = (vsim && safe_mem::CanAccess(vsim + 0x6Cu, 4u))
                                              ? safe_mem::Read32(vsim + 0x68u, 0u)
                                              : 0u;
                    const float rest_clear = ReadVehInstRestClearance(vsim, vcol);
                    float gnd_pos[3]{}, gnd_nrm[3]{};
                    const float px = hc.smoothed_mat34[9];
                    const float py = hc.smoothed_mat34[10];
                    const float pz = hc.smoothed_mat34[11];
                    if (std::isfinite(px) && std::isfinite(py) && std::isfinite(pz) &&
                        CastStaticWorldRay(ctx, base, px, py + 1.25f, pz, px, py - 1.50f, pz, gnd_pos, gnd_nrm) &&
                        gnd_nrm[1] > 0.45f) {
                        const float min_inst_y = gnd_pos[1] + rest_clear;
                        if (py < min_inst_y - 0.02f && (min_inst_y - py) < 1.35f) {
                            hc.smoothed_mat34[10] = min_inst_y;
                        }
                    }
                }
                const float r_ref_x = have_cam_eye ? cam_eye[0] : lx;
                const float r_ref_y = have_cam_eye ? cam_eye[1] : ly;
                const float r_ref_z = have_cam_eye ? cam_eye[2] : lz;
                const float rdx = hc.smoothed_mat34[9] - r_ref_x;
                const float rdy = hc.smoothed_mat34[10] - r_ref_y;
                const float rdz = hc.smoothed_mat34[11] - r_ref_z;
                const bool is_far = (have_cam_eye || have_local) &&
                                    ((rdx * rdx + rdy * rdy + rdz * rdz) > (220.0f * 220.0f));
                // Keep native mcRacerStats display name synced to the remote player's real online nickname
                // so MC3's Finish Screen & Race Standings show real player names instead of native bot names!
                if (g_online_racer_patch.active && g_online_racer_patch.is_online_race_session &&
                    peer.bot_mode < 0 && !peer.nickname.empty() && live_ev != 0u &&
                    safe_mem::CanAccess(live_ev + 0x65Cu, 4u)) {
                    const uint32_t live_stats_va = safe_mem::Read32(live_ev + 0x658u, 0u);
                    SetRacerStatsDisplayName(ctx, base, live_stats_va, hc.slot_idx,
                                             g_online_racer_patch.total_count, peer.nickname);
                }
                if (game::Opt().online_show_mods && peer.bot_mode < 0 &&
                    g_online_racer_patch.alloc_vdata_va != 0u &&
                    hc.slot_idx >= g_online_racer_patch.online_slot_start &&
                    hc.slot_idx < 32u) {
                    const uint32_t slot_vdata_va =
                        g_online_racer_patch.alloc_vdata_va +
                        (hc.slot_idx - g_online_racer_patch.online_slot_start) * 0x108u;
                    const bool same_model =
                        !peer.vehicle.model.empty() &&
                        g_online_racer_patch.slot_models[hc.slot_idx] == peer.vehicle.model;
                    game::online_visuals::VisualSyncResult vsr{};
                    if (same_model) {
                        vsr = game::online_visuals::SyncLiveRemoteSlotVData(
                            base, slot_vdata_va, g_online_racer_patch.slot_models[hc.slot_idx],
                            peer.vehicle, g_online_racer_patch.slot_custom_b64[hc.slot_idx],
                            peer.player_id);
                        if (vsr.changed) {
                            g_online_racer_patch.slot_paint_finish[hc.slot_idx] = peer.vehicle.paint_finish;
                            g_online_racer_patch.slot_paint_color[hc.slot_idx] = peer.vehicle.paint_color;
                            g_online_racer_patch.slot_rim_id[hc.slot_idx] = peer.vehicle.rim_id;
                        }
                    } else if (!peer.vehicle.model.empty()) {
                        // Peer joined mid-cruise in an unpreloaded model: safely apply universal cosmetics
                        // (paint, rims, window tint/neon) without touching model-specific bodykit slots.
                        vsr = game::online_visuals::SyncSafePartialCosmetics(
                            base, slot_vdata_va, peer.vehicle,
                            g_online_racer_patch.slot_paint_finish[hc.slot_idx],
                            g_online_racer_patch.slot_paint_color[hc.slot_idx],
                            g_online_racer_patch.slot_rim_id[hc.slot_idx],
                            g_online_racer_patch.slot_partial_sig[hc.slot_idx]);
                    }
                    if (vsr.changed) {
                        g_online_racer_patch.slot_visual_pending[hc.slot_idx] = true;
                        g_online_racer_patch.slot_visual_dirty_mask[hc.slot_idx] |= vsr.dirty_mask;
                        g_online_racer_patch.slot_visual_needs_bodykit[hc.slot_idx] |= vsr.bodykit_changed;
                    }
                    if (g_online_racer_patch.slot_visual_pending[hc.slot_idx] &&
                        visual_applies_this_frame < kMaxVisualAppliesPerFrame) {
                        const uint32_t veh_model = safe_mem::Read32(hc.veh_car_va + 0x0Cu, 0u);
                        if (veh_model && safe_mem::CanAccess(veh_model + 0x2F4u, 4u) &&
                            safe_mem::Read32(veh_model + 0x2F0u, 0u) != 0u) {
                            const uint32_t pending_mask =
                                g_online_racer_patch.slot_visual_dirty_mask[hc.slot_idx]
                                    ? g_online_racer_patch.slot_visual_dirty_mask[hc.slot_idx]
                                    : 0x3FFFu;
                            kernel::W32(slot_vdata_va + 0x08u, pending_mask);
                            const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
                            const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
                            if (scratch_va >= 0x10000u && safe_mem::CanAccess(scratch_va - 0x400u, 0x480u)) {
                                ctx.esp = scratch_va;
                                X86_PUSH32(slot_vdata_va);
                                ctx.ecx = veh_model;
                                X86_PUSH32(0u);
                                sub_000F96C0(ctx, base);

                                // ALWAYS rebuild bodykit/bumper visibility masks (sub_000F8100 is a tiny <1us
                                // bitmask loop); skipping it after paint/rim/partial applies hid bumpers!
                                ctx.esp = scratch_va;
                                ctx.ecx = veh_model;
                                X86_PUSH32(0u);
                                sub_000F8100(ctx, base);
                            }
                            saved.Restore(ctx);
                            g_online_racer_patch.slot_visual_pending[hc.slot_idx] = false;
                            g_online_racer_patch.slot_visual_needs_bodykit[hc.slot_idx] = false;
                            g_online_racer_patch.slot_masks_inited[hc.slot_idx] = true;
                            g_online_racer_patch.slot_visual_dirty_mask[hc.slot_idx] = 0u;
                            ++visual_applies_this_frame;
                        }
                    } else if (!g_online_racer_patch.slot_masks_inited[hc.slot_idx]) {
                        // Ensure initial spawned remote car has its full bumper/bodykit mask populated on frame 0!
                        const uint32_t veh_model = safe_mem::Read32(hc.veh_car_va + 0x0Cu, 0u);
                        if (veh_model && safe_mem::CanAccess(veh_model + 0x2F4u, 4u) &&
                            safe_mem::Read32(veh_model + 0x2F0u, 0u) != 0u) {
                            const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
                            const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
                            if (scratch_va >= 0x10000u && safe_mem::CanAccess(scratch_va - 0x400u, 0x480u)) {
                                ctx.esp = scratch_va;
                                ctx.ecx = veh_model;
                                X86_PUSH32(0u);
                                sub_000F8100(ctx, base);
                            }
                            saved.Restore(ctx);
                            g_online_racer_patch.slot_masks_inited[hc.slot_idx] = true;
                        }
                    }
                }
                ApplyRemoteVehCarVisuals(ctx, base, hc.veh_car_va, peer, hc.smoothed_vel, hc, is_far);
                const bool effective_ghost =
                    hc.ghost_active || (BetaFeaturesActive() && game::Opt().online_ghost_mode);
                SyncRemoteColliderForSolidCollision(
                    ctx, base, ph_level, ph_states,
                    hc.veh_car_va, hc.veh_mat_va,
                    prev_mat34, hc.smoothed_mat34,
                    hc.smoothed_vel, peer.yaw_rate,
                    effective_ghost, is_far);
                const uint16_t level_idx = safe_mem::Read16(hc.veh_mat_va + 0x08u, 0xFFFFu);
                UpdateAmbientCollisionAndVis(ctx, base, ph_level, vis_grid, hc.amb_va + 0x0Cu, level_idx);
                render_x = hc.smoothed_mat34[9];
                render_y = hc.smoothed_mat34[10];
                render_z = hc.smoothed_mat34[11];
            }
        } else if (has_car && !hc.is_racer && hc.amb_va != 0u && safe_mem::CanAccess(hc.amb_va, kAmbientStride)) {
            car_dirty = true;
            hc.ghost_active = (peer.visual_flags & online::kVehFlagGhost) != 0u;
            const float dt = std::clamp(
                (now_ms > hc.last_update_ms) ? float(now_ms - hc.last_update_ms) * 0.001f : (1.0f / 60.0f),
                0.001f, 0.08f);
            hc.last_update_ms = now_ms;

            if (hc.native_ai_driven) {
                // --autobot on physics authority: MC3's OWN native aiVehicleAmbient engine drives this car
                // along real city roads with real gravity, road slopes, traffic rules, and building collision!
                float live_mat[12]{};
                ReadRawMat34(hc.amb_va + 0x34u, live_mat);
                if (std::isfinite(live_mat[9]) && std::isfinite(live_mat[10]) && std::isfinite(live_mat[11])) {
                    std::memcpy(hc.smoothed_mat34, live_mat, sizeof(live_mat));
                    hc.initialized = true;
                    hc.grounded = true;
                    hc.vel_y = 0.0f;

                    const uint32_t spd_bits = safe_mem::Read32(hc.amb_va + 0xE0u, 0u);
                    float live_speed = 0.0f;
                    std::memcpy(&live_speed, &spd_bits, sizeof(float));
                    if (!std::isfinite(live_speed)) live_speed = 0.0f;

                    // Keep car model crisp when nearby or stopped/slow
                    float dist_player = 50.0f;
                    if (have_local) {
                        const float pdx = live_mat[9] - lx;
                        const float pdy = live_mat[10] - ly;
                        const float pdz = live_mat[11] - lz;
                        dist_player = std::sqrt(pdx * pdx + pdy * pdy + pdz * pdz);
                    }
                    const uint8_t lod = ComputeDynamicAmbientRemoteLod(dist_player, std::fabs(live_speed) * 3.6f);
                    WriteByteFlag(hc.amb_va + 0xB1u, lod);

                    // Stream authoritative grounded road-AI state to the server so all clients & NavSystem map stay synced
                    online::SendBotState(peer.player_id, peer.city_id, live_mat, live_speed);

                    render_x = live_mat[9];
                    render_y = live_mat[10];
                    render_z = live_mat[11];
                }
            } else {
                const uint32_t collider = safe_mem::Read32(hc.amb_va + 0x13Cu, 0u);
                if (collider != 0u) {
                    // Active player crash! Let MC3's native rigid-body phCollider drive gravity + building/car impact.
                    if (hc.crash_start_ms == 0ull) hc.crash_start_ms = now_ms;
                    float phys_mat[12]{};
                    ReadRawMat34(hc.amb_va + 0x34u, phys_mat);
                    render_x = phys_mat[9];
                    render_y = phys_mat[10];
                    render_z = phys_mat[11];
                    std::memcpy(hc.smoothed_mat34, phys_mat, sizeof(phys_mat));
                    if (bot_authority && peer.bot_mode >= 0) {
                        online::SendBotState(peer.player_id, peer.city_id, phys_mat, 0.0f);
                    }
                    const float ddx = phys_mat[9] - peer.mat34[9];
                    const float ddz = phys_mat[11] - peer.mat34[11];
                    const uint64_t crash_limit_ms = hc.host_static_anchored ? 1400ull : 900ull;
                    if (now_ms >= hc.crash_start_ms + crash_limit_ms ||
                        (!hc.host_static_anchored && (ddx * ddx + ddz * ddz) > 324.0f)) {
                        ReleaseAmbientCrashCollider(ctx, base, hc.amb_va);
                        hc.crash_start_ms = 0ull;
                        hc.vel_y = 0.0f;
                        hc.grounded = false;
                    }
                } else {
                    hc.crash_start_ms = 0ull;
                    const float prev_x = hc.smoothed_mat34[9];
                    const float prev_y = hc.smoothed_mat34[10];
                    const float prev_z = hc.smoothed_mat34[11];

                    if (hc.host_static_anchored) {
                        // Stationary --bot on physics authority: stay parked on real road with real gravity & wall collision
                        EnforceGravityAndBuildingCollision(ctx, base, hc, prev_x, prev_y, prev_z, dt);
                    } else {
                        ExtrapolateAndBlendRemoteMat34(hc, peer, dt);
                        // For guest/fallback bots, always enforce gravity + building collision so they never fly or clip walls
                        if (peer.bot_mode >= 0) {
                            EnforceGravityAndBuildingCollision(ctx, base, hc, prev_x, prev_y, prev_z, dt);
                        }
                    }

                    // Write both physics matrix (+0x34) and render matrix (+0x74)
                    WriteRawMat34(hc.amb_va + 0x34u, hc.smoothed_mat34);
                    WriteRawMat34(hc.amb_va + 0x74u, hc.smoothed_mat34);

                    // Sync ambient AI pos (+0xC8), forward = -c (+0xD4), and speed (+0xE0)
                    const float eff_speed = hc.host_static_anchored ? 0.0f : peer.speed_mps;
                    WriteGuestFloat(hc.amb_va + 0xC8u, hc.smoothed_mat34[9]);
                    WriteGuestFloat(hc.amb_va + 0xCCu, hc.smoothed_mat34[10]);
                    WriteGuestFloat(hc.amb_va + 0xD0u, hc.smoothed_mat34[11]);
                    WriteGuestFloat(hc.amb_va + 0xD4u, -hc.smoothed_mat34[6]);
                    WriteGuestFloat(hc.amb_va + 0xD8u, -hc.smoothed_mat34[7]);
                    WriteGuestFloat(hc.amb_va + 0xDCu, -hc.smoothed_mat34[8]);
                    WriteGuestFloat(hc.amb_va + 0xE0u, eff_speed);

                    // Spin wheels proportionally to forward speed
                    if (std::fabs(eff_speed) > 0.2f) {
                        const uint16_t cur_spin = safe_mem::Read16(hc.amb_va + 0x140u, 0u);
                        const uint16_t delta_spin = static_cast<uint16_t>(
                            std::lround(std::fabs(eff_speed) * dt * 16.0f));
                        kernel::W16(hc.amb_va + 0x140u, static_cast<uint16_t>((cur_spin + delta_spin) & 0x7Fu));
                    }

                    // Keep high-detail car model LOD active when nearby
                    float dist_player = 50.0f;
                    if (have_local) {
                        const float pdx = hc.smoothed_mat34[9] - lx;
                        const float pdy = hc.smoothed_mat34[10] - ly;
                        const float pdz = hc.smoothed_mat34[11] - lz;
                        dist_player = std::sqrt(pdx * pdx + pdy * pdy + pdz * pdz);
                    }
                    const uint8_t lod = ComputeDynamicAmbientRemoteLod(dist_player, std::fabs(eff_speed) * 3.6f);
                    WriteByteFlag(hc.amb_va + 0xB1u, lod);

                    // Update physics broadphase + render visibility sector
                    const uint16_t level_idx = safe_mem::Read16(hc.amb_va + 0x2Cu, 0xFFFFu);
                    UpdateAmbientCollisionAndVis(ctx, base, ph_level, vis_grid, hc.amb_va, level_idx);

                    if (hc.host_static_anchored) {
                        online::SendBotState(peer.player_id, peer.city_id, hc.smoothed_mat34, 0.0f);
                    }

                    render_x = hc.smoothed_mat34[9];
                    render_y = hc.smoothed_mat34[10];
                    render_z = hc.smoothed_mat34[11];
                }
            }
        }

        // Excess server bots beyond MC3's dedicated mcRacer slots are intentionally NOT converted to normal traffic cars;
        // hide their floating name tag so there are never ghost labels without an MC3 car underneath.
        if (!has_car && online_racer_slots_ready && peer.bot_mode >= 0) {
            online::SetPeerRenderState(peer.player_id, false, 0.0f, 0.0f, 0.0f, true);
            continue;
        }

        // 3. Distance cull + anti-flicker 2-ray + 8-frame hysteresis occlusion test for the 3D floating name tag
        bool raw_occluded = false;
        const float ref_x = have_cam_eye ? cam_eye[0] : lx;
        const float ref_y = have_cam_eye ? cam_eye[1] : ly;
        const float ref_z = have_cam_eye ? cam_eye[2] : lz;
        if (have_cam_eye || have_local) {
            const float dx = render_x - ref_x;
            const float dy = render_y - ref_y;
            const float dz = render_z - ref_z;
            if (dx * dx + dy * dy + dz * dz > kMaxArrowCullDistSq) {
                // Beyond max render distance: cull immediately with zero raycast cost
                raw_occluded = true;
            } else if (have_cam_eye) {
                // Require BOTH body (+1.5m) and roof (+2.8m) rays to be blocked so thin poles, signs, trees,
                // and guardrails never cause playername flickering!
                const bool hit_low = CastStaticWorldRay(ctx, base,
                                                        cam_eye[0], cam_eye[1], cam_eye[2],
                                                        render_x, render_y + 1.5f, render_z,
                                                        nullptr, nullptr);
                if (hit_low) {
                    raw_occluded = CastStaticWorldRay(ctx, base,
                                                      cam_eye[0], cam_eye[1], cam_eye[2],
                                                      render_x, render_y + 2.8f, render_z,
                                                      nullptr, nullptr);
                }
            }
        }
        bool eff_occluded = raw_occluded;
        if (has_car) {
            if (raw_occluded) {
                hc.occluded_streak = static_cast<uint8_t>(std::min<uint32_t>(hc.occluded_streak + 1u, 12u));
                if (hc.occluded_streak >= 8u) {
                    hc.occluded_state = true;
                }
            } else {
                hc.occluded_streak = 0u;
                hc.occluded_state = false;
            }
            eff_occluded = hc.occluded_state;
            car_dirty = true;
        }
        if (car_dirty) {
            s_peer_cars_dirty.emplace_back(peer.player_id, hc);
        }
        online::SetPeerRenderState(peer.player_id, true, render_x, render_y, render_z, eff_occluded);
    }

    if (!s_peer_cars_dirty.empty()) {
        std::lock_guard<std::mutex> lock(g_remote_cars_mu);
        for (const auto& [pid, updated_hc] : s_peer_cars_dirty) {
            auto it = g_peer_cars.find(pid);
            if (it != g_peer_cars.end() && it->second.amb_va == updated_hc.amb_va) {
                it->second = updated_hc;
            }
        }
    }

    // Online-only geometry reduction for non-hijacked civilian NPC ambient traffic beyond 32 m:
    // lowers background traffic mesh density without touching online player cars or offline singleplayer.
    if (have_local && pool_ready && amb_array != 0u && amb_count > 0u) {
        std::lock_guard<std::mutex> lock(g_remote_cars_mu);
        for (uint32_t i = 0u; i < amb_count; ++i) {
            const uint32_t amb_va = amb_array + i * kAmbientStride;
            if (g_amb_to_peer.find(amb_va) != g_amb_to_peer.end()) continue;
            if (!safe_mem::CanAccess(amb_va, kAmbientStride)) continue;
            const float ax = ReadGuestFloat(amb_va + 0x58u, lx);
            const float ay = ReadGuestFloat(amb_va + 0x5Cu, ly);
            const float az = ReadGuestFloat(amb_va + 0x60u, lz);
            const float adx = ax - lx;
            const float ady = ay - ly;
            const float adz = az - lz;
            if ((adx * adx + ady * ady + adz * adz) >= (32.0f * 32.0f)) {
                const uint8_t cur_lod = safe_mem::Read8(amb_va + 0xB1u, 0u);
                if (cur_lod == 0u) {
                    WriteByteFlag(amb_va + 0xB1u, 1u);
                }
            }
        }
    }

    RefreshOnlineExtraSlotTable();
}

// Draw native directional yellow arrows for all active remote players/bots on BOTH
// minimap (hudMapLocal) and fullscreen NavSystem map (hudMapGlobal) — no text labels on maps.
void DrawOnlineArrowsOnMap(X86Context& ctx, uint8_t* base, uint32_t hud_map_va) {
    if (!hud_map_va || !game::Opt().online_mode || !g_online_cruise_active.load(std::memory_order_relaxed)) {
        return;
    }

    static thread_local std::vector<online::RemoteVehicleState> s_peers;
    online::CollectRemoteVehicles(s_peers);
    if (online::IsInOnlineRaceSession() && !s_peers.empty()) {
        s_peers.erase(
            std::remove_if(s_peers.begin(), s_peers.end(),
                           [](const online::RemoteVehicleState& p) {
                               return (p.bot_mode >= 0) || !online::IsPeerInActiveOnlineRace(p.player_id);
                           }),
            s_peers.end());
    }
    if (s_peers.empty()) return;

    if (!safe_mem::CanAccess(hud_map_va, 4u)) return;
    const uint32_t vtbl = safe_mem::Read32(hud_map_va, 0u);
    const uint32_t fn_get_scale = (vtbl && safe_mem::CanAccess(vtbl + 0x7Cu, 4u))
                                      ? safe_mem::Read32(vtbl + 0x7Cu, 0u)
                                      : 0u;
    if (!fn_get_scale) return;

    const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
    const uint32_t scratch_va = (saved.esp - 256u) & ~0xFu;
    if (scratch_va < 0x10000u || !safe_mem::CanAccess(scratch_va - 256u, 512u)) {
        return;
    }

    // Query this hudMap's native directional icon scale (minimap vs fullscreen NavSystem zoom)
    ctx.esp = scratch_va;
    ctx.ecx = hud_map_va;
    X86_PUSH32(0u);
    x86_icall(ctx, base, fn_get_scale);
    float icon_scale = static_cast<float>(X87_ST(0));
    x87_pop(ctx);
    if (!std::isfinite(icon_scale) || icon_scale <= 0.0001f) {
        saved.Restore(ctx);
        return;
    }

    const uint32_t mat_va = scratch_va + 0x00u;         // 48 bytes (Matrix34)
    const uint32_t black_rgba_va = scratch_va + 0x30u;  // 16 bytes (Vector4 RGBA outline)
    const uint32_t yellow_rgba_va = scratch_va + 0x40u; // 16 bytes (Vector4 RGBA bright yellow)

    WriteGuestFloat(black_rgba_va + 0x00u, 0.0f);
    WriteGuestFloat(black_rgba_va + 0x04u, 0.0f);
    WriteGuestFloat(black_rgba_va + 0x08u, 0.0f);
    WriteGuestFloat(black_rgba_va + 0x0Cu, 1.0f);

    WriteGuestFloat(yellow_rgba_va + 0x00u, 1.0f);
    WriteGuestFloat(yellow_rgba_va + 0x04u, 0.90f);
    WriteGuestFloat(yellow_rgba_va + 0x08u, 0.08f);
    WriteGuestFloat(yellow_rgba_va + 0x0Cu, 1.0f);

    const uint32_t outline_scale_bits = FloatToBits(icon_scale * 1.28f);
    const uint32_t fill_scale_bits = FloatToBits(icon_scale);

    for (const auto& peer : s_peers) {
        float mat[12]{};
        bool got_live_mat = false;
        // Prefer the bound car's live/native-AI matrix continuously (no short timestamp cliff that causes flicker).
        // When MC3 race car slots are active, only show radar arrows for bots that are bound to an MC3 race car
        // (real human players ALWAYS show on radar).
        {
            std::lock_guard<std::mutex> lock(g_remote_cars_mu);
            auto it = g_peer_cars.find(peer.player_id);
            if (it != g_peer_cars.end() && it->second.initialized) {
                std::memcpy(mat, it->second.smoothed_mat34, sizeof(mat));
                got_live_mat = true;
            }
        }
        if (!got_live_mat) {
            if (g_online_racer_patch.active && peer.bot_mode >= 0) {
                continue;
            }
            std::memcpy(mat, peer.mat34, sizeof(mat));
        }

        WriteRawMat34(mat_va, mat);

        // Pass 1: crisp black outline
        ctx.esp = scratch_va;
        X86_PUSH32(1u);
        X86_PUSH32(outline_scale_bits);
        X86_PUSH32(mat_va);
        X86_PUSH32(black_rgba_va);
        ctx.ecx = hud_map_va;
        X86_PUSH32(0u);
        sub_000BB310(ctx, base);

        // Pass 2: vivid yellow directional arrow
        ctx.esp = scratch_va;
        X86_PUSH32(1u);
        X86_PUSH32(fill_scale_bits);
        X86_PUSH32(mat_va);
        X86_PUSH32(yellow_rgba_va);
        ctx.ecx = hud_map_va;
        X86_PUSH32(0u);
        sub_000BB310(ctx, base);
    }

    saved.Restore(ctx);
}

// Place a vehCar onto the road using MC3's native vehCarSim::PlaceOnRoad (sub_00120B00) so the
// vertical PHLEVEL probe snaps exact road height + slope + that car's wheel/suspension rest height,
// then syncs ICS, phInst, col_inst, collider m_LastMatrix (preventing frame-0 swept collision slam
// into the ground!), and calls phLevel::SetMatrix ([vtbl + 0x8C]) identically to sub_001D01E0!
void SyncColliderNoSweepAfterPlace(uint32_t veh_sim, uint32_t veh_mat_va,
                                   const float inst_mat34[12], const float ics_mat34[12] = nullptr) {
    if (veh_mat_va != 0u && safe_mem::CanAccess(veh_mat_va + 0x10u, 48u)) {
        WriteRawMat34(veh_mat_va + 0x10u, inst_mat34);
    }
    const uint32_t collider = (veh_sim && safe_mem::CanAccess(veh_sim + 0x6Cu, 4u))
                                  ? safe_mem::Read32(veh_sim + 0x68u, 0u)
                                  : 0u;
    if (!collider || !safe_mem::CanAccess(collider, 0x78u)) return;
    const uint32_t col_inst = safe_mem::Read32(collider + 0x04u, 0u);
    if (col_inst != 0u && col_inst != veh_mat_va && safe_mem::CanAccess(col_inst + 0x10u, 48u)) {
        WriteRawMat34(col_inst + 0x10u, inst_mat34);
    }
    const uint32_t ics = safe_mem::Read32(collider + 0x10u, 0u);
    if (ics && safe_mem::CanAccess(ics + 0x2Cu, 0x60u)) {
        for (uint32_t off = 0x2Cu; off < 0x5Cu; off += 4u) {
            WriteGuestFloat(ics + off, 0.0f);
        }
        if (ics_mat34 != nullptr) {
            WriteRawMat34(ics + 0x5Cu, ics_mat34);
        } else {
            float computed_ics[12]{};
            ComputeIcsMatFromInstMat(collider, inst_mat34, computed_ics);
            WriteRawMat34(ics + 0x5Cu, computed_ics);
        }
    }
    // Critical: match collider->m_LastMatrix (+0x18) to the placed inst matrix and zero m_LastVel/m_MaxDisp
    // so phSimulator never computes a huge frame-0 swept collision from Grid 0 -> Grid N that punches into the road!
    WriteRawMat34(collider + 0x18u, inst_mat34);
    for (uint32_t off = 0x48u; off <= 0x68u; off += 4u) {
        WriteGuestFloat(collider + off, 0.0f);
    }
}

bool PlaceVehCarOnRoad(X86Context& ctx, uint8_t* base, uint32_t veh_car_va, uint32_t veh_mat_va,
                       float mat34_io[12]) {
    if (!veh_car_va || !safe_mem::CanAccess(veh_car_va + 0x0Cu, 4u)) {
        TeleportVehCarPhysicsAndMat(veh_car_va, veh_mat_va, mat34_io);
        return false;
    }
    const uint32_t veh_sim = safe_mem::Read32(veh_car_va + 0x08u, 0u);
    const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
    const uint32_t scratch_mat_va = (saved.esp - 128u) & ~0xFu;
    const uint32_t call_esp = (scratch_mat_va - 64u) & ~0xFu;
    if (!veh_sim || call_esp < 0x10000u || !safe_mem::CanAccess(call_esp - 0x400u, 0x500u)) {
        saved.Restore(ctx);
        TeleportVehCarPhysicsAndMat(veh_car_va, veh_mat_va, mat34_io);
        return false;
    }

    const float ref_y = mat34_io[10];
    float probe_mat[12]{};
    std::memcpy(probe_mat, mat34_io, sizeof(probe_mat));
    probe_mat[10] = ref_y + 0.50f;  // Probe cleanly from well above sloped asphalt/curbs
    WriteRawMat34(scratch_mat_va, probe_mat);

    ctx.esp = call_esp;
    X86_PUSH32(scratch_mat_va);
    ctx.ecx = veh_sim;
    X86_PUSH32(0u);
    sub_00120B00(ctx, base);
    saved.Restore(ctx);

    const uint32_t collider = safe_mem::CanAccess(veh_sim + 0x6Cu, 4u)
                                  ? safe_mem::Read32(veh_sim + 0x68u, 0u)
                                  : 0u;
    const uint32_t ics = (collider && safe_mem::CanAccess(collider + 0x14u, 4u))
                             ? safe_mem::Read32(collider + 0x10u, 0u)
                             : 0u;
    if (ics && safe_mem::CanAccess(ics + 0x5Cu, 48u)) {
        float grounded_ics[12]{};
        ReadRawMat34(ics + 0x5Cu, grounded_ics);
        bool ok = true;
        for (int i = 0; i < 12; ++i) {
            if (!std::isfinite(grounded_ics[i])) ok = false;
        }
        if (ok && grounded_ics[10] > -100.0f) {
            float grounded_inst[12]{};
            ComputeInstMatFromIcsMat(collider, grounded_ics, grounded_inst);
            // Guard against probes hitting a lower tunnel/underpass layer below the track deck:
            if (grounded_inst[10] < ref_y - 2.5f) {
                const float lift = (ref_y + 0.15f) - grounded_inst[10];
                grounded_inst[10] += lift;
                grounded_ics[10] += lift;
            }
            std::memcpy(mat34_io, grounded_inst, sizeof(grounded_inst));
            SyncColliderNoSweepAfterPlace(veh_sim, veh_mat_va, grounded_inst, grounded_ics);

            // Call MC3's native phLevel::SetMatrix ([vtbl + 0x8C]) identically to sub_001D01E0 @ 001D042D
            const uint32_t ph_level = safe_mem::Read32(kPhLevelGlobalPtr, 0u);
            const uint16_t level_idx = veh_mat_va ? safe_mem::Read16(veh_mat_va + 0x08u, 0xFFFFu) : 0xFFFFu;
            if (ph_level && level_idx != 0xFFFFu && safe_mem::CanAccess(ph_level, 4u)) {
                const uint32_t vtbl = safe_mem::Read32(ph_level, 0u);
                const uint32_t fn_set_mat = (vtbl && safe_mem::CanAccess(vtbl + 0x90u, 4u))
                                                ? safe_mem::Read32(vtbl + 0x8Cu, 0u)
                                                : 0u;
                if (fn_set_mat != 0u) {
                    const SavedGuestRegs s2 = SavedGuestRegs::Save(ctx);
                    const uint32_t m_va = (s2.esp - 128u) & ~0xFu;
                    const uint32_t e2 = (m_va - 64u) & ~0xFu;
                    if (e2 >= 0x10000u && safe_mem::CanAccess(e2 - 0x200u, 0x300u)) {
                        WriteRawMat34(m_va, grounded_inst);
                        ctx.esp = e2;
                        X86_PUSH32(m_va);
                        X86_PUSH32(static_cast<uint32_t>(level_idx));
                        ctx.ecx = ph_level;
                        X86_PUSH32(0u);
                        x86_icall(ctx, base, fn_set_mat);
                    }
                    s2.Restore(ctx);
                }
            }
            return true;
        }
    }
    float fallback_ics[12]{};
    ComputeIcsMatFromInstMat(collider, mat34_io, fallback_ics);
    SyncColliderNoSweepAfterPlace(veh_sim, veh_mat_va, mat34_io, fallback_ics);
    return false;
}

// Staggered starting grid placement for 2+ player online races:
// Host stays on native Grid Slot 0; guests deterministically take native Bot Grid Slots 1..N-1
// (exact road-aligned elevation, heading & stagger copied from mcRacer[grid_slot - 1]), or a clean
// road-aligned staggered offset behind Grid 0 as fallback, then snapped via PlaceVehCarOnRoad!
thread_local uint32_t g_online_race_grid_applied_gen = 0u;

void ApplyOnlineRaceStartingGridPosition(X86Context& ctx, uint8_t* base, bool force_from_reset) {
    if (!game::Opt().online_mode || !online::IsInOnlineRaceSession() ||
        !g_online_racer_patch.active || !g_online_racer_patch.is_online_race_session) {
        return;
    }
    const uint32_t session_gen = online::GetOnlineRaceSessionGen();
    if (!force_from_reset && session_gen != 0u && g_online_race_grid_applied_gen == session_gen) {
        return;
    }

    const int grid_slot = online::GetLocalOnlineRaceGridSlot();
    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    const uint32_t local_player = car_mgr ? safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    const uint32_t local_veh_car = local_player ? safe_mem::Read32(local_player + 0x14u, 0u) : 0u;
    const uint32_t local_veh_mat = local_veh_car ? safe_mem::Read32(local_veh_car + 0x1Cu, 0u) : 0u;
    if (!local_veh_car || !local_veh_mat || !safe_mem::CanAccess(local_veh_mat + 0x10u, 48u)) {
        return;
    }

    float grid0_mat[12]{};
    ReadMat34(local_veh_mat, grid0_mat);
    bool grid0_valid = true;
    for (int i = 0; i < 12; ++i) {
        if (!std::isfinite(grid0_mat[i])) grid0_valid = false;
    }
    if (!grid0_valid || grid0_mat[10] < -100.0f) return;

    g_online_race_grid_applied_gen = session_gen;
    if (grid_slot <= 0) {
        const uint32_t host_sim = safe_mem::Read32(local_veh_car + 0x08u, 0u);
        SyncColliderNoSweepAfterPlace(host_sim, local_veh_mat, grid0_mat);
        online::LogNet("INFO", "RACE_GRID",
                       "Local player (host) stays on Grid Slot 0 pos=(%.1f,%.1f,%.1f) reset=%d",
                       grid0_mat[9], grid0_mat[10], grid0_mat[11], force_from_reset ? 1 : 0);
        return;
    }

    const uint32_t ph_level = safe_mem::Read32(kPhLevelGlobalPtr, 0u);
    const uint32_t vis_grid = safe_mem::Read32(kRenderVisGridPtr, 0u);
    const uint32_t roam_mgr = safe_mem::Read32(kRacerMgrGlobalPtr, 0u);
    const int32_t roam_count_raw = roam_mgr ? static_cast<int32_t>(safe_mem::Read32(roam_mgr, 0u)) : 0;
    const uint32_t roam_entries = roam_mgr ? safe_mem::Read32(roam_mgr + 0x08u, 0u) : 0u;
    const uint32_t racer_count = (roam_mgr && roam_count_raw > 0 && roam_count_raw <= 32 && roam_entries)
                                     ? static_cast<uint32_t>(roam_count_raw)
                                     : 0u;

    float target_mat[12]{};
    bool used_bot_slot = false;
    uint32_t swap_racer_va = 0u;
    uint32_t swap_veh_car = 0u;
    uint32_t swap_veh_mat = 0u;

    const uint32_t bot_idx = static_cast<uint32_t>(grid_slot - 1);
    if (bot_idx < racer_count) {
        const uint32_t racer_va = roam_entries + bot_idx * kRacerStride;
        const uint32_t bot_veh_car = safe_mem::CanAccess(racer_va + 0x24u, 4u)
                                         ? safe_mem::Read32(racer_va + 0x20u, 0u)
                                         : 0u;
        const uint32_t bot_veh_mat = bot_veh_car ? safe_mem::Read32(bot_veh_car + 0x1Cu, 0u) : 0u;
        if (bot_veh_car && bot_veh_mat && safe_mem::CanAccess(bot_veh_mat + 0x10u, 48u)) {
            float bot_mat[12]{};
            ReadMat34(bot_veh_mat, bot_mat);
            bool ok = true;
            for (int i = 0; i < 12; ++i) {
                if (!std::isfinite(bot_mat[i])) ok = false;
            }
            const float dx = bot_mat[9] - grid0_mat[9];
            const float dz = bot_mat[11] - grid0_mat[11];
            const float dist2 = dx * dx + dz * dz;
            if (ok && bot_mat[10] > -100.0f && dist2 >= 2.25f && dist2 <= 100.0f * 100.0f) {
                std::memcpy(target_mat, bot_mat, sizeof(target_mat));
                used_bot_slot = true;
                swap_racer_va = racer_va;
                swap_veh_car = bot_veh_car;
                swap_veh_mat = bot_veh_mat;
            }
        }
    }

    if (!used_bot_slot) {
        // Fallback: compute a clean road-aligned 2-wide staggered starting grid behind Grid Slot 0
        // (AGE Matrix34: a = right [0..2], b = up [3..5], c = back [6..8] since forward = -c).
        std::memcpy(target_mat, grid0_mat, sizeof(target_mat));
        const int row = (grid_slot + 1) / 2;
        const bool right_col = ((grid_slot & 1) != 0);
        const float side_m = right_col ? 3.2f : -3.2f;
        const float back_m = static_cast<float>(row) * 6.5f + (right_col ? 0.0f : 2.5f);
        target_mat[9]  = grid0_mat[9]  + grid0_mat[0] * side_m + grid0_mat[6] * back_m;
        target_mat[10] = grid0_mat[10] + grid0_mat[1] * side_m + grid0_mat[7] * back_m;
        target_mat[11] = grid0_mat[11] + grid0_mat[2] * side_m + grid0_mat[8] * back_m;
    }

    PlaceVehCarOnRoad(ctx, base, local_veh_car, local_veh_mat, target_mat);
    const uint16_t local_level_idx = safe_mem::Read16(local_veh_mat + 0x08u, 0xFFFFu);
    UpdateAmbientCollisionAndVis(ctx, base, ph_level, 0u, 0u, local_level_idx);

    if (used_bot_slot && swap_racer_va != 0u && swap_veh_car != 0u && swap_veh_mat != 0u) {
        // Move the swapped mcRacer onto Grid Slot 0 via native road probe so nothing overlaps or sinks.
        float swap_mat[12]{};
        std::memcpy(swap_mat, grid0_mat, sizeof(swap_mat));
        PlaceVehCarOnRoad(ctx, base, swap_veh_car, swap_veh_mat, swap_mat);
        const uint16_t swap_level_idx = safe_mem::Read16(swap_veh_mat + 0x08u, 0xFFFFu);
        UpdateAmbientCollisionAndVis(ctx, base, ph_level, vis_grid, swap_racer_va + 0x0Cu, swap_level_idx);
    }

    online::LogNet("INFO", "RACE_GRID",
                   "Moved local guest to Grid Slot #%d via %s pos=(%.1f,%.1f,%.1f) (grid0=(%.1f,%.1f,%.1f) reset=%d)",
                   grid_slot, used_bot_slot ? "native_bot_slot" : "staggered_offset",
                   target_mat[9], target_mat[10], target_mat[11],
                   grid0_mat[9], grid0_mat[10], grid0_mat[11], force_from_reset ? 1 : 0);
}

void LogOnlineRaceSpawnSnapshot(mp_spawn_log::Stage stage, uint32_t race_state) {
    const uint16_t rid = online::GetOnlineRaceSessionRaceId();
    const uint32_t gen = online::GetOnlineRaceSessionGen();
    if (rid == 0u || gen == 0u) return;
    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    const uint32_t local_player = car_mgr ? safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    const uint32_t local_veh = local_player ? safe_mem::Read32(local_player + 0x14u, 0u) : 0u;
    std::vector<online::RemoteVehicleState> remote_states;
    online::CollectRemoteVehicles(remote_states);
    mp_spawn_log::CarSnapshot snaps[32]{};
    uint32_t snap_n = 0u;
    const uint32_t roam_mgr = safe_mem::Read32(kRacerMgrGlobalPtr, 0u);
    const uint32_t count = (roam_mgr && safe_mem::CanAccess(roam_mgr, 0x10u)) ? safe_mem::Read32(roam_mgr, 0u) : 0u;
    const uint32_t entries = (roam_mgr && safe_mem::CanAccess(roam_mgr, 0x10u)) ? safe_mem::Read32(roam_mgr + 0x08u, 0u) : 0u;
    const uint32_t start_slot = g_online_racer_patch.is_online_race_session ? g_online_racer_patch.online_slot_start : 0u;
    if (entries && count <= 32u && start_slot < count) {
        std::lock_guard<std::mutex> lock(g_remote_cars_mu);
        for (uint32_t i = start_slot; i < count && snap_n < 32u; ++i) {
            const uint32_t rva = entries + i * kRacerStride;
            if (!safe_mem::CanAccess(rva, 0x24u)) continue;
            const uint32_t veh_va = safe_mem::Read32(rva + 0x20u, 0u);
            if (!veh_va || veh_va == local_veh) continue;
            auto mit = g_racer_to_peer.find(rva);
            mp_spawn_log::CarSnapshot& cs = snaps[snap_n++];
            const uint32_t pid = (mit != g_racer_to_peer.end()) ? mit->second : 0u;
            cs.role = (pid != 0u) ? "REMOTE" : "SLOT";
            cs.player_id = pid;
            cs.slot_idx = static_cast<int>(i);
            cs.veh_va = veh_va;
            cs.racer_va = rva;
            cs.model = (i < 32u) ? g_online_racer_patch.slot_models[i].c_str() : "";
            if (pid != 0u) {
                for (const auto& rs : remote_states) {
                    if (rs.player_id == pid) {
                        cs.nickname = rs.nickname.c_str();
                        break;
                    }
                }
            }
        }
    }
    const uint32_t rt = safe_mem::Read32(0x00557EECu, 0u);
    const uint32_t cur_state = (race_state != 0u) ? race_state : (rt ? safe_mem::Read32(rt + 0x04u, 0u) : 0u);
    mp_spawn_log::LogRaceStartCars(stage, rid, gen, online::GetLocalOnlineRaceGridSlot(), cur_state,
                                   local_veh, g_online_racer_patch.local_player_model.c_str(), snaps, snap_n);
}

// Wait right on MC3's authentic native race loading screen (before sub_00061970 destroys the background
// loading-screen render thread sub_00057A40) until every joined racer finishes loading into the race!
void WaitOnNativeRaceLoadingScreen(X86Context& ctx, uint8_t* base) {
    if (!game::Opt().online_mode || !online::IsInOnlineRaceSession()) return;
    if (online::GetOnlineRaceOtherPlayerCount() == 0u || !online::IsConnected()) return;

    ApplyOnlineRaceStartingGridPosition(ctx, base, false);

    const uint16_t rid = online::GetOnlineRaceSessionRaceId();
    if (rid == 0u) return;

    const uint32_t rs = safe_mem::Read32(kRaceSettingsPtrAddr, 0u);
    const uint32_t city_id = rs ? safe_mem::Read32(rs, 0u) : 0u;
    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    const uint32_t local_player = car_mgr ? safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    const uint32_t local_veh_car = local_player ? safe_mem::Read32(local_player + 0x14u, 0u) : 0u;
    const uint32_t local_veh_mat = local_veh_car ? safe_mem::Read32(local_veh_car + 0x1Cu, 0u) : 0u;

    auto broadcast_grid_pose = [&]() {
        if (!local_veh_mat || !safe_mem::CanAccess(local_veh_mat + 0x10u, 48u)) return;
        float mat34[12]{};
        ReadMat34(local_veh_mat, mat34);
        if (!std::isfinite(mat34[9]) || !std::isfinite(mat34[10]) || !std::isfinite(mat34[11])) return;
        const uint32_t local_sim = local_veh_car ? safe_mem::Read32(local_veh_car + 0x08u, 0u) : 0u;
        SyncColliderNoSweepAfterPlace(local_sim, local_veh_mat, mat34);
        const float fx = -mat34[6];
        const float fz = -mat34[8];
        const float yaw = (std::isfinite(fx) && std::isfinite(fz) && (fx * fx + fz * fz) > 1e-4f)
                              ? std::atan2(fx, fz)
                              : 0.0f;
        online::LocalVehicleKinematics kin{};
        online::TickCruise(true, city_id, true, mat34, yaw, 0.0f, kin);
    };

    broadcast_grid_pose();
    online::NotifyOnlineRaceLoaded(rid, true);

    const uint64_t wait_start_ms = SteadyNowMs();
    uint64_t last_pose_ms = wait_start_ms;
    size_t init_loaded = 0u, init_total = 0u;
    online::GetOnlineRaceLoadCounts(init_loaded, init_total);
    online::LogNet("INFO", "RACE_BARRIER",
                   "Holding native race loading screen for race=%u (%zu/%zu loaded)",
                   static_cast<unsigned>(rid), init_loaded, init_total);

    while (online::IsOnlineRaceStartBarrierWaiting() && online::IsConnected() && game::Opt().online_mode) {
        online::NotifyOnlineRaceLoaded(rid);
        const uint64_t now_ms = SteadyNowMs();
        if (now_ms >= last_pose_ms + 100ull) {
            last_pose_ms = now_ms;
            broadcast_grid_pose();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    // Send one final RL_LOADED pulse + grid pose right as the loading screen closes so any peer
    // finishing right after us releases immediately with our exact staggered starting grid position.
    online::NotifyOnlineRaceLoaded(rid, true);
    broadcast_grid_pose();

    size_t done_loaded = 0u, done_total = 0u;
    online::GetOnlineRaceLoadCounts(done_loaded, done_total);
    online::LogNet("INFO", "RACE_BARRIER",
                   "Releasing native race loading screen for race=%u after %llums (%zu/%zu loaded)",
                   static_cast<unsigned>(rid),
                   static_cast<unsigned long long>(SteadyNowMs() - wait_start_ms),
                   done_loaded, done_total);
    LogOnlineRaceSpawnSnapshot(mp_spawn_log::Stage::LoadRelease, 0u);
}

void TickOnlineCruise() {
    if (!game::Opt().online_mode) {
        g_online_cruise_active.store(false, std::memory_order_relaxed);
        g_local_car_valid.store(false, std::memory_order_relaxed);
        ClearRemoteCarBindings();
        return;
    }

    // Keep default username, local Arcade Mode, host ghosttown & cheat-locked room synced automatically.
    online::SetLocalArcadeMode(g_state.arcade_powerups.load(std::memory_order_relaxed));
    static std::string s_last_effective_nick;
    static std::string s_last_effective_room;
    static bool s_room_synced_once = false;
    const std::string eff_nick = EffectiveOnlineNickname();
    const std::string eff_room = EffectiveOnlineRoom();
    online::SetLocalNoTraffic(g_state.no_traffic.load(std::memory_order_relaxed), eff_room == "PublicCheat");
    if (!s_room_synced_once || eff_nick != s_last_effective_nick || eff_room != s_last_effective_room) {
        const bool moved_to_public_cheat = (eff_room == "PublicCheat") && (s_last_effective_room != "PublicCheat");
        s_room_synced_once = true;
        s_last_effective_nick = eff_nick;
        s_last_effective_room = eff_room;
        const game::Options& o = game::Opt();
        if (moved_to_public_cheat && online::GetLocalJoinedRaceId() != 0u) {
            online::RaceRoomLeave();
        }
        online::SyncConfig(true, game::EffectiveOnlineServer(o), eff_nick, eff_room);
        if (moved_to_public_cheat && g_online_cruise_active.load(std::memory_order_relaxed)) {
            online::PushLocalSystemChat("Cheats active: Public room locked (PublicCheat)");
        }
    }

    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    const uint32_t player_car = car_mgr ? safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    const uint32_t veh_p14 = player_car ? safe_mem::Read32(player_car + 0x14u, 0u) : 0u;
    const uint32_t veh_phys = veh_p14 ? safe_mem::Read32(veh_p14 + 0x08u, 0u) : 0u;
    const uint32_t veh_mat = veh_p14 ? safe_mem::Read32(veh_p14 + 0x1Cu, 0u) : 0u;

    // Report whether local vehicle uses Zone special (Tuners / Sport Bikes / Exotics / +0x0E, stype == 0, or Force Zone)
    // so 2+ player race rooms automatically disable ALL specials for fair gameplay when any Zone car participates,
    // while Agro-only and Roar-only rooms keep Agro & Roar enabled!
    {
        online::SetLocalZoneSpecial(IsLocalCarZoneSpecial(player_car));
    }

    // Start-Line Sync Barrier & Live Race Finish Results for 2+ player online races:
    {
        static uint32_t s_prev_online_race_state = 0u;
        static float s_last_online_race_elapsed_s = 0.0f;
        static uint16_t s_tracked_online_race_id = 0u;
        if (online::IsInOnlineRaceSession()) {
            const uint16_t rid = online::GetOnlineRaceSessionRaceId();
            if (rid != s_tracked_online_race_id) {
                s_tracked_online_race_id = rid;
                s_prev_online_race_state = 0u;
                s_last_online_race_elapsed_s = 0.0f;
            }
            const uint32_t race_timer = safe_mem::Read32(0x00557EECu, 0u);
            const uint32_t race_state = race_timer ? safe_mem::Read32(race_timer + 0x04u, 0u) : 0u;
            float t_sec = 0.0f;
            if (race_timer && safe_mem::CanAccess(race_timer + 0x0Cu, 4u)) {
                const uint32_t bits = kernel::R32(race_timer + 0x0Cu);
                std::memcpy(&t_sec, &bits, sizeof(t_sec));
            }
            // Silent RL_LOADED fallback pulse if someone bypassed WaitOnNativeRaceLoadingScreen;
            // countdown sync & native centered "Waiting for players (1/2)" are handled by sub_001C20E0 + HUD.
            if (race_state == 0x04u) {
                LogOnlineRaceSpawnSnapshot(mp_spawn_log::Stage::CountdownStart, race_state);
            }
            if (race_state == 0x04u && std::isfinite(t_sec) && t_sec < -0.05f && t_sec >= -10.0f) {
                online::NotifyOnlineRaceLoaded(rid);
            }
            if (race_state == 0x05u && std::isfinite(t_sec) && t_sec > 0.0f) {
                s_last_online_race_elapsed_s = t_sec;
            }
            if (s_prev_online_race_state == 0x05u && race_state >= 0x06u && s_last_online_race_elapsed_s > 1.0f) {
                online::NotifyOnlineRaceFinished(rid, static_cast<uint32_t>(s_last_online_race_elapsed_s * 1000.0f));
            }
            s_prev_online_race_state = race_state;
        } else {
            mp_spawn_log::ResetIfIdle(false, 0u);
            s_tracked_online_race_id = 0u;
            s_prev_online_race_state = 0u;
            s_last_online_race_elapsed_s = 0.0f;
        }
    }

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
            g_local_car_x.store(px, std::memory_order_relaxed);
            g_local_car_y.store(py, std::memory_order_relaxed);
            g_local_car_z.store(pz, std::memory_order_relaxed);
            if (std::isfinite(fx) && std::isfinite(fz) && (fx * fx + fz * fz) > 1e-4f) {
                yaw = std::atan2(fx, fz);
            }
        }
    }
    g_local_car_valid.store(has_car, std::memory_order_relaxed);

    const game::online_session::StateSnapshot session =
        game::online_session::Evaluate(veh_phys, has_car, city_id);
    const bool in_career_cruise = session.allow_cruise_sync && !IsNativeReplayPlaybackActive();
    g_online_cruise_active.store(in_career_cruise, std::memory_order_relaxed);
    const float speed_mps = game::Telemetry().speed_kmh.load(std::memory_order_relaxed) / 3.6f;

    // Sync local player's vehicle model, paint finish/color & rims using a zero-allocation raw hash
    // so unchanged frames skip Base64 encoding completely (forced on garage exit or first cruise frame).
    if (in_career_cruise) {
        static uint64_t s_local_vdata_hash = 0ull;
        const uint32_t cfg = safe_mem::Read32(0x0053F2E0u, 0u);
        const uint32_t player_vdata = (cfg && safe_mem::CanAccess(cfg + 0x124u, 4u))
                                          ? safe_mem::Read32(cfg + 0x120u, 0u)
                                          : 0u;
        online::VehicleAppearance local_veh{};
        if (game::online_visuals::ReadAppearanceFromVDataIfChanged(
                player_vdata, s_local_vdata_hash, local_veh, session.exited_garage)) {
            online::SetLocalVehicleInfo(local_veh);
            if (session.exited_garage) {
                game::objlog::LogOnlineEvent(
                    false, "GARAGE_EXIT",
                    static_cast<uint64_t>(local_veh.rim_id) ^ (static_cast<uint64_t>(local_veh.paint_color) << 16),
                    "model=%s paint=%u/%u rim=%u custom_len=%zu",
                    local_veh.model.c_str(),
                    static_cast<unsigned>(local_veh.paint_finish),
                    static_cast<unsigned>(local_veh.paint_color),
                    static_cast<unsigned>(local_veh.rim_id),
                    local_veh.custom_b64.size());
            }
        }
    }

    // Collect live world-space velocity, yaw rate, steering, brake, handbrake & NOS state for smooth v2 netcode
    online::LocalVehicleKinematics kin{};
    if (has_car && veh_phys != 0u && safe_mem::CanAccess(veh_phys + 0x68u, 0x14u)) {
        const uint32_t collider = safe_mem::Read32(veh_phys + 0x68u, 0u);
        const uint32_t ics = (collider && safe_mem::CanAccess(collider + 0x10u, 4u))
                                 ? safe_mem::Read32(collider + 0x10u, 0u)
                                 : 0u;
        if (ics && safe_mem::CanAccess(ics + 0x44u, 0x18u)) {
            kin.vel[0] = ReadGuestFloat(ics + 0x44u, 0.0f);
            kin.vel[1] = ReadGuestFloat(ics + 0x48u, 0.0f);
            kin.vel[2] = ReadGuestFloat(ics + 0x4Cu, 0.0f);
            kin.yaw_rate = ReadGuestFloat(ics + 0x54u, 0.0f);
        } else {
            kin.vel[0] = -mat34[6] * speed_mps;
            kin.vel[1] = -mat34[7] * speed_mps;
            kin.vel[2] = -mat34[8] * speed_mps;
        }
        kin.steer = std::clamp(ReadGuestFloat(veh_phys + 0x6Cu, 0.0f), -1.0f, 1.0f);
        float throttle = std::clamp(ReadGuestFloat(veh_phys + 0x70u, 0.0f), 0.0f, 1.0f);
        float brake = std::clamp(ReadGuestFloat(veh_phys + 0x74u, 0.0f), 0.0f, 1.0f);
        float handbrake = std::clamp(ReadGuestFloat(veh_phys + 0x78u, 0.0f), 0.0f, 1.0f);
        // During pre-race preview (2) or staging countdown/waiting (4), MC3 forces local brake/handbrake = 1.0f
        // to hold the car at the line; suppress transmitting those synthetic staging locks so peers don't see burnout/handbrake!
        {
            const uint32_t rt_va = safe_mem::Read32(0x00557EECu, 0u);
            const uint32_t rs_val = rt_va ? safe_mem::Read32(rt_va + 0x04u, 0u) : 0u;
            if ((rs_val == 0x02u || rs_val == 0x04u) && speed_mps < 2.0f) {
                throttle = 0.0f;
                brake = 0.0f;
                handbrake = 0.0f;
            }
        }

        bool nos_active = false;
        if (safe_mem::CanAccess(veh_phys + 0x180u, 8u)) {
            const uint32_t nitro = safe_mem::Read32(veh_phys + 0x180u, 0u);
            if (nitro && safe_mem::CanAccess(nitro + 0x20u, 1u) && safe_mem::Read8(nitro + 0x20u, 0u) != 0u) {
                nos_active = true;
            }
            const uint32_t turbo = safe_mem::Read32(veh_phys + 0x184u, 0u);
            if (turbo && safe_mem::CanAccess(turbo + 0x28u, 1u) && safe_mem::Read8(turbo + 0x28u, 0u) != 0u) {
                nos_active = true;
            }
        }
        bool hydraulics_active = false;
        if (safe_mem::CanAccess(veh_phys + 0x18Cu, 4u)) {
            const uint32_t hyd = safe_mem::Read32(veh_phys + 0x18Cu, 0u);
            if (hyd && safe_mem::CanAccess(hyd + 0x10u, 4u) && safe_mem::Read32(hyd + 0x10u, 0u) != 0u) {
                hydraulics_active = true;
            }
        }
        bool horn_active = false;
        bool siren_active = false;
        bool headlights_active = false;
        float damage_norm = 0.0f;
        if (veh_p14 && safe_mem::CanAccess(veh_p14 + 0x0Cu, 12u)) {
            const uint32_t veh_model = safe_mem::Read32(veh_p14 + 0x0Cu, 0u);
            if (veh_model && safe_mem::CanAccess(veh_model + 0x2F8u, 4u)) {
                if (safe_mem::Read8(veh_model + 0x132u, 0u) != 0u) {
                    headlights_active = true;
                } else {
                    const uint32_t hl = safe_mem::Read32(veh_model + 0x2F4u, 0u);
                    if (hl && safe_mem::CanAccess(hl + 0x125u, 1u) && safe_mem::Read8(hl + 0x124u, 0u) != 0u) {
                        headlights_active = true;
                    }
                }
                const uint32_t siren_vis = safe_mem::Read32(veh_model + 0x288u, 0u);
                if (siren_vis && safe_mem::CanAccess(siren_vis + 0x31u, 1u) && safe_mem::Read8(siren_vis + 0x30u, 0u) != 0u) {
                    siren_active = true;
                }
            }
            const uint32_t veh_audio = safe_mem::Read32(veh_p14 + 0x10u, 0u);
            if (veh_audio && safe_mem::CanAccess(veh_audio + 0x7Cu, 4u)) {
                const uint32_t horn_obj = safe_mem::Read32(veh_audio + 0x64u, 0u);
                if (horn_obj && safe_mem::CanAccess(horn_obj + 0x0Du, 1u) && safe_mem::Read8(horn_obj + 0x0Cu, 0u) != 0u) {
                    horn_active = true;
                }
                const uint32_t siren_obj = safe_mem::Read32(veh_audio + 0x78u, 0u);
                if (siren_obj && safe_mem::CanAccess(siren_obj + 0x0Du, 1u) && safe_mem::Read8(siren_obj + 0x0Cu, 0u) != 0u) {
                    siren_active = true;
                }
            }
            const uint32_t veh_dmg = safe_mem::Read32(veh_p14 + 0x14u, 0u);
            if (veh_dmg && safe_mem::CanAccess(veh_dmg, 0x30u)) {
                const uint32_t dmg_cfg = safe_mem::Read32(veh_dmg + 0x0Cu, 0u);
                if (dmg_cfg && safe_mem::CanAccess(dmg_cfg + 0x0Cu, 4u)) {
                    const float max_dmg = ReadGuestFloat(dmg_cfg + 0x0Cu, 0.0f);
                    const float cur_dmg = ReadGuestFloat(veh_dmg + 0x24u, 0.0f);
                    if (std::isfinite(max_dmg) && max_dmg > 1.0f && std::isfinite(cur_dmg) && cur_dmg > 0.0f) {
                        damage_norm = std::clamp(cur_dmg / max_dmg, 0.0f, 1.0f);
                    }
                }
            }
        }
        const float fwd_dot = kin.vel[0] * (-mat34[6]) + kin.vel[1] * (-mat34[7]) + kin.vel[2] * (-mat34[8]);
        const bool reverse_gear = (fwd_dot < -0.5f);
        const bool burnout_active =
            (throttle > 0.55f && (brake > 0.35f || handbrake > 0.35f) && speed_mps < 20.0f) ||
            (handbrake > 0.25f && speed_mps > 8.0f && std::fabs(kin.yaw_rate) > 0.65f);
        const bool wrecked_active = (damage_norm >= 0.85f);
        const bool ghost_mode_active = BetaFeaturesActive() && game::Opt().online_ghost_mode;
        kin.visual_flags = online::PackVehicleVisualFlags(
            brake > 0.08f || handbrake > 0.1f, handbrake > 0.1f, nos_active, reverse_gear, brake, throttle,
            ghost_mode_active, horn_active, headlights_active, siren_active, hydraulics_active,
            burnout_active, wrecked_active, damage_norm);
    }

    const float zone_scale = in_career_cruise
                                 ? std::clamp(g_online_local_zone_scale_atomic.load(std::memory_order_relaxed), 0.25f, 1.0f)
                                 : 1.0f;
    if (!in_career_cruise) {
        g_online_local_zone_scale_atomic.store(1.0f, std::memory_order_relaxed);
    }
    if (zone_scale < 0.999f) {
        kin.vel[0] *= zone_scale;
        kin.vel[1] *= zone_scale;
        kin.vel[2] *= zone_scale;
        kin.yaw_rate *= zone_scale;
    }

    online::TickCruise(in_career_cruise, city_id, has_car, mat34, yaw, speed_mps * zone_scale, kin);
    if (!in_career_cruise && g_has_hijacked_cars.load(std::memory_order_relaxed)) {
        ClearRemoteCarBindings();
    }
}

// Keep the ENTIRE open world, physics, traffic, online bots, AND the player's own car moving LIVE
// while paused in Online Mode (so the player car never freezes visually or teleports on resume!).
// Mechanism: temporarily clear [state_mgr + 0x09] during the simulation portion of sub_0001EDB0/sub_0001F400,
// brake-lock player driving inputs so Pause Menu buttons never rev/steer, route player camera update to
// mcPlayerCamera::UpdatePaused (sub_002C8370) so Pause Camera Mode works 100% natively, and restore
// [state_mgr + 0x09] = 1 right before sub_00154B10 (UI menu update/click handler).
thread_local bool g_temp_unpaused_for_online = false;
thread_local uint32_t g_temp_unpaused_state_mgr = 0u;

// Online Cruise local-player-only Zone slow-motion state:
// Keeps the global world/traffic/AI/other players at 1.0x real speed ([0x004AD838] = 1.0f) while scaling
// ONLY the local player's vehicle dynamics, forces, AND rigid-body integration (phCollider::Update sub_002A45C0,
// phInertialCS::UpdatePos sub_00344720, phCollider::ApplyForce sub_002A4410, vehCarPhysics sub_00124FF0,
// vehBikePhysics sub_0012C6B0, phCollider substep sub_002A39B0) by the player's own Zone timescale.
thread_local float g_online_local_zone_scale = 1.0f;
thread_local bool g_local_zone_dt_applied = false;
thread_local uint32_t g_online_local_player_va = 0u;
thread_local uint32_t g_online_local_player_veh_va = 0u;
thread_local uint32_t g_online_local_player_veh_phys_va = 0u;
thread_local uint32_t g_online_local_player_collider_va = 0u;
thread_local uint32_t g_online_local_player_inst_va = 0u;
thread_local uint32_t g_online_local_player_col_inst_va = 0u;
thread_local uint32_t g_online_local_player_ics_va = 0u;

// Automatic FPS-driven + crowd-driven dynamic remote-car geometry/LOD & slot sleep (zero new UI settings):
// Mirrors native/dynamic_resolution.cpp's target-FPS hysteresis bands, combined with nearby online car count,
// to push remote online mcRacer cars to lower built-in MC3 LOD tiers, skip expensive secondary passes (driver,
// shadow/underglow, far lights), and sleep unbound/far extra mcRacer slots while keeping the local player's car
// at 100% full native High LOD quality.
struct OnlineExtraSlotInfo {
    uint32_t racer_va = 0u;
    uint32_t veh_va = 0u;
    uint32_t veh_phys_va = 0u;
    uint32_t collider_va = 0u;
    uint32_t ics_va = 0u;
    uint32_t inst_va = 0u;
    uint32_t col_inst_va = 0u;
    float speed_kmh = 0.0f;
    float dist_player = 9999.0f;
    float dist_cam = 9999.0f;
    uint32_t dist_rank = 99u;
    bool bound = false;
    bool native_ai_driven = false;
    bool host_static_anchored = false;
    bool sim_sleep = false;
    bool culled_far = false;
    bool ghost = false;
    bool is_suv = false;
    float last_steer = 0.0f;
    float last_throttle = 0.0f;
    float last_brake = 0.0f;
    float last_handbrake = 0.0f;
};

struct OnlineAmbientGhostEntry {
    uint32_t inst_va = 0u;
    uint32_t col_inst_va = 0u;
    uint32_t collider_va = 0u;
    bool ghost = false;
};

constexpr uint32_t kMaxTrackedOnlineSlots = 32u;
thread_local OnlineExtraSlotInfo g_online_extra_slots[kMaxTrackedOnlineSlots]{};
thread_local uint32_t g_online_extra_slot_count = 0u;
thread_local OnlineAmbientGhostEntry g_online_ambient_ghosts[kMaxTrackedOnlineSlots]{};
thread_local uint32_t g_online_ambient_ghost_count = 0u;
thread_local uint32_t g_remote_lod_tier = 0u;  // 0..3 effective dynamic LOD pressure
thread_local uint32_t g_active_ghost_probe_exclude_inst = 0u;
thread_local bool g_in_online_remote_car_draw = false;
thread_local float g_cur_remote_draw_dist = 0.0f;
thread_local uint32_t g_cur_remote_draw_rank = 0u;
thread_local bool g_cur_remote_draw_disable_reflections = false;

struct DynamicRemoteLodController {
    using Clock = std::chrono::steady_clock;
    Clock::time_point window_start{};
    Clock::time_point last_tick{};
    Clock::time_point last_change{};
    uint32_t frames = 0u;
    uint32_t low_streak = 0u;
    uint32_t fps_pressure = 0u;  // 0..3
    bool initialized = false;

    void Reset() {
        initialized = false;
        frames = 0u;
        low_streak = 0u;
        fps_pressure = 0u;
    }

    uint32_t Tick(uint32_t nearby_online_cars) {
        const auto now = Clock::now();
        if (!initialized) {
            initialized = true;
            window_start = now;
            last_tick = now;
            last_change = now;
            frames = 0u;
            low_streak = 0u;
            fps_pressure = 0u;
        }
        const auto since = now - last_tick;
        last_tick = now;

        // Ignore pauses, menus, or loading hitches (>250ms), just like native/dynamic_resolution.cpp
        if (app::MenuOpen() || since > std::chrono::milliseconds(250)) {
            window_start = now;
            frames = 0u;
        } else {
            ++frames;
            const auto elapsed = now - window_start;
            if (elapsed >= std::chrono::milliseconds(1000)) {
                const float fps = static_cast<float>(frames) /
                                  std::chrono::duration<float>(elapsed).count();
                window_start = now;
                frames = 0u;

                const uint32_t cap = app::Get().fps_cap;
                const float target = static_cast<float>(
                    (cap >= 30u && cap != app::kFpsCapRefresh)
                        ? cap
                        : std::max(game::Opt().dynamic_target_fps, 60u));

                float drop_fps = 48.0f;
                float severe_fps = 40.0f;
                float raise_fps = 52.0f;
                if (target <= 35.0f) {
                    drop_fps = std::max(18.0f, target - 5.0f);
                    severe_fps = std::max(15.0f, target - 9.0f);
                    raise_fps = std::max(21.0f, target - 3.0f);
                } else if (target <= 65.0f) {
                    drop_fps = target - 12.0f;
                    severe_fps = target - 20.0f;
                    raise_fps = target - 8.0f;
                } else {
                    drop_fps = 54.0f;
                    severe_fps = 45.0f;
                    raise_fps = 57.0f;
                }

                if (fps < severe_fps) {
                    fps_pressure = std::min<uint32_t>(3u, fps_pressure + 2u);
                    low_streak = 0u;
                    last_change = now;
                } else if (fps < drop_fps) {
                    ++low_streak;
                    if (low_streak >= 2u || nearby_online_cars >= 3u) {
                        fps_pressure = std::min<uint32_t>(3u, fps_pressure + 1u);
                        low_streak = 0u;
                        last_change = now;
                    }
                } else {
                    low_streak = 0u;
                    if (fps >= raise_fps && fps_pressure > 0u &&
                        (now - last_change) >= std::chrono::seconds(4)) {
                        --fps_pressure;
                        last_change = now;
                    }
                }
            }
        }

        uint32_t count_floor = 0u;
        if (nearby_online_cars >= 8u) {
            count_floor = 3u;
        } else if (nearby_online_cars >= 5u) {
            count_floor = 2u;
        } else if (nearby_online_cars >= 3u) {
            count_floor = 1u;
        }
        return std::max(count_floor, fps_pressure);
    }
};

thread_local DynamicRemoteLodController g_dynamic_remote_lod{};

constexpr float kDynamicLodMinSpeedKmh = 55.0f;
constexpr float kDynamicLodCloseDisableDist = 22.0f;
constexpr float kRemoteDriverDistByTier[4] = {28.0f, 16.0f, 8.0f, 0.0f};
constexpr float kRemoteShadowDistByTier[4] = {90.0f, 55.0f, 32.0f, 16.0f};
constexpr float kRemoteGlowDistByTier[4] = {155.0f, 115.0f, 80.0f, 50.0f};
constexpr float kRemoteLod1DistByTier[4] = {16.0f, 8.0f, 0.0f, 0.0f};

uint8_t ComputeDynamicAmbientRemoteLod(float dist_player, float remote_speed_kmh) {
    if (!BetaFeaturesActive() || !game::Opt().online_dynamic_lod) return 0u;
    if (dist_player < kDynamicLodCloseDisableDist) return 0u;
    const float local_speed_kmh = std::fabs(game::Telemetry().speed_kmh.load(std::memory_order_relaxed));
    const float eff_speed_kmh = std::max(local_speed_kmh, std::isfinite(remote_speed_kmh) ? std::fabs(remote_speed_kmh) : 0.0f);
    if (eff_speed_kmh < kDynamicLodMinSpeedKmh) return 0u;

    const uint32_t speed_tier = (eff_speed_kmh >= 190.0f) ? 3u : ((eff_speed_kmh >= 125.0f) ? 2u : 1u);
    const uint32_t tier = std::min<uint32_t>(3u, std::max(g_remote_lod_tier, speed_tier));
    const float lod1 = (tier == 0u) ? 50.0f : ((tier == 1u) ? 28.0f : ((tier == 2u) ? 16.0f : 12.0f));
    // Cap ambient remote LOD at 1 (Med) so distant cars never select missing/invisible LOD2 geometry.
    if (dist_player >= lod1) return 1u;
    return 0u;
}

void ResetOnlineExtraSlotTable() {
    g_online_extra_slot_count = 0u;
    g_online_ambient_ghost_count = 0u;
    g_remote_lod_tier = 0u;
    g_dynamic_remote_lod.Reset();
}

void MarkOnlineExtraSlotsSleeping() {
    for (uint32_t i = 0u; i < g_online_extra_slot_count; ++i) {
        g_online_extra_slots[i].bound = false;
        g_online_extra_slots[i].sim_sleep = true;
        g_online_extra_slots[i].culled_far = true;
    }
}

bool IsModelSuvOrHeavyLuxury(const std::string& model) {
    if (model.empty()) return false;
    // Match Chrysler 300C ("vp_d_lux_05" / "300c") which sits in Luxury_Sedan (vtype 3), plus any SUV/Truck
    // (Escalade, Escalade EXT, Hummer H2, G55 AMG, Silverado SS, Ram SRT-10 -> vtype 1 SUV_Truck in veh_table).
    std::string lower;
    lower.reserve(model.size());
    for (unsigned char c : model) {
        lower.push_back(static_cast<char>(std::tolower(c)));
    }
    if (lower.find("300c") != std::string::npos ||
        lower.find("d_lux") != std::string::npos ||
        lower.find("escalade") != std::string::npos) {
        return true;
    }
    const uint32_t veh_table = safe_mem::Read32(0x00557EB0u, 0u);
    const uint16_t veh_total = safe_mem::Read16(0x00557EB4u, 0u);
    if (veh_table && veh_total > 0u && veh_total <= 512u) {
        for (uint16_t i = 0; i < veh_total; ++i) {
            const uint32_t info = veh_table + static_cast<uint32_t>(i) * 0x28u;
            if (!safe_mem::CanAccess(info, 0x28u)) break;
            const uint32_t name_va = safe_mem::Read32(info, 0u);
            if (!name_va) continue;
            if (safe_mem::ReadSanitizedCString(name_va, 22) == model) {
                const uint32_t vtype = safe_mem::Read32(info + 0x08u, 0u);
                return (vtype == 1u);  // MC3 vtype 1 = SUV_Truck
            }
        }
    }
    return false;
}

void RefreshOnlineExtraSlotTable() {
    if (!game::Opt().online_mode || !g_online_cruise_active.load(std::memory_order_relaxed)) {
        g_online_extra_slot_count = 0u;
        g_online_ambient_ghost_count = 0u;
        g_remote_lod_tier = 0u;
        return;
    }

    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    const uint32_t local_player = car_mgr ? safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    g_online_local_player_va = local_player;
    g_online_local_player_veh_va = local_player ? safe_mem::Read32(local_player + 0x14u, 0u) : 0u;
    g_online_local_player_inst_va =
        (g_online_local_player_veh_va && safe_mem::CanAccess(g_online_local_player_veh_va + 0x1Cu, 4u))
            ? safe_mem::Read32(g_online_local_player_veh_va + 0x1Cu, 0u)
            : 0u;
    g_online_local_player_col_inst_va = 0u;
    if (g_online_local_player_veh_va && safe_mem::CanAccess(g_online_local_player_veh_va + 0x0Cu, 4u)) {
        const uint32_t lp_phys = safe_mem::Read32(g_online_local_player_veh_va + 0x08u, 0u);
        if (lp_phys && safe_mem::CanAccess(lp_phys + 0x6Cu, 4u)) {
            g_online_local_player_collider_va = safe_mem::Read32(lp_phys + 0x68u, 0u);
            if (g_online_local_player_collider_va &&
                safe_mem::CanAccess(g_online_local_player_collider_va + 0x04u, 4u)) {
                g_online_local_player_col_inst_va = safe_mem::Read32(g_online_local_player_collider_va + 0x04u, 0u);
            }
        }
    }

    // Track bound ambient fallback cars for Ghost Mode collision filtering even if extra racer patch isn't active
    uint32_t amb_ghost_count = 0u;
    {
        std::lock_guard<std::mutex> lock(g_remote_cars_mu);
        for (const auto& [pid, hc] : g_peer_cars) {
            if (!hc.is_racer && hc.amb_va != 0u && amb_ghost_count < kMaxTrackedOnlineSlots) {
                OnlineAmbientGhostEntry e{};
                e.inst_va = hc.amb_va + 0x24u;
                e.collider_va = safe_mem::CanAccess(hc.amb_va + 0x13Cu, 4u)
                                    ? safe_mem::Read32(hc.amb_va + 0x13Cu, 0u)
                                    : 0u;
                e.col_inst_va = (e.collider_va && safe_mem::CanAccess(e.collider_va + 0x04u, 4u))
                                    ? safe_mem::Read32(e.collider_va + 0x04u, 0u)
                                    : 0u;
                e.ghost = hc.ghost_active;
                g_online_ambient_ghosts[amb_ghost_count++] = e;
            }
        }
    }
    g_online_ambient_ghost_count = amb_ghost_count;

    if (!g_online_racer_patch.active) {
        g_online_extra_slot_count = 0u;
        g_remote_lod_tier = 0u;
        return;
    }

    const uint32_t city_mgr = safe_mem::Read32(0x00533E24u, 0u);
    const uint32_t cur_ev = (city_mgr && safe_mem::CanAccess(city_mgr, 0x08u))
                                ? safe_mem::Read32(city_mgr + 0x04u, 0u)
                                : 0u;
    if (cur_ev != g_online_racer_patch.ev_va || !cur_ev || !safe_mem::CanAccess(cur_ev, 0x20u) ||
        (safe_mem::Read32(cur_ev + 0x10u, 0u) != 1u && !online::IsInOnlineRaceSession())) {
        g_online_extra_slot_count = 0u;
        return;
    }

    const uint32_t safe_first_slot =
        g_online_racer_patch.is_online_race_session
            ? g_online_racer_patch.online_slot_start
            : std::max(g_online_racer_patch.orig_count,
                       safe_mem::Read32(cur_ev + 0x18u, g_online_racer_patch.orig_count));
    const uint32_t roam_mgr = safe_mem::Read32(kRacerMgrGlobalPtr, 0u);
    if (!roam_mgr || !safe_mem::CanAccess(roam_mgr, 0x10u)) {
        g_online_extra_slot_count = 0u;
        return;
    }
    const uint32_t count = safe_mem::Read32(roam_mgr, 0u);
    const uint32_t entries = safe_mem::Read32(roam_mgr + 0x08u, 0u);
    if (count == 0u || count > 32u || !entries || safe_first_slot >= count) {
        g_online_extra_slot_count = 0u;
        return;
    }

    const bool have_local = g_local_car_valid.load(std::memory_order_relaxed);
    const float local_x = g_local_car_x.load(std::memory_order_relaxed);
    const float local_y = g_local_car_y.load(std::memory_order_relaxed);
    const float local_z = g_local_car_z.load(std::memory_order_relaxed);
    const float cam_x = ReadGuestFloat(0x00507C8Cu, local_x);
    const float cam_y = ReadGuestFloat(0x00507C90u, local_y);
    const float cam_z = ReadGuestFloat(0x00507C94u, local_z);
    const bool dynamic_lod_on = BetaFeaturesActive() && game::Opt().online_dynamic_lod;

    uint32_t out_count = 0u;
    uint32_t nearby_bound = 0u;
    {
        std::lock_guard<std::mutex> lock(g_remote_cars_mu);
        for (uint32_t i = safe_first_slot; i < count && out_count < kMaxTrackedOnlineSlots; ++i) {
            const uint32_t racer_va = entries + i * kRacerStride;
            if (!safe_mem::CanAccess(racer_va, 0x24u)) continue;
            const uint32_t veh_va = safe_mem::Read32(racer_va + 0x20u, 0u);
            if (!veh_va || veh_va == g_online_local_player_veh_va) continue;
            const uint32_t veh_phys = safe_mem::CanAccess(veh_va + 0x0Cu, 4u)
                                          ? safe_mem::Read32(veh_va + 0x08u, 0u)
                                          : 0u;
            const uint32_t collider = (veh_phys && safe_mem::CanAccess(veh_phys + 0x6Cu, 4u))
                                          ? safe_mem::Read32(veh_phys + 0x68u, 0u)
                                          : 0u;

            const uint32_t inst_va = safe_mem::CanAccess(veh_va + 0x20u, 4u)
                                         ? safe_mem::Read32(veh_va + 0x1Cu, 0u)
                                         : 0u;
            const uint32_t col_inst_va = (collider && safe_mem::CanAccess(collider + 0x04u, 4u))
                                             ? safe_mem::Read32(collider + 0x04u, 0u)
                                             : 0u;
            const uint32_t ics_va = (collider && safe_mem::CanAccess(collider + 0x10u, 4u))
                                        ? safe_mem::Read32(collider + 0x10u, 0u)
                                        : 0u;

            OnlineExtraSlotInfo info{};
            info.racer_va = racer_va;
            info.veh_va = veh_va;
            info.veh_phys_va = veh_phys;
            info.collider_va = collider;
            info.ics_va = ics_va;
            info.inst_va = inst_va;
            info.col_inst_va = col_inst_va;

            auto mit = g_racer_to_peer.find(racer_va);
            if (mit != g_racer_to_peer.end()) {
                auto cit = g_peer_cars.find(mit->second);
                if (cit != g_peer_cars.end() && cit->second.is_racer) {
                    info.bound = true;
                    info.native_ai_driven = cit->second.native_ai_driven;
                    info.host_static_anchored = cit->second.host_static_anchored;
                    info.ghost = cit->second.ghost_active;
                    info.is_suv = (i < 32u) ? g_online_racer_patch.slot_is_suv[i] : false;
                    info.last_steer = cit->second.last_steer;
                    info.last_throttle = cit->second.last_throttle;
                    info.last_brake = cit->second.last_brake;
                    info.last_handbrake = cit->second.last_handbrake;
                    const float rx = cit->second.smoothed_mat34[9];
                    const float ry = cit->second.smoothed_mat34[10];
                    const float rz = cit->second.smoothed_mat34[11];
                    const float dx = rx - cam_x;
                    const float dy = ry - cam_y;
                    const float dz = rz - cam_z;
                    const float dist_sq = dx * dx + dy * dy + dz * dz;
                    info.dist_cam = std::sqrt(dist_sq);
                    if (have_local) {
                        const float pdx = rx - local_x;
                        const float pdy = ry - local_y;
                        const float pdz = rz - local_z;
                        info.dist_player = std::sqrt(pdx * pdx + pdy * pdy + pdz * pdz);
                    } else {
                        info.dist_player = info.dist_cam;
                    }
                    const float sim_spd = (veh_phys && safe_mem::CanAccess(veh_phys + 0xB0u, 4u))
                                              ? std::fabs(ReadGuestFloat(veh_phys + 0xB0u, 0.0f))
                                              : 0.0f;
                    const float vx = cit->second.smoothed_vel[0];
                    const float vy = cit->second.smoothed_vel[1];
                    const float vz = cit->second.smoothed_vel[2];
                    const float vel_spd = std::sqrt(vx * vx + vy * vy + vz * vz);
                    const float mps = std::max(std::isfinite(sim_spd) ? sim_spd : 0.0f,
                                               std::isfinite(vel_spd) ? vel_spd : 0.0f);
                    info.speed_kmh = mps * 3.6f;

                    if (dist_sq < 150.0f * 150.0f) {
                        ++nearby_bound;
                    }
                    // Sleep heavy wheel/drivetrain sim for distant (>220m) network-driven remote cars
                    // while keeping culled_far = false so distant players/bots NEVER turn invisible!
                    info.sim_sleep = (!info.native_ai_driven && !info.host_static_anchored && info.dist_cam > 220.0f);
                    info.culled_far = false;
                }
            }
            g_online_extra_slots[out_count++] = info;
        }
    }
    g_online_extra_slot_count = out_count;
    // Compute nearest-first distance rank across bound online remote cars for Online-only pass budgeting
    uint32_t bound_racer_cnt = 0u;
    uint32_t native_ai_cnt = 0u;
    uint32_t suv_cnt = 0u;
    uint32_t sleep_cnt = 0u;
    uint32_t ghost_cnt = 0u;
    float nearest_m = 9999.0f;
    float max_spd_kmh = 0.0f;
    for (uint32_t i = 0u; i < out_count; ++i) {
        const auto& s = g_online_extra_slots[i];
        if (!s.bound) {
            ++sleep_cnt;
            continue;
        }
        ++bound_racer_cnt;
        if (s.native_ai_driven) ++native_ai_cnt;
        if (s.is_suv) ++suv_cnt;
        if (s.sim_sleep) ++sleep_cnt;
        if (s.ghost) ++ghost_cnt;
        if (s.dist_player < nearest_m) nearest_m = s.dist_player;
        if (s.speed_kmh > max_spd_kmh) max_spd_kmh = s.speed_kmh;
        uint32_t rank = 0u;
        const float di = s.dist_player;
        for (uint32_t j = 0u; j < out_count; ++j) {
            if (j == i || !g_online_extra_slots[j].bound) continue;
            const float dj = g_online_extra_slots[j].dist_player;
            if (dj < di || (dj == di && j < i)) ++rank;
        }
        g_online_extra_slots[i].dist_rank = rank;
    }
    g_remote_lod_tier = dynamic_lod_on ? g_dynamic_remote_lod.Tick(nearby_bound) : 0u;

    if (game::Opt().debug_logging) {
        game::objlog::OnlineTelemetrySnapshot osnap{};
        osnap.active = true;
        osnap.connected = online::IsConnected();
        osnap.city_id = static_cast<int32_t>(safe_mem::Read32(cur_ev + 0x0Cu, 0u));
        osnap.peers_total = bound_racer_cnt + amb_ghost_count;
        osnap.bound_racers = bound_racer_cnt;
        osnap.bound_ambient = amb_ghost_count;
        osnap.native_ai_count = native_ai_cnt;
        osnap.suv_count = suv_cnt;
        osnap.sleeping_count = sleep_cnt;
        osnap.ghost_count = ghost_cnt;
        osnap.lod_tier = g_remote_lod_tier;
        osnap.nearest_dist_m = (bound_racer_cnt > 0u) ? nearest_m : 0.0f;
        osnap.max_peer_speed_kmh = max_spd_kmh;
        osnap.ics_sync_count = g_online_ics_sync_count.load(std::memory_order_relaxed);
        osnap.collider_skip_count = g_online_collider_skip_count.load(std::memory_order_relaxed);
        osnap.dmg_clamp_count = g_online_dmg_clamp_count.load(std::memory_order_relaxed);
        osnap.up_anomaly_count = g_online_up_anomaly_count.load(std::memory_order_relaxed);
        game::objlog::RecordOnlineStats(osnap);
    }
}

const OnlineExtraSlotInfo* FindOnlineSlotByRacer(uint32_t racer_va) {
    if (!racer_va || g_online_extra_slot_count == 0u) return nullptr;
    for (uint32_t i = 0u; i < g_online_extra_slot_count; ++i) {
        if (g_online_extra_slots[i].racer_va == racer_va) return &g_online_extra_slots[i];
    }
    return nullptr;
}

const OnlineExtraSlotInfo* FindOnlineSlotByVeh(uint32_t veh_va) {
    if (!veh_va || g_online_extra_slot_count == 0u) return nullptr;
    for (uint32_t i = 0u; i < g_online_extra_slot_count; ++i) {
        if (g_online_extra_slots[i].veh_va == veh_va) return &g_online_extra_slots[i];
    }
    return nullptr;
}

const OnlineExtraSlotInfo* FindOnlineSlotByVehPhys(uint32_t veh_phys_va) {
    if (!veh_phys_va || g_online_extra_slot_count == 0u) return nullptr;
    for (uint32_t i = 0u; i < g_online_extra_slot_count; ++i) {
        if (g_online_extra_slots[i].veh_phys_va == veh_phys_va) return &g_online_extra_slots[i];
    }
    return nullptr;
}

const OnlineExtraSlotInfo* FindOnlineSlotByCollider(uint32_t collider_va) {
    if (!collider_va || g_online_extra_slot_count == 0u) return nullptr;
    for (uint32_t i = 0u; i < g_online_extra_slot_count; ++i) {
        if (g_online_extra_slots[i].collider_va == collider_va) return &g_online_extra_slots[i];
    }
    return nullptr;
}

const OnlineExtraSlotInfo* FindOnlineSlotByIcs(uint32_t ics_va) {
    if (!ics_va || g_online_extra_slot_count == 0u) return nullptr;
    for (uint32_t i = 0u; i < g_online_extra_slot_count; ++i) {
        if (g_online_extra_slots[i].ics_va == ics_va) return &g_online_extra_slots[i];
    }
    return nullptr;
}

bool IsLocalPlayerCollisionSide(uint32_t collider_va, uint32_t inst_va) {
    if (collider_va != 0u && collider_va == g_online_local_player_collider_va) return true;
    if (inst_va != 0u &&
        (inst_va == g_online_local_player_inst_va || inst_va == g_online_local_player_col_inst_va)) {
        return true;
    }
    return false;
}

bool ClassifyRemoteOnlineCollisionSide(uint32_t collider_va, uint32_t inst_va, bool& out_is_ghost) {
    for (uint32_t i = 0u; i < g_online_extra_slot_count; ++i) {
        const auto& s = g_online_extra_slots[i];
        if (!s.bound) continue;
        if ((collider_va != 0u && s.collider_va == collider_va) ||
            (inst_va != 0u && (s.inst_va == inst_va || s.col_inst_va == inst_va))) {
            out_is_ghost = s.ghost;
            return true;
        }
    }
    for (uint32_t i = 0u; i < g_online_ambient_ghost_count; ++i) {
        const auto& a = g_online_ambient_ghosts[i];
        if ((collider_va != 0u && a.collider_va == collider_va) ||
            (inst_va != 0u && (a.inst_va == inst_va || a.col_inst_va == inst_va))) {
            out_is_ghost = a.ghost;
            return true;
        }
    }
    return false;
}

bool ShouldSkipOnlineGhostInstPair(uint32_t inst_a, uint32_t inst_b) {
    if (!inst_a || !inst_b || !game::Opt().online_mode ||
        !g_online_cruise_active.load(std::memory_order_relaxed)) {
        return false;
    }
    if (g_online_extra_slot_count == 0u && g_online_ambient_ghost_count == 0u) return false;

    const bool local_a = IsLocalPlayerCollisionSide(0u, inst_a);
    const bool local_b = IsLocalPlayerCollisionSide(0u, inst_b);
    bool ghost_a = false;
    bool ghost_b = false;
    const bool remote_a = !local_a && ClassifyRemoteOnlineCollisionSide(0u, inst_a, ghost_a);
    const bool remote_b = !local_b && ClassifyRemoteOnlineCollisionSide(0u, inst_b, ghost_b);

    const bool local_ghost_on = BetaFeaturesActive() && game::Opt().online_ghost_mode;
    if ((local_a && remote_b) && (local_ghost_on || ghost_b)) return true;
    if ((local_b && remote_a) && (local_ghost_on || ghost_a)) return true;
    if ((remote_a && remote_b) && (ghost_a || ghost_b)) return true;
    return false;
}

struct ScopedGhostProbeContext {
    uint32_t prev_exclude = 0u;
    explicit ScopedGhostProbeContext(uint32_t exclude_inst_va) {
        prev_exclude = g_active_ghost_probe_exclude_inst;
        g_active_ghost_probe_exclude_inst = exclude_inst_va;
    }
    ~ScopedGhostProbeContext() {
        g_active_ghost_probe_exclude_inst = prev_exclude;
    }
};

bool ShouldSkipOnlineGhostCollision(uint32_t impact_va) {
    if (!impact_va || !game::Opt().online_mode ||
        !g_online_cruise_active.load(std::memory_order_relaxed)) {
        return false;
    }
    if (g_online_extra_slot_count == 0u && g_online_ambient_ghost_count == 0u) return false;
    if (!safe_mem::CanAccess(impact_va + 0x20ACu, 16u)) return false;

    const uint32_t col_a = safe_mem::Read32(impact_va + 0x20ACu, 0u);
    const uint32_t col_b = safe_mem::Read32(impact_va + 0x20B0u, 0u);
    const uint32_t inst_a = safe_mem::Read32(impact_va + 0x20B4u, 0u);
    const uint32_t inst_b = safe_mem::Read32(impact_va + 0x20B8u, 0u);

    const bool local_a = IsLocalPlayerCollisionSide(col_a, inst_a);
    const bool local_b = IsLocalPlayerCollisionSide(col_b, inst_b);

    bool ghost_a = false;
    bool ghost_b = false;
    const bool remote_a = !local_a && ClassifyRemoteOnlineCollisionSide(col_a, inst_a, ghost_a);
    const bool remote_b = !local_b && ClassifyRemoteOnlineCollisionSide(col_b, inst_b, ghost_b);

    const bool local_ghost_on = BetaFeaturesActive() && game::Opt().online_ghost_mode;
    if ((local_a && remote_b) && (local_ghost_on || ghost_b)) return true;
    if ((local_b && remote_a) && (local_ghost_on || ghost_a)) return true;
    if ((remote_a && remote_b) && (ghost_a || ghost_b)) return true;
    return false;
}

bool ShouldSleepOnlineSlotSim(const OnlineExtraSlotInfo* slot) {
    if (!slot) return false;
    if (!slot->bound) return true;
    return slot->sim_sleep || (!slot->native_ai_driven && slot->culled_far);
}

// Network-driven remote cars (human players & non-authority bots) have their rigid-body transform
// synced authoritatively from the network into phInst + phInertialCS every frame; skipping local
// phCollider::Update / phInertialCS::UpdatePos prevents gravity/wheel impulses from fighting the
// network transform (which caused bouncing, tilted cars, phantom collision damage, and upward smoke).
bool ShouldSkipRemoteColliderIntegrate(const OnlineExtraSlotInfo* slot) {
    if (!slot) return false;
    if (!slot->bound) return true;
    return (!slot->native_ai_driven && !slot->host_static_anchored);
}

bool ShouldSkipOnlineRemoteGlowDraw() {
    if (!g_in_online_remote_car_draw) return false;
    return (g_cur_remote_draw_dist >= 28.0f || g_cur_remote_draw_rank >= 3u);
}

struct ScopedDynamicRemoteCarDraw {
    bool skip_draw = false;
    uint32_t lod_byte_va = 0u;
    uint8_t saved_lod_byte = 0u;
    bool prev_in_remote = false;
    float prev_dist = 0.0f;
    uint32_t prev_rank = 0u;
    bool prev_disable_refl = false;

    ScopedDynamicRemoteCarDraw(uint32_t veh_model_va, uint32_t pass_flags) {
        prev_in_remote = g_in_online_remote_car_draw;
        prev_dist = g_cur_remote_draw_dist;
        prev_rank = g_cur_remote_draw_rank;
        prev_disable_refl = g_cur_remote_draw_disable_reflections;

        if (!veh_model_va || !safe_mem::CanAccess(veh_model_va - 4u, 0xCCu)) {
            return;
        }

        // Only intercept bound online remote player slots. Leaving single-player / AI traffic / cop
        // vehicles completely untouched preserves MC3's native LOD0/LOD1/LOD2/LOD3 and vehPartCull
        // performance across the city instead of forcing distant single-player cars up to full LOD0!
        const uint32_t veh_va = safe_mem::Read32(veh_model_va - 4u, 0u);
        const OnlineExtraSlotInfo* slot =
            (veh_va && veh_va != g_online_local_player_veh_va && g_online_extra_slot_count > 0u)
                ? FindOnlineSlotByVeh(veh_va)
                : nullptr;

        if (!slot) return;
        if (!slot->bound) {
            skip_draw = true;
            return;
        }

        // Prevent MC3's native LOD2 bumper-skip (sub_00106D30 @ 0x00106DFC & sub_00106F90 @ 0x001073E9:
        // cmp lod_idx, 2; jnl skip_mask_0x24) from hiding front/rear bumpers, skirts, hoods & spoilers
        // on bound online remote player cars!
        if (pass_flags == 0x100u) {
            const uint32_t city_lvl = safe_mem::Read32(0x0050715Cu, 0u);
            const uint32_t vp_idx = (city_lvl && safe_mem::CanAccess(city_lvl + 0x454u, 4u))
                                        ? safe_mem::Read32(city_lvl + 0x454u, 0u)
                                        : 0u;
            if (vp_idx < 16u && safe_mem::CanAccess(veh_model_va + 0x100u + vp_idx, 1u)) {
                const uint32_t va = veh_model_va + 0x100u + vp_idx;
                const uint8_t cur_lod = safe_mem::Read8(va, 0u);
                if (cur_lod >= 2u) {
                    bool has_lod1 = false;
                    const uint32_t md = safe_mem::Read32(veh_model_va + 0x10u, 0u);
                    if (md && safe_mem::CanAccess(md + 0xD8u, 4u)) {
                        const uint32_t drawable = safe_mem::Read32(md + 0xD8u, 0u);
                        if (drawable && safe_mem::CanAccess(drawable + 0x14u, 4u) &&
                            safe_mem::Read32(drawable + 0x14u, 0u) != 0u) {
                            has_lod1 = true;
                        }
                    }
                    const uint8_t target_lod =
                        (slot->dist_cam >= 65.0f && has_lod1) ? 1u : 0u;
                    lod_byte_va = va;
                    saved_lod_byte = cur_lod;
                    WriteByteFlag(va, target_lod);
                }
            }
            // Keep vehPartCull ([veh_model_va + 0x6C]) entries marked visible on pass 0x100u for bound remote
            // online cars so stale plane-culling bytes never hide front/rear bumpers, skirts, hoods, or spoilers!
            if (safe_mem::CanAccess(veh_model_va + 0x6Cu, 4u)) {
                const uint32_t part_cull = safe_mem::Read32(veh_model_va + 0x6Cu, 0u);
                if (part_cull && safe_mem::CanAccess(part_cull, 8u)) {
                    const int32_t cnt = static_cast<int32_t>(safe_mem::Read32(part_cull, 0u));
                    const uint32_t arr = safe_mem::Read32(part_cull + 4u, 0u);
                    if (cnt > 0 && cnt <= 32 && arr != 0u &&
                        safe_mem::CanAccess(arr, static_cast<uint32_t>(cnt) * 8u)) {
                        for (int32_t i = 0; i < cnt; ++i) {
                            kernel::W32(arr + static_cast<uint32_t>(i) * 8u, 0x01010101u);
                        }
                    }
                }
            }
        }

        const float dist = slot->dist_cam;

        g_in_online_remote_car_draw = true;
        g_cur_remote_draw_dist = dist;
        g_cur_remote_draw_rank = slot->dist_rank;
        // Disable car-paint/chrome reflections EXCLUSIVELY on remote SUVs (SUV_Truck + 300C vp_d_lux_05),
        // keeping other remote players' reflections and the local player's own car reflections per Quality Options!
        g_cur_remote_draw_disable_reflections = slot->is_suv;

        // Online-only geometry & multi-pass overdraw reduction (active ONLY in Online Cruise, keeps 100% High-LOD
        // exterior body meshes so cars NEVER disappear):
        // - For heavy SUVs/300C ridden by another player: skip cabin/driver pass beyond 10m and shadow/neon beyond 18m.
        // - For other remote cars: budget cabin/driver (0x80) at >=18m / rank >=2 and shadow/glow at >=30m / rank >=3.
        if (pass_flags == 0x80u && ((slot->is_suv && dist >= 10.0f) || dist >= 18.0f || slot->dist_rank >= 2u)) {
            skip_draw = true;
            return;
        }
        if ((pass_flags == 0x400u || pass_flags == 0x04u) &&
            ((slot->is_suv && dist >= 18.0f) || dist >= 30.0f || slot->dist_rank >= 3u)) {
            skip_draw = true;
            return;
        }

        // Dynamic Player LOD (Beta Feature, OFF by default): keep full native High LOD unless Beta Features + toggle are ON.
        if (!BetaFeaturesActive() || !game::Opt().online_dynamic_lod) return;

        // Only engage Dynamic Player LOD when moving fast (keep full High LOD when parked or cruising slow).
        const float local_speed_kmh = std::fabs(game::Telemetry().speed_kmh.load(std::memory_order_relaxed));
        const float eff_speed_kmh = std::max(local_speed_kmh, slot->speed_kmh);
        if (eff_speed_kmh < kDynamicLodMinSpeedKmh) return;

        // Disable Dynamic Player LOD completely whenever the remote car is close to the player or camera.
        const float dist_player = slot->dist_player;
        if (dist < kDynamicLodCloseDisableDist || dist_player < kDynamicLodCloseDisableDist) {
            return;
        }

        const uint32_t speed_tier = (eff_speed_kmh >= 190.0f) ? 3u : ((eff_speed_kmh >= 125.0f) ? 2u : 1u);
        const uint32_t tier = std::min<uint32_t>(3u, std::max(g_remote_lod_tier, speed_tier));

        if (pass_flags == 0x80u && dist >= kRemoteDriverDistByTier[tier]) {
            skip_draw = true;
            return;
        }
        if (pass_flags == 0x400u && dist > kRemoteShadowDistByTier[tier]) {
            skip_draw = true;
            return;
        }
        if (pass_flags == 0x04u && dist > kRemoteGlowDistByTier[tier]) {
            skip_draw = true;
            return;
        }
        if (pass_flags != 0x100u) return;

        // Safe Medium LOD cap (target_lod <= 1): verifies LOD1 mesh is non-null on rmcDrawable, disables
        // expensive car-paint envmap reflections (sub_000FDC60 @ 0x000FE214), and never selects sparse LOD2.
        if (dist < kRemoteLod1DistByTier[tier]) return;

        bool has_lod1 = false;
        const uint32_t md = safe_mem::Read32(veh_model_va + 0x10u, 0u);
        if (md && safe_mem::CanAccess(md + 0xD8u, 4u)) {
            const uint32_t drawable = safe_mem::Read32(md + 0xD8u, 0u);
            if (drawable && safe_mem::CanAccess(drawable + 0x14u, 4u) &&
                safe_mem::Read32(drawable + 0x14u, 0u) != 0u) {
                has_lod1 = true;
            }
        }
        if (!has_lod1) return;

        const uint32_t city_lvl = safe_mem::Read32(0x0050715Cu, 0u);
        const uint32_t vp_idx = (city_lvl && safe_mem::CanAccess(city_lvl + 0x454u, 4u))
                                    ? safe_mem::Read32(city_lvl + 0x454u, 0u)
                                    : 0u;
        if (vp_idx < 16u && safe_mem::CanAccess(veh_model_va + 0x100u + vp_idx, 1u)) {
            const uint32_t va = veh_model_va + 0x100u + vp_idx;
            const uint8_t cur_lod = safe_mem::Read8(va, 0u);
            if (cur_lod == 0u) {
                if (lod_byte_va == 0u) {
                    lod_byte_va = va;
                    saved_lod_byte = cur_lod;
                }
                WriteByteFlag(va, 1u);
            }
        }
    }

    ~ScopedDynamicRemoteCarDraw() {
        g_in_online_remote_car_draw = prev_in_remote;
        g_cur_remote_draw_dist = prev_dist;
        g_cur_remote_draw_rank = prev_rank;
        g_cur_remote_draw_disable_reflections = prev_disable_refl;
        if (lod_byte_va != 0u) {
            WriteByteFlag(lod_byte_va, saved_lod_byte);
        }
    }
};

bool IsOnlineLivePauseActive() {
    return g_temp_unpaused_for_online;
}

void DisableOnlineJumpAndCameraSlowMo(uint32_t player_car_va) {
    if (!player_car_va || !safe_mem::CanAccess(player_car_va + 0x260u, 0x60u)) return;
    // MC3 mcPlayer has two camera/stunt slow-motion timers separate from real Zone (+0xFC / +0x110):
    //   +0x260 (scale at +0x274): Jump / Stunt Camera slow-motion
    //   +0x2A4 (scale at +0x2B8): Look-Back / Crash / Secondary Camera slow-motion
    // Disable both in Online Cruise so jumping or looking back never slows down your car or the world!
    for (uint32_t off : {0x260u, 0x2A4u}) {
        const uint32_t base_va = player_car_va + off;
        kernel::W32(base_va + 0x00u, 2u);       // state = idle
        WriteByteFlag(base_va + 0x04u, 0u);     // active = false
        WriteGuestFloat(base_va + 0x0Cu, 1.0f); // start scale = 1.0
        WriteGuestFloat(base_va + 0x10u, 1.0f); // end scale = 1.0
        WriteGuestFloat(base_va + 0x14u, 1.0f); // current scale (+0x274 / +0x2B8) = 1.0
    }
}

void PrepareOnlineCruiseZoneBeforePlayerUpdate(uint32_t player_car_va) {
    if (!game::Opt().online_mode ||
        !g_online_cruise_active.load(std::memory_order_relaxed) || !player_car_va) {
        return;
    }
    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    const uint32_t local_player = car_mgr ? safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    if (local_player == 0u || player_car_va != local_player) return;

    g_online_local_player_va = local_player;
    DisableOnlineJumpAndCameraSlowMo(player_car_va);
    // Feed the true previous local Zone scale into [0x004AD838] during mcPlayer::Update so MC3's native
    // Zone controller (sub_002C1040 / sub_002CB150) ramps in and out smoothly just like singleplayer.
    WriteGuestFloat(0x004AD838u, std::clamp(g_online_local_zone_scale, 0.25f, 1.0f));
}

void UpdateOnlineCruiseZoneIsolation(uint32_t player_car_va) {
    if (!game::Opt().online_mode ||
        !g_online_cruise_active.load(std::memory_order_relaxed) || !player_car_va) {
        g_online_local_zone_scale = 1.0f;
        g_online_local_player_va = 0u;
        g_online_local_player_veh_va = 0u;
        g_online_local_player_veh_phys_va = 0u;
        g_online_local_player_collider_va = 0u;
        g_online_local_player_inst_va = 0u;
        g_online_local_player_col_inst_va = 0u;
        g_online_local_player_ics_va = 0u;
        g_online_local_zone_scale_atomic.store(1.0f, std::memory_order_relaxed);
        return;
    }

    // Only isolate the primary local player (slot 0 in mcPlayerManager)
    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    const uint32_t local_player = car_mgr ? safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    if (local_player == 0u || player_car_va != local_player) return;

    // Force Jump & Look-Back Camera slow-motion OFF and capture ONLY real Zone ([player + 0x110])!
    DisableOnlineJumpAndCameraSlowMo(player_car_va);
    float zone_scale = ReadGuestFloat(player_car_va + 0x110u, 1.0f);
    if (!std::isfinite(zone_scale)) zone_scale = 1.0f;
    zone_scale = std::clamp(zone_scale, 0.25f, 1.0f);

    const uint32_t veh_p14 = safe_mem::Read32(player_car_va + 0x14u, 0u);
    const uint32_t veh_phys = veh_p14 ? safe_mem::Read32(veh_p14 + 0x08u, 0u) : 0u;
    const uint32_t veh_inst = (veh_p14 && safe_mem::CanAccess(veh_p14 + 0x1Cu, 4u))
                                  ? safe_mem::Read32(veh_p14 + 0x1Cu, 0u)
                                  : 0u;
    const uint32_t collider = (veh_phys && safe_mem::CanAccess(veh_phys + 0x68u, 4u))
                                  ? safe_mem::Read32(veh_phys + 0x68u, 0u)
                                  : 0u;
    const uint32_t col_inst = (collider && safe_mem::CanAccess(collider + 0x04u, 4u))
                                  ? safe_mem::Read32(collider + 0x04u, 0u)
                                  : 0u;
    const uint32_t ics = (collider && safe_mem::CanAccess(collider + 0x10u, 4u))
                             ? safe_mem::Read32(collider + 0x10u, 0u)
                             : 0u;

    g_online_local_zone_scale = zone_scale;
    g_online_local_player_va = local_player;
    g_online_local_player_veh_va = veh_p14;
    g_online_local_player_veh_phys_va = veh_phys;
    g_online_local_player_collider_va = collider;
    g_online_local_player_inst_va = veh_inst;
    g_online_local_player_col_inst_va = col_inst;
    g_online_local_player_ics_va = ics;
    g_online_local_zone_scale_atomic.store(zone_scale, std::memory_order_relaxed);

    // Keep global world clock at 1.0x real speed so traffic, AI, and other online players never slow down
    WriteGuestFloat(0x004AD838u, 1.0f);
}

struct ScopedLocalZoneSpecialDt {
    bool active = false;
    uint32_t saved_raw_dt_bits = 0u;

    explicit ScopedLocalZoneSpecialDt(X86Context& ctx) {
        if (!game::Opt().online_mode || !g_online_cruise_active.load(std::memory_order_relaxed)) return;
        if (g_online_local_player_va == 0u || ctx.ecx != (g_online_local_player_va + 0xC8u)) return;
        const float s = g_online_local_zone_scale;
        if (s >= 0.999f) return;

        // Scale the Zone dt arg AND [0x004B2D70] (unscaled frame delta read at 002C1041 & 002C1189 in sub_002C1040)
        // strictly during mcPlayerSpecial::Update so active Zone usage time/bar drains at slowed Zone speed
        // instead of draining at 1.0x world speed!
        const uint32_t dt_va = ctx.esp + 4u;
        if (safe_mem::CanAccess(dt_va, 4u)) {
            const float dt = ReadGuestFloat(dt_va, 0.0f);
            if (std::isfinite(dt) && dt > 1e-6f && dt < 0.5f) {
                WriteGuestFloat(dt_va, dt * s);
            }
        }
        if (safe_mem::CanAccess(0x004B2D70u, 4u)) {
            saved_raw_dt_bits = safe_mem::Read32(0x004B2D70u, 0u);
            float raw_dt = 0.0f;
            std::memcpy(&raw_dt, &saved_raw_dt_bits, sizeof(float));
            if (std::isfinite(raw_dt) && raw_dt > 1e-6f && raw_dt < 0.5f) {
                WriteGuestFloat(0x004B2D70u, raw_dt * s);
                active = true;
            }
        }
    }

    ~ScopedLocalZoneSpecialDt() {
        if (active) {
            kernel::W32(0x004B2D70u, saved_raw_dt_bits);
        }
    }
};

void SuppressOnlineJumpSlowMoAroundCamera() {
    if (!game::Opt().online_mode || !g_online_cruise_active.load(std::memory_order_relaxed)) return;
    if (g_online_local_player_va != 0u) {
        DisableOnlineJumpAndCameraSlowMo(g_online_local_player_va);
    }
    WriteGuestFloat(0x004AD838u, 1.0f);
}

struct ScopedLocalZoneTimescale {
    bool active = false;
    uint32_t saved_dt = 0u;
    uint32_t saved_raw_dt = 0u;
    uint32_t saved_inv_dt = 0u;
    uint32_t saved_scale = 0u;

    explicit ScopedLocalZoneTimescale(bool match) {
        if (!match || g_local_zone_dt_applied) return;
        const float s = g_online_local_zone_scale;
        if (s >= 0.999f) return;
        if (!safe_mem::CanAccess(0x004B2D48u, 0x28u)) return;

        saved_dt = safe_mem::Read32(0x004B2D48u, 0u);
        saved_raw_dt = safe_mem::Read32(0x004B2D4Cu, 0u);
        saved_inv_dt = safe_mem::Read32(0x004B2D50u, 0u);
        saved_scale = safe_mem::Read32(0x004B2D6Cu, 0u);

        float dt = 0.0f, raw_dt = 0.0f, inv_dt = 0.0f;
        std::memcpy(&dt, &saved_dt, sizeof(float));
        std::memcpy(&raw_dt, &saved_raw_dt, sizeof(float));
        std::memcpy(&inv_dt, &saved_inv_dt, sizeof(float));
        if (!std::isfinite(dt) || dt <= 1e-6f) return;

        WriteGuestFloat(0x004B2D48u, dt * s);
        WriteGuestFloat(0x004B2D4Cu, raw_dt * s);
        WriteGuestFloat(0x004B2D50u, inv_dt / s);
        WriteGuestFloat(0x004B2D6Cu, s);
        g_local_zone_dt_applied = true;
        active = true;
    }

    ~ScopedLocalZoneTimescale() {
        if (!active) return;
        kernel::W32(0x004B2D48u, saved_dt);
        kernel::W32(0x004B2D4Cu, saved_raw_dt);
        kernel::W32(0x004B2D50u, saved_inv_dt);
        kernel::W32(0x004B2D6Cu, saved_scale);
        g_local_zone_dt_applied = false;
    }
};

bool IsLocalPlayerVehSim(uint32_t veh_sim_va) {
    if (!veh_sim_va || g_online_local_player_veh_phys_va == 0u) return false;
    return safe_mem::Read32(veh_sim_va + 0x08u, 0u) == g_online_local_player_veh_phys_va;
}

bool IsLocalPlayerVehPhys(uint32_t veh_phys_va) {
    return (veh_phys_va != 0u && veh_phys_va == g_online_local_player_veh_phys_va);
}

bool IsLocalPlayerCollider(uint32_t collider_va) {
    return (collider_va != 0u && collider_va == g_online_local_player_collider_va);
}

bool IsLocalPlayerIcs(uint32_t ics_va) {
    return (ics_va != 0u && ics_va == g_online_local_player_ics_va);
}

void ScaleLocalPlayerColliderDtIfZone(X86Context& ctx) {
    if (g_local_zone_dt_applied) return;
    const float s = g_online_local_zone_scale;
    if (s >= 0.999f || g_online_local_player_collider_va == 0u) return;
    if (ctx.ecx != g_online_local_player_collider_va) return;
    const uint32_t dt_va = ctx.esp + 4u;
    if (!safe_mem::CanAccess(dt_va, 4u)) return;
    const float dt = ReadGuestFloat(dt_va, 0.0f);
    if (std::isfinite(dt) && dt > 1e-6f && dt < 0.5f) {
        WriteGuestFloat(dt_va, dt * s);
    }
}

bool BeginOnlineLivePauseFrame(X86Context& ctx, uint8_t* base) {
    if (!game::Opt().online_mode) return false;
    if (!g_online_cruise_active.load(std::memory_order_relaxed)) return false;
    if (game::Telemetry().in_save_screen.load(std::memory_order_relaxed)) return false;

    // Only keep simulation live-unpaused in Online Free Cruise (ev_mode == 1) or a real
    // multi-player race session (2+ players). Solo races behave as singleplayer and pause normally!
    const uint32_t city_mgr = safe_mem::Read32(0x00533E24u, 0u);
    const uint32_t cur_ev = (city_mgr && safe_mem::CanAccess(city_mgr + 0x04u, 4u))
                                ? safe_mem::Read32(city_mgr + 0x04u, 0u)
                                : 0u;
    const uint32_t ev_mode = (cur_ev && safe_mem::CanAccess(cur_ev + 0x10u, 4u))
                                 ? safe_mem::Read32(cur_ev + 0x10u, 0u)
                                 : 0u;
    if (ev_mode != 1u && !online::IsInOnlineRaceSession()) return false;

    const uint32_t state_mgr = safe_mem::Read32(0x00557ED0u, 0u);
    if (!state_mgr || !safe_mem::CanAccess(state_mgr, 0x10u)) return false;
    const uint32_t app_state = safe_mem::Read32(state_mgr + 0x04u, 0u);
    const bool sim_paused = (safe_mem::Read8(state_mgr + 0x09u, 0u) != 0u);
    // Only live-unpause during live gameplay (app_state == 2), NEVER during Replay playback (app_state == 3)!
    if (!sim_paused || app_state != 0x02u || IsNativeReplayPlaybackActive()) return false;

    // Brake-lock player's vehCar input before physics runs so Pause Menu navigation never drives the car
    const uint32_t car_mgr = safe_mem::Read32(0x00558814u, 0u);
    const uint32_t player_car = car_mgr ? safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    const uint32_t player_veh = player_car ? safe_mem::Read32(player_car + 0x14u, 0u) : 0u;
    if (player_veh != 0u) {
        ApplyVehCarBrakeLock(ctx, base, player_veh);
    }

    WriteByteFlag(state_mgr + 0x09u, 0u);
    g_temp_unpaused_state_mgr = state_mgr;
    g_temp_unpaused_for_online = true;
    return true;
}

void RestoreOnlineLivePauseBeforeUi() {
    if (!g_temp_unpaused_for_online) return;
    const uint32_t state_mgr = g_temp_unpaused_state_mgr;
    g_temp_unpaused_for_online = false;
    g_temp_unpaused_state_mgr = 0u;
    if (state_mgr != 0u && safe_mem::CanAccess(state_mgr + 0x09u, 1u)) {
        WriteByteFlag(state_mgr + 0x09u, 1u);
    }
}

bool BeforePlayerStartInputOnlinePause() {
    if (!g_temp_unpaused_for_online) return false;
    const uint32_t state_mgr = g_temp_unpaused_state_mgr;
    if (state_mgr != 0u && safe_mem::CanAccess(state_mgr + 0x09u, 1u)) {
        WriteByteFlag(state_mgr + 0x09u, 1u);
    }
    return true;
}

void AfterPlayerStartInputOnlinePause() {
    if (!g_temp_unpaused_for_online) return;
    const uint32_t state_mgr = g_temp_unpaused_state_mgr;
    if (state_mgr != 0u && safe_mem::CanAccess(state_mgr + 0x09u, 1u)) {
        if (safe_mem::Read8(state_mgr + 0x09u, 0u) != 0u) {
            // Still paused: resume live simulation for the rest of this frame
            WriteByteFlag(state_mgr + 0x09u, 0u);
        } else {
            // Player pressed START to unpause via sub_001545C0! Keep it unpaused!
            g_temp_unpaused_for_online = false;
            g_temp_unpaused_state_mgr = 0u;
        }
    }
}

void LockPlayerCarInputIfOnlinePaused(X86Context& ctx, uint8_t* base, uint32_t player_car_va) {
    if (!g_temp_unpaused_for_online || !player_car_va) return;
    const uint32_t player_veh = safe_mem::Read32(player_car_va + 0x14u, 0u);
    if (player_veh != 0u) {
        ApplyVehCarBrakeLock(ctx, base, player_veh);
    }
}

void PostUpdateHijackedRacer(X86Context& ctx, uint8_t* base, uint32_t racer_va) {
    if (!racer_va) return;
    HijackedAmbientCar hc{};
    bool found = false;
    if (g_has_hijacked_cars.load(std::memory_order_relaxed)) {
        std::lock_guard<std::mutex> lock(g_remote_cars_mu);
        auto mit = g_racer_to_peer.find(racer_va);
        if (mit != g_racer_to_peer.end()) {
            auto cit = g_peer_cars.find(mit->second);
            if (cit != g_peer_cars.end() && cit->second.is_racer) {
                hc = cit->second;
                found = true;
            }
        }
    }
    if (!found) {
        // Keep unbound online-spawned extra MC3 race cars brake-locked & parked out of view until a bot/player binds them
        if (IsOnlineExtraRacerPtr(racer_va)) {
            const uint32_t vc = safe_mem::Read32(racer_va + 0x20u, 0u);
            const uint32_t vm = vc ? safe_mem::Read32(vc + 0x1Cu, 0u) : 0u;
            if (vc) ApplyVehCarBrakeLock(ctx, base, vc);
            if (vm && safe_mem::CanAccess(vm + 0x38u, 4u)) {
                WriteGuestFloat(vm + 0x38u, -500.0f);
            }
        }
        return;
    }
    if (hc.native_ai_driven) return;
    if (hc.host_static_anchored) {
        // Stationary host --bot: keep brake-locked under live physics
        ApplyVehCarBrakeLock(ctx, base, hc.veh_car_va);
        return;
    }
    // Live remote human player on a mcRacer: overwrite AI throttle/steer/handbrake with their REAL
    // synced network inputs (NEVER call ApplyVehCarBrakeLock, which caused constant drifting/handbraking!)
    // and lock both visual matrix + rigid-body ICS so MC3 race physics never introduces 1-frame drift!
    ApplyRemoteVehCarControlOverride(ctx, base, hc);
    if (hc.initialized && hc.veh_mat_va != 0u) {
        WriteRawMat34(hc.veh_mat_va + 0x10u, hc.smoothed_mat34);
        const uint32_t veh_sim = safe_mem::Read32(hc.veh_car_va + 0x08u, 0u);
        const uint32_t collider = (veh_sim && safe_mem::CanAccess(veh_sim + 0x6Cu, 4u))
                                      ? safe_mem::Read32(veh_sim + 0x68u, 0u)
                                      : 0u;
        const uint32_t ics = (collider && safe_mem::CanAccess(collider + 0x14u, 4u))
                                 ? safe_mem::Read32(collider + 0x10u, 0u)
                                 : 0u;
        if (ics && safe_mem::CanAccess(ics + 0x5Cu, 48u)) {
            float ics_mat[12]{};
            ComputeIcsMatFromInstMat(collider, hc.smoothed_mat34, ics_mat);
            WriteRawMat34(ics + 0x5Cu, ics_mat);
        }
    }
}

bool ClampOnlineExtraRacersForMapDraw(uint32_t& out_roam_mgr, uint32_t& out_orig_count) {
    out_roam_mgr = 0u;
    out_orig_count = 0u;
    // Clamp online extra racer slots in BOTH Online Cruise AND 2+ player Online Races so MC3 NEVER draws
    // native blue opponent arrows for online slots (live connected peers render bright yellow arrows only!).
    if (!g_online_racer_patch.active) return false;
    const uint32_t city_mgr = safe_mem::Read32(0x00533E24u, 0u);
    const uint32_t cur_ev = (city_mgr && safe_mem::CanAccess(city_mgr, 0x08u))
                                ? safe_mem::Read32(city_mgr + 0x04u, 0u)
                                : 0u;
    if (cur_ev != g_online_racer_patch.ev_va || !cur_ev || !safe_mem::CanAccess(cur_ev, 0x20u)) return false;
    const uint32_t ev_mode = safe_mem::Read32(cur_ev + 0x10u, 0u);
    if (ev_mode != 1u && !online::IsInOnlineRaceSession()) return false;
    const uint32_t safe_first_slot =
        g_online_racer_patch.is_online_race_session
            ? g_online_racer_patch.online_slot_start
            : std::max(g_online_racer_patch.orig_count,
                       safe_mem::Read32(cur_ev + 0x18u, g_online_racer_patch.orig_count));
    const uint32_t roam_mgr = safe_mem::Read32(kRacerMgrGlobalPtr, 0u);
    if (!roam_mgr || !safe_mem::CanAccess(roam_mgr, 4u)) return false;
    const uint32_t cur_count = safe_mem::Read32(roam_mgr, 0u);
    if (cur_count <= safe_first_slot || cur_count > 32u) return false;
    out_roam_mgr = roam_mgr;
    out_orig_count = cur_count;
    kernel::W32(roam_mgr, safe_first_slot);
    return true;
}

void RestoreOnlineExtraRacersAfterMapDraw(uint32_t roam_mgr, uint32_t orig_count) {
    if (roam_mgr != 0u && safe_mem::CanAccess(roam_mgr, 4u)) {
        kernel::W32(roam_mgr, orig_count);
    }
}

// Both rigid-body integrators pass a world-space axis-angle vector to 0x344350.
// Keep input scaling out of stored angular velocity and momentum.
struct AirRotationStep {
    uint32_t ics = 0;
    float scale = 1.0f;
    float delta[3]{};
};
static thread_local AirRotationStep air_step, previous_air_step;

void BeginAirRotationTick() {
    previous_air_step = air_step;
    air_step = {};
}

void OnFrameTick() {
    ResetCheatsOnSaveSwitch();
    ApplyUnlockFlags();
    ApplyTrafficSettings();
    ApplyArcadeSettings();
    ApplyFullThrottleNos();
    ApplyBikeNosBonusToCurrentPlayer();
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

// Career Cruise / Race main frame update hook (__thiscall void sub_0001EDB0() [ret 0]):
// When Online Mode is ON in Career Cruise, temporarily unpause simulation during the frame update so the
// ENTIRE world, bots, AND player car move & render LIVE (zero freeze, zero teleport on resume!).
X86_FUNC(sub_0001EDB0) {
    const bool live_paused = game::cheats::BeginOnlineLivePauseFrame(ctx, base);
    __imp__sub_0001EDB0(ctx, base);
    if (live_paused) {
        game::cheats::RestoreOnlineLivePauseBeforeUi();
    }
}

// Secondary game frame update hook (__thiscall void sub_0001F400() [ret 0]):
X86_FUNC(sub_0001F400) {
    const bool live_paused = game::cheats::BeginOnlineLivePauseFrame(ctx, base);
    __imp__sub_0001F400(ctx, base);
    if (live_paused) {
        game::cheats::RestoreOnlineLivePauseBeforeUi();
    }
}

// mcUiManager::Update (__thiscall void sub_00154B10() [ret 0]):
// Restore [state_mgr + 0x09] = 1 right before UI update so Pause Menu, Resume, Map, and Options behave 100% natively!
X86_FUNC(sub_00154B10) {
    game::cheats::RestoreOnlineLivePauseBeforeUi();
    __imp__sub_00154B10(ctx, base);
}

// mcPlayer::HandlePauseInput (__thiscall void sub_002C0C60() [ret 0]):
// Sees [state_mgr + 0x09] == 1 while paused so pressing START cleanly calls sub_001545C0 (Resume)!
X86_FUNC(sub_002C0C60) {
    const bool was_live = game::cheats::BeforePlayerStartInputOnlinePause();
    __imp__sub_002C0C60(ctx, base);
    if (was_live) {
        game::cheats::AfterPlayerStartInputOnlinePause();
    }
}

// mcPlayerSpecial::Activate (__thiscall void sub_002BE7A0(uint32_t arg) [ret 0x04]):
// Hard-block Special activation (Zone/Agro/Roar) at the lowest engine layer whenever fair-play rules
// disable specials in a 2+ player online race (Zone is always blocked; all specials blocked if any Zone car is in room).
X86_FUNC(sub_002BE7A0) {
    if (game::cheats::IsLocalSpecialDisabledInOnlineRace()) {
        const uint32_t special_va = ctx.ecx;
        if (special_va != 0u && game::safe_mem::CanAccess(special_va + 0x10u, 0x24u)) {
            game::cheats::WriteGuestFloat(special_va + 0x10u, 0.0f);
            kernel::W32(special_va + 0x2Cu, 0u);
        }
        ctx.esp += 8u;  // __thiscall ret 0x04
        return;
    }
    __imp__sub_002BE7A0(ctx, base);
}

// mcPlayerSpecial::Update (__thiscall void sub_002C1040(float dt) [ret 0x04]):
// 1. In 2+ player online races with specials disabled, continuously zero special meter fill and clear active state.
// 2. In Online Cruise, temporarily scale [0x004B2D70] (and dt arg) by the local Zone timescale so Zone
//    usage duration/meter drain slows with the player's car instead of draining at 1.0x world speed.
X86_FUNC(sub_002C1040) {
    const uint32_t special_va = ctx.ecx;
    const bool blocked = game::cheats::IsLocalSpecialDisabledInOnlineRace();
    if (blocked && special_va != 0u && game::safe_mem::CanAccess(special_va + 0x10u, 0x24u)) {
        game::cheats::WriteGuestFloat(special_va + 0x10u, 0.0f);
        kernel::W32(special_va + 0x2Cu, 0u);
    }
    game::cheats::ScopedLocalZoneSpecialDt scoped(ctx);
    __imp__sub_002C1040(ctx, base);
    if (blocked && special_va != 0u && game::safe_mem::CanAccess(special_va + 0x10u, 0x24u)) {
        game::cheats::WriteGuestFloat(special_va + 0x10u, 0.0f);
        kernel::W32(special_va + 0x2Cu, 0u);
    }
}

// mcPlayer::Update (__thiscall void sub_002C1520() [ret 0]):
// 1. In Online Cruise, disable Jump/Look-Back Camera slow-motion (+0x260/+0x2A4), feed previous local Zone
//    scale into [0x004AD838] during mcPlayer::Update so Zone ramps smoothly, capture ONLY real Zone (+0x110),
//    and immediately restore [0x004AD838] = 1.0f so the world, traffic, AI, and other players stay at 1.0x.
// 2. While paused in Online Mode, immediately brake-lock player driving controls after mcPlayer::Update so Pause Menu
//    buttons never rev or steer the player car while it smoothly coasts/brakes live on screen.
X86_FUNC(sub_002C1520) {
    const uint32_t player_car_va = ctx.ecx;
    game::cheats::PrepareOnlineCruiseZoneBeforePlayerUpdate(player_car_va);
    __imp__sub_002C1520(ctx, base);
    game::cheats::UpdateOnlineCruiseZoneIsolation(player_car_va);
    game::cheats::LockPlayerCarInputIfOnlinePaused(ctx, base, player_car_va);
}

// mcPlayerCamera::Update (__thiscall void sub_002C79E0() [ret 0]):
// 1. During Online Live Pause (when [state_mgr+0x09] is temporarily cleared so the world runs live), route player
//    camera update to mcPlayerCamera::UpdatePaused (sub_002C8370 -> sub_002C5C80) with [state_mgr+0x09] = 1 so
//    Pause Camera Mode (screen 0x25, touch orbit/pinch & analog stick camera) works 100% natively!
// 2. In Online Cruise, suppress Jump / Look-Back Camera slow-motion triggers (+0x260 / +0x2A4) around camera update.
X86_FUNC(sub_002C79E0) {
    if (game::cheats::IsOnlineLivePauseActive()) {
        game::race_cam::Reset();
        const bool was_live = game::cheats::BeforePlayerStartInputOnlinePause();
        sub_002C8370(ctx, base);
        if (was_live) {
            game::cheats::AfterPlayerStartInputOnlinePause();
        }
        return;
    }
    game::cheats::SuppressOnlineJumpSlowMoAroundCamera();
    game::race_cam::BeginPlayerCameraUpdate(ctx.ecx, base);
    __imp__sub_002C79E0(ctx, base);
    game::race_cam::EndPlayerCameraUpdate();
    game::cheats::SuppressOnlineJumpSlowMoAroundCamera();
}

// phLevel::GetCulledInstance (__thiscall phInst* sub_00297CB0(int idx, int bucket) [ret 0x08]):
// Beta Ghost Mode: filter ghosted online car instances out of wheel suspension raycasts (TestProbe)
// and center-car sphere/capsule sweeps (TestSphere/TestCapsule) so passing through the center of a
// ghost car never causes wheel bumps or center collisions, while roads/walls/traffic stay 100% solid.
X86_FUNC(sub_00297CB0) {
    __imp__sub_00297CB0(ctx, base);
    if (ctx.eax != 0u && game::cheats::g_active_ghost_probe_exclude_inst != 0u &&
        game::cheats::ShouldSkipOnlineGhostInstPair(game::cheats::g_active_ghost_probe_exclude_inst, ctx.eax)) {
        ctx.eax = 0u;
    }
}

// phLevel::TestProbe (__thiscall bool sub_002AA2A0(seg, isect, excludeInst, ...) [ret 0x18]):
X86_FUNC(sub_002AA2A0) {
    const uint32_t exclude_inst = game::safe_mem::Read32(ctx.esp + 0x0Cu, 0u);
    game::cheats::ScopedGhostProbeContext scoped(exclude_inst);
    __imp__sub_002AA2A0(ctx, base);
}

// phLevel::TestProbeMulti (__thiscall int sub_002A7700(seg, isects, max, excludeInst, ...) [ret 0x28]):
X86_FUNC(sub_002A7700) {
    const uint32_t exclude_inst = game::safe_mem::Read32(ctx.esp + 0x10u, 0u);
    game::cheats::ScopedGhostProbeContext scoped(exclude_inst);
    __imp__sub_002A7700(ctx, base);
}

// phLevel::TestSphere (__thiscall bool sub_002A7A30(center, radius, isect, excludeInst, ...) [ret 0x1C]):
X86_FUNC(sub_002A7A30) {
    const uint32_t exclude_inst = game::safe_mem::Read32(ctx.esp + 0x10u, 0u);
    game::cheats::ScopedGhostProbeContext scoped(exclude_inst);
    __imp__sub_002A7A30(ctx, base);
}

// phLevel::TestCapsule (__thiscall bool sub_002AAA60(seg, radius, isect, excludeInst, ...) [ret 0x24]):
X86_FUNC(sub_002AAA60) {
    const uint32_t exclude_inst = game::safe_mem::Read32(ctx.esp + 0x10u, 0u);
    game::cheats::ScopedGhostProbeContext scoped(exclude_inst);
    __imp__sub_002AAA60(ctx, base);
}

// phImpact::TestPair (__thiscall bool sub_002A0F90(bool) [ret 0x04]):
// Beta Ghost Mode: skip car-vs-car collision resolution between the local player and remote online cars
// (or between two remote online cars) whenever either car has Ghost Mode active, while keeping roads,
// walls, props, and civilian traffic 100% solid.
X86_FUNC(sub_002A0F90) {
    if (game::cheats::ShouldSkipOnlineGhostCollision(ctx.ecx)) {
        ctx.eax &= ~0xFFu;
        ctx.esp += 8u;  // __thiscall ret 0x04
        return;
    }
    __imp__sub_002A0F90(ctx, base);
}

// vehCarSim::Update (__thiscall void sub_00122A80() [ret 0]):
// 1. Skip simulation on sleeping unbound/far online extra mcRacer slots.
// 2. During Online Cruise Zone, apply local Zone timescale across engine/drivetrain/steering/braking
//    (sub_00122A80 reads [0x004B2D48] 8 times per frame) so Zone timing matches true slow-motion!
X86_FUNC(sub_00122A80) {
    const auto* slot = game::cheats::FindOnlineSlotByVehPhys(ctx.ecx);
    if (game::cheats::ShouldSleepOnlineSlotSim(slot)) {
        ctx.esp += 4u;
        return;
    }
    // Enforce the remote human player's real synced steer/throttle/brake/handbrake right before vehCarSim::Update
    // and clear MC3's forced override mask (+0x16C) + staging burnout lock (+0x15C & 0x0D) so tire/wheel/smoke
    // simulation NEVER runs with stale AI handbrake, brake lock, or staging burnout!
    if (slot && slot->bound && !slot->native_ai_driven && !slot->host_static_anchored &&
        ctx.ecx != 0u && game::safe_mem::CanAccess(ctx.ecx + 0x6Cu, 0x14u)) {
        if (game::safe_mem::CanAccess(ctx.ecx + 0x15Cu, 0x14u)) {
            kernel::W32(ctx.ecx + 0x15Cu, game::safe_mem::Read32(ctx.ecx + 0x15Cu, 0u) & ~0x0Du);
            kernel::W32(ctx.ecx + 0x16Cu, 0u);
        }
        game::cheats::WriteGuestFloat(ctx.ecx + 0x6Cu, slot->last_steer);
        game::cheats::WriteGuestFloat(ctx.ecx + 0x70u, slot->last_throttle);
        game::cheats::WriteGuestFloat(ctx.ecx + 0x74u, slot->last_brake);
        game::cheats::WriteGuestFloat(ctx.ecx + 0x78u, slot->last_handbrake);
    }
    game::cheats::ScopedLocalZoneTimescale scoped(game::cheats::IsLocalPlayerVehPhys(ctx.ecx));
    __imp__sub_00122A80(ctx, base);
}

// phCollider::Update (__thiscall void sub_002A45C0() [ret 0]):
// Main per-frame rigid-body physics integrator called from phSimulator::Update (sub_0029D2C0).
// 1. Skip rigid-body physics for sleeping unbound/far online extra mcRacer slots.
// 2. During Online Cruise Zone, scale dt strictly for the local player's rigid body so ONLY the local car moves slow.
X86_FUNC(sub_002A45C0) {
    const uint32_t collider_va = ctx.ecx;
    if (game::cheats::ShouldSkipRemoteColliderIntegrate(game::cheats::FindOnlineSlotByCollider(collider_va))) {
        game::cheats::g_online_collider_skip_count.fetch_add(1u, std::memory_order_relaxed);
        ctx.esp += 4u;
        return;
    }
    game::cheats::ScopedLocalZoneTimescale scoped(game::cheats::IsLocalPlayerCollider(collider_va));
    __imp__sub_002A45C0(ctx, base);
}

// phInertialCS::UpdatePos (__thiscall void sub_00344720() [ret 0]):
// Safety-net integrator hook in case any vehicle collider subclass updates ICS outside sub_002A45C0
// (guarded by g_local_zone_dt_applied so dt is never double-scaled).
X86_FUNC(sub_00344720) {
    if (game::cheats::ShouldSkipRemoteColliderIntegrate(game::cheats::FindOnlineSlotByIcs(ctx.ecx))) {
        ctx.esp += 4u;
        return;
    }
    game::cheats::ScopedLocalZoneTimescale scoped(game::cheats::IsLocalPlayerIcs(ctx.ecx));
    __imp__sub_00344720(ctx, base);
}

X86_FUNC(sub_00344350) {
    auto& step = game::cheats::air_step;
    if (!step.ics || ctx.ecx != step.ics) {
        __imp__sub_00344350(ctx, base);
        return;
    }
    const uint32_t axis = game::safe_mem::Read32(ctx.esp + 4u);
    if (!game::safe_mem::CanAccess(axis, 12u)) {
        __imp__sub_00344350(ctx, base);
        return;
    }
    float original[3];
    std::memcpy(original, base + axis, sizeof(original));
    const float scale = game::Telemetry().weight_transfer_held.load(std::memory_order_relaxed) ? step.scale : 1.0f;
    float delta[3];
    for (int i = 0; i < 3; ++i) {
        delta[i] = original[i] * scale;
        if (!std::isfinite(delta[i])) {
            __imp__sub_00344350(ctx, base);
            return;
        }
    }
    if (scale != 1.0f) std::memcpy(base + axis, delta, sizeof(delta));
    __imp__sub_00344350(ctx, base);
    if (scale != 1.0f) std::memcpy(base + axis, original, sizeof(original));
    for (int i = 0; i < 3; ++i) step.delta[i] += delta[i];
}

// phCollider::ApplyForce (__thiscall void sub_002A4410(vec3* force, vec3* pos, float) [ret 0x0C]):
// Ensures external forces on the local player's collider are scaled by local Zone dt (no double-scaling).
X86_FUNC(sub_002A4410) {
    game::cheats::ScopedLocalZoneTimescale scoped(game::cheats::IsLocalPlayerCollider(ctx.ecx));
    __imp__sub_002A4410(ctx, base);
}

// phCollider::UpdateSubstep (__thiscall void sub_002A39B0(float dt) [ret 0x04]):
// During Online Cruise Zone multi-substep frames, scale dt strictly for the local player's rigid body.
X86_FUNC(sub_002A39B0) {
    game::cheats::ScaleLocalPlayerColliderDtIfZone(ctx);
    __imp__sub_002A39B0(ctx, base);
}

// vehCarPhysics::Update (__thiscall void sub_00124FF0() [ret 0]):
// 1. Skip 4-wheel tire/suspension/drivetrain physics on sleeping unbound/far online extra mcRacer slots.
// 2. During Online Cruise Zone, apply local Zone timescale strictly around the local player's car handling & tire physics.
X86_FUNC(sub_00124FF0) {
    const uint32_t veh_phys = ctx.ecx ? game::safe_mem::Read32(ctx.ecx + 0x08u, 0u) : 0u;
    if (game::cheats::ShouldSleepOnlineSlotSim(game::cheats::FindOnlineSlotByVehPhys(veh_phys))) {
        ctx.esp += 4u;
        return;
    }
    game::cheats::ScopedLocalZoneTimescale scoped(game::cheats::IsLocalPlayerVehSim(ctx.ecx));
    __imp__sub_00124FF0(ctx, base);
}

// vehBikePhysics::Update (__thiscall void sub_0012C6B0() [ret 0]):
// Same slot-sleep and local-only Zone timescale isolation when driving/spawning motorcycles in Online Cruise.
X86_FUNC(sub_0012C6B0) {
    const uint32_t veh_phys = ctx.ecx ? game::safe_mem::Read32(ctx.ecx + 0x08u, 0u) : 0u;
    if (game::cheats::ShouldSleepOnlineSlotSim(game::cheats::FindOnlineSlotByVehPhys(veh_phys))) {
        ctx.esp += 4u;
        return;
    }
    game::cheats::ScopedLocalZoneTimescale scoped(game::cheats::IsLocalPlayerVehSim(ctx.ecx));
    __imp__sub_0012C6B0(ctx, base);
}

// vehModel::Render (__thiscall void sub_00113500(...) [ret 0x0C]):
// Turn off car-paint/chrome reflections ([ecx+0x419] = 0) EXCLUSIVELY for remote SUVs (and Chrysler 300C),
// leaving all other remote cars and the local player's own car following Quality Options cleanly.
X86_FUNC(sub_00113500) {
    if (game::cheats::g_cur_remote_draw_disable_reflections && ctx.ecx != 0u &&
        game::safe_mem::CanAccess(ctx.ecx + 0x41Au, 1u)) {
        game::cheats::WriteByteFlag(ctx.ecx + 0x419u, 0u);
    }
    __imp__sub_00113500(ctx, base);
}

// vehCarModel::Draw (__thiscall void sub_000FDC60(uint32_t pass_flags) [ret 0x04]):
// Dynamically reduces remote online mcRacer geometry LOD, disables remote reflections, skips expensive
// secondary passes (driver, shadow/underglow, far glow), and culls unbound/distant slots automatically
// based on live FPS & online car count. Local player's car is NEVER touched.
X86_FUNC(sub_000FDC60) {
    const uint32_t pass_flags = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    game::cheats::ScopedDynamicRemoteCarDraw scoped(ctx.ecx, pass_flags);
    if (scoped.skip_draw) {
        ctx.esp += 8u;  // __thiscall ret 0x04
        return;
    }
    __imp__sub_000FDC60(ctx, base);
}

// mcRacerManager::Init (__thiscall void sub_001E43C0(uint32_t arg) [ret 0x04]):
// When Online Mode is ON in Career Cruise, ensure at least 8 same-class MC3 race cars (mcRacer / vehCar) are loaded,
// then immediately restore ev->num_racers so mcRaceHookmen::Init only iterates real Career Hookmen!
X86_FUNC(sub_001E43C0) {
    game::cheats::PrepareOnlineCruiseRacers(ctx, base);
    __imp__sub_001E43C0(ctx, base);
    game::cheats::PostInitOnlineCruiseRacers();
    game::cheats::RefreshOnlineExtraSlotTable();
}

// mcRaceTimer::UpdateCountdown (__thiscall void sub_001C20E0(float dt) [ret 0x04]):
// Runs only in race_state == 0x04 (AFTER this player finishes/skips the pre-race Preview camera flythrough).
// Hold the 3-2-1-GO! countdown until every joined multiplayer racer has also exited Race Preview (RL_READY),
// keeping cars staged silently while DrawNativeHudQuickChat renders centered "Waiting for players (1/2)".
X86_FUNC(sub_001C20E0) {
    if (game::Opt().online_mode && online::IsInOnlineRaceSession() &&
        online::GetOnlineRaceOtherPlayerCount() > 0u && online::IsConnected()) {
        const uint16_t rid = online::GetOnlineRaceSessionRaceId();
        if (rid != 0u) {
            online::NotifyOnlineRacePreviewReady(rid, false);
            if (online::IsOnlineRacePreviewBarrierWaiting()) {
                ctx.esp += 8u;  // __thiscall ret 0x04
                return;
            }
            static uint32_t s_preview_release_gen = 0u;
            const uint32_t cur_gen = online::GetOnlineRaceSessionGen();
            if (cur_gen != 0u && cur_gen != s_preview_release_gen) {
                s_preview_release_gen = cur_gen;
                online::NotifyOnlineRacePreviewReady(rid, true);
            }
        }
    }
    __imp__sub_001C20E0(ctx, base);
}

// mcCityManager::Shutdown (__cdecl void sub_001C11C0() [ret 0]):
// Runs BEFORE mcRacerManager::Shutdown (00029712 vs 00029731) and destroys mcEventData (ev).
// Restore original [ev + 0x2C] & [ev + 0x658] pointers and free our temporary guest allocations first!
X86_FUNC(sub_001C11C0) {
    game::cheats::ClearRemoteCarBindings();
    game::cheats::CleanupOnlineCruiseRacerPatch(ctx, base);
    __imp__sub_001C11C0(ctx, base);
}

// mcRacerManager::Shutdown (__cdecl void sub_001E4710() [ret 0]):
// Fallback cleanup on city exit (idempotent if sub_001C11C0 already restored ev).
X86_FUNC(sub_001E4710) {
    game::cheats::ClearRemoteCarBindings();
    __imp__sub_001E4710(ctx, base);
    game::cheats::CleanupOnlineCruiseRacerPatch(ctx, base);
}

// Android DevKit Heap Expansion (sub_002698C0: __cdecl void InitMainHeap(const char* name, uint32_t size_mb, ...)):
// Retail Xbox only had 64 MB RAM so MC3 hardcoded 0x2F (47 MB) for its main sysMemSimpleAllocator heap.
// With our 128 MB Android DevKit physical RAM override (src/kernel/memory.h), bump 47 MB -> 96 MB (0x60)
// leaving 32 MB of contiguous physical RAM for D3D textures/render targets/DirectSound buffers (~2x retail Xbox)
// and jumping free main heap in cities from ~5.5 MB to ~55 MB!
X86_FUNC(sub_002698C0) {
    if (game::safe_mem::CanAccess(ctx.esp + 8u, 4u)) {
        const uint32_t size_mb = game::safe_mem::Read32(ctx.esp + 8u, 0u);
        if (size_mb == 0x2Fu) {
            constexpr uint32_t kAndroidHeapMb = 0x60u;  // 96 MB
            kernel::W32(ctx.esp + 8u, kAndroidHeapMb);
            LOGI("[OK] heap: expanded MC3 main heap %u MB -> %u MB (128 MB DevKit RAM)", size_mb, kAndroidHeapMb);
        }
    }
    __imp__sub_002698C0(ctx, base);
}

// Ambient traffic manager update hook (__thiscall void sub_0006CC90() [ret 0]):
// Remote player sync now runs unconditionally post-physics in sub_001E4EC0 so it never gets skipped
// when No Traffic is enabled and never gets overwritten by sub_0001ED00 vehicle physics!
X86_FUNC(sub_0006CC90) {
    __imp__sub_0006CC90(ctx, base);
}

// Post-physics racer manager update hook (__cdecl void sub_001E4EC0() [ret 0]):
// Runs unconditionally on ALL 3 gameplay loop paths (0001EF6A, 0001F238, 0001F47B) right AFTER
// sub_0006CC90 (ambient traffic) and sub_0001ED00 (physics/vehicle update), so remote player positions,
// controls, collisions & standings names are always finalized right before rendering (even with No Traffic)!
X86_FUNC(sub_001E4EC0) {
    __imp__sub_001E4EC0(ctx, base);
    const uint32_t amb_root = game::safe_mem::Read32(0x0050152Cu, 0u);
    const uint32_t amb_mgr = (amb_root && game::safe_mem::CanAccess(amb_root + 0x08u, 4u))
                                 ? game::safe_mem::Read32(amb_root + 0x08u, 0u)
                                 : 0u;
    game::cheats::SyncRemoteCarsToAmbientPool(ctx, base, amb_mgr);
}

// Ambient traffic despawn check (__thiscall bool sub_00080C10(aiVehicleAmbient* amb) [ret 0x04]):
// Never despawn ambient cars currently representing online players or debug bots.
X86_FUNC(sub_00080C10) {
    const uint32_t amb_va = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    if (game::cheats::IsAmbientHijacked(amb_va)) {
        ctx.eax = (ctx.eax & ~0xFFu);
        ctx.esp += 8u;
        return;
    }
    __imp__sub_00080C10(ctx, base);
}

// Ambient traffic single-vehicle update (__thiscall void sub_00080D10(aiVehicleAmbient* amb, float dt) [ret 0x08]):
// Skip AI lane driving for hijacked ambient cars unless they are native-AI autobots or have an active crash collider.
X86_FUNC(sub_00080D10) {
    const uint32_t amb_va = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    if (game::cheats::ShouldSkipAmbientAiUpdate(amb_va) &&
        game::safe_mem::Read32(amb_va + 0x13Cu, 0u) == 0u) {
        ctx.esp += 12u;
        return;
    }
    __imp__sub_00080D10(ctx, base);
}

// Tuned street-racer single-vehicle update (__thiscall void sub_001EE1A0() [ret 0]):
// Skips AI update on sleeping unbound/far online extra slots; lets native street-racer AI drive --autobot race cars;
// overrides AI controls on stationary/remote hijacked race cars.
X86_FUNC(sub_001EE1A0) {
    const uint32_t racer_va = ctx.ecx;
    if (game::cheats::ShouldSleepOnlineSlotSim(game::cheats::FindOnlineSlotByRacer(racer_va))) {
        ctx.esp += 4u;
        return;
    }
    __imp__sub_001EE1A0(ctx, base);
    game::cheats::PostUpdateHijackedRacer(ctx, base, racer_va);
}

// Native map racer icon drawer (__thiscall void sub_000BFFB0(arg0) [ret 0x04]):
// Called by BOTH minimap (hudMapLocal) and fullscreen NavSystem map (hudMapGlobal).
// Temporarily clamps roam_mgr->count to real Career Challengers (0..orig_count-1) so MC3 NEVER draws blue
// race-opponent edge-clamped arrows, pink Hookman icons, or police markers for our extra online mcRacer slots,
// then appends native directional yellow arrows for active online players/bots with zero map text labels.
X86_FUNC(sub_000BFFB0) {
    const uint32_t hud_map_va = ctx.ecx;
    uint32_t clamped_mgr = 0u;
    uint32_t orig_count = 0u;
    const bool clamped = game::cheats::ClampOnlineExtraRacersForMapDraw(clamped_mgr, orig_count);
    __imp__sub_000BFFB0(ctx, base);
    if (clamped) {
        game::cheats::RestoreOnlineExtraRacersAfterMapDraw(clamped_mgr, orig_count);
    }
    game::cheats::DrawOnlineArrowsOnMap(ctx, base, hud_map_va);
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
    // IMTHECOPS: unlock all police cars and cop bikes in Career Showroom & Garage.
    if ((type == 1u || type == 2u) &&
        game::cheats::g_state.im_the_cops.load(std::memory_order_relaxed) &&
        game::cheats::IsCopVehicleId(id)) {
        ctx.eax = (ctx.eax & 0xFFFFFF00u) | 1u;
        ctx.esp += 16u;
        return;
    }
    __imp__sub_00292CD0(ctx, base);
}

// Showroom vehicle filter: __thiscall bool sub_00153510(car_entry, filter, allow_special_edition) [ret 0x0C].
// In stock Showroom, allow_special_edition == 0 hides SpecialEdition (REMIX) cars so they can't be bought.
X86_FUNC(sub_00153510) {
    if (game::cheats::g_state.secret_dealer.load(std::memory_order_relaxed) ||
        (game::cheats::g_state.im_the_cops.load(std::memory_order_relaxed) &&
         game::cheats::IsCopVehicleShowroomEntry(X86_MEM32(ctx.esp + 4u)))) {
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

// mcRace::Reset (__thiscall void sub_001D1870() [ret 0]):
// After MC3 places local player on Grid 0 and opponents on Bot Grid 1..N, move online guests onto
// their deterministic staggered starting grid slot so players never spawn inside each other!
X86_FUNC(sub_001D1870) {
    __imp__sub_001D1870(ctx, base);
    game::cheats::ApplyOnlineRaceStartingGridPosition(ctx, base, true);
}

// Native loading screen teardown (__thiscall void sub_00061970() [ret 0], called at 0002965A in sub_00029337):
// While this hook waits, MC3's background loading screen thread (sub_00057A40) keeps rendering smoothly!
// Hold right here until all joined multiplayer racers finish loading, then tear down into synchronized countdown.
X86_FUNC(sub_00061970) {
    game::cheats::WaitOnNativeRaceLoadingScreen(ctx, base);
    __imp__sub_00061970(ctx, base);
}

// Race initialization (spawns HUD, powerup pickups, traffic for both Career and Arcade).
X86_FUNC(sub_00029337) {
    game::cheats::ApplyTrafficSettings();
    if (game::cheats::IsArcadeCheatEffective()) {
        game::cheats::ApplyArcadeSettings();
        game::cheats::g_state.powerup_hud_loaded_by_cheat = true;
    } else {
        game::cheats::RestoreArcadeSettings();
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
    if (!game::cheats::IsArcadeCheatEffective()) {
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
    if (game::cheats::IsArcadeCheatEffective()) {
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
// Under ZEROCOST, snapshot & restore car resale values ([slot * 0x1BC + 0x5499FC]) across sub_001422D0
// so free-shop upgrades never inflate resale prices, and do NOT wrap sub_0014E300 (which handles Sell Car
// and previously displayed ~100,000,000 when RunWithZeroCost injected 99,999,999 temporary cash).
X86_FUNC(sub_001422D0) {
    const bool zc = game::cheats::g_state.zero_cost.load(std::memory_order_relaxed);
    uint32_t saved_resale[30]{};
    bool saved_ok[30]{};
    if (zc) {
        for (uint32_t i = 0u; i < 30u; ++i) {
            const uint32_t va = 0x005499FCu + i * 0x1BCu;
            if (game::safe_mem::CanAccess(va, 4u)) {
                saved_resale[i] = kernel::R32(va);
                saved_ok[i] = true;
            }
        }
    }
    game::cheats::RunWithZeroCost(ctx, base, __imp__sub_001422D0);
    if (zc) {
        for (uint32_t i = 0u; i < 30u; ++i) {
            if (saved_ok[i]) {
                kernel::W32(0x005499FCu + i * 0x1BCu, saved_resale[i]);
            }
        }
    }
}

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

// Native Pause Polar Camera orbit, distance zoom & FOV hook on mcCamMgr::UpdatePauseCamera()
// (__thiscall void sub_002C5C80() [ret]). Reuses the 1-finger orbit / 2-finger pinch / fling-inertia
// pipeline from Garage (sub_001442A0) and splits Pause Freecam into two independent controls:
// - Distance zoom: 2-finger pinch or Gamepad L2/R2 ([pad+0x17]/[pad+0x18]) -> [pause_cam + 0x148/0x158/0x168].
// - Lens FOV: 2-finger horizontal drag (left=lower, right=higher) or Gamepad L1/R1 ([pad+0x19]/[pad+0x1A])
//   -> [polar + 0x10] & [pause_cam + 0x144] (added to base FOV -> [pause_cam + 0x84] in sub_002CF760).
X86_FUNC(sub_002C5C80) {
    static float s_pause_dist_scale = 1.0f;

    const uint32_t cam_mgr = ctx.ecx;
    float dyaw = 0.0f, dpitch = 0.0f, dzoom = 0.0f, dfov = 0.0f;
    const bool has_delta = game::ConsumeGarageTouchOrbit(dyaw, dpitch, dzoom, &dfov);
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

    // Resolve the pausing player's ioPad so we can read L2 ([pad+0x17]) / R2 ([pad+0x18]) for distance zoom
    // and L1 ([pad+0x19], Xbox White) / R1 ([pad+0x1A], Xbox Black) for FOV adjustment without stock
    // sub_002C5C80 clamping our range back to +/-10 deg.
    uint32_t pad_base = 0u;
    if (cam_mgr && menu_owner) {
        const int32_t slot = static_cast<int8_t>(game::safe_mem::Read8(menu_owner + 0x224u, 0u));
        const int32_t cam_slot = static_cast<int32_t>(game::safe_mem::Read32(cam_mgr + 0x5Cu, 0xFFFFFFFFu));
        const uint32_t net_mgr = game::safe_mem::Read32(0x0053F2E0u, 0u);
        if (slot >= 0 && slot < 8 && slot == cam_slot && net_mgr != 0u) {
            const int32_t pad_idx = static_cast<int32_t>(
                game::safe_mem::Read32(net_mgr + static_cast<uint32_t>(slot) * 0x2Cu + 0x124u, 0xFFFFFFFFu));
            if (pad_idx >= 0 && pad_idx < 4) {
                const uint32_t cand = 0x004AFD90u + static_cast<uint32_t>(pad_idx) * 0x38u;
                if (game::safe_mem::CanAccess(cand + 0x17u, 0x18u)) {
                    pad_base = cand;
                }
            }
        }
    }

    // Read gamepad L2 (zoom in) / R2 (zoom out) and L1 (lower FOV) / R1 (higher FOV).
    uint8_t saved_lt = 0u;
    uint8_t saved_rt = 0u;
    uint8_t saved_l1 = 0u;
    uint8_t saved_r1 = 0u;
    uint32_t saved_btns = 0u;
    bool masked_triggers = false;
    bool masked_bumpers = false;
    float trigger_zoom = 0.0f;  // positive = L2 zoom in (closer), negative = R2 zoom out (farther)
    float bumper_fov = 0.0f;    // positive = R1 higher FOV (wider), negative = L1 lower FOV (narrower)
    if (pad_base != 0u) {
        saved_lt = *static_cast<uint8_t*>(kernel::HostPtr(pad_base + 0x17u));
        saved_rt = *static_cast<uint8_t*>(kernel::HostPtr(pad_base + 0x18u));
        saved_l1 = *static_cast<uint8_t*>(kernel::HostPtr(pad_base + 0x19u));
        saved_r1 = *static_cast<uint8_t*>(kernel::HostPtr(pad_base + 0x1Au));
        saved_btns = game::safe_mem::Read32(pad_base + 0x24u, 0u);

        const float raw = (static_cast<float>(saved_lt) - static_cast<float>(saved_rt)) / 255.0f;
        constexpr float kDeadzone = 0.08f;
        if (raw > kDeadzone) {
            trigger_zoom = (raw - kDeadzone) / (1.0f - kDeadzone);
        } else if (raw < -kDeadzone) {
            trigger_zoom = (raw + kDeadzone) / (1.0f - kDeadzone);
        }
        // Zero LT/RT across __imp__sub_002C5C80 so stock zoom code never overwrites/clamps our FOV or distance.
        if (saved_lt != 0u || saved_rt != 0u) {
            *static_cast<uint8_t*>(kernel::HostPtr(pad_base + 0x17u)) = 0u;
            *static_cast<uint8_t*>(kernel::HostPtr(pad_base + 0x18u)) = 0u;
            masked_triggers = true;
        }

        const bool l1_down = (saved_l1 >= 0x40u) || ((saved_btns & 0x01u) != 0u);
        const bool r1_down = (saved_r1 >= 0x40u) || ((saved_btns & 0x02u) != 0u);
        if (r1_down && !l1_down) {
            bumper_fov = 1.0f;
        } else if (l1_down && !r1_down) {
            bumper_fov = -1.0f;
        }
        if (saved_l1 != 0u || saved_r1 != 0u || (saved_btns & 0x03u) != 0u) {
            *static_cast<uint8_t*>(kernel::HostPtr(pad_base + 0x19u)) = 0u;
            *static_cast<uint8_t*>(kernel::HostPtr(pad_base + 0x1Au)) = 0u;
            kernel::W32(pad_base + 0x24u, saved_btns & ~0x03u);
            masked_bumpers = true;
        }
    }
    const bool has_trigger_zoom = std::fabs(trigger_zoom) > 1e-4f;
    const bool has_bumper_fov = std::fabs(bumper_fov) > 1e-4f;

    // Temporarily nudge Right-Stick X past MC3D's 0.25 deadzone on the wake frame so MC3D executes its
    // own pause-camera activation, bumper-cam body visibility restore, camera blend, and UI hide (0x25).
    uint32_t nudged_rx_va = 0u;
    uint8_t saved_rx = 0x80u;
    uint32_t saved_yaw_va = 0u;
    float saved_yaw = 0.0f;

    if (pad_base != 0u && (has_delta || has_trigger_zoom || has_bumper_fov) && (!cam_active || !in_pause_cam_screen)) {
        const uint32_t rx_va = pad_base + 0x2Au;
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

    __imp__sub_002C5C80(ctx, base);

    if (masked_triggers) {
        *static_cast<uint8_t*>(kernel::HostPtr(pad_base + 0x17u)) = saved_lt;
        *static_cast<uint8_t*>(kernel::HostPtr(pad_base + 0x18u)) = saved_rt;
    }
    if (masked_bumpers) {
        *static_cast<uint8_t*>(kernel::HostPtr(pad_base + 0x19u)) = saved_l1;
        *static_cast<uint8_t*>(kernel::HostPtr(pad_base + 0x1Au)) = saved_r1;
        kernel::W32(pad_base + 0x24u, saved_btns);
    }
    if (nudged_rx_va != 0u) {
        *static_cast<uint8_t*>(kernel::HostPtr(nudged_rx_va)) = saved_rx;
        if (saved_yaw_va != 0u) {
            write_f32(saved_yaw_va, saved_yaw);
        }
    }

    if (!cam_mgr) return;
    const uint32_t pause_cam = game::safe_mem::Read32(cam_mgr + 0x64u, 0u);
    const bool cam_now_active = game::safe_mem::Read8(cam_mgr + 0x68u, 0u) != 0u;
    if (!cam_now_active) {
        // Cleanly restore stock Pause Camera distance & FOV parameters whenever Pause Camera is inactive.
        s_pause_dist_scale = 1.0f;
        if (pause_cam && game::safe_mem::CanAccess(pause_cam + 0x144u, 0x8Cu)) {
            write_f32(pause_cam + 0x144u, 0.0f);
            write_f32(pause_cam + 0x148u, 1.0f);
            write_f32(pause_cam + 0x158u, 5.0f);
            kernel::W32(pause_cam + 0x15Cu, 1u);
            write_f32(pause_cam + 0x168u, 3.5f);
            const uint32_t polar = game::safe_mem::Read32(pause_cam + 0x1C8u, 0u);
            if (polar && game::safe_mem::CanAccess(polar + 0x10u, 4u)) {
                write_f32(polar + 0x10u, 0.0f);
            }
        }
        return;
    }

    constexpr float kMinDistScale = 0.45f;  // close-up dolly (~2.25m)
    constexpr float kMaxDistScale = 1.85f;  // wide pull-back dolly (~9.25m)
    constexpr float kMinFovOff = -25.0f;    // narrow telephoto (~15 deg FOV on 40 deg base)
    constexpr float kMaxFovOff = 45.0f;     // wide-angle lens (~85 deg FOV on 40 deg base)
    auto apply_distance_scale = [&](float dist_scale) {
        const float clamped = std::clamp(dist_scale, kMinDistScale, kMaxDistScale);
        write_f32(pause_cam + 0x148u, clamped);
        write_f32(pause_cam + 0x158u, 5.0f * clamped);
        write_f32(pause_cam + 0x168u, std::max(1.5f, 3.0f * clamped));
    };

    // Disable MC3's 5-ray frustum collision pull-in ([pause_cam + 0x15C]) while Pause Camera is active:
    // the stock rays originate low at car_Y+0.65m and falsely clip the car's own hood/bumper when orbiting
    // in front of the car, yanking the camera inward. Ground clamp ([+0xE0]) and pitch bounds still run.
    if (pause_cam && game::safe_mem::CanAccess(pause_cam + 0x144u, 0x118u)) {
        kernel::W32(pause_cam + 0x15Cu, 0u);
        apply_distance_scale(s_pause_dist_scale);
        const uint32_t polar_now = game::safe_mem::Read32(pause_cam + 0x1C8u, 0u);
        if (polar_now && game::safe_mem::CanAccess(polar_now + 0x10u, 4u)) {
            const float cur_fov = std::clamp(read_f32(polar_now + 0x10u, 0.0f), kMinFovOff, kMaxFovOff);
            write_f32(pause_cam + 0x144u, cur_fov);
        }
    }

    if (touching || has_delta || has_trigger_zoom || has_bumper_fov) {
        write_f32(0x004B4D50u, 1.0f);
    }
    if (!has_delta && !has_trigger_zoom && !has_bumper_fov) return;

    const uint32_t cur_screen = menu_owner ? game::safe_mem::Read32(menu_owner + 0xD8u, 0u) : 0u;
    const uint32_t cur_parent = menu_owner ? game::safe_mem::Read32(menu_owner + 0xE0u, 0u) : 0u;
    if (cur_screen != 0x25u && cur_parent != 0x25u) return;

    if (!pause_cam || !game::safe_mem::CanAccess(pause_cam + 0x144u, 0x118u)) return;
    const uint32_t polar = game::safe_mem::Read32(pause_cam + 0x1C8u, 0u);
    if (!polar || !game::safe_mem::CanAccess(polar + 0x08u, 0x0Cu)) return;

    // 1. Direct 1:1 Yaw ([polar + 0x08])
    if (std::fabs(dyaw) > 1e-6f) {
        write_f32(polar + 0x08u, read_f32(polar + 0x08u, 0.0f) + dyaw);
    }

    // 2. Direct 1:1 Pitch ([polar + 0x0C]) with MC3D's exact bounds
    if (std::fabs(dpitch) > 1e-6f) {
        const float min_pitch = read_f32(0x0044D084u, -0.7853982f);
        const float max_pitch = read_f32(0x004766C8u, 1.2566371f);
        const float pitch = std::clamp(read_f32(polar + 0x0Cu, 0.25f) + dpitch, min_pitch, max_pitch);
        write_f32(polar + 0x0Cu, pitch);
    }

    // Soft dominance separation on summed per-frame 2-finger touch input so dragging 2 fingers left/right
    // doesn't introduce tiny pinch jitter and pinching in/out doesn't wobble FOV.
    if (std::fabs(dzoom) > 1e-4f && std::fabs(dfov) > 1e-4f) {
        const float zoom_mag = std::fabs(dzoom) / 42.0f;
        const float fov_mag = std::fabs(dfov) / 95.0f;
        if (fov_mag > zoom_mag * 2.2f) {
            dzoom = 0.0f;
        } else if (zoom_mag > fov_mag * 2.2f) {
            dfov = 0.0f;
        }
    }

    const float dt = std::clamp(read_f32(0x004B2D70u, 1.0f / 60.0f), 0.004f, 0.05f);

    // 3. Independent Distance Zoom: 2-finger pinch + Gamepad L2/R2 ([pause_cam + 0x148/0x158/0x168])
    constexpr float kPinchDistScale = 0.028f;
    constexpr float kTriggerDistSpeed = 0.90f;
    const float total_zoom_in = dzoom * kPinchDistScale + trigger_zoom * kTriggerDistSpeed * dt;
    if (std::fabs(total_zoom_in) > 1e-6f) {
        s_pause_dist_scale = std::clamp(s_pause_dist_scale - total_zoom_in, kMinDistScale, kMaxDistScale);
        apply_distance_scale(s_pause_dist_scale);
    }

    // 4. Independent Lens FOV: 2-finger drag left/right + Gamepad L1/R1 ([polar + 0x10] & [pause_cam + 0x144])
    //    Left / L1 = lower FOV (narrower telephoto), Right / R1 = higher FOV (wider angle).
    constexpr float kBumperFovDegPerSec = 42.0f;
    const float total_fov_delta = dfov + bumper_fov * kBumperFovDegPerSec * dt;
    if (std::fabs(total_fov_delta) > 1e-6f) {
        const float cur_fov_off = read_f32(polar + 0x10u, 0.0f);
        const float next_fov_off = std::clamp(cur_fov_off + total_fov_delta, kMinFovOff, kMaxFovOff);
        write_f32(polar + 0x10u, next_fov_off);
        write_f32(pause_cam + 0x144u, next_fov_off);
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
    // Closing (SetOpen(false)) must end the world-skip at once. The map keeps compositing its ~1s close fade
    // afterwards, and while the renderer latch stayed armed that fade kept the 3D world hidden -> blank screen.
    // Opening re-arms the latch; the renderer latch then handles open paths that skip this call.
    game::cheats::g_city_map_latch_enabled.store(open, std::memory_order_relaxed);
    if (!open) {
        game::cheats::g_city_map_render_ms.store(0u, std::memory_order_relaxed);
        const uint64_t skipped = game::city_map_guard::SkippedPassCount();
        if (skipped > 0u) {
            LOGI("[INFO] CityMap guard: skipped %llu 3D world passes while map open",
                 static_cast<unsigned long long>(skipped));
            game::city_map_guard::ResetSkipCount();
        }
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

constexpr uint32_t kCtrlMapMagic = 0x4D433343u;  // "MC3C"
constexpr uint32_t kCtrlMapVersion = 1u;
constexpr uint32_t kCtrlMapSlotDwords = 0x140u / 4u;  // 80 dwords = 40 {dev, key} pairs

struct SavedControllerMap {
    uint32_t magic = kCtrlMapMagic;
    uint32_t version = kCtrlMapVersion;
    uint32_t slots[2][kCtrlMapSlotDwords]{};
};

std::mutex g_ctrl_map_mu;

std::filesystem::path ControllerMapPath() {
    return app::ExeDir() / "controller_map.bin";
}

bool LoadSavedControllerMap(SavedControllerMap& out) {
    std::lock_guard<std::mutex> lock(g_ctrl_map_mu);
    std::error_code ec;
    const auto path = ControllerMapPath();
    if (!std::filesystem::exists(path, ec)) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    SavedControllerMap tmp{};
    in.read(reinterpret_cast<char*>(&tmp), sizeof(tmp));
    if (in.gcount() != static_cast<std::streamsize>(sizeof(tmp))) return false;
    if (tmp.magic != kCtrlMapMagic || tmp.version != kCtrlMapVersion) return false;
    bool has_any_binding = false;
    for (uint32_t i = 0u; i < kCtrlMapSlotDwords; i += 2u) {
        if (tmp.slots[0][i] != 0u) {
            has_any_binding = true;
            break;
        }
    }
    if (!has_any_binding) return false;
    out = tmp;
    return true;
}

bool SaveControllerMapFromGuest(uint32_t profile_va) {
    if (profile_va == 0u || !game::safe_mem::CanAccess(profile_va, 0x280u)) return false;
    SavedControllerMap data{};
    for (uint32_t slot = 0u; slot < 2u; ++slot) {
        const uint32_t slot_va = profile_va + slot * 0x140u;
        for (uint32_t i = 0u; i < kCtrlMapSlotDwords; ++i) {
            data.slots[slot][i] = kernel::R32(slot_va + i * 4u);
        }
    }
    std::lock_guard<std::mutex> lock(g_ctrl_map_mu);
    const auto path = ControllerMapPath();
    const auto tmp_path = path.string() + ".tmp";
    {
        std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(reinterpret_cast<const char*>(&data), sizeof(data));
        out.flush();
        if (!out.good()) return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp_path, path, ec);
    if (ec) {
        std::filesystem::remove(tmp_path, ec);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(reinterpret_cast<const char*>(&data), sizeof(data));
        out.flush();
        return out.good();
    }
    return true;
}

bool ApplySavedControllerMapToGuest(uint32_t profile_va) {
    if (profile_va == 0u || !game::safe_mem::CanAccess(profile_va, 0x280u)) return false;
    SavedControllerMap data{};
    if (!LoadSavedControllerMap(data)) return false;
    const bool sync_working =
        game::safe_mem::Read8(0x00558840u, 0u) != 0u && game::safe_mem::CanAccess(0x00558848u, 0x280u);
    for (uint32_t slot = 0u; slot < 2u; ++slot) {
        const uint32_t slot_va = profile_va + slot * 0x140u;
        const uint32_t work_va = 0x00558848u + slot * 0x140u;
        for (uint32_t i = 0u; i < kCtrlMapSlotDwords; ++i) {
            kernel::W32(slot_va + i * 4u, data.slots[slot][i]);
            if (sync_working) {
                kernel::W32(work_va + i * 4u, data.slots[slot][i]);
            }
        }
    }
    return true;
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

// Profile Init: __thiscall void sub_0026BD30() [ret 0].
// After initializing slots 0..1 from Preset 0 (PS2 Default), restore any user-saved custom
// controller mapping from controller_map.bin so remaps persist even without a career save.
X86_FUNC(sub_0026BD30) {
    const uint32_t dst = ctx.ecx;
    __imp__sub_0026BD30(ctx, base);
    if (dst == 0x0053F308u) {
        if (ApplySavedControllerMapToGuest(dst)) {
            LOGR("[OK] controls: restored custom controller mapping from controller_map.bin");
        }
    }
}

// Controller Config Commit: __thiscall void sub_0026C0C0(uint32_t slot, const void* src) [ret 0x08].
// Called whenever the user exits Controller Configuration or chooses a preset; immediately
// persist the custom controller mapping to controller_map.bin so it survives restarts and is
// never overwritten by PS2 Default migration.
X86_FUNC(sub_0026C0C0) {
    const uint32_t dst = ctx.ecx;
    const uint32_t slot = game::safe_mem::Read32(ctx.esp + 0x04u, 0xFFFFFFFFu);
    __imp__sub_0026C0C0(ctx, base);
    if (dst == 0x0053F308u && slot < 2u) {
        if (SaveControllerMapFromGuest(dst)) {
            LOGR("[OK] controls: saved custom controller mapping (slot %u) to controller_map.bin", slot);
        }
    }
}

// Profile Load: __thiscall void sub_0026BD10(const void* src) [ret 0x04].
// If the user has saved a custom controller mapping (controller_map.bin), always preserve it
// instead of migrating back to PS2 Default. Otherwise migrate untouched stock Xbox saves to PS2.
X86_FUNC(sub_0026BD10) {
    const uint32_t dst = ctx.ecx;
    __imp__sub_0026BD10(ctx, base);
    if (dst == 0x0053F308u) {
        if (ApplySavedControllerMapToGuest(dst)) {
            LOGR("[OK] controls: preserved custom controller mapping from controller_map.bin on profile load");
            return;
        }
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

// --- Online Optional Race Room (Green Smoke + Green Map Circle, Tap/Hold Headlights, Native 3D Mini-Box Text & Player Names) ---
constexpr uint32_t kOptRaceUiScratchBytes = 4096u;
constexpr uint32_t kOptRaceGreenRgbOff = 0x000u;     // float[3] = {0.25f, 1.0f, 0.35f}
constexpr uint32_t kOptRaceLine1Off = 0x020u;        // wchar_t[64] (128 bytes)
constexpr uint32_t kOptRaceLine3Off = 0x0A0u;        // wchar_t[96] (192 bytes)
constexpr uint32_t kOptRaceLine4Off = 0x160u;        // wchar_t[320] (640 bytes, 0x160..0x3E0, native '\n' multi-line)
constexpr uint32_t kOptRaceLine4Chars = 320u;
constexpr uint32_t kOptRaceArcadeLineOff = 0x400u;   // wchar_t[64] (128 bytes) for gold "Arcade Mode" line
constexpr uint32_t kOptRaceArcadeStyleOff = 0x480u;  // 0x40-byte MC3 txtStringStyle for gold "Arcade Mode" line
constexpr uint32_t kNativeChatStyleOff = 0x680u;     // 0x40-byte MC3 txtStringStyle for native HUD chat text
constexpr uint32_t kNativeChatShadowOff = 0x6C0u;    // 0x40-byte MC3 txtStringStyle for native HUD chat shadow
constexpr uint32_t kNativeChatTextOff = 0x700u;      // wchar_t[80] (160 bytes)
constexpr uint32_t kOptRaceMapGreenRgbaOff = 0x7C0u; // float[4] RGBA for green career map circles
constexpr uint32_t kFlareGreenPresetIdx = 9u;        // MC3 native 'greencp' table entry (also green circle in sub_000C2040!)
constexpr uint32_t kFlareFillerOptPresetIdx = 12u;   // MC3 native 'fillercp' (0x0C): red-circle optional races ONLY
constexpr uint32_t kFlareGreenPresetPtrAddr = 0x00533E64u;
constexpr uint64_t kOptRaceHoldToStartMs = 1000ull;

struct SavedOptFlareSmoke {
    uint32_t hookmen_va = 0u;
    uint16_t race_id = 0u;
    uint32_t orig_idx = 0u;
    uint32_t orig_ptr = 0u;
    bool is_green = false;
};

struct CachedFlarePos {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    bool valid = false;
};

thread_local uint32_t t_opt_race_ui_scratch_va = 0u;
thread_local SavedOptFlareSmoke t_saved_opt_flares[16]{};
thread_local std::unordered_map<uint16_t, CachedFlarePos> t_opt_flare_pos_cache;
thread_local bool t_opt_flash_was_down = false;
thread_local bool t_opt_flash_require_release = false;
thread_local uint16_t t_opt_hold_race_id = 0u;
thread_local uint64_t t_opt_hold_start_ms = 0ull;
thread_local float t_opt_hold_progress = 0.0f;
thread_local uint16_t t_pending_launch_race_id = 0u;
thread_local uint32_t t_pending_launch_host_id = 0u;
thread_local bool t_pending_launch_arcade = false;
thread_local bool t_pending_launch_disable_specials = false;
thread_local int8_t t_pending_launch_city = -1;
thread_local int16_t t_pending_launch_loc_idx = -1;
thread_local uint64_t t_pending_launch_expire_ms = 0ull;
thread_local std::vector<uint32_t> t_pending_launch_members;
thread_local float t_opt_joined_origin_x = 0.0f;
thread_local float t_opt_joined_origin_z = 0.0f;
thread_local bool t_opt_joined_origin_valid = false;
thread_local uint64_t t_opt_joined_at_ms = 0ull;
thread_local uint32_t t_opt_race_arcade_trigger_va = 0u;
thread_local uint32_t t_opt_race_arcade_text_va = 0u;
thread_local uint32_t t_opt_race_arcade_style_va = 0u;
thread_local uint32_t t_opt_race_arcade_lines = 0u;
thread_local bool t_in_opt_flare_minibox = false;
thread_local bool t_in_native_chat_draw = false;
thread_local uint32_t t_hud_2d_font_va = 0u;
thread_local bool t_in_career_opt_map_draw = false;
thread_local uint32_t t_hosted_career_shadow_va = 0u;
constexpr uint32_t kHostedCareerShadowMax = 128u;
constexpr uint32_t kCareerRaceEntryBytes = 0x4Cu;
std::atomic<int> g_pad_qc_bank{0};  // 0=closed, 1=RS Up (chats 0..3), 2=RS Down (chats 4..7)
std::atomic<int> g_pad_qc_sel{-1};  // 0=Up, 1=Right, 2=Down, 3=Left
struct ActiveRoomMapPos {
    float x = 0.0f;
    float z = 0.0f;
};
thread_local std::vector<ActiveRoomMapPos> t_active_room_map_xz;

void WriteGuestUtf16Ascii(uint32_t dst_va, uint32_t max_chars, const std::string& text) {
    if (!dst_va || max_chars == 0u || !game::safe_mem::CanAccess(dst_va, max_chars * 2u)) return;
    const uint32_t n = std::min<uint32_t>(static_cast<uint32_t>(text.size()), max_chars - 1u);
    for (uint32_t i = 0u; i < n; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        const uint16_t wc = (c == '\n') ? static_cast<uint16_t>('\n')
                          : ((c >= 32u && c < 127u) ? static_cast<uint16_t>(c) : static_cast<uint16_t>(' '));
        kernel::W16(dst_va + i * 2u, wc);
    }
    kernel::W16(dst_va + n * 2u, 0u);
}

uint32_t EnsureOptRaceUiScratch(X86Context& ctx, uint8_t* base) {
    if (t_opt_race_ui_scratch_va != 0u &&
        game::safe_mem::CanAccess(t_opt_race_ui_scratch_va, kOptRaceUiScratchBytes)) {
        return t_opt_race_ui_scratch_va;
    }
    const uint32_t ptr = game::cheats::GuestMalloc(ctx, base, kOptRaceUiScratchBytes);
    if (ptr != 0u && game::safe_mem::CanAccess(ptr, kOptRaceUiScratchBytes)) {
        std::memset(base + ptr, 0, kOptRaceUiScratchBytes);
        game::cheats::WriteGuestFloat(ptr + kOptRaceGreenRgbOff + 0u, 0.25f);
        game::cheats::WriteGuestFloat(ptr + kOptRaceGreenRgbOff + 4u, 1.00f);
        game::cheats::WriteGuestFloat(ptr + kOptRaceGreenRgbOff + 8u, 0.35f);
        t_opt_race_ui_scratch_va = ptr;
        return ptr;
    }
    return 0u;
}

void RestoreAllGreenOptFlares(uint32_t hookmen_va) {
    const uint32_t flares_arr =
        (hookmen_va && game::safe_mem::CanAccess(hookmen_va + 0x2Cu, 4u))
            ? game::safe_mem::Read32(hookmen_va + 0x28u, 0u)
            : 0u;
    const uint32_t flare_count =
        (hookmen_va && game::safe_mem::CanAccess(hookmen_va + 0x28u, 4u))
            ? std::min<uint32_t>(game::safe_mem::Read32(hookmen_va + 0x24u, 0u), 16u)
            : 0u;
    for (uint32_t slot = 0u; slot < 16u; ++slot) {
        auto& s = t_saved_opt_flares[slot];
        if (s.is_green && hookmen_va != 0u && s.hookmen_va == hookmen_va &&
            flares_arr != 0u && slot < flare_count) {
            const uint32_t flare_sub = flares_arr + slot * 0x120u + 0x04u;
            if (game::safe_mem::CanAccess(flare_sub + 0x64u, 8u)) {
                kernel::W32(flare_sub + 0x68u, s.orig_idx);
                kernel::W32(flare_sub + 0x64u, s.orig_ptr);
            }
        }
        s = SavedOptFlareSmoke{};
    }
}

// Universal career-save-independent online room key for MC3 optional races:
// MC3 loads the actual track file from (city=[entry+0x08], loc_idx=[entry+0x06]) via sub_00277AE0 -> sub_0026B8E0,
// whereas [entry+0x04] (local race_id) varies between players' career saves! Keying rooms by (city, loc_idx)
// guarantees every player in the room joins and launches the EXACT same track & start line.
uint16_t MakeWireRaceRoomId(int8_t city, int16_t loc_idx, uint16_t fallback_race_id) {
    if (city >= 0 && city < 8 && loc_idx >= 0 && loc_idx < 256) {
        return static_cast<uint16_t>(1000u + static_cast<uint16_t>(city) * 256u + static_cast<uint16_t>(loc_idx));
    }
    return fallback_race_id;
}

bool ResolveCareerEntryForRaceId(uint16_t local_race_id, int8_t& out_city, int16_t& out_loc_idx) {
    out_city = -1;
    out_loc_idx = -1;
    if (local_race_id == 0u) return false;
    const uint32_t prof_mgr = game::safe_mem::Read32(0x00557F0Cu, 0u);
    const uint32_t cmgr = prof_mgr ? game::safe_mem::Read32(prof_mgr + 0x0Cu, 0u) : 0u;
    if (!cmgr || !game::safe_mem::CanAccess(cmgr + 0xA5Cu, 8u)) return false;
    const uint32_t ab = game::safe_mem::Read32(cmgr + 0xA5Cu, 0u);
    const uint32_t ae = game::safe_mem::Read32(cmgr + 0xA60u, 0u);
    if (!ab || ae <= ab || (ae - ab) > 0x4Cu * 512u) return false;
    const uint32_t cnt = (ae - ab) / 0x4Cu;
    for (uint32_t i = 0u; i < cnt; ++i) {
        const uint32_t eva = ab + i * 0x4Cu;
        if (!game::safe_mem::CanAccess(eva, 0x0Cu)) break;
        if (game::safe_mem::Read16(eva + 0x04u, 0u) == local_race_id) {
            out_loc_idx = static_cast<int16_t>(game::safe_mem::Read16(eva + 0x06u, 0xFFFFu));
            out_city = static_cast<int8_t>(game::safe_mem::Read8(eva + 0x08u, 0xFFu));
            return (out_city >= 0 && out_city < 8 && out_loc_idx >= 0);
        }
    }
    return false;
}

uint16_t ResolveWireRoomIdForLocalRace(uint16_t local_race_id, int8_t* out_city = nullptr, int16_t* out_loc = nullptr) {
    int8_t c = -1;
    int16_t loc = -1;
    if (ResolveCareerEntryForRaceId(local_race_id, c, loc)) {
        if (out_city) *out_city = c;
        if (out_loc) *out_loc = loc;
        return MakeWireRaceRoomId(c, loc, local_race_id);
    }
    if (out_city) *out_city = -1;
    if (out_loc) *out_loc = -1;
    return local_race_id;
}

uint16_t FindLocalRaceIdForCityLoc(int8_t city, int16_t loc_idx) {
    if (city < 0 || city >= 8 || loc_idx < 0) return 0u;
    const uint32_t prof_mgr = game::safe_mem::Read32(0x00557F0Cu, 0u);
    const uint32_t cmgr = prof_mgr ? game::safe_mem::Read32(prof_mgr + 0x0Cu, 0u) : 0u;
    if (!cmgr || !game::safe_mem::CanAccess(cmgr + 0xA5Cu, 8u)) return 0u;
    const uint32_t ab = game::safe_mem::Read32(cmgr + 0xA5Cu, 0u);
    const uint32_t ae = game::safe_mem::Read32(cmgr + 0xA60u, 0u);
    if (!ab || ae <= ab || (ae - ab) > 0x4Cu * 512u) return 0u;
    const uint32_t cnt = (ae - ab) / 0x4Cu;
    for (uint32_t i = 0u; i < cnt; ++i) {
        const uint32_t eva = ab + i * 0x4Cu;
        if (!game::safe_mem::CanAccess(eva, 0x0Cu)) break;
        const int8_t ec = static_cast<int8_t>(game::safe_mem::Read8(eva + 0x08u, 0xFFu));
        const int16_t eloc = static_cast<int16_t>(game::safe_mem::Read16(eva + 0x06u, 0xFFFFu));
        const int8_t st = static_cast<int8_t>(game::safe_mem::Read8(eva + 0x09u, 0xFFu));
        const int8_t cl = static_cast<int8_t>(game::safe_mem::Read8(eva + 0x0Au, 0xFFu));
        if (ec == city && eloc == loc_idx && st < 0 && cl < 0) {
            const uint16_t rid = game::safe_mem::Read16(eva + 0x04u, 0u);
            if (rid != 0u) return rid;
        }
    }
    return 0u;
}

// Returns true ONLY for MC3 red-circle optional races (career entry [+0x09] < 0 && [+0x0A] < 0),
// excluding Story/Character races ([+0x09] >= 0) and Club races ([+0x0A] >= 0).
bool IsRedCircleOptionalRaceId(uint16_t race_id) {
    if (race_id == 0u) return false;
    const uint32_t prof_mgr = game::safe_mem::Read32(0x00557F0Cu, 0u);
    const uint32_t career_mgr = prof_mgr ? game::safe_mem::Read32(prof_mgr + 0x0Cu, 0u) : 0u;
    if (!career_mgr || !game::safe_mem::CanAccess(career_mgr + 0xA5Cu, 8u)) return false;

    const uint32_t arr_begin = game::safe_mem::Read32(career_mgr + 0xA5Cu, 0u);
    const uint32_t arr_end = game::safe_mem::Read32(career_mgr + 0xA60u, 0u);
    if (!arr_begin || arr_end <= arr_begin || (arr_end - arr_begin) > 0x4Cu * 512u) return false;

    const uint32_t count = (arr_end - arr_begin) / 0x4Cu;
    for (uint32_t i = 0u; i < count; ++i) {
        const uint32_t entry_va = arr_begin + i * 0x4Cu;
        if (!game::safe_mem::CanAccess(entry_va, 0x0Cu)) break;
        if (game::safe_mem::Read16(entry_va + 0x04u, 0u) != race_id) continue;
        const int8_t story_id = static_cast<int8_t>(game::safe_mem::Read8(entry_va + 0x09u, 0xFFu));
        const int8_t club_id = static_cast<int8_t>(game::safe_mem::Read8(entry_va + 0x0Au, 0xFFu));
        return story_id < 0 && club_id < 0;
    }
    return false;
}

// Strict check for a live hookmen flare slot: must be a red-circle optional race (fillercp, preset 0x0C),
// excluding Story/Character (0x07), Club (0x0A), and pre-completion Tokyo Challenge (0x0D) races.
bool IsRedCircleOptionalFlareSlot(uint32_t hookmen_va, uint32_t slot, uint16_t race_id) {
    if (!IsRedCircleOptionalRaceId(race_id)) return false;
    if (!hookmen_va || slot >= 16u || !game::safe_mem::CanAccess(hookmen_va + 0x2Cu, 4u)) return false;
    const uint32_t flare_count = std::min<uint32_t>(game::safe_mem::Read32(hookmen_va + 0x24u, 0u), 16u);
    const uint32_t flares_arr = game::safe_mem::Read32(hookmen_va + 0x28u, 0u);
    if (!flares_arr || slot >= flare_count) return false;
    const uint32_t flare_sub = flares_arr + slot * 0x120u + 0x04u;
    if (!game::safe_mem::CanAccess(flare_sub + 0x64u, 8u)) return false;

    const auto& saved = t_saved_opt_flares[slot];
    const uint32_t cur_idx = game::safe_mem::Read32(flare_sub + 0x68u, 0u);
    if (cur_idx == kFlareFillerOptPresetIdx) return true;
    if (cur_idx == kFlareGreenPresetIdx) {
        if (saved.is_green && saved.hookmen_va == hookmen_va && saved.race_id == race_id) {
            return saved.orig_idx == kFlareFillerOptPresetIdx;
        }
        // Green flare already applied on an optional race (e.g., fresh slot / shadow-injected hosted room)
        return true;
    }
    return false;
}

uint32_t ForceOptFlareSlotGreenIfRoom(uint32_t hookmen_va, uint32_t slot) {
    if (!hookmen_va || slot >= 16u || !game::safe_mem::CanAccess(hookmen_va + 0x1320u, 4u)) return 0u;
    const bool online_cruise_ready =
        game::Opt().online_mode &&
        game::cheats::g_online_cruise_active.load(std::memory_order_relaxed) &&
        !online::IsInOnlineRaceSession() &&
        online::IsConnected();
    if (!online_cruise_ready) return 0u;

    const uint32_t flare_count = std::min<uint32_t>(game::safe_mem::Read32(hookmen_va + 0x24u, 0u), 16u);
    const uint32_t flares_arr = game::safe_mem::Read32(hookmen_va + 0x28u, 0u);
    if (!flares_arr || slot >= flare_count) return 0u;

    const uint16_t race_id = game::safe_mem::Read16(hookmen_va + 0x1300u + slot * 2u, 0u);
    if (race_id == 0u || !IsRedCircleOptionalFlareSlot(hookmen_va, slot, race_id)) return 0u;

    const uint16_t room_id = ResolveWireRoomIdForLocalRace(race_id);
    online::RaceRoomInfo room{};
    if (!online::GetRaceRoomInfo(room_id, room) &&
        (room_id == race_id || !online::GetRaceRoomInfo(race_id, room))) {
        return 0u;
    }

    const uint32_t flare_sub = flares_arr + slot * 0x120u + 0x04u;
    if (!game::safe_mem::CanAccess(flare_sub + 0x64u, 8u)) return 0u;

    const uint32_t green_ptr = game::safe_mem::Read32(kFlareGreenPresetPtrAddr, 0u);
    auto& saved = t_saved_opt_flares[slot];
    if (saved.hookmen_va != hookmen_va || saved.race_id != race_id) {
        saved = SavedOptFlareSmoke{};
        saved.hookmen_va = hookmen_va;
        saved.race_id = race_id;
    }
    const uint32_t cur_idx = game::safe_mem::Read32(flare_sub + 0x68u, 0u);
    const uint32_t cur_ptr = game::safe_mem::Read32(flare_sub + 0x64u, 0u);
    if (!saved.is_green) {
        saved.orig_idx = (cur_idx != kFlareGreenPresetIdx) ? cur_idx : kFlareFillerOptPresetIdx;
        saved.orig_ptr = (cur_ptr != green_ptr) ? cur_ptr : game::safe_mem::Read32(0x00533E70u, 0u);
        saved.is_green = true;
    }
    if (cur_idx != kFlareGreenPresetIdx) {
        kernel::W32(flare_sub + 0x68u, kFlareGreenPresetIdx);
    }
    if (green_ptr != 0u && cur_ptr != green_ptr) {
        kernel::W32(flare_sub + 0x64u, green_ptr);
    }
    return green_ptr;
}

void SyncOptionalRaceFlareColorsOnly(uint32_t hookmen_va) {
    if (!hookmen_va || !game::safe_mem::CanAccess(hookmen_va + 0x1320u, 4u)) return;
    const bool online_cruise_ready =
        game::Opt().online_mode &&
        game::cheats::g_online_cruise_active.load(std::memory_order_relaxed) &&
        !online::IsInOnlineRaceSession() &&
        online::IsConnected();
    if (!online_cruise_ready) {
        RestoreAllGreenOptFlares(hookmen_va);
        return;
    }
    const uint32_t flare_count = std::min<uint32_t>(game::safe_mem::Read32(hookmen_va + 0x24u, 0u), 16u);
    const uint32_t flares_arr = game::safe_mem::Read32(hookmen_va + 0x28u, 0u);
    const uint32_t green_ptr = game::safe_mem::Read32(kFlareGreenPresetPtrAddr, 0u);
    if (!flares_arr || flare_count == 0u) return;

    for (uint32_t slot = 0u; slot < flare_count; ++slot) {
        const uint16_t race_id = game::safe_mem::Read16(hookmen_va + 0x1300u + slot * 2u, 0u);
        const uint32_t flare_sub = flares_arr + slot * 0x120u + 0x04u;
        if (!game::safe_mem::CanAccess(flare_sub + 0x64u, 8u)) continue;

        auto& saved = t_saved_opt_flares[slot];
        if (saved.hookmen_va != hookmen_va || saved.race_id != race_id) {
            saved = SavedOptFlareSmoke{};
            saved.hookmen_va = hookmen_va;
            saved.race_id = race_id;
        }

        online::RaceRoomInfo room{};
        const bool is_red_opt = (race_id != 0u && IsRedCircleOptionalFlareSlot(hookmen_va, slot, race_id));
        const uint16_t room_id = is_red_opt ? ResolveWireRoomIdForLocalRace(race_id) : 0u;
        const bool has_room =
            is_red_opt &&
            (online::GetRaceRoomInfo(room_id, room) ||
             (room_id != race_id && online::GetRaceRoomInfo(race_id, room)));
        if (has_room) {
            const uint32_t cur_idx = game::safe_mem::Read32(flare_sub + 0x68u, 0u);
            const uint32_t cur_ptr = game::safe_mem::Read32(flare_sub + 0x64u, 0u);
            if (!saved.is_green) {
                saved.orig_idx = (cur_idx != kFlareGreenPresetIdx) ? cur_idx : kFlareFillerOptPresetIdx;
                saved.orig_ptr = (cur_ptr != green_ptr) ? cur_ptr : game::safe_mem::Read32(0x00533E70u, 0u);
                saved.is_green = true;
            }
            // Index 9 turns the minimap/city map circle GREEN (sub_000C2040); green_ptr turns 3D flare & smoke GREEN.
            if (cur_idx != kFlareGreenPresetIdx) {
                kernel::W32(flare_sub + 0x68u, kFlareGreenPresetIdx);
            }
            if (green_ptr != 0u && cur_ptr != green_ptr) {
                kernel::W32(flare_sub + 0x64u, green_ptr);
            }
        } else if (saved.is_green) {
            kernel::W32(flare_sub + 0x68u, saved.orig_idx);
            kernel::W32(flare_sub + 0x64u, saved.orig_ptr);
            saved.is_green = false;
        }
    }
}

void SyncOptionalRaceFlaresAndLaunch(X86Context& ctx, uint8_t* base, uint32_t hookmen_va) {
    (void)ctx;
    (void)base;
    const bool online_cruise_ready =
        game::Opt().online_mode &&
        game::cheats::g_online_cruise_active.load(std::memory_order_relaxed) &&
        !online::IsInOnlineRaceSession() &&
        online::IsConnected();

    if (!online_cruise_ready) {
        RestoreAllGreenOptFlares(hookmen_va);
        t_opt_flash_was_down = false;
        t_opt_flash_require_release = false;
        t_opt_hold_race_id = 0u;
        t_opt_hold_start_ms = 0ull;
        t_opt_hold_progress = 0.0f;
        t_pending_launch_race_id = 0u;
        t_pending_launch_expire_ms = 0ull;
        t_pending_launch_members.clear();
        t_opt_joined_origin_valid = false;
        t_opt_joined_at_ms = 0ull;
        return;
    }

    const uint64_t now_ms = game::cheats::SteadyNowMs();

    // Poll simultaneous multi-player race start broadcast from server/host.
    // Do NOT set IsInOnlineRaceSession(true) yet — wait until launch actually fires!
    online::PendingRaceLaunch launch{};
    if (online::ConsumePendingRaceLaunch(launch) && launch.race_id != 0u) {
        t_pending_launch_race_id = launch.race_id;
        t_pending_launch_host_id = launch.host_id;
        t_pending_launch_arcade = launch.arcade_mode;
        t_pending_launch_disable_specials = launch.disable_all_specials;
        t_pending_launch_city = launch.city;
        t_pending_launch_loc_idx = launch.loc_idx;
        t_pending_launch_expire_ms = now_ms + 8000ull;
        t_pending_launch_members = std::move(launch.member_ids);
        t_opt_hold_race_id = 0u;
        t_opt_hold_start_ms = 0ull;
        t_opt_hold_progress = 0.0f;
    }
    if (t_pending_launch_race_id != 0u && now_ms > t_pending_launch_expire_ms) {
        t_pending_launch_race_id = 0u;
        t_pending_launch_expire_ms = 0ull;
        t_pending_launch_members.clear();
        online::SetOnlineRaceSession(false, 0u, {});
    }

    // Track live headlight release cleanly across frames
    bool headlights_held_now = false;
    const uint32_t car_mgr = game::safe_mem::Read32(0x00558814u, 0u);
    const uint32_t player_car = car_mgr ? game::safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    const uint32_t veh_p14 = player_car ? game::safe_mem::Read32(player_car + 0x14u, 0u) : 0u;
    const uint32_t veh_model = veh_p14 ? game::safe_mem::Read32(veh_p14 + 0x0Cu, 0u) : 0u;
    if (veh_model && game::safe_mem::CanAccess(veh_model + 0x132u, 1u)) {
        headlights_held_now = (game::safe_mem::Read8(veh_model + 0x132u, 0u) != 0u);
    }
    if (!headlights_held_now) {
        t_opt_flash_was_down = false;
        t_opt_flash_require_release = false;
        t_opt_hold_race_id = 0u;
        t_opt_hold_start_ms = 0ull;
        t_opt_hold_progress = 0.0f;
    }

    // Auto-leave joined optional race room if the player drives far (>75m) away from the flare (after 2.5s grace period)
    const uint16_t joined_race_id = online::GetLocalJoinedRaceId();
    if (joined_race_id != 0u && t_pending_launch_race_id == 0u &&
        game::cheats::g_local_car_valid.load(std::memory_order_relaxed) &&
        (t_opt_joined_at_ms == 0ull || now_ms >= t_opt_joined_at_ms + 2500ull)) {
        float ref_x = 0.0f;
        float ref_z = 0.0f;
        bool has_ref = false;
        auto pit = t_opt_flare_pos_cache.find(joined_race_id);
        if (pit != t_opt_flare_pos_cache.end() && pit->second.valid) {
            ref_x = pit->second.x;
            ref_z = pit->second.z;
            has_ref = true;
        } else if (t_opt_joined_origin_valid) {
            ref_x = t_opt_joined_origin_x;
            ref_z = t_opt_joined_origin_z;
            has_ref = true;
        }
        if (has_ref) {
            const float dx = game::cheats::g_local_car_x.load(std::memory_order_relaxed) - ref_x;
            const float dz = game::cheats::g_local_car_z.load(std::memory_order_relaxed) - ref_z;
            if ((dx * dx + dz * dz) > (75.0f * 75.0f)) {
                online::RaceRoomLeave();
                t_opt_hold_race_id = 0u;
                t_opt_hold_start_ms = 0ull;
                t_opt_hold_progress = 0.0f;
                t_opt_joined_origin_valid = false;
                t_opt_joined_at_ms = 0ull;
                online::PushLocalSystemChat("Left race room (drove away)");
            }
        }
    }

    // Sync red -> green native smoke & map circles on every optional race flare with an active multiplayer room
    SyncOptionalRaceFlareColorsOnly(hookmen_va);
}
}  // namespace

namespace game::cheats {
void ResetOptionalRaceRoomUiState(X86Context& ctx, uint8_t* base) {
    if (t_opt_race_ui_scratch_va != 0u) {
        GuestFree(ctx, base, t_opt_race_ui_scratch_va);
        t_opt_race_ui_scratch_va = 0u;
    }
    for (auto& s : t_saved_opt_flares) s = SavedOptFlareSmoke{};
    t_opt_flare_pos_cache.clear();
    t_opt_flash_was_down = false;
    t_opt_flash_require_release = false;
    t_opt_hold_race_id = 0u;
    t_opt_hold_start_ms = 0ull;
    t_opt_hold_progress = 0.0f;
    t_pending_launch_race_id = 0u;
    t_pending_launch_expire_ms = 0ull;
    t_pending_launch_members.clear();
    t_opt_joined_origin_valid = false;
    t_opt_joined_at_ms = 0ull;
    t_opt_race_arcade_trigger_va = 0u;
    t_opt_race_arcade_lines = 0u;
    if (!online::IsInOnlineRaceSession() && online::GetLocalJoinedRaceId() != 0u) {
        online::RaceRoomLeave();
    }
}

uint32_t FindLiveHud2dFont() {
    uint32_t node = game::safe_mem::Read32(0x00507E3Cu, 0u);
    uint32_t fallback = 0u;
    for (int i = 0; i < 48 && node != 0u; ++i) {
        if (!game::safe_mem::CanAccess(node, 0x178u)) break;
        const bool is_2d = (game::safe_mem::Read8(node + 0x60u, 0u) != 0u);
        const bool has_pages = (game::safe_mem::Read16(node + 0x04u, 0u) > 0u);
        if (is_2d && has_pages) {
            if (node == t_hud_2d_font_va) return node;
            if (fallback == 0u) fallback = node;
        }
        node = game::safe_mem::Read32(node + 0x174u, 0u);
    }
    t_hud_2d_font_va = fallback;
    return fallback;
}

bool IsGamepadQuickChatOpen() {
    return g_pad_qc_bank.load(std::memory_order_relaxed) != 0;
}

bool IsGamepadQuickChatEligible() {
    const auto& tel = game::Telemetry();
    const bool gameplay =
        static_cast<game::UiContext>(tel.ui_context.load(std::memory_order_relaxed)) == game::UiContext::Gameplay;
    return game::Opt().online_mode && online::IsConnected() && gameplay &&
           (g_online_cruise_active.load(std::memory_order_relaxed) || online::IsInOnlineRaceSession()) &&
           !tel.in_city_map.load(std::memory_order_relaxed) &&
           !tel.in_game_pause.load(std::memory_order_relaxed) &&
           !tel.in_save_screen.load(std::memory_order_relaxed) &&
           !tel.hydraulics_active.load(std::memory_order_relaxed);
}

void ProcessGamepadQuickChat(input::Pad& pad) {
    static bool s_returned_to_center = false;
    static bool s_moved_off_open_dir = false;
    static int s_open_dir = -1;
    static uint64_t s_opened_ms = 0ull;
    static uint64_t s_last_activity_ms = 0ull;

    const auto& tel = game::Telemetry();
    const bool gameplay =
        static_cast<game::UiContext>(tel.ui_context.load(std::memory_order_relaxed)) == game::UiContext::Gameplay;
    const bool eligible =
        game::Opt().online_mode && online::IsConnected() && gameplay &&
        (g_online_cruise_active.load(std::memory_order_relaxed) || online::IsInOnlineRaceSession()) &&
        !tel.in_city_map.load(std::memory_order_relaxed) &&
        !tel.in_game_pause.load(std::memory_order_relaxed) &&
        !tel.in_save_screen.load(std::memory_order_relaxed) &&
        !tel.hydraulics_active.load(std::memory_order_relaxed);
    if (!eligible) {
        g_pad_qc_bank.store(0, std::memory_order_release);
        g_pad_qc_sel.store(-1, std::memory_order_release);
        s_returned_to_center = false;
        s_moved_off_open_dir = false;
        s_open_dir = -1;
        s_opened_ms = 0ull;
        return;
    }

    const uint64_t now = SteadyNowMs();
    const int rx = static_cast<int>(pad.rx);
    const int ry = static_cast<int>(pad.ry);
    const int mag_sq = rx * rx + ry * ry;
    constexpr int kTriggerThresh = 20000;
    constexpr int kSelectMinSq = 11000 * 11000;
    constexpr int kReleaseMaxSq = 7200 * 7200;
    constexpr uint64_t kOpenGraceMs = 350ull;
    constexpr uint64_t kIdleAutoCloseMs = 4000ull;

    int bank = g_pad_qc_bank.load(std::memory_order_relaxed);
    if (bank == 0) {
        // Trigger Bank 1 (Chats 1-4) on Right Stick UP; Bank 2 (Chats 5-8) on Right Stick DOWN.
        // 350 ms open-grace window prevents instant auto-select when flicking RS to open.
        if (ry > kTriggerThresh && ry * 10 > std::abs(rx) * 14) {
            g_pad_qc_bank.store(1, std::memory_order_release);
            g_pad_qc_sel.store(-1, std::memory_order_release);
            s_open_dir = 0;
            s_returned_to_center = false;
            s_moved_off_open_dir = false;
            s_opened_ms = now;
            s_last_activity_ms = now;
            pad.rx = 0;
            pad.ry = 0;
        } else if (ry < -kTriggerThresh && (-ry) * 10 > std::abs(rx) * 14) {
            g_pad_qc_bank.store(2, std::memory_order_release);
            g_pad_qc_sel.store(-1, std::memory_order_release);
            s_open_dir = 2;
            s_returned_to_center = false;
            s_moved_off_open_dir = false;
            s_opened_ms = now;
            s_last_activity_ms = now;
            pad.rx = 0;
            pad.ry = 0;
        }
        return;
    }

    // While open (no B cancel intercept):
    // - During the first 350 ms after opening, releasing RS does NOT auto-select — it leaves the
    //   menu open so the player can move RS to choose a Quick Chat.
    // - Once >= 350 ms has elapsed (or after returning to center and moving RS again to pick),
    //   releasing RS back to center sends the highlighted Quick Chat immediately.
    const bool grace_elapsed = (now >= s_opened_ms + kOpenGraceMs);
    if (mag_sq >= kSelectMinSq) {
        int dir = 0;
        if (std::abs(ry) >= std::abs(rx)) {
            dir = (ry >= 0) ? 0 : 2;  // 0=Up, 2=Down
        } else {
            dir = (rx >= 0) ? 1 : 3;  // 1=Right, 3=Left
        }
        s_last_activity_ms = now;
        if (!s_returned_to_center && dir != s_open_dir) {
            s_moved_off_open_dir = true;
        }
        if (s_returned_to_center || s_moved_off_open_dir || grace_elapsed) {
            g_pad_qc_sel.store(dir, std::memory_order_release);
        } else {
            g_pad_qc_sel.store(-1, std::memory_order_release);
        }
    } else if (mag_sq <= kReleaseMaxSq) {
        const int sel = g_pad_qc_sel.load(std::memory_order_relaxed);
        if (sel >= 0 && sel < 4 && (s_returned_to_center || grace_elapsed)) {
            online::SendQuickChat((bank - 1) * 4 + sel);
            g_pad_qc_bank.store(0, std::memory_order_release);
            g_pad_qc_sel.store(-1, std::memory_order_release);
            s_returned_to_center = false;
            s_moved_off_open_dir = false;
            s_open_dir = -1;
            s_opened_ms = 0ull;
        } else {
            if (!s_returned_to_center) {
                s_returned_to_center = true;
                s_last_activity_ms = now;
            }
            g_pad_qc_sel.store(-1, std::memory_order_release);
            if (now >= s_last_activity_ms + kIdleAutoCloseMs) {
                g_pad_qc_bank.store(0, std::memory_order_release);
                s_returned_to_center = false;
                s_moved_off_open_dir = false;
                s_open_dir = -1;
                s_opened_ms = 0ull;
            }
        }
    }

    // Suppress camera look while Quick Chat radial is open so rotating RS doesn't spin the camera.
    pad.rx = 0;
    pad.ry = 0;
}

void DrawNativeHudQuickChat(X86Context& ctx, uint8_t* base) {
    if (t_in_native_chat_draw) return;
    const auto& tel = game::Telemetry();
    if (static_cast<game::UiContext>(tel.ui_context.load(std::memory_order_relaxed)) != game::UiContext::Gameplay) {
        return;
    }
    if (tel.in_city_map.load(std::memory_order_relaxed) ||
        tel.in_game_pause.load(std::memory_order_relaxed) ||
        tel.in_save_screen.load(std::memory_order_relaxed)) {
        return;
    }

    const uint64_t now_ms = SteadyNowMs();
    game::mods::world::NativeBannerState mod_banner;
    const bool has_mod_banner = game::mods::world::GetActiveNativeBanner(now_ms, mod_banner);
    const bool online_ok = game::Opt().online_mode && online::IsConnected();

    const int pad_bank = online_ok ? g_pad_qc_bank.load(std::memory_order_acquire) : 0;
    const int pad_sel = online_ok ? g_pad_qc_sel.load(std::memory_order_acquire) : -1;

    const uint32_t race_timer = game::safe_mem::Read32(0x00557EECu, 0u);
    const uint32_t race_state = race_timer ? game::safe_mem::Read32(race_timer + 0x04u, 0u) : 0u;
    const bool preview_wait = online_ok && (race_state == 0x04u) && online::IsInOnlineRaceSession() &&
                              online::IsOnlineRacePreviewBarrierWaiting();

    std::vector<online::ChatMessage> msgs;
    if (online_ok) {
        online::CollectRecentChatMessages(msgs, 9000ull);
    }
    if (msgs.empty() && pad_bank == 0 && !preview_wait && !has_mod_banner) return;

    const uint32_t font_va = FindLiveHud2dFont();
    if (!font_va) return;

    const uint32_t scratch = EnsureOptRaceUiScratch(ctx, base);
    if (!scratch || !game::safe_mem::CanAccess(font_va + 0x60u, 4u)) return;

    const SavedGuestRegs saved = SavedGuestRegs::Save(ctx);
    const uint32_t call_esp = (saved.esp - 128u) & ~0xFu;
    if (call_esp < 0x10000u || !game::safe_mem::CanAccess(call_esp - 0x1000u, 0x1080u)) {
        return;
    }

    // Ensure MC3's 2D HUD ortho viewport & render state is active (same setup as hudHud::Draw).
    ctx.esp = call_esp;
    X86_PUSH32(0u);
    sub_002D3FD0(ctx, base);

    const size_t start_i = (msgs.size() > 5u) ? (msgs.size() - 5u) : 0u;

    const uint32_t style_va = scratch + kNativeChatStyleOff;
    const uint32_t shadow_va = scratch + kNativeChatShadowOff;
    const uint32_t text_va = scratch + kNativeChatTextOff;
    auto init_style = [&](uint32_t va, uint32_t align_flags, uint32_t box_w) {
        std::memset(base + va, 0, 0x40u);
        kernel::W32(va + 0x00u, align_flags);
        kernel::W32(va + 0x10u, 48u);
        kernel::W32(va + 0x18u, box_w);
        kernel::W16(va + 0x1Cu, 0u);
        kernel::W32(va + 0x20u, 0x7FFFFFFFu);
        kernel::W32(va + 0x30u, FloatToBits(1.0f));
        kernel::W32(va + 0x34u, FloatToBits(1.0f));
    };
    init_style(style_va, 0x04u, 300u);
    init_style(shadow_va, 0x04u, 300u);

    auto draw_hud_line = [&](float x, float y, float scale, uint32_t argb, const std::string& str) {
        const uint32_t a_byte = (argb >> 24) & 0xFFu;
        const uint32_t shadow_a = (a_byte * 215u) / 255u;
        const uint32_t sc_bits = FloatToBits(scale);
        WriteGuestUtf16Ascii(text_va, 80u, str);

        kernel::W32(shadow_va + 0x04u, 0u);
        kernel::W32(shadow_va + 0x08u, 0u);
        kernel::W32(shadow_va + 0x38u, shadow_a << 24);
        ctx.esp = call_esp;
        X86_PUSH32(0u);
        X86_PUSH32(0u);
        X86_PUSH32(shadow_va);
        X86_PUSH32(sc_bits);
        X86_PUSH32(sc_bits);
        X86_PUSH32(text_va);
        X86_PUSH32(FloatToBits(y + 0.9f));
        X86_PUSH32(FloatToBits(x + 0.9f));
        ctx.ecx = font_va;
        X86_PUSH32(0u);
        __imp__sub_000EAE40(ctx, base);

        kernel::W32(style_va + 0x04u, 0u);
        kernel::W32(style_va + 0x08u, 0u);
        kernel::W32(style_va + 0x38u, argb);
        ctx.esp = call_esp;
        X86_PUSH32(0u);
        X86_PUSH32(0u);
        X86_PUSH32(style_va);
        X86_PUSH32(sc_bits);
        X86_PUSH32(sc_bits);
        X86_PUSH32(text_va);
        X86_PUSH32(FloatToBits(y));
        X86_PUSH32(FloatToBits(x));
        ctx.ecx = font_va;
        X86_PUSH32(0u);
        __imp__sub_000EAE40(ctx, base);
    };

    // Top-right HUD placement (640x480 virtual HUD coords: base_x=318 + width=300 => right edge at 618).
    const bool in_race_hud = online::IsInOnlineRaceSession() || race_state == 2u || race_state == 4u;
    const float base_x = 318.0f;
    float cur_y = in_race_hud ? 64.0f : 26.0f;

    t_in_native_chat_draw = true;
    if (has_mod_banner) {
        const uint64_t elapsed = (now_ms >= mod_banner.start_ms) ? (now_ms - mod_banner.start_ms) : 0ull;
        const uint64_t rem = (mod_banner.duration_ms > elapsed) ? (mod_banner.duration_ms - elapsed) : 0ull;
        float alpha = 1.0f;
        if (elapsed < 160ull) {
            alpha = static_cast<float>(elapsed) / 160.0f;
        } else if (rem < 750ull) {
            alpha = static_cast<float>(rem) / 750.0f;
        }
        const uint32_t ta = static_cast<uint32_t>(std::clamp(static_cast<int>(alpha * ((mod_banner.title_argb >> 24) & 0xFFu)), 0, 255));
        const uint32_t sa = static_cast<uint32_t>(std::clamp(static_cast<int>(alpha * ((mod_banner.sub_argb >> 24) & 0xFFu)), 0, 255));
        if (ta >= 8u) {
            init_style(style_va, 0x02u, 440u);
            init_style(shadow_va, 0x02u, 440u);
            draw_hud_line(100.0f, 152.0f, 0.88f, (ta << 24) | (mod_banner.title_argb & 0x00FFFFFFu),
                          mod_banner.title.size() > 64u ? mod_banner.title.substr(0u, 64u) : mod_banner.title);
            if (!mod_banner.subtitle.empty() && sa >= 8u) {
                draw_hud_line(100.0f, 182.0f, 0.56f, (sa << 24) | (mod_banner.sub_argb & 0x00FFFFFFu),
                              mod_banner.subtitle.size() > 72u ? mod_banner.subtitle.substr(0u, 72u) : mod_banner.subtitle);
            }
            init_style(style_va, 0x04u, 300u);
            init_style(shadow_va, 0x04u, 300u);
        }
    }
    if (preview_wait) {
        size_t ready_cnt = 1u;
        size_t total_cnt = 2u;
        online::GetOnlineRacePreviewReadyCounts(ready_cnt, total_cnt);
        if (ready_cnt < 1u) ready_cnt = 1u;
        if (total_cnt < ready_cnt) total_cnt = ready_cnt;
        char wbuf[64]{};
        std::snprintf(wbuf, sizeof(wbuf), "Waiting for players (%zu/%zu)", ready_cnt, total_cnt);
        init_style(style_va, 0x02u, 440u);  // Centered across x=100..540 (midpoint x=320)
        init_style(shadow_va, 0x02u, 440u);
        draw_hud_line(100.0f, 206.0f, 0.78f, 0xFFFFFFFFu, wbuf);
        init_style(style_va, 0x04u, 300u);  // Restore top-right chat alignment
        init_style(shadow_va, 0x04u, 300u);
    }
    for (size_t i = start_i; i < msgs.size(); ++i) {
        const auto& m = msgs[i];
        const uint64_t age_ms = (now_ms >= m.timestamp_ms) ? (now_ms - m.timestamp_ms) : 0ull;
        if (age_ms >= 9000ull) continue;
        float alpha_f = 1.0f;
        if (age_ms > 7200ull) {
            alpha_f = std::clamp(1.0f - static_cast<float>(age_ms - 7200ull) / 1800.0f, 0.0f, 1.0f);
        }
        const uint32_t a_byte = static_cast<uint32_t>(std::clamp(static_cast<int>(alpha_f * 255.0f), 0, 255));
        if (a_byte < 8u) continue;

        std::string line = m.is_system ? m.text : (m.sender + ": " + m.text);
        if (line.size() > 64u) line.resize(64u);
        const uint32_t rgb = m.is_system ? 0x0080FF98u : 0x00FFFFFFu;
        draw_hud_line(base_x, cur_y, 0.43f, (a_byte << 24) | rgb, line);
        cur_y += 9.0f;
    }

    // Native Gamepad Right-Stick Quick Chat 4-way selector (100% native MC3 font, zero Android overlay).
    if (pad_bank == 1 || pad_bank == 2) {
        const int base_idx = (pad_bank - 1) * 4;
        const char* t_up = online::QuickChatPresetText(base_idx + 0);
        const char* t_rt = online::QuickChatPresetText(base_idx + 1);
        const char* t_dn = online::QuickChatPresetText(base_idx + 2);
        const char* t_lt = online::QuickChatPresetText(base_idx + 3);

        // Centered 4-way cross layout in lower-center HUD safe zone (640x480 virtual coords)
        init_style(style_va, 0x02u, 220u);  // Centered within 220px box
        init_style(shadow_va, 0x02u, 220u);

        const float cx_box = 210.0f;  // center at x = 320
        const float cy = 304.0f;
        const uint32_t col_hi = 0xFF80FF98u;
        const uint32_t col_dim = 0xD4DCE4EEu;
        const uint32_t col_hdr = 0xFFFFD048u;

        draw_hud_line(cx_box, cy - 42.0f, 0.42f, col_hdr,
                      pad_bank == 1 ? "QUICK CHAT 1/2" : "QUICK CHAT 2/2");

        auto fmt = [](const char* s, bool hi) -> std::string {
            return hi ? (std::string("> ") + s + " <") : std::string(s);
        };
        draw_hud_line(cx_box, cy - 22.0f, pad_sel == 0 ? 0.50f : 0.44f, pad_sel == 0 ? col_hi : col_dim,
                      fmt(t_up, pad_sel == 0));
        draw_hud_line(cx_box, cy + 20.0f, pad_sel == 2 ? 0.50f : 0.44f, pad_sel == 2 ? col_hi : col_dim,
                      fmt(t_dn, pad_sel == 2));

        // Left choice (right-aligned to left of center) & Right choice (left-aligned to right of center)
        init_style(style_va, 0x04u, 180u);
        init_style(shadow_va, 0x04u, 180u);
        draw_hud_line(115.0f, cy - 1.0f, pad_sel == 3 ? 0.50f : 0.44f, pad_sel == 3 ? col_hi : col_dim,
                      fmt(t_lt, pad_sel == 3));

        init_style(style_va, 0x00u, 180u);
        init_style(shadow_va, 0x00u, 180u);
        draw_hud_line(345.0f, cy - 1.0f, pad_sel == 1 ? 0.50f : 0.44f, pad_sel == 1 ? col_hi : col_dim,
                      fmt(t_rt, pad_sel == 1));

        init_style(style_va, 0x02u, 260u);
        init_style(shadow_va, 0x02u, 260u);
        draw_hud_line(190.0f, cy + 40.0f, 0.34f, 0xB8A8B4C4u, "ROTATE RS · RELEASE TO SEND");
    }
    t_in_native_chat_draw = false;
    saved.Restore(ctx);
}
}  // namespace game::cheats

// Temporarily appends any hosted online optional race (that is missing from this player's career save)
// to [career_mgr + 0xA5C..+0xA64] via a clean shadow buffer ONLY for the duration of map/flare/launch ticks,
// guaranteeing every player in the city sees the green map circle + green 3D smoke flare and can join/race
// regardless of career progression — without ever mutating their real save data!
struct ScopedOnlineHostedCareerEntries {
    uint32_t career_mgr = 0u;
    uint32_t orig_begin = 0u;
    uint32_t orig_end = 0u;
    uint32_t orig_cap = 0u;
    bool active = false;

    ScopedOnlineHostedCareerEntries(X86Context& ctx, uint8_t* base, bool include_active_session = false) {
        if (!game::Opt().online_mode || !online::IsConnected()) {
            return;
        }
        if (!include_active_session &&
            (!game::cheats::g_online_cruise_active.load(std::memory_order_relaxed) ||
             online::IsInOnlineRaceSession())) {
            return;
        }
        std::vector<online::ActiveRaceRoomMeta> metas;
        if (!include_active_session) {
            online::CollectActiveRaceRoomMetas(metas);
        }

        const uint32_t city_ptr = game::safe_mem::Read32(0x0053F2E0u, 0u);
        const int32_t cur_city = city_ptr ? static_cast<int32_t>(game::safe_mem::Read32(city_ptr, 0xFFFFFFFFu)) : -1;

        auto push_meta_unique = [&](uint16_t rid, int8_t city, int16_t loc) {
            if (rid == 0u || city < 0 || city >= 8 || loc < 0) return;
            for (const auto& m : metas) {
                if (m.race_id == rid || (m.city == city && m.loc_idx == loc)) return;
            }
            metas.push_back(online::ActiveRaceRoomMeta{rid, city, loc});
        };

        // Also inject a pending RACE_START/RL_START target race (since g_race_lobbies was already erased on start)
        // so guests who don't have that red circle on their career save still launch cleanly via sub_00277990!
        if (t_pending_launch_race_id != 0u) {
            const int8_t pc = (t_pending_launch_city >= 0 && t_pending_launch_city < 8)
                                  ? t_pending_launch_city
                                  : static_cast<int8_t>(cur_city);
            const int16_t pl = (t_pending_launch_loc_idx >= 0) ? t_pending_launch_loc_idx : 0;
            push_meta_unique(t_pending_launch_race_id, pc, pl);
        }
        // During sub_00277AE0 (track loader), also inject the active online race session's (race_id, city, loc_idx)
        // so guests loading a synthetic hosted race ALWAYS resolve the exact (city, loc_idx) track!
        if (include_active_session) {
            uint16_t active_rid = 0u;
            int8_t active_city = -1;
            int16_t active_loc = -1;
            if (online::GetActiveOnlineRaceMeta(active_rid, active_city, active_loc)) {
                push_meta_unique(active_rid, active_city, active_loc);
            }
        }
        if (metas.empty()) return;

        const uint32_t prof_mgr = game::safe_mem::Read32(0x00557F0Cu, 0u);
        const uint32_t cmgr = prof_mgr ? game::safe_mem::Read32(prof_mgr + 0x0Cu, 0u) : 0u;
        if (!cmgr || !game::safe_mem::CanAccess(cmgr + 0xA5Cu, 12u)) return;

        const uint32_t arr_begin = game::safe_mem::Read32(cmgr + 0xA5Cu, 0u);
        const uint32_t arr_end = game::safe_mem::Read32(cmgr + 0xA60u, 0u);
        const uint32_t arr_cap = game::safe_mem::Read32(cmgr + 0xA64u, 0u);
        const uint32_t existing_cnt =
            (arr_begin != 0u && arr_end >= arr_begin && (arr_end - arr_begin) <= kCareerRaceEntryBytes * 100u)
                ? ((arr_end - arr_begin) / kCareerRaceEntryBytes)
                : 0u;

        // Determine which hosted rooms for cur_city are missing from this player's career list.
        // Match by exact (city, loc_idx) when browsing in cruise so a different track with a colliding local race_id
        // NEVER suppresses the host's real track flare! When loading via sub_00277AE0, match by exact race_id.
        std::vector<online::ActiveRaceRoomMeta> missing;
        uint32_t template_entry_va = 0u;
        for (uint32_t i = 0u; i < existing_cnt; ++i) {
            const uint32_t eva = arr_begin + i * kCareerRaceEntryBytes;
            if (!game::safe_mem::CanAccess(eva, kCareerRaceEntryBytes)) break;
            if (template_entry_va == 0u) {
                const int8_t st = static_cast<int8_t>(game::safe_mem::Read8(eva + 0x09u, 0xFFu));
                const int8_t cl = static_cast<int8_t>(game::safe_mem::Read8(eva + 0x0Au, 0xFFu));
                if (st < 0 && cl < 0) template_entry_va = eva;
            }
        }
        for (const auto& m : metas) {
            if (m.race_id == 0u || m.loc_idx < 0) continue;
            if (!include_active_session && (cur_city < 0 || cur_city >= 8 || m.city != cur_city)) continue;
            bool found = false;
            for (uint32_t i = 0u; i < existing_cnt; ++i) {
                const uint32_t eva = arr_begin + i * kCareerRaceEntryBytes;
                if (!game::safe_mem::CanAccess(eva + 0x0Cu, 1u)) break;
                const uint16_t erid = game::safe_mem::Read16(eva + 0x04u, 0u);
                const int16_t eloc = static_cast<int16_t>(game::safe_mem::Read16(eva + 0x06u, 0xFFFFu));
                const int8_t ec = static_cast<int8_t>(game::safe_mem::Read8(eva + 0x08u, 0xFFu));
                const int8_t st = static_cast<int8_t>(game::safe_mem::Read8(eva + 0x09u, 0xFFu));
                const int8_t cl = static_cast<int8_t>(game::safe_mem::Read8(eva + 0x0Au, 0xFFu));
                if (include_active_session) {
                    if (erid == m.race_id && ec == m.city && eloc == m.loc_idx) {
                        found = true;
                        break;
                    }
                } else {
                    if (ec == m.city && eloc == m.loc_idx && st < 0 && cl < 0) {
                        found = true;
                        break;
                    }
                }
            }
            if (!found) missing.push_back(m);
        }
        if (missing.empty()) return;

        const uint32_t total_cnt = existing_cnt + static_cast<uint32_t>(missing.size());
        if (total_cnt > kHostedCareerShadowMax) return;

        constexpr uint32_t kShadowBytes = kHostedCareerShadowMax * kCareerRaceEntryBytes;
        if (t_hosted_career_shadow_va == 0u ||
            !game::safe_mem::CanAccess(t_hosted_career_shadow_va, kShadowBytes)) {
            t_hosted_career_shadow_va = game::cheats::GuestMalloc(ctx, base, kShadowBytes);
        }
        if (t_hosted_career_shadow_va == 0u ||
            !game::safe_mem::CanAccess(t_hosted_career_shadow_va, kShadowBytes)) {
            return;
        }

        if (existing_cnt > 0u && game::safe_mem::CanAccess(arr_begin, existing_cnt * kCareerRaceEntryBytes)) {
            std::memcpy(base + t_hosted_career_shadow_va, base + arr_begin, existing_cnt * kCareerRaceEntryBytes);
        }
        for (size_t k = 0; k < missing.size(); ++k) {
            const uint32_t dst_va = t_hosted_career_shadow_va + (existing_cnt + static_cast<uint32_t>(k)) * kCareerRaceEntryBytes;
            if (template_entry_va != 0u && game::safe_mem::CanAccess(template_entry_va, kCareerRaceEntryBytes)) {
                std::memcpy(base + dst_va, base + template_entry_va, kCareerRaceEntryBytes);
            } else {
                std::memset(base + dst_va, 0, kCareerRaceEntryBytes);
            }
            kernel::W16(dst_va + 0x04u, missing[k].race_id);
            kernel::W16(dst_va + 0x06u, static_cast<uint16_t>(missing[k].loc_idx));
            base[dst_va + 0x08u] = static_cast<uint8_t>(missing[k].city);
            base[dst_va + 0x09u] = 0xFFu;  // story_id = -1 (red-circle optional race)
            base[dst_va + 0x0Au] = 0xFFu;  // club_id = -1
            kernel::W16(dst_va + 0x1Eu, 0u);  // tournament_id = 0 (required by sub_0027D170 for flare text!)
        }

        career_mgr = cmgr;
        orig_begin = arr_begin;
        orig_end = arr_end;
        orig_cap = arr_cap;
        kernel::W32(cmgr + 0xA5Cu, t_hosted_career_shadow_va);
        kernel::W32(cmgr + 0xA60u, t_hosted_career_shadow_va + total_cnt * kCareerRaceEntryBytes);
        kernel::W32(cmgr + 0xA64u, t_hosted_career_shadow_va + kShadowBytes);
        active = true;
    }

    ~ScopedOnlineHostedCareerEntries() {
        if (active && career_mgr != 0u && game::safe_mem::CanAccess(career_mgr + 0xA5Cu, 12u)) {
            kernel::W32(career_mgr + 0xA5Cu, orig_begin);
            kernel::W32(career_mgr + 0xA60u, orig_end);
            kernel::W32(career_mgr + 0xA64u, orig_cap);
        }
    }
};

// Populate world (x, z) positions of all optional races that currently have an active multiplayer room
// so career HUD minimap & full Pause City Map circle renderers (sub_000C02C0 / sub_000C1080) draw
// green circles instead of red circles.
void CollectActiveRoomMapPositions(X86Context& ctx, uint8_t* base) {
    t_active_room_map_xz.clear();
    const bool online_cruise_ready =
        game::Opt().online_mode &&
        game::cheats::g_online_cruise_active.load(std::memory_order_relaxed) &&
        !online::IsInOnlineRaceSession() &&
        online::IsConnected();
    if (!online_cruise_ready) return;

    std::vector<uint16_t> active_ids;
    online::CollectActiveRaceRoomIds(active_ids);
    if (active_ids.empty()) return;

    // Ensure scratch buffer is ready before sub_000BE9C0 / sub_000BBA40 runs.
    (void)EnsureOptRaceUiScratch(ctx, base);

    auto has_id = [&](uint16_t rid) -> bool {
        for (uint16_t a : active_ids) {
            if (a == rid) return true;
        }
        return false;
    };

    // Source 1: Career race list ([career_mgr + 0xA5C .. +0xA60], stride 0x4C) -> world road table ([0x00557EE4]).
    // Covers EVERY optional race across the entire city (both HUD minimap and full Pause City Map).
    const uint32_t prof_mgr = game::safe_mem::Read32(0x00557F0Cu, 0u);
    const uint32_t career_mgr = prof_mgr ? game::safe_mem::Read32(prof_mgr + 0x0Cu, 0u) : 0u;
    const uint32_t world_tbl = game::safe_mem::Read32(0x00557EE4u, 0u);
    if (career_mgr != 0u && world_tbl != 0u && game::safe_mem::CanAccess(career_mgr + 0xA5Cu, 8u)) {
        const uint32_t arr_begin = game::safe_mem::Read32(career_mgr + 0xA5Cu, 0u);
        const uint32_t arr_end = game::safe_mem::Read32(career_mgr + 0xA60u, 0u);
        if (arr_begin != 0u && arr_end > arr_begin && (arr_end - arr_begin) <= 0x4Cu * 512u) {
            const uint32_t count = (arr_end - arr_begin) / 0x4Cu;
            for (uint32_t i = 0u; i < count; ++i) {
                const uint32_t entry_va = arr_begin + i * 0x4Cu;
                if (!game::safe_mem::CanAccess(entry_va, 0x10u)) break;
                const uint16_t rid = game::safe_mem::Read16(entry_va + 0x04u, 0u);
                const int8_t story_id = static_cast<int8_t>(game::safe_mem::Read8(entry_va + 0x09u, 0xFFu));
                const int8_t club_id = static_cast<int8_t>(game::safe_mem::Read8(entry_va + 0x0Au, 0xFFu));
                if (rid == 0u || story_id >= 0 || club_id >= 0) continue;
                const int8_t city = static_cast<int8_t>(game::safe_mem::Read8(entry_va + 0x08u, 0xFFu));
                const int16_t loc_idx = static_cast<int16_t>(game::safe_mem::Read16(entry_va + 0x06u, 0xFFFFu));
                if (city < 0 || city >= 8 || loc_idx < 0) continue;
                const uint16_t wire_id = MakeWireRaceRoomId(city, loc_idx, rid);
                if (!has_id(wire_id) && !has_id(rid)) continue;
                const uint32_t city_off = static_cast<uint32_t>(city) * 0x50u + 0x20u;
                const uint32_t loc_arr = game::safe_mem::Read32(world_tbl + city_off, 0u);
                if (!loc_arr) continue;
                const uint32_t pos_va = loc_arr + static_cast<uint32_t>(loc_idx) * 0x30u + 0x14u;
                if (!game::safe_mem::CanAccess(pos_va, 12u)) continue;
                const float wx = game::cheats::ReadGuestFloat(pos_va + 0x00u, 0.0f);
                const float wz = game::cheats::ReadGuestFloat(pos_va + 0x08u, 0.0f);
                if (std::isfinite(wx) && std::isfinite(wz)) {
                    t_active_room_map_xz.push_back({wx, wz});
                }
            }
        }
    }

    // Source 2: Live hookmen flare slots as fallback.
    const uint32_t hookmen_wrap = game::safe_mem::Read32(0x00533E24u, 0u);
    const uint32_t hookmen_va = hookmen_wrap ? game::safe_mem::Read32(hookmen_wrap + 0x04u, 0u) : 0u;
    if (hookmen_va != 0u && game::safe_mem::CanAccess(hookmen_va + 0x1320u, 4u)) {
        const uint32_t flare_count = std::min<uint32_t>(game::safe_mem::Read32(hookmen_va + 0x24u, 0u), 16u);
        const uint32_t flares_arr = game::safe_mem::Read32(hookmen_va + 0x28u, 0u);
        if (flares_arr != 0u) {
            for (uint32_t slot = 0u; slot < flare_count; ++slot) {
                const uint16_t rid = game::safe_mem::Read16(hookmen_va + 0x1300u + slot * 2u, 0u);
                const uint16_t wire_id = (rid != 0u) ? ResolveWireRoomIdForLocalRace(rid) : 0u;
                if (rid == 0u || (!has_id(wire_id) && !has_id(rid)) || !IsRedCircleOptionalFlareSlot(hookmen_va, slot, rid)) continue;
                const uint32_t pos_va = flares_arr + slot * 0x120u + 0xFCu;
                if (!game::safe_mem::CanAccess(pos_va, 12u)) continue;
                const float wx = game::cheats::ReadGuestFloat(pos_va + 0x00u, 0.0f);
                const float wz = game::cheats::ReadGuestFloat(pos_va + 0x08u, 0.0f);
                if (std::isfinite(wx) && std::isfinite(wz)) {
                    t_active_room_map_xz.push_back({wx, wz});
                }
            }
        }
    }
}

bool MaybeOverrideCareerMapCircleGreen(X86Context& ctx, uint32_t world_mat_stack_off, uint32_t* out_orig_rgba_va) {
    if (!t_in_career_opt_map_draw || t_active_room_map_xz.empty()) return false;
    if (t_opt_race_ui_scratch_va == 0u ||
        !game::safe_mem::CanAccess(t_opt_race_ui_scratch_va + kOptRaceMapGreenRgbaOff, 16u)) {
        return false;
    }
    const uint32_t mat_va = game::safe_mem::Read32(ctx.esp + world_mat_stack_off, 0u);
    if (!mat_va || !game::safe_mem::CanAccess(mat_va + 0x24u, 12u)) return false;

    const float wx = game::cheats::ReadGuestFloat(mat_va + 0x24u, 0.0f);
    const float wz = game::cheats::ReadGuestFloat(mat_va + 0x2Cu, 0.0f);
    if (!std::isfinite(wx) || !std::isfinite(wz)) return false;

    bool matched = false;
    for (const auto& rp : t_active_room_map_xz) {
        const float dx = wx - rp.x;
        const float dz = wz - rp.z;
        if (dx * dx + dz * dz <= 9.0f) {
            matched = true;
            break;
        }
    }
    if (!matched) return false;

    const uint32_t orig_rgba_va = game::safe_mem::Read32(ctx.esp + 0x04u, 0u);
    float orig_r = 1.0f;
    float orig_g = 0.0f;
    float orig_a = 1.0f;
    if (orig_rgba_va != 0u && game::safe_mem::CanAccess(orig_rgba_va, 16u)) {
        orig_r = game::cheats::ReadGuestFloat(orig_rgba_va + 0x00u, 1.0f);
        orig_g = game::cheats::ReadGuestFloat(orig_rgba_va + 0x04u, 0.0f);
        orig_a = game::cheats::ReadGuestFloat(orig_rgba_va + 0x0Cu, 1.0f);
        if (!std::isfinite(orig_a) || orig_a <= 0.0f) orig_a = 1.0f;
    }

    // Preserve hover-pulse brightness when selected on the Pause City Map while shifting red -> vivid green.
    const bool bright_pulse = (orig_r > 0.65f && orig_g > 0.35f);
    const uint32_t green_va = t_opt_race_ui_scratch_va + kOptRaceMapGreenRgbaOff;
    game::cheats::WriteGuestFloat(green_va + 0x00u, bright_pulse ? 0.38f : 0.08f);
    game::cheats::WriteGuestFloat(green_va + 0x04u, 1.00f);
    game::cheats::WriteGuestFloat(green_va + 0x08u, bright_pulse ? 0.48f : 0.22f);
    game::cheats::WriteGuestFloat(green_va + 0x0Cu, orig_a);

    if (out_orig_rgba_va) *out_orig_rgba_va = orig_rgba_va;
    kernel::W32(ctx.esp + 0x04u, green_va);
    return true;
}

// Hook Career Optional Race map circle renderer (sub_000C02C0, __thiscall ret 0x0C) &
// active/selected Career Optional Race map circle renderer (sub_000C1080, __thiscall ret 0x04).
X86_FUNC(sub_000C02C0) {
    ScopedOnlineHostedCareerEntries hosted_guard(ctx, base);
    const bool prev = t_in_career_opt_map_draw;
    CollectActiveRoomMapPositions(ctx, base);
    t_in_career_opt_map_draw = !t_active_room_map_xz.empty();
    __imp__sub_000C02C0(ctx, base);
    t_in_career_opt_map_draw = prev;
}

X86_FUNC(sub_000C1080) {
    ScopedOnlineHostedCareerEntries hosted_guard(ctx, base);
    const bool prev = t_in_career_opt_map_draw;
    CollectActiveRoomMapPositions(ctx, base);
    t_in_career_opt_map_draw = !t_active_room_map_xz.empty();
    __imp__sub_000C1080(ctx, base);
    t_in_career_opt_map_draw = prev;
}

// Hook map circle icon blit (sub_000BE9C0: [esp+0x04]=rgba_ptr, [esp+0x0C]=world_mat_ptr)
X86_FUNC(sub_000BE9C0) {
    uint32_t orig_rgba_va = 0u;
    (void)MaybeOverrideCareerMapCircleGreen(ctx, 0x0Cu, &orig_rgba_va);
    __imp__sub_000BE9C0(ctx, base);
}

// Hook Tokyo map circle icon blit (sub_000BBA40: [esp+0x04]=rgba_ptr, [esp+0x08]=world_mat_ptr)
X86_FUNC(sub_000BBA40) {
    uint32_t orig_rgba_va = 0u;
    (void)MaybeOverrideCareerMapCircleGreen(ctx, 0x08u, &orig_rgba_va);
    __imp__sub_000BBA40(ctx, base);
}

// Hook minimap/map optional race circle renderer (sub_000C2040) so active race rooms ALWAYS show a green circle on map!
X86_FUNC(sub_000C2040) {
    const uint32_t hookmen_wrap = game::safe_mem::Read32(0x00533E24u, 0u);
    const uint32_t hookmen_va = hookmen_wrap ? game::safe_mem::Read32(hookmen_wrap + 0x04u, 0u) : 0u;
    if (hookmen_va != 0u) {
        SyncOptionalRaceFlareColorsOnly(hookmen_va);
    }
    __imp__sub_000C2040(ctx, base);
}

// Hook optional race flare setup (sub_001D71C0: __thiscall ret 0x08, ecx=hookmen_va, [esp+0x08]=slot_idx).
// MC3 calls sub_001D71C0 EVERY frame inside sub_001D8F20, resetting [flare_sub+0x68] and [flare_sub+0x64] back to
// redcp/sideracecp/fillercp/tokyoracecp. Re-apply greencp immediately after it finishes!
X86_FUNC(sub_001D71C0) {
    const uint32_t hookmen_va = ctx.ecx;
    const uint32_t slot_idx = game::safe_mem::Read32(ctx.esp + 0x08u, 0xFFFFFFFFu);
    __imp__sub_001D71C0(ctx, base);
    if (hookmen_va != 0u && slot_idx < 16u) {
        ForceOptFlareSlotGreenIfRoom(hookmen_va, slot_idx);
    }
}

// Hook 3D flare/smoke preset resolver (sub_001C7860: __thiscall ret 0x04, ecx=flare_sub).
// Called by sub_001C9080 right before reading [flare_sub+0x64] for the 3D flare beam & rising smoke particle color.
X86_FUNC(sub_001C7860) {
    const uint32_t flare_sub = ctx.ecx;
    __imp__sub_001C7860(ctx, base);
    const uint32_t hookmen_wrap = game::safe_mem::Read32(0x00533E24u, 0u);
    const uint32_t hookmen_va = hookmen_wrap ? game::safe_mem::Read32(hookmen_wrap + 0x04u, 0u) : 0u;
    if (hookmen_va != 0u && flare_sub != 0u && game::safe_mem::CanAccess(hookmen_va + 0x28u, 4u)) {
        const uint32_t flare_count = std::min<uint32_t>(game::safe_mem::Read32(hookmen_va + 0x24u, 0u), 16u);
        const uint32_t flares_arr = game::safe_mem::Read32(hookmen_va + 0x28u, 0u);
        if (flares_arr != 0u && flare_sub >= flares_arr + 4u) {
            const uint32_t delta = flare_sub - (flares_arr + 4u);
            if ((delta % 0x120u) == 0u) {
                const uint32_t slot = delta / 0x120u;
                if (slot < flare_count) {
                    const uint32_t green_ptr = ForceOptFlareSlotGreenIfRoom(hookmen_va, slot);
                    if (green_ptr != 0u) {
                        ctx.eax = green_ptr;
                    }
                }
            }
        }
    }
}

// Hide MC3's native Special Gauge HUD (hudZoneMeter::Draw, sub_000D29E0: __thiscall ret 0) whenever
// specials (Zone or all specials) are disabled for this player in a multiplayer race.
X86_FUNC(sub_000D29E0) {
    if (game::cheats::IsLocalSpecialDisabledInOnlineRace()) {
        ctx.esp += 4u;  // __thiscall ret 0
        return;
    }
    __imp__sub_000D29E0(ctx, base);
}

// Persistent synthetic mcCareerRaceEntry (0x4C bytes) for hosted online races that don't exist in the
// guest's local career save. Prevents NULL dereferences in sub_001DF040 (0x001E36FC), sub_001E4190,
// and other career-race callers of sub_0027F030 after ScopedOnlineHostedCareerEntries restores [cmgr+0xA5C].
namespace {
thread_local uint32_t t_synthetic_online_race_entry_va = 0u;

bool CareerEntryExistsByRaceId(uint32_t career_mgr, uint16_t race_id) {
    if (!career_mgr || race_id == 0u || !game::safe_mem::CanAccess(career_mgr + 0xA5Cu, 8u)) return false;
    const uint32_t ab = game::safe_mem::Read32(career_mgr + 0xA5Cu, 0u);
    const uint32_t ae = game::safe_mem::Read32(career_mgr + 0xA60u, 0u);
    if (!ab || ae <= ab || (ae - ab) > kCareerRaceEntryBytes * 512u) return false;
    const uint32_t cnt = (ae - ab) / kCareerRaceEntryBytes;
    for (uint32_t i = 0u; i < cnt; ++i) {
        const uint32_t eva = ab + i * kCareerRaceEntryBytes;
        if (!game::safe_mem::CanAccess(eva, 0x06u)) break;
        if (game::safe_mem::Read16(eva + 0x04u, 0u) == race_id) return true;
    }
    return false;
}

uint32_t GetOrBuildSyntheticOnlineRaceEntry(X86Context& ctx, uint8_t* base,
                                            uint32_t career_mgr, uint16_t race_id) {
    if (!base || !career_mgr) return 0u;
    if (t_synthetic_online_race_entry_va == 0u ||
        !game::safe_mem::CanAccess(t_synthetic_online_race_entry_va, kCareerRaceEntryBytes)) {
        t_synthetic_online_race_entry_va = game::cheats::GuestMalloc(ctx, base, kCareerRaceEntryBytes);
    }
    if (t_synthetic_online_race_entry_va == 0u ||
        !game::safe_mem::CanAccess(t_synthetic_online_race_entry_va, kCareerRaceEntryBytes)) {
        return 0u;
    }

    // Copy a real optional race entry template (story_id < 0 && club_id < 0) so all internal floats
    // (especially +0x14, +0x18 divisor in sub_001E4190, and +0x25 difficulty byte in sub_001DF040) are valid!
    uint32_t template_va = 0u;
    if (game::safe_mem::CanAccess(career_mgr + 0xA5Cu, 8u)) {
        const uint32_t ab = game::safe_mem::Read32(career_mgr + 0xA5Cu, 0u);
        const uint32_t ae = game::safe_mem::Read32(career_mgr + 0xA60u, 0u);
        if (ab && ae > ab && (ae - ab) <= kCareerRaceEntryBytes * 512u) {
            const uint32_t cnt = (ae - ab) / kCareerRaceEntryBytes;
            uint32_t first_valid_va = 0u;
            for (uint32_t i = 0u; i < cnt; ++i) {
                const uint32_t eva = ab + i * kCareerRaceEntryBytes;
                if (!game::safe_mem::CanAccess(eva, kCareerRaceEntryBytes)) break;
                if (first_valid_va == 0u) first_valid_va = eva;
                const int8_t st = static_cast<int8_t>(game::safe_mem::Read8(eva + 0x09u, 0xFFu));
                const int8_t cl = static_cast<int8_t>(game::safe_mem::Read8(eva + 0x0Au, 0xFFu));
                if (st < 0 && cl < 0) {
                    template_va = eva;
                    break;
                }
            }
            if (template_va == 0u) template_va = first_valid_va;
        }
    }

    const uint32_t dst_va = t_synthetic_online_race_entry_va;
    if (template_va != 0u) {
        std::memcpy(base + dst_va, base + template_va, kCareerRaceEntryBytes);
    } else {
        std::memset(base + dst_va, 0, kCareerRaceEntryBytes);
        base[dst_va + 0x25u] = 1u;
    }

    // Ensure [dst_va + 0x18] float divisor is strictly non-zero (sub_001E4190 @ 001E41A7 divides by it).
    float div_val = 0.0f;
    const uint32_t div_bits = game::safe_mem::Read32(dst_va + 0x18u, 0u);
    std::memcpy(&div_val, &div_bits, sizeof(float));
    if (!std::isfinite(div_val) || std::fabs(div_val) < 0.01f) {
        const float one_f = 1.0f;
        uint32_t one_bits = 0u;
        std::memcpy(&one_bits, &one_f, sizeof(float));
        kernel::W32(dst_va + 0x14u, one_bits);
        kernel::W32(dst_va + 0x18u, one_bits);
    }

    uint16_t active_rid = 0u;
    int8_t active_city = -1;
    int16_t active_loc = -1;
    if (!online::GetActiveOnlineRaceMeta(active_rid, active_city, active_loc)) {
        active_rid = t_pending_launch_race_id;
        active_city = t_pending_launch_city;
        active_loc = t_pending_launch_loc_idx;
    }
    if (active_city < 0 || active_city >= 8) {
        const uint32_t city_ptr = game::safe_mem::Read32(0x0053F2E0u, 0u);
        const int32_t cc = city_ptr ? static_cast<int32_t>(game::safe_mem::Read32(city_ptr, 0u)) : 0;
        active_city = (cc >= 0 && cc < 8) ? static_cast<int8_t>(cc) : 0;
    }
    if (active_loc < 0) active_loc = 0;

    kernel::W16(dst_va + 0x04u, (race_id != 0u) ? race_id : active_rid);
    kernel::W16(dst_va + 0x06u, static_cast<uint16_t>(active_loc));
    base[dst_va + 0x08u] = static_cast<uint8_t>(active_city);
    base[dst_va + 0x09u] = 0xFFu;  // story_id = -1 (optional race)
    base[dst_va + 0x0Au] = 0xFFu;  // club_id = -1 (optional race)
    return dst_va;
}
}  // namespace

// Wrap mcProfileManager::LoadCareerRace (sub_00277AE0: __thiscall ret 0x04) with ScopedOnlineHostedCareerEntries
// so guests loading a hosted online race that doesn't exist in their career save ALWAYS resolve the host's
// exact (city, loc_idx) track entry during the loading transition!
X86_FUNC(sub_00277AE0) {
    ScopedOnlineHostedCareerEntries hosted_guard(ctx, base, true);
    __imp__sub_00277AE0(ctx, base);
}

// Wrap mcCareerManager::GetCurrentRaceEntry (sub_0027F030: __thiscall ret 0):
// During an online race loaded from a synthetic hosted room ID (not in the guest's career save array),
// __imp__sub_0027F030 returns NULL -> sub_001DF040 (0x001E36FC) & sub_001E4190 crash with SIGSEGV at [0x25].
// Return our valid synthetic optional-race entry instead so every race-init/HUD/AI query succeeds cleanly!
X86_FUNC(sub_0027F030) {
    const uint32_t career_mgr = ctx.ecx;
    __imp__sub_0027F030(ctx, base);
    if (ctx.eax == 0u && career_mgr != 0u &&
        (online::IsInOnlineRaceSession() || t_pending_launch_race_id != 0u)) {
        const uint16_t cur_rid = game::safe_mem::Read16(career_mgr + 0x58u, 0u);
        if (cur_rid != 0u) {
            const uint32_t syn = GetOrBuildSyntheticOnlineRaceEntry(ctx, base, career_mgr, cur_rid);
            if (syn != 0u) {
                ctx.eax = syn;
            }
        }
    }
}

// Guard mcProfileManager career-race completion handlers (sub_002774B0 & sub_00277530, both __thiscall ret 0):
// Both call sub_0027EFF0 -> sub_0027F010 without checking for index == -1 (0xFFFFFFFF), which would read
// [arr_begin - 0x4C] and crash/corrupt memory when finishing a synthetic hosted race not in the player's save.
X86_FUNC(sub_002774B0) {
    const uint32_t prof_mgr = ctx.ecx;
    if (prof_mgr != 0u && game::safe_mem::CanAccess(prof_mgr + 0x36u, 1u)) {
        const uint32_t cmgr = game::safe_mem::Read32(prof_mgr + 0x0Cu, 0u);
        const uint16_t rid = game::safe_mem::Read16(prof_mgr + 0x34u, 0u);
        if (cmgr != 0u && rid != 0u && !CareerEntryExistsByRaceId(cmgr, rid)) {
            ctx.esp += 4u;  // __thiscall ret 0
            return;
        }
    }
    __imp__sub_002774B0(ctx, base);
}

X86_FUNC(sub_00277530) {
    const uint32_t prof_mgr = ctx.ecx;
    if (prof_mgr != 0u && game::safe_mem::CanAccess(prof_mgr + 0x10u, 1u)) {
        const uint32_t cmgr = game::safe_mem::Read32(prof_mgr + 0x0Cu, 0u);
        const uint16_t rid = (cmgr != 0u && game::safe_mem::CanAccess(cmgr + 0x5Au, 1u))
                                 ? game::safe_mem::Read16(cmgr + 0x58u, 0u)
                                 : 0u;
        if (cmgr != 0u && rid != 0u && !CareerEntryExistsByRaceId(cmgr, rid)) {
            ctx.esp += 4u;  // __thiscall ret 0
            return;
        }
    }
    __imp__sub_00277530(ctx, base);
}

// Fair-play specials control during live 2+ player multiplayer races:
// - If ANY racer in the room uses a Zone vehicle (Tuners, Sport Bikes, Exotics, stype == 0) or Force Zone,
//   disable ALL specials (Zone, Agro, Roar) for every player in that race so gameplay stays 100% fair!
// - Otherwise (all racers are Agro / Roar cars), Agro (1) and Roar (2) work normally while Zone (0) stays blocked.
// - Arcade Mode powerups (when powerup_ready) and solo races remain fully active!
X86_FUNC(sub_002C8DC0) {
    if (game::cheats::IsLocalSpecialDisabledInOnlineRace()) {
        const uint32_t car_mgr = game::safe_mem::Read32(0x00558814u, 0u);
        const uint32_t player_car = car_mgr ? game::safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
        const uint32_t veh_p14 = player_car ? game::safe_mem::Read32(player_car + 0x14u, 0u) : 0u;
        const uint32_t powerup = veh_p14 ? game::safe_mem::Read32(veh_p14 + 0x44u, 0u) : 0u;
        bool powerup_ready = false;
        if (powerup != 0u && game::safe_mem::CanAccess(powerup + 0x3Cu, 0x48u)) {
            const uint32_t held_id = game::safe_mem::Read32(powerup + 0x3Cu, 0x10u);
            const uint32_t active1 = game::safe_mem::Read32(powerup + 0x78u, 0u);
            const uint32_t active2 = game::safe_mem::Read32(powerup + 0x80u, 0u);
            powerup_ready = (held_id < 0x10u && active1 == 0u && active2 == 0u);
        }
        if (!powerup_ready) {
            const uint32_t input_va = ctx.ecx;
            if (input_va != 0u && game::safe_mem::CanAccess(input_va + 0x28u, 4u)) {
                const uint32_t flags = game::safe_mem::Read32(input_va + 0x28u, 0u);
                kernel::W32(input_va + 0x28u, flags & 0xFFFFE7EFu);
            }
            ctx.esp += 4u;  // __thiscall ret 0
            return;
        }
    }
    __imp__sub_002C8DC0(ctx, base);
}

// Hook 3D optional race flare text renderer (sub_001D7F00: __thiscall ret 0x04) with ScopedOnlineHostedCareerEntries
// so guests who don't have the host's optional race circle in their career save still resolve the race entry in
// sub_0027EFF0 -> sub_0027D170 and see the full native flare text box (ONLINE ROOM, race name, prompt, player list)!
X86_FUNC(sub_001D7F00) {
    ScopedOnlineHostedCareerEntries hosted_guard(ctx, base);
    __imp__sub_001D7F00(ctx, base);
}

// Hook optional race update (sub_001D8F20) to force-spawn missing hosted green flares, sync colors & poll launch.
X86_FUNC(sub_001D8F20) {
    const uint32_t hookmen_va = ctx.ecx;
    // Poll pending launch BEFORE ScopedOnlineHostedCareerEntries so a guest who lacks this red circle in their
    // career save still gets t_pending_launch_race_id injected into [cmgr+0xA5C] for sub_001D8F20 & sub_00277990!
    SyncOptionalRaceFlaresAndLaunch(ctx, base, hookmen_va);
    ScopedOnlineHostedCareerEntries hosted_guard(ctx, base);
    __imp__sub_001D8F20(ctx, base);

    // Guaranteed native direct race launch fallback (mirrors MC3's exact 001D915C..001D9188 sequence):
    // If sub_001D1550 wasn't hit for t_pending_launch_race_id (e.g., guest parked away/angled from flare,
    // flare slot >= 16, or missing from local career save), invoke MC3's native sub_00277990 launcher directly!
    if (t_pending_launch_race_id != 0u && hookmen_va != 0u &&
        game::safe_mem::CanAccess(hookmen_va + 0x0Eu, 1u) &&
        game::safe_mem::Read8(hookmen_va + 0x0Du, 1u) == 0u) {
        const uint32_t prof_mgr = game::safe_mem::Read32(0x00557F0Cu, 0u);
        if (prof_mgr != 0u) {
            const uint16_t launch_wire_id = t_pending_launch_race_id;
            const int8_t launch_city = t_pending_launch_city;
            const int16_t launch_loc = t_pending_launch_loc_idx;
            const std::vector<uint32_t> members = t_pending_launch_members;
            const uint32_t launch_host_id = t_pending_launch_host_id;
            const bool launch_arcade = t_pending_launch_arcade;
            const bool launch_disable_specials = t_pending_launch_disable_specials;
            t_pending_launch_race_id = 0u;
            t_pending_launch_host_id = 0u;
            t_pending_launch_arcade = false;
            t_pending_launch_disable_specials = false;
            t_pending_launch_city = -1;
            t_pending_launch_loc_idx = -1;
            t_pending_launch_expire_ms = 0ull;
            t_pending_launch_members.clear();

            uint16_t native_launch_id = FindLocalRaceIdForCityLoc(launch_city, launch_loc);
            if (native_launch_id == 0u) native_launch_id = launch_wire_id;

            const uint32_t my_id = online::PlayerId();
            size_t other_players = 0u;
            for (uint32_t pid : members) {
                if (pid != 0u && pid != my_id) ++other_players;
            }
            if (other_players > 0u) {
                online::SetOnlineRaceSession(true, launch_wire_id, members,
                                             launch_host_id != 0u && launch_host_id == my_id,
                                             launch_arcade, launch_disable_specials,
                                             launch_city, launch_loc, launch_host_id);
                if (launch_disable_specials) {
                    online::PushLocalSystemChat("Zone vehicle in room: all specials disabled");
                }
            } else {
                online::SetOnlineRaceSession(false, 0u, {}, false, false, false);
            }

            const game::cheats::SavedGuestRegs saved = game::cheats::SavedGuestRegs::Save(ctx);
            const uint32_t call_esp = (saved.esp - 128u) & ~0xFu;
            if (call_esp >= 0x10000u && game::safe_mem::CanAccess(call_esp - 0x1000u, 0x1080u)) {
                ctx.esp = call_esp;
                X86_PUSH32(0x0046A5CCu);
                ctx.ecx = hookmen_va;
                X86_PUSH32(0u);
                sub_001D6750(ctx, base);

                ctx.esp = call_esp;
                X86_PUSH32(static_cast<uint32_t>(native_launch_id));
                ctx.ecx = prof_mgr;
                X86_PUSH32(0u);
                sub_00277990(ctx, base);

                ctx.esp = call_esp;
                X86_PUSH32(0u);
                ctx.ecx = hookmen_va;
                X86_PUSH32(0u);
                sub_001CFD10(ctx, base);

                game::cheats::WriteByteFlag(hookmen_va + 0x0Du, 1u);
                online::LogNet("INFO", "RACE_ROOM",
                               "Direct native launch fired for wire_id=%u native_id=%u city=%d loc=%d (members=%zu, other=%zu)",
                               unsigned(launch_wire_id), unsigned(native_launch_id),
                               int(launch_city), int(launch_loc), members.size(), other_players);
            }
            saved.Restore(ctx);
        }
    }

    SyncOptionalRaceFlareColorsOnly(hookmen_va);
}

// Hook optional race headlight trigger (__thiscall int sub_001D1550(player_mgr, flare_idx, a2, a3) [ret 0x10]):
// In Online Career Cruise:
// - Tap headlights -> create room (if none) or join existing room (never directly enter singleplayer).
// - Hold headlights (~1s) as room host -> broadcast RACE_START so all room players launch simultaneously!
// - When RACE_START arrives for this race_id -> return 1 natively so MC3 launches this exact optional race!
X86_FUNC(sub_001D1550) {
    const uint32_t hookmen_va = ctx.ecx;
    const uint32_t flare_idx = game::safe_mem::Read32(ctx.esp + 0x08u, 0xFFFFFFFFu);
    const uint16_t race_id =
        (hookmen_va != 0u && flare_idx < 16u &&
         game::safe_mem::CanAccess(hookmen_va + 0x1300u + flare_idx * 2u, 2u))
            ? game::safe_mem::Read16(hookmen_va + 0x1300u + flare_idx * 2u, 0u)
            : 0u;
    int8_t flare_city = -1;
    int16_t flare_loc = -1;
    const uint16_t room_id = (race_id != 0u) ? ResolveWireRoomIdForLocalRace(race_id, &flare_city, &flare_loc) : 0u;
    online::RaceRoomInfo active_room_check{};
    const bool has_active_room =
        (room_id != 0u && online::GetRaceRoomInfo(room_id, active_room_check)) ||
        (race_id != 0u && race_id != room_id && online::GetRaceRoomInfo(race_id, active_room_check));
    const bool is_red_opt_race =
        has_active_room || (race_id != 0u && IsRedCircleOptionalFlareSlot(hookmen_va, flare_idx, race_id));

    // 1. Simultaneous launch triggered by room host -> let MC3 launch natively (no fragile preset gate)!
    // Match by canonical track room_id OR local race_id so every player launches the exact same track.
    // If at least 1 other player joined the room, run as a live Multiplayer Race;
    // if nobody else joined (solo/own race), treat as a Singleplayer Race so Pause freezes the game normally.
    if (t_pending_launch_race_id != 0u &&
        (room_id == t_pending_launch_race_id || race_id == t_pending_launch_race_id ||
         (t_pending_launch_city >= 0 && t_pending_launch_loc_idx >= 0 &&
          flare_city == t_pending_launch_city && flare_loc == t_pending_launch_loc_idx))) {
        const uint16_t launch_wire_id = (t_pending_launch_race_id != 0u) ? t_pending_launch_race_id : room_id;
        const std::vector<uint32_t> members = t_pending_launch_members;
        const uint32_t launch_host_id = t_pending_launch_host_id;
        const bool launch_arcade = t_pending_launch_arcade;
        const bool launch_disable_specials = t_pending_launch_disable_specials;
        const int8_t launch_city = (flare_city >= 0) ? flare_city : t_pending_launch_city;
        const int16_t launch_loc = (flare_loc >= 0) ? flare_loc : t_pending_launch_loc_idx;
        t_pending_launch_race_id = 0u;
        t_pending_launch_host_id = 0u;
        t_pending_launch_arcade = false;
        t_pending_launch_disable_specials = false;
        t_pending_launch_city = -1;
        t_pending_launch_loc_idx = -1;
        t_pending_launch_expire_ms = 0ull;
        t_pending_launch_members.clear();
        const uint32_t my_id = online::PlayerId();
        size_t other_players = 0u;
        for (uint32_t pid : members) {
            if (pid != 0u && pid != my_id) ++other_players;
        }
        if (other_players > 0u) {
            online::SetOnlineRaceSession(true, launch_wire_id, members, launch_host_id != 0u && launch_host_id == my_id,
                                         launch_arcade, launch_disable_specials, launch_city, launch_loc, launch_host_id);
            if (launch_disable_specials) {
                online::PushLocalSystemChat("Zone vehicle in room: all specials disabled");
            }
        } else {
            online::SetOnlineRaceSession(false, 0u, {}, false, false, false);
        }
        if (game::safe_mem::CanAccess(hookmen_va + 0x1250u, 1u)) {
            game::cheats::WriteByteFlag(hookmen_va + 0x1250u, 1u);
        }
        ctx.eax = 1u;
        ctx.esp += 20u;  // __thiscall ret 0x10
        return;
    }

    const bool intercept_online =
        game::Opt().online_mode &&
        game::cheats::g_online_cruise_active.load(std::memory_order_relaxed) &&
        !online::IsInOnlineRaceSession() &&
        online::IsConnected();

    // Online race rooms apply exclusively to red-circle optional races (fillercp) & active hosted rooms;
    // Story/Character, Club, and Tokyo Challenge progression races pass through natively.
    if (!intercept_online || !is_red_opt_race) {
        __imp__sub_001D1550(ctx, base);
        return;
    }

    // While waiting for the matching flare slot to launch a pending RACE_START, ignore other flare triggers.
    if (t_pending_launch_race_id != 0u) {
        ctx.eax = 0u;
        ctx.esp += 20u;  // __thiscall ret 0x10
        return;
    }

    // 2. Run MC3's native headlight + proximity check (pure read-only predicate)
    __imp__sub_001D1550(ctx, base);
    if ((ctx.eax & 0xFFu) != 0u && room_id != 0u) {
        const uint64_t now_ms = game::cheats::SteadyNowMs();
        online::RaceRoomInfo room{};
        const bool has_room = online::GetRaceRoomInfo(room_id, room);

        if (!t_opt_flash_was_down) {
            t_opt_flash_was_down = true;
            if (!has_room || !room.local_joined) {
                const uint32_t cm = game::safe_mem::Read32(0x00558814u, 0u);
                const uint32_t pc = cm ? game::safe_mem::Read32(cm + 0x08u, 0u) : 0u;
                const int32_t stype = (pc && game::safe_mem::CanAccess(pc + 0xF8u, 4u))
                                          ? static_cast<int32_t>(game::safe_mem::Read32(pc + 0xF8u, 0xFFFFFFFFu))
                                          : -1;
                const bool local_zone = (stype == 0) || (game::safe_mem::Read32(0x004B361Cu, 0xFFFFFFFFu) == 0u);
                online::RaceRoomJoinOrCreate(room_id, game::cheats::IsLocalArcadeCheatEnabled(),
                                             flare_city, flare_loc, local_zone);
                t_opt_joined_at_ms = now_ms;
                if (game::cheats::g_local_car_valid.load(std::memory_order_relaxed)) {
                    t_opt_joined_origin_x = game::cheats::g_local_car_x.load(std::memory_order_relaxed);
                    t_opt_joined_origin_z = game::cheats::g_local_car_z.load(std::memory_order_relaxed);
                    t_opt_joined_origin_valid = true;
                }
                t_opt_flash_require_release = true;
                t_opt_hold_race_id = 0u;
                t_opt_hold_start_ms = 0ull;
                t_opt_hold_progress = 0.0f;
                online::PushLocalSystemChat(has_room ? "Joined race room" : "Created race room (Host)");
            } else if (room.local_is_host) {
                t_opt_flash_require_release = false;
                t_opt_hold_race_id = room_id;
                t_opt_hold_start_ms = now_ms;
                t_opt_hold_progress = 0.01f;
            } else {
                t_opt_flash_require_release = true;
            }
        } else if (!t_opt_flash_require_release &&
                   t_opt_hold_start_ms != 0ull &&
                   t_opt_hold_race_id == room_id &&
                   has_room && room.local_is_host) {
            const uint64_t elapsed = (now_ms >= t_opt_hold_start_ms) ? (now_ms - t_opt_hold_start_ms) : 0ull;
            t_opt_hold_progress = std::clamp(static_cast<float>(elapsed) / static_cast<float>(kOptRaceHoldToStartMs),
                                             0.0f, 1.0f);
            if (elapsed >= kOptRaceHoldToStartMs) {
                online::RaceRoomStart(room_id);
                t_opt_flash_require_release = true;
                t_opt_hold_race_id = 0u;
                t_opt_hold_start_ms = 0ull;
                t_opt_hold_progress = 0.0f;
            }
        }
    }

    // Never directly enter singleplayer optional race while online in Career Cruise
    ctx.eax = 0u;
}

// Hook MC3's native UTF-16 text draw (__thiscall sub_000EAE40(x, y, text, sx, sy, style_ptr, a6, a7) [ret 0x20]):
// 1. Captures MC3's native 2D screen-space HUD font object for borderless native Quick Chat rendering.
// 2. When drawing Line 4 of an active Arcade Mode optional race flare (a6 == 0, skipping sub_000EC0F0's a6 == 1
//    measure-only call), draws "Arcade Mode" directly below the player list in gold (0xFFD048)!
X86_FUNC(sub_000EAE40) {
    if (!t_in_opt_flare_minibox && !t_in_native_chat_draw && ctx.ecx != 0u &&
        game::safe_mem::CanAccess(ctx.ecx + 0x60u, 1u) &&
        game::safe_mem::Read8(ctx.ecx + 0x60u, 0u) != 0u) {
        t_hud_2d_font_va = ctx.ecx;
    }

    const uint32_t trigger_va = t_opt_race_arcade_trigger_va;
    if (trigger_va == 0u) {
        __imp__sub_000EAE40(ctx, base);
        return;
    }

    const uint32_t text_va = game::safe_mem::Read32(ctx.esp + 0x0Cu, 0u);
    const uint32_t a6 = game::safe_mem::Read32(ctx.esp + 0x1Cu, 0u);
    // CRITICAL: Skip sub_000EC0F0's measure-only dry-run (a6 != 0)! Only fire during the real render pass (a6 == 0).
    if (text_va != trigger_va || a6 != 0u || t_opt_race_arcade_lines == 0u) {
        __imp__sub_000EAE40(ctx, base);
        return;
    }

    const uint32_t font_va = ctx.ecx;
    const uint32_t x_bits = game::safe_mem::Read32(ctx.esp + 0x04u, 0u);
    const uint32_t y_bits = game::safe_mem::Read32(ctx.esp + 0x08u, 0u);
    const uint32_t sx_bits = game::safe_mem::Read32(ctx.esp + 0x10u, 0u);
    const uint32_t sy_bits = game::safe_mem::Read32(ctx.esp + 0x14u, 0u);
    const uint32_t orig_style_ptr = game::safe_mem::Read32(ctx.esp + 0x18u, 0u);
    const uint32_t a7 = game::safe_mem::Read32(ctx.esp + 0x20u, 0u);

    const uint32_t arcade_text_va = t_opt_race_arcade_text_va;
    const uint32_t arcade_style_va = t_opt_race_arcade_style_va;

    uint32_t alpha_hi = 0xFF000000u;
    bool style_copied = false;
    if (arcade_style_va != 0u && game::safe_mem::CanAccess(arcade_style_va, 0x40u)) {
        if (orig_style_ptr != 0u && game::safe_mem::CanAccess(orig_style_ptr, 0x40u)) {
            std::memcpy(base + arcade_style_va, base + orig_style_ptr, 0x40u);
            alpha_hi = game::safe_mem::Read32(orig_style_ptr + 0x38u, 0xFFFFFFFFu) & 0xFF000000u;
            style_copied = true;
        }
    }

    t_opt_race_arcade_trigger_va = 0u;
    __imp__sub_000EAE40(ctx, base);

    if (font_va != 0u && arcade_text_va != 0u && style_copied && alpha_hi != 0u) {
        // Preserve MC3's exact native flare alignment/centering/box fields in arcade_style_va and change ONLY
        // the text color (+0x38) to gold; arcade_text_va already carries player_lines leading " \n" lines so
        // MC3's own native '\n' stepping places "Arcade Mode" pixel-perfectly on Line 5 below the player list!
        kernel::W32(arcade_style_va + 0x38u, alpha_hi | 0x00FFD048u);  // Gold

        const game::cheats::SavedGuestRegs saved = game::cheats::SavedGuestRegs::Save(ctx);
        const uint32_t call_esp = (saved.esp - 128u) & ~0xFu;
        if (call_esp >= 0x10000u && game::safe_mem::CanAccess(call_esp - 0x1000u, 0x1080u)) {
            ctx.esp = call_esp;
            X86_PUSH32(a7);
            X86_PUSH32(0u);
            X86_PUSH32(arcade_style_va);
            X86_PUSH32(sy_bits);
            X86_PUSH32(sx_bits);
            X86_PUSH32(arcade_text_va);
            X86_PUSH32(y_bits);
            X86_PUSH32(x_bits);
            ctx.ecx = font_va;
            X86_PUSH32(0u);
            __imp__sub_000EAE40(ctx, base);
        }
        saved.Restore(ctx);
    }
}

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
        const uint32_t bits = game::safe_mem::Read32(va + offset, 0u);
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
            const uint32_t target_pos_va = game::safe_mem::Read32(entry_esp + 0x08u, 0u);
            const uint32_t player_pos_va = game::safe_mem::Read32(entry_esp + 0x0Cu, 0u);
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

    // Native Online Optional Race Room UI overrides directly inside MC3's 3D world flare mini-box:
    // - Line 1: ONLINE ROOM (N/8)
    // - Line 2: Native MC3 race name (untouched)
    // - Line 3: Room action prompt ("Hold headlights to start race" / progress / "Waiting..." / "Flash headlights to join")
    // - Line 4+: Native '\n'-broken player list (host first with "(host)"), followed by "Arcade Mode" on its own line if enabled
    t_opt_race_arcade_trigger_va = 0u;
    t_opt_race_arcade_lines = 0u;
    if (is_optional_race && game::Opt().online_mode &&
        game::cheats::g_online_cruise_active.load(std::memory_order_relaxed) &&
        !online::IsInOnlineRaceSession() && online::IsConnected()) {
        uint16_t race_id = 0u;
        const uint32_t hookmen_va = ctx.ebx;
        const uint32_t slot_idx = game::safe_mem::Read32(ctx.ebp - 0x18u, 0xFFFFFFFFu);
        if (hookmen_va != 0u && slot_idx < 16u &&
            game::safe_mem::CanAccess(hookmen_va + 0x1300u + slot_idx * 2u, 2u)) {
            race_id = game::safe_mem::Read16(hookmen_va + 0x1300u + slot_idx * 2u, 0u);
        }
        if (race_id == 0u) {
            const uint32_t race_id_ptr = game::safe_mem::Read32(ctx.ebp - 0x0Cu, 0u);
            if (race_id_ptr != 0u && game::safe_mem::CanAccess(race_id_ptr, 2u)) {
                race_id = game::safe_mem::Read16(race_id_ptr, 0u);
            }
        }

        const uint16_t room_id = (race_id != 0u) ? ResolveWireRoomIdForLocalRace(race_id) : 0u;
        online::RaceRoomInfo room{};
        const bool has_room =
            (room_id != 0u && online::GetRaceRoomInfo(room_id, room)) ||
            (race_id != 0u && race_id != room_id && online::GetRaceRoomInfo(race_id, room));
        const bool is_red_opt =
            has_room ||
            ((race_id != 0u) &&
             ((hookmen_va != 0u && slot_idx < 16u)
                  ? IsRedCircleOptionalFlareSlot(hookmen_va, slot_idx, race_id)
                  : IsRedCircleOptionalRaceId(race_id)));

        // Cache flare world coordinates under canonical room_id for auto-leave distance check
        const uint32_t target_pos_va = game::safe_mem::Read32(entry_esp + 0x08u, 0u);
        if (is_red_opt && target_pos_va != 0u && game::safe_mem::CanAccess(target_pos_va, 12u)) {
            CachedFlarePos fp{};
            fp.x = read_f32(target_pos_va, 0x00u);
            fp.y = read_f32(target_pos_va, 0x04u);
            fp.z = read_f32(target_pos_va, 0x08u);
            fp.valid = std::isfinite(fp.x) && std::isfinite(fp.y) && std::isfinite(fp.z);
            if (fp.valid) {
                if (room_id != 0u) t_opt_flare_pos_cache[room_id] = fp;
                if (race_id != 0u) t_opt_flare_pos_cache[race_id] = fp;
            }
        }

        const uint32_t scratch = is_red_opt ? EnsureOptRaceUiScratch(ctx, base) : 0u;
        if (scratch != 0u && game::safe_mem::CanAccess(entry_esp + 0x04u, 0x28u)) {
            if (!has_room) {
                WriteGuestUtf16Ascii(scratch + kOptRaceLine4Off, 96u, "Flash headlights to create room");
                kernel::W32(entry_esp + 0x28u, scratch + kOptRaceLine4Off);
            } else {
                // Accent color -> green
                kernel::W32(entry_esp + 0x04u, scratch + kOptRaceGreenRgbOff);

                // Line 1: ONLINE ROOM (N/8)
                char hdr_buf[64]{};
                std::snprintf(hdr_buf, sizeof(hdr_buf), "ONLINE ROOM (%zu/8)", room.members.size());
                WriteGuestUtf16Ascii(scratch + kOptRaceLine1Off, 64u, hdr_buf);
                kernel::W32(entry_esp + 0x1Cu, scratch + kOptRaceLine1Off);

                // Line 3 (medium-range always-visible slot): Dynamic action prompt
                std::string prompt;
                if (room.local_is_host) {
                    if ((t_opt_hold_race_id == room_id || t_opt_hold_race_id == race_id) && t_opt_hold_progress > 0.02f) {
                        const int pct = std::clamp(static_cast<int>(t_opt_hold_progress * 100.0f), 1, 100);
                        char pbuf[64]{};
                        std::snprintf(pbuf, sizeof(pbuf), "Hold headlights to start... %d%%", pct);
                        prompt = pbuf;
                    } else {
                        prompt = "Hold headlights to start race";
                    }
                } else if (room.local_joined) {
                    prompt = "Waiting for host to start...";
                } else {
                    prompt = "Flash headlights to join room";
                }
                WriteGuestUtf16Ascii(scratch + kOptRaceLine3Off, 96u, prompt);
                kernel::W32(entry_esp + 0x24u, scratch + kOptRaceLine3Off);

                // Line 4+ (native UTF-16 '\n' multi-line in sub_000EAE40 / sub_000EC0F0):
                // Break every player onto its own line (host first with "(host)"), followed by gold "Arcade Mode" if active.
                const bool arcade_mode =
                    room.local_is_host ? game::cheats::IsLocalArcadeCheatEnabled() : room.arcade_mode;
                std::string line4;
                line4.reserve(256u);
                uint32_t player_lines = 0u;
                auto append_line = [&](const std::string& s) {
                    if (!line4.empty()) line4.push_back('\n');
                    line4 += s;
                    ++player_lines;
                };
                for (const auto& m : room.members) {
                    if (m.player_id == room.host_id) {
                        append_line(m.nickname + " (host)");
                    }
                }
                for (const auto& m : room.members) {
                    if (m.player_id != room.host_id) {
                        append_line(m.nickname);
                    }
                }
                if (line4.empty()) {
                    append_line("Player (host)");
                }
                if (arcade_mode) {
                    // Reserve Line 5 in the white pass (" \n" trailing placeholder) so MC3's box height & vertical
                    // centering match the exact total line count, then draw "Arcade Mode" on Line 5 in gold using
                    // identical (x, y, sx, sy, style) with player_lines leading " \n" lines!
                    line4 += "\n ";
                    std::string arcade_overlay;
                    arcade_overlay.reserve(player_lines * 2u + 16u);
                    for (uint32_t li = 0u; li < player_lines; ++li) {
                        arcade_overlay += " \n";
                    }
                    arcade_overlay += "Arcade Mode";
                    WriteGuestUtf16Ascii(scratch + kOptRaceArcadeLineOff, 64u, arcade_overlay);
                    t_opt_race_arcade_trigger_va = scratch + kOptRaceLine4Off;
                    t_opt_race_arcade_text_va = scratch + kOptRaceArcadeLineOff;
                    t_opt_race_arcade_style_va = scratch + kOptRaceArcadeStyleOff;
                    t_opt_race_arcade_lines = player_lines;
                }
                WriteGuestUtf16Ascii(scratch + kOptRaceLine4Off, kOptRaceLine4Chars, line4);
                kernel::W32(entry_esp + 0x28u, scratch + kOptRaceLine4Off);
            }
        }
    }

    t_flash_box_candidate = eligible;
    t_in_opt_flare_minibox = true;
    __imp__sub_001DB0D0(ctx, base);
    t_in_opt_flare_minibox = false;
    t_flash_box_candidate = false;
    t_opt_race_arcade_trigger_va = 0u;
    t_opt_race_arcade_lines = 0u;
}

// Online Career Cruise Slipstream Turbo: __thiscall bool vehTurbo::CheckSlipstream(float* out_strength, vehCar** out_target) [ret 0x08].
// MC3's stock [0x00558838] table holds at most 10 mcRacers, so extra online player/bot slots beyond index 9
// are invisible to slipstream drafting. Extend the scan across all active bound online mcRacer slots!
X86_FUNC(sub_001118C0) {
    const uint32_t this_turbo = ctx.ecx;
    const uint32_t out_strength_va = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    const uint32_t out_target_va = game::safe_mem::Read32(ctx.esp + 8u, 0u);

    __imp__sub_001118C0(ctx, base);

    if (!game::Opt().online_mode ||
        !game::cheats::g_online_cruise_active.load(std::memory_order_relaxed) ||
        game::cheats::g_online_extra_slot_count == 0u ||
        !this_turbo || !out_strength_va || !out_target_va ||
        !game::safe_mem::CanAccess(this_turbo + 0x04u, 8u) ||
        !game::safe_mem::CanAccess(out_strength_va, 4u) ||
        !game::safe_mem::CanAccess(out_target_va, 4u)) {
        return;
    }

    const uint32_t turbo_data = game::safe_mem::Read32(this_turbo + 0x04u, 0u);
    const uint32_t my_veh = game::safe_mem::Read32(this_turbo + 0x08u, 0u);
    if (!turbo_data || !my_veh || my_veh != game::cheats::g_online_local_player_veh_va) return;

    const uint32_t my_sim = game::safe_mem::Read32(my_veh + 0x08u, 0u);
    if (!my_sim || !game::safe_mem::CanAccess(my_sim + 0xB0u, 4u) ||
        !game::safe_mem::CanAccess(turbo_data + 0x20u, 4u)) {
        return;
    }
    const float my_mps = game::cheats::ReadGuestFloat(my_sim + 0xB0u, 0.0f);
    const float mps_to_mph = game::cheats::ReadGuestFloat(0x0044AAF4u, 2.2369363f);
    const float min_mph = game::cheats::ReadGuestFloat(turbo_data + 0x20u, 0.0f);
    if (!std::isfinite(my_mps) || (my_mps * mps_to_mph) < min_mph) return;

    float best_strength = game::cheats::ReadGuestFloat(out_strength_va, 0.0f);
    if (!std::isfinite(best_strength) || best_strength < 0.0f) best_strength = 0.0f;
    uint32_t best_target = game::safe_mem::Read32(out_target_va, 0u);
    bool improved = false;

    for (uint32_t i = 0u; i < game::cheats::g_online_extra_slot_count; ++i) {
        const auto& slot = game::cheats::g_online_extra_slots[i];
        if (!slot.bound || !slot.veh_va || slot.veh_va == my_veh || slot.culled_far) continue;
        if (!game::safe_mem::CanAccess(slot.veh_va, 0x50u)) continue;

        const uint32_t other_sim = game::safe_mem::Read32(slot.veh_va + 0x08u, 0u);
        if (!other_sim || !game::safe_mem::CanAccess(other_sim + 0x184u, 4u)) continue;
        const uint32_t other_turbo = game::safe_mem::Read32(other_sim + 0x184u, 0u);
        if (!other_turbo || !game::safe_mem::CanAccess(other_turbo + 0x04u, 4u)) continue;
        if (game::safe_mem::Read32(other_turbo + 0x04u, 0u) == 0u) continue;

        const uint32_t dmg = game::safe_mem::Read32(slot.veh_va + 0x28u, 0u);
        if (dmg && game::safe_mem::CanAccess(dmg + 0x12u, 2u) &&
            game::safe_mem::Read16(dmg + 0x12u, 0u) != 0u) {
            continue;
        }

        const auto saved = game::cheats::SavedGuestRegs::Save(ctx);
        const uint32_t scratch_va = (saved.esp - 128u) & ~0xFu;
        if (scratch_va < 0x10000u || !game::safe_mem::CanAccess(scratch_va - 256u, 384u)) {
            saved.Restore(ctx);
            break;
        }

        ctx.esp = scratch_va;
        ctx.ecx = slot.veh_va;
        X86_PUSH32(0u);
        sub_000FF200(ctx, base);
        const bool skip_other = ((ctx.eax & 0xFFu) != 0u);
        float strength = 0.0f;
        if (!skip_other) {
            ctx.esp = scratch_va;
            X86_PUSH32(slot.veh_va);
            ctx.ecx = this_turbo;
            X86_PUSH32(0u);
            sub_00111060(ctx, base);
            strength = static_cast<float>(X87_ST(0));
            x87_pop(ctx);
        }
        saved.Restore(ctx);

        if (std::isfinite(strength) && strength > best_strength) {
            best_strength = strength;
            best_target = slot.veh_va;
            improved = true;
        }
    }

    if (improved && best_strength > 0.0f && best_target != 0u) {
        game::cheats::WriteGuestFloat(out_strength_va, best_strength);
        kernel::W32(out_target_va, best_target);
        ctx.eax = (ctx.eax & 0xFFFFFF00u) | 1u;
    }
}

// IMTHECOPS: bypass MC3's Career launch "NO_COP_FOR_YOU" block inside sub_00184770 while keeping
// police lightbars/sirens, Showroom police filter, and Garage upgrade safety lock 100% intact.
X86_FUNC(sub_00184770) {
    const bool bypass = game::cheats::g_state.im_the_cops.load(std::memory_order_relaxed);
    if (bypass) ++game::cheats::g_bypass_cop_career_depth;
    __imp__sub_00184770(ctx, base);
    if (bypass) --game::cheats::g_bypass_cop_career_depth;
}

X86_FUNC(sub_00269CA0) {
    if (game::cheats::g_bypass_cop_career_depth > 0) {
        ctx.eax = 0u;
        ctx.esp += 4u;  // __thiscall ret 0
        return;
    }
    __imp__sub_00269CA0(ctx, base);
}

// IMTHECOPS: let police cars & cop bikes enter and race any Career race (including restricted Club/Class races).
X86_FUNC(sub_00264730) {
    const uint32_t obj = ctx.ecx;
    bool patched = false;
    uint32_t saved_class = 4u;
    uint32_t saved_type = 0x0Bu;
    if (game::cheats::g_state.im_the_cops.load(std::memory_order_relaxed) &&
        obj != 0u && game::safe_mem::CanAccess(obj + 0xF4u, 8u) &&
        game::cheats::IsLocalPlayerDrivingCopVehicle()) {
        saved_class = game::safe_mem::Read32(obj + 0xF4u, 4u);
        saved_type = game::safe_mem::Read32(obj + 0xF8u, 0x0Bu);
        kernel::W32(obj + 0xF4u, 4u);     // ANY vehicle class
        kernel::W32(obj + 0xF8u, 0x0Bu);  // ANY vehicle type
        patched = true;
    }
    __imp__sub_00264730(ctx, base);
    if (patched && game::safe_mem::CanAccess(obj + 0xF4u, 8u)) {
        kernel::W32(obj + 0xF4u, saved_class);
        kernel::W32(obj + 0xF8u, saved_type);
    }
}

// Xbox OutputDebugStringA (__stdcall ret 0x04): executes `eax=1; int 0x2D; int3` where the Xbox kernel
// skips the 1-byte `int3` padding at 0x00325AE5. Without this hook, any MC3 debug print via sub_001A1BA0
// falls into x86_trap(0x325AE5, "int3") and aborts the process with SIGABRT.
X86_FUNC(sub_00325AB8) {
    const uint32_t msg_va = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    if (msg_va != 0u) {
        const std::string msg = game::safe_mem::ReadSanitizedCString(msg_va, 256);
        if (!msg.empty()) {
            LOGI("[MC3_DBG] %s", msg.c_str());
        }
    }
    ctx.esp += 8u;  // return address + 1 arg (__stdcall ret 0x04)
}

namespace {

bool IsLocalPlayerBikeAndGetNitro(uint32_t& out_nitro_va) {
    out_nitro_va = 0u;
    const uint32_t car_mgr = game::safe_mem::Read32(0x00558814u, 0u);
    const uint32_t player_car = car_mgr ? game::safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    if (!player_car) return false;
    const uint32_t veh_p14 = game::safe_mem::Read32(player_car + 0x14u, 0u);
    const uint32_t veh_p4c = veh_p14 ? game::safe_mem::Read32(veh_p14 + 0x4Cu, 0u) : 0u;
    const uint32_t veh_p08 = veh_p4c ? game::safe_mem::Read32(veh_p4c + 0x08u, 0u) : 0u;
    const bool is_bike = (veh_p08 != 0u) && (game::safe_mem::Read32(veh_p08 + 0x3808u, 0u) == 2u);
    if (!is_bike) return false;
    const uint32_t veh_phys = veh_p14 ? game::safe_mem::Read32(veh_p14 + 0x08u, 0u) : 0u;
    const uint32_t nitro = veh_phys ? game::safe_mem::Read32(veh_phys + 0x180u, 0u) : 0u;
    if (!nitro || !game::safe_mem::CanAccess(nitro + 0x04u, 0x14u)) return false;
    out_nitro_va = nitro;
    return true;
}

void EnsureNitroCapacity(uint32_t nitro, int desired, bool reset_max) {
    if (static_cast<int16_t>(kernel::R16(nitro + 0x10u)) < desired) {
        kernel::W16(nitro + 0x10u, static_cast<uint16_t>(desired));
    }
    if (reset_max || static_cast<int16_t>(kernel::R16(nitro + 0x0Eu)) < desired) {
        kernel::W16(nitro + 0x0Eu, static_cast<uint16_t>(desired));
    }
}

void ApplyBikeNitroBonusToStruct(uint32_t nitro, int32_t bonus, bool reset_max, bool refill_cur) {
    if (bonus <= 0 || !nitro || !game::safe_mem::CanAccess(nitro + 0x04u, 0x18u)) return;
    const uint32_t stock_ptr = game::safe_mem::Read32(nitro + 0x04u, 0u);
    const int32_t stock_nos = (stock_ptr && game::safe_mem::CanAccess(stock_ptr, 2u))
                                  ? std::max<int32_t>(0, static_cast<int16_t>(kernel::R16(stock_ptr)))
                                  : 0;
    const int32_t cap_nos = std::max<int32_t>(0, static_cast<int16_t>(kernel::R16(nitro + 0x10u)));
    const int32_t base_nos = (cap_nos > 0) ? std::min(stock_nos, cap_nos) : stock_nos;
    const int32_t desired = std::clamp(base_nos + bonus, 1, 10);
    const int16_t cur_max = static_cast<int16_t>(kernel::R16(nitro + 0x0Eu));
    const int16_t cur_nos = static_cast<int16_t>(kernel::R16(nitro + 0x12u));
    const bool max_increased = (cur_max < desired);
    EnsureNitroCapacity(nitro, desired, reset_max);
    if (reset_max || refill_cur) {
        if (cur_nos < desired) kernel::W16(nitro + 0x12u, static_cast<uint16_t>(desired));
    } else if (max_increased) {
        const int32_t added = std::max<int32_t>(1, desired - std::max<int32_t>(0, cur_max));
        const int32_t next_nos = std::min<int32_t>(desired, std::max<int32_t>(0, cur_nos) + added);
        kernel::W16(nitro + 0x12u, static_cast<uint16_t>(next_nos));
    }
}

}  // namespace

// Modding SDK Bike +N Nitro hooks: vehNitro::Reset (sub_00128BE0) & vehNitro::Refill (sub_00128C20).
X86_FUNC(sub_00128BE0) {
    const uint32_t nitro = ctx.ecx;
    __imp__sub_00128BE0(ctx, base);
    const int32_t bonus = game::mods::world::BikeNosBonus();
    uint32_t player_nitro = 0u;
    if (bonus > 0 && IsLocalPlayerBikeAndGetNitro(player_nitro) && player_nitro == nitro) {
        ApplyBikeNitroBonusToStruct(nitro, bonus, true, true);
    }
}

X86_FUNC(sub_00128C20) {
    const uint32_t nitro = ctx.ecx;
    __imp__sub_00128C20(ctx, base);
    const int32_t bonus = game::mods::world::BikeNosBonus();
    uint32_t player_nitro = 0u;
    if (bonus > 0 && IsLocalPlayerBikeAndGetNitro(player_nitro) && player_nitro == nitro) {
        ApplyBikeNitroBonusToStruct(nitro, bonus, false, true);
    }
}

namespace game::cheats {

bool ProbeWorldGroundY(X86Context& ctx, uint8_t* base, float x, float z,
                       float top_y, float bot_y, float& out_y) {
    float pos[3]{}, nrm[3]{};
    if (CastStaticWorldRay(ctx, base, x, top_y, z, x, bot_y, z, pos, nrm) &&
        std::isfinite(pos[1]) && nrm[1] >= 0.72f) {
        out_y = pos[1];
        return true;
    }
    return false;
}

static uint32_t LocalDrivingSim() {
    const auto& tel = game::Telemetry();
    if (static_cast<UiContext>(tel.ui_context.load()) != UiContext::Gameplay ||
        tel.in_game_pause || tel.in_city_map || tel.in_save_screen || tel.race_intro || tel.race_countdown ||
        app::MenuOpen() || IsNativeReplayPlaybackActive() || IsOnlineCruiseActive() || online::IsInOnlineRaceSession()) {
        return 0u;
    }
    const uint32_t mgr = safe_mem::Read32(0x00558814u);
    const uint32_t player = mgr ? safe_mem::Read32(mgr + 8u) : 0u;
    const uint32_t car = player ? safe_mem::Read32(player + 0x14u) : 0u;
    const uint32_t sim = car ? safe_mem::Read32(car + 8u) : 0u;
    return sim && safe_mem::CanAccess(sim, 0x184u) && safe_mem::Read32(sim + 4u) == car ? sim : 0u;
}

bool GetPlayerAirState(AirState& state) {
    const uint32_t sim = LocalDrivingSim();
    if (!sim) return false;
    const uint32_t count = safe_mem::Read32(sim + 0x18u);
    const uint32_t wheels = safe_mem::Read32(sim + 0x1Cu);
    if (count < 2u || count > 8u || !safe_mem::CanAccess(wheels, count * 4u)) return false;
    bool airborne = true;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t wheel = safe_mem::Read32(wheels + i * 4u);
        // Wheel probes set +0xA0 on intersection (0xA4720/0xA5561); suspension
        // rejects back-facing hits and zero load at 0xA7DAA and 0xA862B.
        if (!safe_mem::CanAccess(wheel, 0xA1u)) return false;
        const uint8_t hit = safe_mem::Read8(wheel + 0xA0u, 0xFFu);
        if (hit > 1u) return false;
        if (hit) airborne = false;
    }
    const uint32_t collider = safe_mem::Read32(sim + 0x68u);
    const uint32_t ics = collider ? safe_mem::Read32(collider + 0x10u) : 0u;
    if (!safe_mem::CanAccess(ics, 0x1A4u)) return false;
    const float up_y = safe_mem::ReadF32(ics + 0x6Cu);
    const float dt = safe_mem::ReadF32(0x004B2D48u);
    if (!std::isfinite(up_y) || std::abs(up_y) > 1.01f || !(dt > 0.0f && dt <= 0.25f)) return false;
    state = {sim, airborne, dt, up_y};
    if (previous_air_step.ics == ics) {
        std::copy_n(previous_air_step.delta, 3, state.rotation);
    }
    const uint32_t nitro = safe_mem::Read32(sim + 0x180u);
    state.nitro_active = nitro && safe_mem::Read8(nitro + 0x20u) != 0u;
    return true;
}

bool SpinAirborne(X86Context& caller, uint8_t* base, float degrees_per_second) {
    AirState state;
    if (!base || !std::isfinite(degrees_per_second) || degrees_per_second == 0.0f ||
        !GetPlayerAirState(state) || !state.airborne) return false;
    const uint32_t collider = safe_mem::Read32(state.vehicle_id + 0x68u);
    const uint32_t ics = safe_mem::Read32(collider + 0x10u);
    const uint32_t mat = safe_mem::Read32(collider + 0x14u);
    const uint32_t bound = safe_mem::Read32(collider + 0x0Cu);
    const uint32_t vtable = safe_mem::Read32(ics);
    if (!safe_mem::CanAccess(mat, 48u) || (bound && !safe_mem::CanAccess(bound, 0x38u)) ||
        !safe_mem::CanAccess(vtable, 0x4Cu) || !safe_mem::Read32(vtable + 0x48u)) return false;

    // Use the same axis-angle step as phInertialCS::UpdatePos. The game recomputes
    // angular velocity from existing momentum, so releasing the button adds no drift.
    const float radians = std::clamp(degrees_per_second, -1440.0f, 1440.0f) * state.dt * 0.01745329252f;
    X86Context ctx = caller;
    if (ctx.esp < 1152u) return false;
    const uint32_t axis = (ctx.esp - 128u) & ~0xFu;
    if (!safe_mem::CanAccess(axis - 1024u, 1036u)) return false;
    ctx.esp = axis;
    kernel::W32(axis, 0u);
    kernel::W32(axis + 4u, FloatToBits(radians));
    kernel::W32(axis + 8u, 0u);
    ctx.ecx = ics;
    X86_PUSH32(axis);
    X86_PUSH32(0u);
    sub_00344350(ctx, base);
    ctx.ecx = collider;
    X86_PUSH32(0u);
    sub_002A37B0(ctx, base);
    return true;
}

bool SetAirRotationScale(float scale) {
    AirState state;
    if (!std::isfinite(scale) || !GetPlayerAirState(state) || !state.airborne) return false;
    const uint32_t collider = safe_mem::Read32(state.vehicle_id + 0x68u);
    air_step.ics = safe_mem::Read32(collider + 0x10u);
    air_step.scale = std::clamp(scale, 1.0f, 3.0f);
    return air_step.ics != 0u;
}

bool TryRewardBoost(X86Context& caller, uint8_t* base) {
    if (!base || caller.esp < 4224u) return false;
    const uint32_t sim = LocalDrivingSim();
    const uint32_t nitro = sim ? safe_mem::Read32(sim + 0x180u) : 0u;
    if (!safe_mem::CanAccess(nitro, 0x28u) || safe_mem::Read8(nitro + 0x20u) ||
        safe_mem::Read32(nitro + 8u) != safe_mem::Read32(sim + 4u) ||
        !safe_mem::CanAccess(safe_mem::Read32(nitro + 4u), 2u)) return false;
    const uint16_t current = kernel::R16(nitro + 0x12u);
    if (current >= 0x7FFFu) return false;
    X86Context ctx = caller;
    ctx.esp = (ctx.esp - 128u) & ~0xFu;
    if (!safe_mem::CanAccess(ctx.esp - 4096u, 4096u)) return false;
    // The normal activation checks eligibility and consumes one bottle on success.
    // Supply that bottle only for this call, including when activation is denied.
    ctx.ecx = nitro;
    X86_PUSH32(0u);
    kernel::W16(nitro + 0x12u, current + 1u);
    sub_00128E50(ctx, base);
    kernel::W16(nitro + 0x12u, current);
    return safe_mem::Read8(nitro + 0x20u) != 0u;
}

int AddPlayerNos(int count) {
    const uint32_t sim = LocalDrivingSim();
    const uint32_t nitro = sim ? safe_mem::Read32(sim + 0x180u) : 0u;
    if (count <= 0 || !safe_mem::CanAccess(nitro, 0x14u) ||
        !safe_mem::CanAccess(safe_mem::Read32(nitro + 4u), 2u)) return 0;
    const int current = static_cast<int16_t>(kernel::R16(nitro + 0x12u));
    if (current < 0 || current >= 10) return 0;
    const int added = std::min(count, 10 - current);
    EnsureNitroCapacity(nitro, current + added, false);
    kernel::W16(nitro + 0x12u, static_cast<uint16_t>(current + added));
    return added;
}

void ApplyBikeNosBonusToCurrentPlayer() {
    const int32_t bonus = game::mods::world::BikeNosBonus();
    uint32_t nitro = 0u;
    if (bonus > 0 && IsLocalPlayerBikeAndGetNitro(nitro)) {
        ApplyBikeNitroBonusToStruct(nitro, bonus, false, false);
    }
}

}  // namespace game::cheats
