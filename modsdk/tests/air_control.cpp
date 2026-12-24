// Host test: compile as C++20 with src, native/compat and the SDK runtime on the include path.
#include "game/mod_air_control.h"

#include <cassert>

using namespace game::mods::vehicle;

int main() {
    X86Context ctx{};
    const float frame = 1.0f / 20.0f;
    const float half = frame / 2;
    std::memcpy(&ctx.xmm[7], &half, sizeof(half));
    assert(RotationStepSeconds(0x003447B0u, ctx, frame) == frame);
    assert(RotationStepSeconds(0u, ctx, frame) == 0.0f);
    const float dt = RotationStepSeconds(0x00344C08u, ctx, frame);
    assert(dt == half);

    for (float input : {-1.0f, -0.5f, 0.5f, 1.0f}) {
        const auto command = AirRate::FromInput(input, 1.75f, 360.0f, frame);
        const float initial = input * 2.0f;
        const float added = command.Target(initial) - initial;
        float angle = added * frame;
        for (float speed : {1.0f, 3.0f}) {
            const float native = -std::copysign(speed, input);
            angle += (command.Target(native) - added) * dt;
        }
        assert(std::abs(angle + input * 630.0f * kRadians * frame) < 1e-5f);
        const float fast = -std::copysign(8.0f, input);
        assert(std::abs(command.Target(fast) - fast * 1.75f) < 1e-5f);
    }
    const auto slow_frame = AirRate::FromInput(1.0f, 1.75f, 360.0f, 0.25f);
    assert(std::abs(slow_frame.Target(0) * 0.25f + 150.0f * kRadians) < 1e-5f);
}
