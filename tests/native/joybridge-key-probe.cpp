// joybridge-key-probe：真机/模拟器按键输出探针，使用与 Daemon 相同的 VirtualKeyboard 发送单个按键事件。
// 用法: joybridge-key-probe --code <linux键码> [--hold 200] [--repeat 1]
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#include "output/VirtualKeyboard.h"

using namespace joybridge;

int main(int argc, char** argv) {
    int code = 0;
    int holdMs = 200;
    int count = 1;
    int gapMs = 150;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--code" && i + 1 < argc) code = std::atoi(argv[++i]);
        else if (arg == "--hold" && i + 1 < argc) holdMs = std::atoi(argv[++i]);
        else if (arg == "--count" && i + 1 < argc) count = std::atoi(argv[++i]);
        else if (arg == "--gap" && i + 1 < argc) gapMs = std::atoi(argv[++i]);
    }
    if (code <= 0) {
        std::cerr << "需要 --code <linux键码>\n";
        return 64;
    }
    VirtualKeyboard keyboard;
    Error error;
    if (!keyboard.create(&error)) {
        std::cerr << "创建虚拟键盘失败: " << error.toString() << "\n";
        return 1;
    }
    std::cout << "KEY_READY code=" << code << " hold=" << holdMs << " count=" << count << std::endl;
    for (int i = 0; i < count; ++i) {
        keyboard.keyDown(code);
        std::this_thread::sleep_for(std::chrono::milliseconds(holdMs));
        keyboard.keyUp(code);
        if (i + 1 < count) std::this_thread::sleep_for(std::chrono::milliseconds(gapMs));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    keyboard.destroy();
    return 0;
}
