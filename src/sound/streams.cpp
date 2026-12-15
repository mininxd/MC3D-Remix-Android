// CDirectSoundStream, the object carries the XDK's own vtable
#include <cstdio>
#include "core/log.h"
#include "game/guest_mem_safe.h"
#include "game/object_logger.h"
#include "sound/sound.h"
#include "xdk/layout.h"

using namespace kernel;
using namespace sound;

constexpr uint32_t kStreamVtable = SYM(DSound_StreamVtable);  // CDirectSoundStream XMediaObject vtable
constexpr uint32_t kStreamVtable2 = SYM(DSound_StreamVtable2);
constexpr uint32_t kPacketPending = 0x8000000A;  // E_PENDING
constexpr uint32_t kFlushed = 0x80004004;        // E_ABORT
static thread_local std::vector<Done> t_flushed;  // run by the STREAM call that flushed them, once g_lock is let go

// DSSTREAMDESC
constexpr uint32_t kStreamDescFlags = 0;
constexpr uint32_t kStreamDescMaxPackets = 4;
constexpr uint32_t kStreamDescFormat = 8;
constexpr uint32_t kStreamDescCallback = 12;
constexpr uint32_t kStreamDescContext = 16;
constexpr uint32_t kStreamDescMixBins = 20;

HLE_STDCALL(DirectSoundCreateStream, 2) {
    XDK_REQUIRE("dsound", XDK_KEY(CDirectSoundStream_Vtable), XDK_KEY(CDirectSoundStream_Vtable2),
                XDK_DATA(DSound_StreamVtable), XDK_DATA(DSound_StreamVtable2));
    std::lock_guard<SoundMutex> lock(g_lock);
    Start();
    uint32_t desc = a[0];
    uint32_t obj = mem::AllocSystem(0x80);
    std::memset(HostPtr(obj), 0, 0x80);
    W32(obj + XDK_CDirectSoundStream_Vtable, kStreamVtable);
    W32(obj + XDK_CDirectSoundStream_Vtable2, kStreamVtable2);
    Voice& v = AddVoice(obj);
    v.obj = obj;
    v.stream = true;
    uint32_t flags = R32(desc + kStreamDescFlags);
    v.max_packets = std::max<uint32_t>(R32(desc + kStreamDescMaxPackets), 1);
    ReadFormat(v, R32(desc + kStreamDescFormat));
    v.callback = R32(desc + kStreamDescCallback);
    v.context = R32(desc + kStreamDescContext);
    SetBins(v, R32(desc + kStreamDescMixBins));
    v.is3d = flags & kCaps3d;
    v.headroom = DefaultHeadroom(flags);
    game::objlog::LogAudioVoice("CREATE", obj, true, v.tag, v.channels, v.rate, v.bits, v.is3d,
                                v.nbins, v.bin, v.bin_mb, v.max_packets, v.callback);
    W32(a[1], obj);
    return 0;
}

#define STREAM(name, nargs)                                     \
    static uint32_t str_##name(Voice& v, const Args& a);        \
    HLE_STDCALL(CDirectSoundStream_##name, nargs) {             \
        uint32_t r;                                             \
        std::vector<Done> flushed;                              \
        {                                                       \
            std::lock_guard<SoundMutex> lock(g_lock); \
            Voice* v = Find(a[0]);                              \
            r = v ? str_##name(*v, a) : kErrorFail;             \
            flushed.swap(t_flushed);                            \
        }                                                       \
        Run(ctx, flushed);                                      \
        return r;                                               \
    }                                                           \
    static uint32_t str_##name([[maybe_unused]] Voice& v, [[maybe_unused]] const Args& a)

// the stream's callbacks still queued and those of its flushed packets, in order, go to the calling thread
static void FlushStream(Voice& v) {
    for (auto& pk : v.packets) {
        game::objlog::RecordAudioPacketEvent(2);
        Complete(v, pk, kFlushed);
    }
    v.packets.clear();
    v.pos = 0;
    v.block = -1;
    v.spare_block = -1;
    v.pkts_since_reset = 0u;
    v.rebuffering = false;
    v.rebuffer_start_ms = 0;
    for (auto it = g_done.begin(); it != g_done.end();) {
        if (it->voice != v.obj) {
            ++it;
            continue;
        }
        t_flushed.push_back(*it);
        it = g_done.erase(it);
    }
    Deactivate(v);
}

STREAM(AddRef, 1) { return uint32_t(++v.refs); }
STREAM(SetFormat, 2) {
    ReadFormat(v, a[1]);
    v.freq = 0;  // the XDK sets the pitch back to the new format's own rate
    v.block = -1;
    v.spare_block = -1;
    v.stopping = false;
    v.stopping_since_ms = 0;
    v.pkts_since_reset = 0u;
    v.rebuffering = false;
    v.rebuffer_start_ms = 0;
    v.last_logged_status = 0xFFFFFFFFu;
    game::objlog::LogAudioVoice("FORMAT", v.obj, true, v.tag, v.channels, v.rate, v.bits, v.is3d,
                                v.nbins, v.bin, v.bin_mb, v.max_packets, v.callback);
    return 0;
}
STREAM(Release, 1) {
    if (--v.refs > 0) return uint32_t(v.refs);
    FlushStream(v);
    uint32_t obj = v.obj;
    RemoveVoice(obj);
    mem::FreeSystem(obj);
    return 0;
}
STREAM(GetInfo, 2) {
    uint32_t info = a[1];
    W32(info, 0x3);  // fixed sample size, fixed packet alignment
    W32(info + 4, v.tag == kFormatXboxAdpcm ? kAdpcmBlockBytes * v.channels : v.align);
    W32(info + 8, 0);
    W32(info + 12, 0);
    return 0;
}
STREAM(GetStatus, 2) {
    // XDK 5849 DSSTREAMSTATUS_* flags (CXACTVoice::IsPlaying tests DSSTREAMSTATUS_PLAYING = 0x10000).
    uint32_t status = 0u;
    if (v.packets.size() < v.max_packets) status |= 0x00000001u;  // DSSTREAMSTATUS_READY / XMEDIASTATUS_ACCEPT_INPUT
    if (v.active && !v.paused && !v.sync) status |= 0x00010000u;  // DSSTREAMSTATUS_PLAYING
    if (v.paused) status |= 0x00020000u;                          // DSSTREAMSTATUS_PAUSED
    if (v.active && v.packets.empty()) status |= 0x00040000u;     // DSSTREAMSTATUS_STARVED
    if (v.sync) status |= 0x00080000u;                            // DSSTREAMSTATUS_PAUSEDEX
    W32(a[1], status);
    return 0;
}
// Snapshot packet bytes outside sound::g_lock so large 16-90 KB copies never stall the audio mixer thread.
HLE_STDCALL(CDirectSoundStream_Process, 3) {
    uint32_t in = a[1];
    if (!in) return 0;

    // XMEDIAPACKET: data, size, completed size, status, context
    Packet pk{};
    pk.data = R32(in);
    pk.size = R32(in + 4);
    pk.completed_ptr = R32(in + 8);
    pk.status_ptr = R32(in + 12);
    pk.context = R32(in + 16);
    pk.id = g_next_packet_id.fetch_add(1u, std::memory_order_relaxed);
    if (pk.completed_ptr) W32(pk.completed_ptr, 0);
    if (pk.status_ptr) W32(pk.status_ptr, kPacketPending);

    constexpr uint32_t kMaxSnapshotBytes = 2u * 1024u * 1024u;
    bool bad_packet = false;
    if (pk.size > 0u) {
        if (pk.data && pk.size <= kMaxSnapshotBytes && game::safe_mem::CanAccess(pk.data, pk.size)) {
            pk.buf.resize(pk.size);
            std::memcpy(pk.buf.data(), HostPtr(pk.data), pk.size);
        } else {
            bad_packet = true;
        }
    }

    uint32_t r = 0;
    std::vector<Done> flushed;
    {
        std::lock_guard<SoundMutex> lock(g_lock);
        Voice* vp = Find(a[0]);
        if (!vp) {
            r = kErrorFail;
        } else {
            Voice& v = *vp;
            if (pk.size == 0u) {
                Complete(v, pk, 0);
            } else if (v.stopping &&
                       (v.stopping_since_ms == 0 || (NowMs() - v.stopping_since_ms) < 150)) {
                game::objlog::RecordAudioPacketEvent(2);
                Complete(v, pk, kFlushed);
            } else {
                if (v.stopping) {
                    v.stopping = false;
                    v.stopping_since_ms = 0;
                }
                if (bad_packet) {
                    char msg[128];
                    std::snprintf(msg, sizeof(msg), "bad_packet data=0x%08X size=%u", pk.data, pk.size);
                    game::objlog::LogAudioIssue(true, "STREAM_BAD_PKT", v.obj, msg);
                }
                const uint32_t block_bytes = (v.tag == kFormatXboxAdpcm)
                    ? (kAdpcmBlockBytes * v.channels)
                    : std::max<uint32_t>(v.align, 1u);
                if (block_bytes > 0u && (pk.size % block_bytes) != 0u) {
                    game::objlog::RecordAudioPacketEvent(4);
                    char msg[128];
                    std::snprintf(msg, sizeof(msg), "unaligned_pkt size=%u align=%u fmt=0x%X ch=%u",
                                  pk.size, block_bytes, v.tag, v.channels);
                    game::objlog::LogAudioIssue(false, "STREAM_MISALIGN", v.obj, msg);
                }
                game::objlog::RecordAudioPacketEvent(0);
                ++v.pkts_since_reset;
                v.packets.push_back(std::move(pk));
                if (v.rebuffering) {
                    const uint32_t target_pkts = std::min<uint32_t>(v.max_packets, 2u);
                    if (v.packets.size() >= target_pkts || v.max_packets < 2u) {
                        v.rebuffering = false;
                        v.rebuffer_start_ms = 0;
                    } else if (v.rebuffer_start_ms == 0) {
                        v.rebuffer_start_ms = NowMs();
                    }
                }
                v.active = true;
                v.ending = false;
            }
            flushed.swap(t_flushed);
        }
    }
    Run(ctx, flushed);
    return r;
}
STREAM(Discontinuity, 1) {
    if (!v.packets.empty()) v.ending = true;
    else if (v.active) FlushStream(v);
    return 0;
}
STREAM(Flush, 1) {
    v.stopping = false;
    v.stopping_since_ms = 0;
    FlushStream(v);
    return 0;
}
STREAM(FlushEx, 4) {
    if (a[3] & 0x6u) {  // DSFLUSHEX_ENVELOPE (0x2) | DSFLUSHEX_ENVELOPE2 (0x4)
        v.stopping = true;
        v.stopping_since_ms = NowMs();
    }
    if (a[3] && !v.active) return 0;
    FlushStream(v);
    return 0;
}
STREAM(Pause, 2) {
    // DSSTREAMPAUSE_RESUME=0, DSSTREAMPAUSE_PAUSE=1, DSSTREAMPAUSE_PAUSEEX=2 (bitmask, e.g. 3 = both)
    v.paused = (a[1] & 1u) != 0u;
    v.sync = (a[1] & 2u) != 0u;
    if (a[1] == 0u) {
        v.stopping = false;
        v.stopping_since_ms = 0;
    }
    return 0;
}
STREAM(SetVolume, 2) {
    v.volume = Db(int32_t(a[1]));
    return 0;
}
STREAM(SetFrequency, 2) {
    v.freq = a[1];
    return 0;
}
STREAM(SetFilter, 2) { return 0; }
STREAM(SetHeadroom, 2) {
    v.headroom = Db(-int32_t(a[1]));
    return 0;
}
STREAM(SetMixBinVolumes, 2) {
    SetBinVolumes(v, a[1]);
    return 0;
}
STREAM(SetMixBins, 2) {
    SetBins(v, a[1]);
    game::objlog::LogAudioVoice("MIXBINS", v.obj, true, v.tag, v.channels, v.rate, v.bits, v.is3d,
                                v.nbins, v.bin, v.bin_mb, v.max_packets, v.callback);
    return 0;
}
STREAM(SetMaxDistance, 3) {
    v.max_dist = F32(a[1]);
    return 0;
}
STREAM(SetMinDistance, 3) {
    v.min_dist = F32(a[1]);
    return 0;
}
STREAM(SetPosition, 5) {
    for (int i = 0; i < 3; i++) v.p[i] = F32(a[1 + i]);
    return 0;
}
STREAM(SetVelocity, 5) { return 0; }
STREAM(SetI3DL2Source, 3) {
    if (a[1]) {
        v.direct_mb = int32_t(R32(a[1]));
        v.room_mb = int32_t(R32(a[1] + 8));
        v.room_rolloff = F32(R32(a[1] + 0x10));
    }
    return 0;
}
