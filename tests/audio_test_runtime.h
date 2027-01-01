#pragma once
#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <memory>

#include "audio/output.h"

struct X86Context {
    uint32_t eax = 0, ecx = 0, esp = 0;
};

namespace kernel {
inline std::array<uint8_t, 0x600000> test_memory{};
inline void* HostPtr(uint32_t address) {
    assert(address < test_memory.size());
    return test_memory.data() + address;
}
inline uint16_t R16(uint32_t address) {
    uint16_t value;
    std::memcpy(&value, HostPtr(address), sizeof(value));
    return value;
}
inline uint32_t R32(uint32_t address) {
    uint32_t value;
    std::memcpy(&value, HostPtr(address), sizeof(value));
    return value;
}
inline void W32(uint32_t address, uint32_t value) {
    std::memcpy(HostPtr(address), &value, sizeof(value));
}
using ObjectRef = std::shared_ptr<int>;
inline ObjectRef FromHandle(uint32_t) { return {}; }
inline void SetEvent(int&) {}
inline void CallGuest(X86Context&, uint32_t, std::initializer_list<uint32_t>) {}
template<class F> void StartHostThread(const char*, F&&) {}
}

namespace audio {
inline bool IsSurround() { return false; }
inline bool IsMono() { return false; }
inline void StartOutput(std::function<void(float*, uint32_t)>) {}
}

namespace game {
inline std::atomic<bool> g_focus_paused{false};
namespace safe_mem {
inline bool CanAccess(uint32_t address, uint32_t size) {
    return address != 0 && size != 0 && uint64_t(address) + size <= kernel::test_memory.size();
}
inline uint8_t Read8(uint32_t address, uint8_t fallback = 0) {
    return CanAccess(address, 1) ? kernel::test_memory[address] : fallback;
}
inline uint32_t Read32(uint32_t address, uint32_t fallback = 0) {
    return CanAccess(address, 4) ? kernel::R32(address) : fallback;
}
inline float ReadF32(uint32_t address, float fallback = 0) {
    if (!CanAccess(address, 4)) return fallback;
    float value;
    std::memcpy(&value, kernel::HostPtr(address), sizeof(value));
    return value;
}
}
namespace mods::radio {
inline bool ShouldMuteNativeMusic() { return false; }
inline void MixInto(float*, uint32_t, uint32_t) {}
}
namespace mods::media {
inline void MixInto(float*, uint32_t, uint32_t) {}
}
namespace objlog {
inline void LogAudioIssue(bool, const char*, uint32_t, const char*) {}
inline void RecordAudioPacketEvent(int) {}
inline void RecordAudioPumpEvent(bool) {}
inline void RecordAudioRenderStats(uint32_t, uint32_t, float) {}
}
}

#define LOG_FIRST(...) ((void)0)
