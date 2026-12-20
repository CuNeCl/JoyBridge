#include "InputNormalizer.h"

#include <algorithm>
#include <cmath>

namespace joybridge {

float InputNormalizer::normalizeBipolar(int raw, const AbsAxisInfo& info, const AxisCalibrationData& cal) {
    const float minimum = static_cast<float>(info.minimum);
    const float maximum = static_cast<float>(info.maximum);
    if (maximum <= minimum) {
        return 0.0f;
    }
    const float center = (minimum + maximum) * 0.5f;
    float value = 0.0f;
    const float rawF = static_cast<float>(raw);
    if (rawF >= center) {
        const float span = maximum - center;
        value = span > 0.0f ? (rawF - center) / span : 0.0f;
    } else {
        const float span = center - minimum;
        value = span > 0.0f ? (rawF - center) / span : 0.0f;
    }
    value = std::clamp(value, -1.0f, 1.0f);
    value = (value - cal.centerOffset) * cal.scale;
    if (cal.invert) {
        value = -value;
    }
    return std::clamp(value, -1.0f, 1.0f);
}

float InputNormalizer::normalizeUnipolar(int raw, const AbsAxisInfo& info) {
    const float minimum = static_cast<float>(info.minimum);
    const float maximum = static_cast<float>(info.maximum);
    if (maximum <= minimum) {
        return 0.0f;
    }
    const float rawF = static_cast<float>(raw);
    // 以 0 为中心的轴（min < 0 < max）：空闲为 0，正向行程映射到 [0, 1]。
    if (minimum < 0.0f && maximum > 0.0f) {
        if (rawF <= 0.0f) {
            return 0.0f;
        }
        return std::clamp(rawF / maximum, 0.0f, 1.0f);
    }
    const float value = (rawF - minimum) / (maximum - minimum);
    return std::clamp(value, 0.0f, 1.0f);
}

TriggerValues InputNormalizer::normalizeCombinedTrigger(int raw, const AbsAxisInfo& info) {
    TriggerValues values;
    const float bipolar = normalizeBipolar(raw, info);
    values.left = std::clamp(-bipolar, 0.0f, 1.0f);
    values.right = std::clamp(bipolar, 0.0f, 1.0f);
    return values;
}

float InputNormalizer::normalizeHat(int raw) {
    if (raw > 0) return 1.0f;
    if (raw < 0) return -1.0f;
    return 0.0f;
}

}  // namespace joybridge
