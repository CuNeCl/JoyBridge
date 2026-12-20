#pragma once

#include <cstdint>
#include <map>
#include <string>

namespace joybridge {

// 输入状态快照：用于手柄测试页实时显示与状态推送。
struct InputStateSnapshot {
    std::map<std::string, bool> buttons;
    std::map<std::string, float> axes;
    float leftTrigger = 0.0f;
    float rightTrigger = 0.0f;
    int hatX = 0;
    int hatY = 0;
    int64_t timestampNs = 0;
};

class InputState {
public:
    void reset();
    void setButton(const std::string& name, bool pressed);
    void setAxis(const std::string& name, float normalized);
    void setTrigger(bool left, float value);
    void setHat(int x, int y);

    bool isPressed(const std::string& name) const;
    float axisValue(const std::string& name) const;

    const InputStateSnapshot& snapshot() const { return snapshot_; }

private:
    InputStateSnapshot snapshot_;
};

}  // namespace joybridge
