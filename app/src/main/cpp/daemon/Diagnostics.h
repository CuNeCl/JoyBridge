#pragma once

#include <nlohmann/json.hpp>

#include <string>

namespace joybridge {

// 环境与设备能力诊断：所有数据均来自真实系统调用，不使用任何伪造结果。
class Diagnostics {
public:
    // testUinput=true 时会真实创建并销毁虚拟键盘/鼠标以验证内核能力。
    static nlohmann::json collect(const std::string& socketName, bool testUinput);
    static std::string formatText(const nlohmann::json& report);

    // 自检（用于 Daemon 部署前验证）：evdev 可扫描 + uinput 可创建键盘与鼠标。
    // 返回 0 表示成功，非 0 为失败码，message 为可读结果。
    static int selfTest(std::string& message);

    static std::string selinuxStatus();
    static std::string systemProperty(const char* name);
    static std::string kernelRelease();
    static bool isRoot();
    static bool isDaemonRunning(const std::string& socketName);
};

}  // namespace joybridge
