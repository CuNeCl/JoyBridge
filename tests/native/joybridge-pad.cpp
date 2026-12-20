// joybridge-pad：测试辅助工具，创建一个带 Android 原生系统按键能力的虚拟手柄（uinput），
// 并按时间表注入按键事件，用于验证 Daemon 对物理设备 Android 原生按键的捕获、透传与自定义映射。
// 用法: joybridge-pad --duration <秒> [--emit <毫秒>:<linux键码>:<值> ...]
// 输出 "PAD_READY name=JB Test Remote" 后开始按时间表发送事件，duration 到期后销毁设备并退出。
#include <linux/input-event-codes.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "output/UinputDevice.h"

using namespace joybridge;

namespace {

struct ScheduledEvent {
    long long atMs = 0;
    int type = EV_KEY;
    int code = 0;
    int value = 0;
};

}  // namespace

int main(int argc, char** argv) {
    int durationSec = 10;
    std::vector<ScheduledEvent> events;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--duration" && i + 1 < argc) {
            durationSec = std::max(1, std::atoi(argv[++i]));
        } else if (arg == "--emit" && i + 1 < argc) {
            const std::string spec = argv[++i];
            const size_t p1 = spec.find(':');
            const size_t p2 = p1 == std::string::npos ? std::string::npos : spec.find(':', p1 + 1);
            if (p1 == std::string::npos || p2 == std::string::npos) {
                std::cerr << "非法 --emit 格式: " << spec << "\n";
                return 64;
            }
            ScheduledEvent ev;
            ev.atMs = std::atoll(spec.substr(0, p1).c_str());
            ev.type = EV_KEY;
            ev.code = std::atoi(spec.substr(p1 + 1, p2 - p1 - 1).c_str());
            ev.value = std::atoi(spec.substr(p2 + 1).c_str());
            events.push_back(ev);
        } else if (arg == "--abs" && i + 1 < argc) {
            const std::string spec = argv[++i];
            const size_t p1 = spec.find(':');
            const size_t p2 = p1 == std::string::npos ? std::string::npos : spec.find(':', p1 + 1);
            if (p1 == std::string::npos || p2 == std::string::npos) {
                std::cerr << "非法 --abs 格式: " << spec << "\n";
                return 64;
            }
            ScheduledEvent ev;
            ev.atMs = std::atoll(spec.substr(0, p1).c_str());
            ev.type = EV_ABS;
            ev.code = std::atoi(spec.substr(p1 + 1, p2 - p1 - 1).c_str());
            ev.value = std::atoi(spec.substr(p2 + 1).c_str());
            events.push_back(ev);
        }
    }
    std::sort(events.begin(), events.end(),
              [](const ScheduledEvent& a, const ScheduledEvent& b) { return a.atMs < b.atMs; });

    UinputDevice device;
    Error error;
    if (!device.open(&error)) {
        std::cerr << "无法打开 /dev/uinput: " << error.toString() << "\n";
        return 1;
    }
    if (!device.enableEventType(EV_KEY, &error)) {
        std::cerr << "EV_KEY 设置失败: " << error.toString() << "\n";
        return 1;
    }
    device.enableEventType(EV_ABS, nullptr);
    const int keys[] = {BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, KEY_BACK, KEY_MENU,
                        KEY_HOMEPAGE, KEY_VOLUMEUP, KEY_VOLUMEDOWN, KEY_POWER, KEY_SEARCH, KEY_APPSELECT,
                        KEY_SPACE};
    for (int key : keys) {
        device.enableKey(key, nullptr);
    }
    const int axes[] = {ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ};
    for (int axis : axes) {
        device.enableAbsAxis(axis, -32768, 32767, 16, 128, nullptr);
    }
    // 使用非 JoyBridge 的 Vendor/名称，使其被识别为实体手柄（不会被虚拟设备排除规则过滤）
    if (!device.create("JB Test Remote", 0x4A43, 0x0101, 0x0001, 0x03, &error)) {
        std::cerr << "创建虚拟测试手柄失败: " << error.toString() << "\n";
        return 2;
    }

    std::cout << "PAD_READY name=JB Test Remote duration=" << durationSec << " events=" << events.size()
              << std::endl;

    const auto start = std::chrono::steady_clock::now();
    for (const auto& ev : events) {
        const auto target = start + std::chrono::milliseconds(ev.atMs);
        std::this_thread::sleep_until(target);
        device.emitEvent(static_cast<uint16_t>(ev.type), static_cast<uint16_t>(ev.code), ev.value);
        device.emitSynReport();
    }
    const auto end = start + std::chrono::seconds(durationSec);
    std::this_thread::sleep_until(end);
    device.destroy();
    device.close();
    return 0;
}
