#pragma once

#include <linux/input-event-codes.h>

#include "common/Error.h"
#include "output/UinputDevice.h"

namespace joybridge {

class MouseEventWriter {
public:
    virtual ~MouseEventWriter() = default;
    virtual bool move(int dx, int dy) = 0;
    virtual bool scroll(int vertical, int horizontal) = 0;
    virtual bool buttonDown(int buttonCode) = 0;
    virtual bool buttonUp(int buttonCode) = 0;
    virtual bool releaseAll() = 0;
};

// uinput 虚拟鼠标：标准相对位移 + 鼠标按键 + 滚轮。
class VirtualMouse : public MouseEventWriter {
public:
    static constexpr uint16_t kVendorId = 0x4A42;
    static constexpr uint16_t kProductId = 0x0002;
    static constexpr uint16_t kVersion = 0x0001;
    static constexpr uint16_t kBusType = 0x06;  // BUS_VIRTUAL
    static constexpr const char* kDeviceName = "JoyBridge Virtual Mouse";

    bool create(Error* error = nullptr);
    void destroy();
    bool isCreated() const { return created_; }

    bool move(int dx, int dy) override;
    bool scroll(int vertical, int horizontal) override;
    bool buttonDown(int buttonCode) override;
    bool buttonUp(int buttonCode) override;
    bool releaseAll() override;
    bool isButtonDown(int buttonCode) const;

private:
    UinputDevice device_;
    bool created_ = false;
    bool buttonState_[8] = {};  // 以 BTN_LEFT(0x110) 起算的偏移索引
};

}  // namespace joybridge
