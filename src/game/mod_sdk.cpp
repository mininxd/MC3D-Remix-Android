#include "game/mod_sdk.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "app/app.h"
#include "core/log.h"
#include "game/mod_log.h"
#include "game/mod_lua.h"

namespace game::mods {
namespace {

namespace fs = std::filesystem;

constexpr const char* kDisabledMarker = ".disabled";
constexpr const char* kIconFile = "icon.png";
constexpr const char* kDefaultEntry = "main.lua";

// Minimal safe JSON value + parser (no external dependencies).
struct JsonVal {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool b = false;
    double n = 0.0;
    std::string s;
    std::vector<JsonVal> arr;
    std::map<std::string, JsonVal> obj;

    const JsonVal* Get(const char* key) const {
        if (type != Type::Object) return nullptr;
        auto it = obj.find(key);
        return (it != obj.end()) ? &it->second : nullptr;
    }
    std::string Str(const char* key, const std::string& def = {}) const {
        const JsonVal* v = Get(key);
        return (v && v->type == Type::String) ? v->s : def;
    }
    double Num(const char* key, double def = 0.0) const {
        const JsonVal* v = Get(key);
        return (v && v->type == Type::Number && std::isfinite(v->n)) ? v->n : def;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : s_(src) {}
    bool Parse(JsonVal& out) {
        SkipWs();
        if (!ParseValue(out, 0)) return false;
        SkipWs();
        return pos_ == s_.size();
    }

private:
    void SkipWs() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\r' || s_[pos_] == '\n')) {
            ++pos_;
        }
    }
    bool Match(const char* lit) {
        const size_t len = std::char_traits<char>::length(lit);
        if (s_.compare(pos_, len, lit) == 0) {
            pos_ += len;
            return true;
        }
        return false;
    }
    bool ParseString(std::string& out) {
        if (pos_ >= s_.size() || s_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= s_.size()) return false;
                char e = s_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u':
                        if (pos_ + 4 > s_.size()) return false;
                        pos_ += 4;
                        out.push_back('?');
                        break;
                    default: return false;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }
    bool ParseNumber(double& out) {
        const char* start = s_.c_str() + pos_;
        char* end = nullptr;
        out = std::strtod(start, &end);
        if (end == start || !std::isfinite(out)) return false;
        pos_ = static_cast<size_t>(end - s_.c_str());
        return true;
    }
    bool ParseValue(JsonVal& out, int depth) {
        if (depth > 16) return false;
        SkipWs();
        if (pos_ >= s_.size()) return false;
        const char c = s_[pos_];
        if (c == '"') {
            out.type = JsonVal::Type::String;
            return ParseString(out.s);
        }
        if (c == '{') {
            ++pos_;
            out.type = JsonVal::Type::Object;
            SkipWs();
            if (pos_ < s_.size() && s_[pos_] == '}') {
                ++pos_;
                return true;
            }
            for (;;) {
                SkipWs();
                std::string k;
                if (!ParseString(k)) return false;
                SkipWs();
                if (pos_ >= s_.size() || s_[pos_] != ':') return false;
                ++pos_;
                JsonVal v;
                if (!ParseValue(v, depth + 1)) return false;
                out.obj[std::move(k)] = std::move(v);
                SkipWs();
                if (pos_ >= s_.size()) return false;
                if (s_[pos_] == '}') {
                    ++pos_;
                    return true;
                }
                if (s_[pos_] != ',') return false;
                ++pos_;
            }
        }
        if (c == '[') {
            ++pos_;
            out.type = JsonVal::Type::Array;
            SkipWs();
            if (pos_ < s_.size() && s_[pos_] == ']') {
                ++pos_;
                return true;
            }
            for (;;) {
                JsonVal v;
                if (!ParseValue(v, depth + 1)) return false;
                out.arr.push_back(std::move(v));
                SkipWs();
                if (pos_ >= s_.size()) return false;
                if (s_[pos_] == ']') {
                    ++pos_;
                    return true;
                }
                if (s_[pos_] != ',') return false;
                ++pos_;
            }
        }
        if (c == 't' && Match("true")) {
            out.type = JsonVal::Type::Bool;
            out.b = true;
            return true;
        }
        if (c == 'f' && Match("false")) {
            out.type = JsonVal::Type::Bool;
            out.b = false;
            return true;
        }
        if (c == 'n' && Match("null")) {
            out.type = JsonVal::Type::Null;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            out.type = JsonVal::Type::Number;
            return ParseNumber(out.n);
        }
        return false;
    }

    const std::string& s_;
    size_t pos_ = 0;
};

std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8u);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20u) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

std::string ToLowerKey(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (unsigned char c : in) {
        if (c == '\\') out.push_back('/');
        else out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

bool IsSafeEntryName(const std::string& entry) {
    if (entry.empty() || entry.find('\0') != std::string::npos) return false;
    if (entry[0] == '/' || entry[0] == '\\') return false;
    if (entry.find("..") != std::string::npos) return false;
    if (entry.find(':') != std::string::npos) return false;
    return true;
}

std::mutex g_mu;
bool g_initialized = false;
bool g_pending_restart = false;
std::string g_mods_dir;
std::vector<ModInfo> g_mods;
std::unordered_map<std::string, std::string> g_overrides;

std::atomic<bool> g_has_overrides{false};
std::atomic<bool> g_has_car_tweaks{false};
std::atomic<float> g_special_mult{1.0f};
std::atomic<float> g_ai_ratio_mult{1.0f};
std::atomic<float> g_rubberband_mult{1.0f};
std::atomic<bool> g_bloom_active{false};
std::atomic<float> g_bloom_power{1.0f};
std::atomic<bool> g_bloom_has_threshold{false};
std::atomic<float> g_bloom_threshold{0.70f};
std::atomic<float> g_bloom_intensity{1.0f};

std::string ResolveModsDirLocked() {
    std::error_code ec;
    const fs::path exe_mods = app::ExeDir() / "mods";
    fs::create_directories(exe_mods, ec);
    if (!ec && fs::is_directory(exe_mods, ec)) {
        return exe_mods.string();
    }
    for (const char* cand : {"/storage/emulated/0/mc3dr/mods", "/sdcard/mc3dr/mods"}) {
        ec.clear();
        fs::create_directories(cand, ec);
        if (!ec && fs::is_directory(cand, ec)) {
            return std::string(cand);
        }
    }
    return exe_mods.string();
}

void ScanLocked() {
    g_mods.clear();
    g_overrides.clear();

    if (g_mods_dir.empty()) {
        g_mods_dir = ResolveModsDirLocked();
    }
    const fs::path mods_root(g_mods_dir);
    std::error_code root_ec;
    fs::create_directories(mods_root, root_ec);

    root_ec.clear();
    if (!fs::is_directory(mods_root, root_ec)) {
        g_has_overrides.store(false, std::memory_order_release);
        lua::Shutdown();
        return;
    }

    std::error_code iter_ec;
    for (fs::directory_iterator it(mods_root, iter_ec), end; !iter_ec && it != end; it.increment(iter_ec)) {
        std::error_code entry_ec;
        if (!it->is_directory(entry_ec) || entry_ec) continue;
        const fs::path dir = it->path();
        const std::string folder = dir.filename().string();
        if (folder.empty() || folder[0] == '.') continue;

        const fs::path manifest = dir / "metadata.json";
        entry_ec.clear();
        if (!fs::is_regular_file(manifest, entry_ec) || entry_ec) continue;

        std::ifstream in(manifest, std::ios::binary);
        if (!in) {
            WriteModLog(dir.string(), logx::Level::Error, "cannot read metadata.json");
            continue;
        }
        std::ostringstream ss;
        ss << in.rdbuf();
        const std::string raw = ss.str();
        if (raw.empty() || raw.size() > (256u << 10)) {
            WriteModLog(dir.string(), logx::Level::Error, "metadata.json has invalid size");
            continue;
        }

        JsonVal root;
        JsonParser parser(raw);
        if (!parser.Parse(root) || root.type != JsonVal::Type::Object) {
            WriteModLog(dir.string(), logx::Level::Error, "invalid metadata.json");
            continue;
        }

        // metadata.json is metadata only (mod_name, description, author, version, optional entry/load_order).
        ModInfo info{};
        info.folder = folder;
        info.path = dir.string();
        info.mod_name = root.Str("mod_name", folder);
        info.description = root.Str("description", "");
        info.author = root.Str("author", "Unknown");
        info.version = root.Str("version", "1.0.0");
        info.load_order = static_cast<int>(root.Num("load_order", 100.0));

        const std::string entry = root.Str("entry", kDefaultEntry);
        info.entry_declared = root.Get("entry") != nullptr;
        info.entry = IsSafeEntryName(entry) ? entry : kDefaultEntry;

        {
            std::error_code dis_ec;
            info.enabled = !fs::exists(dir / kDisabledMarker, dis_ec);
        }
        {
            std::error_code icon_ec;
            const fs::path icon = dir / kIconFile;
            if (fs::is_regular_file(icon, icon_ec) && !icon_ec) {
                info.icon_path = icon.string();
            }
        }
        {
            std::error_code scr_ec;
            const fs::path script = dir / info.entry;
            info.has_script = fs::is_regular_file(script, scr_ec) && !scr_ec;
        }

        const fs::path ov_dir = dir / "override";
        std::error_code ov_check_ec;
        if (fs::is_directory(ov_dir, ov_check_ec) && !ov_check_ec) {
            uint32_t cnt = 0;
            std::error_code ov_ec;
            for (fs::recursive_directory_iterator oit(ov_dir, ov_ec), oend; !ov_ec && oit != oend; oit.increment(ov_ec)) {
                std::error_code file_ec;
                if (oit->is_regular_file(file_ec) && !file_ec) ++cnt;
            }
            info.override_count = cnt;
        }

        g_mods.push_back(std::move(info));
    }

    std::sort(g_mods.begin(), g_mods.end(), [](const ModInfo& a, const ModInfo& b) {
        if (a.load_order != b.load_order) return a.load_order < b.load_order;
        return ToLowerKey(a.mod_name) < ToLowerKey(b.mod_name);
    });

    for (const ModInfo& m : g_mods) {
        if (!m.enabled) continue;
        const fs::path ov_dir = fs::path(m.path) / "override";
        std::error_code ov_check_ec;
        if (m.override_count > 0u && fs::is_directory(ov_dir, ov_check_ec) && !ov_check_ec) {
            std::error_code ov_ec;
            for (fs::recursive_directory_iterator oit(ov_dir, ov_ec), oend; !ov_ec && oit != oend; oit.increment(ov_ec)) {
                std::error_code file_ec;
                if (!oit->is_regular_file(file_ec) || file_ec) continue;
                const fs::path rel = fs::relative(oit->path(), ov_dir, file_ec);
                if (file_ec) continue;
                g_overrides[ToLowerKey(rel.generic_string())] = oit->path().string();
            }
        }
    }

    g_has_overrides.store(!g_overrides.empty(), std::memory_order_release);

    // Load & run real Lua entry scripts (main.lua) for all enabled mods.
    lua::LoadAll(g_mods);

    LOGI("[OK] mods: scanned %zu mod(s) in %s (%zu file overrides)",
         g_mods.size(), g_mods_dir.c_str(), g_overrides.size());
}

void EnsureInitLocked() {
    if (!g_initialized) {
        g_initialized = true;
        g_mods_dir = ResolveModsDirLocked();
        ScanLocked();
    }
}

}  // namespace

void Init() {
    std::lock_guard<std::mutex> lk(g_mu);
    EnsureInitLocked();
}

void Reload() {
    std::lock_guard<std::mutex> lk(g_mu);
    g_initialized = true;
    g_mods_dir = ResolveModsDirLocked();
    ScanLocked();
}

std::string ModsDir() {
    std::lock_guard<std::mutex> lk(g_mu);
    EnsureInitLocked();
    return g_mods_dir;
}

void MarkPendingRestart() {
    std::lock_guard<std::mutex> lk(g_mu);
    g_pending_restart = true;
}

bool PendingRestart() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_pending_restart;
}

bool SetModEnabled(const std::string& folder, bool enabled) {
    if (folder.empty() || folder.find('/') != std::string::npos || folder.find('\\') != std::string::npos ||
        folder == "." || folder == "..") {
        return false;
    }
    std::lock_guard<std::mutex> lk(g_mu);
    EnsureInitLocked();
    const fs::path dir = fs::path(g_mods_dir) / folder;
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return false;
    const fs::path marker = dir / kDisabledMarker;
    if (enabled) {
        fs::remove(marker, ec);
    } else {
        std::ofstream out(marker, std::ios::binary | std::ios::trunc);
        if (!out) return false;
    }
    g_pending_restart = true;
    ScanLocked();
    return true;
}

std::string GetModsJson() {
    std::lock_guard<std::mutex> lk(g_mu);
    EnsureInitLocked();
    std::string j = "{\"modsDir\":\"";
    j += JsonEscape(g_mods_dir);
    j += "\",\"pendingRestart\":";
    j += g_pending_restart ? "true" : "false";
    j += ",\"mods\":[";
    for (size_t i = 0; i < g_mods.size(); ++i) {
        const ModInfo& m = g_mods[i];
        if (i > 0) j += ",";
        j += "{";
        j += "\"folder\":\"" + JsonEscape(m.folder) + "\",";
        j += "\"modName\":\"" + JsonEscape(m.mod_name) + "\",";
        j += "\"description\":\"" + JsonEscape(m.description) + "\",";
        j += "\"author\":\"" + JsonEscape(m.author) + "\",";
        j += "\"version\":\"" + JsonEscape(m.version) + "\",";
        j += "\"entry\":\"" + JsonEscape(m.entry) + "\",";
        j += "\"loadOrder\":" + std::to_string(m.load_order) + ",";
        j += "\"enabled\":" + std::string(m.enabled ? "true" : "false") + ",";
        j += "\"hasScript\":" + std::string(m.has_script ? "true" : "false") + ",";
        j += "\"scriptLoaded\":" + std::string(m.script_loaded ? "true" : "false") + ",";
        j += "\"overrideCount\":" + std::to_string(m.override_count) + ",";
        j += "\"iconPath\":\"" + JsonEscape(m.icon_path) + "\",";
        j += "\"menuButtonCount\":" + std::to_string(m.menu_button_count) + ",";
        j += "\"hasCarTweaks\":" + std::string(m.has_car_tweaks ? "true" : "false");
        j += "}";
    }
    j += "]}";
    return j;
}

std::vector<std::string> GetMainMenuButtonLabels() {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureInitLocked();
    }
    const auto metas = lua::GetButtons();
    std::vector<std::string> out;
    out.reserve(metas.size());
    for (const auto& m : metas) out.push_back(m.label);
    return out;
}

void TriggerMainMenuButton(size_t index) {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureInitLocked();
    }
    lua::TriggerButton(index);
}

bool HasEventListeners(const char* event_name) {
    return lua::HasListeners(event_name);
}

void FireEvent(const char* event_name) {
    if (!lua::HasListeners(event_name)) return;
    lua::FireEvent(event_name);
}

void ApplyScriptCarTweaks(float special_mult, float ai_ratio_mult, float rubberband_mult, bool active) {
    g_has_car_tweaks.store(active, std::memory_order_relaxed);
    g_special_mult.store(std::clamp(special_mult, 0.1f, 5.0f), std::memory_order_relaxed);
    g_ai_ratio_mult.store(std::clamp(ai_ratio_mult, 0.1f, 4.0f), std::memory_order_relaxed);
    g_rubberband_mult.store(std::clamp(rubberband_mult, 0.0f, 3.0f), std::memory_order_relaxed);
}

void SetBloomOverride(const BloomOverride& cfg) {
    const float power = std::isfinite(cfg.power) ? std::clamp(cfg.power, 0.0f, 4.0f) : 1.0f;
    const float threshold = std::isfinite(cfg.threshold) ? std::clamp(cfg.threshold, 0.0f, 1.0f) : 0.70f;
    const float intensity = std::isfinite(cfg.intensity) ? std::clamp(cfg.intensity, 0.0f, 4.0f) : 1.0f;
    g_bloom_power.store(power, std::memory_order_relaxed);
    g_bloom_threshold.store(threshold, std::memory_order_relaxed);
    g_bloom_has_threshold.store(cfg.has_threshold, std::memory_order_relaxed);
    g_bloom_intensity.store(intensity, std::memory_order_relaxed);
    g_bloom_active.store(cfg.active, std::memory_order_release);
}

void ResetBloomOverride() {
    g_bloom_active.store(false, std::memory_order_release);
    g_bloom_power.store(1.0f, std::memory_order_relaxed);
    g_bloom_has_threshold.store(false, std::memory_order_relaxed);
    g_bloom_threshold.store(0.70f, std::memory_order_relaxed);
    g_bloom_intensity.store(1.0f, std::memory_order_relaxed);
}

BloomOverride GetBloomOverride() {
    BloomOverride out{};
    out.active = g_bloom_active.load(std::memory_order_acquire);
    if (!out.active) return out;
    out.power = g_bloom_power.load(std::memory_order_relaxed);
    out.has_threshold = g_bloom_has_threshold.load(std::memory_order_relaxed);
    out.threshold = g_bloom_threshold.load(std::memory_order_relaxed);
    out.intensity = g_bloom_intensity.load(std::memory_order_relaxed);
    return out;
}

std::string ResolveAssetOverride(const std::vector<std::string>& parts) {
    if (!g_has_overrides.load(std::memory_order_acquire) || parts.empty()) return {};
    std::string rel;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) rel.push_back('/');
        rel += parts[i];
    }
    const std::string key = ToLowerKey(rel);
    std::lock_guard<std::mutex> lk(g_mu);
    auto it = g_overrides.find(key);
    return (it != g_overrides.end()) ? it->second : std::string{};
}

void RegisterRuntimeOverride(const std::string& rel_path, const std::string& host_path) {
    if (rel_path.empty() || host_path.empty()) return;
    const std::string key = ToLowerKey(rel_path);
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_overrides[key] = host_path;
    }
    g_has_overrides.store(true, std::memory_order_release);
}

bool HasCarTweaks() {
    return g_has_car_tweaks.load(std::memory_order_relaxed);
}

float SpecialRechargeMult() {
    return g_special_mult.load(std::memory_order_relaxed);
}

float AiRatioMult() {
    return g_ai_ratio_mult.load(std::memory_order_relaxed);
}

float RubberbandMult() {
    return g_rubberband_mult.load(std::memory_order_relaxed);
}

}  // namespace game::mods
