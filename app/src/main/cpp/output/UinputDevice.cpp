#include "UinputDevice.h"

#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

#include "common/Logger.h"

#ifndef UI_DEV_SETUP
#define UI_DEV_SETUP _IOW(UINPUT_IOCTL_BASE, 3, struct uinput_setup)
#endif

namespace joybridge {

UinputDevice::~UinputDevice() {
    destroy();
}

bool UinputDevice::open(Error* error) {
    close();
    // 只写打开即可完成设备创建与事件写入
    fd_ = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd_ < 0) {
        const int err = errno;
        ErrorCode code = ErrorCode::UINPUT_CREATE_FAILED;
        std::string message = "无法打开 /dev/uinput";
        if (err == ENOENT) {
            code = ErrorCode::UINPUT_NOT_AVAILABLE;
            message = "/dev/uinput 不存在，当前内核可能未启用 CONFIG_INPUT_UINPUT";
        } else if (err == EACCES || err == EPERM) {
            code = ErrorCode::PERMISSION_DENIED;
            message = "访问 /dev/uinput 被拒绝（可能是文件权限或 SELinux 策略限制）";
        } else if (err == ENODEV || err == ENXIO || err == ENOSYS) {
            code = ErrorCode::UINPUT_NOT_AVAILABLE;
            message = "当前内核没有提供可用的 uinput 接口";
        }
        if (error) {
            *error = Error::make(code, "uinput", "open", err, message);
        }
        return false;
    }
    return true;
}

void UinputDevice::close() {
    if (fd_ >= 0) {
        destroy();
        ::close(fd_);
        fd_ = -1;
    }
}

bool UinputDevice::enableEventType(int evType, Error* error) {
    if (fd_ < 0) {
        if (error) {
            *error = Error::make(ErrorCode::UINPUT_CREATE_FAILED, "uinput", "UI_SET_EVBIT", EBADF, "uinput 设备未打开");
        }
        return false;
    }
    if (ioctl(fd_, UI_SET_EVBIT, static_cast<unsigned long>(evType)) != 0) {
        const int err = errno;
        if (error) {
            *error = Error::make(ErrorCode::UINPUT_CREATE_FAILED, "uinput", "UI_SET_EVBIT", err,
                                 "设置事件类型失败 ev=" + std::to_string(evType));
        }
        return false;
    }
    return true;
}

bool UinputDevice::enableKey(int keyCode, Error* error) {
    if (fd_ < 0) {
        return false;
    }
    if (ioctl(fd_, UI_SET_KEYBIT, static_cast<unsigned long>(keyCode)) != 0) {
        const int err = errno;
        if (error) {
            *error = Error::make(ErrorCode::UINPUT_CREATE_FAILED, "uinput", "UI_SET_KEYBIT", err,
                                 "设置按键能力失败 key=" + std::to_string(keyCode));
        }
        return false;
    }
    return true;
}

bool UinputDevice::enableRelAxis(int axis, Error* error) {
    if (fd_ < 0) {
        return false;
    }
    if (ioctl(fd_, UI_SET_RELBIT, static_cast<unsigned long>(axis)) != 0) {
        const int err = errno;
        if (error) {
            *error = Error::make(ErrorCode::UINPUT_CREATE_FAILED, "uinput", "UI_SET_RELBIT", err,
                                 "设置相对轴能力失败 rel=" + std::to_string(axis));
        }
        return false;
    }
    return true;
}

bool UinputDevice::enableAbsAxis(int axis, int minimum, int maximum, int fuzz, int flat, Error* error) {
    if (fd_ < 0) {
        return false;
    }
    if (ioctl(fd_, UI_SET_ABSBIT, static_cast<unsigned long>(axis)) != 0) {
        const int err = errno;
        if (error) {
            *error = Error::make(ErrorCode::UINPUT_CREATE_FAILED, "uinput", "UI_SET_ABSBIT", err,
                                 "设置绝对轴能力失败 abs=" + std::to_string(axis));
        }
        return false;
    }
#ifdef UI_ABS_SETUP
    struct uinput_abs_setup setup {};
    setup.code = static_cast<uint16_t>(axis);
    setup.absinfo.minimum = minimum;
    setup.absinfo.maximum = maximum;
    setup.absinfo.fuzz = fuzz;
    setup.absinfo.flat = flat;
    if (ioctl(fd_, UI_ABS_SETUP, &setup) != 0) {
        const int err = errno;
        if (error) {
            *error = Error::make(ErrorCode::UINPUT_CREATE_FAILED, "uinput", "UI_ABS_SETUP", err,
                                 "设置绝对轴范围失败 abs=" + std::to_string(axis));
        }
        return false;
    }
#endif
    return true;
}

bool UinputDevice::create(const std::string& name,
                          uint16_t vendor,
                          uint16_t product,
                          uint16_t version,
                          uint16_t bustype,
                          Error* error) {
    if (fd_ < 0) {
        if (error) {
            *error = Error::make(ErrorCode::UINPUT_CREATE_FAILED, "uinput", "create", EBADF, "uinput 设备未打开");
        }
        return false;
    }
    name_ = name;

    // 优先现代 UI_DEV_SETUP 流程
    bool setupOk = false;
    int setupErrno = 0;
#ifdef UI_DEV_SETUP
    struct uinput_setup setup {};
    std::strncpy(setup.name, name.c_str(), UINPUT_MAX_NAME_SIZE - 1);
    setup.id.bustype = bustype;
    setup.id.vendor = vendor;
    setup.id.product = product;
    setup.id.version = version;
    setup.ff_effects_max = 0;
    if (ioctl(fd_, UI_DEV_SETUP, &setup) == 0) {
        setupOk = true;
    } else {
        setupErrno = errno;
    }
#endif
    if (!setupOk) {
        // 兼容旧内核：写入 uinput_user_dev 结构
        struct uinput_user_dev legacy {};
        std::strncpy(legacy.name, name.c_str(), UINPUT_MAX_NAME_SIZE - 1);
        legacy.id.bustype = bustype;
        legacy.id.vendor = vendor;
        legacy.id.product = product;
        legacy.id.version = version;
        const ssize_t written = ::write(fd_, &legacy, sizeof(legacy));
        if (written != static_cast<ssize_t>(sizeof(legacy))) {
            const int err = errno != 0 ? errno : EIO;
            if (error) {
                *error = Error::make(ErrorCode::UINPUT_CREATE_FAILED, "uinput", "UI_DEV_SETUP",
                                     err, "UI_DEV_SETUP 与 legacy 初始化均失败（UI_DEV_SETUP errno=" +
                                     std::to_string(setupErrno) + "）");
            }
            return false;
        }
        logDebug("uinput", "内核不支持 UI_DEV_SETUP，已使用 legacy uinput_user_dev 流程");
    }

    if (ioctl(fd_, UI_DEV_CREATE) != 0) {
        const int err = errno;
        if (error) {
            *error = Error::make(ErrorCode::UINPUT_CREATE_FAILED, "uinput", "UI_DEV_CREATE", err,
                                 "创建虚拟输入设备失败: " + name);
        }
        return false;
    }
    created_ = true;
    logInfo("uinput", "已创建虚拟设备: " + name);
    return true;
}

void UinputDevice::destroy() {
    if (fd_ >= 0 && created_) {
        if (ioctl(fd_, UI_DEV_DESTROY) != 0) {
            logWarn("uinput", "UI_DEV_DESTROY 失败: " + name_ + " errno=" + std::to_string(errno));
        }
        created_ = false;
        logInfo("uinput", "已销毁虚拟设备: " + name_);
    }
}

bool UinputDevice::emitEvent(uint16_t type, uint16_t code, int32_t value) {
    if (fd_ < 0 || !created_) {
        return false;
    }
    struct input_event ev {};
    ev.type = type;
    ev.code = code;
    ev.value = value;
    const ssize_t written = ::write(fd_, &ev, sizeof(ev));
    if (written != static_cast<ssize_t>(sizeof(ev))) {
        // EAGAIN 时短暂重试一次，其余错误记录后返回失败
        if (errno == EAGAIN || errno == EINTR) {
            const ssize_t retry = ::write(fd_, &ev, sizeof(ev));
            if (retry == static_cast<ssize_t>(sizeof(ev))) {
                return true;
            }
        }
        logWarn("uinput", "写入事件失败 type=" + std::to_string(type) + " code=" + std::to_string(code) +
                              " errno=" + std::to_string(errno));
        return false;
    }
    return true;
}

bool UinputDevice::emitSynReport() {
    return emitEvent(EV_SYN, SYN_REPORT, 0);
}

}  // namespace joybridge
