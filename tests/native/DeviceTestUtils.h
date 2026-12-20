#pragma once

#include <linux/input.h>
#include <unistd.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "device/ControllerGroupScanner.h"
#include "device/DeviceManager.h"
#include "device/EvdevDevice.h"

namespace jbtest {

// uinput 设备节点由内核异步创建，轮询等待 /dev/input/event* 出现。
inline bool waitForEventPath(const std::string& deviceName, std::string& outPath, int timeoutMs = 2500) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        for (const auto& device : joybridge::DeviceManager::scanAllDevices()) {
            if (device.name == deviceName) {
                outPath = device.path;
                return true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
    }
    return false;
}

inline joybridge::ControllerGroup makeGroupFromPaths(const std::string& groupId, const std::vector<std::string>& paths) {
    joybridge::ControllerGroup group;
    group.groupId = groupId;
    group.name = "Test Controller";
    group.transport = "virtual";
    if (!paths.empty()) {
        group.primaryPath = paths.front();
    }
    for (const auto& path : paths) {
        joybridge::DeviceInfo info;
        info.path = path;
        info.name = "Test Node";
        group.nodes.push_back(info);
        group.relatedNodes.push_back(info);
    }
    return group;
}

// 排空当前可读事件
inline void drainDevice(joybridge::EvdevDevice& device) {
    std::vector<input_event> events;
    for (int i = 0; i < 32; ++i) {
        events.clear();
        const auto result = device.readEvents(events, nullptr);
        if (result != joybridge::EvdevDevice::ReadResult::Events) {
            break;
        }
    }
}

// 在 timeoutMs 内等待指定 (type, code, value) 事件；gotAny 表示期间是否读到任何事件
inline bool readUntilEvent(joybridge::EvdevDevice& device, uint16_t type, uint16_t code, int value,
                           int timeoutMs, bool* gotAny = nullptr) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    std::vector<input_event> events;
    while (std::chrono::steady_clock::now() < deadline) {
        events.clear();
        const auto result = device.readEvents(events, nullptr);
        for (const auto& ev : events) {
            if (gotAny) *gotAny = true;
            if (ev.type == type && ev.code == code && ev.value == value) {
                return true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

// 收集 durationMs 内到达的全部事件
inline std::vector<input_event> collectEvents(joybridge::EvdevDevice& device, int durationMs) {
    std::vector<input_event> collected;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(durationMs);
    while (std::chrono::steady_clock::now() < deadline) {
        std::vector<input_event> events;
        const auto result = device.readEvents(events, nullptr);
        if (result == joybridge::EvdevDevice::ReadResult::Events) {
            collected.insert(collected.end(), events.begin(), events.end());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return collected;
}

inline bool containsEvent(const std::vector<input_event>& events, uint16_t type, uint16_t code, int value) {
    for (const auto& ev : events) {
        if (ev.type == type && ev.code == code && ev.value == value) {
            return true;
        }
    }
    return false;
}

}  // namespace jbtest
