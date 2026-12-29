#include "game/mod_radio.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <random>
#include <thread>
#include <utility>

#include "audio/output.h"
#include "core/log.h"
#include "game/guest_mem_safe.h"
#include "game/mod_player.h"

#if !defined(MC3DR_MOD_HOST_TEST) && defined(__ANDROID__)
#include <fcntl.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaFormat.h>
#include <sys/stat.h>
#include <unistd.h>
#include "common/options.h"
#include "cpu/x86_ops.h"
#include "game/mod_hud.h"
#include "game/touch_context.h"
#include "host.h"
#endif

namespace game::mods::radio {
namespace {

namespace fs = std::filesystem;

constexpr size_t kMaxTracks = 2000u;
constexpr uint32_t kRingFrames = 65536u;  // ~1.36s @ 48 kHz stereo
constexpr uint32_t kRingMask = kRingFrames - 1u;

class StereoRing {
public:
    uint32_t AvailableRead() const {
        const uint64_t w = write_idx_.load(std::memory_order_acquire);
        const uint64_t r = read_idx_.load(std::memory_order_relaxed);
        return static_cast<uint32_t>(w - r);
    }

    uint32_t AvailableWrite() const {
        const uint64_t w = write_idx_.load(std::memory_order_relaxed);
        const uint64_t r = read_idx_.load(std::memory_order_acquire);
        return kRingFrames - static_cast<uint32_t>(w - r);
    }

    void Push(const float* lr_interleaved, uint32_t frames) {
        const uint64_t w = write_idx_.load(std::memory_order_relaxed);
        const uint32_t pos = static_cast<uint32_t>(w & kRingMask);
        const uint32_t first = std::min(frames, kRingFrames - pos);
        std::memcpy(storage_.data() + pos * 2u, lr_interleaved, first * 2u * sizeof(float));
        if (frames > first) {
            std::memcpy(storage_.data(), lr_interleaved + first * 2u, (frames - first) * 2u * sizeof(float));
        }
        write_idx_.store(w + frames, std::memory_order_release);
    }

    uint32_t PopMix(float* out, uint32_t out_channels, uint32_t frames, float gain) {
        const uint64_t w = write_idx_.load(std::memory_order_acquire);
        const uint64_t r = read_idx_.load(std::memory_order_relaxed);
        const uint32_t avail = static_cast<uint32_t>(w - r);
        const uint32_t count = std::min(frames, avail);
        if (count == 0u) return 0u;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t pos = static_cast<uint32_t>((r + i) & kRingMask);
            const float l = storage_[pos * 2u + 0u] * gain;
            const float r_ch = storage_[pos * 2u + 1u] * gain;
            float* dst = out + i * out_channels;
            dst[0] += l;
            if (out_channels > 1u) dst[1] += r_ch;
        }
        read_idx_.store(r + count, std::memory_order_release);
        return count;
    }

    void ClearFromProducer() {
        const uint64_t w = write_idx_.load(std::memory_order_relaxed);
        read_idx_.store(w, std::memory_order_release);
    }

    void RequestFlush() {
        flush_req_.store(true, std::memory_order_release);
    }

    void ConsumeFlushIfAny() {
        if (flush_req_.exchange(false, std::memory_order_acq_rel)) {
            const uint64_t w = write_idx_.load(std::memory_order_acquire);
            read_idx_.store(w, std::memory_order_release);
        }
    }

private:
    alignas(64) std::atomic<uint64_t> write_idx_{0};
    alignas(64) std::atomic<uint64_t> read_idx_{0};
    std::atomic<bool> flush_req_{false};
    std::array<float, kRingFrames * 2u> storage_{};
};

std::mutex g_mu;
std::condition_variable g_cv;
std::vector<TrackInfo> g_tracks;
std::string g_station_name = "Custom Radio";
std::string g_folder;
uint32_t g_current_idx = 0;  // 0-based index into g_tracks
bool g_shuffle = false;
bool g_hud_banner = true;
double g_elapsed_sec = 0.0;
double g_duration_sec = 0.0;

std::atomic<bool> g_active{false};
std::atomic<bool> g_playing{false};
std::atomic<bool> g_paused{false};
std::atomic<float> g_volume{1.0f};
std::atomic<float> g_music_volume{1.0f};
std::atomic<bool> g_mute_native{true};
std::atomic<bool> g_intercept_controls{true};
std::atomic<uint64_t> g_gen{1};
std::atomic<bool> g_track_event_pending{false};
std::atomic<bool> g_hud_pending{false};

std::atomic<bool> g_stop_worker{false};
std::thread g_worker;
StereoRing g_ring;

std::string LowerAscii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string DeriveTitle(const fs::path& p) {
    std::string stem = p.stem().string();
    if (stem.empty()) stem = p.filename().string();
    std::replace(stem.begin(), stem.end(), '_', ' ');
    return stem;
}

bool NaturalLess(const std::string& a, const std::string& b) {
    return LowerAscii(a) < LowerAscii(b);
}

bool IsUiAudioSuppressed() {
#if !defined(MC3DR_MOD_HOST_TEST) && defined(__ANDROID__)
    if (game::g_focus_paused.load(std::memory_order_relaxed)) return true;
    const auto& tel = game::Telemetry();
    const auto ctx = static_cast<game::UiContext>(
        tel.ui_context.load(std::memory_order_relaxed));
    return ctx != game::UiContext::Gameplay ||
           tel.in_game_pause.load(std::memory_order_relaxed) ||
           tel.in_city_map.load(std::memory_order_relaxed) ||
           tel.in_save_screen.load(std::memory_order_relaxed);
#else
    return false;
#endif
}

void SelectTrackLocked(uint32_t zero_idx, bool reset_elapsed = true) {
    if (g_tracks.empty()) {
        g_current_idx = 0;
        g_playing.store(false, std::memory_order_release);
        g_active.store(false, std::memory_order_release);
        return;
    }
    g_current_idx = zero_idx % static_cast<uint32_t>(g_tracks.size());
    if (reset_elapsed) {
        g_elapsed_sec = 0.0;
        g_duration_sec = 0.0;
    }
    g_gen.fetch_add(1u, std::memory_order_acq_rel);
    g_ring.RequestFlush();
    g_track_event_pending.store(true, std::memory_order_release);
    g_hud_pending.store(g_hud_banner, std::memory_order_release);
    g_cv.notify_all();
}

uint32_t PickNextIndexLocked(int dir) {
    const uint32_t count = static_cast<uint32_t>(g_tracks.size());
    if (count <= 1u) return 0u;
    if (g_shuffle) {
        static thread_local std::mt19937 rng{std::random_device{}()};
        std::uniform_int_distribution<uint32_t> dist(0u, count - 2u);
        uint32_t pick = dist(rng);
        if (pick >= g_current_idx) ++pick;
        return pick;
    }
    if (dir >= 0) return (g_current_idx + 1u) % count;
    return (g_current_idx + count - 1u) % count;
}

#if !defined(MC3DR_MOD_HOST_TEST) && defined(__ANDROID__)
struct UniqueFd {
    int fd = -1;
    ~UniqueFd() {
        if (fd >= 0) ::close(fd);
    }
};

void DecodeAndStreamTrack(const std::string& path, uint64_t my_gen, bool& out_completed_eof) {
    out_completed_eof = false;
    // Wait until active gameplay before opening files or spinning up AMediaCodec.
    while (!g_stop_worker.load(std::memory_order_acquire) &&
           g_gen.load(std::memory_order_acquire) == my_gen &&
           (!g_playing.load(std::memory_order_acquire) ||
            g_paused.load(std::memory_order_acquire) ||
            IsUiAudioSuppressed())) {
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    if (g_stop_worker.load(std::memory_order_acquire) ||
        g_gen.load(std::memory_order_acquire) != my_gen) {
        return;
    }
    UniqueFd ufd;
    ufd.fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (ufd.fd < 0) {
        LOGW("[WARN] mod_radio: cannot open '%s'", path.c_str());
        return;
    }
    struct stat st{};
    if (::fstat(ufd.fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0) {
        LOGW("[WARN] mod_radio: invalid file '%s'", path.c_str());
        return;
    }

    AMediaExtractor* ex = AMediaExtractor_new();
    if (!ex) return;

    AMediaCodec* codec = nullptr;
    auto cleanup = [&]() {
        if (codec) {
            AMediaCodec_stop(codec);
            AMediaCodec_delete(codec);
            codec = nullptr;
        }
        if (ex) {
            AMediaExtractor_delete(ex);
            ex = nullptr;
        }
    };

    if (AMediaExtractor_setDataSourceFd(ex, ufd.fd, 0, st.st_size) != AMEDIA_OK) {
        LOGW("[WARN] mod_radio: AMediaExtractor failed on '%s'", path.c_str());
        cleanup();
        return;
    }

    const size_t track_count = AMediaExtractor_getTrackCount(ex);
    int audio_track = -1;
    AMediaFormat* track_fmt = nullptr;
    const char* mime = nullptr;
    for (size_t i = 0; i < track_count; ++i) {
        AMediaFormat* fmt = AMediaExtractor_getTrackFormat(ex, i);
        if (!fmt) continue;
        const char* candidate = nullptr;
        if (AMediaFormat_getString(fmt, AMEDIAFORMAT_KEY_MIME, &candidate) && candidate &&
            std::strncmp(candidate, "audio/", 6) == 0) {
            audio_track = static_cast<int>(i);
            track_fmt = fmt;
            mime = candidate;
            break;
        }
        AMediaFormat_delete(fmt);
    }

    if (audio_track < 0 || !track_fmt || !mime) {
        LOGW("[WARN] mod_radio: no audio track in '%s'", path.c_str());
        if (track_fmt) AMediaFormat_delete(track_fmt);
        cleanup();
        return;
    }

    AMediaExtractor_selectTrack(ex, static_cast<size_t>(audio_track));
    int32_t sample_rate = 44100;
    int32_t channels = 2;
    int32_t pcm_encoding = 2;  // ENCODING_PCM_16BIT
    int64_t duration_us = 0;
    AMediaFormat_getInt32(track_fmt, AMEDIAFORMAT_KEY_SAMPLE_RATE, &sample_rate);
    AMediaFormat_getInt32(track_fmt, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &channels);
    AMediaFormat_getInt32(track_fmt, AMEDIAFORMAT_KEY_PCM_ENCODING, &pcm_encoding);
    AMediaFormat_getInt64(track_fmt, AMEDIAFORMAT_KEY_DURATION, &duration_us);

    if (duration_us > 0) {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_gen.load(std::memory_order_relaxed) == my_gen) {
            g_duration_sec = static_cast<double>(duration_us) / 1e6;
        }
    }

    codec = AMediaCodec_createDecoderByType(mime);
    if (!codec || AMediaCodec_configure(codec, track_fmt, nullptr, nullptr, 0) != AMEDIA_OK ||
        AMediaCodec_start(codec) != AMEDIA_OK) {
        LOGW("[WARN] mod_radio: codec init failed (%s) for '%s'", mime, path.c_str());
        AMediaFormat_delete(track_fmt);
        cleanup();
        return;
    }
    AMediaFormat_delete(track_fmt);

    g_ring.ClearFromProducer();

    bool input_eos = false;
    bool output_eos = false;
    double phase = 0.0;
    float prev_l = 0.0f;
    float prev_r = 0.0f;
    bool have_prev = false;
    std::vector<float> resampled;
    resampled.reserve(4096u * 2u);
    uint64_t total_out_frames = 0;

    while (!output_eos && !g_stop_worker.load(std::memory_order_acquire) &&
           g_gen.load(std::memory_order_acquire) == my_gen) {
        if (!g_playing.load(std::memory_order_acquire) || g_paused.load(std::memory_order_acquire) ||
            IsUiAudioSuppressed()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            continue;
        }

        if (!input_eos) {
            const ssize_t in_idx = AMediaCodec_dequeueInputBuffer(codec, 4000);
            if (in_idx >= 0) {
                size_t buf_sz = 0;
                uint8_t* buf = AMediaCodec_getInputBuffer(codec, static_cast<size_t>(in_idx), &buf_sz);
                const ssize_t sample_sz = buf ? AMediaExtractor_readSampleData(ex, buf, buf_sz) : -1;
                if (sample_sz < 0) {
                    input_eos = true;
                    AMediaCodec_queueInputBuffer(codec, static_cast<size_t>(in_idx), 0, 0, 0,
                                                 AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                } else {
                    const int64_t pts = AMediaExtractor_getSampleTime(ex);
                    AMediaCodec_queueInputBuffer(codec, static_cast<size_t>(in_idx), 0,
                                                 static_cast<size_t>(sample_sz),
                                                 pts > 0 ? static_cast<uint64_t>(pts) : 0ull, 0);
                    AMediaExtractor_advance(ex);
                }
            }
        }

        AMediaCodecBufferInfo info{};
        const ssize_t out_idx = AMediaCodec_dequeueOutputBuffer(codec, &info, 8000);
        if (out_idx == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            AMediaFormat* out_fmt = AMediaCodec_getOutputFormat(codec);
            if (out_fmt) {
                AMediaFormat_getInt32(out_fmt, AMEDIAFORMAT_KEY_SAMPLE_RATE, &sample_rate);
                AMediaFormat_getInt32(out_fmt, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &channels);
                AMediaFormat_getInt32(out_fmt, AMEDIAFORMAT_KEY_PCM_ENCODING, &pcm_encoding);
                AMediaFormat_delete(out_fmt);
            }
        } else if (out_idx >= 0) {
            if (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) {
                output_eos = true;
            }
            size_t out_sz = 0;
            const uint8_t* pcm = AMediaCodec_getOutputBuffer(codec, static_cast<size_t>(out_idx), &out_sz);
            if (pcm && info.size > 0 && channels > 0 && sample_rate > 0) {
                const bool is_float = (pcm_encoding == 4);
                const size_t bps = is_float ? sizeof(float) : sizeof(int16_t);
                const size_t frame_bytes = static_cast<size_t>(channels) * bps;
                const uint32_t in_frames = frame_bytes > 0 ? static_cast<uint32_t>(info.size / frame_bytes) : 0u;
                const uint8_t* ptr = pcm + info.offset;
                auto sampleAt = [&](uint32_t f, int ch) -> float {
                    if (ch >= channels) ch = 0;
                    const uint8_t* p = ptr + (static_cast<size_t>(f) * channels + ch) * bps;
                    if (is_float) {
                        float v = 0.0f;
                        std::memcpy(&v, p, sizeof(float));
                        return std::clamp(v, -1.0f, 1.0f);
                    }
                    int16_t v = 0;
                    std::memcpy(&v, p, sizeof(int16_t));
                    return static_cast<float>(v) * (1.0f / 32768.0f);
                };

                const double step = static_cast<double>(sample_rate) / static_cast<double>(audio::kRate);
                resampled.clear();
                for (uint32_t f = 0; f < in_frames; ++f) {
                    const float cur_l = sampleAt(f, 0);
                    const float cur_r = (channels > 1) ? sampleAt(f, 1) : cur_l;
                    if (!have_prev) {
                        prev_l = cur_l;
                        prev_r = cur_r;
                        have_prev = true;
                    }
                    while (phase < 1.0) {
                        const float t = static_cast<float>(phase);
                        resampled.push_back(prev_l + (cur_l - prev_l) * t);
                        resampled.push_back(prev_r + (cur_r - prev_r) * t);
                        phase += step;
                    }
                    phase -= 1.0;
                    prev_l = cur_l;
                    prev_r = cur_r;
                }

                const uint32_t total_push = static_cast<uint32_t>(resampled.size() / 2u);
                uint32_t offset = 0;
                while (offset < total_push && !g_stop_worker.load(std::memory_order_acquire) &&
                       g_gen.load(std::memory_order_acquire) == my_gen) {
                    const uint32_t avail = g_ring.AvailableWrite();
                    if (avail < 256u) {
                        if (!g_playing.load(std::memory_order_acquire) || g_paused.load(std::memory_order_acquire) ||
                            IsUiAudioSuppressed()) {
                            std::this_thread::sleep_for(std::chrono::milliseconds(15));
                        } else {
                            std::this_thread::sleep_for(std::chrono::milliseconds(4));
                        }
                        continue;
                    }
                    const uint32_t n = std::min(avail, total_push - offset);
                    g_ring.Push(resampled.data() + offset * 2u, n);
                    offset += n;
                    total_out_frames += n;
                }
                {
                    std::lock_guard<std::mutex> lk(g_mu);
                    if (g_gen.load(std::memory_order_relaxed) == my_gen) {
                        g_elapsed_sec = static_cast<double>(total_out_frames) / static_cast<double>(audio::kRate);
                    }
                }
            }
            AMediaCodec_releaseOutputBuffer(codec, static_cast<size_t>(out_idx), false);
        }
    }

    cleanup();
    out_completed_eof = output_eos && !g_stop_worker.load(std::memory_order_acquire) &&
                        g_gen.load(std::memory_order_acquire) == my_gen;
}
#endif

void WorkerMain() {
    while (!g_stop_worker.load(std::memory_order_acquire)) {
        std::string path;
        uint64_t my_gen = 0;
        {
            std::unique_lock<std::mutex> lk(g_mu);
            g_cv.wait(lk, [] {
                return g_stop_worker.load(std::memory_order_acquire) ||
                       (g_active.load(std::memory_order_acquire) &&
                        g_playing.load(std::memory_order_acquire) &&
                        !g_tracks.empty());
            });
            if (g_stop_worker.load(std::memory_order_acquire)) break;
            if (g_current_idx >= g_tracks.size()) g_current_idx = 0;
            path = g_tracks[g_current_idx].path;
            my_gen = g_gen.load(std::memory_order_acquire);
        }

        bool eof = false;
#if !defined(MC3DR_MOD_HOST_TEST) && defined(__ANDROID__)
        DecodeAndStreamTrack(path, my_gen, eof);
#else
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
#endif
        if (g_stop_worker.load(std::memory_order_acquire)) break;

        if (eof) {
            std::lock_guard<std::mutex> lk(g_mu);
            if (g_gen.load(std::memory_order_acquire) == my_gen &&
                g_playing.load(std::memory_order_acquire) && !g_tracks.empty()) {
                SelectTrackLocked(PickNextIndexLocked(+1));
            }
        } else if (g_gen.load(std::memory_order_acquire) == my_gen &&
                   g_playing.load(std::memory_order_acquire)) {
            // Track failed to open/decode: briefly yield before skipping to avoid tight spin.
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            std::lock_guard<std::mutex> lk(g_mu);
            if (g_gen.load(std::memory_order_acquire) == my_gen &&
                g_playing.load(std::memory_order_acquire) && g_tracks.size() > 1u) {
                SelectTrackLocked(PickNextIndexLocked(+1));
            } else if (g_gen.load(std::memory_order_acquire) == my_gen && g_tracks.size() <= 1u) {
                g_playing.store(false, std::memory_order_release);
            }
        }
    }
}

void EnsureWorkerStartedLocked() {
    if (g_worker.joinable()) return;
    g_stop_worker.store(false, std::memory_order_release);
    g_worker = std::thread(WorkerMain);
}

}  // namespace

bool IsSupportedAudioExtension(const std::string& path_or_name) {
    const std::string ext = LowerAscii(fs::path(path_or_name).extension().string());
    return ext == ".mp3" || ext == ".m4a" || ext == ".aac" ||
           ext == ".ogg" || ext == ".opus" || ext == ".flac" || ext == ".wav";
}

bool IsSafeFolderPath(const std::string& path) {
    if (path.empty() || path.size() > 512u || path.find('\0') != std::string::npos) return false;
    if (path.find("..") != std::string::npos) return false;
    return true;
}

bool SetFolder(const std::string& abs_folder, const FolderConfig& cfg,
               uint32_t& out_count, std::string& out_error) {
    out_count = 0;
    out_error.clear();
    if (!IsSafeFolderPath(abs_folder)) {
        out_error = "invalid folder path";
        return false;
    }
    std::error_code ec;
    const fs::path root(abs_folder);
    if (!fs::is_directory(root, ec) || ec) {
        out_error = "folder not found or unreadable";
        return false;
    }

    std::vector<fs::path> found;
    auto collect_entry = [&](const fs::directory_entry& ent) {
        std::error_code fec;
        if (!ent.is_regular_file(fec) || fec) return;
        const std::string fname = ent.path().filename().string();
        if (fname.empty() || fname[0] == '.') return;
        if (IsSupportedAudioExtension(fname)) {
            found.push_back(ent.path());
        }
    };

    if (cfg.recursive) {
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end && found.size() < kMaxTracks; ++it) {
            collect_entry(*it);
        }
    } else {
        for (fs::directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end && found.size() < kMaxTracks; ++it) {
            collect_entry(*it);
        }
    }

    std::sort(found.begin(), found.end(), [](const fs::path& a, const fs::path& b) {
        return NaturalLess(a.generic_string(), b.generic_string());
    });

    std::lock_guard<std::mutex> lk(g_mu);
    EnsureWorkerStartedLocked();
    g_tracks.clear();
    g_tracks.reserve(found.size());
    for (size_t i = 0; i < found.size(); ++i) {
        g_tracks.push_back(TrackInfo{static_cast<uint32_t>(i + 1u), DeriveTitle(found[i]), found[i].string()});
    }
    g_folder = abs_folder;
    if (!cfg.station_name.empty()) g_station_name = cfg.station_name;
    g_shuffle = cfg.shuffle;
    g_volume.store(std::clamp(cfg.volume, 0.0f, 1.0f), std::memory_order_relaxed);
    g_mute_native.store(cfg.mute_native, std::memory_order_relaxed);
    g_hud_banner = cfg.hud_banner;
    g_intercept_controls.store(cfg.intercept_controls, std::memory_order_relaxed);
    out_count = static_cast<uint32_t>(g_tracks.size());

    if (g_tracks.empty()) {
        g_active.store(false, std::memory_order_release);
        g_playing.store(false, std::memory_order_release);
        g_paused.store(false, std::memory_order_release);
        g_gen.fetch_add(1u, std::memory_order_acq_rel);
        g_ring.RequestFlush();
        return true;
    }

    if (cfg.autoplay) {
        g_active.store(true, std::memory_order_release);
        g_playing.store(true, std::memory_order_release);
        g_paused.store(false, std::memory_order_release);
        uint32_t start_idx = 0;
        if (g_shuffle && g_tracks.size() > 1u) {
            std::mt19937 rng{std::random_device{}()};
            std::uniform_int_distribution<uint32_t> dist(0u, static_cast<uint32_t>(g_tracks.size() - 1u));
            start_idx = dist(rng);
        }
        SelectTrackLocked(start_idx);
    } else {
        g_active.store(true, std::memory_order_release);
        g_playing.store(false, std::memory_order_release);
        g_paused.store(false, std::memory_order_release);
        g_current_idx = 0;
        g_elapsed_sec = 0.0;
        g_duration_sec = 0.0;
    }
    return true;
}

void ClearTracks() {
    std::lock_guard<std::mutex> lk(g_mu);
    g_tracks.clear();
    g_folder.clear();
    g_current_idx = 0;
    g_elapsed_sec = 0.0;
    g_duration_sec = 0.0;
    g_active.store(false, std::memory_order_release);
    g_playing.store(false, std::memory_order_release);
    g_paused.store(false, std::memory_order_release);
    g_gen.fetch_add(1u, std::memory_order_acq_rel);
    g_ring.RequestFlush();
}

bool AddTrack(const std::string& abs_path, const std::string& title, std::string& out_error) {
    out_error.clear();
    if (!IsSafeFolderPath(abs_path) || !IsSupportedAudioExtension(abs_path)) {
        out_error = "unsupported or unsafe audio path";
        return false;
    }
    std::error_code ec;
    const fs::path p(abs_path);
    if (!fs::is_regular_file(p, ec) || ec) {
        out_error = "audio file not found";
        return false;
    }
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_tracks.size() >= kMaxTracks) {
        out_error = "track limit reached";
        return false;
    }
    EnsureWorkerStartedLocked();
    const uint32_t next_idx = static_cast<uint32_t>(g_tracks.size() + 1u);
    g_tracks.push_back(TrackInfo{next_idx, title.empty() ? DeriveTitle(p) : title, p.string()});
    return true;
}

bool Play(uint32_t one_based_index) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_tracks.empty()) return false;
    EnsureWorkerStartedLocked();
    const uint32_t target = (one_based_index == 0u)
                                ? g_current_idx
                                : std::min<uint32_t>(one_based_index - 1u, static_cast<uint32_t>(g_tracks.size() - 1u));
    g_active.store(true, std::memory_order_release);
    g_playing.store(true, std::memory_order_release);
    g_paused.store(false, std::memory_order_release);
    SelectTrackLocked(target);
    return true;
}

void Pause() {
    g_paused.store(true, std::memory_order_release);
    g_cv.notify_all();
}

void Resume() {
    if (g_active.load(std::memory_order_acquire)) {
        g_paused.store(false, std::memory_order_release);
        g_playing.store(true, std::memory_order_release);
        g_cv.notify_all();
    }
}

void Stop() {
    std::lock_guard<std::mutex> lk(g_mu);
    g_active.store(false, std::memory_order_release);
    g_playing.store(false, std::memory_order_release);
    g_paused.store(false, std::memory_order_release);
    g_elapsed_sec = 0.0;
    g_duration_sec = 0.0;
    g_gen.fetch_add(1u, std::memory_order_acq_rel);
    g_ring.RequestFlush();
    g_cv.notify_all();
}

bool NextTrack() {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_tracks.empty()) return false;
    EnsureWorkerStartedLocked();
    g_active.store(true, std::memory_order_release);
    g_playing.store(true, std::memory_order_release);
    g_paused.store(false, std::memory_order_release);
    SelectTrackLocked(PickNextIndexLocked(+1));
    return true;
}

bool PrevTrack() {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_tracks.empty()) return false;
    EnsureWorkerStartedLocked();
    g_active.store(true, std::memory_order_release);
    g_playing.store(true, std::memory_order_release);
    g_paused.store(false, std::memory_order_release);
    SelectTrackLocked(PickNextIndexLocked(-1));
    return true;
}

void SetStationName(const std::string& name) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_station_name = name.empty() ? "Custom Radio" : name.substr(0, 64);
}

void SetShuffle(bool shuffle) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_shuffle = shuffle;
}

void SetVolume(float volume) {
    if (!std::isfinite(volume)) return;
    g_volume.store(std::clamp(volume, 0.0f, 1.0f), std::memory_order_relaxed);
}

void SetMuteNative(bool mute) {
    g_mute_native.store(mute, std::memory_order_relaxed);
}

void SetHudBanner(bool enabled) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_hud_banner = enabled;
}

void SetInterceptControls(bool intercept) {
    g_intercept_controls.store(intercept, std::memory_order_relaxed);
}

RadioState GetState() {
    std::lock_guard<std::mutex> lk(g_mu);
    RadioState s;
    s.active = g_active.load(std::memory_order_acquire);
    s.playing = g_playing.load(std::memory_order_acquire) && !g_paused.load(std::memory_order_acquire);
    s.paused = g_paused.load(std::memory_order_acquire);
    s.station_name = g_station_name;
    s.folder = g_folder;
    s.track_count = static_cast<uint32_t>(g_tracks.size());
    if (!g_tracks.empty() && g_current_idx < g_tracks.size()) {
        s.track_index = g_current_idx + 1u;
        s.track_title = g_tracks[g_current_idx].title;
        s.track_path = g_tracks[g_current_idx].path;
    }
    s.shuffle = g_shuffle;
    s.volume = g_volume.load(std::memory_order_relaxed);
    s.mute_native = g_mute_native.load(std::memory_order_relaxed);
    s.hud_banner = g_hud_banner;
    s.intercept_controls = g_intercept_controls.load(std::memory_order_relaxed);
    s.elapsed_sec = g_elapsed_sec;
    s.duration_sec = g_duration_sec;
    return s;
}

std::vector<TrackInfo> GetTracks() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_tracks;
}

void Shutdown() {
    g_music_volume.store(1.f, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_active.store(false, std::memory_order_release);
        g_playing.store(false, std::memory_order_release);
        g_paused.store(false, std::memory_order_release);
        g_stop_worker.store(true, std::memory_order_release);
        g_gen.fetch_add(1u, std::memory_order_acq_rel);
        g_tracks.clear();
        g_folder.clear();
        g_station_name = "Custom Radio";
        g_current_idx = 0;
        g_elapsed_sec = 0.0;
        g_duration_sec = 0.0;
        g_track_event_pending.store(false, std::memory_order_release);
        g_hud_pending.store(false, std::memory_order_release);
        g_ring.RequestFlush();
    }
    g_cv.notify_all();
    if (g_worker.joinable()) {
        g_worker.join();
    }
}

bool ConsumeTrackChangedForHudAndEvent(X86Context* guest_ctx, uint8_t* guest_base) {
    // Audio Options callback 0x18EE70 writes the Music slider as 0..1. Keep guest reads off the mixer thread.
    if (guest_base && g_active.load(std::memory_order_relaxed)) {
        const float music = safe_mem::ReadF32(0x0053F5E4u, -1.f);
        if (music >= 0 && music <= 1) g_music_volume.store(music, std::memory_order_relaxed);
    }
#if !defined(MC3DR_MOD_HOST_TEST) && defined(__ANDROID__)
    static bool s_need_initial_banner = true;
    const auto& tel = game::Telemetry();
    const auto ui_ctx = static_cast<game::UiContext>(tel.ui_context.load(std::memory_order_relaxed));
    const bool in_gameplay = (ui_ctx == game::UiContext::Gameplay);
    if (!in_gameplay) {
        s_need_initial_banner = true;
        g_hud_pending.store(false, std::memory_order_release);
    } else if (guest_ctx && guest_base && !player::RadioMuted() &&
               !game::g_focus_paused.load(std::memory_order_relaxed) &&
               !tel.in_game_pause.load(std::memory_order_relaxed) &&
               !tel.in_city_map.load(std::memory_order_relaxed) &&
               !tel.in_save_screen.load(std::memory_order_relaxed)) {
        const bool pending = g_hud_pending.load(std::memory_order_acquire);
        const bool initial = s_need_initial_banner &&
                             g_active.load(std::memory_order_acquire) &&
                             g_playing.load(std::memory_order_acquire) &&
                             !g_paused.load(std::memory_order_acquire);
        if (pending || initial) {
            const auto s = GetState();
            if (s.active && !s.track_title.empty()) {
                if (!s.hud_banner) {
                    g_hud_pending.store(false, std::memory_order_release);
                    s_need_initial_banner = false;
                } else if (hud::TriggerMusicSplash(*guest_ctx, guest_base, s.track_title)) {
                    g_hud_pending.store(false, std::memory_order_release);
                    s_need_initial_banner = false;
                }
            } else {
                g_hud_pending.store(false, std::memory_order_release);
            }
        }
    }
#else
    (void)guest_ctx;
#endif
    return g_track_event_pending.exchange(false, std::memory_order_acq_rel);
}

bool ShouldMuteNativeMusic() {
    if (player::RadioMuted()) return true;
    return g_active.load(std::memory_order_relaxed) &&
           g_playing.load(std::memory_order_relaxed) &&
           !g_paused.load(std::memory_order_relaxed) &&
           g_mute_native.load(std::memory_order_relaxed) &&
           !IsUiAudioSuppressed();
}

void MixInto(float* out, uint32_t frames, uint32_t channels) {
    if (!out || frames == 0u || channels == 0u) return;
    g_ring.ConsumeFlushIfAny();
    if (!g_active.load(std::memory_order_acquire) ||
        !g_playing.load(std::memory_order_acquire) ||
        g_paused.load(std::memory_order_acquire) ||
        IsUiAudioSuppressed()) {
        return;
    }
    const float vol = g_volume.load(std::memory_order_relaxed) * g_music_volume.load(std::memory_order_relaxed);
    // Keep the station clock running during temporary silence.
    g_ring.PopMix(out, channels, frames, player::RadioMuted() ? 0.f : vol);
}

#ifdef MC3DR_MOD_HOST_TEST
void QueueTestAudio(const float* stereo, uint32_t frames) {
    g_ring.ConsumeFlushIfAny();
    if (frames <= g_ring.AvailableWrite()) g_ring.Push(stereo, frames);
}
#endif

bool ShouldInterceptControls() {
    return g_active.load(std::memory_order_relaxed) &&
           g_intercept_controls.load(std::memory_order_relaxed);
}

}  // namespace game::mods::radio

#if !defined(MC3DR_MOD_HOST_TEST) && defined(__ANDROID__)
// Suppress MC3's stock splash_music popup (0x0001BDF0 __thiscall ret 4) while Custom Radio mutes stock music.
X86_EXTERN_FUNC(__imp__sub_0001BDF0);
X86_FUNC(sub_0001BDF0) {
    if (game::mods::radio::ShouldMuteNativeMusic()) {
        ctx.esp += 8u;
        return;
    }
    __imp__sub_0001BDF0(ctx, base);
}
#endif
