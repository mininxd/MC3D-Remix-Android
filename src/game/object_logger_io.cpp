#include "game/object_logger_io.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <unordered_map>
#include <unordered_set>

#include "core/log.h"

namespace game {
namespace objlog {
namespace detail {

namespace {

constexpr size_t kMaxRegistryEntries = 8192;
constexpr size_t kMaxPersistedKeys = 131072;
constexpr uint32_t kFlushIntervalLines = 16;

std::mutex g_io_mu;
std::FILE* g_fp = nullptr;
bool g_open_attempted = false;
uint32_t g_pending_flush = 0;

std::unordered_map<uint32_t, std::string> g_model_names;
std::unordered_map<uint32_t, std::string> g_tex_names;
std::unordered_map<uint32_t, std::string> g_texdata_names;
std::unordered_set<uint64_t> g_persisted_keys;

bool IsHexDigit(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool MatchesTransientKeyAt(const char* body, size_t pos, size_t& out_key_len, bool& out_prog_only) {
    out_prog_only = false;
    if (pos > 0u) {
        const char prev = body[pos - 1u];
        if (prev != ' ' && prev != '[' && prev != '(' && prev != ',') return false;
    }
    static constexpr const char* kKeys[] = {
        "obj=", "gfx=", "d3d=", "data=", "aux=", "rsc=", "arr=",
        "vb0=", "ib=", "va=", "d=", "pal=", "ps=",
    };
    for (const char* k : kKeys) {
        const size_t klen = std::strlen(k);
        if (std::strncmp(body + pos, k, klen) == 0 &&
            body[pos + klen] == '0' && (body[pos + klen + 1u] == 'x' || body[pos + klen + 1u] == 'X')) {
            out_key_len = klen;
            return true;
        }
    }
    // Strip vs=0x... only for shader program handles "(prog,...)", keeping stable FVF codes "(fvf,...)".
    if (std::strncmp(body + pos, "vs=0x", 5u) == 0 || std::strncmp(body + pos, "vs=0X", 5u) == 0) {
        out_key_len = 3u;
        out_prog_only = true;
        return true;
    }
    return false;
}

// Computes an address-independent 64-bit FNV-1a hash of a log line body starting at "[SECTION]".
// Stripping transient Xbox RAM pointers ensures identical objects/textures/draws/anomalies are
// recognized across restarts even when heap allocations move.
uint64_t HashDetectionBody(const char* body) {
    uint64_t h = 0xCBF29CE484222325ull;
    auto mix = [&](unsigned char ch) {
        h ^= static_cast<uint64_t>(ch);
        h *= 0x100000001B3ull;
    };
    if (!body) return h;

    const size_t len = std::strlen(body);
    size_t i = 0u;
    while (i < len) {
        size_t klen = 0u;
        bool prog_only = false;
        if (MatchesTransientKeyAt(body, i, klen, prog_only)) {
            size_t hex_end = i + klen + 2u;
            while (hex_end < len && IsHexDigit(body[hex_end])) ++hex_end;
            const bool strip_hex = !prog_only || std::strncmp(body + hex_end, "(prog", 5u) == 0;
            if (strip_hex && hex_end > i + klen + 2u) {
                for (size_t k = 0u; k < klen; ++k) mix(static_cast<unsigned char>(body[i + k]));
                mix('*');
                i = hex_end;
                continue;
            }
        }
        if (std::strncmp(body + i, "paged_tex_", 10u) == 0) {
            size_t hex_end = i + 10u;
            while (hex_end < len && IsHexDigit(body[hex_end])) ++hex_end;
            if (hex_end > i + 10u) {
                for (size_t k = 0u; k < 10u; ++k) mix(static_cast<unsigned char>(body[i + k]));
                mix('*');
                i = hex_end;
                continue;
            }
        }
        mix(static_cast<unsigned char>(body[i]));
        ++i;
    }
    return h;
}

bool IsSummarySection(const char* body) {
    return std::strncmp(body, "[SUMMARY]", 9u) == 0 ||
           std::strncmp(body, "[AUDIO_SUMMARY]", 15u) == 0 ||
           std::strncmp(body, "[RENDER_SUMMARY]", 16u) == 0 ||
           std::strncmp(body, "[ONLINE_SUMMARY]", 16u) == 0;
}

void SeedPersistedKeysLocked(std::FILE* fp) {
    if (!fp) return;
    std::fseek(fp, 0, SEEK_SET);
    char line[2048];
    while (std::fgets(line, sizeof(line), fp) != nullptr) {
        size_t len = std::strlen(line);
        const bool complete = (len == 0u || line[len - 1u] == '\n');
        if (!complete) {
            int ch;
            while ((ch = std::fgetc(fp)) != EOF && ch != '\n') {}
        }
        while (len > 0u && (line[len - 1u] == '\n' || line[len - 1u] == '\r')) {
            line[--len] = '\0';
        }
        if (len < 16u || line[0] != '[') continue;

        // Format: "[   42.750] [LEVEL ] [SECTION] ..."
        const char* p = std::strstr(line, "] [");
        if (!p) continue;
        p = std::strstr(p + 3u, "] [");
        if (!p) continue;
        const char* body = p + 2u;  // points to "[SECTION] ..."
        if (body[0] != '[' || IsSummarySection(body)) continue;

        if (g_persisted_keys.size() < kMaxPersistedKeys) {
            g_persisted_keys.insert(HashDetectionBody(body));
        }
    }
    std::clearerr(fp);
    std::fseek(fp, 0, SEEK_END);
}

void PutBounded(std::unordered_map<uint32_t, std::string>& map, uint32_t key, const char* name) {
    if (!key || !name || !name[0]) return;
    if (map.size() >= kMaxRegistryEntries && map.find(key) == map.end()) return;
    map[key] = name;
}

}  // namespace

std::mutex& IoMutex() { return g_io_mu; }

void EnsureOpenLocked() {
    if (g_fp || g_open_attempted) return;
    g_open_attempted = true;

    const char* candidates[] = {
        "/sdcard/mc3dr/object_logs.txt",
        "/storage/emulated/0/mc3dr/object_logs.txt",
        "object_logs.txt",
    };
    const char* chosen = nullptr;
    bool can_read_existing = false;
    for (const char* path : candidates) {
        g_fp = std::fopen(path, "a+");
        if (g_fp) {
            chosen = path;
            can_read_existing = true;
            break;
        }
        g_fp = std::fopen(path, "a");
        if (g_fp) {
            chosen = path;
            break;
        }
    }
    if (!g_fp) {
        LOGE("object_logs: failed to open object_logs.txt for writing");
        return;
    }

    std::fseek(g_fp, 0, SEEK_END);
    const long existing_bytes = std::ftell(g_fp);
    if (existing_bytes > 0L && can_read_existing) {
        SeedPersistedKeysLocked(g_fp);
    }
    if (existing_bytes <= 0L) {
        std::fprintf(g_fp, "=== MC3D-Remix Android 3D Object, Particle, Neon & Audio Accuracy Log ===\n");
        std::fprintf(g_fp, "# Format: [SSSSS.MMM] [LEVEL ] [SECTION] key=value ...\n");
        std::fprintf(g_fp, "# Levels: [INFO  ] asset/summary  [OK    ] clean draw  [WARN  ] minor  [ERROR ] broken draw  [DANGER] critical\n");
        std::fprintf(g_fp, "# Sections: [LOAD_MOD] [LOAD_TEX] [PAGE_TEX] [PAGE_SHDR] [OBJ3D] [UI2D] [NEON] [PARTICLE] [RENDER_AUDIT] [AUDIO_VOICE] [AUDIO_PITCH] [AUDIO_WARN] [AUDIO_ERROR] [ONLINE_EVENT] [ONLINE_WARN] [SUMMARY] [RENDER_SUMMARY] [AUDIO_SUMMARY] [ONLINE_SUMMARY]\n");
        std::fprintf(g_fp, "# Filter examples: grep '\\[NEON' / grep '\\[PARTICLE' / grep '\\[AUDIO' / grep '\\[ERROR' / grep '\\[WARN'\n\n");
    }

    const std::time_t now = std::time(nullptr);
    std::tm tm_buf{};
    char ts[32] = "unknown-time";
    if (localtime_r(&now, &tm_buf)) {
        std::strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_buf);
    }
    std::fprintf(g_fp, "\n=== SESSION START %s (dedup=%zu existing) ===\n", ts, g_persisted_keys.size());
    std::fflush(g_fp);
    LOGR("[OK] object_logs: opened %s (append mode, dedup=%zu existing detections skipped)",
         chosen, g_persisted_keys.size());
}

void WriteRawBodyLocked(logfmt::Severity lv, bool flush_now, const char* body) {
    if (!g_fp || !body) return;
    char prefix[32];
    logfmt::FormatPrefix(lv, prefix, sizeof(prefix));
    std::fputs(prefix, g_fp);
    std::fputs(body, g_fp);
    std::fputc('\n', g_fp);
    ++g_pending_flush;
    if (flush_now || g_pending_flush >= kFlushIntervalLines) {
        std::fflush(g_fp);
        g_pending_flush = 0;
    }
}

void WriteLineVLocked(logfmt::Severity lv, bool flush_now, const char* fmt, va_list ap) {
    EnsureOpenLocked();
    if (!g_fp) return;
    char body[2048];
    std::vsnprintf(body, sizeof(body), fmt, ap);
    WriteRawBodyLocked(lv, flush_now, body);
}

void WriteLineLocked(logfmt::Severity lv, bool flush_now, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    WriteLineVLocked(lv, flush_now, fmt, ap);
    va_end(ap);
}

bool WriteUniqueLineLocked(logfmt::Severity lv, bool flush_now, const char* fmt, ...) {
    EnsureOpenLocked();
    if (!g_fp) return false;
    char body[2048];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);

    const uint64_t key = HashDetectionBody(body);
    if (g_persisted_keys.find(key) != g_persisted_keys.end()) {
        return false;
    }
    if (g_persisted_keys.size() < kMaxPersistedKeys) {
        g_persisted_keys.insert(key);
    }
    WriteRawBodyLocked(lv, flush_now, body);
    return true;
}

void WriteFormatted(logfmt::Severity lv, bool flush_now, const char* fmt, ...) {
    std::lock_guard<std::mutex> lk(g_io_mu);
    va_list ap;
    va_start(ap, fmt);
    WriteLineVLocked(lv, flush_now, fmt, ap);
    va_end(ap);
}

void RegisterModelLocked(uint32_t obj_va, const char* name) {
    PutBounded(g_model_names, obj_va, name);
}

void RegisterTextureLocked(uint32_t gfx_tex_va, uint32_t d3d_tex_va, uint32_t data_va, const char* name) {
    PutBounded(g_model_names, gfx_tex_va, name);
    PutBounded(g_tex_names, d3d_tex_va, name);
    PutBounded(g_texdata_names, data_va, name);
}

std::string LookupModelLocked(uint32_t obj_va, uint32_t vb0_va, uint32_t ib_va) {
    if (obj_va) {
        auto it = g_model_names.find(obj_va);
        if (it != g_model_names.end()) return it->second;
    }
    if (vb0_va) {
        auto it = g_model_names.find(vb0_va);
        if (it != g_model_names.end()) return it->second;
    }
    if (ib_va) {
        auto it = g_model_names.find(ib_va);
        if (it != g_model_names.end()) return it->second;
    }
    return {};
}

std::string LookupTextureLocked(uint32_t d3d_tex_va, uint32_t data_va) {
    if (d3d_tex_va) {
        auto it = g_tex_names.find(d3d_tex_va);
        if (it != g_tex_names.end()) return it->second;
    }
    if (data_va) {
        auto it = g_texdata_names.find(data_va);
        if (it != g_texdata_names.end()) return it->second;
    }
    return {};
}

bool InsertBoundedLocked(std::unordered_set<uint64_t>& set, uint64_t key, size_t cap) {
    if (set.find(key) != set.end()) return false;
    if (set.size() >= cap) return false;
    set.insert(key);
    return true;
}

size_t RegisteredModelCountLocked() { return g_model_names.size(); }
size_t RegisteredTextureCountLocked() { return g_tex_names.size() + g_texdata_names.size(); }

}  // namespace detail
}  // namespace objlog
}  // namespace game
