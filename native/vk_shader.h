#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// The renderer's HLSL (the SDK's translated shaders and the full screen passes) to SPIR-V with glslang, and a cache
// of the results on disk: compiling is slow on a phone and the same shaders come back every run.
// Bindings, one descriptor set: b0 and b1 at 0 and 1, t0 to t3 at 2 to 5, s0 to s3 at 6 to 9.
namespace vkshader {

constexpr uint32_t kBindingConstants = 0;  // b0
constexpr uint32_t kBindingTextures = 2;   // t0
constexpr uint32_t kBindingSamplers = 6;   // s0
constexpr uint32_t kBindings = 10;

enum class Stage { Vertex, Pixel };

void Init(const std::filesystem::path& cache_dir);
// Toggle SPIR-V RelaxedPrecision (FP16) pixel combiner pass (disabled on PowerVR Rogue GPUs to avoid USC channel mix bugs).
void SetRelaxedPrecisionEnabled(bool enabled);
// the SPIR-V of hlsl's entry point, named "main" in the module; false after logging why
bool Compile(const std::string& hlsl, const char* entry, Stage stage, uint64_t hash, std::vector<uint32_t>& spirv);
// Iterate every preloaded/compiled SPIR-V binary in RAM (used to warm VkShaderModules on startup)
void ForEachCached(const std::function<void(uint64_t, const std::vector<uint32_t>&)>& fn);
size_t CachedCount();
// Wait for any queued SPIR-V disk writes to flush cleanly (called on Android background/exit)
void Flush();

}  // namespace vkshader
