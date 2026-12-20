#pragma once

#include <linux/input.h>

#include <map>
#include <string>
#include <vector>

#include "common/Error.h"
#include "device/DeviceInfo.h"
#include "input/ControllerInput.h"
#include "input/InputNormalizer.h"
#include "input/InputState.h"

namespace joybridge {

class EvdevDevice;

struct TranslatorOptions {
    bool combinedTriggers = false;
};

// 将原始 evdev 事件转换为标准化 ControllerInput，并维护实时输入状态与校准数据。
class InputTranslator {
public:
    InputTranslator() = default;

    void setDevice(const DeviceInfo& info);
    void setOptions(const TranslatorOptions& options) { options_ = options; }
    const TranslatorOptions& options() const { return options_; }
    void reset();

    void translate(const input_event& ev, int64_t timestampNs, std::vector<ControllerInput>& out);

    // SYN_DROPPED 恢复：重新读取内核中的按键/轴状态并产生差异输入。
    // initialSync=true 用于独占建立后的初始状态同步（只更新内部快照，不产生动作）。
    bool resync(EvdevDevice& device, std::vector<ControllerInput>& out, Error* error = nullptr, bool initialSync = false);

    const InputState& state() const { return state_; }
    const InputStateSnapshot& snapshot() const { return state_.snapshot(); }
    const DeviceInfo& deviceInfo() const { return deviceInfo_; }

    // 摇杆校准：记录一段时间内的中心值，生成偏移校准参数。
    void beginCalibration();
    void finishCalibration(std::map<std::string, AxisCalibrationData>& outCalibration);
    bool isCalibrating() const { return calibrating_; }

    const std::map<std::string, AxisCalibrationData>& calibration() const { return calibration_; }
    void setCalibration(const std::map<std::string, AxisCalibrationData>& calibration) { calibration_ = calibration; }

private:
    void updateDpad(std::vector<ControllerInput>& out, int64_t timestampNs);
    void accumulateCalibration(uint16_t axis, int raw);
    AxisCalibrationData calibrationFor(const std::string& axisName) const;

    DeviceInfo deviceInfo_;
    TranslatorOptions options_;
    InputState state_;
    std::map<uint16_t, int> rawAxisValues_;
    std::map<std::string, AxisCalibrationData> calibration_;

    int hatX_ = 0;
    int hatY_ = 0;
    bool hatDpad_[4] = {false, false, false, false};   // up down left right
    bool btnDpad_[4] = {false, false, false, false};   // up down left right
    bool emittedDpad_[4] = {false, false, false, false};

    bool calibrating_ = false;
    std::map<uint16_t, double> calibrationSum_;
    std::map<uint16_t, int> calibrationCount_;
};

}  // namespace joybridge
