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
#include "host.h"

namespace game::mods {
namespace {

namespace fs = std::filesystem;

constexpr const char* kSeedMarker = ".seeded";
constexpr const char* kDisabledMarker = ".disabled";
constexpr const char* kHelloWorldFolder = "hello world";
constexpr const char* kHelloWorldJson = R"({
  "mod_name": "Hello World",
  "description": "Sample test mod that adds a Hello World button to the Main Menu.",
  "author": "MC3DR Team",
  "version": "1.0.0",
  "main_menu_buttons": [
    {
      "label": "Hello World",
      "title": "Hello World",
      "message": "Hello from mc3dr/mods/hello world! The Modding SDK is working."
    }
  ]
}
)";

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

std::mutex g_mu;
bool g_initialized = false;
bool g_pending_restart = false;
std::string g_mods_dir;
std::vector<ModInfo> g_mods;
std::vector<MainMenuButton> g_active_buttons;
std::unordered_map<std::string, std::string> g_overrides;

std::atomic<bool> g_has_overrides{false};
std::atomic<bool> g_has_car_tweaks{false};
std::atomic<float> g_special_mult{1.0f};
std::atomic<float> g_ai_ratio_mult{1.0f};
std::atomic<float> g_rubberband_mult{1.0f};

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

void SeedHelloWorldOnceLocked(const fs::path& mods_root) {
    std::error_code ec;
    const fs::path marker = mods_root / kSeedMarker;
    if (fs::exists(marker, ec)) return;

    const fs::path hw_dir = mods_root / kHelloWorldFolder;
    fs::create_directories(hw_dir, ec);
    if (!ec) {
        const fs::path manifest = hw_dir / "mod_data.json";
        if (!fs::exists(manifest, ec)) {
            std::ofstream out(manifest, std::ios::binary | std::ios::trunc);
            if (out) {
                out << kHelloWorldJson;
            }
        }
    }
    std::ofstream m(marker, std::ios::binary | std::ios::trunc);
    if (m) m << "seeded\n";
}

void ScanLocked() {
    g_mods.clear();
    g_active_buttons.clear();
    g_overrides.clear();

    if (g_mods_dir.empty()) {
        g_mods_dir = ResolveModsDirLocked();
    }
    const fs::path mods_root(g_mods_dir);
    std::error_code root_ec;
    fs::create_directories(mods_root, root_ec);
    SeedHelloWorldOnceLocked(mods_root);

    root_ec.clear();
    if (!fs::is_directory(mods_root, root_ec)) {
        g_has_overrides.store(false, std::memory_order_release);
        g_has_car_tweaks.store(false, std::memory_order_release);
        g_special_mult.store(1.0f, std::memory_order_relaxed);
        g_ai_ratio_mult.store(1.0f, std::memory_order_relaxed);
        g_rubberband_mult.store(1.0f, std::memory_order_relaxed);
        return;
    }

    std::error_code iter_ec;
    for (fs::directory_iterator it(mods_root, iter_ec), end; !iter_ec && it != end; it.increment(iter_ec)) {
        std::error_code entry_ec;
        if (!it->is_directory(entry_ec) || entry_ec) continue;
        const fs::path dir = it->path();
        const std::string folder = dir.filename().string();
        if (folder.empty() || folder[0] == '.') continue;

        const fs::path manifest = dir / "mod_data.json";
        entry_ec.clear();
        if (!fs::is_regular_file(manifest, entry_ec) || entry_ec) continue;

        std::ifstream in(manifest, std::ios::binary);
        if (!in) continue;
        std::ostringstream ss;
        ss << in.rdbuf();
        const std::string raw = ss.str();
        if (raw.empty() || raw.size() > (256u << 10)) continue;

        JsonVal root;
        JsonParser parser(raw);
        if (!parser.Parse(root) || root.type != JsonVal::Type::Object) {
            LOGW("[WARN] mods: invalid mod_data.json in %s", folder.c_str());
            continue;
        }

        ModInfo info{};
        info.folder = folder;
        info.path = dir.string();
        info.mod_name = root.Str("mod_name", folder);
        info.description = root.Str("description", "");
        info.author = root.Str("author", "Unknown");
        info.version = root.Str("version", "1.0.0");
        info.load_order = static_cast<int>(root.Num("load_order", 100.0));
        {
            std::error_code dis_ec;
            info.enabled = fs::exists(dir / kDisabledMarker, dis_ec) ? false : true;
        }

        if (const JsonVal* btns = root.Get("main_menu_buttons"); btns && btns->type == JsonVal::Type::Array) {
            for (const JsonVal& bv : btns->arr) {
                if (bv.type != JsonVal::Type::Object) continue;
                MainMenuButton mb{};
                mb.mod_folder = info.folder;
                mb.mod_name = info.mod_name;
                mb.label = bv.Str("label");
                if (mb.label.empty()) continue;
                mb.title = bv.Str("title", mb.label);
                mb.message = bv.Str("message", info.description.empty() ? info.mod_name : info.description);
                info.main_menu_buttons.push_back(std::move(mb));
                if (info.main_menu_buttons.size() >= 4u) break;
            }
        }

        if (const JsonVal* ct = root.Get("car_tweaks"); ct && ct->type == JsonVal::Type::Object) {
            info.car_tweaks.active = true;
            info.car_tweaks.special_recharge_mult =
                std::clamp(static_cast<float>(ct->Num("special_recharge_mult", 1.0)), 0.1f, 5.0f);
            info.car_tweaks.ai_ratio_mult =
                std::clamp(static_cast<float>(ct->Num("ai_ratio_mult", 1.0)), 0.1f, 4.0f);
            info.car_tweaks.rubberband_mult =
                std::clamp(static_cast<float>(ct->Num("rubberband_mult", 1.0)), 0.0f, 3.0f);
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

    bool any_tweaks = false;
    float sp_mult = 1.0f;
    float ai_mult = 1.0f;
    float rb_mult = 1.0f;

    for (const ModInfo& m : g_mods) {
        if (!m.enabled) continue;
        for (const MainMenuButton& b : m.main_menu_buttons) {
            if (g_active_buttons.size() < 16u) {
                g_active_buttons.push_back(b);
            }
        }
        if (m.car_tweaks.active) {
            any_tweaks = true;
            sp_mult *= m.car_tweaks.special_recharge_mult;
            ai_mult *= m.car_tweaks.ai_ratio_mult;
            rb_mult *= m.car_tweaks.rubberband_mult;
        }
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
    g_has_car_tweaks.store(any_tweaks, std::memory_order_release);
    g_special_mult.store(std::clamp(sp_mult, 0.1f, 5.0f), std::memory_order_relaxed);
    g_ai_ratio_mult.store(std::clamp(ai_mult, 0.1f, 4.0f), std::memory_order_relaxed);
    g_rubberband_mult.store(std::clamp(rb_mult, 0.0f, 3.0f), std::memory_order_relaxed);

    LOGI("[OK] mods: scanned %zu mod(s) in %s (%zu menu btn, %zu file overrides)",
         g_mods.size(), g_mods_dir.c_str(), g_active_buttons.size(), g_overrides.size());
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
        j += "\"loadOrder\":" + std::to_string(m.load_order) + ",";
        j += "\"enabled\":" + std::string(m.enabled ? "true" : "false") + ",";
        j += "\"overrideCount\":" + std::to_string(m.override_count) + ",";
        j += "\"menuButtonCount\":" + std::to_string(m.main_menu_buttons.size()) + ",";
        j += "\"hasCarTweaks\":" + std::string(m.car_tweaks.active ? "true" : "false");
        j += "}";
    }
    j += "]}";
    return j;
}

std::vector<MainMenuButton> GetMainMenuButtons() {
    std::lock_guard<std::mutex> lk(g_mu);
    EnsureInitLocked();
    return g_active_buttons;
}

void TriggerMainMenuButton(size_t index) {
    MainMenuButton btn{};
    {
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureInitLocked();
        if (index >= g_active_buttons.size()) return;
        btn = g_active_buttons[index];
    }
    LOGI("[OK] mods: triggered main menu button \"%s\" (%s)", btn.label.c_str(), btn.mod_folder.c_str());
    host::ShowModMessageDialog(btn.title, btn.message);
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
