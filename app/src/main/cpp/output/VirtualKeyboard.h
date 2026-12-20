#pragma once

#include <string>

#include "common/Error.h"
#include "output/UinputDevice.h"

namespace joybridge {

class KeyboardEventWriter {
public:
    virtual ~KeyboardEventWriter() = default;
    virtual bool keyDown(int keyCode) = 0;
    virtual bool keyUp(int keyCode) = 0;
    virtual bool releaseAll() = 0;
};

// uinput 虚拟键盘：对外提供按下/释放与全键释放。
class VirtualKeyboard : public KeyboardEventWriter {
public:
    static constexpr uint16_t kVendorId = 0x4A42;   // "JB"
    static constexpr uint16_t kProductId = 0x0001;
    static constexpr uint16_t kVersion = 0x0001;
    static constexpr uint16_t kBusType = 0x06;      // BUS_VIRTUAL
    static constexpr const char* kDeviceName = "JoyBridge Virtual Keyboard";

    bool create(Error* error = nullptr);
    void destroy();
    bool isCreated() const { return created_; }

    bool keyDown(int keyCode) override;
    bool keyUp(int keyCode) override;
    bool releaseAll() override;
    bool isKeyDown(int keyCode) const;

private:
    bool openEventNode();
    void applyRepeat(int delayMs, int periodMs);
    void configureRepeatForKeyDown(int keyCode);
    void configureRepeatAfterKeyUp();
    static bool shouldKernelRepeat(int keyCode);

    UinputDevice device_;
    int eventFd_ = -1;  // 虚拟键盘自身的 event 节点，用于 EVIOCSREP 控制长按重复
    bool created_ = false;
    bool keyState_[768] = {};
};

}  // namespace joybridge
