#pragma once

namespace joybridge {

// 输出抽象：真实实现写入 uinput 虚拟设备，测试实现记录事件。
// keyCode 为 Linux KEY_* 代码；mouseButton 为 Linux BTN_* 代码。
class OutputSink {
public:
    virtual ~OutputSink() = default;
    virtual bool keyEvent(int keyCode, bool down) = 0;
    virtual bool mouseButtonEvent(int mouseButton, bool down) = 0;
    virtual bool mouseMove(int dx, int dy) = 0;
    virtual bool mouseScroll(int vertical, int horizontal) = 0;
    virtual void releaseAll() = 0;
};

}  // namespace joybridge
