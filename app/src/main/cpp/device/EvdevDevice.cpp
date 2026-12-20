#include "EvdevDevice.h"

#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>

#include "common/Logger.h"
#include "device/DeviceClassifier.h"

namespace joybridge {
namespace {

bool testBit(const uint8_t* bits, int index) {
    return (bits[index / 8] >> (index % 8)) & 0x01;
}

}  // namespace

EvdevDevice::~EvdevDevice() {
    close();
}

EvdevDevice::EvdevDevice(EvdevDevice&& other) noexcept
    : fd_(other.fd_), writable_(other.writable_), grabbed_(other.grabbed_), path_(std::move(other.path_)) {
    other.fd_ = -1;
    other.writable_ = false;
    other.grabbed_ = false;
    other.path_.clear();
}

EvdevDevice& EvdevDevice::operator=(EvdevDevice&& other) noexcept {
    if (this != &other) {
        close();
        fd_ = other.fd_;
        writable_ = other.writable_;
        grabbed_ = other.grabbed_;
        path_ = std::move(other.path_);
        other.fd_ = -1;
        other.writable_ = false;
        other.grabbed_ = false;
        other.path_.clear();
    }
    return *this;
}

bool EvdevDevice::open(const std::string& path, Error* error) {
    close();
    path_ = path;
    // 独占需要写权限，优先 O_RDWR；权限不足时退化为只读观察。
    int fd = ::open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        writable_ = true;
    } else {
        const int rwErrno = errno;
        fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            const int err = errno;
            if (error) {
                *error = Error::make(err == EACCES || err == EPERM ? ErrorCode::PERMISSION_DENIED
                                                                    : ErrorCode::DEVICE_OPEN_FAILED,
                                     "evdev", "open", err, "无法打开输入设备 " + path + " (读写错误码 " +
                                     std::to_string(rwErrno) + ", 只读错误码 " + std::to_string(err) + ")");
            }
            return false;
        }
        writable_ = false;
    }
    fd_ = fd;
    return true;
}

void EvdevDevice::close() {
    if (fd_ >= 0) {
        if (grabbed_) {
            // 关闭 fd 时内核会自动释放 EVIOCGRAB，这里先显式取消以便记录。
            ioctl(fd_, EVIOCGRAB, static_cast<unsigned long>(0));
            grabbed_ = false;
        }
        ::close(fd_);
        fd_ = -1;
    }
    writable_ = false;
}

bool EvdevDevice::queryInfo(DeviceInfo& info, Error* error) {
    if (fd_ < 0) {
        if (error) {
            *error = Error::make(ErrorCode::DEVICE_OPEN_FAILED, "evdev", "queryInfo", EBADF, "设备未打开");
        }
        return false;
    }
    info = DeviceInfo{};
    info.path = path_;

    // 解析 sysfs 物理关联路径：/sys/class/input/eventX/device -> .../input/inputN
    const size_t lastSlash = path_.find_last_of('/');
    const std::string eventName = lastSlash == std::string::npos ? path_ : path_.substr(lastSlash + 1);
    const std::string deviceLink = "/sys/class/input/" + eventName + "/device";
    char resolvedPath[PATH_MAX] = {};
    if (realpath(deviceLink.c_str(), resolvedPath) != nullptr) {
        info.sysfsPath = resolvedPath;
        const size_t slash = info.sysfsPath.find_last_of('/');
        if (slash != std::string::npos) {
            const std::string parent = info.sysfsPath.substr(0, slash);
            // 所有虚拟输入设备共享 /sys/devices/virtual/input，不能按该公共父目录归组，改用各自 inputN 路径
            static const std::string kVirtualInputSuffix = "/virtual/input";
            if (parent.size() >= kVirtualInputSuffix.size() &&
                parent.compare(parent.size() - kVirtualInputSuffix.size(), kVirtualInputSuffix.size(), kVirtualInputSuffix) == 0) {
                info.sysfsParent = info.sysfsPath;
            } else {
                info.sysfsParent = parent;
            }
        }
    }

    char buf[256];

    std::memset(buf, 0, sizeof(buf));
    if (ioctl(fd_, EVIOCGNAME(sizeof(buf) - 1), buf) >= 0) {
        info.name = buf;
    }
    std::memset(buf, 0, sizeof(buf));
    if (ioctl(fd_, EVIOCGPHYS(sizeof(buf) - 1), buf) >= 0) {
        info.phys = buf;
    }
    std::memset(buf, 0, sizeof(buf));
    if (ioctl(fd_, EVIOCGUNIQ(sizeof(buf) - 1), buf) >= 0) {
        info.uniq = buf;
    }

    struct input_id id {};
    if (ioctl(fd_, EVIOCGID, &id) == 0) {
        info.bustype = id.bustype;
        info.vendor = id.vendor;
        info.product = id.product;
        info.version = id.version;
    }

    uint8_t evBits[(EV_MAX / 8) + 1] = {};
    if (ioctl(fd_, EVIOCGBIT(0, sizeof(evBits)), evBits) >= 0) {
        for (int ev = 0; ev <= EV_MAX; ++ev) {
            if (testBit(evBits, ev)) {
                info.evTypes.push_back(static_cast<uint16_t>(ev));
            }
        }
    }

    if (info.hasEventType(EV_KEY)) {
        uint8_t keyBits[(KEY_MAX / 8) + 1] = {};
        if (ioctl(fd_, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits) >= 0) {
            for (int key = 1; key <= KEY_MAX; ++key) {
                if (testBit(keyBits, key)) {
                    info.keys.push_back(static_cast<uint16_t>(key));
                }
            }
        }
    }

    if (info.hasEventType(EV_ABS)) {
        uint8_t absBits[(ABS_MAX / 8) + 1] = {};
        if (ioctl(fd_, EVIOCGBIT(EV_ABS, sizeof(absBits)), absBits) >= 0) {
            for (int axis = 0; axis <= ABS_MAX; ++axis) {
                if (!testBit(absBits, axis)) {
                    continue;
                }
                info.absAxes.push_back(static_cast<uint16_t>(axis));
                struct input_absinfo ai {};
                if (ioctl(fd_, EVIOCGABS(axis), &ai) == 0) {
                    AbsAxisInfo axisInfo;
                    axisInfo.supported = true;
                    axisInfo.value = ai.value;
                    axisInfo.minimum = ai.minimum;
                    axisInfo.maximum = ai.maximum;
                    axisInfo.fuzz = ai.fuzz;
                    axisInfo.flat = ai.flat;
                    axisInfo.resolution = ai.resolution;
                    info.absInfo[static_cast<uint16_t>(axis)] = axisInfo;
                }
            }
        }
    }

    if (info.hasEventType(EV_REL)) {
        uint8_t relBits[(REL_MAX / 8) + 1] = {};
        if (ioctl(fd_, EVIOCGBIT(EV_REL, sizeof(relBits)), relBits) >= 0) {
            for (int axis = 0; axis <= REL_MAX; ++axis) {
                if (testBit(relBits, axis)) {
                    info.relAxes.push_back(static_cast<uint16_t>(axis));
                }
            }
        }
    }

    info.isGameController = DeviceClassifier::isGameController(info);
    return true;
}

bool EvdevDevice::probe(const std::string& path, DeviceInfo& info, Error* error) {
    EvdevDevice device;
    if (!device.open(path, error)) {
        return false;
    }
    const bool ok = device.queryInfo(info, error);
    device.close();
    return ok;
}

EvdevDevice::ReadResult EvdevDevice::readEvents(std::vector<input_event>& out, Error* error) {
    if (fd_ < 0) {
        return ReadResult::Disconnected;
    }
    input_event buffer[64];
    for (;;) {
        const ssize_t n = ::read(fd_, buffer, sizeof(buffer));
        if (n > 0) {
            const size_t count = static_cast<size_t>(n) / sizeof(input_event);
            for (size_t i = 0; i < count; ++i) {
                out.push_back(buffer[i]);
            }
            if (n < static_cast<ssize_t>(sizeof(buffer))) {
                return ReadResult::Events;
            }
            // 数据很多时继续读取，避免积压。
            continue;
        }
        if (n == 0) {
            return ReadResult::Disconnected;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return out.empty() ? ReadResult::WouldBlock : ReadResult::Events;
        }
        if (errno == ENODEV) {
            return ReadResult::Disconnected;
        }
        if (error) {
            *error = Error::make(ErrorCode::DEVICE_READ_FAILED, "evdev", "read", errno,
                                 "读取输入设备失败 " + path_);
        }
        return ReadResult::Error;
    }
}

bool EvdevDevice::grab(Error* error) {
    if (fd_ < 0) {
        if (error) {
            *error = Error::make(ErrorCode::DEVICE_GRAB_FAILED, "evdev", "grab", EBADF, "设备未打开");
        }
        return false;
    }
    if (grabbed_) {
        return true;
    }
    if (ioctl(fd_, EVIOCGRAB, static_cast<unsigned long>(1)) != 0) {
        const int err = errno;
        if (error) {
            *error = Error::make(err == EACCES || err == EPERM ? ErrorCode::PERMISSION_DENIED : ErrorCode::DEVICE_GRAB_FAILED,
                                 "evdev", "grab", err, "EVIOCGRAB 独占失败 " + path_);
        }
        return false;
    }
    grabbed_ = true;
    lastGrabFd_ = fd_;
    return true;
}

bool EvdevDevice::ungrab(Error* error) {
    if (fd_ < 0 || !grabbed_) {
        return true;
    }
    if (ioctl(fd_, EVIOCGRAB, static_cast<unsigned long>(0)) != 0) {
        const int err = errno;
        if (error) {
            *error = Error::make(ErrorCode::DEVICE_GRAB_FAILED, "evdev", "ungrab", err, "取消独占失败 " + path_);
        }
        return false;
    }
    grabbed_ = false;
    lastGrabFd_ = -1;
    return true;
}

bool EvdevDevice::getKeyState(std::vector<uint16_t>& pressedKeys, Error* error) {
    pressedKeys.clear();
    if (fd_ < 0) {
        return false;
    }
    uint8_t keyBits[(KEY_MAX / 8) + 1] = {};
    // EVIOCGKEY 成功时返回读取的字节数（>0），失败返回负数
    if (ioctl(fd_, EVIOCGKEY(sizeof(keyBits)), keyBits) < 0) {
        if (error) {
            *error = Error::make(ErrorCode::DEVICE_READ_FAILED, "evdev", "EVIOCGKEY", errno, "读取按键状态失败");
        }
        return false;
    }
    for (int key = 1; key <= KEY_MAX; ++key) {
        if (testBit(keyBits, key)) {
            pressedKeys.push_back(static_cast<uint16_t>(key));
        }
    }
    return true;
}

bool EvdevDevice::injectEvent(const input_event& ev) {
    if (fd_ < 0) {
        return false;
    }
    const ssize_t written = ::write(fd_, &ev, sizeof(ev));
    return written == static_cast<ssize_t>(sizeof(ev));
}

bool EvdevDevice::getAbsState(uint16_t axis, AbsAxisInfo& out, Error* error) {
    if (fd_ < 0) {
        return false;
    }
    struct input_absinfo ai {};
    if (ioctl(fd_, EVIOCGABS(axis), &ai) != 0) {
        if (error) {
            *error = Error::make(ErrorCode::DEVICE_READ_FAILED, "evdev", "EVIOCGABS", errno, "读取轴状态失败");
        }
        return false;
    }
    out.supported = true;
    out.value = ai.value;
    out.minimum = ai.minimum;
    out.maximum = ai.maximum;
    out.fuzz = ai.fuzz;
    out.flat = ai.flat;
    out.resolution = ai.resolution;
    return true;
}

}  // namespace joybridge
