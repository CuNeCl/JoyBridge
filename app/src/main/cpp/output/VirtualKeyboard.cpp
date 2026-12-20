#include "VirtualKeyboard.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/input-event-codes.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "common/Logger.h"

namespace joybridge {
namespace {

// 找到 uinput 虚拟键盘对应的 /dev/input/eventX 节点并保持打开，用于 EVIOCSREP 动态控制长按重复。
// 说明：uinput 设备 EV_REP 默认重复参数为 0，内核不会自动产生重复事件；
// 且并非所有按键都适合内核重复——音量/方向/退格等需要长按连发，
// 而 POWER/HOME/BACK/MENU/SEARCH 等安卓系统按键必须保持单次按下（由 Android 原生识别长按），
// 否则内核重复事件会被 Android 视为多次按键（例如电源键重复会误触发相机手势）。
// 查找方式：直接扫描 /dev/input 并用 EVIOCGNAME 匹配设备名，不依赖 sysfs（部分 Root 方案或
// SELinux 策略会限制 /sys 读取）；节点未就绪或暂时无法打开时重试，避免静默退化为不可用。
int findEventNodeFd(const std::string& deviceName) {
    int lastErrno = 0;
    int openFailures = 0;
    for (int attempt = 0; attempt < 200; ++attempt) {
        DIR* dir = opendir("/dev/input");
        if (dir == nullptr) {
            lastErrno = errno;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        std::vector<std::string> candidates;
        while (struct dirent* entry = readdir(dir)) {
            const std::string name = entry->d_name;
            if (name.rfind("event", 0) == 0) {
                candidates.push_back("/dev/input/" + name);
            }
        }
        closedir(dir);
        std::sort(candidates.begin(), candidates.end());
        for (const auto& path : candidates) {
            int fd = ::open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
            const char* mode = "rw";
            if (fd < 0) {
                lastErrno = errno;
                fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
                mode = "ro";
                if (fd < 0) {
                    lastErrno = errno;
                    ++openFailures;
                    continue;
                }
            }
            char nameBuf[256] = {};
            if (ioctl(fd, EVIOCGNAME(sizeof(nameBuf) - 1), nameBuf) < 0) {
                lastErrno = errno;
                ::close(fd);
                continue;
            }
            if (deviceName == nameBuf) {
                logInfo("uinput", "已绑定虚拟键盘事件节点（用于长按重复控制）: " + path + " (" + mode + ")");
                return fd;
            }
            ::close(fd);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    logWarn("uinput", "未在预期时间内找到或打开虚拟键盘 event 节点（errno=" + std::to_string(lastErrno) +
                          "，打开失败次数=" + std::to_string(openFailures) + "），长按重复将不可用");
    return -1;
}

}  // namespace

bool VirtualKeyboard::create(Error* error) {
    if (created_) {
        return true;
    }
    if (!device_.open(error)) {
        return false;
    }
    if (!device_.enableEventType(EV_KEY, error)) {
        device_.close();
        return false;
    }
    // 启用 EV_REP：按住音量/方向等按键时由内核产生重复事件（value=2），
    // 使 Android 原生长按行为（如音量连续调节）与实体键盘一致。
    device_.enableEventType(EV_REP, nullptr);
    // 仅注册键盘按键能力：经典 KEY_*（0x01–0xFF，包含返回/菜单/主页/音量/电源/搜索等安卓原生键）
    // 以及 Android Generic.kl 使用的两个高位键 KEY_APPSELECT(最近任务) / KEY_VOICECOMMAND(语音助手)。
    // 不注册 BTN_MOUSE / BTN_GAMEPAD / BTN_JOYSTICK 等按键，避免虚拟键盘被 Android 同时识别为
    // 手柄/鼠标设备（否则其按键事件会带 SOURCE_GAMEPAD，干扰系统输入分类与测试探针）。
    for (int key = 1; key <= KEY_MAX; ++key) {
        const bool isKeyboardKey = key < 0x100 || key == KEY_APPSELECT || key == KEY_VOICECOMMAND;
        if (!isKeyboardKey) {
            continue;
        }
        // 忽略个别内核不接受的保留码，其余失败视为错误
        if (!device_.enableKey(key, nullptr)) {
            continue;
        }
    }
    if (!device_.create(kDeviceName, kVendorId, kProductId, kVersion, kBusType, error)) {
        device_.close();
        return false;
    }
    created_ = true;
    for (bool& state : keyState_) {
        state = false;
    }
    eventFd_ = findEventNodeFd(kDeviceName);
    applyRepeat(0, 0);  // 默认不启用内核重复；仅在按住可重复按键时启用
    return true;
}

bool VirtualKeyboard::openEventNode() {
    return eventFd_ >= 0;
}

void VirtualKeyboard::applyRepeat(int delayMs, int periodMs) {
    if (eventFd_ < 0) {
        return;
    }
    int repeat[2] = {delayMs, periodMs};
    if (ioctl(eventFd_, EVIOCSREP, repeat) != 0) {
        logWarn("uinput", "EVIOCSREP 失败: " + std::string(std::strerror(errno)));
    }
}

bool VirtualKeyboard::shouldKernelRepeat(int keyCode) {
    switch (keyCode) {
        case KEY_VOLUMEUP:
        case KEY_VOLUMEDOWN:
        case KEY_UP:
        case KEY_DOWN:
        case KEY_LEFT:
        case KEY_RIGHT:
        case KEY_BACKSPACE:
        case KEY_DELETE:
        case KEY_PAGEUP:
        case KEY_PAGEDOWN:
        case KEY_HOME:
        case KEY_END:
            return true;
        default:
            // POWER/HOME(HOMEPAGE)/BACK/MENU/SEARCH/媒体键等保持单次按下，由 Android 原生识别长按
            return false;
    }
}

void VirtualKeyboard::configureRepeatForKeyDown(int keyCode) {
    if (eventFd_ < 0) {
        return;
    }
    if (shouldKernelRepeat(keyCode)) {
        applyRepeat(250, 33);
    } else {
        applyRepeat(0, 0);
    }
}

void VirtualKeyboard::configureRepeatAfterKeyUp() {
    if (eventFd_ < 0) {
        return;
    }
    bool anyRepeatHeld = false;
    for (int key = 0; key <= KEY_MAX; ++key) {
        if (keyState_[key] && shouldKernelRepeat(key)) {
            anyRepeatHeld = true;
            break;
        }
    }
    if (!anyRepeatHeld) {
        applyRepeat(0, 0);
    }
}

void VirtualKeyboard::destroy() {
    if (!created_) {
        return;
    }
    releaseAll();
    if (eventFd_ >= 0) {
        ::close(eventFd_);
        eventFd_ = -1;
    }
    device_.destroy();
    device_.close();
    created_ = false;
}

bool VirtualKeyboard::keyDown(int keyCode) {
    if (!created_ || keyCode <= 0 || keyCode > KEY_MAX) {
        return false;
    }
    if (keyState_[keyCode]) {
        return true;  // 已按下，避免重复事件
    }
    keyState_[keyCode] = true;
    configureRepeatForKeyDown(keyCode);
    const bool ok = device_.emitEvent(EV_KEY, static_cast<uint16_t>(keyCode), 1);
    device_.emitSynReport();
    return ok;
}

bool VirtualKeyboard::keyUp(int keyCode) {
    if (!created_ || keyCode <= 0 || keyCode > KEY_MAX) {
        return false;
    }
    if (!keyState_[keyCode]) {
        return true;
    }
    keyState_[keyCode] = false;
    const bool ok = device_.emitEvent(EV_KEY, static_cast<uint16_t>(keyCode), 0);
    device_.emitSynReport();
    configureRepeatAfterKeyUp();
    return ok;
}

bool VirtualKeyboard::releaseAll() {
    if (!created_) {
        return true;
    }
    bool ok = true;
    for (int key = 0; key <= KEY_MAX; ++key) {
        if (keyState_[key]) {
            keyState_[key] = false;
            ok = device_.emitEvent(EV_KEY, static_cast<uint16_t>(key), 0) && ok;
        }
    }
    device_.emitSynReport();
    return ok;
}

bool VirtualKeyboard::isKeyDown(int keyCode) const {
    if (keyCode <= 0 || keyCode > KEY_MAX) {
        return false;
    }
    return keyState_[keyCode];
}

}  // namespace joybridge
