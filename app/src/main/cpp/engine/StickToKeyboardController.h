#pragma once

namespace joybridge {

// 摇杆映射为四方向按键（WASD / 方向键）：
// 独立评估每个方向，支持斜向同时按下（左上 = 上 + 左），
// 使用进入/退出双阈值迟滞，防止临界位置反复按下/释放。
class StickToKeyboardController {
public:
    static constexpr int kUp = 1 << 0;
    static constexpr int kDown = 1 << 1;
    static constexpr int kLeft = 1 << 2;
    static constexpr int kRight = 1 << 3;

    struct Config {
        float enterThreshold = 0.5f;
        float exitThreshold = 0.35f;
        bool invertX = false;
        bool invertY = false;
    };

    void configure(const Config& config);
    const Config& config() const { return config_; }

    // 输入归一化摇杆值，返回当前激活方向位掩码（kUp/kDown/kLeft/kRight）。
    int update(float x, float y);

    void reset() { activeMask_ = 0; }
    int activeMask() const { return activeMask_; }

    static int keyForDirection(int directionBit, int upKey, int downKey, int leftKey, int rightKey);

private:
    bool axisActive(bool current, float value, float thresholdEnter, float thresholdExit) const;

    Config config_;
    int activeMask_ = 0;
};

}  // namespace joybridge
