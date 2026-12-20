#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "common/Error.h"
#include "device/ControllerGroupScanner.h"
#include "device/DeviceInfo.h"

namespace joybridge {

using DeviceChangeCallback = std::function<void(const std::vector<ControllerGroup>& groups,
                                                const std::vector<std::string>& addedIds,
                                                const std::vector<std::string>& removedIds)>;

class DeviceManager {
public:
    DeviceManager() = default;
    ~DeviceManager();

    // 扫描 /dev/input/event*，返回全部可读设备（含非手柄，用于诊断与审计）。
    static std::vector<DeviceInfo> scanAllDevices();
    // 扫描并归组游戏控制器（委托 ControllerGroupScanner）。
    static std::vector<ControllerGroup> scanControllers();

    // 启动 inotify 热插拔监控线程（带周期兜底扫描）。
    bool startMonitor(DeviceChangeCallback callback, Error* error = nullptr);
    void stopMonitor();
    bool isMonitoring() const { return running_.load(); }

    std::vector<ControllerGroup> currentGroups() const;
    std::vector<DeviceInfo> currentAllDevices() const;

    static const ControllerGroup* findGroup(const std::vector<ControllerGroup>& groups, const std::string& groupId);

private:
    void monitorLoop();
    void refresh(bool notify);

    DeviceChangeCallback callback_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<ControllerGroup> groups_;
    std::vector<DeviceInfo> allDevices_;
};

}  // namespace joybridge
