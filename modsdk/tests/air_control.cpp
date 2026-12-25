// Host test: compile as C++20 with src, native/compat and the SDK runtime on the include path.
#include "game/mod_air_control.h"

#include <cassert>

using namespace game::mods::vehicle;

static void CheckTrickAngles() {
    // Facing left: forward is world -X and right is world -Z.
    const AirBasis car{{0, 0, -1}, {0, 1, 0}, {1, 0, 0}};
    for (int fps : {20, 30, 60, 90, 120}) {
        const float dt = 1.0f / fps;
        for (float steer : {-1.0f, -0.5f, 0.5f, 1.0f}) {
            for (float lean : {-1.0f, -0.5f, 0.5f, 1.0f}) {
                const auto roll = AirRate::FromInput(steer, 1.35f, 360, dt);
                const auto flip = AirRate::FromInput(lean, 1.35f, 360, dt);
                const float delta[] = {roll.Target(0) * dt, 0.1f, -flip.Target(0) * dt};
                const auto angles = car.Project(delta);
                assert(std::abs(angles.roll * fps - steer * 486 * kRadians) < 1e-5f);
                assert(std::abs(angles.flip * fps + lean * 486 * kRadians) < 1e-5f);
            }
        }
    }

    // Coasting through 90 degrees about (right + back) / sqrt(2) gives
    // 90 / sqrt(2) degrees per axis. Two independent atan2s would give 90 each.
    const AirBasis start{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const float a = std::sqrt(0.5f);
    const AirBasis end{{0.5f, a, 0.5f}, {-a, 0, a}, {0.5f, -a, 0.5f}};
    const auto coast = start.DeltaTo(end);
    assert(std::abs(coast.roll + 90 * a * kRadians) < 1e-5f);
    assert(std::abs(coast.flip - 90 * a * kRadians) < 1e-5f);
    const auto reverse = end.DeltaTo(start);
    assert(std::abs(coast.roll + reverse.roll) < 1e-5f);
    assert(std::abs(coast.flip + reverse.flip) < 1e-5f);
    for (const auto& next : {start, car}) {
        const auto yaw = start.DeltaTo(next);
        assert(yaw.roll == 0.0f && yaw.flip == 0.0f);
    }
}

static void CheckAiTricks() {
    for (int fps : {20, 30, 60, 90, 120, 73}) {
        const float dt = 1.0f / fps;
        AiAirTrick ai;
        auto ground = [&]() {
            for (int frame = 0; frame < fps / 4; ++frame) assert(ai.Step(false, dt, 1, 0, 0) == 0);
        };
        assert(ai.Step(true, dt, 1, 10, 0) == 0);
        ground();
        assert(ai.Step(true, dt, 1, 4, 0) == 0);
        assert(ai.Step(true, dt, 1, 10, 0) == 0);
        ground();
        assert(ai.Step(true, dt, 0.1f, 10, 0) == 0);
        for (int jump = 0; jump < 4; ++jump) {
            ground();
            float angle = 0;
            for (int frame = 0; frame < fps; ++frame) {
                angle += ai.Step(true, dt, frame ? -1 : 1, frame ? -2 : 6, 0);
            }
            assert(ai.flip == (jump % 2 == 1));
            assert(std::abs(angle - (jump < 2 ? 360 : -360) * kRadians) < 1e-5f);
        }
        ground();
        assert(ai.Step(true, dt, 1, 5, 1) != 0 && ai.flip);
        assert(ai.Step(false, dt, 1, 0, 1) == 0);
        assert(ai.Step(true, dt, 1, 10, 1) == 0);
        ground();
        assert(ai.Step(true, dt, 1, NAN, 1) == 0);
    }
}

int main() {
    CheckAiTricks();
    CheckTrickAngles();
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
