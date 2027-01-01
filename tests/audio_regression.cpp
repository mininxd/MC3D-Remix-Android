#include <future>
#include <iostream>

#include "audio_test_runtime.h"
#include "../src/sound/mixer.cpp"
#include "../src/sound/car_audio_fix.cpp"
#include "../src/game/vehicle_audio_hook.cpp"

namespace {
int horn_starts = 0;
int horn_moves = 0;
int horn_updates = 0;
float shift_gain_seen = 0;
}

extern "C" void __imp__sub_0010B060(X86Context& ctx, uint8_t*) {
    using namespace game::safe_mem;
    const auto shift = Read32(ctx.ecx + 0x40u);
    shift_gain_seen = ReadF32(shift + 0x18u);
    const auto child = Read32(shift + 0x20u);
    if (CanAccess(child, 0x28u)) WriteFloat(child + 0x24u, shift_gain_seen);
    ctx.ecx = 0;
    ctx.esp += 8;
}

// Reproduce the native horn's obstacle request, timer decay, position update and stopped flag.
extern "C" void __imp__sub_0006E1E0(X86Context& ctx, uint8_t*) {
    using namespace game::safe_mem;
    ++horn_updates;
    const uint32_t horn = ctx.ecx;
    const uint32_t sound = Read32(horn + 0x48u);
    if (CanAccess(sound, 0x70u)) {
        const bool request = Read32(horn + 8u) != 0;
        float timer = request ? 0.5f : ReadF32(horn + 12u);
        if (timer > 0) {
            timer -= 1.0f / 60.0f;
            ++horn_moves;
            if (timer <= 0) kernel::test_memory[sound + 0x6cu] = 1;
            else if (request && Read8(sound + 0x6cu)) {
                kernel::test_memory[sound + 0x6cu] = 0;
                ++horn_starts;
            }
        }
        WriteFloat(horn + 12u, timer);
    }
    ctx.ecx = 0;
    ctx.esp += 4;
}

void TestEngineFallback() {
    sound::Voice voice;
    voice.looping = true;
    voice.nbins = 7;
    const uint8_t bins[] = {6, 7, 2, 8, 9, 3, 10};
    std::copy(std::begin(bins), std::end(bins), voice.bin);
    std::fill(std::begin(voice.bin_mb), std::end(voice.bin_mb), -10000);
    voice.bin_mb[10] = 0;
    sound::Place place;
    for (bool reverb_on : {false, true}) {
        sound::g_reverb.on = reverb_on;
        auto gains = sound::Levels(voice, place);
        assert(gains.out[0][audio::FrontLeft] > 0);
        assert(gains.out[0][audio::FrontRight] > 0);
        assert(gains.send[0] > 0);

        auto check_muted = [&](sound::Voice other) {
            const auto muted = sound::Levels(other, place);
            for (auto& row : muted.out) for (float gain : row) assert(gain == 0);
        };
        auto other = voice;
        other.looping = false;
        check_muted(other);
        other = voice;
        other.tag = sound::kFormatXboxAdpcm;
        check_muted(other);
        other = voice;
        other.is3d = true;
        check_muted(other);
        other = voice;
        other.stream = true;
        check_muted(other);
        other = voice;
        other.rate = 32000;
        check_muted(other);
        other = voice;
        other.volume = 0;
        check_muted(other);
    }
    sound::g_reverb.on = false;
}

void TestMixerContention() {
    using namespace std::chrono_literals;
    sound::g_voices.clear();
    sound::g_voice_index.clear();
    auto& voice = sound::AddVoice(0x3000);
    voice.data = 0x4000;
    voice.bytes = voice.play_len = voice.loop_len = 2048;
    voice.playing = voice.looping = true;
    for (uint32_t i = 0; i < 1024; ++i) {
        const int16_t sample = 8192;
        std::memcpy(kernel::HostPtr(voice.data + i * 2), &sample, 2);
    }
    std::array<float, 240 * audio::kChannels> output{};
    std::unique_lock<sound::SoundMutex> lock(sound::g_lock);
    std::promise<void> entered;
    auto ready = entered.get_future();
    auto rendering = std::async(std::launch::async, [&] {
        entered.set_value();
        sound::Render(output.data(), 240);
    });
    ready.wait();
    const auto while_locked = rendering.wait_for(50ms);
    lock.unlock();
    rendering.get();
    assert(while_locked == std::future_status::timeout);
    assert(voice.pos == 240);
    for (uint32_t i = 0; i < 240; ++i) {
        assert(output[i * audio::kChannels + audio::FrontLeft] == 0.25f);
        assert(output[i * audio::kChannels + audio::FrontRight] == 0.25f);
    }
}

void TestHornCooldowns() {
    TrafficHornGate gate;
    assert(!gate.Blocked(1, 0));
    gate.Played(1, 0);
    assert(gate.Blocked(2, 1999));
    assert(!gate.Blocked(2, 2000));
    assert(gate.Blocked(1, 7999));
    assert(!gate.Blocked(1, 8000));

    TrafficHornGate full;
    for (uint64_t key = 1; key <= 129; ++key) full.Played(key, int64_t(key));
    assert(!full.Blocked(1, 2129));
    assert(full.Blocked(2, 2129));
    assert(full.Blocked(129, 2129));
}

void TestHornKeepsUpdating() {
    using namespace game::safe_mem;
    constexpr uint32_t horn = 0x2000, sound = 0x2100, obstacle = 0x2200;
    kernel::W32(horn + 0x48u, sound);
    kernel::W32(horn + 8u, obstacle);
    WriteFloat(horn + 12u, 0);
    kernel::test_memory[sound + 0x6cu] = 1;
    g_traffic_horns = {};
    X86Context ctx;
    auto update = [&] {
        ctx.ecx = horn;
        ctx.esp = 0x1000;
        sub_0006E1E0(ctx, nullptr);
        assert(ctx.esp == 0x1004);
        assert(Read32(horn + 8u) == obstacle);
    };
    update();
    assert(horn_starts == 1);
    const float first_timer = ReadF32(horn + 12u);
    update();
    assert(ReadF32(horn + 12u) < first_timer);
    assert(horn_moves == 2);
    WriteFloat(horn + 12u, 0.005f);
    update();
    assert(Read8(sound + 0x6cu) == 1);
    update();
    assert(horn_starts == 1);
    assert(horn_updates == 4);
}

void TestShiftVolume() {
    using namespace game::safe_mem;
    constexpr uint32_t vehicle = 0x1000, shift = 0x1100, child = 0x1200;
    kernel::W32(vehicle + 0x40u, shift);
    kernel::W32(shift + 0x20u, child);
    kernel::test_memory[vehicle + 0x10u] = 1;
    WriteFloat(shift + 0x18u, 1);
    WriteFloat(child + 0x24u, 1);
    X86Context ctx;
    ctx.ecx = vehicle;
    ctx.esp = 0x800;
    sub_0010B060(ctx, nullptr);
    assert(ctx.esp == 0x808);
    assert(shift_gain_seen == 0.25f);
    assert(ReadF32(shift + 0x18u) == 0.25f);
    assert(ReadF32(child + 0x24u) == 0.25f);
    assert(Read8(child + 0x10u) & 1u);

    kernel::test_memory[vehicle + 0x10u] = 0;
    WriteFloat(shift + 0x18u, 0.8f);
    ctx.ecx = vehicle;
    sub_0010B060(ctx, nullptr);
    assert(shift_gain_seen == 0.8f);
    assert(ReadF32(child + 0x24u) == 0.8f);
}

int main() {
    TestEngineFallback();
    TestMixerContention();
    TestHornCooldowns();
    TestHornKeepsUpdating();
    TestShiftVolume();
    std::cout << "Audio regressions passed (mixer, fallback, horns, shifts)\n";
}
