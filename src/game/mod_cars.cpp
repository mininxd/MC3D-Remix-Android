#include "game/mod_cars.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <utility>

#include "common/online_client.h"
#include "cpu/x86_ops.h"
#include "game/cheats_hook.h"
#include "game/guest_mem_safe.h"
#include "game/mod_log.h"
#include "game/mod_media.h"
#include "game/mod_world.h"
#include "game/touch_context.h"

X86_EXTERN_FUNC(__imp__sub_00271E20);
X86_EXTERN_FUNC(__imp__sub_00270AE0);
X86_EXTERN_FUNC(__imp__sub_00273300);
X86_EXTERN_FUNC(__imp__sub_0026BB80);
X86_EXTERN_FUNC(__imp__sub_00270AC0);
X86_EXTERN_FUNC(__imp__sub_0026CBB0);
X86_EXTERN_FUNC(__imp__sub_00150DE0);
X86_EXTERN_FUNC(__imp__sub_00139540);
X86_EXTERN_FUNC(__imp__sub_00139590);
X86_EXTERN_FUNC(__imp__sub_001395E0);
X86_EXTERN_FUNC(__imp__sub_00139690);
X86_EXTERN_FUNC(__imp__sub_00139650);
X86_EXTERN_FUNC(__imp__sub_00139520);
X86_EXTERN_FUNC(__imp__sub_0014D4F0);
X86_EXTERN_FUNC(__imp__sub_001519D0);
X86_EXTERN_FUNC(__imp__sub_0014B9C0);
X86_EXTERN_FUNC(__imp__sub_00113F20);

namespace game::mods::cars {
namespace {

constexpr uint32_t kProfile = 0x0053F308, kCount = kProfile + 0x504, kCurrent = kCount + 1;
constexpr uint32_t kOwned = kProfile + 0x508, kShowroom = kProfile + 0x23F8;
constexpr uint32_t kStride = 0x108, kCapacity = 30, kModels = 102;
constexpr uint32_t kTable = 0x00557EB0, kModel = 0xE3, kNickname = 0xF9;
constexpr uint32_t kGarage = 0x0050F12C;
constexpr uint32_t kGameMode = 0x0053F2D4, kCareer = 2;
constexpr uint32_t kRaceSettings = 0x0053F2E0, kRaceSettingsShadow = 0x0053F2E4;
constexpr uint32_t kApp = 0x00557ED0, kPlayers = 0x00558814;
// Assignment at 271E30 copies all 22 bytes. Keep the native name, its NUL,
// a two-byte signature and a folder-scoped id in that same field.
constexpr uint32_t kTag = kNickname - 6, kMagic = 0xC34D;
static_assert(kOwned + kCapacity * kStride == kShowroom);

struct Entry {
    uint32_t number;
    VehicleDef def;
    std::string dir;
    mutable std::atomic<uint32_t> manual_details{0};
    mutable std::mutex detail_lock;
    mutable std::array<std::array<float, 3>, 16> detail_positions{};
    mutable bool has_custom_flames = false;
    mutable std::vector<ExhaustFlame> flame_positions;
    mutable BloomConfig bloom;

    Entry(uint32_t number, VehicleDef vehicle, std::string path)
        : number(number), def(std::move(vehicle)), dir(std::move(path)),
          has_custom_flames(def.has_nitro_flames), flame_positions(def.nitro_flames),
          bloom(def.bloom) {
        for (size_t i = 0; i < def.details.size(); ++i) {
            detail_positions[i] = {def.details[i].part.x, def.details[i].part.y, def.details[i].part.z};
        }
    }
};
using Car = std::shared_ptr<const Entry>;
std::mutex registry_lock;
std::vector<Car> registry;
std::atomic<bool> active{false};
bool loaded = false;

struct DrawDiagnostics {
    uint32_t scene = ~0u, mode = ~0u, player_car = 0, selected = 0, tag = 0, mask = 0;
};
thread_local DrawDiagnostics draw_diagnostics;

std::string DiagnosticDir() {
    std::lock_guard lock(registry_lock);
    return registry.empty() ? std::string{} : registry.front()->dir;
}

template <typename Message>
void TraceDraw(uint32_t bit, const std::string& dir, Message&& message) {
    if (draw_diagnostics.mask & bit) return;
    draw_diagnostics.mask |= bit;
    WriteModLog(dir.empty() ? DiagnosticDir() : dir, logx::Level::Info, message());
}

uint32_t TagAt(uint32_t data) {
    if (!safe_mem::CanAccess(data, kStride) || kernel::R16(data + kTag) != kMagic ||
        (kernel::R32(data + kModel) & 0x00ffffffu) != 0x005f7076u ||
        !std::memchr(kernel::HostPtr(data + kModel), 0, kTag - kModel)) return 0;
    return kernel::R32(data + kTag + 2);
}

Car Lookup(uint32_t data) {
    const uint32_t tag = TagAt(data);
    if (!tag) return {};
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) if (car->def.tag == tag) return car;
    return {};
}

uint32_t OwnedAt(uint32_t index) {
    if (index >= kCapacity || index >= safe_mem::Read8(kCount)) return 0;
    return kOwned + kStride * index;
}

Car DrivingEntry(uint32_t& data) {
    if (auto entry = Lookup(data)) return entry;
    if (safe_mem::Read32(kGameMode) != kCareer) return {};
    for (const auto address : {kRaceSettings, kRaceSettingsShadow}) {
        const auto settings = safe_mem::Read32(address);
        const auto staged = safe_mem::Read32(settings + 0x120);
        if (auto entry = Lookup(staged)) {
            data = staged;
            return entry;
        }
    }
    const auto selected = OwnedAt(safe_mem::Read8(kCurrent, 0xff));
    auto entry = Lookup(selected);
    if (!entry) return {};
    // This is called only for the actual local player's vehicle object. Career
    // copies the donor's vehicle data into temporary records, so its selected
    // owned slot is the durable source of visual identity and paint.
    data = selected;
    return entry;
}

uint32_t StableId(const std::string& owner, const std::string& id) {
    uint32_t result = 2166136261u;
    for (unsigned char c : owner + ":" + id) result = (result ^ c) * 16777619u;
    return result ? result : 1;
}

bool ValidText(const std::string& text, size_t limit) {
    return !text.empty() && text.size() <= limit && text.find_first_not_of(' ') != std::string::npos &&
           std::all_of(text.begin(), text.end(), [](unsigned char c) { return c >= 32 && c <= 126 && c != '%'; });
}

bool ValidDetailId(const std::string& id) {
    return !id.empty() && id.size() <= 32 &&
           id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") == std::string::npos;
}

bool ValidateFlame(ExhaustFlame& flame, std::string& error) {
    if (!std::isfinite(flame.x) || !std::isfinite(flame.y) || !std::isfinite(flame.z) ||
        std::abs(flame.x) > 10.0f || std::abs(flame.y) > 10.0f || std::abs(flame.z) > 10.0f) {
        error = "nitro flame position must be within +/-10 meters";
        return false;
    }
    if (!std::isfinite(flame.dx) || !std::isfinite(flame.dy) || !std::isfinite(flame.dz)) {
        error = "nitro flame direction must be finite";
        return false;
    }
    const float len = std::sqrt(flame.dx * flame.dx + flame.dy * flame.dy + flame.dz * flame.dz);
    if (!(len > 1e-4f)) {
        error = "nitro flame direction cannot be zero";
        return false;
    }
    flame.dx /= len;
    flame.dy /= len;
    flame.dz /= len;
    return true;
}

bool ValidateBloom(BloomConfig& bloom, std::string& error) {
    if (!bloom.active) {
        bloom = {};
        return true;
    }
    if (!std::isfinite(bloom.power) || bloom.power < 0.0f || bloom.power > 4.0f) {
        error = "bloom.power must be in 0..4";
        return false;
    }
    if (!std::isfinite(bloom.threshold) || bloom.threshold < 0.0f || bloom.threshold > 1.0f) {
        error = "bloom.threshold must be in 0..1";
        return false;
    }
    if (!std::isfinite(bloom.intensity) || bloom.intensity < 0.0f || bloom.intensity > 4.0f) {
        error = "bloom.intensity must be in 0..4";
        return false;
    }
    return true;
}

bool MatchesVehicle(const Entry& car, const std::string& owner, const std::string& vehicle_id) {
    if (car.def.owner != owner) return false;
    return car.def.id == vehicle_id || std::to_string(car.number) == vehicle_id;
}

// Native arrays are fixed even though the metadata list grows dynamically.
// Resolve against the loaded list and a matching initialized showroom record.
uint32_t Donor(const VehicleDef& def, uint32_t table, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) {
        const auto info = table + 0x28 * i;
        if (kernel::R32(info + 8) != def.type || kernel::R32(info + 0x18) != 0) continue;
        const auto name = safe_mem::ReadSanitizedCString(kernel::R32(info), 22);
        auto key = name;
        for (auto& c : key) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (!name.starts_with("vp_") || key.size() >= kTag - kModel || key == "vp_nothing" ||
            key.starts_with("vp_dlslot") || (!def.physics.empty() && key != def.physics)) continue;
        const auto src = kShowroom + kStride * i;
        if (std::memcmp(kernel::HostPtr(src + kModel), name.c_str(), name.size() + 1) == 0) return i;
    }
    return kModels;
}

void RemoveSlot(const X86Context& caller, uint8_t* base, uint32_t index) {
    const uint8_t current = base[kCurrent];
    const auto selected = safe_mem::Read16(0x0053F2FE);
    if (!base[0x0053F2FC] && selected >= index && selected < base[kCount]) {
        kernel::W16(0x0053F2FE, selected == index ? 0 : selected - 1);
    }
    X86Context ctx = caller;
    ctx.esp -= 128;
    ctx.ecx = kProfile;
    X86_PUSH32(index);
    X86_PUSH32(0);
    __imp__sub_0026BB80(ctx, base);
    if (current != index && current < base[kCount] + 1u) base[kCurrent] = current - (index < current);
    std::memset(base + kOwned + base[kCount] * kStride + kTag, 0, 6);
}

}  // namespace

bool Register(VehicleDef def, const std::string& dir, std::string& error, uint32_t& number) {
    for (auto& c : def.physics) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    if (def.owner.empty() || !ValidText(def.name, 48) || !ValidText(def.id, 48) ||
        def.id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") != std::string::npos) {
        error = "invalid id or display name";
    } else if (def.type > 6 || (!def.physics.empty() && (!ValidText(def.physics, 15) || !def.physics.starts_with("vp_")))) {
        error = "expected a vehicle class and optional stock vp_ model (15 characters max)";
    } else if (!std::isfinite(def.offset_y) || std::abs(def.offset_y) > 5 ||
               !world::ValidCarMesh(def.body_mesh, dir, def.paint_material)) {
        error = "invalid body mesh, paint material or vertical offset";
    } else if (def.wheels.size() > 8 || std::any_of(def.wheels.begin(), def.wheels.end(), [&](const Wheel& w) {
        return !world::ValidCarMesh(w.mesh, dir) || !(std::abs(w.x) <= 10 && std::abs(w.y) <= 10 &&
            std::abs(w.z) <= 10 && w.radius >= 0.05f && w.radius <= 3);
    })) {
        error = "invalid wheel mesh, position or radius";
    } else if (def.has_rider && (!world::ValidCarMesh(def.rider.mesh, dir) ||
               !std::isfinite(def.rider.x) || !std::isfinite(def.rider.y) || !std::isfinite(def.rider.z) ||
               std::abs(def.rider.x) > 10 || std::abs(def.rider.y) > 10 || std::abs(def.rider.z) > 10)) {
        error = "invalid rider attachment mesh or position";
    } else if (def.details.size() > 16) {
        error = "vehicle detail limit is sixteen";
    } else if (def.nitro_flames.size() > kMaxExhaustFlames) {
        error = "nitro flame limit is eight";
    } else {
        for (size_t i = 0; i < def.details.size() && error.empty(); ++i) {
            const auto& detail = def.details[i];
            if (!ValidDetailId(detail.id)) error = "invalid vehicle detail id";
            else if (!world::ValidCarMesh(detail.part.mesh, dir)) error = detail.id + ": invalid mesh";
            else if (!std::isfinite(detail.part.x) || !std::isfinite(detail.part.y) ||
                     !std::isfinite(detail.part.z) || std::abs(detail.part.x) > 10 ||
                     std::abs(detail.part.y) > 10 || std::abs(detail.part.z) > 10)
                error = detail.id + ": invalid position";
            else if (!std::isfinite(detail.emission) || detail.emission < 0 || detail.emission > 4)
                error = detail.id + ": emission must be in 0..4";
            else if (detail.state != "always" && detail.state != "headlights" &&
                     detail.state != "tail_lights" && detail.state != "brake_lights" &&
                     detail.state != "manual")
                error = detail.id + ": unknown state";
            for (size_t j = 0; j < i && error.empty(); ++j) {
                if (def.details[j].id == detail.id) error = detail.id + ": duplicate detail id";
            }
        }
        for (size_t i = 0; i < def.nitro_flames.size() && error.empty(); ++i) {
            ValidateFlame(def.nitro_flames[i], error);
        }
        if (error.empty()) ValidateBloom(def.bloom, error);
        if (!error.empty()) {
            WriteModLog(dir, logx::Level::Warn, def.id + ": " + error);
            return false;
        }
        def.tag = StableId(def.owner, def.id);
        std::lock_guard lock(registry_lock);
        if (registry.size() >= kCapacity) error = "registration limit reached";
        else if (std::any_of(registry.begin(), registry.end(), [&](const Car& c) { return c->def.tag == def.tag; })) {
            error = "duplicate vehicle identity";
        } else {
            number = kModels;
            while (std::any_of(registry.begin(), registry.end(), [&](const Car& c) { return c->number == number; })) ++number;
            registry.push_back(std::make_shared<Entry>(number, std::move(def), dir));
            active.store(true, std::memory_order_release);
            return true;
        }
    }
    return false;
}

bool SetDetail(const std::string& owner, const std::string& vehicle_id,
               const std::string& detail_id, bool enabled) {
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) {
        if (!MatchesVehicle(*car, owner, vehicle_id)) continue;
        for (size_t i = 0; i < car->def.details.size(); ++i) {
            const auto& detail = car->def.details[i];
            if (detail.id != detail_id || detail.state != "manual") continue;
            const uint32_t bit = 1u << i;
            if (enabled) car->manual_details.fetch_or(bit, std::memory_order_relaxed);
            else car->manual_details.fetch_and(~bit, std::memory_order_relaxed);
            return true;
        }
        return false;
    }
    return false;
}

bool SetDetailPosition(const std::string& owner, const std::string& vehicle_id,
                       const std::string& detail_id, float x, float y, float z) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
        std::abs(x) > 10 || std::abs(y) > 10 || std::abs(z) > 10) return false;
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) {
        if (!MatchesVehicle(*car, owner, vehicle_id)) continue;
        for (size_t i = 0; i < car->def.details.size(); ++i) {
            if (car->def.details[i].id != detail_id) continue;
            std::lock_guard detail_lock(car->detail_lock);
            car->detail_positions[i] = {x, y, z};
            return true;
        }
        return false;
    }
    return false;
}

bool SetExhaustPosition(const std::string& owner, const std::string& vehicle_id,
                        float x, float y, float z) {
    return SetDetailPosition(owner, vehicle_id, "exhaust", x, y, z);
}

bool SetNitroFlamePositions(const std::string& owner, const std::string& vehicle_id,
                            std::vector<ExhaustFlame> flames) {
    if (flames.size() > kMaxExhaustFlames) return false;
    std::string error;
    for (auto& flame : flames) {
        if (!ValidateFlame(flame, error)) return false;
    }
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) {
        if (!MatchesVehicle(*car, owner, vehicle_id)) continue;
        std::lock_guard detail_lock(car->detail_lock);
        car->has_custom_flames = true;
        car->flame_positions = std::move(flames);
        return true;
    }
    return false;
}

bool SetNitroFlamePosition(const std::string& owner, const std::string& vehicle_id,
                           float x, float y, float z, float dx, float dy, float dz) {
    return SetNitroFlamePositions(owner, vehicle_id, {{x, y, z, dx, dy, dz}});
}

bool ResetNitroFlames(const std::string& owner, const std::string& vehicle_id) {
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) {
        if (!MatchesVehicle(*car, owner, vehicle_id)) continue;
        std::lock_guard detail_lock(car->detail_lock);
        car->has_custom_flames = false;
        car->flame_positions.clear();
        return true;
    }
    return false;
}

bool SetBloom(const std::string& owner, const std::string& vehicle_id, BloomConfig bloom) {
    std::string error;
    if (!ValidateBloom(bloom, error)) return false;
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) {
        if (!MatchesVehicle(*car, owner, vehicle_id)) continue;
        std::lock_guard detail_lock(car->detail_lock);
        car->bloom = bloom;
        return true;
    }
    return false;
}

bool GetBloom(const std::string& owner, const std::string& vehicle_id, BloomConfig& out) {
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) {
        if (!MatchesVehicle(*car, owner, vehicle_id)) continue;
        std::lock_guard detail_lock(car->detail_lock);
        out = car->bloom;
        return true;
    }
    return false;
}

bool ResetBloom(const std::string& owner, const std::string& vehicle_id) {
    return SetBloom(owner, vehicle_id, {});
}

void Clear() {
    std::lock_guard lock(registry_lock);
    loaded = false;
    registry.clear();
    active.store(false, std::memory_order_release);
}

void FinishLoad() {
    std::lock_guard lock(registry_lock);
    loaded = true;
}

bool UsesMesh(uint32_t id) {
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) {
        if (car->def.body_mesh == id) return true;
        for (const auto& wheel : car->def.wheels) if (wheel.mesh == id) return true;
        if (car->def.has_rider && car->def.rider.mesh == id) return true;
        for (const auto& detail : car->def.details) if (detail.part.mesh == id) return true;
    }
    return false;
}

void RemoveOwner(const std::string& owner) {
    std::lock_guard lock(registry_lock);
    std::erase_if(registry, [&](const Car& car) { return car->def.owner == owner; });
    active.store(!registry.empty(), std::memory_order_release);
}

bool HasVehicles() { return active.load(std::memory_order_acquire); }
bool IsRegisteredCar(uint32_t data) { return HasVehicles() && Lookup(data) != nullptr; }

uint32_t GarageData(uint32_t garage) {
    if (!safe_mem::CanAccess(garage, 0x775)) return 0;
    const auto slot = kernel::R32(garage + 0x72C);
    return slot < 2 ? kernel::R32(garage + 0x71C + 4 * slot) : 0;
}

int CurrentVehicleId() {
    const auto data = OwnedAt(safe_mem::Read8(kCurrent, 0xff));
    if (!data) return -1;
    if (auto car = Lookup(data)) return static_cast<int>(car->number);
    const auto native = safe_mem::Read32(data + 4, ~0u);
    return native < kModels ? static_cast<int>(native) : -1;
}

void SyncGarage(const X86Context& caller, uint8_t* base) {
    if (!base || !safe_mem::CanAccess(kCount, 4 + kCapacity * kStride) ||
        !base[kCount] || base[kCount] > kCapacity || base[kCurrent] >= base[kCount] ||
        caller.esp < 8192 || !safe_mem::CanAccess(caller.esp - 8192, 8192)) return;
    const uint32_t table = safe_mem::Read32(kTable), count = safe_mem::Read16(kTable + 4);
    if (!count || count > kModels || !safe_mem::CanAccess(table, count * 0x28) ||
        !safe_mem::CanAccess(kShowroom, count * kStride)) return;
    std::vector<Car> cars;
    {
        std::lock_guard lock(registry_lock);
        if (!loaded) return;
        cars = registry;
    }
    for (int i = base[kCount] - 1; i >= 0; --i) {
        const auto dst = kOwned + i * kStride;
        const auto tag = TagAt(dst);
        if (!tag) continue;
        const auto found = std::find_if(cars.begin(), cars.end(), [tag](const Car& c) { return c->def.tag == tag; });
        if (found == cars.end()) {
            if (base[kCount] > 1) RemoveSlot(caller, base, i);
            else std::memset(base + dst + kTag, 0, 6);
        }
    }
    for (const auto& car : cars) {
        const auto& def = car->def;
        const auto donor = Donor(def, table, count);
        if (donor == kModels) {
            WriteModLog(car->dir, logx::Level::Warn, def.id + ": no matching stock physics model");
            continue;
        }
        uint32_t i = 0;
        while (i < base[kCount] && TagAt(kOwned + i * kStride) != def.tag) ++i;
        if (i == kCapacity) {
            WriteModLog(car->dir, logx::Level::Warn, def.id + ": garage full (30 cars)");
            continue;
        }
        const auto src = kShowroom + donor * kStride, dst = kOwned + i * kStride;
        if (i < base[kCount] && !std::strcmp(reinterpret_cast<const char*>(base + src + kModel),
                                             reinterpret_cast<const char*>(base + dst + kModel))) {
            kernel::W32(dst + 4, donor);
            continue;
        }
        const bool replacing = i < base[kCount];
        std::array<uint8_t, 5> paint{};
        if (replacing) std::memcpy(paint.data(), base + dst + 0x3F, paint.size());
        X86Context ctx = caller;
        ctx.esp -= 128;
        ctx.ecx = dst;
        X86_PUSH32(src);
        X86_PUSH32(0);
        __imp__sub_00271E20(ctx, base);
        kernel::W32(dst + 4, donor);
        base[dst + 0xE2] = 1;
        kernel::W16(dst + kTag, kMagic);
        kernel::W32(dst + kTag + 2, def.tag);
        std::memset(base + dst + kNickname, 0, 13);
        def.name.copy(reinterpret_cast<char*>(base + dst + kNickname), 12);
        if (replacing) std::memcpy(base + dst + 0x3F, paint.data(), paint.size());
        else ++base[kCount];
        WriteModLog(car->dir, logx::Level::Info, def.id + ": garage slot " + std::to_string(i + 1) +
                    ", physics " + safe_mem::ReadSanitizedCString(src + kModel, 22));
    }
}

namespace {

using RGB = std::array<float, 3>;

bool ReadPaint(uint32_t data, uint32_t model, RGB& rgb) {
    uint32_t color = safe_mem::Read32(model + 0x2E8);
    if (!safe_mem::CanAccess(color, 0x1270)) return false;
    const uint32_t finish = safe_mem::Read8(data + 0x3F), index = safe_mem::Read8(data + 0x40);
    if (finish > 6) return false;
    uint32_t entry = color + 0x1228;
    if (index != 255) {
        // The native paint draw normally resolves a palette entry just before drawing.
        const auto palette = safe_mem::Read32(0x00509E1C);
        if (!safe_mem::CanAccess(palette, 0x7C) || index >= kernel::R32(palette + 0x60 + 4 * finish)) return false;
        const auto colors = kernel::R32(palette + 0x48 + 4 * finish);
        if (!safe_mem::CanAccess(colors, (index + 1) * 0x48)) return false;
        entry = colors + index * 0x48;
    }
    const float brightness = finish == 1 ? safe_mem::ReadF32(entry + 0x24, 1) : 1;
    for (int k = 0; k < 3; ++k) {
        const float value = safe_mem::ReadF32(entry + 0x2C + 4 * k) * brightness;
        if (!std::isfinite(value)) return false;
        rgb[k] = std::clamp(value, 0.f, 1.f);
    }
    return true;
}

struct Motion {
    uint32_t vehicle = 0;
    bool positioned = false;
    uint32_t car = 0;
    Matrix34 last{};
    float travel = 0;
    float ground_raise = 0;
    bool ready = false, reported_garage = false, reported_driving = false;

    void Update(const Matrix34& frame) {
        float advance = 0;
        for (int k = 0; k < 3; ++k) advance += (frame[9+k] - last[9+k]) * frame[6+k];
        if (positioned && std::abs(advance) < 15) travel += advance;
        positioned = true;
        last = frame;
    }
};
thread_local Motion motion;

Matrix34 WheelFrame(const Matrix34& frame, const Wheel& wheel, float travel, float steering) {
    const float yaw = wheel.steer ? steering : 0;
    const float sy = std::sin(yaw), cy = std::cos(yaw);
    const float roll = travel / wheel.radius, sr = std::sin(roll), cr = std::cos(roll);
    Matrix34 world;
    for (int k = 0; k < 3; ++k) {
        const float x = frame[k], y = frame[3+k], z = frame[6+k];
        const float back = sy * x + cy * z;
        world[k] = cy * x - sy * z;
        world[3+k] = cr * y + sr * back;
        world[6+k] = cr * back - sr * y;
        world[9+k] = frame[9+k] + x * wheel.x + y * wheel.y + z * wheel.z;
    }
    return world;
}

Matrix34 AttachmentFrame(const Matrix34& frame, const Attachment& attachment) {
    Matrix34 world = frame;
    for (int k = 0; k < 3; ++k) {
        world[9 + k] += frame[k] * attachment.x + frame[3 + k] * attachment.y +
                        frame[6 + k] * attachment.z;
    }
    return world;
}

Matrix34 RiderFrame(const Matrix34& frame, const Attachment& rider,
                    const RiderAnimation& animation, float steering, float speed,
                    float braking) {
    const float speed_mix = std::clamp(std::abs(speed) / 120.0f, 0.0f, 1.0f);
    const float lean = -steering * speed_mix * animation.lean;
    const float turn = -steering * animation.turn;
    const float pitch = -braking * animation.brake;
    const float tucked = speed_mix * animation.tuck;

    const float cy = std::cos(turn), sy = std::sin(turn);
    const float cr = std::cos(lean), sr = std::sin(lean);
    const float cp = std::cos(pitch), sp = std::sin(pitch);
    const float yaw[3][3] = {{cy, 0, sy}, {0, 1, 0}, {-sy, 0, cy}};
    const float roll[3][3] = {{cr, -sr, 0}, {sr, cr, 0}, {0, 0, 1}};
    const float tilt[3][3] = {{1, 0, 0}, {0, cp, -sp}, {0, sp, cp}};
    float rotation[3][3]{};
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            for (int k = 0; k < 3; ++k) {
                for (int j = 0; j < 3; ++j) {
                    rotation[row][column] += yaw[row][k] * roll[k][j] * tilt[j][column];
                }
            }
        }
    }

    Matrix34 world = AttachmentFrame(frame, rider);
    for (int row = 0; row < 3; ++row) {
        world[9 + row] -= frame[3 + row] * tucked * 0.35f;
        world[9 + row] -= frame[6 + row] * tucked;
    }
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            world[column * 3 + row] = 0;
            for (int k = 0; k < 3; ++k) {
                world[column * 3 + row] += frame[k * 3 + row] * rotation[k][column];
            }
        }
    }
    return world;
}

constexpr float kMaxGroundRaise = 1.0f;

std::array<float, 3> TransformPoint(const Matrix34& frame, float x, float y, float z,
                                    const Scale3& scale) {
    std::array<float, 3> world{};
    const float local[] = {x * scale.x, y * scale.y, z * scale.z};
    for (int k = 0; k < 3; ++k) {
        world[k] = frame[9 + k] + frame[k] * local[0] +
                   frame[3 + k] * local[1] + frame[6 + k] * local[2];
    }
    return world;
}

float GroundRaise(const X86Context& ctx, uint8_t* base, const Matrix34& frame,
                  const VehicleDef& def, const Scale3& scale) {
    auto probe = [&](const std::array<float, 3>& point, float contact_height) {
        const float bottom_margin = std::max(0.5f, contact_height + 0.5f);
        const float top = point[1] + kMaxGroundRaise;
        const float bottom = point[1] - bottom_margin;
        X86Context probe_ctx = ctx;
        float ground_y = 0.0f;
        if (!cheats::ProbeWorldGroundY(probe_ctx, base, point[0], point[2], top, bottom, ground_y)) {
            return 0.0f;
        }
        const float raise = ground_y + contact_height - point[1];
        return raise > 0.002f && raise <= kMaxGroundRaise ? raise : 0.0f;
    };

    float raise = 0.0f;
    if (!def.wheels.empty()) {
        for (const auto& wheel : def.wheels) {
            const auto point = TransformPoint(frame, wheel.x, wheel.y, wheel.z, scale);
            raise = std::max(raise, probe(point, wheel.radius * scale.y));
        }
        return raise;
    }

    world::MeshGroundPoint point{};
    if (!world::GetMeshGroundPoint(def.body_mesh, point)) return 0.0f;
    return probe(TransformPoint(frame, point.x, point.y, point.z, scale), 0.0f);
}

}  // namespace

bool Draw(const X86Context& ctx, uint8_t* base) {
    const uint32_t model = ctx.ecx, pass = safe_mem::Read32(ctx.esp + 4);
    if (!safe_mem::CanAccess(model, 0x2EC)) return false;
    const auto car = safe_mem::Read32(model - 4);
    if (!safe_mem::CanAccess(car, 0x20)) return false;
    const auto app = safe_mem::Read32(kApp);
    const auto scene = safe_mem::Read32(app + 4, ~0u);
    const auto mode = safe_mem::Read32(kGameMode, ~0u);
    const auto manager = safe_mem::Read32(kPlayers);
    const auto player = safe_mem::Read32(manager + 8);
    const auto player_car = safe_mem::Read32(player + 0x14);
    const auto selected = OwnedAt(safe_mem::Read8(kCurrent, 0xff));
    const auto selected_tag = TagAt(selected);
    if (draw_diagnostics.scene != scene || draw_diagnostics.mode != mode ||
        draw_diagnostics.player_car != player_car || draw_diagnostics.selected != selected ||
        draw_diagnostics.tag != selected_tag) {
        draw_diagnostics = {scene, mode, player_car, selected, selected_tag, 0};
    }
    TraceDraw(1, {}, [&] {
        return "vehicle draw hook: state=" + std::to_string(scene) + ", mode=" + std::to_string(mode) +
               ", pass=" + std::to_string(pass) + ", object=" + std::to_string(car) +
               ", player=" + std::to_string(player_car);
    });
    const bool local = car == player_car;
    if (local) {
        const uint32_t pass_bit = pass == 0x100 ? 2u : pass == 0x80 ? 4u : pass == 4 ? 8u : 16u;
        TraceDraw(pass_bit, {}, [&] {
            const auto runtime = safe_mem::Read32(player + 0x10);
            return "local vehicle draw: state=" + std::to_string(scene) + ", pass=" + std::to_string(pass) +
                   ", selected=" + std::to_string(selected) + ", selected_tag=" +
                   std::to_string(selected_tag) + ", data=" + std::to_string(runtime) +
                   ", data_tag=" + std::to_string(TagAt(runtime));
        });
    }
    const bool driving = scene == 2;
    uint32_t data = 0;
    Car entry;
    if (driving) {
        if (!local) return false;
        if (cheats::IsOnlineCruiseActive() || online::IsInOnlineRaceSession() || cheats::IsNativeReplayPlaybackActive()) {
            TraceDraw(32, {}, [] { return "local vehicle draw skipped by online or replay guard"; });
            return false;
        }
        data = safe_mem::Read32(player + 0x10);
        entry = DrivingEntry(data);
    } else if (scene == 5) {
        const auto garage = safe_mem::Read32(kGarage);
        if (!safe_mem::CanAccess(garage, 0x730)) return false;
        for (uint32_t i = 0; i < 2; ++i) {
            if (car == kernel::R32(garage + 0x714 + 4 * i)) data = kernel::R32(garage + 0x71C + 4 * i);
        }
        entry = Lookup(data);
    } else {
        if (local) TraceDraw(32, {}, [&] {
            return "local vehicle draw skipped: unsupported app state=" + std::to_string(scene);
        });
        return false;
    }
    if (!entry) {
        if (local) TraceDraw(32, {}, [&] {
            return "local vehicle draw has no registered selection: mode=" + std::to_string(mode) +
                   ", slot=" + std::to_string(safe_mem::Read8(kCurrent, 0xff)) +
                   ", selected_tag=" + std::to_string(selected_tag);
        });
        return false;
    }
    if (driving) TraceDraw(64, entry->dir, [&] {
        return "local vehicle resolved to mod " + entry->def.id + " (" + std::to_string(entry->number) + ")";
    });
    // Once a car is identified as a mod vehicle, no native pass may draw the
    // donor model. The custom mesh is submitted only in the main pass below;
    // this also blocks native glass, lamps and LOD parts when their pass runs
    // before the main pass or uses a different flag.
    if (pass != 0x100) return true;
    if (entry->def.tag != motion.vehicle || car != motion.car) {
        motion = {};
        motion.vehicle = entry->def.tag;
        motion.car = car;
    }
    motion.ready = false;
    Matrix34 frame;
    // The model update copies the vehicle pose to this field at 0xFEFB2.
    std::memcpy(frame.data(), base + model + 0x98, sizeof(frame));
    if (!std::all_of(frame.begin(), frame.end(), [](float f) { return std::isfinite(f); })) {
        if (driving) TraceDraw(128, entry->dir, [] { return "local vehicle draw rejected: non-finite render pose"; });
        return false;
    }
    for (int i = 0; i < 9; i += 3) {
        const float norm = frame[i]*frame[i] + frame[i+1]*frame[i+1] + frame[i+2]*frame[i+2];
        if (norm < 0.98f || norm > 1.02f) {
            if (driving) TraceDraw(128, entry->dir, [&] {
                return "local vehicle draw rejected: invalid render basis=" + std::to_string(i / 3);
            });
            return false;
        }
    }
    const auto& def = entry->def;
    if (driving) motion.Update(frame);
    else motion.positioned = false;
    const auto steer = driving ? std::clamp(Telemetry().steer_axis.load(), -1.f, 1.f) * -0.55f : 0.f;
    for (int k = 0; k < 3; ++k) frame[9+k] += def.offset_y * frame[3+k];
    const Scale3 scale = driving ? vehicle::GetScale() : Scale3{};
    if (driving) {
        const float ground_raise = GroundRaise(ctx, base, frame, def, scale);
        motion.ground_raise = ground_raise;
        if (ground_raise > 0.0f) {
            frame[10] += ground_raise;
            TraceDraw(512, entry->dir, [&] {
                return "local vehicle visual raised " + std::to_string(ground_raise) +
                       " m to match road contact";
            });
        }
    }
    const vehicle::CarScale scaling{frame, scale};
    std::vector<world::CarPart> parts;
    parts.reserve(1 + def.wheels.size() + def.has_rider + def.details.size());
    parts.push_back({def.body_mesh, frame});
    if (def.paint_material >= 0 && ReadPaint(data, model, parts.front().paint)) {
        parts.front().paint_material = def.paint_material;
    }
    for (const auto& wheel : def.wheels) {
        parts.push_back({wheel.mesh, WheelFrame(frame, wheel, driving ? motion.travel : 0.f, steer)});
    }
    const uint32_t visual_model = safe_mem::Read32(car + 0x0Cu);
    const uint32_t simulation = safe_mem::Read32(car + 0x08u);
    const bool headlights = driving && visual_model && safe_mem::Read8(visual_model + 0x132u) != 0;
    const float brake_value = driving && simulation ? safe_mem::ReadF32(simulation + 0x74u, 0.0f) : 0.0f;
    const float brake = std::isfinite(brake_value) ? std::clamp(brake_value, 0.0f, 1.0f) : 0.0f;
    if (def.has_rider && !(driving && media::HideRider(car))) {
        const float steer_value = driving
            ? std::clamp(Telemetry().steer_axis.load(std::memory_order_relaxed), -1.0f, 1.0f)
            : 0.0f;
        const float speed_value = driving ? Telemetry().speed_kmh.load(std::memory_order_relaxed) : 0.0f;
        const float rider_steering = std::isfinite(steer_value) ? steer_value : 0.0f;
        const float speed = std::isfinite(speed_value) ? speed_value : 0.0f;
        parts.push_back({def.rider.mesh, RiderFrame(frame, def.rider, def.rider_animation,
                                                   rider_steering, speed, brake)});
    }
    const uint32_t manual = entry->manual_details.load(std::memory_order_relaxed);
    std::array<std::array<float, 3>, 16> detail_positions;
    BloomConfig bloom;
    {
        std::lock_guard lock(entry->detail_lock);
        detail_positions = entry->detail_positions;
        bloom = entry->bloom;
    }
    for (size_t i = 0; i < def.details.size(); ++i) {
        const auto& detail = def.details[i];
        const bool enabled = detail.state == "always" ||
                             (detail.state == "headlights" && headlights) ||
                             (detail.state == "tail_lights" && headlights) ||
                             (detail.state == "brake_lights" && brake > 0.08f) ||
                             (detail.state == "manual" && (manual & (1u << i)) != 0);
        if (!enabled) continue;
        Attachment positioned = detail.part;
        positioned.x = detail_positions[i][0];
        positioned.y = detail_positions[i][1];
        positioned.z = detail_positions[i][2];
        parts.push_back({positioned.mesh, AttachmentFrame(frame, positioned), -1, {}, detail.emission});
    }
    for (auto& part : parts) {
        if (!scaling.Transform(part.matrix)) return false;
        part.bloom = bloom;
    }
    motion.ready = def.obj.empty() ? world::DrawCarParts(ctx, base, parts) : world::DrawObjParts(parts);
    if (driving && !motion.ready) TraceDraw(256, entry->dir, [] { return "local vehicle OBJ submission failed"; });
    bool& reported = driving ? motion.reported_driving : motion.reported_garage;
    if (motion.ready && !reported) {
        reported = true;
        WriteModLog(entry->dir, logx::Level::Info, def.id + ": submitted vehicle " + std::to_string(entry->number) +
                    (driving ? " in driving scene" : " in garage"));
    }
    return motion.ready;
}

namespace {

Matrix34 FlameMatrix(const Matrix34& frame, const ExhaustFlame& flame, const Scale3& scale) {
    const float rx = frame[0], ry = frame[1], rz = frame[2];
    const float ux = frame[3], uy = frame[4], uz = frame[5];
    const float bx = frame[6], by = frame[7], bz = frame[8];

    auto norm3 = [](float& x, float& y, float& z, float fx, float fy, float fz) {
        const float len = std::sqrt(x * x + y * y + z * z);
        if (len > 1e-5f) {
            x /= len; y /= len; z /= len;
        } else {
            x = fx; y = fy; z = fz;
        }
    };

    float zx = rx * flame.dx + ux * flame.dy + bx * flame.dz;
    float zy = ry * flame.dx + uy * flame.dy + by * flame.dz;
    float zz = rz * flame.dx + uz * flame.dy + bz * flame.dz;
    norm3(zx, zy, zz, bx, by, bz);

    float ref_x = std::abs(flame.dy) < 0.9f ? ux : (flame.dy > 0.0f ? -bx : bx);
    float ref_y = std::abs(flame.dy) < 0.9f ? uy : (flame.dy > 0.0f ? -by : by);
    float ref_z = std::abs(flame.dy) < 0.9f ? uz : (flame.dy > 0.0f ? -bz : bz);

    // right = normalize(ref x back)
    float xx = ref_y * zz - ref_z * zy;
    float xy = ref_z * zx - ref_x * zz;
    float xz = ref_x * zy - ref_y * zx;
    norm3(xx, xy, xz, rx, ry, rz);

    // up = normalize(back x right)
    float yx = zy * xz - zz * xy;
    float yy = zz * xx - zx * xz;
    float yz = zx * xy - zy * xx;
    norm3(yx, yy, yz, ux, uy, uz);

    const float lx = flame.x * scale.x;
    const float ly = flame.y * scale.y;
    const float lz = flame.z * scale.z;
    return Matrix34{
        xx, xy, xz,
        yx, yy, yz,
        zx, zy, zz,
        frame[9] + rx * lx + ux * ly + bx * lz,
        frame[10] + ry * lx + uy * ly + by * lz,
        frame[11] + rz * lx + uz * ly + bz * lz,
    };
}

}  // namespace

bool UpdateExhaustFlames(X86Context& ctx, uint8_t* base) {
    if (!base || !HasVehicles()) return false;
    const uint32_t nos_fx = ctx.ecx;
    if (!safe_mem::CanAccess(nos_fx, 4u)) return false;
    const uint32_t model = safe_mem::Read32(nos_fx);
    if (!safe_mem::CanAccess(model, 0x2F4u)) return false;
    const auto app = safe_mem::Read32(kApp);
    if (safe_mem::Read32(app + 4u, ~0u) != 2u) return false;
    if (cheats::IsOnlineCruiseActive() || online::IsInOnlineRaceSession() ||
        cheats::IsNativeReplayPlaybackActive()) return false;
    const auto manager = safe_mem::Read32(kPlayers);
    const auto player = safe_mem::Read32(manager + 8u);
    const auto player_car = safe_mem::Read32(player + 0x14u);
    if (!player_car || safe_mem::Read32(model - 4u) != player_car) return false;
    uint32_t data = safe_mem::Read32(player + 0x10u);
    Car entry = DrivingEntry(data);
    if (!entry) return false;

    bool has_custom = false;
    std::vector<ExhaustFlame> flames;
    {
        std::lock_guard lock(entry->detail_lock);
        has_custom = entry->has_custom_flames;
        if (has_custom) flames = entry->flame_positions;
    }
    if (!has_custom) return false;
    if (flames.size() > kMaxExhaustFlames) flames.resize(kMaxExhaustFlames);

    const uint32_t model_data = safe_mem::Read32(model + 0x18u);
    const uint32_t upgrades = safe_mem::Read32(model + 0x2F0u);
    const uint32_t skeleton = safe_mem::Read32(model + 0xD0u);
    const uint32_t count = static_cast<uint32_t>(flames.size());
    if (!model_data || !safe_mem::CanAccess(model_data + 0x3194u, 4u) ||
        (count && !safe_mem::CanAccess(model_data + 0x296Cu, count * 4u)) ||
        !upgrades || !safe_mem::CanAccess(upgrades + 0x11ECu, 4u) ||
        !skeleton || !safe_mem::CanAccess(skeleton + 0x10u, 4u)) {
        return false;
    }
    if (ctx.esp < 8192u || !safe_mem::CanAccess(ctx.esp - 8192u, 8192u)) return false;

    Matrix34 frame;
    std::memcpy(frame.data(), base + model + 0x98u, sizeof(frame));
    if (!std::all_of(frame.begin(), frame.end(), [](float f) { return std::isfinite(f); })) {
        return false;
    }
    for (int i = 0; i < 9; i += 3) {
        const float norm = frame[i] * frame[i] + frame[i + 1] * frame[i + 1] + frame[i + 2] * frame[i + 2];
        if (norm < 0.98f || norm > 1.02f) return false;
    }
    for (int k = 0; k < 3; ++k) frame[9 + k] += entry->def.offset_y * frame[3 + k];
    if (entry->def.tag == motion.vehicle && player_car == motion.car && motion.ground_raise > 0.0f) {
        frame[10] += motion.ground_raise;
    }
    const Scale3 scale = vehicle::GetScale();

    const uint32_t saved_esp = ctx.esp;
    const uint32_t ret_addr = kernel::R32(saved_esp);
    const uint32_t arg1 = kernel::R32(saved_esp + 4u);
    const uint32_t scratch = (saved_esp - 512u) & ~15u;
    for (uint32_t i = 0; i < count; ++i) {
        const Matrix34 mat = FlameMatrix(frame, flames[i], scale);
        std::memcpy(base + scratch + i * sizeof(Matrix34), mat.data(), sizeof(Matrix34));
    }

    const uint32_t saved_count = kernel::R32(model_data + 0x170Cu);
    const uint32_t saved_flag = kernel::R32(model_data + 0x3190u);
    const uint32_t saved_upg_idx = kernel::R32(upgrades + 0x11E4u);
    const uint8_t saved_upg_on = base[upgrades + 0x11E8u];
    const uint32_t saved_palette = kernel::R32(skeleton + 0x0Cu);
    std::array<uint32_t, kMaxExhaustFlames> saved_bones{};
    for (uint32_t i = 0; i < count; ++i) {
        saved_bones[i] = kernel::R32(model_data + 0x296Cu + i * 4u);
        kernel::W32(model_data + 0x296Cu + i * 4u, i);
    }

    // Force sub_00113F20 through its custom-exhaust branch using our scratch Matrix34 palette.
    kernel::W32(model_data + 0x170Cu, count);
    kernel::W32(model_data + 0x3190u, count == 0u ? 1u : 0u);
    kernel::W32(upgrades + 0x11E4u, 0u);
    base[upgrades + 0x11E8u] = 1u;
    kernel::W32(skeleton + 0x0Cu, scratch);

    ctx.esp = scratch - 16u;
    kernel::W32(ctx.esp, ret_addr);
    kernel::W32(ctx.esp + 4u, arg1);
    __imp__sub_00113F20(ctx, base);
    ctx.esp = saved_esp + 8u;

    kernel::W32(skeleton + 0x0Cu, saved_palette);
    base[upgrades + 0x11E8u] = saved_upg_on;
    kernel::W32(upgrades + 0x11E4u, saved_upg_idx);
    for (uint32_t i = 0; i < count; ++i) {
        kernel::W32(model_data + 0x296Cu + i * 4u, saved_bones[i]);
    }
    kernel::W32(model_data + 0x3190u, saved_flag);
    kernel::W32(model_data + 0x170Cu, saved_count);
    return true;
}

namespace {

constexpr uint32_t kDisabled = 0x004582F8;  // Native SWF status string "5".

bool GarageMovie(uint32_t garage, uint32_t movie) {
    return movie && safe_mem::CanAccess(garage, 0x775) && kernel::R32(garage + 0x18) == movie;
}

// Root entries in the paint movie can vary by model. Read the name at the
// same index as the status, so a vehicle with a different order stays safe.
bool IsChoice(const X86Context& caller, uint8_t* base, uint32_t names, uint32_t index, const char* expected) {
    if (index >= 128 || caller.esp < 0x1100 || !safe_mem::CanAccess(caller.esp - 0x1100, 0x1100)) return false;
    X86Context ctx = caller;
    const auto result = (ctx.esp - 128) & ~15u;
    ctx.esp = result;
    kernel::W32(result, 0);
    kernel::W32(result + 4, 7);
    X86_PUSH32(result);
    X86_PUSH32(index);
    X86_PUSH32(names);
    X86_PUSH32(0);
    __imp__sub_00139650(ctx, base);
    return (ctx.eax & 255) && safe_mem::ReadSanitizedCString(kernel::R32(result), 40) == expected;
}

bool SuppressChoice(const X86Context& ctx, uint8_t* base) {
    if (!HasVehicles()) return false;
    const auto garage = safe_mem::Read32(kGarage);
    if (!GarageMovie(garage, ctx.ecx)) return false;
    const auto key = safe_mem::ReadSanitizedCString(safe_mem::Read32(ctx.esp + 4), 48);
    if (key != "ShopStatus" && key != "UpgradeTypesStatus" && key != "PaintTypeStatus") return false;
    const auto car = Lookup(GarageData(garage));
    if (!car) return false;
    const auto index = safe_mem::Read32(ctx.esp + 8);
    if (key == "ShopStatus") return car->def.paint_material < 0 || index != 1;
    if (base[garage + 0x774] != 2) return false;
    if (key == "UpgradeTypesStatus") return !IsChoice(ctx, base, 0x0045967C, index, "Paint");
    return !IsChoice(ctx, base, 0x004591A8, index, "Gloss");
}

bool BlockEdit(uint32_t garage) {
    if (!HasVehicles()) return false;
    const auto car = Lookup(GarageData(garage));
    if (!car) return false;
    const auto shop = safe_mem::Read8(garage + 0x774);
    if (shop == 5) return false;
    if (shop != 2 || car->def.paint_material < 0) return true;
    const auto depth = kernel::R32(garage + 0x448);
    if (depth > 6) return true;
    // Before a submenu opens its selected name is available, but its id is not.
    const auto first = safe_mem::ReadSanitizedCString(garage + 0x1C8, 40);
    if (first != "Paint" && first != "Gloss") return true;
    if (first == "Paint" && depth > 0) {
        const auto finish = safe_mem::ReadSanitizedCString(garage + 0x1F0, 40);
        if (finish != "Gloss" && finish != "custom") return true;
    }
    return false;
}

bool BlockRequest(const X86Context& ctx) {
    const uint32_t pc = safe_mem::Read32(ctx.esp);
    if (pc != 0x14E341 && pc != 0x14E417 && pc != 0x14E46D && pc != 0x14E4B7 &&
        pc != 0x14EBD9 && pc != 0x1533C9 && pc != 0x153400) return false;
    const auto garage = safe_mem::Read32(kGarage);
    if (!GarageMovie(garage, ctx.ecx)) return false;
    const auto data = GarageData(garage);
    if (pc == 0x14EBD9) {
        if (kernel::R32(garage + 0x1B0) != 0x56) return false;
        const auto car = Lookup(data);
        return car && (car->def.paint_material < 0 || kernel::R32(garage + 0x490) != 2 ||
                       kernel::R32(garage + 0x1B4) != 0x5A);
    }
    if (pc == 0x1533C9 || pc == 0x153400) return BlockEdit(garage);
    const auto target = OwnedAt(kernel::R32(garage + 0x490) - 1);
    const auto current = OwnedAt(safe_mem::Read8(garage + 0x731));
    if (TagAt(data) || TagAt(target) || TagAt(current)) return true;
    if (pc == 0x14E341) return safe_mem::Read8(kCount) >= kCapacity;
    return false;
}

}  // namespace

bool IgnoreOwnershipComparison(uint32_t name) {
    if (name < kOwned + kModel || name >= kShowroom || (name - kOwned - kModel) % kStride) return false;
    return TagAt(name - kModel) != 0;
}

}  // namespace game::mods::cars

// Only these two comparisons consume the result as equality, never as an
// array index. A stock purchase must still succeed when a mod uses its model.
X86_FUNC(sub_00270AE0) {
    const auto pc = X86_MEM32(ctx.esp);
    if ((pc == 0x142A91 || pc == 0x14390C) && game::mods::cars::TagAt(ctx.ecx)) {
        ctx.eax = ~0u;
        ctx.esp += 4;
        return;
    }
    __imp__sub_00270AE0(ctx, base);
}

// A custom paint purchase normally sets an unlock bit and the donor's resale
// price. The native per-car paint coordinates have already been applied here.
X86_FUNC(sub_00273300) {
    using namespace game::mods::cars;
    if (X86_MEM32(ctx.esp) == 0x14BBB7 && TagAt(GarageData(game::safe_mem::Read32(kGarage)))) {
        ctx.eax = 1;
        ctx.esp += 16;
        return;
    }
    __imp__sub_00273300(ctx, base);
}

X86_FUNC(sub_00139520) {
    using namespace game::mods::cars;
    const auto pc = X86_MEM32(ctx.esp);
    if ((pc == 0x14398B || pc == 0x1439AA) && TagAt(GarageData(game::safe_mem::Read32(kGarage)))) {
        kernel::W32(ctx.esp + 8, 0);
    }
    __imp__sub_00139520(ctx, base);
}

// The garage's Names field is a display string. Keep the model key in
// Profilename for native logo and class lookups. The SWF setter copies text.
X86_FUNC(sub_001395E0) {
    using namespace game::mods::cars;
    const auto pc = X86_MEM32(ctx.esp);
    if ((pc == 0x14DDED || pc == 0x14E674) && HasVehicles()) {
        const auto nickname = X86_MEM32(ctx.esp + 8);
        const auto offset = nickname - kOwned - kNickname;
        if (offset < kCapacity * kStride && offset % kStride == 0) {
            auto car = Lookup(OwnedAt(offset / kStride));
            if (car && ctx.esp > 0x1100 && game::safe_mem::CanAccess(ctx.esp - 0x1100, 0x1100)) {
                const auto sp = ctx.esp;
                const auto name = sp - 64;
                std::memcpy(base + name, car->def.name.c_str(), car->def.name.size() + 1);
                ctx.esp = sp - 80;
                kernel::W32(ctx.esp, pc);
                kernel::W32(ctx.esp + 4, kernel::R32(sp + 4));
                kernel::W32(ctx.esp + 8, name);
                __imp__sub_001395E0(ctx, base);
                ctx.esp = sp + 12;
                return;
            }
        }
    }
    __imp__sub_001395E0(ctx, base);
}

X86_FUNC(sub_00139540) {
    using namespace game::mods::cars;
    if (SuppressChoice(ctx, base)) kernel::W32(ctx.esp + 12, kDisabled);
    __imp__sub_00139540(ctx, base);
}

X86_FUNC(sub_00139590) {
    if (game::mods::cars::SuppressChoice(ctx, base)) kernel::W32(ctx.esp + 12, 5);
    __imp__sub_00139590(ctx, base);
}

X86_FUNC(sub_00139690) {
    const auto pc = game::safe_mem::Read32(ctx.esp);
    if ((pc < 0x14E341 || pc > 0x14EBD9) && pc != 0x1533C9 && pc != 0x153400) {
        __imp__sub_00139690(ctx, base);
        return;
    }
    const auto caller = ctx;
    // The getter uses its argument slot as an output buffer at 1396A0.
    const auto key = game::safe_mem::Read32(caller.esp + 4);
    __imp__sub_00139690(ctx, base);
    if (ctx.eax != 1 || !game::mods::cars::BlockRequest(caller)) return;
    ctx.eax = 0;
    if (caller.esp < 0x1100 || !game::safe_mem::CanAccess(caller.esp - 0x1100, 0x1100)) return;
    X86Context clear = caller;
    clear.esp -= 140;
    kernel::W32(clear.esp, 0);
    kernel::W32(clear.esp + 4, key);
    kernel::W32(clear.esp + 8, 0);
    __imp__sub_00139520(clear, base);
}

X86_FUNC(sub_0014D4F0) {
    if (game::mods::cars::BlockEdit(ctx.ecx)) { ctx.esp += 4; return; }
    __imp__sub_0014D4F0(ctx, base);
}

X86_FUNC(sub_001519D0) {
    if (game::mods::cars::BlockEdit(ctx.ecx)) { ctx.esp += 4; return; }
    __imp__sub_001519D0(ctx, base);
}

X86_FUNC(sub_0014B9C0) {
    if (game::mods::cars::BlockEdit(ctx.ecx)) { ctx.esp += 4; return; }
    __imp__sub_0014B9C0(ctx, base);
}

X86_FUNC(sub_00150DE0) {
    game::mods::cars::SyncGarage(ctx, base);
    __imp__sub_00150DE0(ctx, base);
}

X86_FUNC(sub_0026CBB0) {
    const auto profile = ctx.ecx;
    __imp__sub_0026CBB0(ctx, base);
    if (profile == game::mods::cars::kProfile) game::mods::cars::SyncGarage(ctx, base);
}

X86_FUNC(sub_00270AC0) {
    const auto dst = ctx.ecx;
    const auto old = game::mods::cars::TagAt(dst);
    __imp__sub_00270AC0(ctx, base);
    if (old && old == game::mods::cars::TagAt(dst)) {
        std::memset(base + dst + game::mods::cars::kTag, 0, 6);
    }
}

// Native sale iterates backwards deleting every profile with the sold model name.
X86_FUNC(sub_0026BB80) {
    using namespace game::mods::cars;
    const auto index = game::safe_mem::Read32(ctx.esp + 4, ~0u);
    if (ctx.ecx == kProfile && game::safe_mem::Read32(ctx.esp) == 0x14E5EE && index < kCapacity &&
        TagAt(kOwned + kStride * index)) {
        ctx.esp += 8;
        return;
    }
    __imp__sub_0026BB80(ctx, base);
}

X86_FUNC(sub_00113F20) {
    if (game::mods::cars::UpdateExhaustFlames(ctx, base)) return;
    __imp__sub_00113F20(ctx, base);
}
