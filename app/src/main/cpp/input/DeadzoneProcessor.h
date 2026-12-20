#pragma once

namespace joybridge {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

// 摇杆死区与响应曲线处理：默认径向死区，可选方形死区。
// 公式：r = sqrt(x^2 + y^2)；r <= deadzone 输出 0；
// 否则 adjusted = (r - deadzone) / (1 - deadzone)，output = direction * adjusted^gamma。
class DeadzoneProcessor {
public:
    static Vec2 apply(float x, float y, float deadzone, bool square, float gamma = 1.0f);
};

class ResponseCurve {
public:
    // 对 [0,1] 幅度应用幂函数响应曲线。
    static float apply(float magnitude, float gamma);
};

}  // namespace joybridge
