#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vkshader::opt {

struct Stats {
    uint64_t shaders_optimized = 0;
    uint64_t words_before = 0;
    uint64_t words_after = 0;
    uint64_t validation_fallbacks = 0;
};

// Lightweight zero-dependency SPIR-V optimizer for glslang output (disableOptimizer=true):
// 1. Intra-block Function-variable store-to-load forwarding (promotes local temp vars to SSA)
// 2. Vector-lane constant OpAccessChain -> OpCompositeExtract / scalar folding
// 3. Identity OpCopyObject / OpVectorShuffle folding
// 4. Dead intra-block store, dead Function OpVariable, and full fixed-point pure SSA DCE
// Validates zero dangling ID references before committing; restores original bytes on any anomaly.
void OptimizeSpirv(std::vector<uint32_t>& spv);

Stats GetStats();

}  // namespace vkshader::opt
