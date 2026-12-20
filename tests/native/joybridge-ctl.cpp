// joybridge-ctl：Native 调试/集成测试客户端，用于在没有 Android App 的情况下直接通过 IPC 控制 Daemon。
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "common/Version.h"
#include "ipc/SocketClient.h"

using namespace joybridge;
using json = nlohmann::json;

namespace {

void printUsage() {
    std::cout << "joybridge-ctl " << kJoyBridgeVersion << "\n"
              << "用法: joybridge-ctl [--socket NAME] <命令> [参数]\n"
              << "命令:\n"
              << "  ping\n"
              << "  status\n"
              << "  devices\n"
              << "  diagnostics\n"
              << "  logs [limit]\n"
              << "  load-profile <json文件路径>\n"
              << "  start [--observe] [--exclusive] [--lease-ms MS] [--session ID]\n"
              << "  heartbeat [sessionId] [sequence] [--reset-sequence] [--type TYPE]\n"
              << "  stop\n"
              << "  emergency-stop\n"
              << "  shutdown\n"
              << "  select-device <groupId>\n"
              << "  set-sensitivity <value>\n"
              << "  set-deadzone <value>\n"
              << "  calibrate <秒数>\n"
              << "  isolation                     显示当前输入隔离（EVIOCGRAB）状态\n"
              << "  input-groups                  显示控制器分组、节点与独占状态 JSON\n"
              << "  input-audit                   逐节点审计（sysfs 关联/能力/是否需独占/grab 状态）\n"
              << "  input-capture --device <groupId> [--seconds N]  捕获各输入节点真实产生的事件\n"
              << "  hold-grab <eventPath> [seconds]  测试辅助：用独立客户端占用某节点，用于验证独占失败路径\n"
              << "  raw <COMMAND> [json参数]\n"
              << "  listen <秒数> [--input-state]\n";
}

}  // namespace

int main(int argc, char** argv) {
    std::string socketName = "joybridge-daemon-v1";
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--socket" && i + 1 < argc) {
            socketName = argv[++i];
            continue;
        }
        args.push_back(arg);
    }
    if (args.empty()) {
        printUsage();
        return 64;
    }
    const std::string command = args[0];

    // 测试辅助命令：不连接 Daemon，直接用独立 evdev client 占用节点
    if (command == "hold-grab" && args.size() > 1) {
        const std::string path = args[1];
        const int seconds = args.size() > 2 ? std::max(1, std::atoi(args[2].c_str())) : 3;
        const int fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
        if (fd < 0) {
            std::cerr << "无法打开 " << path << ": " << std::strerror(errno) << "\n";
            return 1;
        }
        if (ioctl(fd, EVIOCGRAB, static_cast<unsigned long>(1)) != 0) {
            std::cerr << "EVIOCGRAB 失败: " << std::strerror(errno) << "\n";
            ::close(fd);
            return 2;
        }
        std::cout << "grabbed " << path << " for " << seconds << "s" << std::endl;
        std::this_thread::sleep_for(std::chrono::seconds(seconds));
        ioctl(fd, EVIOCGRAB, static_cast<unsigned long>(0));
        ::close(fd);
        return 0;
    }

    SocketClient client;
    Error error;
    if (!client.connectTo(socketName, &error)) {
        std::cerr << "连接 Daemon 失败: " << error.toString() << "\n";
        return 1;
    }

    SocketResponse response;
    auto request = [&](const std::string& cmd, const json& data) -> int {
        if (!client.sendRequest(cmd, data, response, &error)) {
            std::cerr << "请求失败: " << error.toString() << "\n";
            return 1;
        }
        if (response.ok) {
            std::cout << response.data.dump(2) << "\n";
            return 0;
        }
        std::cerr << "错误 [" << response.errorCode << "]: " << response.errorMessage << "\n";
        return 2;
    };

    if (command == "ping") return request("PING", json::object());
    if (command == "status") return request("GET_STATUS", json::object());
    if (command == "devices") return request("LIST_DEVICES", json::object());
    if (command == "diagnostics") return request("GET_DIAGNOSTICS", json::object());
    if (command == "input-groups") return request("GET_INPUT_GROUPS", json::object());
    if (command == "isolation") {
        if (!client.sendRequest("GET_STATUS", json::object(), response, &error)) {
            std::cerr << "请求失败: " << error.toString() << "\n";
            return 1;
        }
        if (!response.ok) {
            std::cerr << "错误 [" << response.errorCode << "]: " << response.errorMessage << "\n";
            return 2;
        }
        std::cout << response.data.value("inputIsolation", json::object()).dump(2) << "\n";
        return 0;
    }
    if (command == "input-audit") {
        if (!client.sendRequest("GET_INPUT_GROUPS", json::object(), response, &error)) {
            std::cerr << "请求失败: " << error.toString() << "\n";
            return 1;
        }
        if (!response.ok) {
            std::cerr << "错误 [" << response.errorCode << "]: " << response.errorMessage << "\n";
            return 2;
        }
        const auto& nodes = response.data["nodes"];
        std::cout << "Input audit (" << nodes.size() << " nodes)\n";
        for (const auto& n : nodes) {
            std::cout << n.value("eventPath", "") << " \"" << n.value("deviceName", "") << "\""
                      << " group=" << n.value("controllerGroupId", "")
                      << " gamepadCandidate=" << (n.value("gamepadCandidate", false) ? "true" : "false")
                      << " selectedForGrab=" << (n.value("selectedForGrab", false) ? "true" : "false")
                      << " grabState=" << n.value("grabState", "")
                      << " sysfsParent=" << n.value("sysfsParent", "") << "\n";
        }
        std::cout << "Isolation: " << response.data["isolation"].dump() << "\n";
        return 0;
    }
    if (command == "input-capture") {
        std::string groupId;
        int seconds = 3;
        for (size_t i = 1; i < args.size(); ++i) {
            if (args[i] == "--device" && i + 1 < args.size()) groupId = args[++i];
            if (args[i] == "--seconds" && i + 1 < args.size()) seconds = std::max(1, std::atoi(args[++i].c_str()));
        }
        json data = json::object();
        if (!groupId.empty()) data["groupId"] = groupId;
        data["durationMs"] = seconds * 1000 + 3000;
        if (!client.sendRequest("START_INPUT_CAPTURE", data, response, &error)) {
            std::cerr << "请求失败: " << error.toString() << "\n";
            return 1;
        }
        if (!response.ok) {
            std::cerr << "错误 [" << response.errorCode << "]: " << response.errorMessage << "\n";
            return 2;
        }
        std::cout << "Capture started: " << response.data.dump() << "\n" << std::flush;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
        while (std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            SocketResponse heartbeatResponse;
            client.sendRequest("HEARTBEAT", json::object(), heartbeatResponse, &error);
        }
        return request("STOP_INPUT_CAPTURE", json::object());
    }
    if (command == "logs") {
        int limit = args.size() > 1 ? std::atoi(args[1].c_str()) : 100;
        return request("GET_LOGS", {{"limit", limit}});
    }
    if (command == "stop") return request("STOP_MAPPING", json::object());
    if (command == "emergency-stop") return request("EMERGENCY_STOP", json::object());
    if (command == "shutdown") return request("SHUTDOWN", json::object());
    if (command == "select-device" && args.size() > 1) return request("SELECT_DEVICE", {{"groupId", args[1]}});
    if (command == "set-sensitivity" && args.size() > 1) return request("SET_SENSITIVITY", {{"value", std::atof(args[1].c_str())}});
    if (command == "set-deadzone" && args.size() > 1) return request("SET_DEADZONE", {{"value", std::atof(args[1].c_str())}});
    if (command == "load-profile" && args.size() > 1) {
        std::ifstream file(args[1]);
        if (!file.is_open()) {
            std::cerr << "无法打开配置文件: " << args[1] << "\n";
            return 1;
        }
        std::stringstream buffer;
        buffer << file.rdbuf();
        return request("SAVE_PROFILE", {{"profileJson", buffer.str()}});
    }
    if (command == "start") {
        json data = json::object();
        for (size_t i = 1; i < args.size(); ++i) {
            if (args[i] == "--observe") data["observe"] = true;
            // 普通映射始终强制 EVIOCGRAB 独占；--exclusive 仅为兼容保留
            if (args[i] == "--lease-ms" && i + 1 < args.size()) data["leaseMs"] = std::atoi(args[++i].c_str());
            if (args[i] == "--session" && i + 1 < args.size()) data["sessionId"] = args[++i];
        }
        return request("START_MAPPING", data);
    }
    if (command == "heartbeat") {
        json data = json::object();
        size_t i = 1;
        if (i < args.size() && !args[i].empty() && args[i][0] != '-') {
            data["sessionId"] = args[i++];
        }
        if (i < args.size() && !args[i].empty() && args[i][0] != '-') {
            data["sequence"] = std::atoll(args[i++].c_str());
        }
        for (; i < args.size(); ++i) {
            if (args[i] == "--reset-sequence") data["resetSequence"] = true;
            if (args[i] == "--type" && i + 1 < args.size()) data["heartbeatType"] = args[++i];
        }
        return request("HEARTBEAT", data);
    }
    if (command == "raw" && args.size() > 1) {
        json data = args.size() > 2 ? json::parse(args[2]) : json::object();
        return request(args[1], data);
    }
    if (command == "calibrate" && args.size() > 1) {
        const int seconds = std::max(1, std::atoi(args[1].c_str()));
        int rc = request("START_CALIBRATION", json::object());
        if (rc != 0) return rc;
        // 校准期间保持心跳
        for (int i = 0; i < seconds * 5; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            client.sendRequest("HEARTBEAT", json::object(), response, &error);
        }
        return request("STOP_CALIBRATION", json::object());
    }
    if (command == "listen" && args.size() > 1) {
        const int seconds = std::max(1, std::atoi(args[1].c_str()));
        bool inputState = false;
        for (size_t i = 2; i < args.size(); ++i) {
            if (args[i] == "--input-state") inputState = true;
        }
        if (!client.sendRequest("SUBSCRIBE_EVENTS", json::object(), response, &error) || !response.ok) {
            std::cerr << "订阅事件失败: " << error.toString() << "\n";
            return 1;
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
        while (std::chrono::steady_clock::now() < deadline) {
            std::string eventName;
            json data;
            if (!client.readEvent(eventName, data, 500)) {
                continue;
            }
            if (eventName == "INPUT_STATE_CHANGED" && !inputState) {
                continue;
            }
            std::cout << eventName << " " << data.dump() << "\n" << std::flush;
        }
        return 0;
    }
    printUsage();
    return 64;
}
