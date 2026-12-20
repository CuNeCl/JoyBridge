#pragma once

#include "device/DeviceInfo.h"

namespace joybridge {

// 轴校准参数：中心偏移（归一化后）、缩放系数与方向反转。
struct AxisCalibrationData {
    float centerOffset = 0.0f;
    float scale = 1.0f;
    bool invert = false;
};

struct TriggerValues {
    float left = 0.0f;
    float right = 0.0f;
};

class InputNormalizer {
public:
    // 双极轴归一化到 [-1, 1]，按 min/center/max 分段线性映射并应用校准。
    static float normalizeBipolar(int raw, const AbsAxisInfo& info, const AxisCalibrationData& cal = {});

    // 单极扳机轴归一化到 [0, 1]，兼容最小值为 0 与以 0 为中心的设备。
    static float normalizeUnipolar(int raw, const AbsAxisInfo& info);

    // 组合扳机轴（单个轴左右两半分别表示 LT/RT）拆分为左右扳机值 [0, 1]。
    static TriggerValues normalizeCombinedTrigger(int raw, const AbsAxisInfo& info);

    // 十字键轴归一化到 -1 / 0 / 1。
    static float normalizeHat(int raw);
};

}  // namespace joybridge
