#pragma once

#include <cstdint>
#include <string>

namespace joybridge {

enum class InputKind { Button, Axis, Hat, Trigger };

// 标准化后的统一手柄输入模型：屏蔽不同厂商的 Linux 事件编码差异。
struct ControllerInput {
    int deviceId = 0;
    InputKind kind = InputKind::Button;

    std::string sourceName;

    int eventType = 0;
    int eventCode = 0;

    int rawValue = 0;
    float normalizedValue = 0.0f;
    int64_t timestampNs = 0;
    bool pressed = false;
};

}  // namespace joybridge
