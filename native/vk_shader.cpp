// HLSL to SPIR-V for the Vulkan renderer, through glslang's HLSL front end, with a cache on disk
#include "vk_shader.h"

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
constexpr uint32_t kCacheVersion = 5;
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

// Visit every ID operand (excluding result type and result ID) of a SPIR-V 1.3 function-body instruction.
// Returns false on any opcode with an unrecognized operand layout so OptimizeSpirv bails out safely.
template <typename Fn>
bool VisitFuncInstIdOperands(uint32_t* w, uint32_t op, uint32_t wc, Fn&& visit) {
    switch (op) {
        case 0u:    // OpNop
        case 8u:    // OpLine
        case 54u:   // OpFunction
        case 55u:   // OpFunctionParameter
        case 56u:   // OpFunctionEnd
        case 248u:  // OpLabel
        case 252u:  // OpKill
        case 253u:  // OpReturn
        case 255u:  // OpUnreachable
        case 317u:  // OpNoLine
            return true;
        case 59u:  // OpVariable
            if (wc >= 5u) visit(w[4]);
            return true;
        case 57u:  // OpFunctionCall
        case 65u:  // OpAccessChain
        case 66u:  // OpInBoundsAccessChain
        case 77u:  // OpVectorExtractDynamic
        case 78u:  // OpVectorInsertDynamic
        case 80u:  // OpCompositeConstruct
        case 83u:  // OpCopyObject
        case 84u:  // OpTranspose
        case 86u:  // OpSampledImage
        case 100u: // OpImage
        case 103u: // OpImageQuerySizeLod
        case 104u: // OpImageQuerySize
        case 105u: // OpImageQueryLod
        case 106u: // OpImageQueryLevels
        case 107u: // OpImageQuerySamples
        case 245u: // OpPhi
            for (uint32_t k = 3u; k < wc; ++k) visit(w[k]);
            return true;
        case 12u:  // OpExtInst: w[3]=set_id, w[4]=literal inst_num, w[5..]=ID operands
            if (wc < 5u) return false;
            visit(w[3]);
            for (uint32_t k = 5u; k < wc; ++k) visit(w[k]);
            return true;
        case 61u:  // OpLoad: w[3]=ptr (w[4..]=memory operand literals)
            if (wc < 4u) return false;
            visit(w[3]);
            return true;
        case 62u:  // OpStore: w[1]=ptr, w[2]=val (w[3..]=memory operand literals)
        case 63u:  // OpCopyMemory
            if (wc < 3u) return false;
            visit(w[1]);
            visit(w[2]);
            return true;
        case 79u:  // OpVectorShuffle: w[3]=v1, w[4]=v2, w[5..]=literal lane indices
        case 82u:  // OpCompositeInsert: w[3]=obj, w[4]=composite, w[5..]=literal indices
            if (wc < 5u) return false;
            visit(w[3]);
            visit(w[4]);
            return true;
        case 81u:  // OpCompositeExtract: w[3]=composite, w[4..]=literal indices
            if (wc < 4u) return false;
            visit(w[3]);
            return true;
        case 87u:  // OpImageSampleImplicitLod
        case 88u:  // OpImageSampleExplicitLod
        case 91u:  // OpImageSampleProjImplicitLod
        case 92u:  // OpImageSampleProjExplicitLod
        case 95u:  // OpImageFetch
        case 98u:  // OpImageRead
            if (wc < 5u) return false;
            visit(w[3]);
            visit(w[4]);
            if (wc >= 6u) {
                if ((w[5] & ~0xFFu) != 0u) return false;
                for (uint32_t k = 6u; k < wc; ++k) visit(w[k]);
            }
            return true;
        case 89u:  // OpImageSampleDrefImplicitLod
        case 90u:  // OpImageSampleDrefExplicitLod
        case 93u:  // OpImageSampleProjDrefImplicitLod
        case 94u:  // OpImageSampleProjDrefExplicitLod
        case 96u:  // OpImageGather
        case 97u:  // OpImageDrefGather
            if (wc < 6u) return false;
            visit(w[3]);
            visit(w[4]);
            visit(w[5]);
            if (wc >= 7u) {
                if ((w[6] & ~0xFFu) != 0u) return false;
                for (uint32_t k = 7u; k < wc; ++k) visit(w[k]);
            }
            return true;
        case 246u: // OpLoopMerge: w[1]=merge_blk, w[2]=cont_blk, w[3..]=literal control
            if (wc < 4u) return false;
            visit(w[1]);
            visit(w[2]);
            return true;
        case 247u: // OpSelectionMerge: w[1]=merge_blk, w[2]=literal control
            if (wc < 3u) return false;
            visit(w[1]);
            return true;
        case 249u: // OpBranch
        case 254u: // OpReturnValue
            if (wc < 2u) return false;
            visit(w[1]);
            return true;
        case 250u: // OpBranchConditional: w[1]=cond, w[2]=true_blk, w[3]=false_blk, w[4..]=weight literals
            if (wc < 4u) return false;
            visit(w[1]);
            visit(w[2]);
            visit(w[3]);
            return true;
        default:
            // Conversions (109..124), arithmetic/vec/mat/relational/logical/select/shift/bitwise (126..205),
            // and screen-space derivatives (207..218): all have [1]=res_type, [2]=res_id, [3..wc-1]=ID operands.
            if ((op >= 109u && op <= 124u) ||
                (op >= 126u && op <= 164u) ||
                (op >= 166u && op <= 191u) ||
                (op >= 194u && op <= 205u) ||
                (op >= 207u && op <= 218u)) {
                if (wc < 4u) return false;
                for (uint32_t k = 3u; k < wc; ++k) visit(w[k]);
                return true;
            }
            return false;
    }
}

bool FuncInstHasResult(uint32_t op, uint32_t wc, uint32_t& out_type, uint32_t& out_res) {
    if (op == 248u && wc >= 2u) {  // OpLabel: result only (no type)
        out_type = 0u;
        out_res = 1u;
        return true;
    }
    if (op == 54u && wc >= 3u) {  // OpFunction
        out_type = 1u;
        out_res = 2u;
        return true;
    }
    if (op == 12u || op == 55u || op == 57u || op == 59u || op == 61u || op == 65u || op == 66u ||
        (op >= 77u && op <= 98u) || op == 100u || (op >= 103u && op <= 107u) ||
        (op >= 109u && op <= 124u) || (op >= 126u && op <= 164u) ||
        (op >= 166u && op <= 191u) || (op >= 194u && op <= 205u) ||
        (op >= 207u && op <= 218u) || op == 245u) {
        if (wc >= 3u) {
            out_type = 1u;
            out_res = 2u;
            return true;
        }
    }
    return false;
}

// Lightweight zero-dependency SPIR-V optimizer for glslang output (which runs with disableOptimizer=true):
// 1. Intra-block Function-variable store-to-load forwarding (promotes local temp vars r0/r1/t0/outc to SSA)
// 2. Identity OpCopyObject / OpVectorShuffle folding
// 3. Dead intra-block store, dead Function OpVariable, and fixed-point pure SSA dead-code elimination
// Cuts SPIR-V size & local variable register pressure before mobile Vulkan driver compilation and lets
// DecoratePixelCombinerFp16 trace dataflow directly through SSA values.
void OptimizeSpirv(std::vector<uint32_t>& spv) {
    if (spv.size() < 6u || spv[0] != 0x07230203u) return;
    const uint32_t bound = spv[3];
    if (bound == 0u || bound > 65536u) return;

    struct Inst {
        size_t off = 0;
        uint32_t wc = 0;
        uint32_t op = 0;
        uint32_t res_id = 0;
        uint32_t res_type = 0;
        uint32_t replace_ext_vec = 0;
        uint32_t replace_ext_lane = 0;
        bool in_func = false;
        bool dead = false;
    };

    std::vector<Inst> insts;
    insts.reserve(spv.size() / 4u);
    std::vector<uint32_t> ptr_pointee(bound, 0u);
    std::vector<uint32_t> vec_len(bound, 0u);
    std::vector<uint32_t> vec_elem_type(bound, 0u);
    std::vector<uint8_t> is_int32_type(bound, 0u);
    std::vector<uint8_t> is_const_u32(bound, 0u);
    std::vector<uint32_t> const_u32(bound, 0u);
    std::vector<uint32_t> def_type(bound, 0u);
    std::vector<size_t> def_inst(bound, 0u);  // 1-based index into insts
    std::vector<uint8_t> promotable_var(bound, 0u);
    std::vector<uint32_t> var_pointee(bound, 0u);
    struct AcLane {
        uint32_t var_id = 0u;
        uint32_t elem_type = 0u;
        uint32_t lane = 0u;
        uint8_t valid = 0u;
    };
    std::vector<AcLane> ac_lane(bound);
    uint32_t glsl_ext_id = 0u;

    bool in_func = false;
    for (size_t i = 5u; i < spv.size();) {
        const uint32_t w0 = spv[i];
        const uint32_t wc = w0 >> 16;
        const uint32_t op = w0 & 0xFFFFu;
        if (wc == 0u || i + wc > spv.size()) return;

        if (op == 54u) in_func = true;
        Inst ins{};
        ins.off = i;
        ins.wc = wc;
        ins.op = op;
        ins.in_func = in_func;

        if (op == 11u && wc >= 5u && spv[i + 2] == 0x4C534C47u) {  // OpExtInstImport "GLSL.std.450"
            glsl_ext_id = spv[i + 1];
        } else if (op == 21u && wc == 4u && spv[i + 1] < bound && spv[i + 2] == 32u) {  // OpTypeInt 32
            is_int32_type[spv[i + 1]] = 1u;
        } else if (op == 23u && wc == 4u && spv[i + 1] < bound) {  // OpTypeVector
            vec_elem_type[spv[i + 1]] = spv[i + 2];
            vec_len[spv[i + 1]] = spv[i + 3];
        } else if (op == 32u && wc == 4u && spv[i + 1] < bound) {  // OpTypePointer
            ptr_pointee[spv[i + 1]] = spv[i + 3];
        } else if (!in_func && op == 43u && wc == 4u && spv[i + 1] < bound && spv[i + 2] < bound) {  // OpConstant
            def_type[spv[i + 2]] = spv[i + 1];
            if (is_int32_type[spv[i + 1]]) {
                is_const_u32[spv[i + 2]] = 1u;
                const_u32[spv[i + 2]] = spv[i + 3];
            }
        } else if (!in_func && (op == 1u || (op >= 41u && op <= 46u) || op == 59u) && wc >= 3u) {
            if (spv[i + 2] < bound) def_type[spv[i + 2]] = spv[i + 1];
        }

        if (in_func) {
            uint32_t tidx = 0u, ridx = 0u;
            if (FuncInstHasResult(op, wc, tidx, ridx)) {
                ins.res_id = spv[i + ridx];
                ins.res_type = tidx ? spv[i + tidx] : 0u;
                if (ins.res_id < bound) {
                    if (ins.res_type != 0u) def_type[ins.res_id] = ins.res_type;
                    def_inst[ins.res_id] = insts.size() + 1u;
                }
            }
            if (op == 59u && wc == 4u && spv[i + 3] == 7u && ins.res_id < bound && ins.res_type < bound) {
                const uint32_t pt = ptr_pointee[ins.res_type];
                if (pt != 0u && pt < bound) {
                    promotable_var[ins.res_id] = 1u;
                    var_pointee[ins.res_id] = pt;
                }
            } else if ((op == 65u || op == 66u) && wc == 5u && ins.res_id < bound && ins.res_type < bound) {
                const uint32_t base_var = spv[i + 3];
                const uint32_t idx_id = spv[i + 4];
                if (base_var < bound && promotable_var[base_var] && idx_id < bound && is_const_u32[idx_id]) {
                    const uint32_t vt = var_pointee[base_var];
                    const uint32_t lane = const_u32[idx_id];
                    const uint32_t et = (vt < bound) ? vec_elem_type[vt] : 0u;
                    if (vt < bound && vec_len[vt] >= 2u && vec_len[vt] <= 4u && lane < vec_len[vt] &&
                        et != 0u && ptr_pointee[ins.res_type] == et) {
                        ac_lane[ins.res_id] = {base_var, et, lane, 1u};
                    }
                }
            }
            // Validate every function-body opcode layout upfront; bail out untouched on unknown opcodes.
            uint32_t* wp = &spv[i];
            if (!VisitFuncInstIdOperands(wp, op, wc, [](uint32_t&) {})) return;
        }
        insts.push_back(ins);
        if (op == 56u) in_func = false;
        i += wc;
    }

    // Disqualify any Function variable that has decorations, memory operands, type mismatch, or non-load/store uses
    // (allowing read-only single-lane constant OpAccessChain -> OpLoad on vector Function variables).
    for (const Inst& ins : insts) {
        const uint32_t* w = &spv[ins.off];
        if (!ins.in_func) {
            if ((ins.op == 71u || ins.op == 72u) && ins.wc >= 2u && w[1] < bound) {
                promotable_var[w[1]] = 0u;
                if (ac_lane[w[1]].valid) {
                    promotable_var[ac_lane[w[1]].var_id] = 0u;
                    ac_lane[w[1]].valid = 0u;
                }
            } else if (ins.op == 15u && ins.wc >= 4u) {  // OpEntryPoint
                for (uint32_t k = 3u; k < ins.wc; ++k) {
                    if (w[k] < bound) promotable_var[w[k]] = 0u;
                }
            }
            continue;
        }
        if ((ins.op == 65u || ins.op == 66u) && ins.res_id < bound && ac_lane[ins.res_id].valid) {
            continue;
        }
        if (ins.op == 61u) {  // OpLoad
            const uint32_t ptr = w[3];
            if (ptr < bound && promotable_var[ptr]) {
                if (ins.wc != 4u || w[1] != var_pointee[ptr]) promotable_var[ptr] = 0u;
            } else if (ptr < bound && ac_lane[ptr].valid) {
                if (ins.wc != 4u || w[1] != ac_lane[ptr].elem_type) {
                    promotable_var[ac_lane[ptr].var_id] = 0u;
                    ac_lane[ptr].valid = 0u;
                }
            }
        } else if (ins.op == 62u) {  // OpStore
            const uint32_t ptr = w[1];
            const uint32_t val = w[2];
            if (ptr < bound && promotable_var[ptr] && ins.wc != 3u) promotable_var[ptr] = 0u;
            if (ptr < bound && ac_lane[ptr].valid) {
                promotable_var[ac_lane[ptr].var_id] = 0u;
                ac_lane[ptr].valid = 0u;
            }
            if (val < bound && promotable_var[val]) promotable_var[val] = 0u;
            if (val < bound && ac_lane[val].valid) {
                promotable_var[ac_lane[val].var_id] = 0u;
                ac_lane[val].valid = 0u;
            }
        } else {
            uint32_t* wp = &spv[ins.off];
            VisitFuncInstIdOperands(wp, ins.op, ins.wc, [&](uint32_t& id) {
                if (id < bound && promotable_var[id]) promotable_var[id] = 0u;
                if (id < bound && ac_lane[id].valid) {
                    promotable_var[ac_lane[id].var_id] = 0u;
                    ac_lane[id].valid = 0u;
                }
            });
        }
    }

    // Pass 2: Intra-block store-to-load forwarding (whole vars + vector lanes), dead overwritten-store removal,
    // and identity OpCopyObject / OpVectorShuffle / OpCompositeConstruct->Extract folding.
    std::vector<uint32_t> alias(bound, 0u);
    std::vector<uint32_t> last_val(bound, 0u);
    std::vector<size_t> last_store(bound, 0u);  // 1-based index into insts
    std::vector<uint8_t> var_has_live_load(bound, 0u);

    auto resolve = [&](uint32_t id) -> uint32_t {
        uint32_t cur = id;
        for (int hops = 0; hops < 16 && cur < bound && alias[cur] != 0u; ++hops) {
            cur = alias[cur];
        }
        return cur;
    };
    auto reset_block_state = [&]() {
        std::fill(last_val.begin(), last_val.end(), 0u);
        std::fill(last_store.begin(), last_store.end(), 0u);
    };

    for (size_t idx = 0; idx < insts.size(); ++idx) {
        Inst& ins = insts[idx];
        if (!ins.in_func) continue;
        if (ins.op == 54u || ins.op == 248u || ins.op == 56u) {
            reset_block_state();
            continue;
        }

        uint32_t* w = &spv[ins.off];
        VisitFuncInstIdOperands(w, ins.op, ins.wc, [&](uint32_t& id) {
            if (id < bound && alias[id] != 0u) id = resolve(id);
        });

        if (ins.op == 57u) {  // OpFunctionCall: conservatively clear intra-block state
            reset_block_state();
        } else if (ins.op == 62u && ins.wc == 3u) {  // OpStore
            const uint32_t ptr = w[1];
            const uint32_t val = w[2];
            if (ptr < bound && promotable_var[ptr]) {
                if (last_store[ptr] != 0u) {
                    insts[last_store[ptr] - 1u].dead = true;
                }
                last_val[ptr] = val;
                last_store[ptr] = idx + 1u;
            }
        } else if (ins.op == 61u && ins.wc == 4u) {  // OpLoad
            const uint32_t ptr = w[3];
            if (ptr < bound && promotable_var[ptr]) {
                if (last_val[ptr] != 0u && ins.res_id < bound) {
                    alias[ins.res_id] = last_val[ptr];
                    ins.dead = true;
                } else {
                    var_has_live_load[ptr] = 1u;
                    last_store[ptr] = 0u;
                }
            } else if (ptr < bound && ac_lane[ptr].valid && promotable_var[ac_lane[ptr].var_id]) {
                const uint32_t vid = ac_lane[ptr].var_id;
                const uint32_t lane = ac_lane[ptr].lane;
                const uint32_t lv = last_val[vid];
                if (lv != 0u && ins.res_id < bound) {
                    // If the stored vector came from an exact-lane OpCompositeConstruct, fold straight to that scalar!
                    uint32_t direct_scalar = 0u;
                    if (lv < bound && def_inst[lv] != 0u) {
                        const Inst& c_ins = insts[def_inst[lv] - 1u];
                        if (c_ins.op == 80u && c_ins.wc == 3u + vec_len[var_pointee[vid]]) {
                            const uint32_t cand = resolve(spv[c_ins.off + 3u + lane]);
                            if (cand < bound && def_type[cand] == ins.res_type) direct_scalar = cand;
                        }
                    }
                    if (direct_scalar != 0u) {
                        alias[ins.res_id] = direct_scalar;
                        ins.dead = true;
                    } else {
                        // Replace 4-word OpLoad with 5-word OpCompositeExtract %elem_t %res %lv <lane> on rebuild.
                        ins.op = 81u;
                        ins.replace_ext_vec = lv;
                        ins.replace_ext_lane = lane;
                    }
                } else {
                    var_has_live_load[vid] = 1u;
                    last_store[vid] = 0u;
                }
            }
        } else if (ins.op == 83u && ins.wc == 4u && ins.res_id < bound) {  // OpCopyObject
            alias[ins.res_id] = w[3];
            ins.dead = true;
        } else if (ins.op == 79u && ins.wc >= 7u && ins.res_id < bound && ins.res_type < bound) {  // OpVectorShuffle
            const uint32_t v1 = w[3];
            const uint32_t n = ins.wc - 5u;
            if (v1 < bound && def_type[v1] == ins.res_type && vec_len[ins.res_type] == n) {
                bool identity = true;
                for (uint32_t k = 0u; k < n; ++k) {
                    if (w[5u + k] != k) {
                        identity = false;
                        break;
                    }
                }
                if (identity) {
                    alias[ins.res_id] = v1;
                    ins.dead = true;
                }
            } else if (v1 < bound && vec_len[ins.res_type] == n && def_inst[v1] != 0u) {
                // Fold OpVectorShuffle %v3 (OpCompositeConstruct %v4 (Ext %x 0) (Ext %x 1) (Ext %x 2) %a) ... 0 1 2 -> %x!
                const Inst& c_ins = insts[def_inst[v1] - 1u];
                const uint32_t v1_t = def_type[v1];
                if (c_ins.op == 80u && v1_t < bound && c_ins.wc == 3u + vec_len[v1_t]) {
                    uint32_t src_vec = 0u;
                    bool match = true;
                    for (uint32_t k = 0u; k < n; ++k) {
                        const uint32_t comp_idx = w[5u + k];
                        if (comp_idx >= vec_len[v1_t]) {
                            match = false;
                            break;
                        }
                        const uint32_t elem_id = resolve(spv[c_ins.off + 3u + comp_idx]);
                        if (elem_id >= bound || def_inst[elem_id] == 0u) {
                            match = false;
                            break;
                        }
                        const Inst& e_ins = insts[def_inst[elem_id] - 1u];
                        const bool is_ext = (e_ins.op == 81u) &&
                                            ((e_ins.replace_ext_vec != 0u && e_ins.replace_ext_lane == k) ||
                                             (e_ins.replace_ext_vec == 0u && e_ins.wc == 5u && spv[e_ins.off + 4u] == k));
                        if (!is_ext) {
                            match = false;
                            break;
                        }
                        const uint32_t base_v =
                            resolve(e_ins.replace_ext_vec != 0u ? e_ins.replace_ext_vec : spv[e_ins.off + 3u]);
                        if (k == 0u) {
                            if (base_v >= bound || def_type[base_v] != ins.res_type) {
                                match = false;
                                break;
                            }
                            src_vec = base_v;
                        } else if (base_v != src_vec) {
                            match = false;
                            break;
                        }
                    }
                    if (match && src_vec != 0u) {
                        alias[ins.res_id] = src_vec;
                        ins.dead = true;
                    }
                }
            }
        }
    }

    // Pass 3: Remove promotable Function variables (and all stores to them) with zero remaining live loads.
    for (Inst& ins : insts) {
        if (!ins.in_func || ins.dead) continue;
        const uint32_t* w = &spv[ins.off];
        if (ins.op == 59u && ins.res_id < bound && promotable_var[ins.res_id] && !var_has_live_load[ins.res_id]) {
            ins.dead = true;
        } else if (ins.op == 62u && ins.wc == 3u && w[1] < bound && promotable_var[w[1]] && !var_has_live_load[w[1]]) {
            ins.dead = true;
        }
    }

    // Pass 4: Fixed-point pure SSA dead-code elimination inside functions.
    auto is_pure_dce = [&](const Inst& ins) -> bool {
        if (!ins.in_func || ins.res_id == 0u || ins.res_id >= bound) return false;
        const uint32_t op = ins.op;
        if (op == 12u) return glsl_ext_id != 0u && spv[ins.off + 3u] == glsl_ext_id;
        if (op == 61u) return ins.wc == 4u;  // Non-volatile load
        return op == 65u || op == 66u || (op >= 77u && op <= 84u) || op == 86u ||
               (op >= 109u && op <= 124u) || (op >= 126u && op <= 164u) ||
               (op >= 166u && op <= 191u) || (op >= 194u && op <= 205u);
    };

    std::vector<uint32_t> use_count(bound, 0u);
    for (Inst& ins : insts) {
        if (!ins.in_func || ins.dead) continue;
        if (ins.replace_ext_vec != 0u) {
            if (ins.replace_ext_vec < bound) ++use_count[ins.replace_ext_vec];
            continue;
        }
        uint32_t* wp = &spv[ins.off];
        VisitFuncInstIdOperands(wp, ins.op, ins.wc, [&](uint32_t& id) {
            if (id < bound) ++use_count[id];
        });
    }
    for (int pass = 0; pass < 4; ++pass) {
        bool changed = false;
        for (size_t idx = insts.size(); idx-- > 0;) {
            Inst& ins = insts[idx];
            if (ins.dead || !is_pure_dce(ins)) continue;
            if (use_count[ins.res_id] == 0u) {
                ins.dead = true;
                changed = true;
                if (ins.replace_ext_vec != 0u) {
                    if (ins.replace_ext_vec < bound && use_count[ins.replace_ext_vec] > 0u) {
                        --use_count[ins.replace_ext_vec];
                    }
                    continue;
                }
                uint32_t* wp = &spv[ins.off];
                VisitFuncInstIdOperands(wp, ins.op, ins.wc, [&](uint32_t& id) {
                    if (id < bound && use_count[id] > 0u) --use_count[id];
                });
            }
        }
        if (!changed) break;
    }

    // Pass 5: Strip annotations/debug names targeting deleted IDs and rebuild compact SPIR-V stream.
    std::vector<uint8_t> deleted_def(bound, 0u);
    bool any_changed = false;
    for (const Inst& ins : insts) {
        if (ins.dead) {
            any_changed = true;
            if (ins.res_id != 0u && ins.res_id < bound) deleted_def[ins.res_id] = 1u;
        } else if (ins.replace_ext_vec != 0u) {
            any_changed = true;
        }
    }
    if (!any_changed) return;

    for (Inst& ins : insts) {
        if (ins.dead) continue;
        if ((ins.op == 71u || ins.op == 5u || ins.op == 6u) && ins.wc >= 2u) {  // OpDecorate / OpName / OpMemberName
            const uint32_t target = spv[ins.off + 1u];
            if (target < bound && deleted_def[target]) ins.dead = true;
        } else if (ins.op == 8u || ins.op == 317u) {  // OpLine / OpNoLine
            ins.dead = true;
        }
    }

    std::vector<uint32_t> out;
    out.reserve(spv.size());
    out.insert(out.end(), spv.begin(), spv.begin() + 5);
    for (const Inst& ins : insts) {
        if (ins.dead) continue;
        if (ins.replace_ext_vec != 0u) {
            out.push_back((5u << 16) | 81u);  // OpCompositeExtract
            out.push_back(ins.res_type);
            out.push_back(ins.res_id);
            out.push_back(ins.replace_ext_vec);
            out.push_back(ins.replace_ext_lane);
            continue;
        }
        out.insert(out.end(), spv.begin() + std::ptrdiff_t(ins.off), spv.begin() + std::ptrdiff_t(ins.off + ins.wc));
    }
    spv.swap(out);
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
    OptimizeSpirv(spirv);
    if (g_relaxed_precision.load(std::memory_order_relaxed) &&
        stage == Stage::Pixel &&
        hlsl.find("SV_Depth") == std::string::npos &&
        hlsl.find("step(float4(128.0") == std::string::npos &&
        hlsl.find("gwh") == std::string::npos) {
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
