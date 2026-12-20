#include <linux/input-event-codes.h>

#include "TestHarness.h"
#include "engine/MouseVelocityController.h"
#include "input/DeadzoneProcessor.h"
#include "input/InputNormalizer.h"

using namespace joybridge;

namespace {

AbsAxisInfo makeInfo(int min, int max) {
    AbsAxisInfo info;
    info.supported = true;
    info.minimum = min;
    info.maximum = max;
    return info;
}

}  // namespace

TEST_CASE(bipolar_normalization_centered_stick) {
    const AbsAxisInfo info = makeInfo(-32768, 32767);
    CHECK_NEAR(InputNormalizer::normalizeBipolar(-32768, info), -1.0f, 1e-4);
    CHECK_NEAR(InputNormalizer::normalizeBipolar(32767, info), 1.0f, 1e-4);
    CHECK_NEAR(InputNormalizer::normalizeBipolar(0, info), 0.0f, 1e-3);
    CHECK_NEAR(InputNormalizer::normalizeBipolar(16384, info), 0.5f, 1e-3);
    CHECK_NEAR(InputNormalizer::normalizeBipolar(-16384, info), -0.5f, 1e-3);
    // 非法值钳制
    CHECK_NEAR(InputNormalizer::normalizeBipolar(999999, info), 1.0f, 1e-6);
    CHECK_NEAR(InputNormalizer::normalizeBipolar(-999999, info), -1.0f, 1e-6);
}

TEST_CASE(bipolar_normalization_zero_based_range) {
    const AbsAxisInfo info = makeInfo(0, 255);
    CHECK_NEAR(InputNormalizer::normalizeBipolar(0, info), -1.0f, 1e-4);
    CHECK_NEAR(InputNormalizer::normalizeBipolar(255, info), 1.0f, 1e-4);
    CHECK_NEAR(InputNormalizer::normalizeBipolar(128, info), 0.0f, 0.01);
}

TEST_CASE(bipolar_normalization_calibration_and_invert) {
    const AbsAxisInfo info = makeInfo(-32768, 32767);
    AxisCalibrationData cal;
    cal.centerOffset = 0.2f;
    CHECK_NEAR(InputNormalizer::normalizeBipolar(static_cast<int>(0.2f * 32767), info, cal), 0.0f, 0.01);
    AxisCalibrationData inverted;
    inverted.invert = true;
    CHECK_NEAR(InputNormalizer::normalizeBipolar(16384, info, inverted), -0.5f, 1e-3);
    // 非法范围不崩溃
    const AbsAxisInfo invalid = makeInfo(10, 10);
    CHECK_NEAR(InputNormalizer::normalizeBipolar(10, invalid), 0.0f, 1e-6);
}

TEST_CASE(unipolar_trigger_normalization) {
    const AbsAxisInfo standard = makeInfo(0, 255);
    CHECK_NEAR(InputNormalizer::normalizeUnipolar(0, standard), 0.0f, 1e-6);
    CHECK_NEAR(InputNormalizer::normalizeUnipolar(128, standard), 0.502f, 0.01);
    CHECK_NEAR(InputNormalizer::normalizeUnipolar(255, standard), 1.0f, 1e-6);
    // 以 0 为中心的扳机轴：空闲为 0，负半轴忽略
    const AbsAxisInfo centered = makeInfo(-1000000, 1000000);
    CHECK_NEAR(InputNormalizer::normalizeUnipolar(0, centered), 0.0f, 1e-6);
    CHECK_NEAR(InputNormalizer::normalizeUnipolar(-500000, centered), 0.0f, 1e-6);
    CHECK_NEAR(InputNormalizer::normalizeUnipolar(500000, centered), 0.5f, 1e-3);
    CHECK_NEAR(InputNormalizer::normalizeUnipolar(1000000, centered), 1.0f, 1e-6);
}

TEST_CASE(combined_trigger_axis_split) {
    const AbsAxisInfo info = makeInfo(-1000000, 1000000);
    TriggerValues left = InputNormalizer::normalizeCombinedTrigger(-500000, info);
    CHECK_NEAR(left.left, 0.5f, 1e-3);
    CHECK_NEAR(left.right, 0.0f, 1e-6);
    TriggerValues right = InputNormalizer::normalizeCombinedTrigger(1000000, info);
    CHECK_NEAR(right.left, 0.0f, 1e-6);
    CHECK_NEAR(right.right, 1.0f, 1e-6);
    TriggerValues idle = InputNormalizer::normalizeCombinedTrigger(0, info);
    CHECK_NEAR(idle.left, 0.0f, 1e-6);
    CHECK_NEAR(idle.right, 0.0f, 1e-6);
}

TEST_CASE(hat_normalization) {
    CHECK_NEAR(InputNormalizer::normalizeHat(-1), -1.0f, 1e-6);
    CHECK_NEAR(InputNormalizer::normalizeHat(0), 0.0f, 1e-6);
    CHECK_NEAR(InputNormalizer::normalizeHat(1), 1.0f, 1e-6);
}

TEST_CASE(radial_deadzone_rescale_and_direction) {
    // 死区内归零
    Vec2 inside = DeadzoneProcessor::apply(0.1f, 0.05f, 0.15f, false, 1.0f);
    CHECK_NEAR(inside.x, 0.0f, 1e-6);
    CHECK_NEAR(inside.y, 0.0f, 1e-6);

    // 死区外重新映射：r=0.5, dz=0.15 -> (0.5-0.15)/0.85 = 0.4118
    Vec2 outside = DeadzoneProcessor::apply(0.5f, 0.0f, 0.15f, false, 1.0f);
    CHECK_NEAR(outside.x, (0.5f - 0.15f) / 0.85f, 1e-4);
    CHECK_NEAR(outside.y, 0.0f, 1e-6);

    // 方向保持：斜向输入归一化后仍为单位方向
    Vec2 diagonal = DeadzoneProcessor::apply(0.8f, 0.8f, 0.1f, false, 1.0f);
    const float magnitude = std::sqrt(diagonal.x * diagonal.x + diagonal.y * diagonal.y);
    CHECK_NEAR(diagonal.x, diagonal.y, 1e-5);
    CHECK_TRUE(magnitude > 0.99f && magnitude <= 1.0001f);

    // 超出单位圆时限制到单位圆，不产生非法速度（斜向满偏 (0.9,0.9) 归一化为单位方向）
    Vec2 overflow = DeadzoneProcessor::apply(0.9f, 0.9f, 0.15f, false, 1.0f);
    const float overflowMag = std::sqrt(overflow.x * overflow.x + overflow.y * overflow.y);
    CHECK_NEAR(overflow.x, 0.7071f, 1e-3);
    CHECK_NEAR(overflow.y, 0.7071f, 1e-3);
    CHECK_NEAR(overflowMag, 1.0f, 1e-3);
    // 超出范围的非法分量先被钳制
    Vec2 illegal = DeadzoneProcessor::apply(5.0f, -9.0f, 0.1f, false, 1.0f);
    CHECK_NEAR(illegal.x, 0.7071f, 1e-3);
    CHECK_NEAR(illegal.y, -0.7071f, 1e-3);

    // gamma 曲线
    Vec2 gamma = DeadzoneProcessor::apply(0.575f, 0.0f, 0.15f, false, 2.0f);
    CHECK_NEAR(gamma.x, 0.25f, 1e-3);
}

TEST_CASE(square_deadzone_option) {
    Vec2 result = DeadzoneProcessor::apply(0.5f, 0.1f, 0.15f, true, 1.0f);
    CHECK_NEAR(result.x, (0.5f - 0.15f) / 0.85f, 1e-4);
    CHECK_NEAR(result.y, 0.0f, 1e-6);
    Vec2 negative = DeadzoneProcessor::apply(-0.5f, 0.0f, 0.15f, true, 1.0f);
    CHECK_NEAR(negative.x, -(0.5f - 0.15f) / 0.85f, 1e-4);
}

TEST_CASE(response_curve_power) {
    CHECK_NEAR(ResponseCurve::apply(0.5f, 2.0f), 0.25f, 1e-5);
    CHECK_NEAR(ResponseCurve::apply(1.0f, 3.0f), 1.0f, 1e-5);
    CHECK_NEAR(ResponseCurve::apply(0.0f, 2.0f), 0.0f, 1e-6);
    CHECK_NEAR(ResponseCurve::apply(2.0f, 2.0f), 1.0f, 1e-5);  // 钳制到 1
}

TEST_CASE(mouse_velocity_model) {
    MouseVelocityController controller;
    MouseVelocityController::Config config;
    config.deadzone = 0.0f;
    config.curveGamma = 1.0f;
    config.sensitivity = 1.0f;
    config.acceleration = 1.0f;
    config.baseSpeed = 1000.0f;
    controller.configure(config);

    float dx = 0.0f;
    float dy = 0.0f;
    controller.computeDelta(1.0f, 0.0f, 0.01f, dx, dy);
    CHECK_NEAR(dx, 10.0f, 1e-3);
    CHECK_NEAR(dy, 0.0f, 1e-4);

    // dt 被限制在 0.05s，防止过载时产生跳变
    controller.computeDelta(1.0f, 0.0f, 5.0f, dx, dy);
    CHECK_NEAR(dx, 50.0f, 1e-3);

    // 反转
    config.invertX = true;
    config.invertY = true;
    controller.configure(config);
    controller.computeDelta(0.0f, -1.0f, 0.01f, dx, dy);
    CHECK_NEAR(dy, 10.0f, 1e-3);

    // 死区内无移动
    config.invertX = false;
    config.invertY = false;
    config.deadzone = 0.15f;
    controller.configure(config);
    controller.computeDelta(0.05f, 0.05f, 0.01f, dx, dy);
    CHECK_NEAR(dx, 0.0f, 1e-6);
    CHECK_NEAR(dy, 0.0f, 1e-6);
}

int main() {
    return jbtest::runAll();
}
