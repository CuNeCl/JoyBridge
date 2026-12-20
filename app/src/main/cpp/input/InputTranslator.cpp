#include "InputTranslator.h"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <cmath>

#include "common/InputCodes.h"
#include "common/Logger.h"
#include "common/Time.h"
#include "device/EvdevDevice.h"

namespace joybridge {
namespace {

const char* kDpadNames[4] = {"DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT"};

int dpadIndexFromCanonical(const std::string& canonical) {
    for (int i = 0; i < 4; ++i) {
        if (canonical == kDpadNames[i]) {
            return i;
        }
    }
    return -1;
}

}  // namespace

void InputTranslator::setDevice(const DeviceInfo& info) {
    deviceInfo_ = info;
    reset();
}

void InputTranslator::reset() {
    state_.reset();
    rawAxisValues_.clear();
    hatX_ = 0;
    hatY_ = 0;
    for (int i = 0; i < 4; ++i) {
        hatDpad_[i] = false;
        btnDpad_[i] = false;
        emittedDpad_[i] = false;
    }
    calibrating_ = false;
    calibrationSum_.clear();
    calibrationCount_.clear();
    // 初始化状态快照，保证测试页可以看到所有按钮/轴
    state_.setHat(0, 0);
    state_.setTrigger(true, 0.0f);
    state_.setTrigger(false, 0.0f);
    for (const char* name : {"LEFT_STICK_X", "LEFT_STICK_Y", "RIGHT_STICK_X", "RIGHT_STICK_Y"}) {
        state_.setAxis(name, 0.0f);
    }
    for (const char* name : {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "SELECT", "START", "MODE", "L3", "R3",
                             "DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT"}) {
        state_.setButton(name, false);
    }
    // Android 原生系统按键（BACK/MENU/HOME/VOLUME/POWER/SEARCH 等）作为可映射来源
    for (const auto& name : allAndroidKeyNames()) {
        state_.setButton(name, false);
    }
}

AxisCalibrationData InputTranslator::calibrationFor(const std::string& axisName) const {
    auto it = calibration_.find(axisName);
    return it != calibration_.end() ? it->second : AxisCalibrationData{};
}

void InputTranslator::translate(const input_event& ev, int64_t timestampNs, std::vector<ControllerInput>& out) {
    if (ev.type == EV_KEY) {
        const std::string canonical = canonicalButtonName(ev.code);
        if (canonical.empty()) {
            // 非手柄按钮：检查是否为 Android 原生系统按键（BACK/MENU/HOME/VOLUME/POWER/SEARCH 等）
            const std::string androidKey = androidKeyNameFromLinux(ev.code);
            if (!androidKey.empty()) {
                const bool pressed = ev.value != 0;
                ControllerInput input;
                input.deviceId = 0;
                input.kind = InputKind::Button;
                input.sourceName = androidKey;
                input.eventType = ev.type;
                input.eventCode = ev.code;
                input.rawValue = ev.value;
                input.normalizedValue = pressed ? 1.0f : 0.0f;
                input.timestampNs = timestampNs;
                input.pressed = pressed;
                state_.setButton(androidKey, pressed);
                out.push_back(std::move(input));
            }
            return;
        }
        const bool pressed = ev.value != 0;
        const int dpadIndex = dpadIndexFromCanonical(canonical);
        if (dpadIndex >= 0) {
            btnDpad_[dpadIndex] = pressed;
            updateDpad(out, timestampNs);
            return;
        }
        ControllerInput input;
        input.deviceId = 0;
        input.kind = InputKind::Button;
        input.sourceName = canonical;
        input.eventType = ev.type;
        input.eventCode = ev.code;
        input.rawValue = ev.value;
        input.normalizedValue = pressed ? 1.0f : 0.0f;
        input.timestampNs = timestampNs;
        input.pressed = pressed;
        state_.setButton(canonical, pressed);
        out.push_back(std::move(input));
        return;
    }

    if (ev.type != EV_ABS) {
        return;
    }

    const std::string axisName = canonicalAxisName(ev.code);
    if (axisName.empty()) {
        return;
    }
    AbsAxisInfo info;
    auto infoIt = deviceInfo_.absInfo.find(static_cast<uint16_t>(ev.code));
    if (infoIt != deviceInfo_.absInfo.end()) {
        info = infoIt->second;
    }
    rawAxisValues_[static_cast<uint16_t>(ev.code)] = ev.value;
    if (calibrating_) {
        accumulateCalibration(static_cast<uint16_t>(ev.code), ev.value);
    }

    if (ev.code == ABS_HAT0X || ev.code == ABS_HAT0Y) {
        const int value = ev.value > 0 ? 1 : (ev.value < 0 ? -1 : 0);
        if (ev.code == ABS_HAT0X) {
            hatX_ = value;
            hatDpad_[2] = value < 0;
            hatDpad_[3] = value > 0;
        } else {
            hatY_ = value;
            hatDpad_[0] = value < 0;
            hatDpad_[1] = value > 0;
        }
        state_.setHat(hatX_, hatY_);
        ControllerInput input;
        input.kind = InputKind::Hat;
        input.sourceName = axisName;
        input.eventType = ev.type;
        input.eventCode = ev.code;
        input.rawValue = ev.value;
        input.normalizedValue = InputNormalizer::normalizeHat(ev.value);
        input.timestampNs = timestampNs;
        input.pressed = value != 0;
        out.push_back(std::move(input));
        updateDpad(out, timestampNs);
        return;
    }

    if (ev.code == ABS_X || ev.code == ABS_Y || ev.code == ABS_RX || ev.code == ABS_RY) {
        const float normalized = InputNormalizer::normalizeBipolar(ev.value, info, calibrationFor(axisName));
        state_.setAxis(axisName, normalized);
        ControllerInput input;
        input.kind = InputKind::Axis;
        input.sourceName = axisName;
        input.eventType = ev.type;
        input.eventCode = ev.code;
        input.rawValue = ev.value;
        input.normalizedValue = normalized;
        input.timestampNs = timestampNs;
        input.pressed = std::fabs(normalized) > 0.001f;
        out.push_back(std::move(input));
        return;
    }

    // 扳机轴：ABS_Z / ABS_RZ / ABS_GAS / ABS_BRAKE
    if (options_.combinedTriggers && ev.code == ABS_Z) {
        const TriggerValues values = InputNormalizer::normalizeCombinedTrigger(ev.value, info);
        ControllerInput left;
        left.kind = InputKind::Trigger;
        left.sourceName = "LEFT_TRIGGER";
        left.eventType = ev.type;
        left.eventCode = ev.code;
        left.rawValue = ev.value;
        left.normalizedValue = values.left;
        left.timestampNs = timestampNs;
        left.pressed = values.left > 0.0f;
        out.push_back(std::move(left));

        ControllerInput right;
        right.kind = InputKind::Trigger;
        right.sourceName = "RIGHT_TRIGGER";
        right.eventType = ev.type;
        right.eventCode = ev.code;
        right.rawValue = ev.value;
        right.normalizedValue = values.right;
        right.timestampNs = timestampNs;
        right.pressed = values.right > 0.0f;
        out.push_back(std::move(right));

        state_.setTrigger(true, values.left);
        state_.setTrigger(false, values.right);
        return;
    }

    if (ev.code == ABS_Z || ev.code == ABS_RZ || ev.code == ABS_GAS || ev.code == ABS_BRAKE) {
        const bool left = (ev.code == ABS_Z || ev.code == ABS_BRAKE);
        const float normalized = InputNormalizer::normalizeUnipolar(ev.value, info);
        state_.setTrigger(left, normalized);
        ControllerInput input;
        input.kind = InputKind::Trigger;
        input.sourceName = left ? "LEFT_TRIGGER" : "RIGHT_TRIGGER";
        input.eventType = ev.type;
        input.eventCode = ev.code;
        input.rawValue = ev.value;
        input.normalizedValue = normalized;
        input.timestampNs = timestampNs;
        input.pressed = normalized > 0.0f;
        out.push_back(std::move(input));
    }
}

void InputTranslator::updateDpad(std::vector<ControllerInput>& out, int64_t timestampNs) {
    for (int i = 0; i < 4; ++i) {
        const bool combined = hatDpad_[i] || btnDpad_[i];
        state_.setButton(kDpadNames[i], combined);
        if (combined != emittedDpad_[i]) {
            emittedDpad_[i] = combined;
            ControllerInput input;
            input.kind = InputKind::Button;
            input.sourceName = kDpadNames[i];
            input.eventType = EV_KEY;
            input.eventCode = 0;
            input.rawValue = combined ? 1 : 0;
            input.normalizedValue = combined ? 1.0f : 0.0f;
            input.timestampNs = timestampNs;
            input.pressed = combined;
            out.push_back(std::move(input));
        }
    }
}

bool InputTranslator::resync(EvdevDevice& device, std::vector<ControllerInput>& out, Error* error, bool initialSync) {
    logInfo("InputTranslator", initialSync ? "独占建立后同步当前按键与轴状态（不触发映射动作）"
                                           : "SYN_DROPPED 恢复：重新读取设备按键与轴状态");
    std::vector<uint16_t> pressedKeys;
    if (!device.getKeyState(pressedKeys, error)) {
        return false;
    }
    const int64_t timestampNs = nowNs();
    // 按键状态：对比快照，补齐遗漏的按下/释放
    for (const auto& entry : state_.snapshot().buttons) {
        const std::string& name = entry.first;
        const int dpadIndex = dpadIndexFromCanonical(name);
        bool pressed = false;
        if (dpadIndex >= 0) {
            pressed = entry.second;  // 十字键由下方轴与按键重新计算
        } else {
            int code = buttonCodeFromCanonical(name);
            if (code < 0) {
                code = androidKeyCodeFromName(name);
            }
            pressed = code >= 0 && std::find(pressedKeys.begin(), pressedKeys.end(), code) != pressedKeys.end();
            if (pressed != entry.second) {
                ControllerInput input;
                input.kind = InputKind::Button;
                input.sourceName = name;
                input.eventType = EV_KEY;
                input.eventCode = code;
                input.rawValue = pressed ? 1 : 0;
                input.normalizedValue = pressed ? 1.0f : 0.0f;
                input.timestampNs = timestampNs;
                input.pressed = pressed;
                state_.setButton(name, pressed);
                out.push_back(std::move(input));
            }
        }
    }
    // 重新读取所有绝对轴当前值并走统一转换流程
    for (const auto& axisEntry : deviceInfo_.absInfo) {
        AbsAxisInfo current;
        if (!device.getAbsState(axisEntry.first, current, error)) {
            continue;
        }
        input_event ev {};
        ev.type = EV_ABS;
        ev.code = axisEntry.first;
        ev.value = current.value;
        translate(ev, timestampNs, out);
    }
    return true;
}

void InputTranslator::beginCalibration() {
    calibrating_ = true;
    calibrationSum_.clear();
    calibrationCount_.clear();
    logInfo("InputTranslator", "开始摇杆中心校准");
}

void InputTranslator::accumulateCalibration(uint16_t axis, int raw) {
    if (axis != ABS_X && axis != ABS_Y && axis != ABS_RX && axis != ABS_RY) {
        return;
    }
    calibrationSum_[axis] += static_cast<double>(raw);
    calibrationCount_[axis] += 1;
}

void InputTranslator::finishCalibration(std::map<std::string, AxisCalibrationData>& outCalibration) {
    calibrating_ = false;
    outCalibration = calibration_;
    for (const auto& entry : calibrationSum_) {
        const uint16_t axis = entry.first;
        const int count = calibrationCount_[axis];
        if (count <= 0) {
            continue;
        }
        const auto infoIt = deviceInfo_.absInfo.find(axis);
        if (infoIt == deviceInfo_.absInfo.end()) {
            continue;
        }
        const double avg = entry.second / static_cast<double>(count);
        const std::string name = canonicalAxisName(axis);
        AxisCalibrationData data = calibrationFor(name);
        // 计算平均位置相对中心的归一化偏移
        data.centerOffset = InputNormalizer::normalizeBipolar(static_cast<int>(std::lround(avg)), infoIt->second);
        outCalibration[name] = data;
    }
    calibration_ = outCalibration;
    calibrationSum_.clear();
    calibrationCount_.clear();
    logInfo("InputTranslator", "摇杆中心校准完成");
}

}  // namespace joybridge
