#pragma once

#include <string>

#include "common/Error.h"
#include "output/OutputSink.h"
#include "output/VirtualKeyboard.h"
#include "output/VirtualMouse.h"

namespace joybridge {

// 统一管理虚拟键盘与虚拟鼠标的创建、停止、销毁与状态查询。
class UinputManager {
public:
    bool initialize(Error* error = nullptr);
    void shutdown();
    bool isReady() const { return keyboardReady_ && mouseReady_; }
    bool keyboardReady() const { return keyboardReady_; }
    bool mouseReady() const { return mouseReady_; }

    VirtualKeyboard& keyboard() { return keyboard_; }
    VirtualMouse& mouse() { return mouse_; }
    const VirtualKeyboard& keyboard() const { return keyboard_; }
    const VirtualMouse& mouse() const { return mouse_; }

    void releaseAll();

private:
    VirtualKeyboard keyboard_;
    VirtualMouse mouse_;
    bool keyboardReady_ = false;
    bool mouseReady_ = false;
};

// OutputSink 的真实实现：写入 uinput 虚拟键盘/鼠标。
class UinputOutput : public OutputSink {
public:
    explicit UinputOutput(UinputManager* manager) : manager_(manager) {}

    bool keyEvent(int keyCode, bool down) override;
    bool mouseButtonEvent(int mouseButton, bool down) override;
    bool mouseMove(int dx, int dy) override;
    bool mouseScroll(int vertical, int horizontal) override;
    void releaseAll() override;

private:
    UinputManager* manager_ = nullptr;
};

}  // namespace joybridge
