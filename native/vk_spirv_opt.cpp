#include "vk_spirv_opt.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vkshader::opt {
namespace {

std::atomic<uint64_t> g_shaders_opt{0};
std::atomic<uint64_t> g_words_before{0};
std::atomic<uint64_t> g_words_after{0};
std::atomic<uint64_t> g_fallbacks{0};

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
        case 246u:  // OpLoopMerge: w[1]=merge_blk, w[2]=cont_blk, w[3..]=literal control
            if (wc < 4u) return false;
            visit(w[1]);
            visit(w[2]);
            return true;
        case 247u:  // OpSelectionMerge: w[1]=merge_blk, w[2]=literal control
            if (wc < 3u) return false;
            visit(w[1]);
            return true;
        case 249u:  // OpBranch
        case 254u:  // OpReturnValue
            if (wc < 2u) return false;
            visit(w[1]);
            return true;
        case 250u:  // OpBranchConditional: w[1]=cond, w[2]=true_blk, w[3]=false_blk, w[4..]=weight literals
            if (wc < 4u) return false;
            visit(w[1]);
            visit(w[2]);
            visit(w[3]);
            return true;
        default:
            // Conversions (109..124), arithmetic/vec/mat/relational/logical/select/shift/bitwise (126..205),
            // and screen-space derivatives (207..218): [1]=res_type, [2]=res_id, [3..wc-1]=ID operands.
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

bool ValidateNoDanglingIds(std::vector<uint32_t>& out, uint32_t bound, const std::vector<uint8_t>& deleted_def) {
    if (out.size() < 6u || out[0] != 0x07230203u || out[3] != bound) return false;
    bool in_func = false;
    for (size_t i = 5u; i < out.size();) {
        const uint32_t w0 = out[i];
        const uint32_t wc = w0 >> 16;
        const uint32_t op = w0 & 0xFFFFu;
        if (wc == 0u || i + wc > out.size()) return false;
        if (op == 54u) in_func = true;
        if (in_func) {
            uint32_t* wp = &out[i];
            bool ok = true;
            if (!VisitFuncInstIdOperands(wp, op, wc, [&](uint32_t& id) {
                    if (id == 0u || id >= bound || deleted_def[id]) ok = false;
                })) {
                return false;
            }
            if (!ok) return false;
        } else if (op == 15u && wc >= 4u) {  // OpEntryPoint
            for (uint32_t k = 3u; k < wc; ++k) {
                const uint32_t id = out[i + k];
                if (id < bound && deleted_def[id]) return false;
            }
        } else if ((op == 71u || op == 72u || op == 332u || op == 5632u) && wc >= 2u) {
            const uint32_t target = out[i + 1u];
            if (target < bound && deleted_def[target]) return false;
        }
        if (op == 56u) in_func = false;
        i += wc;
    }
    return true;
}

}  // namespace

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

    struct AcLane {
        uint32_t var_id = 0u;
        uint32_t elem_type = 0u;
        uint32_t lane = 0u;
        uint8_t valid = 0u;
    };

    std::vector<uint32_t> work = spv;
    std::vector<Inst> insts;
    insts.reserve(work.size() / 4u);
    std::vector<uint32_t> ptr_pointee(bound, 0u);
    std::vector<uint32_t> vec_len(bound, 0u);
    std::vector<uint32_t> vec_elem_type(bound, 0u);
    std::vector<uint8_t> is_int32_type(bound, 0u);
    std::vector<uint8_t> is_const_u32(bound, 0u);
    std::vector<uint32_t> const_u32(bound, 0u);
    std::vector<uint32_t> def_type(bound, 0u);
    std::vector<size_t> def_inst(bound, 0u);
    std::vector<uint8_t> promotable_var(bound, 0u);
    std::vector<uint32_t> var_pointee(bound, 0u);
    std::vector<AcLane> ac_lane(bound);
    uint32_t glsl_ext_id = 0u;

    // Pass 1: Index instructions, types, constants, and validate every function-body opcode upfront.
    bool in_func = false;
    for (size_t i = 5u; i < work.size();) {
        const uint32_t w0 = work[i];
        const uint32_t wc = w0 >> 16;
        const uint32_t op = w0 & 0xFFFFu;
        if (wc == 0u || i + wc > work.size()) return;

        if (op == 54u) in_func = true;
        Inst ins{};
        ins.off = i;
        ins.wc = wc;
        ins.op = op;
        ins.in_func = in_func;

        if (op == 11u && wc >= 5u && work[i + 2] == 0x4C534C47u) {  // OpExtInstImport "GLSL.std.450"
            glsl_ext_id = work[i + 1];
        } else if (op == 21u && wc == 4u && work[i + 1] < bound && work[i + 2] == 32u) {
            is_int32_type[work[i + 1]] = 1u;
        } else if (op == 23u && wc == 4u && work[i + 1] < bound) {
            vec_elem_type[work[i + 1]] = work[i + 2];
            vec_len[work[i + 1]] = work[i + 3];
        } else if (op == 32u && wc == 4u && work[i + 1] < bound) {
            ptr_pointee[work[i + 1]] = work[i + 3];
        } else if (!in_func && op == 43u && wc == 4u && work[i + 1] < bound && work[i + 2] < bound) {
            def_type[work[i + 2]] = work[i + 1];
            if (is_int32_type[work[i + 1]]) {
                is_const_u32[work[i + 2]] = 1u;
                const_u32[work[i + 2]] = work[i + 3];
            }
        } else if (!in_func && (op == 1u || (op >= 41u && op <= 46u) || op == 59u) && wc >= 3u) {
            if (work[i + 2] < bound) def_type[work[i + 2]] = work[i + 1];
        }

        if (in_func) {
            uint32_t tidx = 0u, ridx = 0u;
            if (FuncInstHasResult(op, wc, tidx, ridx)) {
                ins.res_id = work[i + ridx];
                ins.res_type = tidx ? work[i + tidx] : 0u;
                if (ins.res_id < bound) {
                    if (ins.res_type != 0u) def_type[ins.res_id] = ins.res_type;
                    def_inst[ins.res_id] = insts.size() + 1u;
                }
            }
            if (op == 59u && wc == 4u && work[i + 3] == 7u && ins.res_id < bound && ins.res_type < bound) {
                const uint32_t pt = ptr_pointee[ins.res_type];
                if (pt != 0u && pt < bound) {
                    promotable_var[ins.res_id] = 1u;
                    var_pointee[ins.res_id] = pt;
                }
            } else if ((op == 65u || op == 66u) && wc == 5u && ins.res_id < bound && ins.res_type < bound) {
                const uint32_t base_var = work[i + 3];
                const uint32_t idx_id = work[i + 4];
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
            uint32_t* wp = &work[i];
            if (!VisitFuncInstIdOperands(wp, op, wc, [](uint32_t&) {})) return;
        }
        insts.push_back(ins);
        if (op == 56u) in_func = false;
        i += wc;
    }

    // Disqualify any Function variable with decorations, memory operands, type mismatch, or escaping uses.
    for (const Inst& ins : insts) {
        const uint32_t* w = &work[ins.off];
        if (!ins.in_func) {
            if ((ins.op == 71u || ins.op == 72u || ins.op == 332u || ins.op == 5632u) &&
                ins.wc >= 2u && w[1] < bound) {
                promotable_var[w[1]] = 0u;
                if (ac_lane[w[1]].valid) {
                    promotable_var[ac_lane[w[1]].var_id] = 0u;
                    ac_lane[w[1]].valid = 0u;
                }
            } else if (ins.op == 15u && ins.wc >= 4u) {
                for (uint32_t k = 3u; k < ins.wc; ++k) {
                    if (w[k] < bound) promotable_var[w[k]] = 0u;
                }
            }
            continue;
        }
        if ((ins.op == 65u || ins.op == 66u) && ins.res_id < bound && ac_lane[ins.res_id].valid) {
            continue;
        }
        if (ins.op == 61u) {
            const uint32_t ptr = w[3];
            if (ptr < bound && promotable_var[ptr]) {
                if (ins.wc != 4u || w[1] != var_pointee[ptr]) promotable_var[ptr] = 0u;
            } else if (ptr < bound && ac_lane[ptr].valid) {
                if (ins.wc != 4u || w[1] != ac_lane[ptr].elem_type) {
                    promotable_var[ac_lane[ptr].var_id] = 0u;
                    ac_lane[ptr].valid = 0u;
                }
            }
        } else if (ins.op == 62u) {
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
            uint32_t* wp = &work[ins.off];
            VisitFuncInstIdOperands(wp, ins.op, ins.wc, [&](uint32_t& id) {
                if (id < bound && promotable_var[id]) promotable_var[id] = 0u;
                if (id < bound && ac_lane[id].valid) {
                    promotable_var[ac_lane[id].var_id] = 0u;
                    ac_lane[id].valid = 0u;
                }
            });
        }
    }

    // Pass 2: Intra-block store-to-load forwarding, dead overwritten-store removal, and identity folding.
    std::vector<uint32_t> alias(bound, 0u);
    std::vector<uint32_t> last_val(bound, 0u);
    std::vector<size_t> last_store(bound, 0u);
    std::vector<uint8_t> var_has_live_load(bound, 0u);

    auto resolve = [&](uint32_t id) -> uint32_t {
        uint32_t cur = id;
        for (int hops = 0; hops < 32 && cur < bound && alias[cur] != 0u; ++hops) {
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

        uint32_t* w = &work[ins.off];
        VisitFuncInstIdOperands(w, ins.op, ins.wc, [&](uint32_t& id) {
            if (id < bound && alias[id] != 0u) id = resolve(id);
        });

        if (ins.op == 57u) {  // OpFunctionCall: conservatively clear intra-block state
            reset_block_state();
        } else if (ins.op == 62u && ins.wc == 3u) {  // OpStore
            const uint32_t ptr = w[1];
            const uint32_t val = w[2];
            if (ptr < bound && promotable_var[ptr]) {
                if (last_store[ptr] != 0u) insts[last_store[ptr] - 1u].dead = true;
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
                    uint32_t direct_scalar = 0u;
                    if (lv < bound && def_inst[lv] != 0u) {
                        const Inst& c_ins = insts[def_inst[lv] - 1u];
                        if (c_ins.op == 80u && c_ins.wc == 3u + vec_len[var_pointee[vid]]) {
                            const uint32_t cand = resolve(work[c_ins.off + 3u + lane]);
                            if (cand < bound && def_type[cand] == ins.res_type) direct_scalar = cand;
                        }
                    }
                    if (direct_scalar != 0u) {
                        alias[ins.res_id] = direct_scalar;
                        ins.dead = true;
                    } else {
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
        } else if (ins.op == 79u && ins.wc >= 7u && ins.res_id < bound && ins.res_type < bound) {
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
                        const uint32_t elem_id = resolve(work[c_ins.off + 3u + comp_idx]);
                        if (elem_id >= bound || def_inst[elem_id] == 0u) {
                            match = false;
                            break;
                        }
                        const Inst& e_ins = insts[def_inst[elem_id] - 1u];
                        const bool is_ext =
                            (e_ins.op == 81u) &&
                            ((e_ins.replace_ext_vec != 0u && e_ins.replace_ext_lane == k) ||
                             (e_ins.replace_ext_vec == 0u && e_ins.wc == 5u && work[e_ins.off + 4u] == k));
                        if (!is_ext) {
                            match = false;
                            break;
                        }
                        const uint32_t base_v =
                            resolve(e_ins.replace_ext_vec != 0u ? e_ins.replace_ext_vec : work[e_ins.off + 3u]);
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

    // Pass 3: Delete stores to promotable Function variables that have zero remaining live loads.
    for (Inst& ins : insts) {
        if (!ins.in_func || ins.dead) continue;
        const uint32_t* w = &work[ins.off];
        if (ins.op == 62u && ins.wc == 3u && w[1] < bound && promotable_var[w[1]] && !var_has_live_load[w[1]]) {
            ins.dead = true;
        }
    }

    // Pass 4: Full fixed-point pure SSA DCE (includes dead OpAccessChain & unused OpVariable).
    auto is_pure_dce = [&](const Inst& ins) -> bool {
        if (!ins.in_func || ins.res_id == 0u || ins.res_id >= bound) return false;
        const uint32_t op = ins.op;
        if (op == 12u) return glsl_ext_id != 0u && work[ins.off + 3u] == glsl_ext_id;
        if (op == 61u) return ins.wc == 4u;
        if (op == 59u) return promotable_var[ins.res_id] && !var_has_live_load[ins.res_id];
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
        uint32_t* wp = &work[ins.off];
        VisitFuncInstIdOperands(wp, ins.op, ins.wc, [&](uint32_t& id) {
            if (id < bound) ++use_count[id];
        });
    }
    bool changed = true;
    while (changed) {
        changed = false;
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
                uint32_t* wp = &work[ins.off];
                VisitFuncInstIdOperands(wp, ins.op, ins.wc, [&](uint32_t& id) {
                    if (id < bound && use_count[id] > 0u) --use_count[id];
                });
            }
        }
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
        if ((ins.op == 71u || ins.op == 72u || ins.op == 332u || ins.op == 5632u ||
             ins.op == 5u || ins.op == 6u) &&
            ins.wc >= 2u) {
            const uint32_t target = work[ins.off + 1u];
            if (target < bound && deleted_def[target]) ins.dead = true;
        } else if (ins.op == 8u || ins.op == 317u) {  // OpLine / OpNoLine
            ins.dead = true;
        }
    }

    std::vector<uint32_t> out;
    out.reserve(work.size());
    out.insert(out.end(), work.begin(), work.begin() + 5);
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
        out.insert(out.end(), work.begin() + std::ptrdiff_t(ins.off),
                   work.begin() + std::ptrdiff_t(ins.off + ins.wc));
    }

    if (!ValidateNoDanglingIds(out, bound, deleted_def)) {
        g_fallbacks.fetch_add(1u, std::memory_order_relaxed);
        return;
    }

    g_shaders_opt.fetch_add(1u, std::memory_order_relaxed);
    g_words_before.fetch_add(spv.size(), std::memory_order_relaxed);
    g_words_after.fetch_add(out.size(), std::memory_order_relaxed);
    spv.swap(out);
}

Stats GetStats() {
    return {
        g_shaders_opt.load(std::memory_order_relaxed),
        g_words_before.load(std::memory_order_relaxed),
        g_words_after.load(std::memory_order_relaxed),
        g_fallbacks.load(std::memory_order_relaxed),
    };
}

}  // namespace vkshader::opt
