#pragma once

#include <string>

#include "DeviceInfo.h"

namespace joybridge {

class DeviceClassifier {
public:
    // JoyBridge 自己创建的虚拟键盘/鼠标不得被识别为实体手柄。
    static bool isJoyBridgeVirtual(const DeviceInfo& info);

    // 综合 EV_KEY / EV_ABS 能力识别游戏控制器，不依赖设备名称。
    static bool isGameController(const DeviceInfo& info);

    // 是否为手柄相关的输入节点（用于决定哪些同物理设备的 event 节点需要被 EVIOCGRAB 独占）。
    // 覆盖：完整手柄节点、仅暴露摇杆/扳机/十字键轴的子节点、仅暴露手柄按钮的子节点；
    // 排除触摸屏、纯键盘、纯鼠标/触摸板与 JoyBridge 虚拟设备。
    static bool isGamepadInputNode(const DeviceInfo& info);

    // 统计符合手柄特征的按键数量。
    static int gamepadButtonCount(const DeviceInfo& info);
};

}  // namespace joybridge
