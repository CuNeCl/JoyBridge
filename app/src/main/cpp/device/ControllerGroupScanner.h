#pragma once

#include <string>
#include <vector>

#include "device/DeviceInfo.h"

namespace joybridge {

// 一个实体控制器可能暴露多个 event 节点，按物理设备关联归组。
struct ControllerGroup {
    std::string groupId;      // 稳定身份标识（不含 eventX 节点号）
    std::string name;
    uint16_t bus = 0;
    uint16_t vendor = 0;
    uint16_t product = 0;
    std::string transport;    // usb / bluetooth / virtual / unknown
    std::string phys;
    std::string uniq;
    std::string sysfsParent;

    // 需要独占（EVIOCGRAB）并读取映射的控制器输入节点（全部为手柄相关节点）
    std::vector<DeviceInfo> nodes;
    // 与目标控制器共享同一物理父设备的全部输入节点（可能包含键盘/媒体等非手柄节点）。
    // 仅用于审计与输入来源捕获，不参与独占，避免误抓复合设备上的键盘/触摸板。
    std::vector<DeviceInfo> relatedNodes;
    std::string primaryPath;
};

// 物理设备关联：优先 sysfs 物理父级，其次 uniq / phys；
// 禁止仅凭名称、VID、PID 判定为同一实体设备（否则两个同型号手柄会被错误合并）。
class PhysicalDeviceMatcher {
public:
    static std::string physicalKey(const DeviceInfo& info);
    static bool samePhysicalDevice(const DeviceInfo& a, const DeviceInfo& b);
};

// 扫描并归组控制器：建立 ControllerGroup（多 event 节点 → 单一物理控制器）。
class ControllerGroupScanner {
public:
    static std::vector<ControllerGroup> scan(const std::vector<DeviceInfo>& devices);
    static const ControllerGroup* find(const std::vector<ControllerGroup>& groups, const std::string& groupId);
};

}  // namespace joybridge
