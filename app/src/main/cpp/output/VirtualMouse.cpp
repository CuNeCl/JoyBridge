#include "VirtualMouse.h"

#include "common/Logger.h"

namespace joybridge {
namespace {

constexpr int kMouseButtonBase = BTN_LEFT;  // 0x110
constexpr int kMouseButtonCount = 8;

bool isSupportedMouseButton(int code) {
    return code >= kMouseButtonBase && code < kMouseButtonBase + kMouseButtonCount;
}

}  // namespace

bool VirtualMouse::create(Error* error) {
    if (created_) {
        return true;
    }
    if (!device_.open(error)) {
        return false;
    }
    if (!device_.enableEventType(EV_KEY, error) || !device_.enableEventType(EV_REL, error)) {
        device_.close();
        return false;
    }
    const int buttons[] = {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_BACK, BTN_FORWARD, BTN_SIDE, BTN_EXTRA};
    for (int button : buttons) {
        if (!device_.enableKey(button, error)) {
            device_.close();
            return false;
        }
    }
    // 只声明经典滚轮轴 REL_WHEEL/REL_HWHEEL，不声明 REL_WHEEL_HI_RES/REL_HWHEEL_HI_RES：
    // Android 16 的 InputReader 在设备声明了 HI_RES 能力时会忽略经典 REL_WHEEL 事件（只处理 HI_RES），
    // 而本实现发送的是经典滚轮值（1 格 = 1）。仅声明经典轴可在 Android 12~16 上统一生效。
    const int relAxes[] = {REL_X, REL_Y, REL_WHEEL, REL_HWHEEL};
    for (int axis : relAxes) {
        if (!device_.enableRelAxis(axis, error)) {
            device_.close();
            return false;
        }
    }
    if (!device_.create(kDeviceName, kVendorId, kProductId, kVersion, kBusType, error)) {
        device_.close();
        return false;
    }
    created_ = true;
    for (bool& state : buttonState_) {
        state = false;
    }
    return true;
}

void VirtualMouse::destroy() {
    if (!created_) {
        return;
    }
    releaseAll();
    device_.destroy();
    device_.close();
    created_ = false;
}

bool VirtualMouse::move(int dx, int dy) {
    if (!created_) {
        return false;
    }
    if (dx == 0 && dy == 0) {
        return true;
    }
    bool ok = true;
    if (dx != 0) {
        ok = device_.emitEvent(EV_REL, REL_X, dx) && ok;
    }
    if (dy != 0) {
        ok = device_.emitEvent(EV_REL, REL_Y, dy) && ok;
    }
    device_.emitSynReport();
    return ok;
}

bool VirtualMouse::scroll(int vertical, int horizontal) {
    if (!created_) {
        return false;
    }
    if (vertical == 0 && horizontal == 0) {
        return true;
    }
    bool ok = true;
    if (vertical != 0) {
        ok = device_.emitEvent(EV_REL, REL_WHEEL, vertical) && ok;
    }
    if (horizontal != 0) {
        ok = device_.emitEvent(EV_REL, REL_HWHEEL, horizontal) && ok;
    }
    device_.emitSynReport();
    return ok;
}

bool VirtualMouse::buttonDown(int buttonCode) {
    if (!created_ || !isSupportedMouseButton(buttonCode)) {
        return false;
    }
    const int index = buttonCode - kMouseButtonBase;
    if (buttonState_[index]) {
        return true;
    }
    buttonState_[index] = true;
    const bool ok = device_.emitEvent(EV_KEY, static_cast<uint16_t>(buttonCode), 1);
    device_.emitSynReport();
    return ok;
}

bool VirtualMouse::buttonUp(int buttonCode) {
    if (!created_ || !isSupportedMouseButton(buttonCode)) {
        return false;
    }
    const int index = buttonCode - kMouseButtonBase;
    if (!buttonState_[index]) {
        return true;
    }
    buttonState_[index] = false;
    const bool ok = device_.emitEvent(EV_KEY, static_cast<uint16_t>(buttonCode), 0);
    device_.emitSynReport();
    return ok;
}

bool VirtualMouse::releaseAll() {
    if (!created_) {
        return true;
    }
    bool ok = true;
    for (int i = 0; i < kMouseButtonCount; ++i) {
        if (buttonState_[i]) {
            buttonState_[i] = false;
            ok = device_.emitEvent(EV_KEY, static_cast<uint16_t>(kMouseButtonBase + i), 0) && ok;
        }
    }
    device_.emitSynReport();
    return ok;
}

bool VirtualMouse::isButtonDown(int buttonCode) const {
    if (!isSupportedMouseButton(buttonCode)) {
        return false;
    }
    return buttonState_[buttonCode - kMouseButtonBase];
}

}  // namespace joybridge
