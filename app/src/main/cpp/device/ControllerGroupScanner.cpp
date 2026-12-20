#include "ControllerGroupScanner.h"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <iomanip>
#include <map>
#include <numeric>
#include <sstream>

#include "device/DeviceClassifier.h"

namespace joybridge {
namespace {

uint64_t fnv1a(const std::string& text) {
    uint64_t hash = 1469598103934665603ULL;
    for (unsigned char c : text) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::string hashHex(uint64_t value) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0') << std::setw(16) << value;
    return oss.str();
}

int nodeScore(const DeviceInfo& info) {
    int score = 0;
    if (info.hasAbs(ABS_X) && info.hasAbs(ABS_Y)) score += 20;
    if (info.hasAbs(ABS_RX) && info.hasAbs(ABS_RY)) score += 10;
    if (info.hasAbs(ABS_HAT0X) || info.hasAbs(ABS_HAT0Y)) score += 8;
    if (info.hasAbs(ABS_Z) || info.hasAbs(ABS_RZ)) score += 5;
    score += DeviceClassifier::gamepadButtonCount(info);
    return score;
}

struct UnionFind {
    std::vector<int> parent;
    explicit UnionFind(size_t count) : parent(count) {
        std::iota(parent.begin(), parent.end(), 0);
    }
    int find(int x) {
        while (parent[static_cast<size_t>(x)] != x) {
            parent[static_cast<size_t>(x)] = parent[static_cast<size_t>(parent[static_cast<size_t>(x)])];
            x = parent[static_cast<size_t>(x)];
        }
        return x;
    }
    void unite(int a, int b) {
        a = find(a);
        b = find(b);
        if (a != b) parent[static_cast<size_t>(a)] = b;
    }
};

std::string normalizePhys(const std::string& phys) {
    // 同一 USB 复合设备的多个 HID 接口 phys 形如 "usb-xxx/input0"、"usb-xxx/input1"，
    // 无 sysfs 信息时按基础物理路径归组。
    const size_t slash = phys.find_last_of('/');
    if (slash != std::string::npos && phys.compare(slash + 1, 5, "input") == 0 && slash + 6 <= phys.size()) {
        bool digits = slash + 6 < phys.size();
        for (size_t i = slash + 6; i < phys.size() && digits; ++i) {
            if (phys[i] < '0' || phys[i] > '9') digits = false;
        }
        if (digits) {
            return phys.substr(0, slash);
        }
    }
    return phys;
}

}  // namespace

std::string PhysicalDeviceMatcher::physicalKey(const DeviceInfo& info) {
    if (!info.sysfsParent.empty()) {
        return "sysfs:" + info.sysfsParent;
    }
    if (!info.uniq.empty()) {
        return "uniq:" + info.uniq;
    }
    if (!info.phys.empty()) {
        return "phys:" + normalizePhys(info.phys);
    }
    // 无任何物理关联信息时只能视为独立设备，绝不按名称/VID/PID 合并
    return "node:" + info.path;
}

bool PhysicalDeviceMatcher::samePhysicalDevice(const DeviceInfo& a, const DeviceInfo& b) {
    return physicalKey(a) == physicalKey(b);
}

std::vector<ControllerGroup> ControllerGroupScanner::scan(const std::vector<DeviceInfo>& devices) {
    if (devices.empty()) {
        return {};
    }
    // 使用并查集合并共享任意物理标识（sysfsParent / uniq / phys）的节点，
    // 解决同一控制器部分节点缺少 sysfs 信息时的关联问题。
    UnionFind uf(devices.size());
    std::map<std::string, int> sysfsFirst;
    std::map<std::string, int> uniqFirst;
    std::map<std::string, int> physFirst;
    for (size_t i = 0; i < devices.size(); ++i) {
        const DeviceInfo& info = devices[i];
        const int index = static_cast<int>(i);
        if (!info.sysfsParent.empty()) {
            auto [it, inserted] = sysfsFirst.emplace("s:" + info.sysfsParent, index);
            if (!inserted) uf.unite(index, it->second);
        }
        if (!info.uniq.empty()) {
            auto [it, inserted] = uniqFirst.emplace("u:" + info.uniq, index);
            if (!inserted) uf.unite(index, it->second);
        }
        if (!info.phys.empty()) {
            auto [it, inserted] = physFirst.emplace("p:" + normalizePhys(info.phys), index);
            if (!inserted) uf.unite(index, it->second);
        }
    }

    std::map<int, std::vector<const DeviceInfo*>> buckets;
    for (size_t i = 0; i < devices.size(); ++i) {
        buckets[uf.find(static_cast<int>(i))].push_back(&devices[i]);
    }

    std::vector<ControllerGroup> groups;
    for (auto& [root, members] : buckets) {
        (void)root;
        std::vector<const DeviceInfo*> inputNodes;
        for (const DeviceInfo* info : members) {
            if (DeviceClassifier::isGamepadInputNode(*info)) {
                inputNodes.push_back(info);
            }
        }
        if (inputNodes.empty()) {
            continue;  // 该物理设备不包含手柄输入节点（键盘/鼠标/触摸屏等）
        }
        const DeviceInfo* primary = inputNodes.front();
        for (const DeviceInfo* candidate : inputNodes) {
            if (nodeScore(*candidate) > nodeScore(*primary)) {
                primary = candidate;
            }
        }
        ControllerGroup group;
        group.name = primary->name;
        group.bus = primary->bustype;
        group.vendor = primary->vendor;
        group.product = primary->product;
        group.transport = primary->transport();
        group.phys = primary->phys;
        group.uniq = primary->uniq;
        group.sysfsParent = primary->sysfsParent;
        group.primaryPath = primary->path;

        // 身份锚点：优先 uniq（蓝牙 MAC 等），其次 phys（USB 端口路径），其次 sysfs 物理父级；
        // 不含 eventX 节点号，重连后节点号变化仍保持稳定；同型号两个手柄因锚点不同不会合并。
        std::string anchor = !primary->uniq.empty() ? primary->uniq
                             : (!primary->phys.empty() ? primary->phys
                                                       : (!primary->sysfsParent.empty() ? primary->sysfsParent : primary->path));
        std::ostringstream identity;
        identity << primary->bustype << ":" << primary->vendor << ":" << primary->product << ":" << primary->name << ":"
                 << anchor << ":" << primary->capabilityFingerprint();
        group.groupId = "ctrl-" + hashHex(fnv1a(identity.str()));

        for (const DeviceInfo* node : inputNodes) {
            group.nodes.push_back(*node);
        }
        for (const DeviceInfo* member : members) {
            group.relatedNodes.push_back(*member);
        }
        std::sort(group.nodes.begin(), group.nodes.end(),
                  [](const DeviceInfo& a, const DeviceInfo& b) { return a.path < b.path; });
        std::sort(group.relatedNodes.begin(), group.relatedNodes.end(),
                  [](const DeviceInfo& a, const DeviceInfo& b) { return a.path < b.path; });
        groups.push_back(std::move(group));
    }
    std::sort(groups.begin(), groups.end(),
              [](const ControllerGroup& a, const ControllerGroup& b) { return a.groupId < b.groupId; });
    return groups;
}

const ControllerGroup* ControllerGroupScanner::find(const std::vector<ControllerGroup>& groups, const std::string& groupId) {
    for (const auto& group : groups) {
        if (group.groupId == groupId) {
            return &group;
        }
    }
    return nullptr;
}

}  // namespace joybridge
