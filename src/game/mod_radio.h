#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct X86Context;

namespace game::mods::radio {

struct TrackInfo {
    uint32_t index = 0;  // 1-based index
    std::string title;
    std::string path;
};

struct FolderConfig {
    std::string station_name = "Custom Radio";
    bool shuffle = false;
    float volume = 1.0f;
    bool mute_native = true;
    bool hud_banner = true;
    bool intercept_controls = true;
    bool autoplay = true;
    bool recursive = false;
};

struct RadioState {
    bool active = false;
    bool playing = false;
    bool paused = false;
    std::string station_name = "Custom Radio";
    std::string folder;
    std::string track_title;
    std::string track_path;
    uint32_t track_index = 0;
    uint32_t track_count = 0;
    bool shuffle = false;
    float volume = 1.0f;
    bool mute_native = true;
    bool hud_banner = true;
    bool intercept_controls = true;
    double elapsed_sec = 0.0;
    double duration_sec = 0.0;
};

bool IsSupportedAudioExtension(const std::string& path_or_name);
bool IsSafeFolderPath(const std::string& path);

bool SetFolder(const std::string& abs_folder, const FolderConfig& cfg,
               uint32_t& out_count, std::string& out_error);
void ClearTracks();
bool AddTrack(const std::string& abs_path, const std::string& title, std::string& out_error);

bool Play(uint32_t one_based_index = 0);
void Pause();
void Resume();
void Stop();
bool NextTrack();
bool PrevTrack();

void SetStationName(const std::string& name);
void SetShuffle(bool shuffle);
void SetVolume(float volume);
void SetMuteNative(bool mute);
void SetHudBanner(bool enabled);
void SetInterceptControls(bool intercept);

RadioState GetState();
std::vector<TrackInfo> GetTracks();

// Called on mod unload/reload.
void Shutdown();

// Called on main tick to show native MC3 splash_music HUD banner and check for Lua radio_track listeners.
bool ConsumeTrackChangedForHudAndEvent(X86Context* guest_ctx = nullptr, uint8_t* guest_base = nullptr);

// Audio/mixer thread hooks (lock-free / wait-free on audio RT path).
bool ShouldMuteNativeMusic();
void MixInto(float* out, uint32_t frames, uint32_t channels);

#ifdef MC3DR_MOD_HOST_TEST
void QueueTestAudio(const float* stereo, uint32_t frames);
#endif

// Input thread controls interception check.
bool ShouldInterceptControls();

}  // namespace game::mods::radio
