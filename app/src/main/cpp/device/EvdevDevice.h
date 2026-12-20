#pragma once

#include <linux/input.h>

#include <cstdint>
#include <string>
#include <vector>

#include "common/Error.h"
#include "device/DeviceInfo.h"

namespace joybridge {

// evdev 设备 RAII 封装：负责打开、能力查询、非阻塞读取、EVIOCGRAB 独占与状态重同步。
class EvdevDevice {
public:
    EvdevDevice() = default;
    ~EvdevDevice();
    EvdevDevice(const EvdevDevice&) = delete;
    EvdevDevice& operator=(const EvdevDevice&) = delete;
    EvdevDevice(EvdevDevice&& other) noexcept;
    EvdevDevice& operator=(EvdevDevice&& other) noexcept;

    enum class ReadResult { Events, WouldBlock, Disconnected, Error };

    bool open(const std::string& path, Error* error = nullptr);
    void close();
    bool isOpen() const { return fd_ >= 0; }
    int fd() const { return fd_; }
    const std::string& path() const { return path_; }
    bool isWritable() const { return writable_; }

    bool queryInfo(DeviceInfo& info, Error* error = nullptr);
    static bool probe(const std::string& path, DeviceInfo& info, Error* error = nullptr);

    ReadResult readEvents(std::vector<input_event>& out, Error* error = nullptr);

    bool grab(Error* error = nullptr);
    bool ungrab(Error* error = nullptr);
    bool isGrabbed() const { return grabbed_; }
    // 实际执行 EVIOCGRAB 的 fd（调试/测试用：必须与读取事件使用同一个 evdev client，即同一 fd）
    int lastGrabFd() const { return lastGrabFd_; }

    // SYN_DROPPED 后重新获取设备当前按键与轴状态，防止状态不一致。
    bool getKeyState(std::vector<uint16_t>& pressedKeys, Error* error = nullptr);
    bool getAbsState(uint16_t axis, AbsAxisInfo& out, Error* error = nullptr);

    // 测试/诊断用：通过该 evdev client 写入 input_event（与 sendevent 相同的内核注入路径）。
    bool injectEvent(const input_event& ev);

private:
    int fd_ = -1;
    int lastGrabFd_ = -1;
    bool writable_ = false;
    bool grabbed_ = false;
    std::string path_;
};

}  // namespace joybridge
