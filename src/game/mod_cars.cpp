#include "game/mod_cars.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <locale>
#include <memory>
#include <mutex>
#include <sstream>
#include <string_view>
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
X86_EXTERN_FUNC(__imp__sub_001395F0);
X86_EXTERN_FUNC(__imp__sub_00139690);
X86_EXTERN_FUNC(__imp__sub_00139650);
X86_EXTERN_FUNC(__imp__sub_00139520);
X86_EXTERN_FUNC(__imp__sub_0014D4F0);
X86_EXTERN_FUNC(__imp__sub_0014D180);
X86_EXTERN_FUNC(__imp__sub_00146B90);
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
constexpr uint32_t kProfileManager = 0x00557F0C;
constexpr uint32_t kGameMode = 0x0053F2D4, kCareer = 2;
constexpr uint32_t kRaceSettings = 0x0053F2E0, kRaceSettingsShadow = 0x0053F2E4;
constexpr uint32_t kApp = 0x00557ED0, kPlayers = 0x00558814;
// Assignment at 271E30 copies all 22 bytes. Keep the native name, its NUL,
// a two-byte signature and a folder-scoped id in that same field.
constexpr uint32_t kTag = kNickname - 6, kMagic = 0xC34D;
static_assert(kOwned + kCapacity * kStride == kShowroom);

struct GarageSelection {
    uint32_t garage = 0, movie = 0, data = 0, row = 0;
    const char* category = nullptr;
    const AppearanceOption* option = nullptr;  // null on the implicit stock row
    uint32_t shop = 0, depth = 0;
    std::array<uint32_t, 6> parents{};

    bool operator==(const GarageSelection&) const = default;
};

struct Entry {
    uint32_t number;
    VehicleDef def;
    std::string dir;
    mutable std::atomic<uint32_t> manual_details{0};
    mutable std::mutex detail_lock;
    mutable std::array<std::array<float, 3>, 16> detail_positions{};
    mutable std::vector<VehicleComponent> components;
    // Keep loaded component assets until unload, including removed components.
    // This also keeps in-flight render snapshots valid; at most 16 sources/car.
    mutable std::vector<VehicleComponent> component_sources;
    mutable bool has_custom_flames = false;
    mutable std::vector<ExhaustFlame> flame_positions;
    mutable BloomConfig bloom;
    mutable AppearanceState appearance;
    mutable GarageSelection preview;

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

bool ValidAppearanceColor(const std::array<float, 3>& color) {
    return std::all_of(color.begin(), color.end(), [](float value) {
        return std::isfinite(value) && value >= 0.0f && value <= 1.0f;
    });
}

std::filesystem::path AppearancePath(const std::string& dir, const VehicleDef& def) {
    return std::filesystem::path(dir) / ("appearance-" + std::to_string(def.tag) + ".dat");
}

bool LoadAppearance(const VehicleDef& def, const std::string& dir, AppearanceState& out) {
    out = {};
    if (!def.appearance_enabled) return true;
    const auto path = AppearancePath(dir, def);
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (status.type() == std::filesystem::file_type::not_found) return true;
    if (ec || !std::filesystem::is_regular_file(status)) return false;
    if (std::filesystem::file_size(path, ec) > (16u << 10) || ec) return false;
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in, line) || line != "v 1 " + def.id) return false;
    bool has_nos = false;
    while (std::getline(in, line)) {
        std::istringstream values(line);
        values.imbue(std::locale::classic());
        std::string kind;
        values >> kind;
        if (kind == "p" || kind == "s" || kind == "t") {
            std::array<float, 3> color{};
            if (!(values >> color[0] >> color[1] >> color[2]) || !ValidAppearanceColor(color)) return false;
            if ((kind == "p" && out.has_primary) || (kind == "s" && out.has_secondary) ||
                (kind == "t" && out.has_tertiary)) return false;
            if (kind == "p") { out.primary = color; out.has_primary = true; }
            if (kind == "s") { out.secondary = color; out.has_secondary = true; }
            if (kind == "t") { out.tertiary = color; out.has_tertiary = true; }
        } else if (kind == "n") {
            if (has_nos || !(values >> out.nos)) return false;
            has_nos = true;
        } else if (kind == "o") {
            std::string category, option;
            if (!(values >> category >> option) || !out.selections.emplace(category, option).second) return false;
        } else return false;
        if (values >> kind) return false;
    }
    return in.eof();
}

bool SaveAppearance(const Entry& car, const AppearanceState& appearance) {
    const auto path = AppearancePath(car.dir, car.def);
    const bool empty = !appearance.has_primary && !appearance.has_secondary && !appearance.has_tertiary &&
                       appearance.nos == 0 && appearance.selections.empty();
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    const bool missing = status.type() == std::filesystem::file_type::not_found;
    if (!missing && (ec || !std::filesystem::is_regular_file(status))) return false;
    if (empty) {
        return missing || std::filesystem::remove(path, ec);
    }
    const auto temp = path.parent_path() / ("." + path.filename().string() + ".tmp");
    const auto pending = std::filesystem::symlink_status(temp, ec);
    if (pending.type() != std::filesystem::file_type::not_found &&
        (!std::filesystem::is_regular_file(pending) || !std::filesystem::remove(temp, ec))) return false;
    std::ofstream out(temp, std::ios::trunc);
    if (!out) return false;
    out.imbue(std::locale::classic());
    out.precision(std::numeric_limits<float>::max_digits10);
    out << "v 1 " << car.def.id << '\n';
    if (appearance.has_primary) out << "p " << appearance.primary[0] << ' ' << appearance.primary[1] << ' ' << appearance.primary[2] << "\n";
    if (appearance.has_secondary) out << "s " << appearance.secondary[0] << ' ' << appearance.secondary[1] << ' ' << appearance.secondary[2] << "\n";
    if (appearance.has_tertiary) out << "t " << appearance.tertiary[0] << ' ' << appearance.tertiary[1] << ' ' << appearance.tertiary[2] << "\n";
    if (appearance.nos) out << "n " << appearance.nos << "\n";
    for (const auto& [category, option] : appearance.selections) out << "o " << category << ' ' << option << "\n";
    out.close();
    if (!out) {
        std::filesystem::remove(temp, ec);
        return false;
    }
    std::filesystem::rename(temp, path, ec);
    if (ec) {
        std::filesystem::remove(temp, ec);
        return false;
    }
    return true;
}

bool IsInstalled(const AppearanceOption& option, const AppearanceState& state) {
    const auto selection = state.selections.find(option.category);
    return selection == state.selections.end() ? option.stock : selection->second == option.id;
}

bool IsInstalled(const GarageSelection& choice, const AppearanceState& state) {
    if (choice.option) return IsInstalled(*choice.option, state);
    return !state.selections.contains(choice.category) &&
           (std::string_view(choice.category) != "nitro" || !state.nos);
}

void SelectOption(AppearanceState& state, const GarageSelection& selection) {
    const auto* option = selection.option;
    if (!option || option->stock) state.selections.erase(selection.category);
    else state.selections[selection.category] = option->id;
    if (std::string_view(selection.category) == "nitro") state.nos = option ? option->bottles : 0;
}

GarageSelection Highlighted(const VehicleDef& def, uint32_t garage);
bool InPaintEditor(uint32_t garage);

bool ValidateAppearance(const VehicleDef& def, AppearanceState& appearance, std::string& error) {
    if ((appearance.has_primary && def.paint_material < 0) ||
        (appearance.has_secondary && def.secondary_material < 0) ||
        (appearance.has_tertiary && def.tertiary_material < 0) ||
        (appearance.nos && !def.allow_nos)) error = "unsupported appearance slot";
    if (appearance.has_primary && !ValidAppearanceColor(appearance.primary)) error = "primary color must be in 0..1";
    if (error.empty() && appearance.has_secondary && !ValidAppearanceColor(appearance.secondary)) error = "secondary color must be in 0..1";
    if (error.empty() && appearance.has_tertiary && !ValidAppearanceColor(appearance.tertiary)) error = "tertiary color must be in 0..1";
    if (error.empty() && (appearance.nos < 0 || appearance.nos > 10)) error = "nos must be in 0..10";
    if (!error.empty()) return false;
    for (auto it = appearance.selections.begin(); it != appearance.selections.end();) {
        const auto& [category, option] = *it;
        const auto found = std::find_if(def.appearance_options.begin(), def.appearance_options.end(),
                                        [&](const AppearanceOption& value) {
                                            return value.category == category && value.id == option;
                                        });
        if (found == def.appearance_options.end()) {
            error = "unknown appearance option: " + category + "/" + option;
            return false;
        }
        if (found->bottles || (found->stock && category == "nitro")) appearance.nos = found->bottles;
        if (found->stock) it = appearance.selections.erase(it);
        else ++it;
    }
    return true;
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

static bool RegisterLoaded(VehicleDef def, const std::string& dir, std::string& error, uint32_t& number) {
    for (auto& c : def.physics) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    if (def.owner.empty() || !ValidText(def.name, 48) || !ValidText(def.id, 48) ||
        def.id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") != std::string::npos) {
        error = "invalid id or display name";
    } else if (def.type > 6 || (!def.physics.empty() && (!ValidText(def.physics, 15) || !def.physics.starts_with("vp_")))) {
        error = "expected a vehicle class and optional stock vp_ model (15 characters max)";
    } else if (!std::isfinite(def.offset_y) || std::abs(def.offset_y) > 5 ||
               !world::ValidCarMesh(def.body_mesh, dir, def.paint_material) ||
               !world::ValidCarMesh(def.body_mesh, dir, def.secondary_material) ||
               !world::ValidCarMesh(def.body_mesh, dir, def.tertiary_material)) {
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
    } else if (def.appearance_enabled && def.paint_material < 0 && def.secondary_material < 0 &&
               def.tertiary_material < 0 && !def.allow_nos && def.appearance_options.empty() && def.base_textures.empty()) {
        error = "appearance requires paint, textures, NOS or options";
    } else if ((def.paint_material >= 0 && (def.paint_material == def.secondary_material ||
                                            def.paint_material == def.tertiary_material)) ||
               (def.secondary_material >= 0 && def.secondary_material == def.tertiary_material)) {
        error = "paint channels must use different materials";
    } else if (def.appearance_options.size() > 64) {
        error = "appearance option limit is sixty-four";
    } else if (std::any_of(def.appearance_options.begin(), def.appearance_options.end(), [&](const AppearanceOption& option) {
        return !ValidDetailId(option.category) || !ValidDetailId(option.id) || !ValidText(option.name, 36) ||
               option.price < 0 || option.price > 1000000 ||
               (option.stock && (option.price || option.bottles)) ||
               (option.bottles && (!def.allow_nos || option.category != "nitro" || option.bottles < 1 || option.bottles > 10)) ||
               (!option.stock && option.meshes.empty() && !option.has_color && !option.image && !option.bottles) ||
               ((option.has_color || !option.texture.empty()) != (option.material >= 0)) ||
               (!option.texture.empty() && !option.image) ||
               (option.category == "wheels" && !option.meshes.empty() && option.meshes.size() != def.wheels.size()) ||
               std::any_of(option.meshes.begin(), option.meshes.end(), [&](auto mesh) { return !world::ValidCarMesh(mesh, dir); }) ||
               !world::ValidCarMesh(def.body_mesh, dir, option.material) ||
               (option.has_color && !ValidAppearanceColor(option.color));
    })) {
        error = "invalid appearance option";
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
        for (size_t i = 0; i < def.appearance_options.size() && error.empty(); ++i) {
            const auto& option = def.appearance_options[i];
            for (size_t j = 0; j < i; ++j) {
                if (def.appearance_options[j].category == option.category &&
                    (def.appearance_options[j].id == option.id || (option.stock && def.appearance_options[j].stock))) {
                    error = option.category + "/" + option.id + ": duplicate appearance option";
                    break;
                }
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
            auto entry = std::make_shared<Entry>(number, std::move(def), dir);
            std::string saved_error;
            if (!LoadAppearance(entry->def, dir, entry->appearance) ||
                !ValidateAppearance(entry->def, entry->appearance, saved_error)) {
                entry->appearance = {};
                WriteModLog(dir, logx::Level::Warn, entry->def.id + ": ignored invalid saved appearance");
            }
            registry.push_back(std::move(entry));
            active.store(true, std::memory_order_release);
            return true;
        }
    }
    return false;
}

bool Register(VehicleDef def, const std::string& dir, std::string& error, uint32_t& number) {
    if (!def.base_textures.empty() && (!def.appearance_enabled || def.obj.empty() || def.base_textures.size() > 256)) {
        error = "base textures require an appearance OBJ with up to 256 materials";
        return false;
    }
    std::vector<uint32_t> loaded;
    if (!def.obj.empty() && !world::LoadCarObj(def, dir, error, loaded)) return false;
    if (RegisterLoaded(std::move(def), dir, error, number)) return true;
    if (!loaded.empty()) world::DiscardCarObj(loaded);
    return false;
}

bool SetComponent(const std::string& owner, const std::string& vehicle_id,
                  VehicleComponent component, std::string& error) {
    if (!ValidDetailId(component.id) || component.obj.empty() ||
        !std::isfinite(component.units) || component.units <= 0 || component.units > 10000 ||
        !std::isfinite(component.x) || !std::isfinite(component.y) || !std::isfinite(component.z) ||
        std::abs(component.x) > 10 || std::abs(component.y) > 10 || std::abs(component.z) > 10 ||
        !std::isfinite(component.yaw) || !std::isfinite(component.pitch) || !std::isfinite(component.roll) ||
        !std::isfinite(component.scale) || component.scale <= 0 || component.scale > 100 ||
        !std::isfinite(component.emission) || component.emission < 0 || component.emission > 4 ||
        (component.has_color && !ValidAppearanceColor(component.color)) ||
        (component.state != "always" && component.state != "headlights" &&
         component.state != "tail_lights" && component.state != "brake_lights" && component.state != "manual")) {
        error = "invalid component id, transform, color, emission, or state";
        return false;
    }
    Car car;
    {
        std::lock_guard lock(registry_lock);
        for (const auto& candidate : registry) if (MatchesVehicle(*candidate, owner, vehicle_id)) { car = candidate; break; }
    }
    if (!car) { error = "unknown vehicle"; return false; }
    std::unique_lock lock(car->detail_lock);
    auto existing = std::find_if(car->components.begin(), car->components.end(),
        [&](const auto& item) { return item.id == component.id; });
    size_t count = car->def.details.size();
    for (const auto& item : car->components)
        if (std::none_of(car->def.details.begin(), car->def.details.end(),
            [&](const auto& detail) { return detail.id == item.id; })) ++count;
    const bool replaces_detail = std::any_of(car->def.details.begin(), car->def.details.end(),
        [&](const auto& detail) { return detail.id == component.id; });
    if (existing == car->components.end() && !replaces_detail && count >= 16) {
        error = "a vehicle supports up to sixteen components and details";
        return false;
    }
    const auto source = std::find_if(car->component_sources.begin(), car->component_sources.end(),
        [&](const auto& item) { return item.obj == component.obj && item.axes == component.axes && item.units == component.units; });
    if (source != car->component_sources.end()) component.mesh = source->mesh;
    else {
        if (car->component_sources.size() >= 16) { error = "a vehicle supports up to sixteen component OBJ sources until unload"; return false; }
        // The OBJ loader takes the mesh lock; never hold the car lock across it
        // because clear_meshes queries car mesh ownership in the reverse order.
        lock.unlock();
        VehicleDef asset;
        asset.obj = component.obj; asset.axes = component.axes; asset.units = component.units;
        std::vector<uint32_t> loaded_parts;
        if (!world::LoadCarObj(asset, car->dir, error, loaded_parts)) return false;
        component.mesh = asset.body_mesh;
        lock.lock();
        car->component_sources.push_back(component);
        existing = std::find_if(car->components.begin(), car->components.end(),
            [&](const auto& item) { return item.id == component.id; });
    }
    if (existing == car->components.end()) car->components.push_back(std::move(component));
    else *existing = std::move(component);
    return true;
}

bool RemoveComponent(const std::string& owner, const std::string& vehicle_id, const std::string& id) {
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) if (MatchesVehicle(*car, owner, vehicle_id)) {
        std::lock_guard detail_lock(car->detail_lock);
        return std::erase_if(car->components, [&](const auto& item) { return item.id == id; }) != 0;
    }
    return false;
}

bool SetDetail(const std::string& owner, const std::string& vehicle_id,
               const std::string& detail_id, bool enabled) {
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) {
        if (!MatchesVehicle(*car, owner, vehicle_id)) continue;
        {
            std::lock_guard detail_lock(car->detail_lock);
            for (auto& component : car->components) if (component.id == detail_id) {
                if (component.state != "manual") return false;
                component.enabled = enabled;
                return true;
            }
        }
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
        {
            std::lock_guard detail_lock(car->detail_lock);
            for (auto& component : car->components) if (component.id == detail_id) {
                component.x = x; component.y = y; component.z = z;
                return true;
            }
        }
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

bool SetAppearance(const std::string& owner, const std::string& vehicle_id,
                   AppearanceState appearance) {
    std::string error;
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) {
        if (!MatchesVehicle(*car, owner, vehicle_id)) continue;
        std::lock_guard detail_lock(car->detail_lock);
        if (!car->def.appearance_enabled || !ValidateAppearance(car->def, appearance, error) ||
            !SaveAppearance(*car, appearance)) return false;
        car->appearance = std::move(appearance);
        car->preview = {};
        return true;
    }
    return false;
}

bool GetAppearance(const std::string& owner, const std::string& vehicle_id,
                   AppearanceState& out) {
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) {
        if (!MatchesVehicle(*car, owner, vehicle_id)) continue;
        std::lock_guard detail_lock(car->detail_lock);
        if (!car->def.appearance_enabled) return false;
        out = car->appearance;
        return true;
    }
    return false;
}

bool ResetAppearance(const std::string& owner, const std::string& vehicle_id) {
    return SetAppearance(owner, vehicle_id, {});
}

bool GetAppearanceOptions(const std::string& owner, const std::string& vehicle_id,
                          std::vector<AppearanceChoice>& out) {
    std::lock_guard lock(registry_lock);
    for (const auto& car : registry) {
        if (!MatchesVehicle(*car, owner, vehicle_id)) continue;
        if (!car->def.appearance_enabled) return false;
        std::lock_guard detail_lock(car->detail_lock);
        out.clear();
        for (const auto& option : car->def.appearance_options) {
            out.push_back({option.category, option.id, option.name, option.price, option.bottles,
                           option.stock, IsInstalled(option, car->appearance)});
        }
        return true;
    }
    return false;
}

int InstalledNos(uint32_t nitro) {
    if (!HasVehicles() || !safe_mem::CanAccess(nitro, 0x14) || safe_mem::Read32(safe_mem::Read32(kApp) + 4) != 2 ||
        cheats::IsOnlineCruiseActive() || online::IsInOnlineRaceSession() || cheats::IsNativeReplayPlaybackActive()) return 0;
    const auto player = safe_mem::Read32(safe_mem::Read32(kPlayers) + 8);
    const auto car = safe_mem::Read32(player + 0x14);
    const auto simulation = safe_mem::Read32(car + 8);
    if (!player || !car || !simulation || safe_mem::Read32(simulation + 0x180) != nitro) return 0;
    auto data = safe_mem::Read32(player + 0x10);
    auto entry = DrivingEntry(data);
    if (!entry || !entry->def.allow_nos) return 0;
    std::lock_guard lock(entry->detail_lock);
    return entry->appearance.nos;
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
        {
            std::lock_guard detail_lock(car->detail_lock);
            for (const auto& source : car->component_sources) if (source.mesh == id) return true;
        }
        for (const auto& opt : car->def.appearance_options)
            if (std::find(opt.meshes.begin(), opt.meshes.end(), id) != opt.meshes.end()) return true;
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

int CurrentVehicleClass() {
    const auto data = OwnedAt(safe_mem::Read8(kCurrent, 0xff));
    if (!data) return -1;
    if (auto car = Lookup(data)) return static_cast<int>(car->def.type);
    const auto id = safe_mem::Read32(data + 4, ~0u);
    const uint32_t table = safe_mem::Read32(kTable);
    if (id >= kModels || id >= safe_mem::Read16(kTable+4) || !safe_mem::CanAccess(table, (id+1)*0x28)) return -1;
    const auto type = safe_mem::Read32(table+id*0x28+8);
    return type <= 10 ? int(type) : -1;
}

static bool GarageReady(uint32_t table, uint32_t count) {
    const auto owned = safe_mem::Read8(kCount);
    return owned && owned <= kCapacity && safe_mem::Read8(kCurrent) < owned &&
           safe_mem::CanAccess(kCount, 4 + kCapacity * kStride) && count && count <= kModels &&
           safe_mem::CanAccess(table, count * 0x28) && safe_mem::CanAccess(kShowroom, count * kStride);
}

bool GetGarageStatus(const std::string& owner, const std::string& vehicle_id, GarageStatus& out) {
    Car car;
    {
        std::lock_guard lock(registry_lock);
        for (const auto& entry : registry) {
            if (MatchesVehicle(*entry, owner, vehicle_id)) { car = entry; break; }
        }
    }
    if (!car) return false;
    const auto& def = car->def;
    out = {def.id, def.name, def.physics, car->number, def.type};
    const uint32_t table = safe_mem::Read32(kTable), count = safe_mem::Read16(kTable + 4);
    if (!GarageReady(table, count)) return true;
    const auto owned = safe_mem::Read8(kCount);
    for (uint32_t i = 0; i < owned; ++i) {
        const auto data = kOwned + i * kStride;
        if (TagAt(data) != def.tag) continue;
        out.status = "owned";
        out.slot = i + 1;
        out.selected = i == safe_mem::Read8(kCurrent);
        out.physics = safe_mem::ReadSanitizedCString(data + kModel, kTag - kModel);
        return true;
    }
    if (Donor(def, table, count) == kModels) out.status = "no_donor";
    else if (owned == kCapacity) out.status = "full";
    return true;
}

void SyncGarage(const X86Context& caller, uint8_t* base) {
    if (!base || caller.esp < 8192 || !safe_mem::CanAccess(caller.esp - 8192, 8192)) return;
    const uint32_t table = safe_mem::Read32(kTable), count = safe_mem::Read16(kTable + 4);
    if (!GarageReady(table, count)) return;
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

Matrix34 ComponentFrame(const Matrix34& frame, const VehicleComponent& component) {
    const float cy = std::cos(component.yaw), sy = std::sin(component.yaw);
    const float cp = std::cos(component.pitch), sp = std::sin(component.pitch);
    const float cr = std::cos(component.roll), sr = std::sin(component.roll);
    const float rotation[3][3] = {{cy*cr-sy*sp*sr, cy*sr+sy*sp*cr, sy*cp},
                                 {-cp*sr, cp*cr, -sp},
                                 {-sy*cr-cy*sp*sr, -sy*sr+cy*sp*cr, cy*cp}};
    Matrix34 result = AttachmentFrame(frame, {0, component.x, component.y, component.z});
    for (int column = 0; column < 3; ++column) for (int row = 0; row < 3; ++row) {
        result[3*column+row] = 0;
        for (int k = 0; k < 3; ++k) result[3*column+row] += frame[3*k+row]*rotation[k][column]*component.scale;
    }
    return result;
}

bool DetailEnabled(const std::string& state, bool manual, bool headlights, float brake) {
    return state == "always" || ((state == "headlights" || state == "tail_lights") && headlights) ||
           (state == "brake_lights" && brake > .08f) || (state == "manual" && manual);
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
    AppearanceState appearance;
    std::array<std::array<float, 3>, 16> detail_positions;
    std::vector<VehicleComponent> components;
    BloomConfig bloom;
    {
        std::lock_guard lock(entry->detail_lock);
        appearance = entry->appearance;
        detail_positions = entry->detail_positions;
        components = entry->components;
        bloom = entry->bloom;
        if (!driving && def.appearance_enabled) {
            const auto garage = safe_mem::Read32(kGarage);
            if (entry->preview.category && entry->preview.data == data && entry->preview == Highlighted(def, garage)) {
                SelectOption(appearance, entry->preview);
            } else if (appearance.has_primary && data == GarageData(garage) && InPaintEditor(garage)) {
                appearance.has_primary = false;
            }
        }
    }
    if (def.paint_material >= 0 && (appearance.has_primary || ReadPaint(data, model, parts.front().paint))) {
        parts.front().paint_material = def.paint_material;
        if (appearance.has_primary) parts.front().paint = appearance.primary;
    }
    if (appearance.has_secondary && def.secondary_material >= 0) {
        parts.front().material_overrides.push_back({def.secondary_material, appearance.secondary});
    }
    if (appearance.has_tertiary && def.tertiary_material >= 0) {
        parts.front().material_overrides.push_back({def.tertiary_material, appearance.tertiary});
    }
    const AppearanceOption* rims = nullptr;
    for (const auto& base_texture : def.base_textures) {
        parts.front().textures.push_back({base_texture.material, base_texture.image, false});
    }
    for (const auto& option : def.appearance_options) {
        if (!IsInstalled(option, appearance)) continue;
        if (option.has_color) parts.front().material_overrides.push_back({option.material, option.color});
        if (option.image) parts.front().textures.push_back({option.material, option.image, option.category == "vinyls"});
        if (option.category == "wheels" && !option.meshes.empty()) rims = &option;
        else for (auto mesh : option.meshes) parts.push_back({mesh, frame});
    }
    for (size_t i = 0; i < def.wheels.size(); ++i) {
        const auto& wheel = def.wheels[i];
        parts.push_back({rims ? rims->meshes[i] : wheel.mesh, WheelFrame(frame, wheel, driving ? motion.travel : 0.f, steer)});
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
    for (size_t i = 0; i < def.details.size(); ++i) {
        const auto& detail = def.details[i];
        if (std::any_of(components.begin(), components.end(), [&](const auto& item) { return item.id == detail.id; })) continue;
        const bool enabled = DetailEnabled(detail.state, (manual & (1u << i)) != 0, headlights, brake);
        if (!enabled) continue;
        Attachment positioned = detail.part;
        positioned.x = detail_positions[i][0];
        positioned.y = detail_positions[i][1];
        positioned.z = detail_positions[i][2];
        parts.push_back({positioned.mesh, AttachmentFrame(frame, positioned)});
        parts.back().emission = detail.emission;
    }
    for (auto& part : parts) {
        if (!scaling.Transform(part.matrix)) return false;
        part.bloom = bloom;
    }
    motion.ready = def.obj.empty() ? world::DrawCarParts(ctx, base, parts) : world::DrawObjParts(parts, def.appearance_enabled);
    if (motion.ready && !components.empty()) {
        std::vector<world::CarPart> extra;
        for (const auto& component : components) {
            if (!DetailEnabled(component.state, component.enabled, headlights, brake)) continue;
            world::CarPart part{component.mesh, ComponentFrame(frame, component)};
            if (!scaling.Transform(part.matrix)) continue;
            part.emission = component.emission; part.bloom = bloom;
            part.has_color = component.has_color; part.color = component.color;
            extra.push_back(std::move(part));
        }
        // Component materials are independent from the body's paint and textures.
        if (!extra.empty()) world::DrawObjParts(extra, false);
    }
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

// sub_0013E8D0 selects the current movie arrays. Keep the internal Names
// entries intact: sub_0014D950 uses them as navigation keys on the next tick.
struct GarageRoute {
    uint8_t shop;
    const char* category;
    std::string_view list;
    std::array<std::string_view, 4> parents;
};

constexpr GarageRoute routes[] = {
    {1, "front_bumper", "BodyUpgradeFrontBumperNames", {"Body Upgrades", "Front Bumper"}},
    {1, "rear_bumper", "BodyUpgradeRearBumperNames", {"Body Upgrades", "Rear Bumpers"}},
    {1, "skirt", "BodyUpgradeSideSkirtNames", {"Body Upgrades", "Side Parts"}},
    {1, "spoiler", "BodyUpgradeSpoilerNames", {"Body Upgrades", "Spoiler"}},
    {1, "hood", "BodyUpgradeHoodStyleNames", {"Body Upgrades", "Hoods", "Hood_Style"}},
    {1, "roof", "BodyUpgradeChopTopNames", {"Body Upgrades", "Chop Top"}},
    {1, "exhaust", "BodyUpgradeExhaustTipsNames", {"Body Upgrades", "Exhaust", "Exhaust_material"}},
    {1, "body_kit", "BodyUpgradeOneShotKitNames", {"Body Upgrades", "OneShotKit"}},
    {1, "wheels", "RimsNames", {"Wheels", "Rims"}},
    {3, "nitro", "NitrousUpgradeNames", {"Power_Engine", "Nitrous_Level"}},
    {4, "livery", "FullBodyVinylNames", {"Vinyls", "Vinyl_Style", "Fullbody"}},
    // The stock detail movies offer Modern and Flames even when they omit
    // Fullbody or provide only two non-stock Manufacturer slots.
    {4, "livery", "ModernVinylNames", {"Vinyls", "Vinyl_Style", "Modern"}},
    {4, "vinyls", "ManufacturerVinylNames", {"Vinyls", "Vinyl_Style", "VinylManufacturer", "Manufacturer"}},
    {4, "vinyls", "FlamesVinylNames", {"Vinyls", "Vinyl_Style", "Flames"}},
};

bool HasCategory(const VehicleDef& def, const GarageRoute& route) {
    return def.appearance_enabled && std::any_of(def.appearance_options.begin(), def.appearance_options.end(),
        [&](const auto& option) { return !option.stock && option.category == route.category; });
}

bool SupportsShop(const VehicleDef& def, uint32_t shop) {
    if (shop == 2) return def.paint_material >= 0;
    for (const auto& route : routes) if (route.shop == shop && HasCategory(def, route)) return true;
    return false;
}

const GarageRoute* CurrentRoute(const VehicleDef& def, uint32_t garage) {
    const auto shop = safe_mem::Read8(garage + 0x774);
    const auto names = safe_mem::ReadSanitizedCString(garage + 0x3E4, 50);
    for (const auto& route : routes) {
        if (shop == route.shop && names == route.list && HasCategory(def, route)) return &route;
    }
    return nullptr;
}

// The movie's selectedN values are one-based. Row one restores the stock part,
// even for categories for which the author supplied only upgrades.
GarageSelection GarageRow(const VehicleDef& def, uint32_t garage, const GarageRoute& route, uint32_t row) {
    if (!row || row > 65) return {};
    GarageSelection selection{garage, safe_mem::Read32(garage + 0x18), GarageData(garage), row, route.category};
    uint32_t next = 2;
    for (const auto& option : def.appearance_options) {
        if (option.category != route.category) continue;
        if (row == (option.stock ? 1 : next++)) {
            selection.option = &option;
            return selection;
        }
    }
    return row == 1 ? selection : GarageSelection{};
}

bool CanEdit(const VehicleDef& def, uint32_t garage) {
    if (!def.appearance_enabled || !garage || garage != safe_mem::Read32(kGarage) ||
        safe_mem::Read32(safe_mem::Read32(kApp) + 4) != 5 || !safe_mem::CanAccess(garage, 0x9FE) ||
        safe_mem::Read8(garage + 0x730) || safe_mem::Read8(garage + 0x9FD) ||
        cheats::IsOnlineCruiseActive() || online::IsInOnlineRaceSession() || cheats::IsNativeReplayPlaybackActive()) return false;
    return TagAt(GarageData(garage)) == def.tag && TagAt(OwnedAt(safe_mem::Read8(garage + 0x731))) == def.tag;
}

bool InPaintEditor(uint32_t garage) {
    return safe_mem::Read8(garage + 0x774) == 2 && safe_mem::Read32(garage + 0x448) >= 2 &&
           safe_mem::ReadSanitizedCString(garage + 0x1C8, 40) == "Paint" &&
           safe_mem::ReadSanitizedCString(garage + 0x1F0, 40) == "Gloss";
}

GarageSelection Highlighted(const VehicleDef& def, uint32_t garage) {
    if (!CanEdit(def, garage)) return {};
    const auto depth = safe_mem::Read32(garage + 0x448);
    const auto* route = CurrentRoute(def, garage);
    if (!route || !depth || depth > 6 || safe_mem::ReadSanitizedCString(garage + 0x416, 50) !=
        std::string(route->list.substr(0, route->list.size() - 5)) + "Status") return {};
    auto selection = GarageRow(def, garage, *route, safe_mem::Read32(garage + 0x48C + depth * 4));
    if (!selection.category) return {};
    selection.shop = route->shop;
    selection.depth = depth;
    for (uint32_t i = 0; i < depth; ++i) selection.parents[i] = safe_mem::Read32(garage + 0x48C + i * 4);
    return selection;
}

// The shop movie clears choiceN on OK before the garage reads gotoinstallation.
// sub_00144950 still reads selectedN, and sub_00144AD0 keeps the previous frame
// until after the request. Only accept a collapse of this exact list and row.
bool ConfirmedPreview(const VehicleDef& def, uint32_t garage, const GarageSelection& preview) {
    if (!preview.category || preview.garage != garage || !CanEdit(def, garage) ||
        preview.movie != safe_mem::Read32(garage + 0x18) || preview.data != GarageData(garage) ||
        preview.shop != safe_mem::Read8(garage + 0x774)) return false;
    const auto depth = safe_mem::Read32(garage + 0x448);
    if (depth >= preview.depth) return preview == Highlighted(def, garage);
    if (preview.depth >= 6 || safe_mem::Read32(garage + 0x474 + depth * 4)) return false;
    for (uint32_t i = 0; i <= preview.depth; ++i) {
        const auto row = i == preview.depth ? preview.row : preview.parents[i];
        if (!row || safe_mem::Read32(garage + 0x48C + i * 4) != row ||
            safe_mem::Read32(garage + 0x4BC + i * 4) != row) return false;
        if (i < preview.depth && safe_mem::Read32(garage + 0x4A4 + i * 4) != row) return false;
    }
    return true;
}

bool MovieStack(const X86Context& ctx) {
    return ctx.esp >= 0x1100 && safe_mem::CanAccess(ctx.esp - 0x1100, 0x1100);
}

std::string ChoiceName(const X86Context& caller, uint8_t* base, uint32_t names, uint32_t index) {
    if (index >= 128 || !MovieStack(caller)) return {};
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
    return (ctx.eax & 255) ? safe_mem::ReadSanitizedCString(kernel::R32(result), 40) : std::string{};
}

void MovieText(X86Context ctx, uint8_t* base, uint32_t key, const std::string& text) {
    if (!MovieStack(ctx) || text.size() >= 128) return;
    ctx.esp -= 128;
    const auto value = ctx.esp;
    std::memcpy(base + value, text.c_str(), text.size() + 1);
    X86_PUSH32(value);
    X86_PUSH32(key);
    X86_PUSH32(0);
    __imp__sub_001395E0(ctx, base);
}

void MovieInt(X86Context ctx, uint8_t* base, uint32_t key, uint32_t value) {
    if (!MovieStack(ctx)) return;
    ctx.esp -= 128;
    X86_PUSH32(value);
    X86_PUSH32(key);
    X86_PUSH32(0);
    __imp__sub_00139520(ctx, base);
}

void MoviePrice(X86Context ctx, uint8_t* base, const std::string& key, uint32_t index, const std::string& price) {
    if (!MovieStack(ctx) || key.size() >= 64 || price.size() >= 64) return;
    ctx.esp -= 128;
    const auto name = ctx.esp, value = name + 64;
    std::memcpy(base + name, key.c_str(), key.size() + 1);
    std::memcpy(base + value, price.c_str(), price.size() + 1);
    X86_PUSH32(value);
    X86_PUSH32(index);
    X86_PUSH32(name);
    X86_PUSH32(0);
    __imp__sub_00139540(ctx, base);
}

bool AvailableParent(const VehicleDef& def, uint8_t shop, const std::string& name) {
    if (name.empty()) return false;
    for (const auto& route : routes) {
        if (route.shop == shop && std::find(route.parents.begin(), route.parents.end(), name) != route.parents.end() &&
            HasCategory(def, route)) return true;
    }
    return false;
}

bool UpdateCatalog(const X86Context& caller, uint8_t* base) {
    if (!HasVehicles()) return false;
    const auto garage = caller.ecx;
    const auto shop = safe_mem::Read8(garage + 0x774);
    if (shop != 1 && shop != 3 && shop != 4) return false;
    const auto car = Lookup(GarageData(garage));
    if (!car) return false;
    const auto& def = car->def;
    {
        std::lock_guard lock(car->detail_lock);
        car->preview = {};
    }
    const auto movie = safe_mem::Read32(garage + 0x18);
    if (!movie || !MovieStack(caller) || !CanEdit(def, garage)) return true;
    auto movie_ctx = caller;
    movie_ctx.ecx = movie;
    if (shop == 3 && !safe_mem::Read32(garage + 0x448) &&
        safe_mem::ReadSanitizedCString(garage + 0x1C8, 40) == "autoupgrade") {
        // The performance movie opens Auto Upgrade even for disabled rows.
        // It waits for showsummary: 1 buys donor parts, 2 shows a dismissible result.
        MovieText(movie_ctx, base, 0x45A214, "Auto Upgrade unavailable. Select Power > Nitrous.");
        MovieInt(movie_ctx, base, 0x45B0F4, 0);
        MovieInt(movie_ctx, base, 0x45A1C8, 2);
    }
    const auto names = garage + 0x3E4, status = garage + 0x416;
    const auto list = safe_mem::ReadSanitizedCString(names, 50);
    if (!list.ends_with("Names") || safe_mem::ReadSanitizedCString(status, 50) != list.substr(0, list.size() - 5) + "Status")
        return true;
    X86Context ctx = caller;
    ctx.ecx = movie;
    ctx.esp -= 128;
    X86_PUSH32(status);
    X86_PUSH32(0);
    __imp__sub_001395F0(ctx, base);
    const auto count = ctx.eax;
    if (!count || count > 128) return true;
    const auto* route = CurrentRoute(def, garage);
    auto preview = Highlighted(def, garage);
    if (preview.row > count) preview = {};
    AppearanceState installed;
    {
        std::lock_guard lock(car->detail_lock);
        car->preview = preview;
        installed = car->appearance;
    }
    const auto prices = list.substr(0, list.size() - 5) + "Price";
    const bool free = cheats::IsZeroCostActive();
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t value = 5; // unavailable
        if (route) {
            const auto row = GarageRow(def, garage, *route, i + 1);
            if (row.category) {
                const bool owned = IsInstalled(row, installed);
                const auto price = !owned && row.option && !free ? row.option->price : 0;
                value = owned ? 4 : price ? 2 : 1;
                // The confirmation dialog reads the Price array, not Description.
                const auto text = "$" + std::to_string(price) + ".00";
                MoviePrice(movie_ctx, base, prices, i, text);
                if (preview.row == i + 1) {
                    MovieText(movie_ctx, base, 0x45B09C, row.option ? row.option->name : "Stock");
                    MovieText(movie_ctx, base, 0x45A1D4, text);
                }
            }
        } else if (AvailableParent(def, shop, ChoiceName(movie_ctx, base, names, i))) {
            value = 1;
        }
        ctx = movie_ctx;
        ctx.esp -= 128;
        X86_PUSH32(value);
        X86_PUSH32(i);
        X86_PUSH32(status);
        X86_PUSH32(0);
        __imp__sub_00139590(ctx, base);
    }
    return true;
}

bool Purchase(const Entry& car, uint32_t garage) {
    std::lock_guard lock(car.detail_lock);
    const auto& choice = car.preview;
    if (!ConfirmedPreview(car.def, garage, choice)) return false;
    const auto* option = choice.option;
    if (IsInstalled(choice, car.appearance)) return true;
    const auto price = option && !cheats::IsZeroCostActive() ? uint32_t(option->price) : 0u;
    const auto profile = safe_mem::Read32(safe_mem::Read32(kProfileManager) + 0x0C);
    const auto cash = profile + 0xACC;
    if (price && (!safe_mem::CanAccess(profile, 0xAD0) || static_cast<int32_t>(kernel::R32(cash)) < int(price))) return false;
    auto next = car.appearance;
    SelectOption(next, choice);
    std::string error;
    if (!ValidateAppearance(car.def, next, error) || !SaveAppearance(car, next)) return false;
    if (price) kernel::W32(cash, kernel::R32(cash) - price);
    car.appearance = std::move(next);
    return true;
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
    if (key == "ShopStatus") return index >= 4 || !SupportsShop(car->def, index + 1);
    if (base[garage + 0x774] != 2) return false;
    if (key == "UpgradeTypesStatus") return ChoiceName(ctx, base, 0x0045967C, index) != "Paint";
    return ChoiceName(ctx, base, 0x004591A8, index) != "Gloss";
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
        pc != 0x14EBD9 && pc != 0x152789 && pc != 0x1533C9 && pc != 0x153400) return false;
    const auto garage = safe_mem::Read32(kGarage);
    if (!GarageMovie(garage, ctx.ecx)) return false;
    const auto data = GarageData(garage);
    if (pc == 0x14EBD9) {
        if (kernel::R32(garage + 0x1B0) != 0x56) return false;
        const auto car = Lookup(data);
        const auto shop = kernel::R32(garage + 0x490);
        const auto name_id = kernel::R32(garage + 0x1B4);
        constexpr uint32_t ids[] = {0x59, 0x5A, 0x5B, 0x6F};
        return car && (!shop || shop > 4 || name_id != ids[shop - 1] || !SupportsShop(car->def, shop));
    }
    if (pc == 0x152789 || pc == 0x1533C9 || pc == 0x153400) {
        const auto shop = safe_mem::Read8(garage + 0x774);
        if (shop == 1 || shop == 3 || shop == 4) {
            const auto car = Lookup(data);
            // The stock movie's updateMoney writes the donor's price before
            // gotoinstallation. Only the confirmed catalog row can debit cash.
            return car && (pc != 0x1533C9 || !Purchase(*car, garage));
        }
        if (pc == 0x152789) return false;
        if (BlockEdit(garage)) return true;
        if (InPaintEditor(garage)) {
            const auto car = Lookup(data);
            if (!car || !car->def.appearance_enabled) return false;
            std::lock_guard lock(car->detail_lock);
            if (!car->appearance.has_primary) return false;
            auto next = car->appearance;
            next.has_primary = false;
            if (!CanEdit(car->def, garage) || !SaveAppearance(*car, next)) return true;
            car->appearance = std::move(next);
        }
        return false;
    }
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

// The native paint purchase and automatic visual/detail unlocks share the
// donor's resale and parts record. Only per-car data belongs to a mod slot.
X86_FUNC(sub_00273300) {
    using namespace game::mods::cars;
    const auto pc = X86_MEM32(ctx.esp);
    if ((pc == 0x14BBB7 || pc == 0x1532CE || pc == 0x153385 || pc == 0x153390) &&
        TagAt(GarageData(game::safe_mem::Read32(kGarage)))) {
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
    if ((pc < 0x14E341 || pc > 0x14EBD9) && pc != 0x152789 && pc != 0x1533C9 && pc != 0x153400) {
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
    if (game::mods::cars::UpdateCatalog(ctx, base) || game::mods::cars::BlockEdit(ctx.ecx)) { ctx.esp += 4; return; }
    __imp__sub_001519D0(ctx, base);
}

X86_FUNC(sub_0014D180) {
    if (game::mods::cars::BlockEdit(ctx.ecx)) { ctx.esp += 4; return; }
    __imp__sub_0014D180(ctx, base);
}

X86_FUNC(sub_00146B90) {
    if (game::mods::cars::UpdateCatalog(ctx, base) || game::mods::cars::BlockEdit(ctx.ecx)) { ctx.esp += 4; return; }
    __imp__sub_00146B90(ctx, base);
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
