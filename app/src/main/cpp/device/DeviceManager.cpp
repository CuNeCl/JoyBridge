#include "DeviceManager.h"

#include <dirent.h>
#include <poll.h>
#include <sys/inotify.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <map>
#include <set>
#include <vector>

#include "common/Logger.h"
#include "device/EvdevDevice.h"

namespace joybridge {
namespace {

std::vector<std::string> nodePaths(const std::vector<DeviceInfo>& nodes) {
    std::vector<std::string> paths;
    paths.reserve(nodes.size());
    for (const auto& node : nodes) {
        paths.push_back(node.path);
    }
    std::sort(paths.begin(), paths.end());
    return paths;
}

bool sameGroupTopology(const ControllerGroup& a, const ControllerGroup& b) {
    return a.groupId == b.groupId && nodePaths(a.nodes) == nodePaths(b.nodes) &&
           nodePaths(a.relatedNodes) == nodePaths(b.relatedNodes);
}

}  // namespace

DeviceManager::~DeviceManager() {
    stopMonitor();
}

std::vector<DeviceInfo> DeviceManager::scanAllDevices() {
    std::vector<DeviceInfo> devices;
    DIR* dir = opendir("/dev/input");
    if (!dir) {
        return devices;
    }
    std::vector<std::string> paths;
    while (struct dirent* entry = readdir(dir)) {
        const std::string name = entry->d_name;
        if (name.rfind("event", 0) == 0) {
            paths.push_back("/dev/input/" + name);
        }
    }
    closedir(dir);
    std::sort(paths.begin(), paths.end());

    for (const auto& path : paths) {
        DeviceInfo info;
        Error error;
        if (!EvdevDevice::probe(path, info, &error)) {
            logDebug("DeviceManager", "跳过不可读设备 " + path + ": " + error.toString());
            continue;
        }
        devices.push_back(std::move(info));
    }
    return devices;
}

std::vector<ControllerGroup> DeviceManager::scanControllers() {
    return ControllerGroupScanner::scan(scanAllDevices());
}

bool DeviceManager::startMonitor(DeviceChangeCallback callback, Error* error) {
    (void)error;
    if (running_.load()) {
        return true;
    }
    callback_ = std::move(callback);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        allDevices_ = scanAllDevices();
        groups_ = ControllerGroupScanner::scan(allDevices_);
    }
    running_.store(true);
    thread_ = std::thread([this]() { monitorLoop(); });
    return true;
}

void DeviceManager::stopMonitor() {
    if (!running_.exchange(false)) {
        return;
    }
    cv_.notify_all();
    if (thread_.joinable()) {
        thread_.join();
    }
}

void DeviceManager::monitorLoop() {
    const int inotifyFd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (inotifyFd >= 0) {
        inotify_add_watch(inotifyFd, "/dev/input",
                          IN_CREATE | IN_DELETE | IN_ATTRIB | IN_MOVED_TO | IN_MOVED_FROM);
    }
    auto lastFullScan = std::chrono::steady_clock::now();
    while (running_.load()) {
        bool dirty = false;
        if (inotifyFd >= 0) {
            struct pollfd pfd {};
            pfd.fd = inotifyFd;
            pfd.events = POLLIN;
            const int ret = poll(&pfd, 1, 250);
            if (ret > 0 && (pfd.revents & POLLIN)) {
                char buffer[4096];
                while (read(inotifyFd, buffer, sizeof(buffer)) > 0) {
                    // 排空事件即可
                }
                dirty = true;
            }
        } else {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait_for(lock, std::chrono::milliseconds(250));
        }
        if (!running_.load()) {
            break;
        }
        const auto now = std::chrono::steady_clock::now();
        const bool periodic = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastFullScan).count() >= 2000;
        if (dirty || periodic) {
            // 热插拔事件到达后稍等内核完成节点初始化，再统一刷新。
            if (dirty) {
                std::this_thread::sleep_for(std::chrono::milliseconds(60));
            }
            lastFullScan = std::chrono::steady_clock::now();
            refresh(true);
        }
    }
    if (inotifyFd >= 0) {
        close(inotifyFd);
    }
}

void DeviceManager::refresh(bool notify) {
    std::vector<DeviceInfo> devices = scanAllDevices();
    std::vector<ControllerGroup> groups = ControllerGroupScanner::scan(devices);

    std::vector<std::string> added;
    std::vector<std::string> removed;
    std::vector<ControllerGroup> snapshot;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::map<std::string, const ControllerGroup*> oldById;
        for (const auto& group : groups_) {
            oldById[group.groupId] = &group;
        }
        std::map<std::string, const ControllerGroup*> newById;
        for (const auto& group : groups) {
            newById[group.groupId] = &group;
            if (oldById.find(group.groupId) == oldById.end()) {
                added.push_back(group.groupId);
            }
        }
        for (const auto& entry : oldById) {
            if (newById.find(entry.first) == newById.end()) {
                removed.push_back(entry.first);
            }
        }
        // 节点集合变化（新增/移除节点、event 节点号变化）同样需要通知上层重新建立独占
        bool changed = !added.empty() || !removed.empty();
        if (!changed && groups_.size() == groups.size()) {
            for (const auto& oldGroup : groups_) {
                auto it = newById.find(oldGroup.groupId);
                if (it == newById.end() || !sameGroupTopology(oldGroup, *it->second)) {
                    changed = true;
                    break;
                }
            }
        }
        allDevices_ = std::move(devices);
        groups_ = groups;
        snapshot = groups_;
        if (!notify || !changed) {
            return;
        }
    }
    if (callback_) {
        callback_(snapshot, added, removed);
    }
}

std::vector<ControllerGroup> DeviceManager::currentGroups() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return groups_;
}

std::vector<DeviceInfo> DeviceManager::currentAllDevices() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return allDevices_;
}

const ControllerGroup* DeviceManager::findGroup(const std::vector<ControllerGroup>& groups, const std::string& groupId) {
    return ControllerGroupScanner::find(groups, groupId);
}

}  // namespace joybridge
