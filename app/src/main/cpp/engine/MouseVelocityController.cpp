#include "MouseVelocityController.h"

#include <algorithm>
#include <cmath>

#include "input/DeadzoneProcessor.h"

namespace joybridge {

void MouseVelocityController::computeDelta(float x, float y, float dtSeconds, float& outDx, float& outDy) const {
    outDx = 0.0f;
    outDy = 0.0f;
    if (dtSeconds <= 0.0f) {
        return;
    }
    // 限制单周期积分步长，防止事件处理过载时产生巨大跳变或延迟累积。
    const float dt = std::clamp(dtSeconds, 0.0f, 0.05f);

    const Vec2 processed = DeadzoneProcessor::apply(x, y, config_.deadzone, config_.squareDeadzone, config_.curveGamma);
    const float magnitude = std::sqrt(processed.x * processed.x + processed.y * processed.y);
    if (magnitude <= 1e-6f) {
        return;
    }
    const float directionX = processed.x / magnitude;
    const float directionY = processed.y / magnitude;

    // 幅度经死区重映射后范围 [0,1]，再按加速度指数调整速度曲线。
    const float clampedMagnitude = std::clamp(magnitude, 0.0f, 1.0f);
    const float acceleration = std::clamp(config_.acceleration, 0.1f, 5.0f);
    const float speedFactor = std::pow(clampedMagnitude, acceleration);
    const float speed = config_.baseSpeed * std::clamp(config_.sensitivity, 0.05f, 10.0f) * speedFactor;

    float vx = directionX * speed;
    float vy = directionY * speed;
    if (config_.invertX) vx = -vx;
    if (config_.invertY) vy = -vy;

    outDx = vx * dt;
    outDy = vy * dt;
}

}  // namespace joybridge
