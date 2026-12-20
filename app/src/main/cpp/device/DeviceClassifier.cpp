#include "DeviceClassifier.h"

#include <linux/input-event-codes.h>

#include <cctype>

#include "common/InputCodes.h"

namespace joybridge {
namespace {

bool containsIgnoreCase(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    std::string h = haystack;
    std::string n = needle;
    for (auto& c : h) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (auto& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return h.find(n) != std::string::npos;
}

}  // namespace

bool DeviceClassifier::isJoyBridgeVirtual(const DeviceInfo& info) {
    // 虚拟设备具有固定名称与 BUS_VIRTUAL + 固定 Vendor ID。
    if (containsIgnoreCase(info.name, "JoyBridge Virtual")) {
        return true;
    }
    if (info.vendor == 0x4A42 && info.bustype == 0x06) {
        return true;
    }
    return false;
}

int DeviceClassifier::gamepadButtonCount(const DeviceInfo& info) {
    int count = 0;
    for (uint16_t key : info.keys) {
        if (!canonicalButtonName(key).empty()) {
            ++count;
        }
    }
    return count;
}

bool DeviceClassifier::isGameController(const DeviceInfo& info) {
    if (isJoyBridgeVirtual(info)) {
        return false;
    }
    if (!info.hasEventType(EV_KEY) || !info.hasEventType(EV_ABS)) {
        return false;
    }
    // 触摸屏：具备 BTN_TOUCH 与多点触控坐标轴，不是手柄。
    if (info.hasKey(BTN_TOUCH) && info.hasAbs(ABS_MT_POSITION_X)) {
        return false;
    }
    // 纯键盘/鼠标：没有 ABS 轴或只有 REL 轴与鼠标键。
    if (info.hasRel(REL_X) && info.hasRel(REL_Y) && info.hasKey(BTN_MOUSE) && !info.hasKey(BTN_GAMEPAD)) {
        return false;
    }

    const int gamepadButtons = gamepadButtonCount(info);
    // 手写笔/数位板（BTN_TOOL_PEN / BTN_STYLUS / BTN_STYLUS2）与单点触摸屏（BTN_TOUCH + ABS_X/Y）
    // 在没有手柄按键时不是手柄；真实平板上电容笔设备常带 ABS_X/Y，不能误判为控制器。
    const bool hasStylusKey = info.hasKey(BTN_TOOL_PEN) || info.hasKey(BTN_STYLUS) || info.hasKey(BTN_STYLUS2);
    if (hasStylusKey && gamepadButtons == 0) {
        return false;
    }
    if (info.hasKey(BTN_TOUCH) && gamepadButtons == 0 &&
        (info.hasAbs(ABS_MT_POSITION_X) || (info.hasAbs(ABS_X) && info.hasAbs(ABS_Y)))) {
        return false;
    }
    const bool hasStick = (info.hasAbs(ABS_X) && info.hasAbs(ABS_Y)) || (info.hasAbs(ABS_RX) && info.hasAbs(ABS_RY));
    const bool hasHat = info.hasAbs(ABS_HAT0X) || info.hasAbs(ABS_HAT0Y);
    const bool hasTrigger = info.hasAbs(ABS_Z) || info.hasAbs(ABS_RZ) || info.hasAbs(ABS_GAS) || info.hasAbs(ABS_BRAKE);

    // 至少具备两个手柄特征按键，并且拥有摇杆/十字键/足够按钮。
    if (gamepadButtons >= 2 && (hasStick || hasHat || gamepadButtons >= 4)) {
        return true;
    }
    // 无标准按键名但具备完整双摇杆+扳机轴（特殊控制器）。
    if (hasStick && hasTrigger && info.hasAbs(ABS_X) && info.hasAbs(ABS_Y)) {
        return true;
    }
    return false;
}

bool DeviceClassifier::isGamepadInputNode(const DeviceInfo& info) {
    if (isJoyBridgeVirtual(info)) {
        return false;
    }
    // 触摸屏/触摸板排除
    if (info.hasKey(BTN_TOUCH) && info.hasAbs(ABS_MT_POSITION_X)) {
        return false;
    }
    if (isGameController(info)) {
        return true;
    }
    // 控制器子节点：可能只暴露手柄按钮，或只暴露摇杆/扳机/十字键轴
    bool hasGamepadButton = false;
    for (uint16_t key : info.keys) {
        if (!canonicalButtonName(key).empty()) {
            hasGamepadButton = true;
            break;
        }
    }
    // 手写笔/数位板/单点触摸屏没有手柄按键时一律排除（平板自带电容笔设备通常带 ABS_X/Y）
    const bool hasStylusKey = info.hasKey(BTN_TOOL_PEN) || info.hasKey(BTN_STYLUS) || info.hasKey(BTN_STYLUS2);
    if (hasStylusKey && !hasGamepadButton) {
        return false;
    }
    if (info.hasKey(BTN_TOUCH) && !hasGamepadButton &&
        (info.hasAbs(ABS_MT_POSITION_X) || (info.hasAbs(ABS_X) && info.hasAbs(ABS_Y)))) {
        return false;
    }
    const bool hasStickAxis = info.hasAbs(ABS_X) || info.hasAbs(ABS_Y) || info.hasAbs(ABS_RX) || info.hasAbs(ABS_RY);
    const bool hasTriggerAxis = info.hasAbs(ABS_Z) || info.hasAbs(ABS_RZ) || info.hasAbs(ABS_GAS) || info.hasAbs(ABS_BRAKE);
    const bool hasHat = info.hasAbs(ABS_HAT0X) || info.hasAbs(ABS_HAT0Y);
    if (hasGamepadButton) {
        return true;
    }
    // 绝对/相对鼠标、触摸板等指针设备可能暴露 ABS_X/ABS_Y，但没有手柄按钮，不应视为手柄输入节点
    if (info.hasKey(BTN_MOUSE) || info.hasKey(BTN_TOUCH)) {
        return false;
    }
    // 只有扳机轴（如指纹手势设备 uinput-fpc：方向键 + ABS_Z）而没有摇杆/十字键/手柄按钮，
    // 不视为手柄输入节点；真实手柄的扳机节点通常会与摇杆/按键主节点同组或自身带摇杆轴。
    if ((hasStickAxis || hasHat) && info.hasEventType(EV_ABS)) {
        // 无手柄按钮的纯触摸板/数位板（带 BTN_TOOL_FINGER 或多点触控轴）不视为手柄输入节点
        if (info.hasAbs(ABS_MT_POSITION_X) || info.hasKey(BTN_TOOL_FINGER)) {
            return false;
        }
        return true;
    }
    (void)hasTriggerAxis;
    return false;
}

}  // namespace joybridge
