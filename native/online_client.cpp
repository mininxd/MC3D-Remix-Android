#include "common/online_client.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <jni.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_system.h>

#include "app/app.h"
#include "core/log.h"

namespace online {

namespace {

constexpr uint8_t kPacketMagic[4] = {'M', 'C', '3', 'D'};
constexpr uint8_t kCompactPoseMagic[4] = {'M', 'C', '3', 'Q'};
constexpr uint8_t kBotPacketMagic[4] = {'B', 'O', 'T', 'S'};
constexpr size_t kCompactPoseBytes = 48u;           // 4 magic + 4 pid + 1 city + 1 steer + 2 speed + 12 pos + 8 quat + 6 vel + 2 yaw_rate + 4 flags + 4 seq
constexpr size_t kVehiclePacketV1Bytes = 64u;       // 4 magic + 4 pid + 4 city + 48 mat34 + 4 speed
constexpr size_t kVehiclePacketV2Bytes = 88u;       // v1 + 12 vel[3] + 4 yaw_rate + 4 steer + 4 visual_flags
constexpr uint64_t kPeerStaleTimeoutMs = 5000ull;
constexpr uint64_t kSendIntervalMs = 25ull;         // 40 Hz cap -> steady 30-40 Hz vehicle sync on 30-60 FPS devices
constexpr uint64_t kTelemetrySummaryMs = 5000ull;   // 5s complex telemetry dump in network_log.txt

struct RemotePeer {
    uint32_t player_id = 0;
    uint32_t city_id = 0;
    float mat34[12]{};
    float speed_mps = 0.0f;
    float vel[3]{};
    float yaw_rate = 0.0f;
    float steer = 0.0f;
    uint32_t visual_flags = 0u;
    bool has_v2_kinematics = false;
    float prev_pos[3]{};
    float prev_yaw = 0.0f;
    float prev_speed = 0.0f;
    uint64_t prev_rx_ms = 0;
    uint64_t last_rx_ms = 0;
    uint64_t rx_packets = 0;
    uint32_t last_rx_seq = 0;
    bool has_rx_seq = false;
    bool has_render_pos = false;
    float render_x = 0.0f;
    float render_y = 0.0f;
    float render_z = 0.0f;
    bool occluded = false;
};

template <typename F>
void WithActivity(const char* name, const char* sig, F&& call) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return;
    jclass cls = env->GetObjectClass(activity);
    jmethodID m = env->GetMethodID(cls, name, sig);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (m) call(env, activity, m);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
}

uint64_t SteadyNowMs() {
    auto since = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(since).count());
}

const char* CityNameForId(uint32_t city_id) {
    switch (city_id) {
        case 0u: return "SanDiego";
        case 1u: return "Atlanta";
        case 2u: return "Detroit";
        case 3u: return "Tokyo";
        default: return "SanDiego";
    }
}

std::mutex g_log_mu;
std::FILE* g_log_fp = nullptr;
bool g_log_open_attempted = false;
std::atomic<bool> g_online_enabled{false};

void EnsureLogOpenLocked() {
    if (g_log_fp || g_log_open_attempted) return;
    g_log_open_attempted = true;

    const char* candidates[] = {
        "/sdcard/mc3dr/network_log.txt",
        "/storage/emulated/0/mc3dr/network_log.txt",
        "network_log.txt",
    };
    const char* chosen = nullptr;
    for (const char* path : candidates) {
        g_log_fp = std::fopen(path, "a");
        if (g_log_fp) {
            chosen = path;
            break;
        }
    }
    if (!g_log_fp) {
        LOGE("[ONLINE] failed to open network_log.txt for writing");
        return;
    }

    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_val{};
    localtime_r(&tt, &tm_val);
    char date_buf[64];
    std::strftime(date_buf, sizeof(date_buf), "%Y-%m-%d %H:%M:%S", &tm_val);
    std::fprintf(g_log_fp,
                 "\n====================================================================\n"
                 "=== MC3D-Remix Online Network Debug Log (Session %s) ===\n"
                 "=== Path: %s ===\n"
                 "====================================================================\n",
                 date_buf, chosen ? chosen : "unknown");
    std::fflush(g_log_fp);
}

void WriteLogLine(const char* level, const char* subsys, const char* msg) {
    if (!g_online_enabled.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lock(g_log_mu);
    EnsureLogOpenLocked();
    if (!g_log_fp) return;

    auto now = std::chrono::system_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_val{};
    localtime_r(&tt, &tm_val);
    char time_buf[32];
    std::strftime(time_buf, sizeof(time_buf), "%H:%M:%S", &tm_val);

    std::fprintf(g_log_fp, "[%s.%03lld] [%-5s] [%-8s] %s\n",
                 time_buf, static_cast<long long>(ms.count()),
                 level ? level : "INFO",
                 subsys ? subsys : "NET",
                 msg ? msg : "");
    std::fflush(g_log_fp);
}

std::mutex g_mu;
bool g_last_enabled = false;
std::string g_last_url;
std::string g_last_user;
std::string g_last_room;
std::string g_status_text = "Offline";
CityStats g_city_stats{};
std::atomic<int> g_state{static_cast<int>(State::Offline)};
std::atomic<uint32_t> g_player_id{0};
std::atomic<uint32_t> g_online_count{0};
std::atomic<bool> g_status_changed{false};
std::atomic<bool> g_server_status_screen_open{false};
std::atomic<uint64_t> g_last_uid_copy_ms{0ull};

std::mutex g_cruise_mu;
bool g_in_cruise_room = false;
uint32_t g_joined_city_id = 0xFFFFFFFFu;
std::string g_joined_room_tag;
uint64_t g_last_tx_ms = 0;
uint64_t g_last_summary_ms = 0;
uint64_t g_tx_packets = 0;
uint64_t g_tx_bytes = 0;
uint64_t g_rx_packets = 0;
uint64_t g_rx_bytes = 0;
float g_local_x = 0.0f, g_local_y = 0.0f, g_local_z = 0.0f, g_local_yaw = 0.0f;
bool g_local_valid = false;
std::unordered_map<uint32_t, RemotePeer> g_peers;
std::unordered_map<uint32_t, std::string> g_peer_names;
std::unordered_map<uint32_t, std::string> g_peer_user_ids;
std::unordered_map<uint32_t, VehicleAppearance> g_peer_vehicles;
std::unordered_map<uint32_t, VehicleAppearance> g_premanifest_vehicles;
std::mutex g_premanifest_mu;
std::condition_variable g_premanifest_cv;
uint64_t g_premanifest_gen = 0u;
bool g_premanifest_done = false;
uint32_t g_pose_tx_seq = 0u;
std::unordered_map<uint32_t, int> g_peer_bot_modes;
std::unordered_map<uint32_t, uint64_t> g_bot_tx_last_ms;
std::unordered_set<uint32_t> g_sticky_peers;
uint64_t g_last_sticky_swap_ms = 0;
std::atomic<bool> g_diag_upload_requested{false};
VehicleAppearance g_local_vehicle{};
bool g_local_vehicle_sent_in_room = false;
std::atomic<bool> g_bot_authority{false};
std::atomic<uint32_t> g_player_render_limit{16u};

struct RaceLobbyEntry {
    uint16_t race_id = 0u;
    uint32_t host_id = 0u;
    std::vector<RaceRoomMember> members;
    uint64_t updated_ms = 0u;
    bool arcade_mode = false;
    int8_t city = -1;
    int16_t loc_idx = -1;
};

struct RaceFinishRecord {
    uint32_t player_id = 0u;
    std::string nickname;
    uint32_t finish_ms = 0u;
};

std::mutex g_race_room_mu;
std::unordered_map<uint16_t, RaceLobbyEntry> g_race_lobbies;
std::unordered_map<uint16_t, std::pair<uint32_t, bool>> g_race_arcade_flags;  // race_id -> {host_id, arcade_mode}
std::unordered_map<uint16_t, std::pair<int8_t, int16_t>> g_race_meta_cache;   // race_id -> {city, loc_idx}
std::unordered_map<uint32_t, bool> g_peer_zone_flags;
std::unordered_map<uint32_t, bool> g_peer_model_zone_flags;                         // player_id -> uses Zone special
uint16_t g_local_race_lobby_id = 0u;
bool g_has_pending_race_launch = false;
PendingRaceLaunch g_pending_race_launch{};
std::atomic<bool> g_online_race_session_active{false};
std::atomic<bool> g_online_race_session_host{false};
std::atomic<bool> g_online_race_session_arcade{false};
std::atomic<bool> g_online_race_session_disable_specials{false};
std::atomic<bool> g_local_arcade_cheat{false};
std::atomic<bool> g_local_zone_special{false};
std::atomic<bool> g_local_no_traffic{false};
std::atomic<bool> g_host_no_traffic_valid{false};
std::atomic<bool> g_host_no_traffic_val{false};
std::atomic<uint16_t> g_online_race_session_id{0u};
std::atomic<uint32_t> g_online_race_session_gen{0u};
std::atomic<uint32_t> g_online_race_session_host_id{0u};
std::atomic<int8_t> g_online_race_session_city{-1};
std::atomic<int16_t> g_online_race_session_loc{-1};
std::unordered_set<uint32_t> g_online_race_member_ids;
std::unordered_set<uint32_t> g_race_loaded_peers;
uint64_t g_race_barrier_start_ms = 0u;
uint64_t g_last_race_loaded_tx_ms = 0u;
std::unordered_set<uint32_t> g_race_preview_ready_peers;
uint64_t g_race_preview_barrier_start_ms = 0u;
uint64_t g_last_race_preview_tx_ms = 0u;
uint16_t g_last_launched_race_id = 0u;
uint64_t g_last_launched_ms = 0u;
bool g_local_race_loaded_sent = false;
bool g_local_race_preview_ready_sent = false;
bool g_local_race_finish_sent = false;
std::vector<RaceFinishRecord> g_race_finishes;
std::atomic<bool> g_use_state_race_fallback{false};
uint64_t g_last_fallback_sync_ms = 0u;
uint64_t g_last_arcade_sync_ms = 0u;
uint64_t g_last_traffic_sync_ms = 0u;

std::mutex g_chat_mu;
std::vector<ChatMessage> g_chat_history;
constexpr size_t kMaxChatHistory = 24u;

constexpr const char* kQuickChatPresets[] = {
    "Ready to race!",
    "Follow me!",
    "Wait up!",
    "Nice ride!",
    "Let's race!",
    "Good race!",
    "Rematch?",
    "Sorry!",
};
constexpr int kQuickChatPresetCount =
    static_cast<int>(sizeof(kQuickChatPresets) / sizeof(kQuickChatPresets[0]));

std::string SanitizeWireNick(const std::string& raw, uint32_t fallback_pid) {
    std::string out;
    out.reserve(std::min<size_t>(raw.size(), 24u));
    for (unsigned char c : raw) {
        if (c < 0x20u || c == ',' || c == ':') continue;
        out.push_back(c == ' ' ? '_' : static_cast<char>(c));
        if (out.size() >= 24u) break;
    }
    if (out.empty()) {
        out = "Player" + std::to_string(fallback_pid);
    }
    return out;
}

std::string DecodeWireNick(const std::string& raw) {
    std::string out = raw;
    for (char& c : out) {
        if (c == '_') c = ' ';
    }
    return out;
}

std::string LocalNicknameSafe() {
    std::lock_guard<std::mutex> lock(g_mu);
    return g_last_user.empty() ? "Player" : g_last_user;
}

std::string FormatLobbyMembersCsv(const std::vector<RaceRoomMember>& members) {
    std::string csv;
    for (size_t i = 0; i < members.size(); ++i) {
        if (i > 0) csv.push_back(',');
        csv += std::to_string(members[i].player_id);
        csv.push_back(':');
        csv += SanitizeWireNick(members[i].nickname, members[i].player_id);
    }
    return csv;
}

void ParseLobbyMembersCsv(const std::string& csv, std::vector<RaceRoomMember>& out) {
    out.clear();
    size_t pos = 0;
    while (pos < csv.size()) {
        size_t comma = csv.find(',', pos);
        if (comma == std::string::npos) comma = csv.size();
        const std::string item = csv.substr(pos, comma - pos);
        pos = (comma < csv.size()) ? (comma + 1) : csv.size();
        const size_t colon = item.find(':');
        if (colon == std::string::npos || colon == 0) continue;
        const uint32_t pid = static_cast<uint32_t>(std::strtoul(item.substr(0, colon).c_str(), nullptr, 10));
        if (pid == 0u) continue;
        std::string nick = DecodeWireNick(item.substr(colon + 1));
        if (nick.empty()) nick = "Player " + std::to_string(pid);
        bool dup = false;
        for (const auto& m : out) {
            if (m.player_id == pid) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            out.push_back(RaceRoomMember{pid, std::move(nick)});
        }
    }
}

void PushChatLocked(uint32_t pid, std::string sender, std::string text, bool is_system) {
    if (text.empty()) return;
    if (text.size() > 140u) text.resize(140u);
    if (sender.size() > 28u) sender.resize(28u);
    const uint64_t now_ms = SteadyNowMs();
    // Deduplicate identical (pid, text) delivered across redundant CHAT + STATE QCHAT paths within 2000ms.
    if (!is_system) {
        for (auto it = g_chat_history.rbegin(); it != g_chat_history.rend(); ++it) {
            if (now_ms > it->timestamp_ms + 2000ull) break;
            if (!it->is_system && it->player_id == pid && it->text == text) {
                return;
            }
        }
    }
    ChatMessage cm{};
    cm.player_id = pid;
    cm.sender = std::move(sender);
    cm.text = std::move(text);
    cm.timestamp_ms = now_ms;
    cm.is_system = is_system;
    g_chat_history.push_back(std::move(cm));
    if (g_chat_history.size() > kMaxChatHistory) {
        g_chat_history.erase(g_chat_history.begin(),
                             g_chat_history.begin() + (g_chat_history.size() - kMaxChatHistory));
    }
}

bool AnyMemberUsesZoneLocked(const std::vector<uint32_t>& member_ids, uint32_t my_id) {
    for (uint32_t pid : member_ids) {
        if (pid == 0u) continue;
        if (pid == my_id) {
            if (g_local_zone_special.load(std::memory_order_relaxed)) return true;
        } else {
            auto zit = g_peer_zone_flags.find(pid);
            if (zit != g_peer_zone_flags.end() && zit->second) return true;
            auto mit = g_peer_model_zone_flags.find(pid);
            if (mit != g_peer_model_zone_flags.end() && mit->second) return true;
        }
    }
    return false;
}

bool AnyLobbyMemberUsesZoneLocked(const RaceLobbyEntry& e, uint32_t my_id) {
    for (const auto& m : e.members) {
        if (m.player_id == my_id) {
            if (g_local_zone_special.load(std::memory_order_relaxed)) return true;
        } else {
            auto zit = g_peer_zone_flags.find(m.player_id);
            if (zit != g_peer_zone_flags.end() && zit->second) return true;
            auto mit = g_peer_model_zone_flags.find(m.player_id);
            if (mit != g_peer_model_zone_flags.end() && mit->second) return true;
        }
    }
    return false;
}

void ClearAllRaceLobbiesState(bool clear_active_race_session) {
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    g_race_lobbies.clear();
    g_race_arcade_flags.clear();
    g_race_meta_cache.clear();
    g_peer_zone_flags.clear();
    g_peer_model_zone_flags.clear();
    g_host_no_traffic_valid.store(false, std::memory_order_release);
    g_local_race_lobby_id = 0u;
    g_has_pending_race_launch = false;
    g_pending_race_launch = PendingRaceLaunch{};
    if (clear_active_race_session) {
        g_online_race_session_active.store(false, std::memory_order_release);
        g_online_race_session_host.store(false, std::memory_order_release);
        g_online_race_session_arcade.store(false, std::memory_order_release);
        g_online_race_session_disable_specials.store(false, std::memory_order_release);
        g_online_race_session_id.store(0u, std::memory_order_release);
        g_online_race_member_ids.clear();
        g_race_loaded_peers.clear();
        g_race_barrier_start_ms = 0u;
        g_last_race_loaded_tx_ms = 0u;
        g_race_preview_ready_peers.clear();
        g_race_preview_barrier_start_ms = 0u;
        g_last_race_preview_tx_ms = 0u;
        g_local_race_loaded_sent = false;
        g_local_race_preview_ready_sent = false;
        g_local_race_finish_sent = false;
        g_race_finishes.clear();
    }
}

void RemovePeerFromRaceLobbiesLocked(uint32_t pid) {
    if (pid == 0u) return;
    for (auto it = g_race_lobbies.begin(); it != g_race_lobbies.end();) {
        auto& members = it->second.members;
        members.erase(std::remove_if(members.begin(), members.end(),
                                     [pid](const RaceRoomMember& m) { return m.player_id == pid; }),
                      members.end());
        if (members.empty()) {
            if (g_local_race_lobby_id == it->first) g_local_race_lobby_id = 0u;
            it = g_race_lobbies.erase(it);
        } else {
            if (it->second.host_id == pid) {
                it->second.host_id = members[0].player_id;
            }
            ++it;
        }
    }
}

void RemovePeerFromRaceLobbies(uint32_t pid) {
    if (pid == 0u) return;
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    RemovePeerFromRaceLobbiesLocked(pid);
}

std::mutex g_uid_mu;
std::string g_local_user_id;

bool IsValidEightDigitId(const std::string& s) {
    if (s.size() != 8u) return false;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
    }
    return true;
}

std::filesystem::path HiddenUserIdPath() {
    // Stored right next to the persistent cheatcode list inside app::ExeDir()/shadercache/
    return app::ExeDir() / "shadercache" / "shader_profile.bin";
}

std::string EnsureLocalUserId() {
    std::lock_guard<std::mutex> lock(g_uid_mu);
    if (IsValidEightDigitId(g_local_user_id)) return g_local_user_id;

    const auto uid_path = HiddenUserIdPath();
    {
        std::ifstream in(uid_path);
        if (in.is_open()) {
            std::string line;
            if (std::getline(in, line)) {
                while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) {
                    line.pop_back();
                }
                if (IsValidEightDigitId(line)) {
                    g_local_user_id = line;
                    return g_local_user_id;
                }
            }
        }
    }

    // Generate a random 8-digit numeric ID in [10000000, 99999999]
    std::random_device rd;
    const uint64_t t_now = static_cast<uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    std::seed_seq seed{rd(), rd(), static_cast<uint32_t>(t_now & 0xFFFFFFFFull),
                       static_cast<uint32_t>(t_now >> 32)};
    std::mt19937_64 gen(seed);
    std::uniform_int_distribution<uint32_t> dist(10000000u, 99999999u);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%08u", dist(gen));
    g_local_user_id = buf;

    std::error_code ec;
    std::filesystem::create_directories(uid_path.parent_path(), ec);
    auto tmp_path = uid_path;
    tmp_path += ".tmp";
    {
        std::ofstream out(tmp_path, std::ios::trunc);
        if (out.is_open()) {
            out << g_local_user_id << '\n';
            out.flush();
        }
    }
    std::filesystem::rename(tmp_path, uid_path, ec);
    if (ec) {
        std::filesystem::remove(uid_path, ec);
        ec.clear();
        std::filesystem::rename(tmp_path, uid_path, ec);
    }
    LOGI("[ONLINE] Generated persistent 8-digit userId #%s", g_local_user_id.c_str());
    return g_local_user_id;
}

std::string SanitizeModelToken(const std::string& raw) {
    std::string out;
    out.reserve(std::min<size_t>(raw.size(), 21u));
    for (char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_') {
            out.push_back(c);
            if (out.size() >= 21u) break;
        }
    }
    return out;
}

std::string SanitizeCustomB64Token(const std::string& raw) {
    std::string out;
    out.reserve(std::min<size_t>(raw.size(), 320u));
    for (char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '=' || c == '-' || c == '_') {
            out.push_back(c);
            if (out.size() >= 320u) break;
        }
    }
    return out;
}

std::string FormatVehInfoCommand(const VehicleAppearance& info) {
    char buf[96];
    std::snprintf(buf, sizeof(buf), "VEH_INFO %s %u %u %u",
                  info.model.c_str(),
                  static_cast<unsigned>(info.paint_finish),
                  static_cast<unsigned>(info.paint_color),
                  static_cast<unsigned>(info.rim_id));
    std::string cmd(buf);
    if (!info.custom_b64.empty()) {
        cmd.push_back(' ');
        cmd.append(info.custom_b64);
    }
    return cmd;
}

float YawFromMat34(const float mat34[12]) {
    const float fx = -mat34[6];
    const float fz = -mat34[8];
    if (std::isfinite(fx) && std::isfinite(fz) && (fx * fx + fz * fz) > 1e-4f) {
        return std::atan2(fx, fz);
    }
    return 0.0f;
}

float WrapAngleRad(float a) {
    constexpr float kPi = 3.14159265358979323846f;
    constexpr float kTwoPi = 6.28318530717958647692f;
    while (a > kPi) a -= kTwoPi;
    while (a < -kPi) a += kTwoPi;
    return a;
}

std::mutex g_cam_mu;
float g_view[16]{};
float g_proj[16]{};
bool g_cam_valid = false;

void CallConnectLocked() {
    const std::string url = g_last_url.empty() ? "server-mc3dr.mininxd.tech" : g_last_url;
    const std::string user = g_last_user.empty() ? "Player" : g_last_user;
    const std::string uid = EnsureLocalUserId();
    WithActivity("onlineSetUserId", "(Ljava/lang/String;)V",
                 [&](JNIEnv* env, jobject a, jmethodID m) {
                     jstring juid = env->NewStringUTF(uid.c_str());
                     env->CallVoidMethod(a, m, juid);
                     env->DeleteLocalRef(juid);
                 });
    WithActivity("onlineConnect", "(Ljava/lang/String;Ljava/lang/String;)V",
                 [&](JNIEnv* env, jobject a, jmethodID m) {
                     jstring jurl = env->NewStringUTF(url.c_str());
                     jstring juser = env->NewStringUTF(user.c_str());
                     env->CallVoidMethod(a, m, jurl, juser);
                     env->DeleteLocalRef(jurl);
                     env->DeleteLocalRef(juser);
                 });
}

void CallDisconnect() {
    WithActivity("onlineDisconnect", "()V",
                 [](JNIEnv* env, jobject a, jmethodID m) { env->CallVoidMethod(a, m); });
}

void MulVec4Mat4(const float v[4], const float m[16], float out[4]) {
    for (int col = 0; col < 4; ++col) {
        out[col] = v[0] * m[0 * 4 + col] +
                   v[1] * m[1 * 4 + col] +
                   v[2] * m[2 * 4 + col] +
                   v[3] * m[3 * 4 + col];
    }
}

void WriteU32LE(uint8_t* dst, uint32_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

void WriteF32LE(uint8_t* dst, float f) {
    uint32_t bits = 0;
    std::memcpy(&bits, &f, sizeof(bits));
    WriteU32LE(dst, bits);
}

uint32_t ReadU32LE(const uint8_t* src) {
    return uint32_t(src[0]) |
           (uint32_t(src[1]) << 8) |
           (uint32_t(src[2]) << 16) |
           (uint32_t(src[3]) << 24);
}

void WriteU16LE(uint8_t* dst, uint16_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void WriteI16LE(uint8_t* dst, int16_t v) {
    WriteU16LE(dst, static_cast<uint16_t>(v));
}

int16_t ReadI16LE(const uint8_t* src) {
    const uint16_t u = static_cast<uint16_t>(src[0]) | (static_cast<uint16_t>(src[1]) << 8);
    return static_cast<int16_t>(u);
}

void Mat34ToQuat(const float mat34[12], float q[4]) {
    // Orthonormalize 3x3 basis rows (a=right, b=up, c=back) before quaternion extraction.
    float ax = mat34[0], ay = mat34[1], az = mat34[2];
    float bx = mat34[3], by = mat34[4], bz = mat34[5];
    float cx = mat34[6], cy = mat34[7], cz = mat34[8];
    auto norm3 = [](float& x, float& y, float& z, float fx, float fy, float fz) {
        const float len = std::sqrt(x * x + y * y + z * z);
        if (len > 1e-5f && std::isfinite(len)) {
            x /= len;
            y /= len;
            z /= len;
        } else {
            x = fx;
            y = fy;
            z = fz;
        }
    };
    norm3(ax, ay, az, 1.0f, 0.0f, 0.0f);
    // Orthogonalize b against a
    const float dab = ax * bx + ay * by + az * bz;
    bx -= dab * ax;
    by -= dab * ay;
    bz -= dab * az;
    norm3(bx, by, bz, 0.0f, 1.0f, 0.0f);
    // Right-handed c = a x b (guarantees det = +1)
    cx = ay * bz - az * by;
    cy = az * bx - ax * bz;
    cz = ax * by - ay * bx;
    norm3(cx, cy, cz, 0.0f, 0.0f, 1.0f);

    const float m0 = ax, m1 = ay, m2 = az;
    const float m3 = bx, m4 = by, m5 = bz;
    const float m6 = cx, m7 = cy, m8 = cz;
    const float trace = m0 + m4 + m8;
    float x, y, z, w;
    if (trace > 0.0f) {
        const float s = 2.0f * std::sqrt(trace + 1.0f);
        w = 0.25f * s;
        x = (m5 - m7) / s;
        y = (m6 - m2) / s;
        z = (m1 - m3) / s;
    } else if (m0 > m4 && m0 > m8) {
        const float s = 2.0f * std::sqrt(std::max(1e-6f, 1.0f + m0 - m4 - m8));
        w = (m5 - m7) / s;
        x = 0.25f * s;
        y = (m1 + m3) / s;
        z = (m2 + m6) / s;
    } else if (m4 > m8) {
        const float s = 2.0f * std::sqrt(std::max(1e-6f, 1.0f + m4 - m0 - m8));
        w = (m6 - m2) / s;
        x = (m1 + m3) / s;
        y = 0.25f * s;
        z = (m5 + m7) / s;
    } else {
        const float s = 2.0f * std::sqrt(std::max(1e-6f, 1.0f + m8 - m0 - m4));
        w = (m1 - m3) / s;
        x = (m2 + m6) / s;
        y = (m5 + m7) / s;
        z = 0.25f * s;
    }
    const float qlen = std::sqrt(x * x + y * y + z * z + w * w);
    if (qlen > 1e-6f && std::isfinite(qlen)) {
        q[0] = x / qlen;
        q[1] = y / qlen;
        q[2] = z / qlen;
        q[3] = w / qlen;
    } else {
        q[0] = 0.0f;
        q[1] = 0.0f;
        q[2] = 0.0f;
        q[3] = 1.0f;
    }
}

void QuatToMat34(const float q[4], const float pos[3], float mat34[12]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    const float qlen = std::sqrt(x * x + y * y + z * z + w * w);
    if (qlen > 1e-6f && std::isfinite(qlen)) {
        x /= qlen;
        y /= qlen;
        z /= qlen;
        w /= qlen;
    } else {
        x = 0.0f;
        y = 0.0f;
        z = 0.0f;
        w = 1.0f;
    }
    const float xx = x * x, yy = y * y, zz = z * z;
    const float xy = x * y, xz = x * z, yz = y * z;
    const float wx = w * x, wy = w * y, wz = w * z;
    mat34[0] = 1.0f - 2.0f * (yy + zz);
    mat34[1] = 2.0f * (xy + wz);
    mat34[2] = 2.0f * (xz - wy);
    mat34[3] = 2.0f * (xy - wz);
    mat34[4] = 1.0f - 2.0f * (xx + zz);
    mat34[5] = 2.0f * (yz + wx);
    mat34[6] = 2.0f * (xz + wy);
    mat34[7] = 2.0f * (yz - wx);
    mat34[8] = 1.0f - 2.0f * (xx + yy);
    mat34[9] = pos[0];
    mat34[10] = pos[1];
    mat34[11] = pos[2];
}

int16_t QuantizeI16(float v, float scale) {
    if (!std::isfinite(v)) return 0;
    const float scaled = std::clamp(v * scale, -32767.0f, 32767.0f);
    return static_cast<int16_t>(std::lround(scaled));
}

float ReadF32LE(const uint8_t* src) {
    const uint32_t bits = ReadU32LE(src);
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

}  // namespace

void LogNet(const char* level, const char* subsys, const char* fmt, ...) {
    if (!g_online_enabled.load(std::memory_order_relaxed)) return;
    char buf[768];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    WriteLogLine(level, subsys, buf);
}

void SyncConfig(bool enabled, const std::string& server_url, const std::string& username,
                const std::string& room_name) {
    const std::string norm_url = server_url.empty() ? "server-mc3dr.mininxd.tech" : server_url;
    const std::string norm_user = username.empty() ? "Player" : username;

    bool need_connect = false;
    bool need_disconnect = false;
    bool room_changed_only = false;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (enabled == g_last_enabled && norm_url == g_last_url &&
            norm_user == g_last_user && room_name == g_last_room) {
            return;
        }
        const bool conn_changed = (enabled != g_last_enabled || norm_url != g_last_url || norm_user != g_last_user);
        g_last_enabled = enabled;
        g_last_url = norm_url;
        g_last_user = norm_user;
        g_last_room = room_name;
        if (enabled) {
            g_online_enabled.store(true, std::memory_order_release);
            if (conn_changed) {
                need_connect = true;
                g_status_text = "Connecting...";
                g_state.store(static_cast<int>(State::Connecting), std::memory_order_relaxed);
                g_city_stats = CityStats{};
                g_status_changed.store(true, std::memory_order_release);
            } else {
                room_changed_only = true;
                g_status_changed.store(true, std::memory_order_release);
            }
        } else {
            need_disconnect = true;
            g_status_text = "Offline";
            g_city_stats = CityStats{};
            g_state.store(static_cast<int>(State::Offline), std::memory_order_relaxed);
            g_player_id.store(0, std::memory_order_relaxed);
            g_online_count.store(0, std::memory_order_relaxed);
            g_status_changed.store(true, std::memory_order_release);
        }
    }

    if (need_connect) {
        LogNet("INFO", "CONFIG", "Online Mode ENABLED | url='%s' | username='%s' | room='%s'",
               norm_url.c_str(), norm_user.c_str(), room_name.empty() ? "(public)" : room_name.c_str());
        {
            std::lock_guard<std::mutex> clock(g_cruise_mu);
            g_in_cruise_room = false;
            g_joined_city_id = 0xFFFFFFFFu;
            g_joined_room_tag.clear();
            g_peers.clear();
            g_peer_names.clear();
            g_peer_user_ids.clear();
            g_peer_vehicles.clear();
            g_peer_bot_modes.clear();
            g_bot_tx_last_ms.clear();
            g_sticky_peers.clear();
            g_local_vehicle_sent_in_room = false;
            g_bot_authority.store(false, std::memory_order_relaxed);
        }
        std::lock_guard<std::mutex> lock(g_mu);
        CallConnectLocked();
    } else if (room_changed_only) {
        LogNet("INFO", "CONFIG", "Room Name changed to '%s'", room_name.empty() ? "(public)" : room_name.c_str());
        std::lock_guard<std::mutex> clock(g_cruise_mu);
        g_in_cruise_room = false;
        g_joined_city_id = 0xFFFFFFFFu;
        g_joined_room_tag.clear();
        g_peers.clear();
        g_peer_names.clear();
        g_peer_user_ids.clear();
        g_peer_vehicles.clear();
        g_peer_bot_modes.clear();
        g_bot_tx_last_ms.clear();
        g_sticky_peers.clear();
        g_local_vehicle_sent_in_room = false;
        g_bot_authority.store(false, std::memory_order_relaxed);
    } else if (need_disconnect) {
        LogNet("INFO", "CONFIG", "Online Mode DISABLED | disconnecting cleanly");
        g_online_enabled.store(false, std::memory_order_release);
        {
            std::lock_guard<std::mutex> clock(g_cruise_mu);
            g_in_cruise_room = false;
            g_joined_city_id = 0xFFFFFFFFu;
            g_joined_room_tag.clear();
            g_peers.clear();
            g_peer_names.clear();
            g_peer_user_ids.clear();
            g_peer_vehicles.clear();
            g_peer_bot_modes.clear();
            g_bot_tx_last_ms.clear();
            g_sticky_peers.clear();
            g_local_vehicle_sent_in_room = false;
            g_bot_authority.store(false, std::memory_order_relaxed);
        }
        CallDisconnect();
    }
}

void ReconnectNow() {
    std::lock_guard<std::mutex> lock(g_mu);
    if (!g_last_enabled) return;
    LogNet("INFO", "CONFIG", "Manual reconnect requested | url='%s' | username='%s' | room='%s'",
           g_last_url.c_str(), g_last_user.c_str(), g_last_room.empty() ? "(public)" : g_last_room.c_str());
    g_status_text = "Connecting...";
    g_state.store(static_cast<int>(State::Connecting), std::memory_order_relaxed);
    g_status_changed.store(true, std::memory_order_release);
    CallConnectLocked();
}

void SendText(const std::string& msg) {
    if (!IsConnected()) return;
    LogNet("TX", "WS_TEXT", ">> %s", msg.c_str());
    WithActivity("onlineSendText", "(Ljava/lang/String;)V",
                 [&](JNIEnv* env, jobject a, jmethodID m) {
                     jstring jmsg = env->NewStringUTF(msg.c_str());
                     env->CallVoidMethod(a, m, jmsg);
                     env->DeleteLocalRef(jmsg);
                 });
}

void SendBinary(const uint8_t* data, size_t len) {
    if (!IsConnected() || !data || len == 0) return;
    WithActivity("onlineSendBinary", "([B)V",
                 [&](JNIEnv* env, jobject a, jmethodID m) {
                     jbyteArray arr = env->NewByteArray(static_cast<jsize>(len));
                     if (!arr) return;
                     env->SetByteArrayRegion(arr, 0, static_cast<jsize>(len),
                                             reinterpret_cast<const jbyte*>(data));
                     env->CallVoidMethod(a, m, arr);
                     env->DeleteLocalRef(arr);
                 });
}

void JoinCity(const std::string& city) {
    std::string room;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        room = g_last_room;
    }
    if (room.empty()) {
        SendText("JOIN_CITY " + city);
    } else {
        SendText("JOIN_CITY " + city + " " + room);
    }
}

void LeaveCity() {
    SendText("LEAVE");
}

void RequestCityStats() {
    SendText("CITY_STATS");
}

void SetCameraMatrices(const float view[16], const float proj[16]) {
    if (!g_online_enabled.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lock(g_cam_mu);
    std::memcpy(g_view, view, sizeof(g_view));
    std::memcpy(g_proj, proj, sizeof(g_proj));
    g_cam_valid = true;
}

bool GetCameraEye(float out[3]) {
    if (!out || !g_online_enabled.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lock(g_cam_mu);
    if (!g_cam_valid) return false;
    // Rigid row-vector D3D view matrix: v_view = v_world * R + t => eye = -t * R^T.
    const float tx = g_view[12];
    const float ty = g_view[13];
    const float tz = g_view[14];
    out[0] = -(tx * g_view[0] + ty * g_view[1] + tz * g_view[2]);
    out[1] = -(tx * g_view[4] + ty * g_view[5] + tz * g_view[6]);
    out[2] = -(tx * g_view[8] + ty * g_view[9] + tz * g_view[10]);
    return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
}

void SetPeerRenderState(uint32_t player_id, bool has_pos, float wx, float wy, float wz, bool occluded) {
    if (player_id == 0u || !g_online_enabled.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lock(g_cruise_mu);
    auto it = g_peers.find(player_id);
    if (it != g_peers.end()) {
        it->second.has_render_pos = has_pos && std::isfinite(wx) && std::isfinite(wy) && std::isfinite(wz);
        if (it->second.has_render_pos) {
            it->second.render_x = wx;
            it->second.render_y = wy;
            it->second.render_z = wz;
        }
        it->second.occluded = occluded;
    }
}

bool IsBotAuthority() {
    return g_bot_authority.load(std::memory_order_relaxed);
}

void SendBotState(uint32_t bot_pid, uint32_t city_id, const float mat34[12], float speed_mps) {
    if (bot_pid == 0u || !mat34 || !g_online_enabled.load(std::memory_order_relaxed) || !IsConnected()) {
        return;
    }
    const uint64_t now_ms = SteadyNowMs();
    {
        std::lock_guard<std::mutex> lock(g_cruise_mu);
        uint64_t& last_ms = g_bot_tx_last_ms[bot_pid];
        if (now_ms < last_ms + kSendIntervalMs) return;
        last_ms = now_ms;
    }
    uint8_t pkt[kVehiclePacketV1Bytes]{};
    std::memcpy(pkt, kBotPacketMagic, 4);
    WriteU32LE(pkt + 4, bot_pid);
    WriteU32LE(pkt + 8, city_id);
    for (int i = 0; i < 12; ++i) {
        if (!std::isfinite(mat34[i])) return;
        WriteF32LE(pkt + 12 + i * 4, mat34[i]);
    }
    WriteF32LE(pkt + 60, std::isfinite(speed_mps) ? speed_mps : 0.0f);
    SendBinary(pkt, kVehiclePacketV1Bytes);
}

void SetPlayerRenderLimit(uint32_t limit) {
    g_player_render_limit.store(std::clamp<uint32_t>(limit, 2u, 32u), std::memory_order_relaxed);
}

void SetLocalVehicleInfo(const VehicleAppearance& info) {
    const std::string clean_model = SanitizeModelToken(info.model);
    if (clean_model.empty()) return;
    const std::string clean_custom = SanitizeCustomB64Token(info.custom_b64);

    std::string veh_cmd;
    {
        std::lock_guard<std::mutex> lock(g_cruise_mu);
        const bool changed = (g_local_vehicle.model != clean_model ||
                              g_local_vehicle.paint_finish != info.paint_finish ||
                              g_local_vehicle.paint_color != info.paint_color ||
                              g_local_vehicle.rim_id != info.rim_id ||
                              g_local_vehicle.custom_b64 != clean_custom);
        g_local_vehicle.model = clean_model;
        g_local_vehicle.paint_finish = info.paint_finish;
        g_local_vehicle.paint_color = info.paint_color;
        g_local_vehicle.rim_id = info.rim_id;
        g_local_vehicle.custom_b64 = clean_custom;
        if ((changed || !g_local_vehicle_sent_in_room) && g_online_enabled.load(std::memory_order_relaxed) && IsConnected()) {
            veh_cmd = FormatVehInfoCommand(g_local_vehicle);
            if (g_in_cruise_room) g_local_vehicle_sent_in_room = true;
        }
    }
    if (!veh_cmd.empty()) {
        SendText(veh_cmd);
    }
}

void PrefetchRoomVehicleManifest(uint32_t city_id, uint32_t wait_ms) {
    if (!g_online_enabled.load(std::memory_order_relaxed) || !IsConnected()) return;
    std::string room;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        room = g_last_room;
    }
    const std::string city_name = CityNameForId(city_id);
    uint64_t expected_gen = 0u;
    {
        std::lock_guard<std::mutex> plock(g_premanifest_mu);
        expected_gen = ++g_premanifest_gen;
        g_premanifest_done = false;
    }
    {
        std::lock_guard<std::mutex> clock(g_cruise_mu);
        g_premanifest_vehicles.clear();
    }
    const std::string cmd = room.empty()
                                ? ("ROOM_MODELS " + city_name)
                                : ("ROOM_MODELS " + city_name + " " + room);
    SendText(cmd);

    if (wait_ms > 0u) {
        std::unique_lock<std::mutex> plock(g_premanifest_mu);
        g_premanifest_cv.wait_for(plock, std::chrono::milliseconds(wait_ms), [&] {
            return g_premanifest_done && g_premanifest_gen == expected_gen;
        });
    }
}

void CollectKnownPeerVehicles(std::vector<VehicleAppearance>& out) {
    out.clear();
    if (!g_online_enabled.load(std::memory_order_relaxed) || !IsConnected()) return;
    std::unordered_set<uint32_t> active_race_members;
    if (g_online_race_session_active.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> rlock(g_race_room_mu);
        active_race_members = g_online_race_member_ids;
    }
    const uint32_t my_id = PlayerId();
    std::lock_guard<std::mutex> lock(g_cruise_mu);
    out.reserve(g_peer_vehicles.size() + g_premanifest_vehicles.size());
    std::unordered_set<uint32_t> emitted_pids;
    // When launching an online race, prioritize actual joined race participants FIRST so their exact
    // car models, customizations, and display nicknames are preloaded into the race grid slots.
    auto make_peer_veh = [&](uint32_t pid, const VehicleAppearance& src) -> VehicleAppearance {
        VehicleAppearance v = src;
        auto nit = g_peer_names.find(pid);
        if (nit != g_peer_names.end() && !nit->second.empty()) {
            v.nickname = nit->second;
        } else {
            v.nickname = "Player " + std::to_string(pid);
        }
        return v;
    };
    if (!active_race_members.empty()) {
        for (const auto& [pid, veh] : g_peer_vehicles) {
            if (pid == my_id || veh.model.empty()) continue;
            if (active_race_members.find(pid) == active_race_members.end()) continue;
            auto bit = g_peer_bot_modes.find(pid);
            if (bit != g_peer_bot_modes.end() && bit->second >= 0) continue;
            emitted_pids.insert(pid);
            out.push_back(make_peer_veh(pid, veh));
        }
    }
    for (const auto& [pid, veh] : g_peer_vehicles) {
        if (pid == my_id || veh.model.empty()) continue;
        if (emitted_pids.find(pid) != emitted_pids.end()) continue;
        // Prioritize real human peers (skip known server bots if any)
        auto bit = g_peer_bot_modes.find(pid);
        if (bit != g_peer_bot_modes.end() && bit->second >= 0) continue;
        emitted_pids.insert(pid);
        out.push_back(make_peer_veh(pid, veh));
    }
    for (const auto& [pid, veh] : g_premanifest_vehicles) {
        if (pid == my_id || veh.model.empty()) continue;
        if (emitted_pids.find(pid) != emitted_pids.end()) continue;
        emitted_pids.insert(pid);
        out.push_back(make_peer_veh(pid, veh));
    }
}

void TickCruise(bool in_career_cruise, uint32_t city_id, bool has_car,
                const float mat34[12], float yaw, float speed_mps,
                const LocalVehicleKinematics& kin) {
    if (!g_online_enabled.load(std::memory_order_relaxed)) return;

    const bool connected = IsConnected();
    const uint32_t my_id = PlayerId();
    const uint64_t now_ms = SteadyNowMs();
    std::string cur_room;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        cur_room = g_last_room;
    }

    const float px = has_car ? mat34[9] : 0.0f;
    const float py = has_car ? mat34[10] : 0.0f;
    const float pz = has_car ? mat34[11] : 0.0f;

    bool do_join = false;
    bool do_leave = false;
    std::string join_city_name;
    std::string send_veh_cmd;
    bool do_send_pkt = false;
    uint8_t pkt[kCompactPoseBytes]{};
    bool do_summary = false;
    uint64_t s_tx_p = 0, s_tx_b = 0, s_rx_p = 0, s_rx_b = 0;
    size_t s_peer_cnt = 0;

    const bool in_race_session = g_online_race_session_active.load(std::memory_order_acquire);
    const uint64_t peer_stale_ms = in_race_session ? 30000ull : kPeerStaleTimeoutMs;

    {
        std::lock_guard<std::mutex> lock(g_cruise_mu);
        g_local_valid = has_car;
        if (has_car) {
            g_local_x = px;
            g_local_y = py;
            g_local_z = pz;
            g_local_yaw = yaw;
        }

        // Prune stale remote peers (extended grace while loading into an active multiplayer race)
        for (auto it = g_peers.begin(); it != g_peers.end();) {
            if (now_ms > it->second.last_rx_ms + peer_stale_ms) {
                LogNet("WARN", "CRUISE", "Peer #%u timed out (>%llums without state packet), removed",
                       it->first, static_cast<unsigned long long>(peer_stale_ms));
                it = g_peers.erase(it);
            } else {
                ++it;
            }
        }

        if (!connected || my_id == 0u) {
            if (g_in_cruise_room) {
                g_in_cruise_room = false;
                g_joined_city_id = 0xFFFFFFFFu;
                g_joined_room_tag.clear();
                g_peers.clear();
                g_peer_names.clear();
                g_peer_user_ids.clear();
                g_peer_vehicles.clear();
                g_peer_bot_modes.clear();
                g_bot_tx_last_ms.clear();
                g_local_vehicle_sent_in_room = false;
                g_bot_authority.store(false, std::memory_order_relaxed);
            }
            return;
        }

        if (in_career_cruise && has_car) {
            if (!g_in_cruise_room || g_joined_city_id != city_id || g_joined_room_tag != cur_room) {
                g_in_cruise_room = true;
                g_joined_city_id = city_id;
                g_joined_room_tag = cur_room;
                g_peers.clear();
                g_peer_names.clear();
                g_peer_user_ids.clear();
                g_peer_vehicles.clear();
                g_peer_bot_modes.clear();
                g_bot_tx_last_ms.clear();
                g_local_vehicle_sent_in_room = false;
                g_bot_authority.store(false, std::memory_order_relaxed);
                do_join = true;
                join_city_name = CityNameForId(city_id);
                if (!g_local_vehicle.model.empty()) {
                    send_veh_cmd = FormatVehInfoCommand(g_local_vehicle);
                    g_local_vehicle_sent_in_room = true;
                }
            }

            if (now_ms >= g_last_tx_ms + kSendIntervalMs) {
                g_last_tx_ms = now_ms;
                // Pack into compact 48-byte `MC3Q` frame (quaternion + pos + quantized vel + flags + seq):
                // ~45% smaller than legacy 88-byte `MC3D` v2 and safe for direct UDP side-channel delivery.
                float q[4]{0.0f, 0.0f, 0.0f, 1.0f};
                Mat34ToQuat(mat34, q);
                const float safe_steer = std::isfinite(kin.steer) ? std::clamp(kin.steer, -1.0f, 1.0f) : 0.0f;
                const int8_t steer_i8 = static_cast<int8_t>(std::lround(safe_steer * 127.0f));
                const uint32_t seq = ++g_pose_tx_seq;
                std::memcpy(pkt, kCompactPoseMagic, 4);
                WriteU32LE(pkt + 4, my_id);
                pkt[8] = static_cast<uint8_t>(city_id & 0xFFu);
                pkt[9] = static_cast<uint8_t>(steer_i8);
                WriteI16LE(pkt + 10, QuantizeI16(std::clamp(speed_mps, -160.0f, 160.0f), 100.0f));
                WriteF32LE(pkt + 12, mat34[9]);
                WriteF32LE(pkt + 16, mat34[10]);
                WriteF32LE(pkt + 20, mat34[11]);
                WriteI16LE(pkt + 24, QuantizeI16(q[0], 32767.0f));
                WriteI16LE(pkt + 26, QuantizeI16(q[1], 32767.0f));
                WriteI16LE(pkt + 28, QuantizeI16(q[2], 32767.0f));
                WriteI16LE(pkt + 30, QuantizeI16(q[3], 32767.0f));
                WriteI16LE(pkt + 32, QuantizeI16(std::clamp(kin.vel[0], -160.0f, 160.0f), 100.0f));
                WriteI16LE(pkt + 34, QuantizeI16(std::clamp(kin.vel[1], -160.0f, 160.0f), 100.0f));
                WriteI16LE(pkt + 36, QuantizeI16(std::clamp(kin.vel[2], -160.0f, 160.0f), 100.0f));
                WriteI16LE(pkt + 38, QuantizeI16(std::clamp(kin.yaw_rate, -10.0f, 10.0f), 1000.0f));
                WriteU32LE(pkt + 40, kin.visual_flags);
                WriteU32LE(pkt + 44, seq);
                do_send_pkt = true;
                ++g_tx_packets;
                g_tx_bytes += kCompactPoseBytes;
            }

            if (now_ms >= g_last_summary_ms + kTelemetrySummaryMs) {
                g_last_summary_ms = now_ms;
                do_summary = true;
                s_tx_p = g_tx_packets;
                s_tx_b = g_tx_bytes;
                s_rx_p = g_rx_packets;
                s_rx_b = g_rx_bytes;
                s_peer_cnt = g_peers.size();
            }
        } else if (g_in_cruise_room && !in_race_session) {
            g_in_cruise_room = false;
            g_joined_city_id = 0xFFFFFFFFu;
            g_joined_room_tag.clear();
            g_peers.clear();
            g_peer_names.clear();
            g_peer_user_ids.clear();
            g_peer_vehicles.clear();
            g_peer_bot_modes.clear();
            g_bot_tx_last_ms.clear();
            g_sticky_peers.clear();
            g_local_vehicle_sent_in_room = false;
            g_bot_authority.store(false, std::memory_order_relaxed);
            do_leave = true;
        }
    }

    if (do_join) {
        ClearAllRaceLobbiesState(false);
        LogNet("INFO", "CRUISE",
               "Entered Career Cruise in %s (city_id=%u, room='%s') | my_id=%u | pos=(%.1f, %.1f, %.1f)",
               join_city_name.c_str(), city_id, cur_room.empty() ? "public" : cur_room.c_str(),
               my_id, px, py, pz);
        JoinCity(join_city_name);
        if (!send_veh_cmd.empty()) {
            SendText(send_veh_cmd);
        }
    } else if (do_leave) {
        ClearAllRaceLobbiesState(true);
        LogNet("INFO", "CRUISE", "Left Career Cruise -> sending LEAVE");
        LeaveCity();
    }

    if (do_send_pkt) {
        SendBinary(pkt, kCompactPoseBytes);
    }

    // Broadcast race room heartbeat (fallback lobby sync + host Arcade Mode + room meta + member Zone flag)
    // every 2s so newly arriving players see the green circle, green smoke, and "Arcade Mode" banner immediately.
    if (in_career_cruise) {
        std::string sync_cmd;
        std::string arcade_cmd;
        std::string meta_cmd;
        std::string spec_cmd;
        std::string traffic_cmd;
        const bool fallback_mode = g_use_state_race_fallback.load(std::memory_order_relaxed);
        const bool local_arcade = g_local_arcade_cheat.load(std::memory_order_relaxed);
        const bool local_zone = g_local_zone_special.load(std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> rlock(g_race_room_mu);
            if (g_local_race_lobby_id != 0u) {
                auto it = g_race_lobbies.find(g_local_race_lobby_id);
                if (it != g_race_lobbies.end() && !it->second.members.empty()) {
                    const bool am_host = (it->second.host_id == my_id);
                    if (am_host) {
                        it->second.arcade_mode = local_arcade;
                        if (fallback_mode && now_ms >= g_last_fallback_sync_ms + 2000ull) {
                            g_last_fallback_sync_ms = now_ms;
                            sync_cmd = "STATE RL_SYNC " + std::to_string(it->second.race_id) + " " +
                                       std::to_string(it->second.host_id) + " " +
                                       FormatLobbyMembersCsv(it->second.members);
                        }
                    }
                    if (now_ms >= g_last_arcade_sync_ms + 2000ull) {
                        g_last_arcade_sync_ms = now_ms;
                        if (am_host) {
                            if (local_arcade) {
                                arcade_cmd = "STATE RL_ARCADE " + std::to_string(it->second.race_id) + " 1";
                            }
                            if (it->second.city >= 0 && it->second.loc_idx >= 0) {
                                meta_cmd = "STATE RL_META " + std::to_string(it->second.race_id) + " " +
                                           std::to_string(int(it->second.city)) + " " +
                                           std::to_string(int(it->second.loc_idx));
                            }
                        }
                        spec_cmd = "STATE RL_SPEC " + std::to_string(it->second.race_id) + (local_zone ? " 1" : " 0");
                    }
                }
            }
            if (cur_room == "PublicCheat" && IsBotAuthority() && now_ms >= g_last_traffic_sync_ms + 2000ull) {
                g_last_traffic_sync_ms = now_ms;
                const bool nt = g_local_no_traffic.load(std::memory_order_relaxed);
                traffic_cmd = std::string("STATE ROOM_TRAFFIC ") + (nt ? "1" : "0");
            }
        }
        if (!sync_cmd.empty()) SendText(sync_cmd);
        if (!meta_cmd.empty()) SendText(meta_cmd);
        if (!arcade_cmd.empty()) SendText(arcade_cmd);
        if (!spec_cmd.empty()) SendText(spec_cmd);
        if (!traffic_cmd.empty()) SendText(traffic_cmd);
    }

    if (do_summary) {
        LogNet("STAT", "CRUISE",
               "city=%s(%u) room='%s' id=%u online=%u peers=%zu | local=(%.1f,%.1f,%.1f yaw=%.2f spd=%.1f) | tx=%llu pkts (%llu B) | rx=%llu pkts (%llu B)",
               CityNameForId(city_id), city_id, cur_room.empty() ? "public" : cur_room.c_str(),
               my_id, OnlineCount(), s_peer_cnt, px, py, pz, yaw, speed_mps,
               static_cast<unsigned long long>(s_tx_p), static_cast<unsigned long long>(s_tx_b),
               static_cast<unsigned long long>(s_rx_p), static_cast<unsigned long long>(s_rx_b));
    }
}

void NotifyMainMenuEntered(const std::string& server_url, const std::string& username) {
    if (g_diag_upload_requested.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    const std::string url = server_url.empty() ? "server-mc3dr.mininxd.tech" : server_url;
    const std::string user = username.empty() ? "Player" : username;
    const std::string uid = EnsureLocalUserId();
    WithActivity("onlineUploadDiagnostics", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V",
                 [&](JNIEnv* env, jobject a, jmethodID m) {
                     jstring jurl = env->NewStringUTF(url.c_str());
                     jstring juser = env->NewStringUTF(user.c_str());
                     jstring juid = env->NewStringUTF(uid.c_str());
                     env->CallVoidMethod(a, m, jurl, juser, juid);
                     env->DeleteLocalRef(jurl);
                     env->DeleteLocalRef(juser);
                     env->DeleteLocalRef(juid);
                 });
}

void CollectRemoteVehicles(std::vector<RemoteVehicleState>& out) {
    out.clear();
    if (!g_online_enabled.load(std::memory_order_relaxed) || !IsConnected()) return;
    const uint64_t now_ms = SteadyNowMs();
    const uint32_t max_peers = std::clamp<uint32_t>(g_player_render_limit.load(std::memory_order_relaxed), 2u, 32u);
    const bool bot_auth = g_bot_authority.load(std::memory_order_relaxed);

    struct RankedPeer {
        float dist_sq = 0.0f;
        bool is_human = false;
        bool is_sticky = false;
        RemoteVehicleState st;
    };
    std::vector<RankedPeer> ranked;
    {
        std::lock_guard<std::mutex> lock(g_cruise_mu);
        if (!g_in_cruise_room || g_peers.empty()) {
            g_sticky_peers.clear();
            return;
        }
        ranked.reserve(g_peers.size());
        for (const auto& [pid, peer] : g_peers) {
            if (peer.city_id == g_joined_city_id && now_ms <= peer.last_rx_ms + kPeerStaleTimeoutMs) {
                RemoteVehicleState st{};
                st.player_id = peer.player_id;
                st.city_id = peer.city_id;
                std::memcpy(st.mat34, peer.mat34, sizeof(st.mat34));
                st.speed_mps = peer.speed_mps;
                std::memcpy(st.vel, peer.vel, sizeof(st.vel));
                st.yaw_rate = peer.yaw_rate;
                st.steer = peer.steer;
                st.visual_flags = peer.visual_flags;
                st.rx_age_ms = (now_ms >= peer.last_rx_ms)
                                   ? static_cast<uint32_t>(std::min<uint64_t>(now_ms - peer.last_rx_ms, kPeerStaleTimeoutMs))
                                   : 0u;
                st.has_v2_kinematics = peer.has_v2_kinematics;
                auto vit = g_peer_vehicles.find(pid);
                if (vit != g_peer_vehicles.end()) {
                    st.vehicle = vit->second;
                }
                auto nit = g_peer_names.find(pid);
                if (nit != g_peer_names.end() && !nit->second.empty()) {
                    st.nickname = nit->second;
                } else {
                    st.nickname = "Player " + std::to_string(pid);
                }
                auto uit = g_peer_user_ids.find(pid);
                if (uit != g_peer_user_ids.end()) {
                    st.user_id = uit->second;
                }
                auto bit = g_peer_bot_modes.find(pid);
                if (bit != g_peer_bot_modes.end()) {
                    st.bot_mode = bit->second;
                } else if (st.nickname.rfind("AI_", 0) == 0) {
                    st.bot_mode = (std::fabs(peer.speed_mps) > 0.5f) ? 1 : 0;
                } else {
                    st.bot_mode = -1;
                }
                float dist_sq = 0.0f;
                if (g_local_valid) {
                    const float px = peer.has_render_pos ? peer.render_x : peer.mat34[9];
                    const float py = peer.has_render_pos ? peer.render_y : peer.mat34[10];
                    const float pz = peer.has_render_pos ? peer.render_z : peer.mat34[11];
                    const float dx = px - g_local_x;
                    const float dy = py - g_local_y;
                    const float dz = pz - g_local_z;
                    dist_sq = dx * dx + dy * dy + dz * dz;
                }
                const bool is_human = (st.bot_mode < 0);
                const bool is_sticky = (g_sticky_peers.find(pid) != g_sticky_peers.end());
                ranked.push_back(RankedPeer{dist_sq, is_human, is_sticky, std::move(st)});
            }
        }

        if (ranked.size() > max_peers) {
            // Sticky anti-thrash selection:
            // 1. Real human players always take priority over AI bots.
            // 2. Currently-sticky peers stay pinned so cars, radar arrows, and playernames NEVER flicker 15x/sec!
            // 3. For host-authority bots, never evict a pinned bot for another bot while it remains active;
            //    for non-host peers, require strong distance hysteresis (>220m closer & >300m away) and >=3s cooldown.
            const bool allow_swap = (now_ms >= g_last_sticky_swap_ms + 3000ull);
            std::sort(ranked.begin(), ranked.end(), [&](const RankedPeer& a, const RankedPeer& b) {
                if (a.is_human != b.is_human) return a.is_human > b.is_human;
                if (a.is_sticky != b.is_sticky) {
                    if (bot_auth && !a.is_human && !b.is_human) {
                        return a.is_sticky > b.is_sticky;
                    }
                    if (!allow_swap) {
                        return a.is_sticky > b.is_sticky;
                    }
                    const RankedPeer& st = a.is_sticky ? a : b;
                    const RankedPeer& nw = a.is_sticky ? b : a;
                    const float d_st = std::sqrt(std::max(st.dist_sq, 0.0f));
                    const float d_nw = std::sqrt(std::max(nw.dist_sq, 0.0f));
                    const bool evict = (d_st > 300.0f && d_nw + 220.0f < d_st);
                    return a.is_sticky ? !evict : evict;
                }
                if (a.dist_sq != b.dist_sq) return a.dist_sq < b.dist_sq;
                return a.st.player_id < b.st.player_id;
            });
            ranked.resize(max_peers);

            bool changed = false;
            std::unordered_set<uint32_t> next_sticky;
            next_sticky.reserve(ranked.size());
            for (const auto& rp : ranked) {
                if (g_sticky_peers.find(rp.st.player_id) == g_sticky_peers.end()) {
                    changed = true;
                }
                next_sticky.insert(rp.st.player_id);
            }
            if (changed) {
                g_last_sticky_swap_ms = now_ms;
            }
            g_sticky_peers = std::move(next_sticky);
        } else {
            g_sticky_peers.clear();
            for (const auto& rp : ranked) {
                g_sticky_peers.insert(rp.st.player_id);
            }
        }
    }

    out.reserve(ranked.size());
    for (auto& rp : ranked) {
        out.push_back(std::move(rp.st));
    }
}

void CollectRemoteArrows(float screen_w, float screen_h, std::vector<RemoteArrow>& out) {
    out.clear();
    if (!g_online_enabled.load(std::memory_order_relaxed) || !IsConnected()) return;
    if (screen_w < 16.0f || screen_h < 16.0f) return;

    float view[16], proj[16];
    {
        std::lock_guard<std::mutex> lock(g_cam_mu);
        if (!g_cam_valid) return;
        std::memcpy(view, g_view, sizeof(view));
        std::memcpy(proj, g_proj, sizeof(proj));
    }

    constexpr float kMaxArrowDistM = 120.0f;
    constexpr float kMaxArrowDistSq = kMaxArrowDistM * kMaxArrowDistM;

    const uint64_t now_ms = SteadyNowMs();
    struct ArrowCandidate {
        RemotePeer peer;
        float dist_m = 0.0f;
        std::string nickname;
    };
    std::vector<ArrowCandidate> snap;
    uint32_t cur_city = 0xFFFFFFFFu;
    float lx = 0.0f, ly = 0.0f, lz = 0.0f;
    bool have_local = false;
    {
        std::lock_guard<std::mutex> lock(g_cruise_mu);
        if (!g_in_cruise_room || g_peers.empty()) return;
        cur_city = g_joined_city_id;
        lx = g_local_x;
        ly = g_local_y;
        lz = g_local_z;
        have_local = g_local_valid;
        snap.reserve(g_peers.size());
        for (const auto& [pid, peer] : g_peers) {
            if (peer.city_id != cur_city || now_ms > peer.last_rx_ms + kPeerStaleTimeoutMs) continue;
            // Early occlusion culling: skip building-blocked markers before any matrix projection.
            if (peer.occluded) continue;

            float dist_m = 30.0f;
            const float px = peer.has_render_pos ? peer.render_x : peer.mat34[9];
            const float py = peer.has_render_pos ? peer.render_y : peer.mat34[10];
            const float pz = peer.has_render_pos ? peer.render_z : peer.mat34[11];
            if (have_local) {
                const float dx = px - lx;
                const float dy = py - ly;
                const float dz = pz - lz;
                const float dist_sq = dx * dx + dy * dy + dz * dz;
                // Early distance culling: don't render arrows very far away.
                if (dist_sq > kMaxArrowDistSq) continue;
                dist_m = std::sqrt(dist_sq);
            }

            std::string nick;
            auto nit = g_peer_names.find(pid);
            if (nit != g_peer_names.end() && !nit->second.empty()) {
                nick = nit->second;
            } else {
                nick = "Player " + std::to_string(pid);
            }
            // Append first 4 digits of persistent 8-digit userId (e.g. "Mininxd #1234") so duplicate names stay distinct!
            auto uit = g_peer_user_ids.find(pid);
            if (uit != g_peer_user_ids.end() && uit->second.size() >= 4u) {
                nick += " #";
                nick.append(uit->second, 0u, 4u);
            }
            snap.push_back(ArrowCandidate{peer, dist_m, std::move(nick)});
        }
    }

    const uint32_t max_peers = std::clamp<uint32_t>(g_player_render_limit.load(std::memory_order_relaxed), 2u, 32u);
    if (snap.size() > max_peers) {
        std::sort(snap.begin(), snap.end(), [](const ArrowCandidate& a, const ArrowCandidate& b) {
            if (a.dist_m != b.dist_m) return a.dist_m < b.dist_m;
            return a.peer.player_id < b.peer.player_id;
        });
        snap.resize(max_peers);
    }

    const float scale = std::clamp(screen_h / 1080.0f, 0.55f, 1.5f);
    for (auto& cand : snap) {
        const auto& peer = cand.peer;
        float px = peer.has_render_pos ? peer.render_x : peer.mat34[9];
        float py = peer.has_render_pos ? peer.render_y : peer.mat34[10];
        float pz = peer.has_render_pos ? peer.render_z : peer.mat34[11];
        if (!peer.has_render_pos && now_ms >= peer.last_rx_ms) {
            const float lead_s = std::clamp(static_cast<float>(now_ms - peer.last_rx_ms) * 0.001f, 0.0f, 0.22f);
            px += peer.vel[0] * lead_s;
            py += peer.vel[1] * lead_s;
            pz += peer.vel[2] * lead_s;
        }
        // Anchor slightly above the car roof so the downward yellow arrow sits cleanly over the vehicle.
        const float world_pos[4] = {px, py + 1.45f, pz, 1.0f};
        float view_pos[4], clip[4];
        MulVec4Mat4(world_pos, view, view_pos);
        MulVec4Mat4(view_pos, proj, clip);
        if (!std::isfinite(clip[3]) || clip[3] <= 0.15f) continue;

        const float nx = clip[0] / clip[3];
        const float ny = clip[1] / clip[3];
        if (!std::isfinite(nx) || !std::isfinite(ny)) continue;
        if (nx < -1.02f || nx > 1.02f || ny < -1.02f || ny > 1.02f) continue;

        const float sx = (nx * 0.5f + 0.5f) * screen_w;
        const float sy = (0.5f - ny * 0.5f) * screen_h;

        const float t = std::clamp(1.0f - (cand.dist_m - 8.0f) / (kMaxArrowDistM - 8.0f), 0.0f, 1.0f);
        const float size_px = (12.0f + 10.0f * t) * scale;

        out.push_back(RemoteArrow{peer.player_id, sx, sy, size_px, cand.dist_m, std::move(cand.nickname)});
    }
}

bool IsConnected() {
    return g_state.load(std::memory_order_relaxed) == static_cast<int>(State::Connected);
}

State CurrentState() {
    return static_cast<State>(g_state.load(std::memory_order_relaxed));
}

uint32_t PlayerId() {
    return g_player_id.load(std::memory_order_relaxed);
}

std::string LocalUserId() {
    return EnsureLocalUserId();
}

uint32_t OnlineCount() {
    return g_online_count.load(std::memory_order_relaxed);
}

CityStats CurrentCityStats() {
    std::lock_guard<std::mutex> lock(g_mu);
    CityStats s = g_city_stats;
    if (s.total == 0u) s.total = g_online_count.load(std::memory_order_relaxed);
    return s;
}

std::string StatusText() {
    std::lock_guard<std::mutex> lock(g_mu);
    return g_status_text;
}

std::string MainMenuStatusText() {
    const State st = CurrentState();
    if (st == State::Connected) {
        const uint32_t n = std::max<uint32_t>(1u, OnlineCount());
        char buf[64];
        std::snprintf(buf, sizeof(buf), "Online: %u %s", n, n == 1u ? "Player" : "Players");
        return buf;
    }
    if (st == State::Connecting) return "Online: Connecting...";
    if (st == State::Error) return "Online: Reconnecting...";
    return "Online: Offline";
}

bool ConsumeStatusChanged() {
    return g_status_changed.exchange(false, std::memory_order_acq_rel);
}

void SetServerStatusScreenOpen(bool open) {
    g_server_status_screen_open.store(open, std::memory_order_release);
}

bool IsServerStatusScreenOpen() {
    return g_server_status_screen_open.load(std::memory_order_acquire);
}

void CopyLocalUserIdToClipboard() {
    const std::string uid = LocalUserId();
    if (uid.empty()) return;
    g_last_uid_copy_ms.store(SteadyNowMs(), std::memory_order_release);
    WithActivity("copyToClipboard", "(Ljava/lang/String;Ljava/lang/String;)V",
                 [&](JNIEnv* env, jobject act, jmethodID m) {
                     jstring jlabel = env->NewStringUTF("MC3DR User ID");
                     jstring jtext = env->NewStringUTF(uid.c_str());
                     env->CallVoidMethod(act, m, jlabel, jtext);
                     env->DeleteLocalRef(jlabel);
                     env->DeleteLocalRef(jtext);
                 });
    LOGI("[ONLINE] Copied User ID %s to clipboard", uid.c_str());
}

bool WasUserIdRecentlyCopied(uint64_t window_ms) {
    const uint64_t t = g_last_uid_copy_ms.load(std::memory_order_acquire);
    if (t == 0ull) return false;
    const uint64_t now = SteadyNowMs();
    return now >= t && (now - t) <= window_ms;
}

void SetLocalArcadeMode(bool enabled) {
    const bool prev = g_local_arcade_cheat.exchange(enabled, std::memory_order_relaxed);
    if (prev == enabled) return;
    std::string arcade_cmd;
    const uint32_t my_id = PlayerId();
    if (my_id != 0u) {
        std::lock_guard<std::mutex> lock(g_race_room_mu);
        if (g_local_race_lobby_id != 0u) {
            auto it = g_race_lobbies.find(g_local_race_lobby_id);
            if (it != g_race_lobbies.end() && it->second.host_id == my_id) {
                it->second.arcade_mode = enabled;
                g_race_arcade_flags[it->second.race_id] = {my_id, enabled};
                arcade_cmd = "STATE RL_ARCADE " + std::to_string(it->second.race_id) + (enabled ? " 1" : " 0");
            }
        }
    }
    if (!arcade_cmd.empty() && IsConnected()) {
        SendText(arcade_cmd);
    }
}

void SetLocalZoneSpecial(bool has_zone_special) {
    const bool prev = g_local_zone_special.exchange(has_zone_special, std::memory_order_relaxed);
    if (prev == has_zone_special) return;
    std::string spec_cmd;
    {
        std::lock_guard<std::mutex> lock(g_race_room_mu);
        if (g_local_race_lobby_id != 0u) {
            spec_cmd = "STATE RL_SPEC " + std::to_string(g_local_race_lobby_id) + (has_zone_special ? " 1" : " 0");
        } else if (has_zone_special && g_online_race_session_active.load(std::memory_order_acquire)) {
            const uint16_t rid = g_online_race_session_id.load(std::memory_order_relaxed);
            g_online_race_session_disable_specials.store(true, std::memory_order_release);
            if (rid != 0u) {
                spec_cmd = "STATE RL_SPEC " + std::to_string(rid) + " 1";
            }
        }
    }
    if (!spec_cmd.empty() && IsConnected()) {
        SendText(spec_cmd);
    }
}

void ReportPeerVehicleZoneClass(uint32_t player_id, bool is_zone_class) {
    if (player_id == 0u) return;
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    g_peer_model_zone_flags[player_id] = is_zone_class;
    if (is_zone_class) {
        if (g_has_pending_race_launch) {
            for (uint32_t pid : g_pending_race_launch.member_ids) {
                if (pid == player_id) {
                    g_pending_race_launch.disable_all_specials = true;
                    break;
                }
            }
        }
        if (g_online_race_session_active.load(std::memory_order_acquire) &&
            g_online_race_member_ids.find(player_id) != g_online_race_member_ids.end()) {
            g_online_race_session_disable_specials.store(true, std::memory_order_release);
        }
    }
}

void SetLocalNoTraffic(bool enabled, bool in_public_cheat_room) {
    const bool prev = g_local_no_traffic.exchange(enabled, std::memory_order_relaxed);
    if (!in_public_cheat_room) {
        g_host_no_traffic_valid.store(false, std::memory_order_release);
        return;
    }
    if (prev != enabled && IsConnected() && IsBotAuthority()) {
        SendText(std::string("STATE ROOM_TRAFFIC ") + (enabled ? "1" : "0"));
    }
}

bool GetEffectiveOnlineNoTraffic(bool local_no_traffic, bool in_public_cheat_room) {
    if (!in_public_cheat_room || !g_online_enabled.load(std::memory_order_relaxed) || !IsConnected()) {
        return local_no_traffic;
    }
    if (IsBotAuthority()) {
        return local_no_traffic;
    }
    if (g_host_no_traffic_valid.load(std::memory_order_acquire)) {
        return g_host_no_traffic_val.load(std::memory_order_relaxed);
    }
    return local_no_traffic;
}

void RaceRoomJoinOrCreate(uint16_t race_id, bool local_arcade_mode,
                          int8_t city, int16_t loc_idx, bool local_zone_special) {
    g_local_arcade_cheat.store(local_arcade_mode, std::memory_order_relaxed);
    g_local_zone_special.store(local_zone_special, std::memory_order_relaxed);
    if (race_id == 0u || !g_online_enabled.load(std::memory_order_relaxed) || !IsConnected()) return;
    const uint32_t my_id = PlayerId();
    if (my_id == 0u) return;
    const std::string my_nick = LocalNicknameSafe();
    bool created_new = false;
    bool already_in = false;
    std::string fallback_cmd;
    {
        std::lock_guard<std::mutex> lock(g_race_room_mu);
        if (g_local_race_lobby_id != 0u && g_local_race_lobby_id != race_id) {
            auto old_it = g_race_lobbies.find(g_local_race_lobby_id);
            if (old_it != g_race_lobbies.end()) {
                auto& om = old_it->second.members;
                om.erase(std::remove_if(om.begin(), om.end(),
                                        [my_id](const RaceRoomMember& m) { return m.player_id == my_id; }),
                         om.end());
                if (om.empty()) {
                    g_race_lobbies.erase(old_it);
                } else if (old_it->second.host_id == my_id) {
                    old_it->second.host_id = om[0].player_id;
                }
            }
        }
        auto it = g_race_lobbies.find(race_id);
        if (it == g_race_lobbies.end() || it->second.members.empty()) {
            RaceLobbyEntry e{};
            e.race_id = race_id;
            e.host_id = my_id;
            e.members.push_back(RaceRoomMember{my_id, my_nick});
            e.updated_ms = SteadyNowMs();
            e.arcade_mode = local_arcade_mode;
            e.city = city;
            e.loc_idx = loc_idx;
            g_race_lobbies[race_id] = std::move(e);
            g_race_arcade_flags[race_id] = {my_id, local_arcade_mode};
            if (city >= 0 && loc_idx >= 0) {
                g_race_meta_cache[race_id] = {city, loc_idx};
            }
            created_new = true;
        } else {
            for (const auto& m : it->second.members) {
                if (m.player_id == my_id) {
                    already_in = true;
                    break;
                }
            }
            if (!already_in && it->second.members.size() < 8u) {
                it->second.members.push_back(RaceRoomMember{my_id, my_nick});
                it->second.updated_ms = SteadyNowMs();
            }
            if (city >= 0 && loc_idx >= 0 && it->second.loc_idx < 0) {
                it->second.city = city;
                it->second.loc_idx = loc_idx;
                g_race_meta_cache[race_id] = {city, loc_idx};
            }
        }
        g_local_race_lobby_id = race_id;
        if (g_use_state_race_fallback.load(std::memory_order_relaxed)) {
            fallback_cmd = "STATE RL_JOIN " + std::to_string(race_id) + " " + SanitizeWireNick(my_nick, my_id);
        }
    }
    if (!already_in) {
        PushLocalSystemChat(created_new ? "Race room created! Hold Flash to start."
                                        : "Joined race room! Waiting for host...");
    }
    if (!fallback_cmd.empty()) {
        SendText(fallback_cmd);
    } else if (city >= 0 && loc_idx >= 0) {
        SendText("RACE_JOIN " + std::to_string(race_id) + " " +
                 std::to_string(int(city)) + " " + std::to_string(int(loc_idx)));
    } else {
        SendText("RACE_JOIN " + std::to_string(race_id));
    }
    if (created_new && city >= 0 && loc_idx >= 0) {
        SendText("STATE RL_META " + std::to_string(race_id) + " " +
                 std::to_string(int(city)) + " " + std::to_string(int(loc_idx)));
    }
    if (created_new && local_arcade_mode) {
        SendText("STATE RL_ARCADE " + std::to_string(race_id) + " 1");
    }
    SendText("STATE RL_SPEC " + std::to_string(race_id) + (local_zone_special ? " 1" : " 0"));
    LogNet("INFO", "RACE_ROOM", "JoinOrCreate race_id=%u created=%d arcade=%d zone=%d city=%d loc=%d",
           unsigned(race_id), created_new ? 1 : 0, (created_new && local_arcade_mode) ? 1 : 0,
           local_zone_special ? 1 : 0, int(city), int(loc_idx));
}

void RaceRoomLeave(uint16_t race_id) {
    const uint32_t my_id = PlayerId();
    uint16_t target_id = race_id;
    bool had_local = false;
    {
        std::lock_guard<std::mutex> lock(g_race_room_mu);
        if (target_id == 0u) target_id = g_local_race_lobby_id;
        if (target_id == 0u) return;
        if (g_local_race_lobby_id == target_id) {
            g_local_race_lobby_id = 0u;
            had_local = true;
        }
        auto it = g_race_lobbies.find(target_id);
        if (it != g_race_lobbies.end()) {
            auto& members = it->second.members;
            members.erase(std::remove_if(members.begin(), members.end(),
                                         [my_id](const RaceRoomMember& m) { return m.player_id == my_id; }),
                          members.end());
            if (members.empty()) {
                g_race_lobbies.erase(it);
            } else if (it->second.host_id == my_id) {
                it->second.host_id = members[0].player_id;
            }
        }
    }
    if (had_local) {
        PushLocalSystemChat("Left race room.");
    }
    if (IsConnected()) {
        if (g_use_state_race_fallback.load(std::memory_order_relaxed)) {
            SendText("STATE RL_LEAVE " + std::to_string(target_id));
        } else {
            SendText("RACE_LEAVE " + std::to_string(target_id));
        }
    }
}

void RaceRoomStart(uint16_t race_id) {
    if (race_id == 0u || !IsConnected()) return;
    const uint32_t my_id = PlayerId();
    bool is_host = false;
    bool room_arcade = g_local_arcade_cheat.load(std::memory_order_relaxed);
    bool disable_specials = false;
    int8_t launch_city = -1;
    int16_t launch_loc = -1;
    std::vector<uint32_t> member_ids;
    {
        std::lock_guard<std::mutex> lock(g_race_room_mu);
        auto it = g_race_lobbies.find(race_id);
        if (it != g_race_lobbies.end() && it->second.host_id == my_id) {
            is_host = true;
            it->second.arcade_mode = room_arcade;
            g_race_arcade_flags[race_id] = {my_id, room_arcade};
            launch_city = it->second.city;
            launch_loc = it->second.loc_idx;
            if (launch_loc < 0) {
                auto mit = g_race_meta_cache.find(race_id);
                if (mit != g_race_meta_cache.end()) {
                    launch_city = mit->second.first;
                    launch_loc = mit->second.second;
                }
            }
            for (const auto& m : it->second.members) {
                member_ids.push_back(m.player_id);
            }
            disable_specials = AnyMemberUsesZoneLocked(member_ids, my_id);
        }
    }
    if (!is_host) return;
    PushLocalSystemChat(room_arcade ? "Starting Arcade Mode race..." : "Starting online race...");
    if (launch_city >= 0 && launch_loc >= 0) {
        SendText("STATE RL_META " + std::to_string(race_id) + " " +
                 std::to_string(int(launch_city)) + " " + std::to_string(int(launch_loc)));
    }
    SendText("STATE RL_ARCADE " + std::to_string(race_id) + (room_arcade ? " 1" : " 0"));
    SendText("STATE RL_SPEC " + std::to_string(race_id) + (disable_specials ? " 1" : " 0"));
    std::string ids_csv;
    for (size_t i = 0; i < member_ids.size(); ++i) {
        if (i > 0) ids_csv.push_back(',');
        ids_csv += std::to_string(member_ids[i]);
    }
    // Always broadcast STATE RL_START to peers as redundant delivery alongside RACE_START so guests
    // never miss a start event even if server lobby state diverged or runs an older binary.
    // Append explicit disable_specials bit (0|1) so every guest immediately honors the Zone fair-play lock!
    SendText("STATE RL_START " + std::to_string(race_id) + " " + std::to_string(my_id) + " " + ids_csv +
             (disable_specials ? " 1" : " 0"));
    if (g_use_state_race_fallback.load(std::memory_order_relaxed)) {
        // Trigger local launch immediately in peer-fallback mode since STATE does not echo to sender.
        {
            std::lock_guard<std::mutex> lock(g_race_room_mu);
            g_race_lobbies.erase(race_id);
            g_race_arcade_flags.erase(race_id);
            if (g_local_race_lobby_id == race_id) g_local_race_lobby_id = 0u;
            g_pending_race_launch =
                PendingRaceLaunch{race_id, my_id, member_ids, room_arcade, disable_specials, launch_city, launch_loc};
            g_has_pending_race_launch = true;
            g_last_launched_race_id = race_id;
            g_last_launched_ms = SteadyNowMs();
        }
    } else {
        SendText("RACE_START " + std::to_string(race_id));
    }
    LogNet("INFO", "RACE_ROOM", "Host requested RACE_START race_id=%u members=%zu arcade=%d no_spec=%d",
           unsigned(race_id), member_ids.size(), room_arcade ? 1 : 0, disable_specials ? 1 : 0);
}

bool GetRaceRoomInfo(uint16_t race_id, RaceRoomInfo& out) {
    out = RaceRoomInfo{};
    if (race_id == 0u) return false;
    const uint32_t my_id = PlayerId();
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    auto it = g_race_lobbies.find(race_id);
    if (it == g_race_lobbies.end() || it->second.members.empty()) return false;
    out.race_id = it->second.race_id;
    out.host_id = it->second.host_id;
    out.members = it->second.members;
    out.local_is_host = (my_id != 0u && out.host_id == my_id);
    out.arcade_mode = out.local_is_host ? g_local_arcade_cheat.load(std::memory_order_relaxed) : it->second.arcade_mode;
    out.any_zone_special = AnyLobbyMemberUsesZoneLocked(it->second, my_id);
    out.city = it->second.city;
    out.loc_idx = it->second.loc_idx;
    if (out.loc_idx < 0) {
        auto mit = g_race_meta_cache.find(race_id);
        if (mit != g_race_meta_cache.end()) {
            out.city = mit->second.first;
            out.loc_idx = mit->second.second;
        }
    }
    for (const auto& m : out.members) {
        if (m.player_id == my_id) {
            out.local_joined = true;
            break;
        }
    }
    return true;
}

void CollectActiveRaceRoomIds(std::vector<uint16_t>& out) {
    out.clear();
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    out.reserve(g_race_lobbies.size());
    for (const auto& [rid, lobby] : g_race_lobbies) {
        if (rid != 0u && !lobby.members.empty()) {
            out.push_back(rid);
        }
    }
}

void CollectActiveRaceRoomMetas(std::vector<ActiveRaceRoomMeta>& out) {
    out.clear();
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    out.reserve(g_race_lobbies.size());
    for (const auto& [rid, lobby] : g_race_lobbies) {
        if (rid == 0u || lobby.members.empty()) continue;
        ActiveRaceRoomMeta m{};
        m.race_id = rid;
        m.city = lobby.city;
        m.loc_idx = lobby.loc_idx;
        if (m.loc_idx < 0) {
            auto mit = g_race_meta_cache.find(rid);
            if (mit != g_race_meta_cache.end()) {
                m.city = mit->second.first;
                m.loc_idx = mit->second.second;
            }
        }
        out.push_back(m);
    }
}

uint16_t GetLocalJoinedRaceId() {
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    return g_local_race_lobby_id;
}

bool ConsumePendingRaceLaunch(PendingRaceLaunch& out) {
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    if (!g_has_pending_race_launch) return false;
    out = std::move(g_pending_race_launch);
    g_pending_race_launch = PendingRaceLaunch{};
    g_has_pending_race_launch = false;
    return true;
}

bool IsInOnlineRaceSession() {
    return g_online_race_session_active.load(std::memory_order_acquire);
}

bool IsOnlineRaceHost() {
    return g_online_race_session_active.load(std::memory_order_acquire) &&
           g_online_race_session_host.load(std::memory_order_acquire);
}

bool IsOnlineRaceArcadeMode() {
    return g_online_race_session_active.load(std::memory_order_acquire) &&
           g_online_race_session_arcade.load(std::memory_order_acquire);
}

bool IsOnlineRaceAllSpecialsDisabled() {
    return g_online_race_session_active.load(std::memory_order_acquire) &&
           g_online_race_session_disable_specials.load(std::memory_order_acquire);
}

uint16_t GetOnlineRaceSessionRaceId() {
    return g_online_race_session_id.load(std::memory_order_acquire);
}

uint32_t GetOnlineRaceSessionGen() {
    return g_online_race_session_gen.load(std::memory_order_acquire);
}

bool GetActiveOnlineRaceMeta(uint16_t& race_id_out, int8_t& city_out, int16_t& loc_idx_out) {
    if (!g_online_race_session_active.load(std::memory_order_acquire)) return false;
    race_id_out = g_online_race_session_id.load(std::memory_order_acquire);
    city_out = g_online_race_session_city.load(std::memory_order_acquire);
    loc_idx_out = g_online_race_session_loc.load(std::memory_order_acquire);
    return race_id_out != 0u;
}

size_t GetOnlineRaceOtherPlayerCount() {
    if (!g_online_race_session_active.load(std::memory_order_acquire)) return 0u;
    const uint32_t my_id = PlayerId();
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    size_t others = 0u;
    for (uint32_t pid : g_online_race_member_ids) {
        if (pid != 0u && pid != my_id) ++others;
    }
    return others;
}

int GetLocalOnlineRaceGridSlot() {
    if (!g_online_race_session_active.load(std::memory_order_acquire)) return 0;
    if (g_online_race_session_host.load(std::memory_order_acquire)) return 0;
    const uint32_t my_id = PlayerId();
    if (my_id == 0u) return 0;
    const uint32_t host_id = g_online_race_session_host_id.load(std::memory_order_acquire);
    if (host_id != 0u && my_id == host_id) return 0;

    std::vector<uint32_t> guests;
    {
        std::lock_guard<std::mutex> lock(g_race_room_mu);
        guests.reserve(g_online_race_member_ids.size());
        for (uint32_t pid : g_online_race_member_ids) {
            if (pid != 0u && pid != host_id) {
                guests.push_back(pid);
            }
        }
    }
    if (guests.empty()) return 1;
    std::sort(guests.begin(), guests.end());
    guests.erase(std::unique(guests.begin(), guests.end()), guests.end());
    for (size_t i = 0; i < guests.size(); ++i) {
        if (guests[i] == my_id) {
            return static_cast<int>(i) + 1;
        }
    }
    return 1;
}

void SetOnlineRaceSession(bool active, uint16_t race_id, const std::vector<uint32_t>& member_ids,
                          bool local_is_host, bool arcade_mode, bool disable_all_specials,
                          int8_t city, int16_t loc_idx, uint32_t host_id) {
    bool was_active = false;
    const uint32_t eff_host_id = active ? (host_id != 0u ? host_id : (local_is_host ? PlayerId() : 0u)) : 0u;
    {
        std::lock_guard<std::mutex> lock(g_race_room_mu);
        was_active = g_online_race_session_active.load(std::memory_order_acquire);
        g_online_race_session_active.store(active, std::memory_order_release);
        g_online_race_session_host.store(active && local_is_host, std::memory_order_release);
        g_online_race_session_host_id.store(eff_host_id, std::memory_order_release);
        g_online_race_session_arcade.store(active && arcade_mode, std::memory_order_release);
        g_online_race_session_disable_specials.store(active && disable_all_specials, std::memory_order_release);
        g_online_race_session_id.store(active ? race_id : 0u, std::memory_order_release);
        g_online_race_session_city.store(active ? city : int8_t(-1), std::memory_order_release);
        g_online_race_session_loc.store(active ? loc_idx : int16_t(-1), std::memory_order_release);
        if (active) {
            g_online_race_session_gen.fetch_add(1u, std::memory_order_acq_rel);
        }
        g_online_race_member_ids.clear();
        g_race_loaded_peers.clear();
        g_race_barrier_start_ms = 0u;
        g_last_race_loaded_tx_ms = 0u;
        g_race_preview_ready_peers.clear();
        g_race_preview_barrier_start_ms = 0u;
        g_last_race_preview_tx_ms = 0u;
        g_local_race_loaded_sent = false;
        g_local_race_preview_ready_sent = false;
        g_local_race_finish_sent = false;
        g_race_finishes.clear();
        if (active) {
            for (uint32_t pid : member_ids) {
                g_online_race_member_ids.insert(pid);
            }
        }
    }
    if (was_active && !active && IsConnected()) {
        SendText("RACE_END");
    }
}

void NotifyOnlineRaceLoaded(uint16_t race_id, bool force_send) {
    if (race_id == 0u || !g_online_race_session_active.load(std::memory_order_acquire)) return;
    const uint32_t my_id = PlayerId();
    const uint64_t now_ms = SteadyNowMs();
    bool send_now = false;
    {
        std::lock_guard<std::mutex> lock(g_race_room_mu);
        if (g_online_race_session_id.load(std::memory_order_relaxed) != race_id) return;
        if (!g_local_race_loaded_sent) {
            g_local_race_loaded_sent = true;
            g_race_barrier_start_ms = now_ms;
            g_last_race_loaded_tx_ms = now_ms;
            if (my_id != 0u) g_race_loaded_peers.insert(my_id);
            send_now = true;
        } else if (force_send ||
                   (now_ms >= g_last_race_loaded_tx_ms + 500ull &&
                    g_race_loaded_peers.size() < g_online_race_member_ids.size())) {
            // Re-broadcast periodically while waiting so slower peers who just finished loading receive it too!
            g_last_race_loaded_tx_ms = now_ms;
            send_now = true;
        }
    }
    if (send_now && IsConnected()) {
        SendText("STATE RL_LOADED " + std::to_string(race_id));
        if (g_local_zone_special.load(std::memory_order_relaxed)) {
            SendText("STATE RL_SPEC " + std::to_string(race_id) + " 1");
        }
    }
}

bool IsOnlineRaceStartBarrierWaiting() {
    if (!g_online_race_session_active.load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    if (!g_local_race_loaded_sent || g_online_race_member_ids.size() <= 1u) return false;
    const uint64_t now_ms = SteadyNowMs();
    // Generous 25.0s safety cap while holding MC3's native race loading screen so slower Android devices
    // finish loading before anyone enters the countdown, releasing immediately once every racer reports RL_LOADED.
    if (g_race_barrier_start_ms != 0u && now_ms >= g_race_barrier_start_ms + 25000ull) {
        return false;
    }
    for (uint32_t pid : g_online_race_member_ids) {
        if (pid != 0u && g_race_loaded_peers.find(pid) == g_race_loaded_peers.end()) {
            return true;
        }
    }
    return false;
}

void GetOnlineRaceLoadCounts(size_t& loaded_out, size_t& total_out) {
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    total_out = g_online_race_member_ids.size();
    size_t loaded = 0u;
    for (uint32_t pid : g_online_race_member_ids) {
        if (pid != 0u && g_race_loaded_peers.find(pid) != g_race_loaded_peers.end()) {
            ++loaded;
        }
    }
    loaded_out = loaded;
}

void NotifyOnlineRacePreviewReady(uint16_t race_id, bool force_send) {
    if (race_id == 0u || !g_online_race_session_active.load(std::memory_order_acquire)) return;
    const uint32_t my_id = PlayerId();
    const uint64_t now_ms = SteadyNowMs();
    bool send_now = false;
    {
        std::lock_guard<std::mutex> lock(g_race_room_mu);
        if (g_online_race_session_id.load(std::memory_order_relaxed) != race_id) return;
        if (!g_local_race_preview_ready_sent) {
            g_local_race_preview_ready_sent = true;
            g_race_preview_barrier_start_ms = now_ms;
            g_last_race_preview_tx_ms = now_ms;
            if (my_id != 0u) g_race_preview_ready_peers.insert(my_id);
            send_now = true;
        } else if (force_send ||
                   (now_ms >= g_last_race_preview_tx_ms + 400ull &&
                    g_race_preview_ready_peers.size() < g_online_race_member_ids.size())) {
            g_last_race_preview_tx_ms = now_ms;
            send_now = true;
        }
    }
    if (send_now && IsConnected()) {
        SendText("STATE RL_READY " + std::to_string(race_id));
        if (g_local_zone_special.load(std::memory_order_relaxed)) {
            SendText("STATE RL_SPEC " + std::to_string(race_id) + " 1");
        }
    }
}

bool IsOnlineRacePreviewBarrierWaiting() {
    if (!g_online_race_session_active.load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    if (!g_local_race_preview_ready_sent || g_online_race_member_ids.size() <= 1u) return false;
    const uint64_t now_ms = SteadyNowMs();
    // 25.0s safety cap so a stalled/disconnected peer never softlocks the countdown barrier.
    if (g_race_preview_barrier_start_ms != 0u && now_ms >= g_race_preview_barrier_start_ms + 25000ull) {
        return false;
    }
    for (uint32_t pid : g_online_race_member_ids) {
        if (pid != 0u && g_race_preview_ready_peers.find(pid) == g_race_preview_ready_peers.end()) {
            return true;
        }
    }
    return false;
}

void GetOnlineRacePreviewReadyCounts(size_t& ready_out, size_t& total_out) {
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    total_out = g_online_race_member_ids.size();
    size_t ready = 0u;
    for (uint32_t pid : g_online_race_member_ids) {
        if (pid != 0u && g_race_preview_ready_peers.find(pid) != g_race_preview_ready_peers.end()) {
            ++ready;
        }
    }
    ready_out = ready;
}

void RecordAndAnnounceRaceFinishLocked(uint32_t pid, const std::string& nick, uint32_t finish_ms) {
    for (const auto& r : g_race_finishes) {
        if (r.player_id == pid) return;
    }
    g_race_finishes.push_back(RaceFinishRecord{pid, nick, finish_ms});
    std::sort(g_race_finishes.begin(), g_race_finishes.end(),
              [](const RaceFinishRecord& a, const RaceFinishRecord& b) { return a.finish_ms < b.finish_ms; });
    size_t pos_idx = 0u;
    for (size_t i = 0; i < g_race_finishes.size(); ++i) {
        if (g_race_finishes[i].player_id == pid) {
            pos_idx = i;
            break;
        }
    }
    const char* suffix = (pos_idx == 0u) ? "st" : (pos_idx == 1u) ? "nd" : (pos_idx == 2u) ? "rd" : "th";
    char buf[96]{};
    if (pos_idx == 0u) {
        const uint32_t mins = finish_ms / 60000u;
        const uint32_t secs = (finish_ms % 60000u) / 1000u;
        const uint32_t cs = (finish_ms % 1000u) / 10u;
        std::snprintf(buf, sizeof(buf), "%zu%s %s (%u:%02u.%02u)",
                      pos_idx + 1u, suffix, nick.c_str(), mins, secs, cs);
    } else {
        const uint32_t delta_ms = (finish_ms >= g_race_finishes[0].finish_ms)
                                      ? (finish_ms - g_race_finishes[0].finish_ms)
                                      : 0u;
        const uint32_t d_s = delta_ms / 1000u;
        const uint32_t d_cs = (delta_ms % 1000u) / 10u;
        std::snprintf(buf, sizeof(buf), "%zu%s %s (+%u.%02us)",
                      pos_idx + 1u, suffix, nick.c_str(), d_s, d_cs);
    }
    {
        std::lock_guard<std::mutex> clk(g_chat_mu);
        PushChatLocked(0u, "System", buf, true);
    }
}

void NotifyOnlineRaceFinished(uint16_t race_id, uint32_t finish_ms) {
    if (race_id == 0u || finish_ms == 0u || !g_online_race_session_active.load(std::memory_order_acquire)) return;
    const uint32_t my_id = PlayerId();
    const std::string my_nick = LocalNicknameSafe();
    bool send_now = false;
    {
        std::lock_guard<std::mutex> lock(g_race_room_mu);
        if (g_online_race_session_id.load(std::memory_order_relaxed) != race_id) return;
        if (!g_local_race_finish_sent) {
            g_local_race_finish_sent = true;
            send_now = true;
            if (my_id != 0u) {
                RecordAndAnnounceRaceFinishLocked(my_id, my_nick, finish_ms);
            }
        }
    }
    if (send_now && IsConnected()) {
        SendText("STATE RL_FINISH " + std::to_string(race_id) + " " + std::to_string(finish_ms));
    }
}

bool IsPeerInActiveOnlineRace(uint32_t player_id) {
    if (!g_online_race_session_active.load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> lock(g_race_room_mu);
    if (g_online_race_member_ids.empty()) return true;
    return g_online_race_member_ids.find(player_id) != g_online_race_member_ids.end();
}

int QuickChatPresetCount() {
    return kQuickChatPresetCount;
}

const char* QuickChatPresetText(int index) {
    if (index < 0 || index >= kQuickChatPresetCount) return "";
    return kQuickChatPresets[index];
}

void SendQuickChat(int preset_index) {
    if (preset_index < 0 || preset_index >= kQuickChatPresetCount) return;
    SendChatMessage(kQuickChatPresets[preset_index]);
}

void SendChatMessage(const std::string& text) {
    if (text.empty() || !g_online_enabled.load(std::memory_order_relaxed) || !IsConnected()) return;
    std::string clean;
    clean.reserve(std::min<size_t>(text.size(), 140u));
    for (unsigned char c : text) {
        if (c >= 0x20u && c < 0x7Fu) {
            clean.push_back(static_cast<char>(c));
            if (clean.size() >= 140u) break;
        }
    }
    if (clean.empty()) return;
    const uint32_t my_id = PlayerId();
    const std::string my_nick = LocalNicknameSafe();
    {
        std::lock_guard<std::mutex> lock(g_chat_mu);
        PushChatLocked(my_id, my_nick, clean, false);
    }
    // Send over BOTH native CHAT and redundant STATE QCHAT so every peer in the room sees Quick Chat
    // reliably (PushChatLocked deduplicates identical (pid, text) within 2000ms).
    SendText("CHAT " + clean);
    SendText("STATE QCHAT " + SanitizeWireNick(my_nick, my_id) + " " + clean);
}

void PushLocalSystemChat(const std::string& text) {
    std::lock_guard<std::mutex> lock(g_chat_mu);
    PushChatLocked(0u, "ONLINE", text, true);
}

void CollectRecentChatMessages(std::vector<ChatMessage>& out, uint64_t max_age_ms) {
    out.clear();
    const uint64_t now_ms = SteadyNowMs();
    std::lock_guard<std::mutex> lock(g_chat_mu);
    for (const auto& cm : g_chat_history) {
        if (now_ms >= cm.timestamp_ms && (now_ms - cm.timestamp_ms) <= max_age_ms) {
            out.push_back(cm);
        }
    }
    if (out.size() > 5u) {
        out.erase(out.begin(), out.begin() + (out.size() - 5u));
    }
}

}  // namespace online

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_OnlineClient_nativeOnOnlineStatus(
    JNIEnv* env, jclass, jint state, jstring status_text, jint player_id, jint online_count) {
    std::string text;
    if (status_text) {
        const char* chars = env->GetStringUTFChars(status_text, nullptr);
        if (chars) {
            text = chars;
            env->ReleaseStringUTFChars(status_text, chars);
        }
    }
    {
        std::lock_guard<std::mutex> lock(online::g_mu);
        online::g_status_text = text.empty() ? "Offline" : text;
        if (state != static_cast<int>(online::State::Connected)) {
            online::g_city_stats = online::CityStats{};
        } else if (online_count > 0) {
            online::g_city_stats.total = static_cast<uint32_t>(online_count);
        }
    }
    online::g_state.store(state, std::memory_order_relaxed);
    online::g_player_id.store(static_cast<uint32_t>(player_id > 0 ? player_id : 0),
                              std::memory_order_relaxed);
    online::g_online_count.store(static_cast<uint32_t>(online_count > 0 ? online_count : 0),
                                 std::memory_order_relaxed);
    online::g_status_changed.store(true, std::memory_order_release);

    if (state != static_cast<int>(online::State::Connected)) {
        online::g_use_state_race_fallback.store(false, std::memory_order_relaxed);
        online::ClearAllRaceLobbiesState(true);
        std::lock_guard<std::mutex> clock(online::g_cruise_mu);
        online::g_in_cruise_room = false;
        online::g_joined_city_id = 0xFFFFFFFFu;
        online::g_joined_room_tag.clear();
        online::g_peers.clear();
        online::g_peer_names.clear();
        online::g_peer_user_ids.clear();
        online::g_peer_vehicles.clear();
        online::g_peer_bot_modes.clear();
        online::g_bot_tx_last_ms.clear();
        online::g_sticky_peers.clear();
        online::g_local_vehicle_sent_in_room = false;
        online::g_bot_authority.store(false, std::memory_order_relaxed);
    }

    online::LogNet("STATE", "STATUS", "state=%d text='%s' player_id=%d online_count=%d",
                   int(state), text.c_str(), int(player_id), int(online_count));
    LOGI("[ONLINE] status=%s (state=%d id=%d online=%d)", text.c_str(), int(state),
         int(player_id), int(online_count));
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_OnlineClient_nativeOnOnlineLog(
    JNIEnv* env, jclass, jstring level, jstring subsys, jstring message) {
    std::string lvl = "INFO", sub = "WS", msg;
    if (level) {
        if (const char* s = env->GetStringUTFChars(level, nullptr)) {
            lvl = s;
            env->ReleaseStringUTFChars(level, s);
        }
    }
    if (subsys) {
        if (const char* s = env->GetStringUTFChars(subsys, nullptr)) {
            sub = s;
            env->ReleaseStringUTFChars(subsys, s);
        }
    }
    if (message) {
        if (const char* s = env->GetStringUTFChars(message, nullptr)) {
            msg = s;
            env->ReleaseStringUTFChars(message, s);
        }
    }
    online::WriteLogLine(lvl.c_str(), sub.c_str(), msg.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_OnlineClient_nativeOnOnlineText(
    JNIEnv* env, jclass, jstring line) {
    if (!line) return;
    const char* chars = env->GetStringUTFChars(line, nullptr);
    if (!chars) return;
    std::string msg(chars);
    env->ReleaseStringUTFChars(line, chars);

    online::LogNet("RX", "WS_TEXT", "<< %s", msg.c_str());
    LOGI("[ONLINE] << %s", msg.c_str());

    if (msg.rfind("CITY_COUNTS ", 0) == 0) {
        unsigned total = 0, sd = 0, atl = 0, det = 0, tok = 0;
        if (std::sscanf(msg.c_str() + 12, "%u %u %u %u %u", &total, &sd, &atl, &det, &tok) == 5) {
            {
                std::lock_guard<std::mutex> lock(online::g_mu);
                online::g_city_stats = online::CityStats{total, sd, atl, det, tok};
            }
            online::g_online_count.store(total, std::memory_order_relaxed);
            online::g_status_changed.store(true, std::memory_order_release);
        }
    } else if (msg.rfind("BOT_AUTH ", 0) == 0) {
        const int auth = std::atoi(msg.c_str() + 9);
        online::g_bot_authority.store(auth != 0, std::memory_order_relaxed);
        online::LogNet("INFO", "BOT", "Bot physics authority = %s", auth ? "HOST" : "GUEST");
    } else if (msg.rfind("BOT_MODE ", 0) == 0) {
        unsigned bpid = 0;
        int mode = 0;
        if (std::sscanf(msg.c_str() + 9, "%u %d", &bpid, &mode) == 2 && bpid != 0u) {
            std::lock_guard<std::mutex> lock(online::g_cruise_mu);
            online::g_peer_bot_modes[static_cast<uint32_t>(bpid)] = (mode != 0) ? 1 : 0;
        }
    } else if (msg.rfind("PEER_UID ", 0) == 0) {
        unsigned upid = 0;
        char uid_buf[16]{};
        if (std::sscanf(msg.c_str() + 9, "%u %8s", &upid, uid_buf) == 2 && upid != 0u) {
            const std::string uid(uid_buf);
            if (online::IsValidEightDigitId(uid)) {
                std::lock_guard<std::mutex> lock(online::g_cruise_mu);
                online::g_peer_user_ids[static_cast<uint32_t>(upid)] = uid;
            }
        }
    } else if (msg.rfind("ROOM_MODELS_BEGIN ", 0) == 0) {
        std::lock_guard<std::mutex> clock(online::g_cruise_mu);
        online::g_premanifest_vehicles.clear();
    } else if (msg.rfind("ROOM_MODEL_REF ", 0) == 0) {
        unsigned vpid = 0, pfin = 0, pcol = 0, prim = 0;
        char uid_buf[16]{};
        char rev_buf[24]{};
        char model_buf[32]{};
        const int matched = std::sscanf(msg.c_str() + 15, "%u %8s %20s %21s %u %u %u",
                                        &vpid, uid_buf, rev_buf, model_buf, &pfin, &pcol, &prim);
        if (matched >= 4 && vpid != 0u) {
            const std::string clean_model = online::SanitizeModelToken(model_buf);
            if (!clean_model.empty()) {
                std::lock_guard<std::mutex> lock(online::g_cruise_mu);
                online::VehicleAppearance& va = online::g_premanifest_vehicles[static_cast<uint32_t>(vpid)];
                if (va.model != clean_model) va.custom_b64.clear();
                va.model = clean_model;
                va.paint_finish = static_cast<uint8_t>(pfin & 0xFFu);
                va.paint_color = static_cast<uint8_t>(pcol & 0xFFu);
                va.rim_id = static_cast<uint16_t>(prim & 0xFFFFu);
            }
        }
    } else if (msg.rfind("ROOM_MODEL ", 0) == 0) {
        unsigned vpid = 0, pfin = 0, pcol = 0, prim = 0;
        char model_buf[32]{};
        char custom_buf[336]{};
        const int matched = std::sscanf(msg.c_str() + 11, "%u %21s %u %u %u %320s",
                                        &vpid, model_buf, &pfin, &pcol, &prim, custom_buf);
        if (matched >= 2 && vpid != 0u) {
            const std::string clean_model = online::SanitizeModelToken(model_buf);
            if (!clean_model.empty()) {
                std::lock_guard<std::mutex> lock(online::g_cruise_mu);
                online::VehicleAppearance va{};
                va.model = clean_model;
                va.paint_finish = static_cast<uint8_t>(pfin & 0xFFu);
                va.paint_color = static_cast<uint8_t>(pcol & 0xFFu);
                va.rim_id = static_cast<uint16_t>(prim & 0xFFFFu);
                if (matched >= 6) {
                    va.custom_b64 = online::SanitizeCustomB64Token(custom_buf);
                }
                online::g_premanifest_vehicles[static_cast<uint32_t>(vpid)] = std::move(va);
            }
        }
    } else if (msg.rfind("ROOM_MODELS_END", 0) == 0) {
        {
            std::lock_guard<std::mutex> plock(online::g_premanifest_mu);
            online::g_premanifest_done = true;
        }
        online::g_premanifest_cv.notify_all();
    } else if (msg.rfind("PEER_VEH_REF ", 0) == 0) {
        unsigned vpid = 0, pfin = 0, pcol = 0, prim = 0;
        char uid_buf[16]{};
        char rev_buf[24]{};
        char model_buf[32]{};
        const int matched = std::sscanf(msg.c_str() + 13, "%u %8s %20s %21s %u %u %u",
                                        &vpid, uid_buf, rev_buf, model_buf, &pfin, &pcol, &prim);
        if (matched >= 4 && vpid != 0u) {
            const std::string clean_model = online::SanitizeModelToken(model_buf);
            if (!clean_model.empty()) {
                std::lock_guard<std::mutex> lock(online::g_cruise_mu);
                const std::string uid(uid_buf);
                if (online::IsValidEightDigitId(uid)) {
                    online::g_peer_user_ids[static_cast<uint32_t>(vpid)] = uid;
                }
                online::VehicleAppearance& va = online::g_peer_vehicles[static_cast<uint32_t>(vpid)];
                if (va.model != clean_model) {
                    va.custom_b64.clear();
                }
                va.model = clean_model;
                va.paint_finish = static_cast<uint8_t>(pfin & 0xFFu);
                va.paint_color = static_cast<uint8_t>(pcol & 0xFFu);
                va.rim_id = static_cast<uint16_t>(prim & 0xFFFFu);
            }
        }
    } else if (msg.rfind("PEER_VEH ", 0) == 0) {
        unsigned vpid = 0, pfin = 0, pcol = 0, prim = 0;
        char model_buf[32]{};
        char custom_buf[336]{};
        const int matched = std::sscanf(msg.c_str() + 9, "%u %21s %u %u %u %320s",
                                        &vpid, model_buf, &pfin, &pcol, &prim, custom_buf);
        if (matched >= 2 && vpid != 0u) {
            const std::string clean_model = online::SanitizeModelToken(model_buf);
            if (!clean_model.empty()) {
                std::lock_guard<std::mutex> lock(online::g_cruise_mu);
                online::VehicleAppearance va{};
                va.model = clean_model;
                va.paint_finish = static_cast<uint8_t>(pfin & 0xFFu);
                va.paint_color = static_cast<uint8_t>(pcol & 0xFFu);
                va.rim_id = static_cast<uint16_t>(prim & 0xFFFFu);
                if (matched >= 6) {
                    va.custom_b64 = online::SanitizeCustomB64Token(custom_buf);
                }
                online::g_premanifest_vehicles[static_cast<uint32_t>(vpid)] = va;
                online::g_peer_vehicles[static_cast<uint32_t>(vpid)] = std::move(va);
            }
            online::g_premanifest_cv.notify_all();
        }
    } else if (msg.rfind("PEER ", 0) == 0 || msg.rfind("PLAYER_JOINED ", 0) == 0) {
        const size_t prefix_len = (msg[0] == 'P' && msg[1] == 'E') ? 5u : 14u;
        const char* p = msg.c_str() + prefix_len;
        char* end = nullptr;
        const uint32_t peer_id = static_cast<uint32_t>(std::strtoul(p, &end, 10));
        if (peer_id != 0u && end != nullptr) {
            while (*end == ' ' || *end == '\t') ++end;
            std::string nick(end);
            while (!nick.empty() && (nick.back() == '\r' || nick.back() == '\n' || nick.back() == ' ')) {
                nick.pop_back();
            }
            if (!nick.empty()) {
                std::lock_guard<std::mutex> lock(online::g_cruise_mu);
                online::g_peer_names[peer_id] = std::move(nick);
            }
        }
    } else if (msg.rfind("PLAYER_LEFT ", 0) == 0) {
        const uint32_t left_id = static_cast<uint32_t>(std::strtoul(msg.c_str() + 12, nullptr, 10));
        if (left_id != 0u) {
            online::RemovePeerFromRaceLobbies(left_id);
            {
                std::lock_guard<std::mutex> rlock(online::g_race_room_mu);
                online::g_online_race_member_ids.erase(left_id);
                online::g_race_loaded_peers.erase(left_id);
                online::g_race_preview_ready_peers.erase(left_id);
            }
            std::lock_guard<std::mutex> lock(online::g_cruise_mu);
            online::g_peer_names.erase(left_id);
            online::g_peer_user_ids.erase(left_id);
            online::g_peer_vehicles.erase(left_id);
            online::g_peer_bot_modes.erase(left_id);
            online::g_bot_tx_last_ms.erase(left_id);
            if (online::g_peers.erase(left_id) > 0u) {
                online::LogNet("INFO", "CRUISE", "Removed remote peer #%u on PLAYER_LEFT", left_id);
            }
        }
    } else if (msg.rfind("RACE_LOBBY ", 0) == 0) {
        const char* p = msg.c_str() + 11;
        char* end1 = nullptr;
        const unsigned rid_raw = static_cast<unsigned>(std::strtoul(p, &end1, 10));
        char* end2 = nullptr;
        const uint32_t host_id = end1 ? static_cast<uint32_t>(std::strtoul(end1, &end2, 10)) : 0u;
        if (rid_raw > 0u && rid_raw <= 0xFFFFu && end2 != nullptr) {
            while (*end2 == ' ' || *end2 == '\t') ++end2;
            std::vector<online::RaceRoomMember> members;
            online::ParseLobbyMembersCsv(end2, members);
            const uint16_t race_id = static_cast<uint16_t>(rid_raw);
            const uint32_t my_id = online::PlayerId();
            std::string host_arcade_broadcast;
            std::string host_meta_broadcast;
            std::string my_spec_broadcast;
            {
                std::lock_guard<std::mutex> lock(online::g_race_room_mu);
                if (members.empty()) {
                    online::g_race_lobbies.erase(race_id);
                    online::g_race_arcade_flags.erase(race_id);
                    online::g_race_meta_cache.erase(race_id);
                    if (online::g_local_race_lobby_id == race_id) online::g_local_race_lobby_id = 0u;
                } else {
                    bool arcade_mode = false;
                    int8_t city = -1;
                    int16_t loc_idx = -1;
                    auto prev_it = online::g_race_lobbies.find(race_id);
                    if (prev_it != online::g_race_lobbies.end()) {
                        city = prev_it->second.city;
                        loc_idx = prev_it->second.loc_idx;
                    }
                    auto mit = online::g_race_meta_cache.find(race_id);
                    if (mit != online::g_race_meta_cache.end() && loc_idx < 0) {
                        city = mit->second.first;
                        loc_idx = mit->second.second;
                    }
                    if (host_id == my_id) {
                        arcade_mode = online::g_local_arcade_cheat.load(std::memory_order_relaxed);
                        if (arcade_mode) {
                            host_arcade_broadcast = "STATE RL_ARCADE " + std::to_string(race_id) + " 1";
                        }
                        if (city >= 0 && loc_idx >= 0) {
                            host_meta_broadcast = "STATE RL_META " + std::to_string(race_id) + " " +
                                                  std::to_string(int(city)) + " " + std::to_string(int(loc_idx));
                        }
                    } else {
                        if (prev_it != online::g_race_lobbies.end() && prev_it->second.host_id == host_id) {
                            arcade_mode = prev_it->second.arcade_mode;
                        }
                        auto af_it = online::g_race_arcade_flags.find(race_id);
                        if (af_it != online::g_race_arcade_flags.end() && af_it->second.first == host_id) {
                            arcade_mode = af_it->second.second;
                        }
                    }
                    online::RaceLobbyEntry e{};
                    e.race_id = race_id;
                    e.host_id = host_id;
                    e.members = std::move(members);
                    e.updated_ms = online::SteadyNowMs();
                    e.arcade_mode = arcade_mode;
                    e.city = city;
                    e.loc_idx = loc_idx;
                    bool am_in = false;
                    for (const auto& m : e.members) {
                        if (m.player_id == my_id) {
                            am_in = true;
                            break;
                        }
                    }
                    if (am_in) {
                        online::g_local_race_lobby_id = race_id;
                        my_spec_broadcast = "STATE RL_SPEC " + std::to_string(race_id) +
                                            (online::g_local_zone_special.load(std::memory_order_relaxed) ? " 1" : " 0");
                    } else if (online::g_local_race_lobby_id == race_id) {
                        online::g_local_race_lobby_id = 0u;
                    }
                    online::g_race_lobbies[race_id] = std::move(e);
                }
            }
            if (!host_meta_broadcast.empty()) online::SendText(host_meta_broadcast);
            if (!host_arcade_broadcast.empty()) online::SendText(host_arcade_broadcast);
            if (!my_spec_broadcast.empty()) online::SendText(my_spec_broadcast);
        }
    } else if (msg.rfind("RACE_LOBBY_CLOSED ", 0) == 0) {
        const unsigned rid_raw = static_cast<unsigned>(std::strtoul(msg.c_str() + 18, nullptr, 10));
        if (rid_raw > 0u && rid_raw <= 0xFFFFu) {
            const uint16_t race_id = static_cast<uint16_t>(rid_raw);
            std::lock_guard<std::mutex> lock(online::g_race_room_mu);
            online::g_race_lobbies.erase(race_id);
            online::g_race_arcade_flags.erase(race_id);
            if (online::g_local_race_lobby_id == race_id) {
                online::g_local_race_lobby_id = 0u;
            }
        }
    } else if (msg.rfind("RACE_START ", 0) == 0) {
        const char* p = msg.c_str() + 11;
        char* end1 = nullptr;
        const unsigned rid_raw = static_cast<unsigned>(std::strtoul(p, &end1, 10));
        char* end2 = nullptr;
        const uint32_t host_id = end1 ? static_cast<uint32_t>(std::strtoul(end1, &end2, 10)) : 0u;
        if (rid_raw > 0u && rid_raw <= 0xFFFFu && end2 != nullptr) {
            const uint16_t race_id = static_cast<uint16_t>(rid_raw);
            while (*end2 == ' ' || *end2 == '\t') ++end2;
            std::vector<uint32_t> ids;
            const std::string csv(end2);
            size_t pos = 0;
            while (pos < csv.size()) {
                size_t comma = csv.find(',', pos);
                if (comma == std::string::npos) comma = csv.size();
                const uint32_t pid = static_cast<uint32_t>(std::strtoul(csv.substr(pos, comma - pos).c_str(), nullptr, 10));
                if (pid != 0u) ids.push_back(pid);
                pos = (comma < csv.size()) ? (comma + 1) : csv.size();
            }
            const uint32_t my_id = online::PlayerId();
            bool includes_me = false;
            for (uint32_t pid : ids) {
                if (pid == my_id) {
                    includes_me = true;
                    break;
                }
            }
            bool launch_queued = false;
            {
                std::lock_guard<std::mutex> lock(online::g_race_room_mu);
                const uint64_t now_ms = online::SteadyNowMs();
                bool room_arcade = false;
                int8_t launch_city = -1;
                int16_t launch_loc = -1;
                auto lit = online::g_race_lobbies.find(race_id);
                if (lit != online::g_race_lobbies.end()) {
                    launch_city = lit->second.city;
                    launch_loc = lit->second.loc_idx;
                }
                if (launch_loc < 0) {
                    auto mit = online::g_race_meta_cache.find(race_id);
                    if (mit != online::g_race_meta_cache.end()) {
                        launch_city = mit->second.first;
                        launch_loc = mit->second.second;
                    }
                }
                if (host_id == my_id) {
                    room_arcade = online::g_local_arcade_cheat.load(std::memory_order_relaxed);
                } else {
                    if (lit != online::g_race_lobbies.end() && lit->second.host_id == host_id) {
                        room_arcade = lit->second.arcade_mode;
                    }
                    auto afit = online::g_race_arcade_flags.find(race_id);
                    if (afit != online::g_race_arcade_flags.end() && afit->second.first == host_id) {
                        room_arcade = afit->second.second;
                    }
                }
                const bool disable_specials = online::AnyMemberUsesZoneLocked(ids, my_id);
                online::g_race_lobbies.erase(race_id);
                online::g_race_arcade_flags.erase(race_id);
                if (online::g_local_race_lobby_id == race_id) online::g_local_race_lobby_id = 0u;
                const bool duplicate =
                    (online::g_last_launched_race_id == race_id && now_ms < online::g_last_launched_ms + 8000ull);
                if (includes_me && !duplicate) {
                    online::g_pending_race_launch = online::PendingRaceLaunch{
                        race_id, host_id, ids, room_arcade, disable_specials, launch_city, launch_loc};
                    online::g_has_pending_race_launch = true;
                    online::g_last_launched_race_id = race_id;
                    online::g_last_launched_ms = now_ms;
                    launch_queued = true;
                } else if (includes_me && duplicate && disable_specials) {
                    if (online::g_has_pending_race_launch &&
                        online::g_pending_race_launch.race_id == race_id) {
                        online::g_pending_race_launch.disable_all_specials = true;
                    }
                    if (online::g_online_race_session_active.load(std::memory_order_acquire) &&
                        online::g_online_race_session_id.load(std::memory_order_relaxed) == race_id) {
                        online::g_online_race_session_disable_specials.store(true, std::memory_order_release);
                    }
                }
            }
            if (launch_queued) {
                online::PushLocalSystemChat("Race starting now!");
            }
        }
    } else if (msg.rfind("ERR unknown_command RACE_", 0) == 0) {
        // Older server without RACE_JOIN/RACE_LEAVE/RACE_START: seamlessly activate STATE peer fallback.
        const bool first_fallback = !online::g_use_state_race_fallback.exchange(true, std::memory_order_acq_rel);
        if (first_fallback) {
            online::LogNet("INFO", "RACE_ROOM", "Server lacks RACE_* commands; switching to STATE peer-sync fallback");
            uint16_t cur_rid = 0u;
            {
                std::lock_guard<std::mutex> lock(online::g_race_room_mu);
                cur_rid = online::g_local_race_lobby_id;
            }
            if (cur_rid != 0u) {
                const uint32_t my_id = online::PlayerId();
                online::SendText("STATE RL_JOIN " + std::to_string(cur_rid) + " " +
                                 online::SanitizeWireNick(online::LocalNicknameSafe(), my_id));
            }
        }
    } else if (msg.rfind("STATE ", 0) == 0) {
        // Peer-replicated fallback protocol for race rooms over STATE <sender_pid> RL_*
        const char* p = msg.c_str() + 6;
        char* end1 = nullptr;
        const uint32_t sender_pid = static_cast<uint32_t>(std::strtoul(p, &end1, 10));
        if (sender_pid != 0u && end1 != nullptr) {
            while (*end1 == ' ' || *end1 == '\t') ++end1;
            const std::string sub(end1);
            if (sub.rfind("RL_JOIN ", 0) == 0) {
                char* e2 = nullptr;
                const unsigned rid_raw = static_cast<unsigned>(std::strtoul(sub.c_str() + 8, &e2, 10));
                if (rid_raw > 0u && rid_raw <= 0xFFFFu && e2 != nullptr) {
                    while (*e2 == ' ' || *e2 == '\t') ++e2;
                    std::string nick = online::DecodeWireNick(e2);
                    if (nick.empty()) nick = "Player " + std::to_string(sender_pid);
                    const uint16_t race_id = static_cast<uint16_t>(rid_raw);
                    std::string sync_reply;
                    {
                        std::lock_guard<std::mutex> lock(online::g_race_room_mu);
                        online::RemovePeerFromRaceLobbiesLocked(sender_pid);
                        auto& entry = online::g_race_lobbies[race_id];
                        if (entry.members.empty()) {
                            entry.race_id = race_id;
                            entry.host_id = sender_pid;
                        }
                        bool found = false;
                        for (const auto& m : entry.members) {
                            if (m.player_id == sender_pid) {
                                found = true;
                                break;
                            }
                        }
                        if (!found && entry.members.size() < 8u) {
                            entry.members.push_back(online::RaceRoomMember{sender_pid, nick});
                        }
                        entry.updated_ms = online::SteadyNowMs();
                        if (entry.host_id == online::PlayerId()) {
                            sync_reply = "STATE RL_SYNC " + std::to_string(race_id) + " " +
                                         std::to_string(entry.host_id) + " " +
                                         online::FormatLobbyMembersCsv(entry.members);
                        }
                    }
                    if (!sync_reply.empty()) online::SendText(sync_reply);
                }
            } else if (sub.rfind("RL_LEAVE ", 0) == 0) {
                online::RemovePeerFromRaceLobbies(sender_pid);
            } else if (sub.rfind("RL_SYNC ", 0) == 0) {
                char* e2 = nullptr;
                const unsigned rid_raw = static_cast<unsigned>(std::strtoul(sub.c_str() + 8, &e2, 10));
                char* e3 = nullptr;
                const uint32_t host_id = e2 ? static_cast<uint32_t>(std::strtoul(e2, &e3, 10)) : 0u;
                if (rid_raw > 0u && rid_raw <= 0xFFFFu && e3 != nullptr) {
                    while (*e3 == ' ' || *e3 == '\t') ++e3;
                    std::vector<online::RaceRoomMember> members;
                    online::ParseLobbyMembersCsv(e3, members);
                    if (!members.empty()) {
                        const uint16_t race_id = static_cast<uint16_t>(rid_raw);
                        std::lock_guard<std::mutex> lock(online::g_race_room_mu);
                        bool arcade_mode = false;
                        int8_t city = -1;
                        int16_t loc_idx = -1;
                        auto prev_it = online::g_race_lobbies.find(race_id);
                        if (prev_it != online::g_race_lobbies.end()) {
                            city = prev_it->second.city;
                            loc_idx = prev_it->second.loc_idx;
                            if (prev_it->second.host_id == host_id) {
                                arcade_mode = prev_it->second.arcade_mode;
                            }
                        }
                        auto af_it = online::g_race_arcade_flags.find(race_id);
                        if (af_it != online::g_race_arcade_flags.end() && af_it->second.first == host_id) {
                            arcade_mode = af_it->second.second;
                        }
                        auto mit = online::g_race_meta_cache.find(race_id);
                        if (mit != online::g_race_meta_cache.end() && loc_idx < 0) {
                            city = mit->second.first;
                            loc_idx = mit->second.second;
                        }
                        online::RaceLobbyEntry e{};
                        e.race_id = race_id;
                        e.host_id = host_id;
                        e.members = std::move(members);
                        e.updated_ms = online::SteadyNowMs();
                        e.arcade_mode = arcade_mode;
                        e.city = city;
                        e.loc_idx = loc_idx;
                        online::g_race_lobbies[race_id] = std::move(e);
                    }
                }
            } else if (sub.rfind("RL_ARCADE ", 0) == 0) {
                char* e2 = nullptr;
                const unsigned rid_raw = static_cast<unsigned>(std::strtoul(sub.c_str() + 10, &e2, 10));
                if (rid_raw > 0u && rid_raw <= 0xFFFFu && e2 != nullptr) {
                    const uint16_t race_id = static_cast<uint16_t>(rid_raw);
                    const bool enabled = (std::strtoul(e2, nullptr, 10) != 0u);
                    std::lock_guard<std::mutex> lock(online::g_race_room_mu);
                    online::g_race_arcade_flags[race_id] = {sender_pid, enabled};
                    auto it = online::g_race_lobbies.find(race_id);
                    if (it != online::g_race_lobbies.end() && it->second.host_id == sender_pid) {
                        it->second.arcade_mode = enabled;
                    }
                }
            } else if (sub.rfind("RL_META ", 0) == 0) {
                char* e2 = nullptr;
                const unsigned rid_raw = static_cast<unsigned>(std::strtoul(sub.c_str() + 8, &e2, 10));
                char* e3 = nullptr;
                const long city_raw = e2 ? std::strtol(e2, &e3, 10) : -1;
                const long loc_raw = e3 ? std::strtol(e3, nullptr, 10) : -1;
                if (rid_raw > 0u && rid_raw <= 0xFFFFu && city_raw >= 0 && city_raw < 8 && loc_raw >= 0 && loc_raw < 32767) {
                    const uint16_t race_id = static_cast<uint16_t>(rid_raw);
                    const int8_t city = static_cast<int8_t>(city_raw);
                    const int16_t loc_idx = static_cast<int16_t>(loc_raw);
                    std::lock_guard<std::mutex> lock(online::g_race_room_mu);
                    online::g_race_meta_cache[race_id] = {city, loc_idx};
                    auto it = online::g_race_lobbies.find(race_id);
                    if (it != online::g_race_lobbies.end()) {
                        it->second.city = city;
                        it->second.loc_idx = loc_idx;
                    }
                }
            } else if (sub.rfind("RL_SPEC ", 0) == 0) {
                char* e2 = nullptr;
                const unsigned rid_raw = static_cast<unsigned>(std::strtoul(sub.c_str() + 8, &e2, 10));
                if (rid_raw > 0u && rid_raw <= 0xFFFFu && e2 != nullptr) {
                    const bool has_zone = (std::strtoul(e2, nullptr, 10) != 0u);
                    std::lock_guard<std::mutex> lock(online::g_race_room_mu);
                    online::g_peer_zone_flags[sender_pid] = has_zone;
                    if (has_zone &&
                        online::g_online_race_session_active.load(std::memory_order_acquire) &&
                        online::g_online_race_session_id.load(std::memory_order_relaxed) == static_cast<uint16_t>(rid_raw) &&
                        online::g_online_race_member_ids.find(sender_pid) != online::g_online_race_member_ids.end()) {
                        online::g_online_race_session_disable_specials.store(true, std::memory_order_release);
                    }
                }
            } else if (sub.rfind("RL_LOADED ", 0) == 0) {
                const unsigned rid_raw = static_cast<unsigned>(std::strtoul(sub.c_str() + 10, nullptr, 10));
                if (rid_raw > 0u && rid_raw <= 0xFFFFu) {
                    std::lock_guard<std::mutex> lock(online::g_race_room_mu);
                    if (online::g_online_race_session_active.load(std::memory_order_acquire) &&
                        online::g_online_race_session_id.load(std::memory_order_relaxed) == static_cast<uint16_t>(rid_raw)) {
                        online::g_race_loaded_peers.insert(sender_pid);
                    }
                }
            } else if (sub.rfind("RL_READY ", 0) == 0) {
                const unsigned rid_raw = static_cast<unsigned>(std::strtoul(sub.c_str() + 9, nullptr, 10));
                if (rid_raw > 0u && rid_raw <= 0xFFFFu) {
                    std::lock_guard<std::mutex> lock(online::g_race_room_mu);
                    if (online::g_online_race_session_active.load(std::memory_order_acquire) &&
                        online::g_online_race_session_id.load(std::memory_order_relaxed) == static_cast<uint16_t>(rid_raw)) {
                        online::g_race_preview_ready_peers.insert(sender_pid);
                    }
                }
            } else if (sub.rfind("RL_FINISH ", 0) == 0) {
                char* e2 = nullptr;
                const unsigned rid_raw = static_cast<unsigned>(std::strtoul(sub.c_str() + 10, &e2, 10));
                const uint32_t finish_ms = e2 ? static_cast<uint32_t>(std::strtoul(e2, nullptr, 10)) : 0u;
                if (rid_raw > 0u && rid_raw <= 0xFFFFu && finish_ms > 0u) {
                    std::string sender_nick = "Player " + std::to_string(sender_pid);
                    {
                        std::lock_guard<std::mutex> plock(online::g_mu);
                        auto nit = online::g_peer_names.find(sender_pid);
                        if (nit != online::g_peer_names.end() && !nit->second.empty()) {
                            sender_nick = nit->second;
                        }
                    }
                    std::lock_guard<std::mutex> lock(online::g_race_room_mu);
                    if (online::g_online_race_session_active.load(std::memory_order_acquire) &&
                        online::g_online_race_session_id.load(std::memory_order_relaxed) == static_cast<uint16_t>(rid_raw)) {
                        online::RecordAndAnnounceRaceFinishLocked(sender_pid, sender_nick, finish_ms);
                    }
                }
            } else if (sub.rfind("ROOM_TRAFFIC ", 0) == 0) {
                const bool host_nt = (std::strtoul(sub.c_str() + 13, nullptr, 10) != 0u);
                if (!online::IsBotAuthority()) {
                    online::g_host_no_traffic_val.store(host_nt, std::memory_order_relaxed);
                    online::g_host_no_traffic_valid.store(true, std::memory_order_release);
                }
            } else if (sub.rfind("RL_START ", 0) == 0) {
                char* e2 = nullptr;
                const unsigned rid_raw = static_cast<unsigned>(std::strtoul(sub.c_str() + 9, &e2, 10));
                char* e3 = nullptr;
                const uint32_t host_id = e2 ? static_cast<uint32_t>(std::strtoul(e2, &e3, 10)) : 0u;
                if (rid_raw > 0u && rid_raw <= 0xFFFFu && e3 != nullptr) {
                    const uint16_t race_id = static_cast<uint16_t>(rid_raw);
                    while (*e3 == ' ' || *e3 == '\t') ++e3;
                    std::vector<uint32_t> ids;
                    std::string rest_str(e3);
                    bool host_disable_specials = false;
                    const size_t sp_pos = rest_str.find(' ');
                    std::string csv = rest_str;
                    if (sp_pos != std::string::npos) {
                        csv = rest_str.substr(0, sp_pos);
                        host_disable_specials = (std::strtoul(rest_str.c_str() + sp_pos + 1, nullptr, 10) != 0u);
                    }
                    size_t pos = 0;
                    while (pos < csv.size()) {
                        size_t comma = csv.find(',', pos);
                        if (comma == std::string::npos) comma = csv.size();
                        const uint32_t pid = static_cast<uint32_t>(std::strtoul(csv.substr(pos, comma - pos).c_str(), nullptr, 10));
                        if (pid != 0u) ids.push_back(pid);
                        pos = (comma < csv.size()) ? (comma + 1) : csv.size();
                    }
                    const uint32_t my_id = online::PlayerId();
                    bool includes_me = false;
                    for (uint32_t pid : ids) {
                        if (pid == my_id) {
                            includes_me = true;
                            break;
                        }
                    }
                    bool launch_queued = false;
                    {
                        std::lock_guard<std::mutex> lock(online::g_race_room_mu);
                        const uint64_t now_ms = online::SteadyNowMs();
                        bool room_arcade = false;
                        int8_t launch_city = -1;
                        int16_t launch_loc = -1;
                        auto lit = online::g_race_lobbies.find(race_id);
                        if (lit != online::g_race_lobbies.end()) {
                            launch_city = lit->second.city;
                            launch_loc = lit->second.loc_idx;
                            if (lit->second.host_id == host_id) {
                                room_arcade = lit->second.arcade_mode;
                            }
                        }
                        if (launch_loc < 0) {
                            auto mit = online::g_race_meta_cache.find(race_id);
                            if (mit != online::g_race_meta_cache.end()) {
                                launch_city = mit->second.first;
                                launch_loc = mit->second.second;
                            }
                        }
                        auto afit = online::g_race_arcade_flags.find(race_id);
                        if (afit != online::g_race_arcade_flags.end() && afit->second.first == host_id) {
                            room_arcade = afit->second.second;
                        }
                        const bool disable_specials =
                            host_disable_specials || online::AnyMemberUsesZoneLocked(ids, my_id);
                        online::g_race_lobbies.erase(race_id);
                        online::g_race_arcade_flags.erase(race_id);
                        if (online::g_local_race_lobby_id == race_id) online::g_local_race_lobby_id = 0u;
                        const bool duplicate =
                            (online::g_last_launched_race_id == race_id && now_ms < online::g_last_launched_ms + 8000ull);
                        if (includes_me && !duplicate) {
                            online::g_pending_race_launch = online::PendingRaceLaunch{
                                race_id, host_id, ids, room_arcade, disable_specials, launch_city, launch_loc};
                            online::g_has_pending_race_launch = true;
                            online::g_last_launched_race_id = race_id;
                            online::g_last_launched_ms = now_ms;
                            launch_queued = true;
                        } else if (includes_me && duplicate && disable_specials) {
                            if (online::g_has_pending_race_launch &&
                                online::g_pending_race_launch.race_id == race_id) {
                                online::g_pending_race_launch.disable_all_specials = true;
                            }
                            if (online::g_online_race_session_active.load(std::memory_order_acquire) &&
                                online::g_online_race_session_id.load(std::memory_order_relaxed) == race_id) {
                                online::g_online_race_session_disable_specials.store(true, std::memory_order_release);
                            }
                        }
                    }
                    if (launch_queued) {
                        online::PushLocalSystemChat("Race starting now!");
                    }
                }
            } else if (sub.rfind("QCHAT ", 0) == 0) {
                std::string rest = sub.substr(6);
                const size_t sp = rest.find(' ');
                if (sp != std::string::npos && sp + 1u < rest.size()) {
                    std::string sender = online::DecodeWireNick(rest.substr(0, sp));
                    std::string chat_text = rest.substr(sp + 1u);
                    if (sender.empty()) {
                        std::lock_guard<std::mutex> clock(online::g_cruise_mu);
                        auto nit = online::g_peer_names.find(sender_pid);
                        sender = (nit != online::g_peer_names.end() && !nit->second.empty())
                                     ? nit->second
                                     : ("Player " + std::to_string(sender_pid));
                    }
                    if (!chat_text.empty()) {
                        std::lock_guard<std::mutex> lock(online::g_chat_mu);
                        online::PushChatLocked(sender_pid, std::move(sender), std::move(chat_text), false);
                    }
                }
            }
        }
    } else if (msg.rfind("CHAT ", 0) == 0) {
        const char* p = msg.c_str() + 5;
        char* end = nullptr;
        const uint32_t sender_pid = static_cast<uint32_t>(std::strtoul(p, &end, 10));
        if (sender_pid != 0u && end != nullptr) {
            while (*end == ' ' || *end == '\t') ++end;
            std::string rest(end);
            std::string known_nick;
            if (sender_pid == online::PlayerId()) {
                known_nick = online::LocalNicknameSafe();
            } else {
                std::lock_guard<std::mutex> clock(online::g_cruise_mu);
                auto nit = online::g_peer_names.find(sender_pid);
                if (nit != online::g_peer_names.end()) known_nick = nit->second;
            }
            std::string sender;
            std::string chat_text;
            if (!known_nick.empty() && rest.size() > known_nick.size() + 1u &&
                rest.compare(0, known_nick.size(), known_nick) == 0 && rest[known_nick.size()] == ' ') {
                sender = known_nick;
                chat_text = rest.substr(known_nick.size() + 1u);
            } else {
                const size_t sp = rest.find(' ');
                if (sp != std::string::npos && sp + 1u < rest.size()) {
                    sender = online::DecodeWireNick(rest.substr(0, sp));
                    chat_text = rest.substr(sp + 1u);
                } else {
                    sender = known_nick.empty() ? ("Player " + std::to_string(sender_pid)) : known_nick;
                    chat_text = rest;
                }
            }
            if (!chat_text.empty()) {
                std::lock_guard<std::mutex> lock(online::g_chat_mu);
                online::PushChatLocked(sender_pid, std::move(sender), std::move(chat_text), false);
            }
        }
    }
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_OnlineClient_nativeOnOnlineBinary(
    JNIEnv* env, jclass, jbyteArray data) {
    if (!data) return;
    const jsize len = env->GetArrayLength(data);
    if (len < static_cast<jsize>(online::kCompactPoseBytes)) return;

    const jsize copy_len = std::min<jsize>(len, static_cast<jsize>(online::kVehiclePacketV2Bytes));
    uint8_t buf[online::kVehiclePacketV2Bytes]{};
    env->GetByteArrayRegion(data, 0, copy_len, reinterpret_cast<jbyte*>(buf));

    const bool is_compact = (copy_len >= static_cast<jsize>(online::kCompactPoseBytes)) &&
                            (std::memcmp(buf, online::kCompactPoseMagic, 4) == 0);
    const bool is_legacy = (copy_len >= static_cast<jsize>(online::kVehiclePacketV1Bytes)) &&
                           (std::memcmp(buf, online::kPacketMagic, 4) == 0);
    if (!is_compact && !is_legacy) return;

    uint32_t pid = 0u;
    uint32_t city_id = 0u;
    float mat34[12]{};
    float safe_speed = 0.0f;
    bool has_v2 = false;
    float vel[3]{};
    float yaw_rate = 0.0f;
    float steer = 0.0f;
    uint32_t visual_flags = 0u;
    bool has_seq = false;
    uint32_t pkt_seq = 0u;

    if (is_compact) {
        pid = online::ReadU32LE(buf + 4);
        city_id = static_cast<uint32_t>(buf[8]);
        const int8_t steer_i8 = static_cast<int8_t>(buf[9]);
        const float speed = static_cast<float>(online::ReadI16LE(buf + 10)) * 0.01f;
        const float pos[3] = {
            online::ReadF32LE(buf + 12),
            online::ReadF32LE(buf + 16),
            online::ReadF32LE(buf + 20),
        };
        if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2])) return;
        const float q[4] = {
            static_cast<float>(online::ReadI16LE(buf + 24)) / 32767.0f,
            static_cast<float>(online::ReadI16LE(buf + 26)) / 32767.0f,
            static_cast<float>(online::ReadI16LE(buf + 28)) / 32767.0f,
            static_cast<float>(online::ReadI16LE(buf + 30)) / 32767.0f,
        };
        online::QuatToMat34(q, pos, mat34);
        safe_speed = std::isfinite(speed) ? std::clamp(speed, -120.0f, 160.0f) : 0.0f;
        vel[0] = std::clamp(static_cast<float>(online::ReadI16LE(buf + 32)) * 0.01f, -160.0f, 160.0f);
        vel[1] = std::clamp(static_cast<float>(online::ReadI16LE(buf + 34)) * 0.01f, -80.0f, 80.0f);
        vel[2] = std::clamp(static_cast<float>(online::ReadI16LE(buf + 36)) * 0.01f, -160.0f, 160.0f);
        yaw_rate = std::clamp(static_cast<float>(online::ReadI16LE(buf + 38)) * 0.001f, -6.0f, 6.0f);
        steer = std::clamp(static_cast<float>(steer_i8) / 127.0f, -1.0f, 1.0f);
        visual_flags = online::ReadU32LE(buf + 40);
        pkt_seq = online::ReadU32LE(buf + 44);
        has_v2 = true;
        has_seq = (pkt_seq != 0u);
    } else {
        pid = online::ReadU32LE(buf + 4);
        city_id = online::ReadU32LE(buf + 8);
        for (int i = 0; i < 12; ++i) {
            mat34[i] = online::ReadF32LE(buf + 12 + i * 4);
            if (!std::isfinite(mat34[i])) return;
        }
        const float speed = online::ReadF32LE(buf + 60);
        safe_speed = std::isfinite(speed) ? std::clamp(speed, -120.0f, 160.0f) : 0.0f;

        has_v2 = (copy_len >= static_cast<jsize>(online::kVehiclePacketV2Bytes));
        if (has_v2) {
            vel[0] = online::ReadF32LE(buf + 64);
            vel[1] = online::ReadF32LE(buf + 68);
            vel[2] = online::ReadF32LE(buf + 72);
            yaw_rate = online::ReadF32LE(buf + 76);
            steer = online::ReadF32LE(buf + 80);
            visual_flags = online::ReadU32LE(buf + 84);
            if (!std::isfinite(vel[0]) || !std::isfinite(vel[1]) || !std::isfinite(vel[2]) ||
                !std::isfinite(yaw_rate) || !std::isfinite(steer)) {
                has_v2 = false;
            } else {
                vel[0] = std::clamp(vel[0], -160.0f, 160.0f);
                vel[1] = std::clamp(vel[1], -80.0f, 80.0f);
                vel[2] = std::clamp(vel[2], -160.0f, 160.0f);
                yaw_rate = std::clamp(yaw_rate, -6.0f, 6.0f);
                steer = std::clamp(steer, -1.0f, 1.0f);
            }
        }
    }

    if (pid == 0u || pid == online::PlayerId()) return;

    const float cur_yaw = online::YawFromMat34(mat34);
    const uint64_t now_ms = online::SteadyNowMs();
    bool first_seen = false;
    {
        std::lock_guard<std::mutex> lock(online::g_cruise_mu);
        ++online::g_rx_packets;
        online::g_rx_bytes += static_cast<uint64_t>(len);
        auto it = online::g_peers.find(pid);
        if (it == online::g_peers.end()) {
            first_seen = true;
            online::RemotePeer np{};
            np.player_id = pid;
            np.city_id = city_id;
            std::memcpy(np.mat34, mat34, sizeof(np.mat34));
            np.speed_mps = safe_speed;
            if (has_v2) {
                std::memcpy(np.vel, vel, sizeof(vel));
                np.yaw_rate = yaw_rate;
                np.steer = steer;
                np.visual_flags = visual_flags;
                np.has_v2_kinematics = true;
            } else {
                // Estimate initial velocity vector from forward (-c) * speed for legacy 64B packets
                np.vel[0] = -mat34[6] * safe_speed;
                np.vel[1] = -mat34[7] * safe_speed;
                np.vel[2] = -mat34[8] * safe_speed;
                np.yaw_rate = 0.0f;
                np.steer = 0.0f;
                np.visual_flags = online::PackVehicleVisualFlags(
                    false, false, false, false, 0.0f, safe_speed > 1.0f ? 0.5f : 0.0f);
                np.has_v2_kinematics = false;
            }
            np.prev_pos[0] = mat34[9];
            np.prev_pos[1] = mat34[10];
            np.prev_pos[2] = mat34[11];
            np.prev_yaw = cur_yaw;
            np.prev_speed = safe_speed;
            np.prev_rx_ms = now_ms;
            np.last_rx_ms = now_ms;
            np.rx_packets = 1u;
            np.last_rx_seq = pkt_seq;
            np.has_rx_seq = has_seq;
            online::g_peers[pid] = np;
        } else {
            auto& p = it->second;
            // Drop stale out-of-order UDP packets (allow reset if >2s gap or sender restarted seq).
            if (has_seq && p.has_rx_seq && (now_ms <= p.last_rx_ms + 2000ull)) {
                const int32_t diff = static_cast<int32_t>(pkt_seq - p.last_rx_seq);
                if (diff <= 0 && diff > -10000) {
                    return;
                }
            }
            if (has_seq) {
                p.last_rx_seq = pkt_seq;
                p.has_rx_seq = true;
            }
            const float pkt_dt = (now_ms > p.last_rx_ms)
                                     ? std::clamp(static_cast<float>(now_ms - p.last_rx_ms) * 0.001f, 0.015f, 0.5f)
                                     : 0.05f;
            if (has_v2) {
                std::memcpy(p.vel, vel, sizeof(vel));
                p.yaw_rate = yaw_rate;
                p.steer = steer;
                p.visual_flags = visual_flags;
                p.has_v2_kinematics = true;
            } else {
                // Smoothly synthesize velocity, yaw rate, steering, and brake state for legacy 64B packets
                const float dx = mat34[9] - p.mat34[9];
                const float dy = mat34[10] - p.mat34[10];
                const float dz = mat34[11] - p.mat34[11];
                const float dist_sq = dx * dx + dy * dy + dz * dz;
                if (dist_sq < 625.0f) {
                    const float est_vx = std::clamp(dx / pkt_dt, -150.0f, 150.0f);
                    const float est_vy = std::clamp(dy / pkt_dt, -60.0f, 60.0f);
                    const float est_vz = std::clamp(dz / pkt_dt, -150.0f, 150.0f);
                    p.vel[0] = p.vel[0] * 0.35f + est_vx * 0.65f;
                    p.vel[1] = p.vel[1] * 0.35f + est_vy * 0.65f;
                    p.vel[2] = p.vel[2] * 0.35f + est_vz * 0.65f;
                    const float dyaw = online::WrapAngleRad(cur_yaw - p.prev_yaw);
                    const float est_yr = std::clamp(dyaw / pkt_dt, -4.0f, 4.0f);
                    p.yaw_rate = p.yaw_rate * 0.4f + est_yr * 0.6f;
                    p.steer = std::clamp(-p.yaw_rate * 0.55f, -1.0f, 1.0f);
                } else {
                    p.vel[0] = -mat34[6] * safe_speed;
                    p.vel[1] = -mat34[7] * safe_speed;
                    p.vel[2] = -mat34[8] * safe_speed;
                    p.yaw_rate = 0.0f;
                    p.steer = 0.0f;
                }
                const float decel = (p.prev_speed - safe_speed) / pkt_dt;
                const bool braking = (decel > 3.5f && safe_speed > 0.5f) ||
                                     (std::fabs(safe_speed) < 0.25f && dist_sq < 0.01f);
                const float brake_amt = braking ? std::clamp(decel / 12.0f, 0.35f, 1.0f) : 0.0f;
                const float throt_amt = (!braking && safe_speed > 1.0f) ? 0.65f : 0.0f;
                p.visual_flags = online::PackVehicleVisualFlags(braking, false, false, false, brake_amt, throt_amt);
                p.has_v2_kinematics = false;
            }
            p.prev_pos[0] = p.mat34[9];
            p.prev_pos[1] = p.mat34[10];
            p.prev_pos[2] = p.mat34[11];
            p.prev_yaw = cur_yaw;
            p.prev_speed = safe_speed;
            p.prev_rx_ms = p.last_rx_ms;
            p.city_id = city_id;
            std::memcpy(p.mat34, mat34, sizeof(p.mat34));
            p.speed_mps = safe_speed;
            p.last_rx_ms = now_ms;
            ++p.rx_packets;
        }
    }

    if (first_seen) {
        online::LogNet("RX", "PEER",
                       "Discovered remote player #%u in %s(%u) at pos=(%.1f, %.1f, %.1f)",
                       pid, online::CityNameForId(city_id), city_id,
                       mat34[9], mat34[10], mat34[11]);
    }
}
