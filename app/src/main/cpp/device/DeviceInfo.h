#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace joybridge {

struct AbsAxisInfo {
    bool supported = false;
    int value = 0;
    int minimum = 0;
    int maximum = 0;
    int fuzz = 0;
    int flat = 0;
    int resolution = 0;
};

struct DeviceInfo {
    std::string path;
    std::string name;
    std::string phys;
    std::string uniq;
    // sysfs 物理关联信息：
    // sysfsPath   = realpath(/sys/class/input/eventX/device)，例如 .../input/input5
    // sysfsParent = 物理设备父级目录（HID 设备实例 / USB 接口 / uhid 实例），同一实体控制器的多个 event 节点共享
    std::string sysfsPath;
    std::string sysfsParent;
    uint16_t bustype = 0;
    uint16_t vendor = 0;
    uint16_t product = 0;
    uint16_t version = 0;

    std::vector<uint16_t> evTypes;
    std::vector<uint16_t> keys;
    std::vector<uint16_t> relAxes;
    std::vector<uint16_t> absAxes;
    std::map<uint16_t, AbsAxisInfo> absInfo;

    bool isGameController = false;

    bool hasEventType(uint16_t type) const;
    bool hasKey(uint16_t code) const;
    bool hasAbs(uint16_t code) const;
    bool hasRel(uint16_t code) const;

    // 能力指纹：对事件类型/按键/轴集合做 FNV-1a 哈希，用于设备身份与虚拟设备识别。
    std::string capabilityFingerprint() const;
    // 设备身份标识（不依赖 /dev/input/eventX 节点号）。
    std::string identityKey() const;
    // usb / bluetooth / virtual / unknown
    std::string transport() const;
    bool isVirtual() const;
};

}  // namespace joybridge
