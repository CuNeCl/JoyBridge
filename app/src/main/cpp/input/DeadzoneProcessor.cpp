#include "DeadzoneProcessor.h"

#include <algorithm>
#include <cmath>

namespace joybridge {

Vec2 DeadzoneProcessor::apply(float x, float y, float deadzone, bool square, float gamma) {
    x = std::clamp(x, -1.0f, 1.0f);
    y = std::clamp(y, -1.0f, 1.0f);
    deadzone = std::clamp(deadzone, 0.0f, 0.99f);
    gamma = std::clamp(gamma, 0.05f, 10.0f);

    if (square) {
        auto processAxis = [deadzone, gamma](float value) -> float {
            const float magnitude = std::fabs(value);
            if (magnitude <= deadzone) {
                return 0.0f;
            }
            const float adjusted = std::clamp((magnitude - deadzone) / (1.0f - deadzone), 0.0f, 1.0f);
            const float output = std::pow(adjusted, gamma);
            return value < 0.0f ? -output : output;
        };
        return Vec2{processAxis(x), processAxis(y)};
    }

    // 径向死区
    float radius = std::sqrt(x * x + y * y);
    if (radius <= 1e-6f || radius <= deadzone) {
        return Vec2{0.0f, 0.0f};
    }
    // 输入超出单位圆时限制到单位圆，避免非法输入导致速度异常。
    if (radius > 1.0f) {
        x /= radius;
        y /= radius;
        radius = 1.0f;
    }
    const float adjusted = std::clamp((radius - deadzone) / (1.0f - deadzone), 0.0f, 1.0f);
    const float outputMagnitude = std::pow(adjusted, gamma);
    return Vec2{(x / radius) * outputMagnitude, (y / radius) * outputMagnitude};
}

float ResponseCurve::apply(float magnitude, float gamma) {
    const float clamped = std::clamp(magnitude, 0.0f, 1.0f);
    return std::pow(clamped, std::clamp(gamma, 0.05f, 10.0f));
}

}  // namespace joybridge
