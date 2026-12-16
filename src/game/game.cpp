#include "app/app.h"
#include "common/options.h"
#include "core/log.h"
#include "cpu/x86_ops.h"
#include "game/cheats_hook.h"
#include "game/guest_mem_safe.h"
#include "game/object_logger.h"
#include "game/touch_context.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "sound/sound.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>

namespace game {

namespace {

std::atomic<bool> g_ticker_running{false};
std::thread g_ticker_thread;

void StartHardwareTicker() {
    if (g_ticker_running.exchange(true)) return;

    g_ticker_thread = std::thread([] {
        using clock = std::chrono::steady_clock;
        auto t0 = clock::now();
        uint32_t last_written = 0;

        while (g_ticker_running.load(std::memory_order_relaxed)) {
            uint8_t* base = mem::Base();
            if (base) {
                volatile uint32_t* p_xgscnt = reinterpret_cast<volatile uint32_t*>(base + 0xFE80200Cu);
                volatile uint32_t* p_gp_cnt = reinterpret_cast<volatile uint32_t*>(base + 0xFE820010u);

                auto now = clock::now();

                // If guest code reset the sequencer sample counter (e.g. wrote 0 to 0xFE80200C)
                uint32_t cur = *p_xgscnt;
                if (cur < last_written && (last_written - cur) > 1000) {
                    t0 = now - std::chrono::microseconds((uint64_t(cur) * 1000000ull) / 48000ull);
                }

                uint64_t elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(now - t0).count();
                uint32_t samples = static_cast<uint32_t>((elapsed_us * 48000ull) / 1000000ull);

                *p_xgscnt = samples;
                last_written = samples;

                // DirectSound SetupVoiceProcessor GP sample counter must advance past 4
                *p_gp_cnt = samples + 0x10u;

                // AC'97 Codec ready bit (bit 8 = 0x100 at 0xFEC00130)
                *reinterpret_cast<volatile uint32_t*>(base + 0xFEC00130u) |= 0x00000100u;

                // NV2A PFIFO empty flags
                *reinterpret_cast<volatile uint32_t*>(base + 0xFD002400u) |= 0x00000010u;
                *reinterpret_cast<volatile uint32_t*>(base + 0xFD003214u) |= 0x00000010u;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });
    g_ticker_thread.detach();
}

}  // namespace

void Loaded() {
    static std::atomic<bool> s_loaded{false};
    if (s_loaded.exchange(true)) return;

    LOGI("hardware: committing MMIO apertures for NV2A, MCPX APU, and Flash ROM...");

    // 1. NV2A GPU MMIO aperture: 0xFD000000 - 0xFE000000 (16 MB)
    if (!mem::Commit(0xFD000000u, 0x01000000u)) {
        LOGE("hardware: failed to commit NV2A aperture at 0xFD000000");
    }

    // 2. MCPX Southbridge aperture: 0xFE800000 - 0xFF000000 (8 MB)
    // Covers APU (0xFE800000), AC97 (0xFEC00000), USB (0xFED00000), NIC (0xFEF00000)
    if (!mem::Commit(0xFE800000u, 0x00800000u)) {
        LOGE("hardware: failed to commit MCPX aperture at 0xFE800000");
    }

    // 3. Flash ROM mirror: 0xFF000000 - 0xFFFFFFFF (16 MB)
    if (!mem::Commit(0xFF000000u, 0x01000000u)) {
        LOGE("hardware: failed to commit Flash ROM aperture at 0xFF000000");
    }

    uint8_t* base = mem::Base();
    if (base) {
        // Initial AC'97 codec ready bit
        *reinterpret_cast<volatile uint32_t*>(base + 0xFEC00130u) = 0x00000100u;

        // Initial NV2A idle status bits
        *reinterpret_cast<volatile uint32_t*>(base + 0xFD002400u) = 0x00000010u;
        *reinterpret_cast<volatile uint32_t*>(base + 0xFD003214u) = 0x00000010u;

        // Initial APU GP sample counter (must be >= 4 for SetupVoiceProcessor)
        *reinterpret_cast<volatile uint32_t*>(base + 0xFE820010u) = 0x00000010u;

        // Initial APU sequencer sample counter
        *reinterpret_cast<volatile uint32_t*>(base + 0xFE80200Cu) = 0x00000000u;
    }

    StartHardwareTicker();
    LOGI("hardware: MMIO apertures committed and APU/NV2A ticker running");

    // Ensure all critical partition mappings and symbolic links exist for Midnight Club 3
    kernel::CreateSymbolicLink("\\??\\D:", "\\Device\\CdRom0");
    kernel::CreateSymbolicLink("\\??\\Z:", "\\Device\\Harddisk0\\Partition5");
    kernel::CreateSymbolicLink("\\??\\T:", "\\Device\\Harddisk0\\Partition1\\TDATA\\54540079");
    kernel::CreateSymbolicLink("\\??\\U:", "\\Device\\Harddisk0\\Partition1\\UDATA\\54540079");
    kernel::CreateSymbolicLink("\\Device\\Harddisk0\\Partition0", "\\Device\\Harddisk0\\Partition1");

    // Ensure network link status export (PhyGetLinkState, ordinal 252) returns active link
    kernel::RegisterExport(252, "PhyGetLinkState", [](X86Context& ctx, uint8_t*) {
        LOGI("kernel: PhyGetLinkState -> returning link up (0x0B)");
        // 0x0B = ETHERNET_LINK_ACTIVE (1) | ETHERNET_LINK_100MBPS (2) | ETHERNET_LINK_FULL_DUPLEX (8)
        kernel::Return(ctx, 0x0Bu, 1);
    });
    kernel::RegisterExport(253, "PhyInitialize", [](X86Context& ctx, uint8_t*) {
        kernel::Return(ctx, 0u, 2);
    });

    // Ordinal 76: IoQueryVolumeInformation (5 args, stdcall = 20 bytes stack)
    // NTSTATUS IoQueryVolumeInformation(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock, PVOID FsInformation, ULONG Length, FS_INFORMATION_CLASS FsInformationClass);
    kernel::RegisterExport(76, "IoQueryVolumeInformation", [](X86Context& ctx, uint8_t*) {
        uint32_t handle = kernel::R32(ctx.esp + 4);
        uint32_t p_io_status = kernel::R32(ctx.esp + 8);
        uint32_t p_fs_info = kernel::R32(ctx.esp + 12);
        uint32_t length = kernel::R32(ctx.esp + 16);
        uint32_t fs_info_class = kernel::R32(ctx.esp + 20);

        LOGI("kernel: IoQueryVolumeInformation(handle=0x%X, class=%u, len=%u)", handle, fs_info_class, length);

        if (p_io_status) {
            kernel::W32(p_io_status, 0); // Status = STATUS_SUCCESS
            kernel::W32(p_io_status + 4, length); // Information = bytes written
        }

        if (p_fs_info && length >= 4) {
            if (fs_info_class == 5 /* FileFsAttributeInformation */) {
                // FILE_FS_ATTRIBUTE_INFORMATION:
                // ULONG FileSystemAttributes (0x00)
                // LONG MaximumComponentNameLength (0x04) = 42
                // ULONG FileSystemNameLength (0x08) = 4
                // CHAR FileSystemName[4] (0x0C) = "FATX" (0x58544146)
                kernel::W32(p_fs_info, 0);
                if (length >= 8) kernel::W32(p_fs_info + 4, 42);
                if (length >= 12) kernel::W32(p_fs_info + 8, 4);
                if (length >= 16) kernel::W32(p_fs_info + 12, 0x58544146u);
            } else if (fs_info_class == 1 /* FileFsVolumeInformation */) {
                if (length >= 12) kernel::W32(p_fs_info + 8, 0x12345678u);
                if (length >= 16) kernel::W32(p_fs_info + 12, 0);
            } else if (fs_info_class == 3 /* FileFsSizeInformation */) {
                if (length >= 24) {
                    kernel::W32(p_fs_info, 0x00100000u);
                    kernel::W32(p_fs_info + 4, 0);
                    kernel::W32(p_fs_info + 8, 0x00080000u);
                    kernel::W32(p_fs_info + 12, 0);
                    kernel::W32(p_fs_info + 16, 32); // 16KB clusters
                    kernel::W32(p_fs_info + 20, 512); // sector size
                }
            } else if (fs_info_class == 4 /* FileFsDeviceInformation */) {
                kernel::W32(p_fs_info, 7); // FILE_DEVICE_DISK
                if (length >= 8) kernel::W32(p_fs_info + 4, 0);
            }
        }

        kernel::Return(ctx, 0u, 5);
    });

    // Ordinal 24: ExQueryNonVolatileSetting (5 args, stdcall = 20 bytes stack)
    // Auto-adapts EEPROM region profile (USA/NTSC-U vs Europe/PAL) from the booted default.xbe certificate.
    kernel::RegisterExport(24, "ExQueryNonVolatileSetting", [](X86Context& ctx, uint8_t*) {
        uint32_t index = kernel::R32(ctx.esp + 4);
        uint32_t type_out = kernel::R32(ctx.esp + 8);
        uint32_t value = kernel::R32(ctx.esp + 12);
        uint32_t len = kernel::R32(ctx.esp + 16);
        uint32_t result_len = kernel::R32(ctx.esp + 20);

        // Read booted XBE certificate GameRegion from guest memory (0x00010000 header).
        // USA / NTSC-U (0x1) and region-free USA builds (0x7) have bit 0 set; PAL-only Europe is 0x4.
        static const bool kIsUsaRegion = []() {
            uint32_t xbe_region = 4u;
            if (game::safe_mem::CanAccess(0x00010118u, 4u)) {
                const uint32_t cert_va = kernel::R32(0x00010118u);
                if (cert_va >= 0x00010000u && game::safe_mem::CanAccess(cert_va + 0xA0u, 4u)) {
                    xbe_region = kernel::R32(cert_va + 0xA0u);
                }
            }
            const bool usa = (xbe_region & 0x00000001u) != 0u;
            LOGR("[OK] kernel: EEPROM profile selected -> %s (XBE GameRegion=0x%X)",
                 usa ? "USA/NTSC-U" : "Europe/PAL", xbe_region);
            return usa;
        }();

        const uint32_t video_flags = kIsUsaRegion
            ? (0x00010000u | 0x00080000u)                  // Widescreen + 480p (NTSC-U 60Hz)
            : (0x00010000u | 0x00080000u | 0x00200000u);   // Widescreen + 480p + PAL60 (Europe)
        const uint32_t dvd_region = kIsUsaRegion ? 1u : 2u;
        const uint32_t av_region = kIsUsaRegion ? 0x00010100u : 0x00400200u;  // NTSC-M vs PAL-I
        const uint32_t game_region = kIsUsaRegion ? 1u : 4u;                  // North America vs Europe

        uint32_t v = 0;
        switch (index) {
            case 7:   v = 1; break;                   // XC_LANGUAGE (1 = English)
            case 8:   v = video_flags; break;         // XC_VIDEO_FLAGS
            case 9:   v = 0; break;                   // XC_AUDIO_FLAGS (stereo)
            case 0xA: v = 0; break;                   // XC_MAX_GAME_SAVE_BLOCKS (0 = unlimited / no parental restriction)
            case 0x11: v = 0; break;                  // XC_PARENTAL_CONTROL_GAMES (0 = all ratings permitted)
            case 0x12: v = dvd_region; break;         // XC_DVD_REGION (1 = USA, 2 = Europe)
            case 0x101:                               // XC_FACTORY_ETHERNET_ADDR (6-byte console MAC)
                if (value && len >= 6) {
                    uint8_t mac[6] = {0x00, 0x50, 0xF2, 0x54, 0x00, 0x79};
                    std::memcpy(kernel::HostPtr(value), mac, 6);
                }
                break;
            case 0x103: v = av_region; break;         // XC_FACTORY_AV_REGION (NTSC-M or PAL-I)
            case 0x104: v = game_region; break;       // XC_FACTORY_GAME_REGION (1 = North America, 4 = Europe)
            default: break;
        }

        if (index == 0xFFFF) {
            // Full 256-byte EEPROM image
            if (type_out) kernel::W32(type_out, 3); // REG_BINARY
            if (value && len >= 0x100) {
                std::memset(kernel::HostPtr(value), 0, len);
                kernel::W32(value + 0x2C, game_region);           // factory game region
                kernel::W32(value + 0x58, av_region);             // factory video standard
                kernel::W32(value + 0xE8, 1);                     // language: English
                kernel::W32(value + 0xEC, video_flags);           // video flags
                kernel::W32(value + 0xF0, 0);                     // audio flags: stereo
            }
            if (result_len) kernel::W32(result_len, 0x100);
            LOGI("kernel: ExQueryNonVolatileSetting(0xFFFF) -> full %s EEPROM image",
                 kIsUsaRegion ? "NTSC-U" : "PAL");
            kernel::Return(ctx, 0u, 5);
            return;
        }

        if (type_out) kernel::W32(type_out, 4); // REG_DWORD
        if (value && len >= 4 && index != 0x101) {
            kernel::W32(value, v);
        }
        if (result_len) kernel::W32(result_len, (index == 0x101) ? 6 : 4);
        LOGI("kernel: ExQueryNonVolatileSetting(index=0x%X) -> 0x%X", index, v);
        kernel::Return(ctx, 0u, 5);
    });
}

}  // namespace game

// DirectSound stream/voice parameter setter null guard to prevent crash at 0x10000000b
X86_FUNC(sub_003C0DC5) {
    uint32_t arg1 = X86_MEM32(ctx.esp + 4);
    uint32_t arg2 = X86_MEM32(ctx.esp + 8);
    if (arg1 >= 0x10000u) {
        uint32_t obj = X86_MEM32(arg1 + 0x10);
        if (obj >= 0x10000u) {
            if (arg2 != 0) {
                X86_MEM8(obj + 0x0B) |= 0x01;
            } else {
                X86_MEM8(obj + 0x0B) &= 0xFE;
            }
        }
    }
    ctx.eax = 0;
    ctx.zf = 1;
    ctx.cf = 0;
    ctx.sf = 0;
    ctx.of = 0;
    ctx.pf = 1;
    ctx.esp += 12;
}

// Voice unlinking null guard
X86_EXTERN_FUNC(__imp__sub_003C0400);
X86_FUNC(sub_003C0400) {
    uint32_t eax = X86_MEM32(ctx.esp + 4);
    if (eax < 0x10000u) { ctx.esp += 8; return; }
    uint32_t ecx = X86_MEM32(eax);
    uint32_t edx = X86_MEM32(eax + 4);
    if (ecx < 0x10000u || edx < 0x10000u) { ctx.esp += 8; return; }
    __imp__sub_003C0400(ctx, base);
}

// Voice mixbins setup null guard
X86_EXTERN_FUNC(__imp__sub_003C0AE2);
X86_FUNC(sub_003C0AE2) {
    uint32_t esi = X86_MEM32(ctx.esp + 4);
    if (esi < 0x10000u || ctx.ecx < 0x10000u) { ctx.esp += 8; return; }
    __imp__sub_003C0AE2(ctx, base);
}

// Voice destructor null guard
X86_EXTERN_FUNC(__imp__sub_003C0B75);
X86_FUNC(sub_003C0B75) {
    if (ctx.ecx < 0x10000u) { ctx.esp += 4; return; }
    __imp__sub_003C0B75(ctx, base);
}

// DirectSound voice / stream null guards to prevent crashes at 0x100000018 and siblings
X86_EXTERN_FUNC(sub_003C772E);
X86_FUNC(sub_003C0BC2) {
    uint32_t eax = X86_MEM32(ctx.esp + 4);
    uint32_t edx = X86_MEM32(ctx.esp + 8);
    if (eax >= 0x10000u) {
        uint32_t ecx = X86_MEM32(eax + 0x10);
        if (ecx >= 0x10000u) {
            X86_MEM32(ecx + 0x18) = edx;
        }
        uint32_t ctrl = X86_MEM32(eax + 0x0C);
        if (ctrl >= 0x10000u) {
            ctx.ecx = ctrl;
            X86_PUSH32(0x3C0BD8u);
            sub_003C772E(ctx, base);
        }
    }
    ctx.esp += 12;
}

X86_EXTERN_FUNC(sub_003C7696);
X86_FUNC(sub_003C0BDB) {
    uint32_t ecx = X86_MEM32(ctx.esp + 4);
    uint32_t edx = X86_MEM32(ctx.esp + 8);
    if (ecx >= 0x10000u) {
        uint32_t eax = X86_MEM32(ecx + 0x10);
        if (eax >= 0x10000u) {
            edx -= X86_MEM32(eax + 0x20);
            X86_MEM32(eax + 0x1C) = edx;
        }
        uint32_t ctrl = X86_MEM32(ecx + 0x0C);
        if (ctrl >= 0x10000u) {
            ctx.ecx = ctrl;
            X86_PUSH32(0x3C0BF4u);
            sub_003C7696(ctx, base);
        }
    }
    ctx.esp += 12;
}

X86_EXTERN_FUNC(__imp__sub_003C0BF7);
X86_FUNC(sub_003C0BF7) {
    uint32_t eax = X86_MEM32(ctx.esp + 4);
    if (eax < 0x10000u) { ctx.esp += 12; return; }
    __imp__sub_003C0BF7(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_003C0C0A);
X86_FUNC(sub_003C0C0A) {
    uint32_t eax = X86_MEM32(ctx.esp + 4);
    if (eax < 0x10000u) { ctx.esp += 12; return; }
    __imp__sub_003C0C0A(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_003C0C1D);
X86_FUNC(sub_003C0C1D) {
    uint32_t eax = X86_MEM32(ctx.esp + 4);
    if (eax < 0x10000u) { ctx.esp += 12; return; }
    __imp__sub_003C0C1D(ctx, base);
}

X86_FUNC(sub_003C0C30) {
    uint32_t edx = X86_MEM32(ctx.esp + 4);
    uint32_t esi = X86_MEM32(ctx.esp + 8);
    if (edx >= 0x10000u) {
        uint32_t eax = X86_MEM32(edx + 0x10);
        if (eax >= 0x10000u) {
            uint32_t ecx = X86_MEM32(eax + 0x20);
            ecx -= esi;
            X86_MEM32(eax + 0x1C) += ecx;
            X86_MEM32(eax + 0x20) = esi;
        }
        uint32_t ctrl = X86_MEM32(edx + 0x0C);
        if (ctrl >= 0x10000u) {
            ctx.ecx = ctrl;
            X86_PUSH32(0x3C0C4Fu);
            sub_003C7696(ctx, base);
        }
    }
    ctx.esp += 12;
}

X86_FUNC(sub_003C0C53) {
    uint32_t esi = X86_MEM32(ctx.esp + 4);
    uint32_t arg2 = X86_MEM32(ctx.esp + 8);
    if (esi >= 0x10000u) {
        uint32_t ecx = X86_MEM32(esi + 0x10);
        if (ecx >= 0x10000u && arg2 != 0) {
            ctx.ecx = ecx;
            X86_PUSH32(arg2);
            X86_PUSH32(0x3C0C64u);
            sub_003C0AE2(ctx, base);
        }
        uint32_t ctrl = X86_MEM32(esi + 0x0C);
        if (ctrl >= 0x10000u) {
            ctx.ecx = ctrl;
            X86_PUSH32(0x3C0C6Cu);
            sub_003C7696(ctx, base);
        }
    }
    ctx.esp += 12;
}

X86_EXTERN_FUNC(__imp__sub_003C0C70);
X86_FUNC(sub_003C0C70) {
    uint32_t eax = X86_MEM32(ctx.esp + 4);
    if (eax < 0x10000u) { ctx.eax = 0; ctx.esp += 8; return; }
    __imp__sub_003C0C70(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_003C0C81);
X86_FUNC(sub_003C0C81) {
    uint32_t eax = X86_MEM32(ctx.esp + 4);
    if (eax < 0x10000u) { ctx.esp += 12; return; }
    __imp__sub_003C0C81(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_003C0C94);
X86_FUNC(sub_003C0C94) {
    uint32_t ecx = X86_MEM32(ctx.esp + 4);
    if (ecx < 0x10000u) {
        ctx.eax = 0;
        ctx.esp += 12;
        return;
    }
    uint32_t eax = X86_MEM32(ecx + 0x10);
    if (eax < 0x10000u || X86_MEM32(eax + 0xB8) == 0) {
        ctx.eax = 0;
        ctx.esp += 12;
        return;
    }
    __imp__sub_003C0C94(ctx, base);
}

// Hardware voice routine null guards (0x100000071 / 0x100000012)
X86_EXTERN_FUNC(__imp__sub_003C772E);
X86_FUNC(sub_003C772E) {
    if (ctx.ecx < 0x10000u) {
        ctx.eax = 0;
        ctx.esp += 4;
        return;
    }
    uint32_t p = X86_MEM32(ctx.ecx + 0x70u);
    if (p < 0x10000u) {
        ctx.eax = 0;
        ctx.esp += 4;
        return;
    }
    __imp__sub_003C772E(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_003C7696);
X86_FUNC(sub_003C7696) {
    if (ctx.ecx < 0x10000u) {
        ctx.eax = 0;
        ctx.esp += 4;
        return;
    }
    __imp__sub_003C7696(ctx, base);
}

// DirectSound Buffer & Stream host implementations for methods that receive host-allocated Voice* objects

// IDirectSoundBuffer::SetPitch(this, lPitch)
// Xbox NV2A MCPX pitch is signed 4.12 fixed-point octaves relative to 48000 Hz (clamped -32767..8191 in sub_003C6788).
X86_FUNC(sub_003C2090) {
    uint32_t obj = X86_MEM32(ctx.esp + 4);
    int32_t pitch = static_cast<int32_t>(X86_MEM32(ctx.esp + 8));
    const int32_t clamped = std::clamp<int32_t>(pitch, -32767, 8191);
    uint32_t base_rate = 0u;
    uint32_t freq_hz = 0u;
    {
        std::lock_guard<sound::SoundMutex> lock(sound::g_lock);
        sound::Voice* v = sound::Find(obj);
        if (v) {
            base_rate = v->rate;
            freq_hz = static_cast<uint32_t>(std::clamp<double>(
                48000.0 * std::pow(2.0, double(clamped) / 4096.0), 100.0, 192000.0));
            v->freq = freq_hz;
        }
    }
    if (freq_hz) game::objlog::LogAudioPitch(obj, false, base_rate, pitch, freq_hz);
    ctx.eax = 0;
    ctx.esp += 12;
}

// IDirectSoundBuffer::SetPan(this, lPan)
X86_FUNC(sub_003C20AC) {
    ctx.eax = 0;
    ctx.esp += 12;
}

// IDirectSoundBuffer::SetEG(this, pEG)
X86_FUNC(sub_003C20C8) {
    ctx.eax = 0;
    ctx.esp += 12;
}

// IDirectSoundBuffer::SetFilter(this, pFilter)
X86_FUNC(sub_003C2240) {
    ctx.eax = 0;
    ctx.esp += 12;
}

X86_FUNC(sub_003C225C) {
    ctx.eax = 0;
    ctx.esp += 12;
}

X86_FUNC(sub_003C2278) {
    ctx.eax = 0;
    ctx.esp += 12;
}

// CDirectSoundStream::SetPitch(this, lPitch)
X86_FUNC(sub_003C2299) {
    uint32_t obj = X86_MEM32(ctx.esp + 4);
    int32_t pitch = static_cast<int32_t>(X86_MEM32(ctx.esp + 8));
    const int32_t clamped = std::clamp<int32_t>(pitch, -32767, 8191);
    uint32_t base_rate = 0u;
    uint32_t freq_hz = 0u;
    {
        std::lock_guard<sound::SoundMutex> lock(sound::g_lock);
        sound::Voice* v = sound::Find(obj);
        if (v) {
            base_rate = v->rate;
            freq_hz = static_cast<uint32_t>(std::clamp<double>(
                48000.0 * std::pow(2.0, double(clamped) / 4096.0), 100.0, 192000.0));
            v->freq = freq_hz;
        }
    }
    if (freq_hz) game::objlog::LogAudioPitch(obj, true, base_rate, pitch, freq_hz);
    ctx.eax = 0;
    ctx.esp += 12;
}

// CDirectSoundStream::SetPan(this, lPan)
X86_FUNC(sub_003C229E) {
    ctx.eax = 0;
    ctx.esp += 12;
}

// CDirectSoundStream::SetEG(this, pEG)
X86_FUNC(sub_003C22A3) {
    ctx.eax = 0;
    ctx.esp += 12;
}

// CDirectSoundStream::SetFilter(this, pFilter)
X86_FUNC(sub_003C22D4) {
    ctx.eax = 0;
    ctx.esp += 12;
}

X86_FUNC(sub_003C22D9) {
    ctx.eax = 0;
    ctx.esp += 12;
}

X86_FUNC(sub_003C22DE) {
    ctx.eax = 0;
    ctx.esp += 12;
}

// CDirectSoundStream::SetVolume(this, lVolume)
X86_FUNC(sub_003C1FAB) {
    uint32_t obj = X86_MEM32(ctx.esp + 4);
    int32_t vol = static_cast<int32_t>(X86_MEM32(ctx.esp + 8));
    std::lock_guard<sound::SoundMutex> lock(sound::g_lock);
    sound::Voice* v = sound::Find(obj);
    if (v) {
        v->volume = sound::Db(vol);
    }
    ctx.eax = 0;
    ctx.esp += 12;
}

X86_FUNC(sub_003C2933) {
    ctx.eax = 0;
    ctx.esp += 12;
}

// sub_003C36E9 (IDirectSound::CreateSoundStream) is implemented in src/game/dsound_stream_bridge.cpp

// Fatal error interceptor: logs original guest error message to logcat & crash log
X86_FUNC(sub_00019070) {
    uint32_t fmt_ptr = X86_MEM32(ctx.esp + 4);
    const char* fmt = (fmt_ptr && base) ? reinterpret_cast<const char*>(base + fmt_ptr) : nullptr;
    if (fmt) {
        char buf[512];
        uint32_t a1 = X86_MEM32(ctx.esp + 8);
        uint32_t a2 = X86_MEM32(ctx.esp + 12);
        uint32_t a3 = X86_MEM32(ctx.esp + 16);
        std::snprintf(buf, sizeof(buf), fmt, a1, a2, a3);
        LOGE("FATAL ERROR from guest: %s", buf);
    } else {
        LOGE("FATAL ERROR from guest (no format string, fmt_ptr=0x%08X)", fmt_ptr);
    }
    std::abort();
}

// Direct3D 8 vertex shader null-dereference guard (0x100000004)
X86_EXTERN_FUNC(__imp__sub_00415440);
X86_FUNC(sub_00415440) {
    uint32_t esi = ctx.ecx;
    if (!esi || !mem::IsCommitted(esi + 0x794)) {
        ctx.esp += 4;
        return;
    }
    uint32_t eax = X86_MEM32(esi + 0x794);
    if (!eax) {
#if HAS_D3D_FvfShader
        X86_MEM32(esi + 0x794) = SYM(D3D_FvfShader);
        eax = SYM(D3D_FvfShader);
#else
        X86_MEM32(esi + 0x794) = 0x00425400u;
        eax = 0x00425400u;
#endif
    }
    if (!mem::IsCommitted(eax + 4)) {
        ctx.esp += 4;
        return;
    }
    __imp__sub_00415440(ctx, base);
}

// XACT multi-core synchronization & CPriorityQueue safety guards.
// On single-core Xbox, XACT protects its event priority queue and voice lists by raising IRQL to
// DISPATCH_LEVEL (CIrql::Raise sub_00405A9E / CIrql::Lower sub_00405AC0). On multi-core Android,
// KfRaiseIrql is thread-local, letting the game thread and XACT audio/DPC thread mutate the same
// heap concurrently (causing SIGSEGV in CPriorityQueue::Swap sub_0040854B during Pulse/heavy SFX).
namespace {
std::recursive_mutex g_xact_irql_mutex;
thread_local int g_xact_irql_depth = 0;

bool XactValidPtr(uint32_t va, uint32_t bytes) {
    return va >= 0x10000u && game::safe_mem::CanAccess(va, bytes);
}
}  // namespace

X86_EXTERN_FUNC(__imp__sub_00405A9E);
X86_FUNC(sub_00405A9E) {
    const uint32_t obj = ctx.ecx;
    g_xact_irql_mutex.lock();
    ++g_xact_irql_depth;
    __imp__sub_00405A9E(ctx, base);
    const bool raised = XactValidPtr(obj, 8u) && (X86_MEM32(obj + 4u) != 0u);
    if (!raised) {
        --g_xact_irql_depth;
        g_xact_irql_mutex.unlock();
    }
}

X86_EXTERN_FUNC(__imp__sub_00405AC0);
X86_FUNC(sub_00405AC0) {
    const uint32_t obj = ctx.ecx;
    const bool was_raised = XactValidPtr(obj, 8u) && (X86_MEM32(obj + 4u) != 0u);
    __imp__sub_00405AC0(ctx, base);
    if (was_raised && g_xact_irql_depth > 0) {
        --g_xact_irql_depth;
        g_xact_irql_mutex.unlock();
    }
}

// CPriorityQueue::Move(dstIdx, srcIdx) [__thiscall ret 0x08]
X86_EXTERN_FUNC(__imp__sub_0040851A);
X86_FUNC(sub_0040851A) {
    std::lock_guard<std::recursive_mutex> lk(g_xact_irql_mutex);
    const uint32_t q = ctx.ecx;
    const uint32_t dst_idx = XactValidPtr(ctx.esp + 4u, 4u) ? X86_MEM32(ctx.esp + 4u) : 0u;
    const uint32_t src_idx = XactValidPtr(ctx.esp + 8u, 4u) ? X86_MEM32(ctx.esp + 8u) : 0u;
    if (!XactValidPtr(q, 12u)) { ctx.esp += 12u; return; }
    const uint32_t arr = X86_MEM32(q);
    const uint32_t cap = X86_MEM32(q + 4u);
    const uint32_t cnt = X86_MEM32(q + 8u);
    if (!XactValidPtr(arr, 4u) || cnt == 0u || cnt > cap ||
        dst_idx == 0u || dst_idx > cnt || src_idx == 0u || src_idx > cnt) {
        ctx.esp += 12u;
        return;
    }
    if (dst_idx != src_idx) {
        const uint32_t src_slot = arr + (src_idx - 1u) * 4u;
        const uint32_t dst_slot = arr + (dst_idx - 1u) * 4u;
        if (!XactValidPtr(src_slot, 4u) || !XactValidPtr(dst_slot, 4u)) {
            ctx.esp += 12u;
            return;
        }
        const uint32_t node = X86_MEM32(src_slot);
        if (!XactValidPtr(node, 10u)) {
            X86_MEM32(src_slot) = 0u;
            ctx.esp += 12u;
            return;
        }
    }
    __imp__sub_0040851A(ctx, base);
}

// CPriorityQueue::Swap(idx1, idx2) [__thiscall ret 0x08]
X86_EXTERN_FUNC(__imp__sub_0040854B);
X86_FUNC(sub_0040854B) {
    std::lock_guard<std::recursive_mutex> lk(g_xact_irql_mutex);
    const uint32_t q = ctx.ecx;
    const uint32_t idx1 = XactValidPtr(ctx.esp + 4u, 4u) ? X86_MEM32(ctx.esp + 4u) : 0u;
    const uint32_t idx2 = XactValidPtr(ctx.esp + 8u, 4u) ? X86_MEM32(ctx.esp + 8u) : 0u;
    if (!XactValidPtr(q, 12u)) { ctx.esp += 12u; return; }
    const uint32_t arr = X86_MEM32(q);
    const uint32_t cap = X86_MEM32(q + 4u);
    const uint32_t cnt = X86_MEM32(q + 8u);
    if (!XactValidPtr(arr, 4u) || cnt == 0u || cnt > cap ||
        idx1 == 0u || idx1 > cnt || idx2 == 0u || idx2 > cnt) {
        ctx.esp += 12u;
        return;
    }
    const uint32_t s1 = arr + (idx1 - 1u) * 4u;
    const uint32_t s2 = arr + (idx2 - 1u) * 4u;
    if (!XactValidPtr(s1, 4u) || !XactValidPtr(s2, 4u) ||
        !XactValidPtr(X86_MEM32(s1), 10u) || !XactValidPtr(X86_MEM32(s2), 10u)) {
        ctx.esp += 12u;
        return;
    }
    __imp__sub_0040854B(ctx, base);
}

// CPriorityQueue::Pop() [__thiscall ret]
X86_EXTERN_FUNC(__imp__sub_00408B9A);
X86_FUNC(sub_00408B9A) {
    std::lock_guard<std::recursive_mutex> lk(g_xact_irql_mutex);
    const uint32_t q = ctx.ecx;
    if (!XactValidPtr(q, 12u)) { ctx.eax = 0u; ctx.esp += 4u; return; }
    const uint32_t arr = X86_MEM32(q);
    const uint32_t cap = X86_MEM32(q + 4u);
    const uint32_t cnt = X86_MEM32(q + 8u);
    if (cnt == 0u || cnt > cap || !XactValidPtr(arr, 4u) || !XactValidPtr(X86_MEM32(arr), 10u)) {
        if (cnt > cap) X86_MEM32(q + 8u) = 0u;
        ctx.eax = 0u;
        ctx.esp += 4u;
        return;
    }
    __imp__sub_00408B9A(ctx, base);
}

// CPriorityQueue::Push(node) [__thiscall ret 0x04]
X86_EXTERN_FUNC(__imp__sub_00408C22);
X86_FUNC(sub_00408C22) {
    std::lock_guard<std::recursive_mutex> lk(g_xact_irql_mutex);
    const uint32_t q = ctx.ecx;
    const uint32_t node = XactValidPtr(ctx.esp + 4u, 4u) ? X86_MEM32(ctx.esp + 4u) : 0u;
    if (!XactValidPtr(q, 12u) || !XactValidPtr(node, 10u) || !XactValidPtr(X86_MEM32(q), 4u)) {
        ctx.eax = 0x80070057u;
        ctx.esp += 8u;
        return;
    }
    __imp__sub_00408C22(ctx, base);
}

// CPriorityQueue::Remove(node) [__thiscall ret 0x04]
X86_EXTERN_FUNC(__imp__sub_00408F83);
X86_FUNC(sub_00408F83) {
    std::lock_guard<std::recursive_mutex> lk(g_xact_irql_mutex);
    const uint32_t q = ctx.ecx;
    const uint32_t node = XactValidPtr(ctx.esp + 4u, 4u) ? X86_MEM32(ctx.esp + 4u) : 0u;
    if (!XactValidPtr(q, 12u) || !XactValidPtr(node, 10u)) {
        ctx.esp += 8u;
        return;
    }
    const uint32_t arr = X86_MEM32(q);
    const uint32_t cap = X86_MEM32(q + 4u);
    const uint32_t cnt = X86_MEM32(q + 8u);
    if (!XactValidPtr(arr, 4u) || cnt == 0u || cnt > cap) {
        X86_MEM16(node + 8u) = 0u;
        ctx.esp += 8u;
        return;
    }
    uint16_t idx = X86_MEM16(node + 8u);
    const bool match = (idx >= 1u && idx <= cnt &&
                        XactValidPtr(arr + uint32_t(idx - 1u) * 4u, 4u) &&
                        X86_MEM32(arr + uint32_t(idx - 1u) * 4u) == node);
    if (!match) {
        uint16_t found = 0u;
        const uint32_t scan_n = std::min<uint32_t>(cnt, 4096u);
        for (uint32_t i = 0; i < scan_n; ++i) {
            const uint32_t slot = arr + i * 4u;
            if (!XactValidPtr(slot, 4u)) break;
            if (X86_MEM32(slot) == node) {
                found = static_cast<uint16_t>(i + 1u);
                break;
            }
        }
        if (found == 0u) {
            X86_MEM16(node + 8u) = 0u;
            ctx.esp += 8u;
            return;
        }
        X86_MEM16(node + 8u) = found;
    }
    __imp__sub_00408F83(ctx, base);
}

// Sound engine voice & stream unallocated channel safety guards
X86_EXTERN_FUNC(__imp__sub_0040F198);
X86_FUNC(sub_0040F198) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) {
        ctx.eax = 0;
        ctx.esp += 4;
        return;
    }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && !strm) {
        ctx.eax = 0;
        ctx.esp += 4;
        return;
    }
    if (!buf && strm) {
        if (strm < 0x10000u || !mem::IsCommitted(strm)) {
            ctx.eax = 0;
            ctx.esp += 4;
            return;
        }
        uint32_t vt = X86_MEM32(strm);
        if (vt < 0x10000u || !mem::IsCommitted(vt + 0x0Cu)) {
            ctx.eax = 0;
            ctx.esp += 4;
            return;
        }
    }
    __imp__sub_0040F198(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F6EF);
X86_FUNC(sub_0040F6EF) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) {
        ctx.eax = 0;
        ctx.esp += 8;
        return;
    }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && !strm) {
        uint32_t out_ptr = X86_MEM32(ctx.esp + 4);
        if (out_ptr >= 0x10000u && mem::IsCommitted(out_ptr)) {
            X86_MEM32(out_ptr) = 0;
        }
        ctx.eax = 0;
        ctx.esp += 8;
        return;
    }
    if (!buf && strm) {
        if (strm < 0x10000u || !mem::IsCommitted(strm)) {
            uint32_t out_ptr = X86_MEM32(ctx.esp + 4);
            if (out_ptr >= 0x10000u && mem::IsCommitted(out_ptr)) {
                X86_MEM32(out_ptr) = 0;
            }
            ctx.eax = 0;
            ctx.esp += 8;
            return;
        }
        uint32_t vt = X86_MEM32(strm);
        if (vt < 0x10000u || !mem::IsCommitted(vt + 0x0Cu)) {
            uint32_t out_ptr = X86_MEM32(ctx.esp + 4);
            if (out_ptr >= 0x10000u && mem::IsCommitted(out_ptr)) {
                X86_MEM32(out_ptr) = 0;
            }
            ctx.eax = 0;
            ctx.esp += 8;
            return;
        }
    }
    __imp__sub_0040F6EF(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F735);
X86_FUNC(sub_0040F735) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 12; return; }
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (strm < 0x10000u || !mem::IsCommitted(strm)) { ctx.eax = 0; ctx.esp += 12; return; }
    uint32_t vt = X86_MEM32(strm);
    if (vt < 0x10000u || !mem::IsCommitted(vt + 0x10u)) { ctx.eax = 0; ctx.esp += 12; return; }
    __imp__sub_0040F735(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F76F);
X86_FUNC(sub_0040F76F) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 4; return; }
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (strm < 0x10000u || !mem::IsCommitted(strm)) { ctx.eax = 0; ctx.esp += 4; return; }
    uint32_t vt = X86_MEM32(strm);
    if (vt < 0x10000u || !mem::IsCommitted(vt + 0x18u)) { ctx.eax = 0; ctx.esp += 4; return; }
    __imp__sub_0040F76F(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F7DD);
X86_FUNC(sub_0040F7DD) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 4; return; }
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (strm < 0x10000u || !mem::IsCommitted(strm)) { ctx.eax = 0; ctx.esp += 4; return; }
    uint32_t vt = X86_MEM32(strm);
    if (vt < 0x10000u || !mem::IsCommitted(vt + 0x14u)) { ctx.eax = 0; ctx.esp += 4; return; }
    __imp__sub_0040F7DD(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F7A1);
X86_FUNC(sub_0040F7A1) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 16; return; }
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (strm < 0x10000u || !mem::IsCommitted(strm)) { ctx.eax = 0; ctx.esp += 16; return; }
    __imp__sub_0040F7A1(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F229);
X86_FUNC(sub_0040F229) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 8; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && (!strm || strm < 0x10000u || !mem::IsCommitted(strm))) {
        ctx.eax = 0;
        ctx.esp += 8;
        return;
    }
    __imp__sub_0040F229(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F304);
X86_FUNC(sub_0040F304) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 8; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && (!strm || strm < 0x10000u || !mem::IsCommitted(strm))) {
        ctx.eax = 0;
        ctx.esp += 8;
        return;
    }
    __imp__sub_0040F304(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F34A);
X86_FUNC(sub_0040F34A) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 12; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && (!strm || strm < 0x10000u || !mem::IsCommitted(strm))) {
        ctx.eax = 0;
        ctx.esp += 12;
        return;
    }
    __imp__sub_0040F34A(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F390);
X86_FUNC(sub_0040F390) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 4; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && (!strm || strm < 0x10000u || !mem::IsCommitted(strm))) {
        ctx.eax = 0;
        ctx.esp += 4;
        return;
    }
    __imp__sub_0040F390(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F3DA);
X86_FUNC(sub_0040F3DA) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 12; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && (!strm || strm < 0x10000u || !mem::IsCommitted(strm))) {
        ctx.eax = 0;
        ctx.esp += 12;
        return;
    }
    __imp__sub_0040F3DA(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F420);
X86_FUNC(sub_0040F420) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 12; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && (!strm || strm < 0x10000u || !mem::IsCommitted(strm))) {
        ctx.eax = 0;
        ctx.esp += 12;
        return;
    }
    __imp__sub_0040F420(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F466);
X86_FUNC(sub_0040F466) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 12; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    if (!buf || buf < 0x10000u || !mem::IsCommitted(buf)) {
        ctx.eax = 0;
        ctx.esp += 12;
        return;
    }
    __imp__sub_0040F466(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F4DA);
X86_FUNC(sub_0040F4DA) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 12; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && (!strm || strm < 0x10000u || !mem::IsCommitted(strm))) {
        ctx.eax = 0;
        ctx.esp += 12;
        return;
    }
    __imp__sub_0040F4DA(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F520);
X86_FUNC(sub_0040F520) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 8; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && (!strm || strm < 0x10000u || !mem::IsCommitted(strm))) {
        ctx.eax = 0;
        ctx.esp += 8;
        return;
    }
    __imp__sub_0040F520(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F566);
X86_FUNC(sub_0040F566) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 8; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && (!strm || strm < 0x10000u || !mem::IsCommitted(strm))) {
        ctx.eax = 0;
        ctx.esp += 8;
        return;
    }
    __imp__sub_0040F566(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F5AC);
X86_FUNC(sub_0040F5AC) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 8; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && (!strm || strm < 0x10000u || !mem::IsCommitted(strm))) {
        ctx.eax = 0;
        ctx.esp += 8;
        return;
    }
    __imp__sub_0040F5AC(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F663);
X86_FUNC(sub_0040F663) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 8; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && (!strm || strm < 0x10000u || !mem::IsCommitted(strm))) {
        ctx.eax = 0;
        ctx.esp += 8;
        return;
    }
    __imp__sub_0040F663(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_0040F6A9);
X86_FUNC(sub_0040F6A9) {
    uint32_t esi = ctx.ecx;
    if (esi < 0x10000u) { ctx.eax = 0; ctx.esp += 8; return; }
    uint32_t buf = X86_MEM32(esi + 0x1Cu);
    uint32_t strm = X86_MEM32(esi + 0x20u);
    if (!buf && (!strm || strm < 0x10000u || !mem::IsCommitted(strm))) {
        ctx.eax = 0;
        ctx.esp += 8;
        return;
    }
    __imp__sub_0040F6A9(ctx, base);
}

// Native CRT memcpy / memmove replacement (0x002DB4C0)
// Overrides the weak recompiled CRT memcpy assembly routine.
// In MSVC CRT x86, memcpy is an alias for memmove (handles overlapping ranges).
// cdecl calling convention:
//   [esp + 4]  = dest
//   [esp + 8]  = src
//   [esp + 12] = count
// Return value: eax = dest.
// Callee pops return address (esp += 4), caller cleans arguments (add esp, 12).
X86_FUNC(sub_002DB4C0) {
    uint32_t dest  = X86_MEM32(ctx.esp + 4);
    uint32_t src   = X86_MEM32(ctx.esp + 8);
    uint32_t count = X86_MEM32(ctx.esp + 12);
    if (count != 0 && dest >= 0x10000u && src >= 0x10000u) {
        std::memmove(base + dest, base + src, count);
    }
    ctx.eax = dest;
    ctx.esp += 4;
}

// Fallback stubs for internal memcpy labels if ever targeted indirectly
X86_FUNC(sub_002DB61C) { ctx.esp += 4; }
X86_FUNC(sub_002DB624) { ctx.esp += 4; }
X86_FUNC(sub_002DB630) { ctx.esp += 4; }
X86_FUNC(sub_002DB644) { ctx.esp += 4; }

// sub_002DE0AA: CRT buffer / stream table initializer (called from sub_002DFFB9 during CRT constructor loop)
// In the original XBE binary, this function begins at 0x002DE0AA.
// In MSVC CRT, this sets up default buffer pointers for standard stream table at 0x4B5DC8.
X86_EXTERN_FUNC(sub_002E25B5);
X86_FUNC(sub_002DE0AA) {
    LOGI("guest: sub_002DE0AA (CRT buffer table init) starting...");
    uint32_t saved_esi = ctx.esi;
    uint32_t saved_edi = ctx.edi;

    uint32_t esi = 0;
    uint32_t edi = 0x55C148u;

    while (esi < 0x24u) {
        uint32_t flag = X86_MEM32(esi * 8u + 0x4B5DCCu);
        if (flag == 1) {
            uint32_t entry = esi * 8u + 0x4B5DC8u;
            X86_MEM32(entry) = edi;
            // Push arguments for sub_002E25B5(pBuffer, 0xFA0)
            X86_PUSH32(0xFA0u);
            X86_PUSH32(edi);
            edi += 0x1Cu;
            X86_PUSH32(0x2DE0D5u); // return address for sub_002E25B5
            sub_002E25B5(ctx, base);
            ctx.esp += 8; // clean up args (0xFA0 and edi)

            if (ctx.eax == 0) {
                X86_MEM32(esi * 8u + 0x4B5DC8u) = 0;
                ctx.eax = 0;
                ctx.edi = saved_edi;
                ctx.esi = saved_esi;
                ctx.esp += 4; // pop caller return address
                LOGE("guest: sub_002DE0AA failed to allocate CRT buffer at index %u", esi);
                return;
            }
        }
        esi++;
    }

    ctx.eax = 1;
    ctx.edi = saved_edi;
    ctx.esi = saved_esi;
    ctx.esp += 4; // pop caller return address
    LOGI("guest: sub_002DE0AA (CRT buffer table init) completed successfully");
}

// ============================================================================
// Midnight Club 3: XDK CRT & Filesystem Initialization Bridges and Overrides
// ============================================================================

// sub_000142B9: Queries XC_MAX_GAME_SAVE_BLOCKS parental limit via ExQueryNonVolatileSetting(0xA).
// When unset/disabled, it returns 0.
// Caller compares Certificate->AllowedSaveBlocks (0) against eax.
// If edi (0) < eax, it triggers FATAL EXIT 4 (parental save block limit exceeded).
// Returning 0 ensures edi (0) >= eax (0) is true (jae taken), allowing pre-init to proceed.
X86_FUNC(sub_000142B9) {
    LOGI("guest: sub_000142B9() -> querying XC_MAX_GAME_SAVE_BLOCKS limit (returning 0)");
    ctx.eax = 0;
    ctx.esp += 4;
}

// Fallback label for sub_000142BD if ever targeted indirectly
X86_FUNC(sub_000142BD) {
    LOGI("guest: sub_000142BD() -> querying XC_MAX_GAME_SAVE_BLOCKS limit (returning 0)");
    ctx.eax = 0;
    ctx.esp += 4;
}

// Note: sub_0001461D (XMountUtilityDrive) is already implemented by xapi.cpp

// sub_00013136 (CRT C pre-initializers: iterates table 0x4a8140 .. 0x4a814c):
X86_EXTERN_FUNC(__imp__sub_00013136);
X86_FUNC(sub_00013136) {
    LOGI("guest: sub_00013136 (CRT pre-initializers __xp_a..__xp_z) starting...");
    __imp__sub_00013136(ctx, base);
    LOGI("guest: sub_00013136 (CRT pre-initializers) completed, __pioinfo[0]=0x%08X",
         X86_MEM32(0x5696c0u));
}

// sub_002DFFB9 (CRT thread/buffer initialization table entry at 0x4a8144):
X86_EXTERN_FUNC(__imp__sub_002DFFB9);
X86_FUNC(sub_002DFFB9) {
    LOGI("guest: sub_002DFFB9 (CRT buffer/thread init) starting...");
    __imp__sub_002DFFB9(ctx, base);
    LOGI("guest: sub_002DFFB9 completed, esp=0x%08X, esi=0x%08X", ctx.esp, ctx.esi);
}

// sub_002E0023 (CRT shutdown callback registration continuation):
X86_EXTERN_FUNC(__imp__sub_002E0023);
X86_FUNC(sub_002E0023) {
    LOGI("guest: sub_002E0023 (CRT shutdown callback reg) starting...");
    __imp__sub_002E0023(ctx, base);
    LOGI("guest: sub_002E0023 completed, esp=0x%08X, esi=0x%08X", ctx.esp, ctx.esi);
}

// sub_002E21DB (CRT _ioinit table entry at 0x4a8148):
X86_EXTERN_FUNC(__imp__sub_002E21DB);
X86_FUNC(sub_002E21DB) {
    LOGI("guest: sub_002E21DB (_ioinit) starting...");
    __imp__sub_002E21DB(ctx, base);
    LOGI("guest: sub_002E21DB (_ioinit) completed, __pioinfo[0]=0x%08X", X86_MEM32(0x5696c0u));
}

// sub_002E181E (CRT file handle table initialization at 0x4ad268):
X86_EXTERN_FUNC(__imp__sub_002E181E);
X86_FUNC(sub_002E181E) {
    LOGI("guest: sub_002E181E (CRT file handle init) starting, __pioinfo[0]=0x%08X", X86_MEM32(0x5696c0u));
    __imp__sub_002E181E(ctx, base);
    LOGI("guest: sub_002E181E completed");
}

// ============================================================================
// CRT Static Initialization (sub_000130DE) & Work Queue (sub_0020DE40) Overrides
// ============================================================================

// sub_000130DE: CRT static initialization (Loop 1: initializers, Loop 2: static constructors).
// In the original XBE binary, 0x130DE executed Loop 1 over [0x4ad25c, 0x4ad278), then fell through into
// 0x13116 (Loop 2) iterating over [0x4a8150, 0x4ad258) which runs 337 static C++ constructors.
// In the static recompilation, Loop 2 relied on guest ctx.esi as loop counter. If any constructor clobbered
// esi or changed stack layout, the loop terminated prematurely, skipping essential object initializations
// (such as sub_003783C0 at 0x4aa5f8, which creates the work queue semaphores).
// Here we implement the loops natively with protected C++ local iteration and caller-stack preservation.
X86_FUNC(sub_000130DE) {
    LOGI("guest: sub_000130DE (CRT init) -> executing Loop 1 (pre-initializers)");
    uint32_t init_hook = X86_MEM32(0x4b5d0cu);
    if (init_hook != 0) {
        uint32_t saved_esp = ctx.esp;
        X86_PUSH32(0x130E9u);
        x86_icall(ctx, base, init_hook);
        ctx.esp = saved_esp;
    }
    for (uint32_t cur = 0x4ad25cu; cur < 0x4ad278u; cur += 4) {
        uint32_t fn = X86_MEM32(cur);
        if (fn != 0 && fn != 0xFFFFFFFFu) {
            uint32_t saved_esp = ctx.esp;
            X86_PUSH32(0x13108u);
            x86_icall(ctx, base, fn);
            ctx.esp = saved_esp;
        }
    }

    LOGI("guest: sub_000130DE (CRT init) -> executing Loop 2 (337 static C++ constructors)");
    uint32_t count = 0;
    for (uint32_t cur = 0x4a8150u; cur < 0x4ad258u; cur += 4) {
        uint32_t fn = X86_MEM32(cur);
        if (fn != 0 && fn != 0xFFFFFFFFu) {
            uint32_t saved_esp = ctx.esp;
            X86_PUSH32(0x1312Cu);
            x86_icall(ctx, base, fn);
            ctx.esp = saved_esp;
            count++;
        }
    }
    LOGI("guest: sub_000130DE (CRT init) completed successfully: %u constructors executed", count);
    LOGI("guest: post-init queue semaphore [0x534A98]=0x%08X, mutex [0x534A94]=0x%08X",
         X86_MEM32(0x534A98u), X86_MEM32(0x534A94u));

    // sub_000130DE is called via `call 0x130de`, so callee pops return address:
    ctx.esp += 4;
}

// sub_00013116: Stub override in case it is called independently.
X86_FUNC(sub_00013116) {
    ctx.esp += 4;
}

// sub_0020DE40: Work queue pop wait method (__thiscall, this pointer in ctx.ecx).
// Fetches queue task semaphore handle at [this + 0x150] = [0x534A98] and mutex at [this + 0x14C] = [0x534A94].
// If static initialization had not yet executed sub_003783C0 (which initializes the queue synchronization handles),
// we lazily initialize them here to guarantee valid handles for WaitForSingleObject.
X86_EXTERN_FUNC(__imp__sub_0020DE40);
X86_EXTERN_FUNC(sub_003783C0);
X86_FUNC(sub_0020DE40) {
    uint32_t this_ptr = ctx.ecx;
    if (X86_MEM32(0x534A98u) == 0 || X86_MEM32(0x534A94u) == 0) {
        LOGW("guest: sub_0020DE40: queue semaphores uninitialized! Initializing via sub_003783C0...");
        uint32_t saved_esp = ctx.esp;
        uint32_t saved_ecx = ctx.ecx;
        X86_PUSH32(0x20DE40u);
        sub_003783C0(ctx, base);
        ctx.esp = saved_esp;
        ctx.ecx = saved_ecx;
        LOGI("guest: queue semaphores initialized: sem=0x%08X, mutex=0x%08X",
             X86_MEM32(0x534A98u), X86_MEM32(0x534A94u));
    }
    ctx.ecx = this_ptr;
    __imp__sub_0020DE40(ctx, base);
}

// ============================================================================
// Win32 / Xbox Error Reporting Overrides (Thread-Safe & NULL-Safe)
// ============================================================================

static thread_local uint32_t t_guest_last_error = 0;

// sub_00013187: Win32 SetLastError(dwErrCode).
// In original binary, writes dwErrCode to [eax + 8] where eax = [StackBase + _tls_index*4].
// If TLS block was not allocated for the calling worker thread, eax was NULL causing SIGSEGV at 0x100000008.
X86_FUNC(sub_00013187) {
    uint32_t dwErrCode = X86_MEM32(ctx.esp + 4);
    t_guest_last_error = dwErrCode;
    uint32_t stack_base = ctx.fs_base ? X86_MEM32(ctx.fs_base + 0x4u) : 0;
    uint32_t tls_idx = X86_MEM32(0x4cb678u);
    if (stack_base != 0) {
        uint32_t tls_ptr = X86_MEM32(stack_base + tls_idx * 4u);
        if (tls_ptr != 0) {
            X86_MEM32(tls_ptr + 8u) = dwErrCode;
        }
    }
    // ret 4: pop 4-byte argument + 4-byte return address
    ctx.esp += 8;
}

// sub_0001315F: Win32 GetLastError().
// Returns last error code in ctx.eax.
X86_FUNC(sub_0001315F) {
    uint32_t err = t_guest_last_error;
    uint32_t stack_base = ctx.fs_base ? X86_MEM32(ctx.fs_base + 0x4u) : 0;
    uint32_t tls_idx = X86_MEM32(0x4cb678u);
    if (stack_base != 0) {
        uint32_t tls_ptr = X86_MEM32(stack_base + tls_idx * 4u);
        if (tls_ptr != 0) {
            err = X86_MEM32(tls_ptr + 8u);
        }
    }
    ctx.eax = err;
    // ret: pop 4-byte return address
    ctx.esp += 4;
}

// sub_0001317D: Continuation stub for sub_0001315F if reached directly.
X86_FUNC(sub_0001317D) {
    ctx.eax = t_guest_last_error;
    ctx.esp += 4;
}

// sub_000131B5: Win32 BaseSetLastNTError(NTSTATUS Status).
// Translates NTSTATUS to DOS error via RtlNtStatusToDosError at [0x447720],
// stores it in SetLastError, and returns the DOS error in ctx.eax.
X86_FUNC(sub_000131B5) {
    uint32_t status = X86_MEM32(ctx.esp + 4);
    uint32_t pfnRtlNtStatusToDosError = X86_MEM32(0x447720u);
    uint32_t dos_err = status;
    if (pfnRtlNtStatusToDosError != 0) {
        uint32_t saved_esp = ctx.esp;
        X86_PUSH32(status);
        X86_PUSH32(0x131BFu);
        x86_icall(ctx, base, pfnRtlNtStatusToDosError);
        dos_err = ctx.eax;
        ctx.esp = saved_esp;
    }
    t_guest_last_error = dos_err;
    uint32_t stack_base = ctx.fs_base ? X86_MEM32(ctx.fs_base + 0x4u) : 0;
    uint32_t tls_idx = X86_MEM32(0x4cb678u);
    if (stack_base != 0) {
        uint32_t tls_ptr = X86_MEM32(stack_base + tls_idx * 4u);
        if (tls_ptr != 0) {
            X86_MEM32(tls_ptr + 8u) = dos_err;
        }
    }
    ctx.eax = dos_err;
    // ret 4: pop 4-byte argument + 4-byte return address
    ctx.esp += 8;
}

// sub_002D2410: Display mode table initialization (resolutions, refresh rates, aspect ratios).
X86_EXTERN_FUNC(__imp__sub_002D2410);
X86_FUNC(sub_002D2410) {
    LOGI("guest: sub_002D2410 (Display Mode Table Init) starting...");
    __imp__sub_002D2410(ctx, base);
    LOGI("guest: sub_002D2410 completed (refresh=%u Hz)", X86_MEM32(0x4b4e80u));
}

// sub_00017121: Win32 CreateSemaphoreA wrapper.
// In the clean recompilation, sub_00017121 safely falls through into sub_00017122.
X86_EXTERN_FUNC(__imp__sub_00017121);
X86_FUNC(sub_00017121) {
    LOGI("guest: sub_00017121 (CreateSemaphoreA) starting, initial=%u, max=%u",
         X86_MEM32(ctx.esp + 8), X86_MEM32(ctx.esp + 12));
    __imp__sub_00017121(ctx, base);
    LOGI("guest: sub_00017121 (CreateSemaphoreA) completed, handle=0x%08X", ctx.eax);
}

// Per-handle striped guest file I/O locks so radio/audio reads never stall behind world-chunk reads.
constexpr uint32_t kGuestIoStripes = 64u;
static std::recursive_mutex g_guest_io_locks[kGuestIoStripes];

// sub_0001751A: Win32 ReadFile(hFile, lpBuffer, nBytesToRead, lpNumberOfBytesRead, lpOverlapped)
// Protect concurrent background streaming threads sharing the same handle without global serialization.
X86_EXTERN_FUNC(__imp__sub_0001751A);
X86_FUNC(sub_0001751A) {
    const uint32_t hFile = X86_MEM32(ctx.esp + 4);
    const uint32_t nBytes = X86_MEM32(ctx.esp + 12);
    std::lock_guard<std::recursive_mutex> lock(g_guest_io_locks[(hFile >> 2) & (kGuestIoStripes - 1u)]);
    __imp__sub_0001751A(ctx, base);
    if (!ctx.eax) {
        LOGW("guest: sub_0001751A (ReadFile) failed, handle=0x%08X, req=%u", hFile, nBytes);
    }
}

// sub_002D2850: Direct3D initialization and CDevice configuration (XDK 5849)
X86_EXTERN_FUNC(__imp__sub_002D2850);
X86_FUNC(sub_002D2850) {
    LOGI("guest: sub_002D2850 (Direct3D CreateDevice & CDevice setup) starting...");
    __imp__sub_002D2850(ctx, base);
    LOGI("guest: sub_002D2850 completed with result=0x%08X (CDevice=0x%08X)", ctx.eax, X86_MEM32(0x55B9C8u));
}

// sub_00012EA4: Mounts \??\T: (TDATA) and \??\U: (UDATA) for title 0x54540079.
// Calling convention: stdcall with 2 arguments (8 bytes) + return address (4 bytes) = 12 bytes.
X86_FUNC(sub_00012EA4) {
    uint32_t title_id = X86_MEM32(ctx.esp + 4);
    uint32_t name_ptr = X86_MEM32(ctx.esp + 8);
    LOGI("guest: sub_00012EA4(title_id=0x%08X, name_ptr=0x%08X) -> mounting T: and U:", title_id, name_ptr);
    std::string t_host = kernel::ResolvePath("\\Device\\Harddisk0\\Partition1\\TDATA\\54540079", 0);
    std::string u_host = kernel::ResolvePath("\\Device\\Harddisk0\\Partition1\\UDATA\\54540079", 0);
    std::error_code ec;
    if (!t_host.empty()) std::filesystem::create_directories(t_host, ec);
    if (!u_host.empty()) std::filesystem::create_directories(u_host, ec);
    kernel::CreateSymbolicLink("\\??\\T:", "\\Device\\Harddisk0\\Partition1\\TDATA\\54540079");
    kernel::CreateSymbolicLink("\\??\\U:", "\\Device\\Harddisk0\\Partition1\\UDATA\\54540079");
    ctx.eax = 0; // STATUS_SUCCESS
    ctx.esp += 12;
}

// sub_00012F5E: Verifies partition 1 cluster size is 16KB.
// Calling convention: stdcall with 1 argument (4 bytes) + return address (4 bytes) = 8 bytes.
X86_FUNC(sub_00012F5E) {
    LOGI("guest: sub_00012F5E() -> verifying cluster size (STATUS_SUCCESS)");
    ctx.eax = 0; // STATUS_SUCCESS
    ctx.esp += 8;
}

// sub_00012EF9: Fatal exit handler that reboots to the Xbox dashboard.
X86_EXTERN_FUNC(__imp__sub_00012EF9);
X86_FUNC(sub_00012EF9) {
    uint32_t arg1 = X86_MEM32(ctx.esp + 4);
    uint32_t arg2 = X86_MEM32(ctx.esp + 8);
    uint32_t arg3 = X86_MEM32(ctx.esp + 12);
    LOGE("guest: sub_00012EF9 (FATAL EXIT) called! arg1=%u, arg2=%u, arg3=0x%X", arg1, arg2, arg3);
    __imp__sub_00012EF9(ctx, base);
}

// sub_0001354A: Writes arg*3 to [[fs:[0x28]+0x44]+0x14] (Xbox KTHREAD->ApcState.Process quantum).
// Host kernel thread blocks zero-init KTHREAD+0x44, causing a null+0x14 SIGSEGV on loading threads.
X86_EXTERN_FUNC(__imp__sub_0001354A);
X86_FUNC(sub_0001354A) {
    const uint32_t kthread =
        (ctx.fs_base != 0u && game::safe_mem::CanAccess(ctx.fs_base + 0x28u, 4u))
            ? kernel::R32(ctx.fs_base + 0x28u)
            : 0u;
    const uint32_t proc =
        (kthread != 0u && game::safe_mem::CanAccess(kthread + 0x44u, 4u))
            ? kernel::R32(kthread + 0x44u)
            : 0u;
    if (proc != 0u && game::safe_mem::CanAccess(proc + 0x14u, 4u)) {
        __imp__sub_0001354A(ctx, base);
        return;
    }
    static std::atomic<bool> s_logged_skip{false};
    if (!s_logged_skip.exchange(true, std::memory_order_relaxed)) {
        LOGI("guest: sub_0001354A skipped null KTHREAD+0x44 (kthread=0x%08X)", kthread);
    }
    ctx.eax = 0;
    ctx.esp += 8;  // stdcall ret 0x04
}

// ============================================================================
// Native Guest Heap Allocator Subsystem
// Intrusive segregated boundary-tag coalescing allocator (zero host malloc per
// alloc/free, O(1) immediate forward/backward coalescing & wilderness shrink).
// Fully compliant with Microsoft NT HEAP_ENTRY header layout at [user_ptr - 16].
// ============================================================================
namespace guest_heap {

constexpr uint8_t kEntryBusy = 0x01u;
constexpr uint8_t kPrevFree  = 0x02u;
constexpr uint32_t kMinChunk = 32u;
constexpr uint32_t kNumBins  = 32u;

static std::mutex g_heap_mutex;
static uint32_t g_heap_base = 0x00590000u;
static uint32_t g_heap_start = 0x00591000u;
static uint32_t g_heap_top = 0x00591000u;
static uint32_t g_heap_committed = 0u;
static uint32_t g_bins[kNumBins] = {};
static uint32_t g_bin_mask = 0u;

static inline uint32_t BinForSize(uint32_t total) {
    // Bins 0..15: exact 16-byte classes for 32, 48, ..., 272 bytes.
    if (total <= 272u) {
        return (total - 32u) >> 4;
    }
    // Bins 16..31: power-of-two size classes from 288..511 up to >= 8 MB.
    uint32_t lg = 31u - static_cast<uint32_t>(__builtin_clz(total));
    uint32_t idx = (lg >= 8u) ? (16u + (lg - 8u)) : 16u;
    return (idx < kNumBins) ? idx : (kNumBins - 1u);
}

static inline uint32_t ReadU32(const uint8_t* host_base, uint32_t va) {
    uint32_t v = 0u;
    std::memcpy(&v, host_base + va, sizeof(v));
    return v;
}

static inline void WriteU32(uint8_t* host_base, uint32_t va, uint32_t v) {
    std::memcpy(host_base + va, &v, sizeof(v));
}

static inline void WriteHeader(uint8_t* host_base, uint32_t chunk_va, uint32_t total,
                               uint8_t flags, uint32_t user_size) {
    uint8_t* hdr = host_base + chunk_va;
    const uint32_t units = total >> 4;
    const uint16_t size_units = (units <= 0xFFFFu) ? static_cast<uint16_t>(units) : 0xFFFFu;
    const uint32_t unused = (total >= user_size) ? (total - user_size) : 0u;
    std::memcpy(hdr + 0, &size_units, 2);
    hdr[2] = 0;
    hdr[3] = 0;
    hdr[4] = 0;
    hdr[5] = flags;
    hdr[6] = (unused <= 0xFFu) ? static_cast<uint8_t>(unused) : 0xFFu;
    hdr[7] = 0;
    WriteU32(host_base, chunk_va + 8u, total);
    WriteU32(host_base, chunk_va + 12u, user_size);
}

static void BinInsert(uint8_t* host_base, uint32_t chunk_va, uint32_t total) {
    const uint32_t bin = BinForSize(total);
    const uint32_t head = g_bins[bin];
    WriteU32(host_base, chunk_va + 16u, 0u);    // prev_free
    WriteU32(host_base, chunk_va + 20u, head);  // next_free
    if (head != 0u) {
        WriteU32(host_base, head + 16u, chunk_va);
    }
    g_bins[bin] = chunk_va;
    g_bin_mask |= (1u << bin);
    // Boundary-tag footer for O(1) backward coalescing.
    WriteU32(host_base, chunk_va + total - 4u, total);
}

static void BinUnlink(uint8_t* host_base, uint32_t chunk_va, uint32_t total) {
    const uint32_t bin = BinForSize(total);
    const uint32_t prev = ReadU32(host_base, chunk_va + 16u);
    const uint32_t next = ReadU32(host_base, chunk_va + 20u);
    if (prev != 0u) {
        WriteU32(host_base, prev + 20u, next);
    } else {
        g_bins[bin] = next;
        if (next == 0u) g_bin_mask &= ~(1u << bin);
    }
    if (next != 0u) {
        WriteU32(host_base, next + 16u, prev);
    }
}

static void EnsureHeap(uint32_t base_addr, uint8_t* host_base) {
    if (g_heap_committed == 0u || (base_addr != 0u && base_addr != g_heap_base)) {
        if (base_addr != 0u) g_heap_base = base_addr;
        g_heap_start = g_heap_base + 0x1000u;
        g_heap_top = g_heap_start;
        std::memset(g_bins, 0, sizeof(g_bins));
        g_bin_mask = 0u;
        uint32_t initial_commit = 16u * 1024u * 1024u;
        mem::Commit(g_heap_base, initial_commit);
        g_heap_committed = g_heap_base + initial_commit;

        std::memset(host_base + g_heap_base, 0, 0x1000u);
        // Standard NT Heap signature
        *reinterpret_cast<uint32_t*>(host_base + g_heap_base + 0x10u) = 0xEEFFEEFFu;
        *reinterpret_cast<uint32_t*>(host_base + 0x00569434u) = g_heap_base;
        LOGI("guest_heap: initialized coalescing native heap at 0x%08X (committed %u MB)",
             g_heap_base, initial_commit / (1024u * 1024u));
    }
}

static uint32_t CreateHeap(uint32_t flags, uint32_t base_addr, uint32_t reserve, uint32_t commit, uint8_t* host_base) {
    (void)flags; (void)reserve; (void)commit;
    std::lock_guard<std::mutex> lock(g_heap_mutex);
    if (!base_addr) base_addr = 0x00590000u;
    EnsureHeap(base_addr, host_base);
    return base_addr;
}

static uint32_t Allocate(uint32_t heap, uint32_t flags, uint32_t size, uint8_t* host_base) {
    std::lock_guard<std::mutex> lock(g_heap_mutex);
    if (!heap) heap = g_heap_base;
    EnsureHeap(heap, host_base);

    if (size == 0u) size = 1u;
    if (size > 0x08000000u) return 0u;

    // Total chunk size: 16-byte header + user payload, 16-byte aligned, >= 32 bytes.
    uint32_t total = std::max<uint32_t>(kMinChunk, (size + 31u) & ~15u);
    uint32_t chunk_va = 0u;
    uint32_t chunk_sz = 0u;

    const uint32_t start_bin = BinForSize(total);
    uint32_t avail_mask = g_bin_mask & (~0u << start_bin);
    while (avail_mask != 0u) {
        const uint32_t b = static_cast<uint32_t>(__builtin_ctz(avail_mask));
        avail_mask &= ~(1u << b);
        uint32_t cur = g_bins[b];
        if (b > start_bin || b < 16u) {
            if (cur != 0u) {
                const uint32_t sz = ReadU32(host_base, cur + 8u);
                if (sz >= total) {
                    chunk_va = cur;
                    chunk_sz = sz;
                    break;
                }
            }
        } else {
            for (uint32_t probes = 0u; cur != 0u && probes < 16u; ++probes) {
                const uint32_t sz = ReadU32(host_base, cur + 8u);
                if (sz >= total) {
                    chunk_va = cur;
                    chunk_sz = sz;
                    break;
                }
                cur = ReadU32(host_base, cur + 20u);
            }
            if (chunk_va != 0u) break;
        }
    }

    if (chunk_va != 0u) {
        BinUnlink(host_base, chunk_va, chunk_sz);
        if (chunk_sz >= total + kMinChunk) {
            const uint32_t rem_va = chunk_va + total;
            const uint32_t rem_sz = chunk_sz - total;
            WriteHeader(host_base, rem_va, rem_sz, 0u, 0u);
            BinInsert(host_base, rem_va, rem_sz);
            if (rem_va + rem_sz < g_heap_top) {
                host_base[rem_va + rem_sz + 5u] |= kPrevFree;
            }
        } else {
            total = chunk_sz;
            if (chunk_va + total < g_heap_top) {
                host_base[chunk_va + total + 5u] &= static_cast<uint8_t>(~kPrevFree);
            }
        }
    } else {
        chunk_va = g_heap_top;
        g_heap_top += total;

        if (g_heap_top > g_heap_committed) {
            uint32_t need = g_heap_top - g_heap_committed;
            uint32_t commit_sz = (need + 0xFFFFFu) & ~0xFFFFFu;  // 1 MB increments
            mem::Commit(g_heap_committed, commit_sz);
            g_heap_committed += commit_sz;
        }
    }

    WriteHeader(host_base, chunk_va, total, kEntryBusy, size);
    const uint32_t user_ptr = chunk_va + 16u;
    if (flags & 0x08u) {  // HEAP_ZERO_MEMORY
        std::memset(host_base + user_ptr, 0, size);
    }
    return user_ptr;
}

static uint32_t Free(uint32_t heap, uint32_t flags, uint32_t ptr, uint8_t* host_base) {
    (void)heap; (void)flags;
    if (!ptr) return 1u;
    std::lock_guard<std::mutex> lock(g_heap_mutex);

    uint32_t chunk_va = ptr - 16u;
    if (chunk_va < g_heap_start || chunk_va >= g_heap_top) {
        return 1u;
    }

    const uint8_t hdr_flags = host_base[chunk_va + 5u];
    if ((hdr_flags & kEntryBusy) == 0u) {
        return 1u;  // ignore duplicate free safely
    }
    uint32_t total = ReadU32(host_base, chunk_va + 8u);
    if (total < kMinChunk || chunk_va + total > g_heap_top) {
        return 1u;
    }

    // Immediate backward coalescing via boundary-tag footer
    if ((hdr_flags & kPrevFree) != 0u && chunk_va > g_heap_start) {
        const uint32_t prev_total = ReadU32(host_base, chunk_va - 4u);
        if (prev_total >= kMinChunk && prev_total <= (chunk_va - g_heap_start)) {
            const uint32_t prev_va = chunk_va - prev_total;
            if ((host_base[prev_va + 5u] & kEntryBusy) == 0u &&
                ReadU32(host_base, prev_va + 8u) == prev_total) {
                BinUnlink(host_base, prev_va, prev_total);
                chunk_va = prev_va;
                total += prev_total;
            }
        }
    }

    // Immediate forward coalescing
    uint32_t next_va = chunk_va + total;
    if (next_va < g_heap_top && (host_base[next_va + 5u] & kEntryBusy) == 0u) {
        const uint32_t next_total = ReadU32(host_base, next_va + 8u);
        if (next_total >= kMinChunk && next_va + next_total <= g_heap_top) {
            BinUnlink(host_base, next_va, next_total);
            total += next_total;
            next_va = chunk_va + total;
        }
    }

    // Wilderness shrink: reclaim directly into g_heap_top
    if (next_va == g_heap_top) {
        g_heap_top = chunk_va;
        return 1u;
    }

    WriteHeader(host_base, chunk_va, total, 0u, 0u);
    BinInsert(host_base, chunk_va, total);
    host_base[next_va + 5u] |= kPrevFree;
    return 1u;
}

static uint32_t GetSize(uint32_t heap, uint32_t flags, uint32_t ptr, uint8_t* host_base) {
    (void)heap; (void)flags;
    if (!ptr) return 0xFFFFFFFFu;
    uint32_t chunk_va = ptr - 16u;
    if (chunk_va < g_heap_start || chunk_va >= g_heap_top) return 0xFFFFFFFFu;
    if ((host_base[chunk_va + 5u] & kEntryBusy) == 0u) return 0xFFFFFFFFu;
    return ReadU32(host_base, chunk_va + 12u);
}

static uint32_t ReAllocate(uint32_t heap, uint32_t flags, uint32_t ptr, uint32_t size, uint8_t* host_base) {
    if (!ptr) return Allocate(heap, flags, size, host_base);
    if (size == 0u) {
        Free(heap, flags, ptr, host_base);
        return 0u;
    }
    {
        std::lock_guard<std::mutex> lock(g_heap_mutex);
        const uint32_t chunk_va = ptr - 16u;
        if (chunk_va >= g_heap_start && chunk_va < g_heap_top &&
            (host_base[chunk_va + 5u] & kEntryBusy) != 0u) {
            const uint32_t total = ReadU32(host_base, chunk_va + 8u);
            const uint32_t old_size = ReadU32(host_base, chunk_va + 12u);
            if (total >= 16u && size <= total - 16u) {
                if ((flags & 0x08u) && size > old_size) {
                    std::memset(host_base + ptr + old_size, 0, size - old_size);
                }
                WriteU32(host_base, chunk_va + 12u, size);
                const uint32_t unused = total - size;
                host_base[chunk_va + 6u] = (unused <= 0xFFu) ? static_cast<uint8_t>(unused) : 0xFFu;
                return ptr;
            }
        }
    }
    uint32_t old_size = GetSize(heap, flags, ptr, host_base);
    if (old_size == 0xFFFFFFFFu) old_size = 0u;

    uint32_t new_ptr = Allocate(heap, flags, size, host_base);
    if (new_ptr && ptr) {
        std::memcpy(host_base + new_ptr, host_base + ptr, std::min(old_size, size));
        Free(heap, flags, ptr, host_base);
    }
    return new_ptr;
}

}  // namespace guest_heap

// sub_00015A76: RtlCreateHeap(Flags, Base, Reserve, Commit, Lock, Parameters)
X86_FUNC(sub_00015A76) {
    uint32_t flags = X86_MEM32(ctx.esp + 4);
    uint32_t heap_base = X86_MEM32(ctx.esp + 8);
    uint32_t reserve = X86_MEM32(ctx.esp + 12);
    uint32_t commit = X86_MEM32(ctx.esp + 16);
    LOGI("guest: sub_00015A76 (RtlCreateHeap) flags=0x%X, base=0x%X, reserve=0x%X, commit=0x%X",
         flags, heap_base, reserve, commit);
    ctx.eax = guest_heap::CreateHeap(flags, heap_base, reserve, commit, base);
    LOGI("guest: sub_00015A76 (RtlCreateHeap) returned heap=0x%X", ctx.eax);
    ctx.esp += 28;
}

// sub_00015E9A: RtlAllocateHeap(HeapHandle, Flags, Size)
X86_FUNC(sub_00015E9A) {
    uint32_t heap = X86_MEM32(ctx.esp + 4);
    uint32_t flags = X86_MEM32(ctx.esp + 8);
    uint32_t size = X86_MEM32(ctx.esp + 12);
    ctx.eax = guest_heap::Allocate(heap, flags, size, base);
    ctx.esp += 16;
}

// sub_00016615: RtlFreeHeap(HeapHandle, Flags, BaseAddress)
X86_FUNC(sub_00016615) {
    uint32_t heap = X86_MEM32(ctx.esp + 4);
    uint32_t flags = X86_MEM32(ctx.esp + 8);
    uint32_t ptr = X86_MEM32(ctx.esp + 12);
    ctx.eax = guest_heap::Free(heap, flags, ptr, base);
    ctx.esp += 16;
}

// sub_000154F8: RtlSizeHeap(HeapHandle, Flags, BaseAddress)
X86_FUNC(sub_000154F8) {
    uint32_t heap = X86_MEM32(ctx.esp + 4);
    uint32_t flags = X86_MEM32(ctx.esp + 8);
    uint32_t ptr = X86_MEM32(ctx.esp + 12);
    ctx.eax = guest_heap::GetSize(heap, flags, ptr, base);
    ctx.esp += 16;
}

// sub_00016809: RtlReAllocateHeap(HeapHandle, Flags, BaseAddress, Size)
X86_FUNC(sub_00016809) {
    uint32_t heap = X86_MEM32(ctx.esp + 4);
    uint32_t flags = X86_MEM32(ctx.esp + 8);
    uint32_t ptr = X86_MEM32(ctx.esp + 12);
    uint32_t size = X86_MEM32(ctx.esp + 16);
    ctx.eax = guest_heap::ReAllocate(heap, flags, ptr, size, base);
    ctx.esp += 20;
}

// sub_000148DE: Returns default process heap handle from [0x569434]
X86_FUNC(sub_000148DE) {
    ctx.eax = X86_MEM32(0x00569434);
    if (!ctx.eax) ctx.eax = 0x00590000;
    ctx.esp += 4;
}

// sub_00012F6F: Hardware and filesystem pre-initialization wrapper.
X86_EXTERN_FUNC(__imp__sub_00012F6F);
X86_FUNC(sub_00012F6F) {
    LOGI("guest: sub_00012F6F (Hardware/FS Pre-Init) starting...");
    if (X86_MEM32(0x4cb678u) == 0) {
        // Initialize _tls_index fallback (-37 / 0xFFFFFFDB)
        X86_MEM32(0x4cb678u) = 0xFFFFFFDBu;
        LOGI("guest: initialized _tls_index [0x4cb678] = 0x%08X", X86_MEM32(0x4cb678u));
    }
    __imp__sub_00012F6F(ctx, base);
    LOGI("guest: sub_00012F6F (Hardware/FS Pre-Init) completed successfully");
}

// sub_00012150: Midnight Club 3 main() entry point wrapper.
X86_EXTERN_FUNC(__imp__sub_00012150);
X86_FUNC(sub_00012150) {
    LOGI("================================================================================");
    LOGI("guest: ENTERING MIDNIGHT CLUB 3: DUB EDITION REMIX MAIN LOOP (sub_00012150)");
    LOGI("================================================================================");
    __imp__sub_00012150(ctx, base);
    LOGI("guest: sub_00012150 returned");
}

// sub_0020B6F0: AGE datTimeManager::Update frame clock & delta time.
// Gameplay forces fixed-timestep mode ([0x00534770] = 1, 1/30s) and the step
// quantizer ([0x00534776] = 1), which makes 60 FPS run at 2x speed. Clearing
// both (outside replay playback), keeping MIN_DT <= 0.001s, and raising MAX_DT
// ([0x004B2D5C], stock 0.10s / 10 FPS) to >= 0.25s (4 FPS floor) keeps game
// speed locked to 1.0x real time on low-FPS frames instead of going slow-mo.
namespace {

bool ReadGuestFloat(uint8_t* base, uint32_t addr, float& out) {
    if (!game::safe_mem::CanAccess(addr, 4u)) {
        return false;
    }
    const uint32_t raw = X86_MEM32(addr);
    std::memcpy(&out, &raw, sizeof(out));
    return true;
}

void WriteGuestFloat(uint8_t* base, uint32_t addr, float value) {
    if (!game::safe_mem::CanAccess(addr, 4u)) {
        return;
    }
    uint32_t bits = 0u;
    std::memcpy(&bits, &value, sizeof(bits));
    X86_MEM32(addr) = bits;
}

uint32_t g_prev_special_car = 0u;
float g_prev_special_fill = 0.0f;

// Scale Special Ability (Zone/Agro/Roar) recharge rate by Game Options -> Difficulty:
//   Easy (0):   1.25x faster (+25% recharge delta)
//   Normal (1): 1.00x stock
//   Hard (2):   1.25x slower (0.80x = -20% recharge delta)
void UpdateSpecialRechargeForDifficulty(uint8_t* base) {
    const uint32_t car_mgr = game::safe_mem::Read32(0x00558814u, 0u);
    const uint32_t player_car = car_mgr ? game::safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    if (!player_car || !game::safe_mem::CanAccess(player_car + 0xD4u, 0x28u)) {
        g_prev_special_car = 0u;
        return;
    }
    const int32_t stype = static_cast<int32_t>(game::safe_mem::Read32(player_car + 0xF8u, 0xFFFFFFFFu));
    const int32_t sstate = static_cast<int32_t>(game::safe_mem::Read32(player_car + 0xF4u, 0u));
    float sfill = 0.0f;
    if (stype < 0 || stype > 2 || !ReadGuestFloat(base, player_car + 0xD4u, sfill) || !std::isfinite(sfill)) {
        g_prev_special_car = 0u;
        return;
    }
    const uint32_t diff = game::Opt().ai_difficulty;
    if (diff != 1u && sstate != 3 && player_car == g_prev_special_car) {
        const float delta = sfill - g_prev_special_fill;
        if (delta > 0.0f && delta < 0.25f) {
            const float adj = (diff == 0u) ? (delta * 0.25f) : (-delta * 0.20f);
            sfill = std::clamp(sfill + adj, 0.0f, 1.0f);
            WriteGuestFloat(base, player_car + 0xD4u, sfill);
        }
    }
    g_prev_special_car = player_car;
    g_prev_special_fill = sfill;
}

}  // namespace

X86_EXTERN_FUNC(__imp__sub_0020B6F0);
X86_FUNC(sub_0020B6F0) {
    const bool replaying =
        game::safe_mem::Read32(0x00534AC4u, 0u) != 0u &&
        game::safe_mem::Read8(0x00534A9Cu, 0u) != 0u;
    // Keep variable-timestep mode ([0x00534770]=0, [0x00534776]=0) consistent across BOTH replay
    // recording and replay playback: sub_000212E0/sub_00020260 resets [0x00534770]=1 on replay start,
    // which caused sub_0020B6F0 to skip reading the recorded per-frame dt (sub_0020E340/sub_0020E2D0)
    // and immediately desync/abort replay playback on frame 1!
    X86_MEM32(0x00534770u) = 0u;
    X86_MEM8(0x00534776u) = 0u;
    float min_dt = 0.0f;
    if (ReadGuestFloat(base, 0x004B2D60u, min_dt) && (!std::isfinite(min_dt) || min_dt > 0.001f)) {
        WriteGuestFloat(base, 0x004B2D60u, 0.0001f);
    }
    float max_dt = 0.0f;
    if (ReadGuestFloat(base, 0x004B2D5Cu, max_dt) && (!std::isfinite(max_dt) || max_dt < 0.25f)) {
        WriteGuestFloat(base, 0x004B2D5Cu, 0.25f);
    }
    uint32_t saved_ts_bits = 0u;
    bool scaled_ts = false;
    if (!replaying && game::safe_mem::CanAccess(0x004B2D6Cu, 4u)) {
        const float tut_scale = std::clamp(
            game::Telemetry().tutorial_time_scale.load(std::memory_order_relaxed), 0.05f, 1.0f);
        if (tut_scale < 0.999f) {
            saved_ts_bits = X86_MEM32(0x004B2D6Cu);
            float orig_ts = 1.0f;
            std::memcpy(&orig_ts, &saved_ts_bits, sizeof(orig_ts));
            if (std::isfinite(orig_ts) && orig_ts > 0.0f) {
                WriteGuestFloat(base, 0x004B2D6Cu, orig_ts * tut_scale);
                scaled_ts = true;
            }
        }
    }
    __imp__sub_0020B6F0(ctx, base);
    if (scaled_ts && game::safe_mem::CanAccess(0x004B2D6Cu, 4u)) {
        X86_MEM32(0x004B2D6Cu) = saved_ts_bits;
    }
    UpdateSpecialRechargeForDifficulty(base);
    game::cheats::OnFrameTick();
    game::cheats::SyncPromptVisibility(ctx, base);
}

// Native MC3D Sense-of-Speed / Radial Motion Blur control (mcFbGlow::RenderMotionBlur).
// Signature: __thiscall void sub_00044230(float alphaScale, float radiusScale, int flag) [ret 0x0C].
// Motion Blur option: 0 = Off (skip pass), 1 = On (Low reduced alpha/radius, default On).
X86_EXTERN_FUNC(__imp__sub_00044230);
X86_FUNC(sub_00044230) {
    const uint32_t mode = game::Opt().motion_blur;
    if (mode == 0u || game::Telemetry().in_city_map.load(std::memory_order_relaxed)) {
        ctx.esp += 16u;  // __thiscall ret 0x0C
        return;
    }
    if (game::safe_mem::CanAccess(ctx.esp + 4u, 8u)) {
        auto scale_arg = [&](uint32_t va, float factor) {
            uint32_t bits = X86_MEM32(va);
            float v = 0.0f;
            std::memcpy(&v, &bits, sizeof(v));
            v *= factor;
            std::memcpy(&bits, &v, sizeof(bits));
            X86_MEM32(va) = bits;
        };
        scale_arg(ctx.esp + 4u, 0.35f);  // alphaScale
        scale_arg(ctx.esp + 8u, 0.40f);  // radiusScale
    }
    __imp__sub_00044230(ctx, base);
}

// Dynamic 256x256 cubemap reflections toggle & jump/vista throttle (sub_00332EF0 + sub_00332460).
// Reflections option: 0 = Off (seed initial cubemap only), >= 1 = On (full every-frame in street/garage,
// throttled during airborne jumps & heavy panoramic vistas to preserve glossy cars without jump lag).
namespace {
uint32_t g_envmap_last_mgr = 0u;
uint32_t g_envmap_frame = 0u;
bool g_envmap_run_pass = true;
}  // namespace

X86_EXTERN_FUNC(__imp__sub_00332EF0);
X86_FUNC(sub_00332EF0) {
    const bool enabled = (game::Opt().reflections != 0u);
    if (ctx.ecx != g_envmap_last_mgr) {
        g_envmap_last_mgr = ctx.ecx;
        g_envmap_frame = 0u;
    }
    const uint32_t frame = g_envmap_frame++;
    const auto& tel = game::Telemetry();
    const bool in_city_map = tel.in_city_map.load(std::memory_order_relaxed);
    if (in_city_map) {
        g_envmap_run_pass = false;
    } else if (frame < 2u) {
        g_envmap_run_pass = true;
    } else if (!enabled) {
        g_envmap_run_pass = false;
    } else {
        const bool in_gameplay =
            (tel.ui_context.load(std::memory_order_relaxed) == static_cast<uint8_t>(game::UiContext::Gameplay)) &&
            !tel.in_game_pause.load(std::memory_order_relaxed);
        const bool airborne = in_gameplay && tel.player_airborne.load(std::memory_order_relaxed);
        const bool pvs_elev = in_gameplay && tel.city_pvs_elevated.load(std::memory_order_relaxed);
        const uint32_t prev_3d = tel.prev_scene_3d_draws.load(std::memory_order_relaxed);
        if (airborne) {
            g_envmap_run_pass = ((frame % 12u) == 0u);
        } else if (in_gameplay && (pvs_elev || prev_3d >= 1100u)) {
            g_envmap_run_pass = ((frame % 4u) == 0u);
        } else {
            g_envmap_run_pass = true;
        }
    }
    if (!g_envmap_run_pass) {
        ctx.esp += 4u;  // __thiscall ret 0
        return;
    }
    __imp__sub_00332EF0(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_00332460);
X86_FUNC(sub_00332460) {
    if (game::Telemetry().in_city_map.load(std::memory_order_relaxed) ||
        (ctx.ecx == g_envmap_last_mgr && !g_envmap_run_pass)) {
        ctx.esp += 4u;  // __thiscall ret 0
        return;
    }
    __imp__sub_00332460(ctx, base);
}

// Native cityPVS::Update (sub_000A1140):
// When camera height exceeds street PVS cells (jumps/high bridges), MC3 falls back to a 360-degree grid
// scan of radius [pvs + vp*4 + 0x7104] clamped to [min=[pvs+0x44], max=[pvs+0x48]]. Normally it lags at
// max_r for 5+ frames before shrinking. Pre-clamp toward MC3's own min_r when airborne/high-vista and
// publish [pvs + 0x34] immediately so same-frame city LOD, cubemap, and Vulkan culling react on frame 0.
X86_EXTERN_FUNC(__imp__sub_000A1140);
X86_FUNC(sub_000A1140) {
    const uint32_t pvs_va = ctx.ecx;
    const uint32_t vp_idx = game::safe_mem::Read32(ctx.esp + 4u, 0xFFFFFFFFu);
    auto& tel = game::Telemetry();
    const bool in_gameplay =
        (tel.ui_context.load(std::memory_order_relaxed) == static_cast<uint8_t>(game::UiContext::Gameplay)) &&
        !tel.in_city_map.load(std::memory_order_relaxed) &&
        !tel.in_game_pause.load(std::memory_order_relaxed);
    if (in_gameplay && pvs_va != 0u && vp_idx < 2u) {
        const bool airborne = tel.player_airborne.load(std::memory_order_relaxed);
        const uint32_t prev_3d = tel.prev_scene_3d_draws.load(std::memory_order_relaxed);
        if (airborne || prev_3d >= 1050u) {
            float min_r = 0.0f, max_r = 0.0f, cur_r = 0.0f;
            const uint32_t cur_va = pvs_va + vp_idx * 4u + 0x7104u;
            if (ReadGuestFloat(base, pvs_va + 0x44u, min_r) &&
                ReadGuestFloat(base, pvs_va + 0x48u, max_r) &&
                ReadGuestFloat(base, cur_va, cur_r) &&
                std::isfinite(min_r) && std::isfinite(max_r) && std::isfinite(cur_r) &&
                min_r >= 80.0f && max_r > min_r && max_r <= 2500.0f) {
                const float cap_r = min_r + (airborne ? 0.15f : 0.30f) * (max_r - min_r);
                if (cur_r > cap_r) {
                    WriteGuestFloat(base, cur_va, cap_r);
                }
            }
        }
    }
    __imp__sub_000A1140(ctx, base);
    if (in_gameplay && pvs_va != 0u && vp_idx == 0u && game::safe_mem::CanAccess(pvs_va + 0x34u, 1u)) {
        if (game::safe_mem::Read8(pvs_va + 0x34u, 0u) != 0u) {
            tel.city_pvs_elevated.store(true, std::memory_order_relaxed);
        }
    }
}

// Native city building / static prop draw LOD tightening (sub_0009F6D0):
// Only called by cityBlockInst (0x0044E73C) and cityStaticPropInst (0x0044E79C); never vehicles/HUD.
// Tightens MC3's stock 100m+radius LOD0->LOD1 threshold so distant buildings & static props switch to
// their native low-poly LOD1 mesh earlier (sub_000A1E00 safely falls back to LOD0 if LOD1 is absent).
X86_EXTERN_FUNC(__imp__sub_0009F6D0);
X86_FUNC(sub_0009F6D0) {
    const auto& tel = game::Telemetry();
    const bool in_gameplay =
        (tel.ui_context.load(std::memory_order_relaxed) == static_cast<uint8_t>(game::UiContext::Gameplay)) &&
        !tel.in_city_map.load(std::memory_order_relaxed) &&
        !tel.in_game_pause.load(std::memory_order_relaxed);
    const uint32_t arch_va = ctx.ecx;
    const uint32_t inst_va = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    const uint32_t pass_mask = game::safe_mem::Read32(ctx.esp + 8u, 0u);
    if (in_gameplay && pass_mask != 0x04u && arch_va != 0u && inst_va != 0u &&
        game::safe_mem::CanAccess(inst_va, 0x20u)) {
        const uint8_t orig_lod = game::safe_mem::Read8(inst_va + 0x0Cu, 1u);
        if (orig_lod == 0u) {
            const uint32_t vt = game::safe_mem::Read32(inst_va, 0u);
            uint32_t pos_va = 0u;
            bool is_building = false;
            if (vt == 0x0044E73Cu) {
                pos_va = arch_va + 0x2Cu;  // sub_0009ECB0: building bounding sphere center
                is_building = true;
            } else if (vt == 0x0044E79Cu) {
                pos_va = inst_va + 0x50u;  // sub_0009F880: static prop bounding sphere center
            }
            if (pos_va != 0u) {
                float px = 0.0f, py = 0.0f, pz = 0.0f;
                float cx = 0.0f, cy = 0.0f, cz = 0.0f;
                float radius = 0.0f;
                if (ReadGuestFloat(base, pos_va + 0u, px) &&
                    ReadGuestFloat(base, pos_va + 4u, py) &&
                    ReadGuestFloat(base, pos_va + 8u, pz) &&
                    ReadGuestFloat(base, 0x00559890u, cx) &&
                    ReadGuestFloat(base, 0x00559894u, cy) &&
                    ReadGuestFloat(base, 0x00559898u, cz) &&
                    ReadGuestFloat(base, inst_va + 0x18u, radius) &&
                    std::isfinite(px) && std::isfinite(py) && std::isfinite(pz) &&
                    std::isfinite(cx) && std::isfinite(cy) && std::isfinite(cz) &&
                    std::isfinite(radius)) {
                    const bool airborne = tel.player_airborne.load(std::memory_order_relaxed);
                    const bool pvs_elev = tel.city_pvs_elevated.load(std::memory_order_relaxed);
                    const uint32_t prev_3d = tel.prev_scene_3d_draws.load(std::memory_order_relaxed);
                    float base_dist = is_building ? 75.0f : 65.0f;
                    if (airborne) {
                        base_dist = is_building ? 42.0f : 30.0f;
                    } else if (pvs_elev || prev_3d >= 1000u) {
                        base_dist = is_building ? 50.0f : 38.0f;
                    }
                    const float thresh = base_dist + std::max(0.0f, radius);
                    const float dx = px - cx;
                    const float dy = py - cy;
                    const float dz = pz - cz;
                    const float dist_sq = dx * dx + dy * dy + dz * dz;
                    if (dist_sq > thresh * thresh) {
                        X86_MEM8(inst_va + 0x0Cu) = 1u;
                        __imp__sub_0009F6D0(ctx, base);
                        X86_MEM8(inst_va + 0x0Cu) = orig_lod;
                        return;
                    }
                }
            }
        }
    }
    __imp__sub_0009F6D0(ctx, base);
}

// AI Dynamic Difficulty & Rubberbanding control (Game Options -> Difficulty):
//   0 = Easy   (relaxed progression + softer rubberbanding)
//   1 = Normal (stock base game, untouched)
//   2 = Hard   (1.15x harder ratio, escalation mapping, and rubberbanding)
// sub_001E4200: __thiscall float ApplyDifficultyRatio(float ratio) [ret 0x04]
// sub_001E3260: __thiscall void ApplyRubberbandMultipliers(const void* in, void* out) [ret 0x08]
X86_EXTERN_FUNC(__imp__sub_001E4200);
X86_FUNC(sub_001E4200) {
    const uint32_t diff = game::Opt().ai_difficulty;
    if (diff == 1u) {
        __imp__sub_001E4200(ctx, base);
        return;
    }

    const uint32_t mgr_va = ctx.ecx;
    const uint32_t ratio_va = ctx.esp + 4u;
    float ratio = 1.0f;
    if (ReadGuestFloat(base, ratio_va, ratio) && std::isfinite(ratio)) {
        if (diff == 0u) {
            if (ratio > 1.0f) {
                ratio = 1.0f + (ratio - 1.0f) * 0.40f;
            }
            ratio = std::max(0.50f, ratio * 0.90f);
        } else {
            ratio = std::clamp(ratio * 1.15f, 0.50f, 2.50f);
        }
        WriteGuestFloat(base, ratio_va, ratio);
    }

    float orig_inc = 0.0f;
    float orig_hi = 0.0f;
    bool saved_inc = false;
    bool saved_hi = false;
    if (mgr_va != 0u) {
        if (ReadGuestFloat(base, mgr_va + 0x14u, orig_inc) && std::isfinite(orig_inc)) {
            saved_inc = true;
            WriteGuestFloat(base, mgr_va + 0x14u, orig_inc * (diff == 0u ? 0.55f : 1.15f));
        }
        if (ReadGuestFloat(base, mgr_va + 0x20u, orig_hi) && std::isfinite(orig_hi)) {
            saved_hi = true;
            const float new_hi = (diff == 0u) ? std::min(orig_hi, 0.55f) : std::min(1.0f, orig_hi * 1.15f);
            WriteGuestFloat(base, mgr_va + 0x20u, new_hi);
        }
    }

    __imp__sub_001E4200(ctx, base);

    if (saved_inc) {
        WriteGuestFloat(base, mgr_va + 0x14u, orig_inc);
    }
    if (saved_hi) {
        WriteGuestFloat(base, mgr_va + 0x20u, orig_hi);
    }
}

X86_EXTERN_FUNC(__imp__sub_001E3260);
X86_FUNC(sub_001E3260) {
    const uint32_t diff = game::Opt().ai_difficulty;
    if (diff == 1u) {
        __imp__sub_001E3260(ctx, base);
        return;
    }

    const uint32_t mgr_va = ctx.ecx;
    float orig_rb = 0.0f;
    bool saved_rb = false;
    if (mgr_va != 0u && ReadGuestFloat(base, mgr_va + 0x3Cu, orig_rb) && std::isfinite(orig_rb)) {
        saved_rb = true;
        const float scale = (diff == 0u) ? 0.85f : 1.15f;
        WriteGuestFloat(base, mgr_va + 0x3Cu, std::clamp(orig_rb * scale, 0.0f, 1.0f));
    }

    __imp__sub_001E3260(ctx, base);

    if (saved_rb) {
        WriteGuestFloat(base, mgr_va + 0x3Cu, orig_rb);
    }
}

// Career percentage logic: optional / city ("Filler") races do not increase completion percentages.
//   - US Career (sub_00277760, [mcPgCareer+0x58]): vanilla already excludes US Filler races
//     (NumFillerRacesWon[0..2]); only Hookman story races, Car Clubs, US Tournaments, and
//     CareerStart count.
//   - Tokyo Challenge (sub_002770A0, [mcPgCareer+0x5C]): vanilla adds NumTokyoRaces (34) and
//     min(NumTokyoRaces, NumFillerRacesWon[3]) to both Tokyo % and Overall % ([mcPgCareer+0x60]).
//     Strip optional Tokyo city races from outTotal/outDone and ST(0), while preserving vanilla
//     Tokyo % for unlock-rule threshold checks (sub_0028A310 case 12) so progression never softlocks.
namespace {
uint32_t g_vanilla_tokyo_career_va = 0u;
float g_vanilla_tokyo_pct = 0.0f;
bool g_has_vanilla_tokyo_pct = false;
}  // namespace

X86_EXTERN_FUNC(__imp__sub_00277CA0);
X86_FUNC(sub_00277CA0) {
    g_vanilla_tokyo_career_va = 0u;
    g_vanilla_tokyo_pct = 0.0f;
    g_has_vanilla_tokyo_pct = false;
    __imp__sub_00277CA0(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_002770A0);
X86_FUNC(sub_002770A0) {
    const uint32_t career_va = ctx.ecx;
    const uint32_t out_total_va = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    const uint32_t out_done_va = game::safe_mem::Read32(ctx.esp + 8u, 0u);

    __imp__sub_002770A0(ctx, base);

    const float vanilla_pct = static_cast<float>(X87_ST(0));
    if (career_va != 0u && std::isfinite(vanilla_pct)) {
        g_vanilla_tokyo_career_va = career_va;
        g_vanilla_tokyo_pct = vanilla_pct;
        g_has_vanilla_tokyo_pct = true;
    }

    if (career_va == 0u || out_total_va == 0u || out_done_va == 0u) {
        return;
    }
    const uint32_t data_va = game::safe_mem::Read32(career_va + 0x0Cu, 0u);
    if (data_va == 0u ||
        !game::safe_mem::CanAccess(data_va + 0xA88u, 4u) ||
        !game::safe_mem::CanAccess(data_va + 0xCC4u, 4u)) {
        return;
    }

    const int32_t num_tokyo_races = static_cast<int32_t>(game::safe_mem::Read32(data_va + 0xCC4u, 0u));
    const int32_t tokyo_opt_won = static_cast<int32_t>(game::safe_mem::Read32(data_va + 0xA88u, 0u));
    const int32_t tokyo_opt_done = std::min(num_tokyo_races, tokyo_opt_won);

    float vanilla_total = 0.0f;
    float vanilla_done = 0.0f;
    if (num_tokyo_races <= 0 ||
        !ReadGuestFloat(base, out_total_va, vanilla_total) || !std::isfinite(vanilla_total) ||
        !ReadGuestFloat(base, out_done_va, vanilla_done) || !std::isfinite(vanilla_done)) {
        return;
    }

    const float filtered_total = std::max(0.0f, vanilla_total - static_cast<float>(num_tokyo_races));
    const float filtered_done = std::clamp(vanilla_done - static_cast<float>(tokyo_opt_done), 0.0f, filtered_total);
    WriteGuestFloat(base, out_total_va, filtered_total);
    WriteGuestFloat(base, out_done_va, filtered_done);

    const float filtered_pct = (filtered_total > 0.0f) ? ((filtered_done / filtered_total) * 100.0f) : 0.0f;
    X87_ST(0) = x87_prec(ctx, static_cast<double>(filtered_pct));
}

X86_EXTERN_FUNC(__imp__sub_0028A310);
X86_FUNC(sub_0028A310) {
    const uint32_t cond_type = game::safe_mem::Read32(ctx.esp + 4u, 0xFFFFFFFFu);
    if (cond_type == 12u && g_has_vanilla_tokyo_pct) {
        const uint32_t career_va = game::safe_mem::Read32(0x00557F0Cu, 0u);
        float saved_tokyo_pct = 0.0f;
        if (career_va != 0u && career_va == g_vanilla_tokyo_career_va &&
            ReadGuestFloat(base, career_va + 0x5Cu, saved_tokyo_pct)) {
            WriteGuestFloat(base, career_va + 0x5Cu, g_vanilla_tokyo_pct);
            __imp__sub_0028A310(ctx, base);
            WriteGuestFloat(base, career_va + 0x5Cu, saved_tokyo_pct);
            return;
        }
    }
    __imp__sub_0028A310(ctx, base);
}



