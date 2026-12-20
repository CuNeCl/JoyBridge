// joybridge-wheel-probe：真机滚轮输出探针，用于验证不同 uinput REL_WHEEL 能力/事件组合在目标 Android 版本上的效果。
// 用法: joybridge-wheel-probe --mode classic|hires-event|hires|both [--value 1] [--count 10] [--interval 100]
#include <linux/input-event-codes.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#include "output/UinputDevice.h"

using namespace joybridge;

int main(int argc, char** argv) {
    std::string mode = "classic";
    int value = 1;
    int count = 10;
    int intervalMs = 100;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--mode" && i + 1 < argc) mode = argv[++i];
        else if (arg == "--value" && i + 1 < argc) value = std::atoi(argv[++i]);
        else if (arg == "--count" && i + 1 < argc) count = std::atoi(argv[++i]);
        else if (arg == "--interval" && i + 1 < argc) intervalMs = std::atoi(argv[++i]);
    }
    if (mode != "classic" && mode != "hires-event" && mode != "hires" && mode != "both") {
        std::cerr << "未知 mode: " << mode << "\n";
        return 64;
    }
    const bool declareHiRes = (mode == "hires-event" || mode == "hires" || mode == "both");

    UinputDevice device;
    Error error;
    if (!device.open(&error)) {
        std::cerr << "无法打开 /dev/uinput: " << error.toString() << "\n";
        return 1;
    }
    device.enableEventType(EV_KEY, nullptr);
    device.enableEventType(EV_REL, nullptr);
    device.enableKey(BTN_LEFT, nullptr);
    device.enableKey(BTN_RIGHT, nullptr);
    const int rels[] = {REL_X, REL_Y, REL_WHEEL, REL_HWHEEL};
    for (int axis : rels) device.enableRelAxis(axis, nullptr);
    if (declareHiRes) {
#ifdef REL_WHEEL_HI_RES
        device.enableRelAxis(REL_WHEEL_HI_RES, nullptr);
#endif
#ifdef REL_HWHEEL_HI_RES
        device.enableRelAxis(REL_HWHEEL_HI_RES, nullptr);
#endif
    }
    if (!device.create("JB Wheel Probe", 0x4A43, 0x0202, 0x0001, 0x03, &error)) {
        std::cerr << "创建虚拟鼠标失败: " << error.toString() << "\n";
        return 2;
    }
    std::cout << "WHEEL_READY mode=" << mode << " value=" << value << " count=" << count
              << " intervalMs=" << intervalMs << std::endl;
    for (int i = 0; i < count; ++i) {
        if (mode == "classic" || mode == "hires-event") {
            device.emitEvent(EV_REL, REL_WHEEL, value);
        } else if (mode == "hires") {
#ifdef REL_WHEEL_HI_RES
            device.emitEvent(EV_REL, REL_WHEEL_HI_RES, value * 120);
#endif
        } else {
            device.emitEvent(EV_REL, REL_WHEEL, value);
#ifdef REL_WHEEL_HI_RES
            device.emitEvent(EV_REL, REL_WHEEL_HI_RES, value * 120);
#endif
        }
        device.emitSynReport();
        std::this_thread::sleep_for(std::chrono::milliseconds(intervalMs));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    device.destroy();
    device.close();
    return 0;
}
