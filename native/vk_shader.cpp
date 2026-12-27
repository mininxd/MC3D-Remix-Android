// HLSL to SPIR-V for the Vulkan renderer, through glslang's HLSL front end, with a cache on disk
#include "vk_shader.h"
#include "vk_spirv_opt.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <fstream>
#include <mutex>
#include <regex>
#include <sys/resource.h>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include <SPIRV/GlslangToSpv.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>

#include "core/log.h"

namespace vkshader {

namespace {

std::filesystem::path g_dir;
std::mutex g_lock;
std::mutex g_cache_lock;
std::unordered_map<uint64_t, std::vector<uint32_t>> g_mem_cache;
std::unordered_set<uint64_t> g_persisted;

// Async background writer for packed SPIR-V archive (eliminates Android FUSE open/write stalls on render thread)
struct PendingSpv {
    uint64_t hash;
    std::vector<uint32_t> spirv;
};
std::mutex g_io_lock;
std::condition_variable g_io_cv;
std::condition_variable g_io_done_cv;
std::deque<PendingSpv> g_io_queue;
bool g_io_started = false;
bool g_io_busy = false;
bool g_io_flush_req = false;

std::atomic<bool> g_relaxed_precision{true};

// bumped when the translation below changes, so older cached modules are not used
constexpr uint32_t kCacheVersion = 6;
constexpr uint32_t kPackMagic = 0x53505650u;  // 'SPVP'

struct Param {
    std::string type, name;
};

bool Opaque(const std::string& type) { return type.find("Texture") != std::string::npos || type.find("Sampler") != std::string::npos; }

std::vector<Param> Params(const std::string& list) {
    std::vector<Param> out;
    static const std::regex one(R"(\s*(.*?)\s*(\w+)\s*(,|$))");
    for (auto it = std::sregex_iterator(list.begin(), list.end(), one); it != std::sregex_iterator(); ++it)
        if ((*it)[2].length()) out.push_back({(*it)[1], (*it)[2]});
    return out;
}

// the index past the brace that closes the one at open
size_t CloseOf(const std::string& s, size_t open) {
    int depth = 0;
    for (size_t i = open; i < s.size(); i++) {
        if (s[i] == '{') depth++;
        if (s[i] == '}' && --depth == 0) return i + 1;
    }
    return std::string::npos;
}

// glslang without the optimizer hands a texture or sampler parameter over through a function variable, which
// Vulkan's SPIR-V forbids (a store to an opaque type, VUID 06924). Adreno drivers run it all the same; Mali's
// sample garbage through it, which the glow passes do with the SDK's spreadtap and shadow maps with its shadow:
// the glow came out saturated and flickering (issues 4 and 20). Each helper taking them is replaced by a copy per
// call site, named for the globals passed and reading them directly, declared after them, before main
std::string Specialize(const std::string& hlsl) {
    static const std::regex def(R"(\n(\w[\w<>]*)[ \t]+(\w+)\(([^()]*)\)\s*\{)");
    std::string s = hlsl, made;
    size_t from = 0;
    for (std::smatch m; std::regex_search(s.cbegin() + long(from), s.cend(), m, def);) {
        size_t start = from + size_t(m.position(0)), open = start + size_t(m.length(0)) - 1, end = CloseOf(s, open);
        std::vector<Param> params = Params(m[3]);
        size_t opaque = 0;
        while (opaque < params.size() && Opaque(params[opaque].type)) opaque++;
        if (!opaque || end == std::string::npos) {
            from = open;
            continue;
        }
        std::string type = m[1], name = m[2], body = s.substr(open, end - open), rest;
        for (size_t i = opaque; i < params.size(); i++) rest += (i > opaque ? ", " : "") + params[i].type + " " + params[i].name;
        s.erase(start, end - start);
        // the calls: name(global, global, ...) with one identifier per opaque parameter
        std::string pattern = "\\b" + name + "\\(";
        for (size_t i = 0; i < opaque; i++) pattern += R"(\s*(\w+)\s*,)";
        const std::regex call(pattern);
        std::string out;
        size_t at = 0;
        for (std::smatch c; std::regex_search(s.cbegin() + long(at), s.cend(), c, call);) {
            std::string spec = name, copy = body;
            for (size_t i = 0; i < opaque; i++) {
                spec += "_" + c[i + 1].str();
                copy = std::regex_replace(copy, std::regex("\\b" + params[i].name + "\\b"), c[i + 1].str());
            }
            std::string decl = "\n" + type + " " + spec + "(" + rest + ") " + copy + "\n";
            if (made.find(decl) == std::string::npos) made += decl;
            out += s.substr(at, size_t(c.position(0))) + spec + "(";
            at += size_t(c.position(0)) + size_t(c.length(0));
        }
        s = out + s.substr(at);
    }
    if (made.empty()) return hlsl;
    // the pixel shader's entry point follows the texture and sampler declarations
    size_t main = s.rfind("\nfloat4 main(");
    if (main == std::string::npos) return hlsl;
    return s.insert(main, made);
}

// fxc's spellings glslang does not read: 1.#INF for infinity
std::string Adapt(const std::string& hlsl) {
    std::string s = Specialize(hlsl);
    for (size_t at; (at = s.find("1.#INF")) != std::string::npos;) s.replace(at, 6, "asfloat(0x7F800000u)");
    // the vertex inputs at the location of their register, ATTRn: the pipeline's attributes are numbered so
    static const std::regex attr(R"((\n[ \t]*)(\w+[ \t]+v\d+[ \t]*:[ \t]*ATTR(\d+);))");
    return std::regex_replace(s, attr, "$1[[vk::location($3)]] $2");
}

std::filesystem::path CachePath(uint64_t hash) {
    char name[40];
    std::snprintf(name, sizeof(name), "%016llx_%u.spv", (unsigned long long)hash, kCacheVersion);
    return g_dir / name;
}

std::filesystem::path PackPath() {
    char name[40];
    std::snprintf(name, sizeof(name), "shaders_pack_v%u.bin", kCacheVersion);
    return g_dir / name;
}

void StartIoThreadLocked() {
    if (g_io_started || g_dir.empty()) return;
    g_io_started = true;
    const std::filesystem::path pack_path = PackPath();
    std::thread([pack_path] {
        // Relaxed background I/O priority so shader persistence never preempts render/game/audio threads.
        setpriority(PRIO_PROCESS, 0, 10);
        for (;;) {
            std::deque<PendingSpv> batch;
            {
                std::unique_lock lk(g_io_lock);
                g_io_cv.wait(lk, [] { return !g_io_queue.empty(); });
                // Coalesce bursts of newly compiled shaders for 1.5s into one calm disk append
                // (unless Flush() was requested or >= 64 shaders are queued).
                while (!g_io_flush_req && g_io_queue.size() < 64u) {
                    const size_t before = g_io_queue.size();
                    g_io_cv.wait_for(lk, std::chrono::milliseconds(1500),
                                     [before] { return g_io_flush_req || g_io_queue.size() != before; });
                    if (g_io_queue.size() == before) break;  // quiet window elapsed
                }
                batch.swap(g_io_queue);
                g_io_busy = true;
            }
            {
                std::ofstream f(pack_path, std::ios::binary | std::ios::app);
                if (f) {
                    struct EntryHeader {
                        uint32_t magic;
                        uint32_t word_count;
                        uint64_t hash;
                    };
                    for (const PendingSpv& job : batch) {
                        EntryHeader hdr{kPackMagic, uint32_t(job.spirv.size()), job.hash};
                        f.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
                        f.write(reinterpret_cast<const char*>(job.spirv.data()),
                                std::streamsize(job.spirv.size() * 4));
                    }
                    f.flush();
                }
            }
            {
                std::lock_guard lk(g_io_lock);
                g_io_busy = false;
            }
            g_io_done_cv.notify_all();
        }
    }).detach();
}

void QueuePersistLocked(uint64_t hash, const std::vector<uint32_t>& spirv) {
    if (g_dir.empty() || !g_persisted.insert(hash).second) return;
    {
        std::lock_guard lk(g_io_lock);
        StartIoThreadLocked();
        g_io_queue.push_back({hash, spirv});
    }
    g_io_cv.notify_one();
}

void LoadPackIntoMemory() {
    if (g_dir.empty()) return;
    std::ifstream f(PackPath(), std::ios::binary);
    if (!f) return;
    size_t loaded = 0;
    struct EntryHeader {
        uint32_t magic;
        uint32_t word_count;
        uint64_t hash;
    } hdr{};
    std::lock_guard lk(g_cache_lock);
    while (f.read(reinterpret_cast<char*>(&hdr), sizeof(hdr))) {
        if (hdr.magic != kPackMagic || hdr.word_count == 0 || hdr.word_count > (4u << 20)) break;
        std::vector<uint32_t> spv(hdr.word_count);
        if (!f.read(reinterpret_cast<char*>(spv.data()), std::streamsize(size_t(hdr.word_count) * 4))) break;
        g_mem_cache[hdr.hash] = std::move(spv);
        g_persisted.insert(hdr.hash);
        ++loaded;
    }
    if (loaded > 0) {
        LOGI("[OK] vkshader: preloaded %zu unique cached SPIR-V shaders from shaders_pack_v%u.bin",
             g_mem_cache.size(), kCacheVersion);
    }
}

bool Load(uint64_t hash, std::vector<uint32_t>& spirv) {
    {
        std::lock_guard lk(g_cache_lock);
        auto it = g_mem_cache.find(hash);
        if (it != g_mem_cache.end()) {
            spirv = it->second;
            return true;
        }
    }
    if (g_dir.empty()) return false;
    std::ifstream f(CachePath(hash), std::ios::binary | std::ios::ate);
    if (!f) return false;
    std::streamsize n = f.tellg();
    if (n <= 0 || n % 4) return false;
    spirv.resize(size_t(n) / 4);
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(spirv.data()), n)) return false;
    // Migrate legacy individual .spv into packed cache asynchronously
    {
        std::lock_guard lk(g_cache_lock);
        g_mem_cache[hash] = spirv;
        QueuePersistLocked(hash, spirv);
    }
    return true;
}

void Store(uint64_t hash, const std::vector<uint32_t>& spirv) {
    std::lock_guard lk(g_cache_lock);
    g_mem_cache[hash] = spirv;
    QueuePersistLocked(hash, spirv);
}

// Safe SPIR-V RelaxedPrecision (FP16) decoration pass for MC3D pixel shaders.
// Targets core SPIR-V 1.0/1.3 OpDecorate RelaxedPrecision (no device extensions required, up to 2x ALU
// throughput on Mali, Adreno, and PowerVR) while preserving full FP32 on UV coordinates, FragCoord,
// derivatives, shadow comparisons, and divisions.
void DecoratePixelCombinerFp16(std::vector<uint32_t>& spv) {
    if (spv.size() < 6 || spv[0] != 0x07230203u) return;
    const uint32_t bound = spv[3];
    if (bound == 0 || bound > 65536u) return;

    std::vector<uint8_t> is_float_type(bound, 0);
    std::vector<uint8_t> fp32_protected(bound, 0);
    std::vector<uint8_t> already_relaxed(bound, 0);
    std::vector<uint32_t> candidates;
    std::vector<std::pair<uint32_t, std::array<uint32_t, 4>>> producers;
    uint32_t glsl_ext_id = 0;
    size_t insert_pos = 0;

    for (size_t i = 5; i < spv.size();) {
        const uint32_t w = spv[i];
        const uint32_t wc = w >> 16;
        const uint32_t op = w & 0xFFFFu;
        if (wc == 0 || i + wc > spv.size()) return;

        // First type declaration marks exact end of Annotations (OpDecorate) section
        if (insert_pos == 0 && op >= 19u && op <= 33u) insert_pos = i;

        if (op == 11u && wc >= 3) {  // OpExtInstImport
            const uint32_t id = spv[i + 1];
            if (wc >= 5 && spv[i + 2] == 0x4C534C47u) glsl_ext_id = id;  // "GLSL"
        } else if (op == 71u && wc >= 3) {  // OpDecorate
            if (spv[i + 1] < bound && spv[i + 2] == 0u) already_relaxed[spv[i + 1]] = 1;
            // Protect BuiltIn FragCoord(15) and FragDepth(22)
            if (wc >= 4 && spv[i + 1] < bound && spv[i + 2] == 11u && (spv[i + 3] == 15u || spv[i + 3] == 22u)) {
                fp32_protected[spv[i + 1]] = 1;
            }
        } else if (op == 22u && wc >= 3) {  // OpTypeFloat
            if (spv[i + 1] < bound && spv[i + 2] == 32u) is_float_type[spv[i + 1]] = 1;
        } else if (op == 23u && wc >= 4) {  // OpTypeVector
            if (spv[i + 1] < bound && spv[i + 2] < bound && is_float_type[spv[i + 2]]) {
                is_float_type[spv[i + 1]] = 1;
            }
        } else if (op == 61u && wc >= 4) {  // OpLoad: propagate protection from FragCoord/protected pointers
            if (spv[i + 2] < bound && spv[i + 3] < bound && fp32_protected[spv[i + 3]]) {
                fp32_protected[spv[i + 2]] = 1;
            }
        } else if ((op >= 87u && op <= 94u) || (op >= 207u && op <= 218u)) {
            // OpImageSample* (87..94) and OpDPdx/OpDPdy/OpFwidth* (207..218): protect coord/input IDs as FP32!
            for (uint32_t k = 3; k < wc; ++k) {
                if (spv[i + k] < bound) fp32_protected[spv[i + k]] = 1;
            }
        } else if ((op == 136u || op == 140u || op == 141u) && wc >= 5) {
            // OpFDiv(136), OpFRem(140), OpFMod(141): keep divisions/modulos and their operands FP32
            if (spv[i + 2] < bound) fp32_protected[spv[i + 2]] = 1;
            if (spv[i + 3] < bound) fp32_protected[spv[i + 3]] = 1;
            if (spv[i + 4] < bound) fp32_protected[spv[i + 4]] = 1;
        } else if (op == 79u || op == 80u || op == 81u) {
            // OpVectorShuffle(79), OpCompositeConstruct(80), OpCompositeExtract(81): track dataflow + relax
            if (wc >= 4 && spv[i + 1] < bound && spv[i + 2] < bound && is_float_type[spv[i + 1]]) {
                const uint32_t res = spv[i + 2];
                std::array<uint32_t, 4> ops = {0u, 0u, 0u, 0u};
                const uint32_t max_op = (op == 79u) ? std::min<uint32_t>(wc, 5u) : std::min<uint32_t>(wc, 7u);
                for (uint32_t k = 3; k < max_op; ++k) ops[k - 3] = spv[i + k];
                candidates.push_back(res);
                producers.push_back({res, ops});
            }
        } else if (op == 127u || op == 129u || op == 131u || op == 133u || op == 142u || op == 148u || op == 169u) {
            // OpFNegate(127), OpFAdd(129), OpFSub(131), OpFMul(133), OpVectorTimesScalar(142), OpDot(148), OpSelect(169)
            if (wc >= 4 && spv[i + 1] < bound && spv[i + 2] < bound && is_float_type[spv[i + 1]]) {
                const uint32_t res = spv[i + 2];
                candidates.push_back(res);
                std::array<uint32_t, 4> ops = {
                    spv[i + 3],
                    wc >= 5 ? spv[i + 4] : 0u,
                    wc >= 6 ? spv[i + 5] : 0u,
                    0u,
                };
                producers.push_back({res, ops});
            }
        } else if (op == 12u && wc >= 6 && glsl_ext_id != 0 && spv[i + 3] == glsl_ext_id) {
            // GLSL.std.450: FAbs(4), Sqrt(31), InverseSqrt(32), FMin(37), FMax(40), FClamp(43), FMix(46), SmoothStep(49), Fma(50)
            const uint32_t ext_op = spv[i + 4];
            if ((ext_op == 4u || ext_op == 31u || ext_op == 32u || ext_op == 37u || ext_op == 40u ||
                 ext_op == 43u || ext_op == 46u || ext_op == 49u || ext_op == 50u) &&
                spv[i + 1] < bound && spv[i + 2] < bound && is_float_type[spv[i + 1]]) {
                const uint32_t res = spv[i + 2];
                candidates.push_back(res);
                std::array<uint32_t, 4> ops = {
                    wc >= 6 ? spv[i + 5] : 0u,
                    wc >= 7 ? spv[i + 6] : 0u,
                    wc >= 8 ? spv[i + 7] : 0u,
                    0u,
                };
                producers.push_back({res, ops});
            }
        }
        i += wc;
    }

    if (insert_pos == 0 || candidates.empty()) return;

    // Propagate FP32 protection 3 hops backward from image sample coordinates / FragCoord / derivatives / divisions
    for (int pass = 0; pass < 3; ++pass) {
        for (const auto& [res, ops] : producers) {
            if (!fp32_protected[res]) continue;
            for (uint32_t u : ops) {
                if (u != 0u && u < bound) fp32_protected[u] = 1;
            }
        }
    }

    std::vector<uint32_t> decs;
    decs.reserve(candidates.size() * 3);
    for (uint32_t id : candidates) {
        if (fp32_protected[id] || already_relaxed[id]) continue;
        already_relaxed[id] = 1;
        decs.push_back((3u << 16) | 71u);  // OpDecorate
        decs.push_back(id);
        decs.push_back(0u);  // RelaxedPrecision
    }
    if (!decs.empty()) {
        spv.insert(spv.begin() + std::ptrdiff_t(insert_pos), decs.begin(), decs.end());
    }
}

}  // namespace

void Init(const std::filesystem::path& cache_dir) {
    std::lock_guard lock(g_lock);
    glslang::InitializeProcess();
    std::error_code ec;
    std::filesystem::create_directories(cache_dir, ec);
    g_dir = ec ? std::filesystem::path() : cache_dir;
    LoadPackIntoMemory();
}

void SetRelaxedPrecisionEnabled(bool enabled) {
    g_relaxed_precision.store(enabled, std::memory_order_relaxed);
}

bool Compile(const std::string& hlsl, const char* entry, Stage stage, uint64_t hash, std::vector<uint32_t>& spirv) {
    if (Load(hash, spirv)) return true;
    std::lock_guard lock(g_lock);
    EShLanguage lang = stage == Stage::Vertex ? EShLangVertex : EShLangFragment;
    std::string text = Adapt(hlsl);
    const char* src = text.c_str();
    glslang::TShader sh(lang);
    sh.setStrings(&src, 1);
    sh.setEntryPoint("main");
    sh.setSourceEntryPoint(entry);
    sh.setEnvInput(glslang::EShSourceHlsl, lang, glslang::EShClientVulkan, 100);
    sh.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);
    sh.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_3);
    sh.setHlslIoMapping(true);
    sh.setAutoMapBindings(true);
    sh.setAutoMapLocations(true);
    sh.setShiftBinding(glslang::EResUbo, kBindingConstants);
    sh.setShiftBinding(glslang::EResTexture, kBindingTextures);
    sh.setShiftBinding(glslang::EResSampler, kBindingSamplers);
    auto messages = EShMessages(EShMsgSpvRules | EShMsgVulkanRules | EShMsgReadHlsl | EShMsgHlslOffsets);
    if (!sh.parse(GetDefaultResources(), 100, false, messages)) {
        LOGE("vulkan: %s %s does not compile: %s", stage == Stage::Vertex ? "vertex" : "pixel", entry, sh.getInfoLog());
        LOGE("%s", text.c_str());
        return false;
    }
    glslang::TProgram program;
    program.addShader(&sh);
    if (!program.link(messages) || !program.mapIO()) {
        LOGE("vulkan: %s does not link: %s", entry, program.getInfoLog());
        return false;
    }
    glslang::SpvOptions options;
    options.generateDebugInfo = false;
    options.stripDebugInfo = true;
    options.disableOptimizer = true;
    options.validate = false;
    spirv.clear();
    glslang::GlslangToSpv(*program.getIntermediate(lang), spirv, &options);
    if (spirv.empty()) return false;
    opt::OptimizeSpirv(spirv);
    if (g_relaxed_precision.load(std::memory_order_relaxed) &&
        stage == Stage::Pixel &&
        hlsl.find("SV_Depth") == std::string::npos &&
        hlsl.find("step(float4(128.0") == std::string::npos &&
        hlsl.find("gwh") == std::string::npos &&
        hlsl.find("sbyte(t") == std::string::npos &&
        hlsl.find("float3 refl") == std::string::npos &&
        hlsl.find("float dp3n") == std::string::npos &&
        hlsl.find("float dp2n") == std::string::npos) {
        DecoratePixelCombinerFp16(spirv);
    }
    Store(hash, spirv);
    return true;
}

void ForEachCached(const std::function<void(uint64_t, const std::vector<uint32_t>&)>& fn) {
    if (!fn) return;
    std::vector<std::pair<uint64_t, std::vector<uint32_t>>> snap;
    {
        std::lock_guard lk(g_cache_lock);
        snap.reserve(g_mem_cache.size());
        for (const auto& [h, spv] : g_mem_cache) snap.emplace_back(h, spv);
    }
    for (const auto& [h, spv] : snap) fn(h, spv);
}

size_t CachedCount() {
    std::lock_guard lk(g_cache_lock);
    return g_mem_cache.size();
}

void Flush() {
    std::unique_lock lk(g_io_lock);
    if (!g_io_started) return;
    g_io_flush_req = true;
    g_io_cv.notify_one();
    g_io_done_cv.wait_for(lk, std::chrono::milliseconds(750), [] { return g_io_queue.empty() && !g_io_busy; });
    g_io_flush_req = false;
}

}  // namespace vkshader
