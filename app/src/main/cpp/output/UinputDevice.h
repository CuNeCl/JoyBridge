#pragma once

#include <cstdint>
#include <string>

#include "common/Error.h"

namespace joybridge {

// /dev/uinput 的 RAII 封装：优先使用 UI_DEV_SETUP，内核不支持时回退到 legacy uinput_user_dev。
class UinputDevice {
public:
    UinputDevice() = default;
    ~UinputDevice();
    UinputDevice(const UinputDevice&) = delete;
    UinputDevice& operator=(const UinputDevice&) = delete;

    bool open(Error* error = nullptr);
    void close();
    bool isOpen() const { return fd_ >= 0; }
    int fd() const { return fd_; }

    bool enableEventType(int evType, Error* error = nullptr);
    bool enableKey(int keyCode, Error* error = nullptr);
    bool enableRelAxis(int axis, Error* error = nullptr);
    // 注册绝对轴（摇杆/扳机）能力与取值范围（用于测试辅助设备或未来虚拟手柄输出）
    bool enableAbsAxis(int axis, int minimum, int maximum, int fuzz = 0, int flat = 0, Error* error = nullptr);

    // 完成设备注册；成功后内核创建虚拟输入设备。
    bool create(const std::string& name,
                uint16_t vendor,
                uint16_t product,
                uint16_t version,
                uint16_t bustype,
                Error* error = nullptr);
    void destroy();

    bool emitEvent(uint16_t type, uint16_t code, int32_t value);
    bool emitSynReport();

private:
    int fd_ = -1;
    bool created_ = false;
    std::string name_;
};

}  // namespace joybridge
