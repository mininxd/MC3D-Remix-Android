// The Vulkan backend on a thread of its own. The title's render thread records each call with what the console
// takes at call time (state changes, resource headers, indices, rects) and goes on; vertex, texture and surface memory
// are read when the draw runs, as the console's GPU reads them after the call returns. The XDK's fences, busy checks
// and locks wait for that.
#include <arm_neon.h>
#include <pthread.h>
#include <sys/resource.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "common/options.h"
#include "core/diag.h"
#include "core/log.h"
#include "d3d/gpu_frame.h"
#include "game/object_logger.h"
#include "gpu/backend.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "surface_sync.h"

namespace gpu {

namespace {

std::atomic<uint32_t> g_state_dirty{kDirtyAll};
std::atomic<bool> g_last_present_skipped{false};

}  // namespace

void MarkStateDirty(uint32_t bits) {
    g_state_dirty.fetch_or(bits, std::memory_order_relaxed);
}

uint32_t ConsumeStateDirty() {
    return g_state_dirty.exchange(0u, std::memory_order_relaxed);
}

bool LastPresentSkipped() {
    return g_last_present_skipped.load(std::memory_order_relaxed);
}

namespace {

// commands handed over at once: larger batch halves mutex/CV wakeups during heavy city frames
constexpr uint32_t kBatchCommands = 128;

// resource headers the render thread reads: common, data, lock, format, size
constexpr uint32_t kHeaderBytes = 20;
constexpr uint32_t kHeaderSlot = 32;
constexpr uint32_t kHeaderRing = 1u << 20;  // guest memory for header copies; a copy is renewed after half a ring

enum class WaitFor : uint8_t { ReadBack, Resource, Fence, Flush, Copy, Frame, Count };

enum class Op : uint8_t { State, Draw, Clear, Copy, Present, Sync, RecordLate, Flush, Gamma, ClearReport, GetReport };

struct Cmd {
    Op op;
    uint32_t a = 0;
    uint32_t b = 0;
    uint32_t c = 0;
    uint32_t d = 0;
    float f = 0;
    // data and size: bytes in Batch::bytes
    uint32_t data = 0;
    uint32_t size = 0;
    // index in Batch::vs / ps: the shader changed
    int32_t vs = -1;
    int32_t ps = -1;
    Surface s1;
    Surface s2;
};

struct Batch {
    uint64_t id = 0;
    std::vector<Cmd> cmds;
    std::vector<uint8_t> bytes;
    std::vector<std::shared_ptr<VertexShader>> vs;
    std::vector<std::shared_ptr<PixelShader>> ps;
};

// the plain data in State, around its shader pointers and the resource headers (sent as copies); of the transforms only
// view, projection, texture and world are drawn with, of the simple render states only those native/vulkan.cpp and
// MakePixelKey read: alpha test to depth offset, the combiner constants and the final combiner constants
struct Range {
    size_t off;
    size_t len;
    uint32_t dirty_bit;
};
size_t At(const State& s, const void* p) {
    return size_t(static_cast<const uint8_t*>(p) - reinterpret_cast<const uint8_t*>(&s));
}
// bytes of the simple render states from method first to method last
size_t SimpleBytes(uint32_t first, uint32_t last) { return size_t(last - first) + sizeof(uint32_t); }
std::vector<Range> StateRanges() {
    static const State s;
    return {
        {At(s, &s.simple[kMAlphaTestEnable >> 2]), SimpleBytes(kMAlphaTestEnable, kMDepthOffset), kDirtySimple},
        {At(s, &s.simple[kMPsConstant0 >> 2]), SimpleBytes(kMPsConstant0, kMPsAlphaOutputs - 4), kDirtySimple},
        {At(s, &s.simple[kMPsFinalConstant0 >> 2]), SimpleBytes(kMPsFinalConstant0, kMPsFinalConstant1), kDirtySimple},
        {At(s, &s.rs), At(s, &s.textures) - At(s, &s.rs), kDirtyRsTss},
        {At(s, &s.index_buffer), At(s, &s.vs) - At(s, &s.index_buffer), kDirtyIndex},
        {At(s, &s.vsc), At(s, &s.rt) - At(s, &s.vsc), kDirtyVsc},
        {At(s, &s.scissor_count), At(s, &s.transforms) - At(s, &s.scissor_count), kDirtyScissor},
        {At(s, &s.transforms[2]), 2 * sizeof(s.transforms[0]), kDirtyTransformVP},
        {At(s, &s.transforms[16]), 4 * sizeof(s.transforms[0]), kDirtyTransformTex},
        {At(s, &s.transforms[256]), sizeof(s.transforms[0]), kDirtyTransformW},
        {At(s, &s.material), sizeof(State) - At(s, &s.material), kDirtyLighting},
    };
}

// equal bytes, 16 at a time: most of the state is compared on every draw
bool Same(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t i = 0;
    uint8x16_t diff = vdupq_n_u8(0);
    for (; i + 16 <= n; i += 16) diff = vorrq_u8(diff, veorq_u8(vld1q_u8(a + i), vld1q_u8(b + i)));
    if (vmaxvq_u8(diff)) return false;
    return i == n || !std::memcmp(a + i, b + i, n - i);
}

constexpr size_t kPiece = 64;  // bytes compared and sent at once

// equal 64 byte pieces, the scan over the state on every draw
bool SamePiece(const uint8_t* a, const uint8_t* b) {
    uint8x16_t diff = vdupq_n_u8(0);
    for (size_t i = 0; i < kPiece; i += 16) diff = vorrq_u8(diff, veorq_u8(vld1q_u8(a + i), vld1q_u8(b + i)));
    return vmaxvq_u8(diff) == 0;
}

using Clock = std::chrono::steady_clock;
uint64_t Ns(Clock::time_point t) {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t).count());
}

class Threaded final : public Backend {
public:
    explicit Threaded(std::unique_ptr<Backend> inner) : inner_(std::move(inner)), ranges_(StateRanges()) {
        ring_ = mem::AllocSystem(kHeaderRing, 64);
        cur_ = NewBatch();
        std::thread([this] { Run(); }).detach();
    }
    ~Threaded() override {
        {
            std::lock_guard lock(m_);
            stop_ = true;
        }
        cv_.notify_all();
        std::unique_lock lock(m_);
        // at exit the worker may be gone mid-batch: then the inner backend is left, not freed under it
        if (!done_cv_.wait_for(lock, std::chrono::milliseconds(500), [&] { return exited_; })) (void)inner_.release();
    }

    bool Init(uint32_t width, uint32_t height) override { return inner_->Init(width, height); }

    void Draw(const State& s, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices) override {
        if (skip_frame_) return;
        const bool perf = diag::Perf();
        Clock::time_point t{};
        if (perf) t = Clock::now();
        SendState(s);
        Cmd c{Op::Draw};
        c.a = prim;
        c.b = start;
        c.c = count;
        if (indices) {
            c.d = 1;
            c.data = Put(indices, size_t(count) * 2);
        }
        cur_->cmds.push_back(c);
        for (uint32_t tex : s.textures) {
            if (tex) Use(tex);
        }
        for (uint32_t pal : s.palettes) {
            if (pal) Use(pal);
        }
        for (const auto& st : s.streams) {
            if (st.vb) Use(st.vb);
        }
        if (s.rt.header) Use(s.rt.header);
        if (s.zs.header) Use(s.zs.header);
        Written(s.rt);
        if (cur_->cmds.size() >= kBatchCommands) Submit();
        if (perf) g_perf_capture_ns += Ns(t);
    }

    void Clear(const State& s, uint32_t count, const uint8_t* rects, uint32_t flags, uint32_t color, float z,
               uint32_t stencil) override {
        if (skip_frame_) return;
        const bool perf = diag::Perf();
        Clock::time_point t{};
        if (perf) t = Clock::now();
        SendState(s);
        Cmd c{Op::Clear};
        c.a = count;
        c.b = flags;
        c.c = color;
        c.d = stencil;
        c.f = z;
        if (count && rects) {
            c.data = Put(rects, size_t(count) * 16);
            c.size = count * 16;
        }
        cur_->cmds.push_back(c);
        if (s.rt.header) Use(s.rt.header);
        if (s.zs.header) Use(s.zs.header);
        if (flags & kClearTarget) Written(s.rt);
        if (perf) g_perf_capture_ns += Ns(t);
    }

    // rects and points are taken now; the copy itself, CPU or GPU, runs in order like the console's
    void Copy(const Surface& src, const Surface& dst, uint32_t count, uint32_t src_rects,
              uint32_t dst_points) override {
        if (skip_frame_) return;
        const bool perf = diag::Perf();
        Clock::time_point t{};
        if (perf) t = Clock::now();
        Cmd c{Op::Copy};
        c.a = count;
        c.b = count && src_rects ? Scratch(kernel::HostPtr(src_rects), count * 16) : 0;
        c.c = count && dst_points ? Scratch(kernel::HostPtr(dst_points), count * 8) : 0;
        c.s1 = src;
        c.s1.header = Header(src.header);
        c.s2 = dst;
        c.s2.header = Header(dst.header);
        cur_->cmds.push_back(c);
        if (src.header) Use(src.header);
        if (dst.header) Use(dst.header);
        Written(dst);
        if (perf) g_perf_capture_ns += Ns(t);
    }

    void Present(const Surface& front) override {
        g_last_present_skipped.store(skip_frame_, std::memory_order_relaxed);
        if (!skip_frame_) {
            const bool perf = diag::Perf();
            Clock::time_point t{};
            if (perf) t = Clock::now();
            Cmd c{Op::Present};
            c.s1 = front;
            c.s1.header = Header(front.header);
            cur_->cmds.push_back(c);
            if (front.header) Use(front.header);
            uint64_t id = Submit();
            if (perf) g_perf_capture_ns += Ns(t);
            // the title records one frame while the one before it draws
            Wait(last_present_, WaitFor::Frame, nullptr);
            last_present_ = id;
        }
        UpdateAutoFrameskip();
    }

    void Sync(uint32_t data, uint32_t) override { ReadBack(data, false); }

    void SyncLate(uint32_t data) override {
        if (!inner_->DeliverLate(data)) {
            if (diag::Perf()) {
                LOG_FIRST(16, "render thread: no finished copy of %08X for a NOOVERWRITE lock, reading it back now", data);
            }
            written_.insert(data);
            ReadBack(data, true);
        }
        Cmd c{Op::RecordLate};
        c.a = data;
        cur_->cmds.push_back(c);
    }

    void Flush() override {
        cur_->cmds.push_back(Cmd{Op::Flush});
        Wait(Submit(), WaitFor::Flush, "flush");
    }

    void SetGamma(const uint8_t* ramp) override {
        Cmd c{Op::Gamma};
        c.data = Put(ramp, 768);
        cur_->cmds.push_back(c);
    }

    void ClearReport() override { cur_->cmds.push_back(Cmd{Op::ClearReport}); }
    void GetReport(uint32_t report) override {
        Cmd c{Op::GetReport};
        c.a = report;
        cur_->cmds.push_back(c);
    }

    uint32_t Fence() override { return uint32_t(cur_->id); }
    bool FencePending(uint32_t fence) override { return fence > done_.load(); }
    void WaitFence(uint32_t fence) override { Wait(fence, WaitFor::Fence, "fence"); }
    bool Busy(uint32_t resource) override {
        auto it = last_use_.find(resource);
        return it != last_use_.end() && it->second > done_.load();
    }
    void WaitResource(uint32_t resource) override {
        auto it = last_use_.find(resource);
        if (it != last_use_.end()) Wait(it->second, WaitFor::Resource, "resource");
    }

private:
    Batch* NewBatch() {
        Batch* b;
        {
            std::lock_guard lock(m_);
            if (free_.empty()) {
                b = new Batch;
                b->cmds.reserve(512);
                b->bytes.reserve(64u << 10);
                b->vs.reserve(32);
                b->ps.reserve(32);
            } else {
                b = free_.back();
                free_.pop_back();
            }
        }
        b->id = ++next_id_;
        return b;
    }

    uint32_t Put(const void* p, size_t n) {
        size_t at = (cur_->bytes.size() + 3) & ~size_t(3);
        cur_->bytes.resize(at + n);
        std::memcpy(cur_->bytes.data() + at, p, n);
        return uint32_t(at);
    }

    void ReadBack(uint32_t data, bool late) {
        // only surfaces the GPU wrote since the last read-back hold anything newer than guest memory
        if (!written_.erase(data)) return;
        if (last_written_rt_ == data) last_written_rt_ = 0u;
        game::objlog::BumpRenderStat(game::objlog::RenderStat::RtReadBack);
        (late ? g_perf_sync_late : g_perf_sync_block)++;
        if (diag::Perf() && logged_.insert(uint64_t(data) << 1 | (late ? 1 : 0)).second) {
            const char* why = late ? "a NOOVERWRITE lock without a finished copy" : "a lock / BlockOnResource";
            LOGI("render thread: read-back of %08X for %s", data, why);
        }
        Cmd c{Op::Sync};
        c.a = data;
        cur_->cmds.push_back(c);
        Wait(Submit(), WaitFor::ReadBack, "read-back");
    }

    // bytes the render thread reads through a guest address, in the header ring
    uint32_t Scratch(const void* p, uint32_t n) {
        uint32_t size = (n + kHeaderSlot - 1) & ~(kHeaderSlot - 1);
        if (ring_pos_ % kHeaderRing + size > kHeaderRing) ring_pos_ += kHeaderRing - ring_pos_ % kHeaderRing;
        uint32_t at = ring_ + uint32_t(ring_pos_ % kHeaderRing);
        ring_pos_ += size;
        std::memcpy(kernel::HostPtr(at), p, n);
        return at;
    }

    // A header as it is now. The console's push buffer takes a texture's format and address, and a surface's or vertex
    // buffer's address, when they are set; the title points the same header elsewhere before the GPU gets there.
    uint32_t Header(uint32_t header) {
        if (!header || !ring_) return header;
        // vertex buffer, index buffer and palette headers are 12 bytes: reading 20 can run off the end of the heap
        const uint32_t type = kernel::R32(header) & 0x70000;  // 0 vertex, 0x10000 index, 0x30000 palette
        uint8_t now[kHeaderBytes] = {};
        std::memcpy(now, kernel::HostPtr(header), type < 0x20000 || type == 0x30000 ? 12 : kHeaderBytes);
        Recent<HeaderCopy>& r = recent_headers_[(header >> 3) & 63];
        HeaderCopy& c = r.key == header ? *r.value : headers_[header];
        r = {header, &c};
        if (c.made && !std::memcmp(c.bytes, now, kHeaderBytes) && ring_pos_ - c.made < kHeaderRing / 2) return c.at;
        c.at = Scratch(now, kHeaderBytes);
        c.made = ring_pos_;
        std::memcpy(c.bytes, now, kHeaderBytes);
        return c.at;
    }

    // a field of the render thread's State, when it differs from what was sent
    void Delta(const void* field, const void* value, size_t n) {
        uint8_t* sent = reinterpret_cast<uint8_t*>(&sent_) + At(sent_, field);
        if (Same(sent, static_cast<const uint8_t*>(value), n)) return;
        std::memcpy(sent, value, n);
        uint32_t head[2] = {uint32_t(At(sent_, field)), uint32_t(n)};
        size_t at = cur_->bytes.size();
        cur_->bytes.resize(at + 8 + n);
        std::memcpy(cur_->bytes.data() + at, head, 8);
        std::memcpy(cur_->bytes.data() + at + 8, value, n);
    }

    // the pieces of a range that changed, the last one shorter when the range ends inside it
    void SendRange(const uint8_t* now, const Range& r) {
        const uint8_t* sent = reinterpret_cast<const uint8_t*>(&sent_);
        size_t off = r.off;
        size_t end = r.off + r.len;
        for (; off + kPiece <= end; off += kPiece) {
            if (!SamePiece(sent + off, now + off)) Delta(sent + off, now + off, kPiece);
        }
        if (off < end) Delta(sent + off, now + off, end - off);
    }

    // what changed since the last command, in 64 byte pieces (skip untouched ranges via dirty mask)
    void SendState(const State& s) {
        const uint8_t* now = reinterpret_cast<const uint8_t*>(&s);
        const uint32_t dirty = ConsumeStateDirty();
        const bool audit = game::Opt().debug_logging;
        if (audit) {
            game::objlog::BumpRenderStat(game::objlog::RenderStat::RtSends);
            const uint8_t* sent = reinterpret_cast<const uint8_t*>(&sent_);
            for (const Range& r : ranges_) {
                if ((dirty & r.dirty_bit) == 0u && std::memcmp(sent + r.off, now + r.off, r.len) != 0) {
                    size_t mismatch_off = r.off;
                    uint32_t old_w = 0u, new_w = 0u;
                    for (size_t off = r.off; off + 4u <= r.off + r.len; off += 4u) {
                        uint32_t a = 0u, b = 0u;
                        std::memcpy(&a, sent + off, 4u);
                        std::memcpy(&b, now + off, 4u);
                        if (a != b) {
                            mismatch_off = off;
                            old_w = a;
                            new_w = b;
                            break;
                        }
                    }
                    game::objlog::BumpRenderStat(game::objlog::RenderStat::RtDirtyDesync);
                    game::objlog::LogRenderAudit(
                        true, "DIRTY_DESYNC", (uint64_t(r.dirty_bit) << 32) | mismatch_off,
                        "bit=0x%X dirty=0x%X off=%zu sent=0x%08X now=0x%08X",
                        r.dirty_bit, dirty, mismatch_off, old_w, new_w);
                }
            }
        }
        Cmd c{Op::State};
        size_t first = cur_->bytes.size();
        if (dirty != 0u) {
            for (const Range& r : ranges_) {
                if (dirty & r.dirty_bit) SendRange(now, r);
            }
        }
        bool tex_changed = false;
        std::array<uint32_t, 4> textures;
        for (size_t i = 0; i < 4; i++) {
            const uint32_t h = s.textures[i] ? Header(s.textures[i]) : 0u;
            textures[i] = h;
            if (h != sent_.textures[i]) tex_changed = true;
        }
        if (tex_changed) {
            Delta(&sent_.textures, &textures, sizeof(textures));
            if (audit) game::objlog::BumpRenderStat(game::objlog::RenderStat::RtTexDelta);
        } else if (audit && std::memcmp(&sent_.textures, &textures, sizeof(textures)) != 0) {
            game::objlog::BumpRenderStat(game::objlog::RenderStat::RtSkipDiffErr);
            game::objlog::LogRenderAudit(true, "TEX_SKIP_ERR", 1u, "sent textures mismatch");
        }

        bool pal_changed = false;
        std::array<uint32_t, 4> palettes;
        for (size_t i = 0; i < 4; i++) {
            const uint32_t h = s.palettes[i] ? Header(s.palettes[i]) : 0u;
            palettes[i] = h;
            if (h != sent_.palettes[i]) pal_changed = true;
        }
        if (pal_changed) {
            Delta(&sent_.palettes, &palettes, sizeof(palettes));
            if (audit) game::objlog::BumpRenderStat(game::objlog::RenderStat::RtPalDelta);
        } else if (audit && std::memcmp(&sent_.palettes, &palettes, sizeof(palettes)) != 0) {
            game::objlog::BumpRenderStat(game::objlog::RenderStat::RtSkipDiffErr);
            game::objlog::LogRenderAudit(true, "PAL_SKIP_ERR", 2u, "sent palettes mismatch");
        }

        bool streams_changed = false;
        auto streams = s.streams;
        for (size_t i = 0; i < streams.size(); i++) {
            const auto& prev = sent_.streams[i];
            if (streams[i].vb == 0u && prev.vb == 0u && streams[i].stride == prev.stride) {
                continue;
            }
            if (streams[i].vb) streams[i].vb = Header(streams[i].vb);
            if (streams[i].vb != prev.vb || streams[i].stride != prev.stride) {
                streams_changed = true;
            }
        }
        if (streams_changed) {
            Delta(&sent_.streams, &streams, sizeof(streams));
            if (audit) game::objlog::BumpRenderStat(game::objlog::RenderStat::RtVbDelta);
        } else if (audit && std::memcmp(&sent_.streams, &streams, sizeof(streams)) != 0) {
            game::objlog::BumpRenderStat(game::objlog::RenderStat::RtSkipDiffErr);
            game::objlog::LogRenderAudit(true, "VB_SKIP_ERR", 3u, "sent streams mismatch");
        }

        Surface rt = s.rt;
        rt.header = rt.header ? Header(rt.header) : 0u;
        if (rt.header != sent_.rt.header || rt.data != sent_.rt.data ||
            rt.format != sent_.rt.format || rt.size != sent_.rt.size) {
            Delta(&sent_.rt, &rt, sizeof(rt));
            if (audit) game::objlog::BumpRenderStat(game::objlog::RenderStat::RtTgtDelta);
        } else if (audit && std::memcmp(&sent_.rt, &rt, sizeof(rt)) != 0) {
            game::objlog::BumpRenderStat(game::objlog::RenderStat::RtSkipDiffErr);
            game::objlog::LogRenderAudit(true, "RT_SKIP_ERR", 4u, "sent rt mismatch");
        }
        Surface zs = s.zs;
        zs.header = zs.header ? Header(zs.header) : 0u;
        if (zs.header != sent_.zs.header || zs.data != sent_.zs.data ||
            zs.format != sent_.zs.format || zs.size != sent_.zs.size) {
            Delta(&sent_.zs, &zs, sizeof(zs));
            if (audit) game::objlog::BumpRenderStat(game::objlog::RenderStat::RtTgtDelta);
        } else if (audit && std::memcmp(&sent_.zs, &zs, sizeof(zs)) != 0) {
            game::objlog::BumpRenderStat(game::objlog::RenderStat::RtSkipDiffErr);
            game::objlog::LogRenderAudit(true, "ZS_SKIP_ERR", 5u, "sent zs mismatch");
        }
        if (s.vs.get() != sent_.vs.get()) {
            sent_.vs = s.vs;
            c.vs = int32_t(cur_->vs.size());
            cur_->vs.push_back(s.vs);
        }
        if (s.ps.get() != sent_.ps.get()) {
            sent_.ps = s.ps;
            c.ps = int32_t(cur_->ps.size());
            cur_->ps.push_back(s.ps);
        }
        if (cur_->bytes.size() == first && c.vs < 0 && c.ps < 0) return;
        c.data = uint32_t(first);
        c.size = uint32_t(cur_->bytes.size() - first);
        cur_->cmds.push_back(c);
    }

    // resources by guest header: the batch that last read them
    void Use(uint32_t header) {
        if (!header) return;
        Recent<uint64_t>& r = recent_uses_[(header >> 3) & 63];
        if (r.key != header) r = {header, &last_use_[header]};
        *r.value = cur_->id;
    }
    void Written(const Surface& s) {
        if (!s.header) return;
        const uint32_t va = mem::VirtualFromPhysical(s.data);
        if (va == last_written_rt_) {
            game::objlog::BumpRenderStat(game::objlog::RenderStat::RtWrDedup);
            return;
        }
        last_written_rt_ = va;
        written_.insert(va);
    }

    uint64_t Submit() {
        uint64_t id = cur_->id;
        {
            std::lock_guard lock(m_);
            queue_.push_back(cur_);
        }
        cv_.notify_one();
        cur_ = NewBatch();
        return id;
    }

    void Wait(uint64_t id, WaitFor kind, const char* why) {
        if (!id || done_.load() >= id) return;
        if (id >= cur_->id) id = Submit();
        auto t = Clock::now();
        {
            std::unique_lock lock(m_);
            done_cv_.wait(lock, [&] { return done_.load() >= id; });
        }
        uint64_t ns = Ns(t);
        g_perf_wait_ns += ns;
        g_perf_wait_kind_ns[size_t(kind)] += ns;
        if (why) {
            g_perf_waits++;
            if (diag::Perf()) LOG_FIRST(32, "render thread: the title waited %.2f ms for a %s", ns / 1e6, why);
        }
    }

    void Run() {
        pthread_setname_np(pthread_self(), "render");
        // Keep the async Vulkan render thread scheduled on big/prime CPU cores for steady 60fps pacing
        setpriority(PRIO_PROCESS, 0, -4);
        surface_sync::RegisterRenderThread();
        for (;;) {
            Batch* b;
            {
                std::unique_lock lock(m_);
                cv_.wait(lock, [&] { return stop_ || !queue_.empty(); });
                if (queue_.empty()) break;
                b = queue_.front();
                queue_.pop_front();
            }
            for (const Cmd& c : b->cmds) Execute(*b, c);
            uint64_t id = b->id;
            b->cmds.clear();
            b->bytes.clear();
            b->vs.clear();
            b->ps.clear();
            {
                std::lock_guard lock(m_);
                free_.push_back(b);
                done_.store(id);
            }
            done_cv_.notify_all();
        }
        std::lock_guard lock(m_);
        exited_ = true;
        done_cv_.notify_all();
    }

    void Execute(const Batch& b, const Cmd& c) {
        const uint8_t* data = b.bytes.data() + c.data;
        switch (c.op) {
            case Op::State: {
                uint8_t* s = reinterpret_cast<uint8_t*>(&state_);
                for (const uint8_t* p = data; p < data + c.size;) {
                    uint32_t head[2];
                    std::memcpy(head, p, 8);
                    std::memcpy(s + head[0], p + 8, head[1]);
                    p += 8 + head[1];
                }
                if (c.vs >= 0) state_.vs = b.vs[size_t(c.vs)];
                if (c.ps >= 0) state_.ps = b.ps[size_t(c.ps)];
                break;
            }
            case Op::Draw: inner_->Draw(state_, c.a, c.b, c.c, c.d ? data : nullptr); break;
            case Op::Clear: inner_->Clear(state_, c.a, c.size ? data : nullptr, c.b, c.c, c.f, c.d); break;
            case Op::Copy: inner_->Copy(c.s1, c.s2, c.a, c.b, c.c); break;
            case Op::Present: inner_->Present(c.s1); break;
            case Op::Sync: inner_->Sync(c.a, 0); break;
            case Op::RecordLate: inner_->RecordLate(c.a); break;
            case Op::Flush: inner_->Flush(); break;
            case Op::Gamma: inner_->SetGamma(data); break;
            case Op::ClearReport: inner_->ClearReport(); break;
            case Op::GetReport: inner_->GetReport(c.a); break;
        }
    }

    std::unique_ptr<Backend> inner_;
    std::vector<Range> ranges_;

    // the title's thread
    struct HeaderCopy {
        uint32_t at = 0;
        uint64_t made = 0;  // ring_pos_ after it was written
        uint8_t bytes[kHeaderBytes];
    };
    std::unordered_map<uint32_t, HeaderCopy> headers_;
    // the last few lookups, in front of the maps (their elements stay put)
    template <typename T>
    struct Recent {
        uint32_t key = 0;
        T* value = nullptr;
    };
    std::array<Recent<HeaderCopy>, 64> recent_headers_{};
    std::array<Recent<uint64_t>, 64> recent_uses_{};
    uint32_t ring_ = 0;
    uint64_t ring_pos_ = 0;
    Batch* cur_ = nullptr;
    State sent_;  // the state as the render thread will have it
    std::unordered_map<uint32_t, uint64_t> last_use_;
    std::unordered_set<uint32_t> written_;  // surfaces drawn since their last read-back, by data address
    uint32_t last_written_rt_ = 0u;
    std::unordered_set<uint64_t> logged_;   // perf diagnostic: read-backs named once, by address and kind
    uint64_t next_id_ = 0;
    uint64_t last_present_ = 0;

    // Auto-frameskip (OFF by default in Display Options):
    // Only engages when live FPS drops under 30 FPS (< 28 FPS sustained for 4 frames),
    // skips 1 out of every 2 GPU frames to recover frame pacing, and automatically disables
    // once FPS reaches 28-30 FPS (>= 28.5 FPS for 6 frames, or >= 30 FPS immediately).
    void UpdateAutoFrameskip() {
        const auto now = Clock::now();
        if (!game::Opt().frameskip) {
            skip_frame_ = false;
            auto_skip_active_ = false;
            consecutive_skips_ = 0u;
            low_fps_streak_ = 0u;
            ok_fps_streak_ = 0u;
            has_frame_tp_ = false;
            return;
        }
        if (has_frame_tp_) {
            const float dt_ms = std::chrono::duration<float, std::milli>(now - last_frame_tp_).count();
            // Ignore loading/pause hitches (> 250ms) and zero-dt bursts (< 1ms)
            if (dt_ms >= 1.0f && dt_ms <= 250.0f) {
                ema_ms_ = ema_ms_ * 0.85f + dt_ms * 0.15f;
            }
        } else {
            ema_ms_ = 1000.0f / 30.0f;
            has_frame_tp_ = true;
        }
        last_frame_tp_ = now;

        const float fps = (ema_ms_ > 0.1f) ? (1000.0f / ema_ms_) : 60.0f;

        if (!auto_skip_active_) {
            if (fps < 28.0f) {
                if (++low_fps_streak_ >= 4u) {
                    auto_skip_active_ = true;
                    low_fps_streak_ = 0u;
                    ok_fps_streak_ = 0u;
                }
            } else {
                low_fps_streak_ = 0u;
            }
        } else {
            if (fps >= 30.0f) {
                auto_skip_active_ = false;
                ok_fps_streak_ = 0u;
                low_fps_streak_ = 0u;
            } else if (fps >= 28.5f) {
                if (++ok_fps_streak_ >= 6u) {
                    auto_skip_active_ = false;
                    ok_fps_streak_ = 0u;
                    low_fps_streak_ = 0u;
                }
            } else {
                ok_fps_streak_ = 0u;
            }
        }

        if (auto_skip_active_) {
            if (consecutive_skips_ == 0u) {
                skip_frame_ = true;
                consecutive_skips_ = 1u;
            } else {
                skip_frame_ = false;
                consecutive_skips_ = 0u;
            }
        } else {
            skip_frame_ = false;
            consecutive_skips_ = 0u;
        }
    }

    bool skip_frame_ = false;
    bool auto_skip_active_ = false;
    uint32_t consecutive_skips_ = 0u;
    uint32_t low_fps_streak_ = 0u;
    uint32_t ok_fps_streak_ = 0u;
    float ema_ms_ = 1000.0f / 30.0f;
    Clock::time_point last_frame_tp_{};
    bool has_frame_tp_ = false;

    // the render thread
    State state_;

    std::mutex m_;
    std::condition_variable cv_;
    std::condition_variable done_cv_;
    std::deque<Batch*> queue_;
    std::vector<Batch*> free_;
    std::atomic<uint64_t> done_{0};
    bool stop_ = false;
    bool exited_ = false;
};

}  // namespace

std::unique_ptr<Backend> CreateThreadedBackend(std::unique_ptr<Backend> inner) {
    return std::make_unique<Threaded>(std::move(inner));
}

}  // namespace gpu
