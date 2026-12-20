#pragma once

namespace joybridge {

// 摇杆 -> 鼠标速度模型：
// 归一化输入 -> 死区处理 -> 响应曲线 -> 灵敏度/加速度 -> 速度 * DeltaTime -> 相对位移。
class MouseVelocityController {
public:
    struct Config {
        float deadzone = 0.15f;
        bool squareDeadzone = false;
        float curveGamma = 2.0f;
        float sensitivity = 1.0f;
        float acceleration = 1.2f;
        float baseSpeed = 1200.0f;  // 满偏转时像素/秒
        bool invertX = false;
        bool invertY = false;
    };

    void configure(const Config& config) { config_ = config; }
    const Config& config() const { return config_; }

    // 计算本周期相对位移（浮点像素，由引擎统一累积小数部分后输出整数 REL_X/REL_Y）。
    void computeDelta(float x, float y, float dtSeconds, float& outDx, float& outDy) const;

private:
    Config config_;
};

}  // namespace joybridge
