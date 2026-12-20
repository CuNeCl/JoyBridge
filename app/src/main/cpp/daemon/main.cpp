#include <unistd.h>

#include <atomic>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "common/Logger.h"
#include "common/Version.h"
#include "daemon/DaemonApp.h"
#include "daemon/Diagnostics.h"

using namespace joybridge;

namespace {

std::atomic<bool> gSignalStop{false};

void handleSignal(int) {
    gSignalStop.store(true);
}

void printUsage() {
    std::cout << "JoyBridge Daemon " << kJoyBridgeVersion << "\n\n"
              << "用法:\n"
              << "  joybridge-daemon --version\n"
              << "  joybridge-daemon --help\n"
              << "  joybridge-daemon --diagnostics [--json] [--socket NAME]\n"
              << "  joybridge-daemon --self-test\n"
              << "  joybridge-daemon --daemon [选项]\n\n"
              << "Daemon 选项:\n"
              << "  --socket NAME          抽象 Unix Socket 名称（默认 joybridge-daemon-v1）\n"
              << "  --allow-uid UID[,UID]  允许连接的客户端 UID（root 始终允许）\n"
              << "  --state-dir DIR        运行状态目录（默认 /data/local/tmp/joybridge）\n"
              << "  --profile FILE         启动时加载的映射配置文件\n"
              << "  --exclusive            兼容保留（普通映射始终使用 EVIOCGRAB 独占输入）\n"
              << "  --lease-ms MS          应用心跳租约超时（默认 45000ms，范围 1000-120000ms）\n"
              << "  --verbose              输出调试日志\n";
}

}  // namespace

int main(int argc, char** argv) {
    std::string mode;
    bool jsonOutput = false;
    DaemonOptions options;
    std::vector<std::string> args;
    args.reserve(static_cast<size_t>(argc));
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--version") {
            std::cout << kJoyBridgeDaemonName << " " << kJoyBridgeVersion << "\n";
            return 0;
        }
        if (a == "--help" || a == "-h") {
            printUsage();
            return 0;
        }
        if (a == "--diagnostics") { mode = "diagnostics"; continue; }
        if (a == "--self-test") { mode = "self-test"; continue; }
        if (a == "--daemon") { mode = "daemon"; continue; }
        if (a == "--json") { jsonOutput = true; continue; }
        if (a == "--verbose") { options.verbose = true; continue; }
        if (a == "--exclusive") { options.exclusive = true; continue; }
        if (a == "--socket" && i + 1 < args.size()) { options.socketName = args[++i]; continue; }
        if (a == "--state-dir" && i + 1 < args.size()) { options.stateDir = args[++i]; continue; }
        if (a == "--profile" && i + 1 < args.size()) { options.profileFile = args[++i]; continue; }
        if (a == "--lease-ms" && i + 1 < args.size()) {
            options.leaseMs = std::atoi(args[++i].c_str());
            continue;
        }
        if (a == "--allow-uid" && i + 1 < args.size()) {
            const std::string list = args[++i];
            size_t start = 0;
            while (start <= list.size()) {
                const size_t pos = list.find(',', start);
                const std::string token = list.substr(start, pos == std::string::npos ? std::string::npos : pos - start);
                if (!token.empty()) {
                    options.allowedUids.push_back(static_cast<uid_t>(std::strtoul(token.c_str(), nullptr, 10)));
                }
                if (pos == std::string::npos) break;
                start = pos + 1;
            }
            continue;
        }
        std::cerr << "未知参数: " << a << "\n\n";
        printUsage();
        return 64;
    }

    if (mode.empty()) {
        printUsage();
        return 0;
    }

    if (mode == "diagnostics") {
        const auto report = Diagnostics::collect(options.socketName, true);
        if (jsonOutput) {
            std::cout << report.dump(2) << "\n";
        } else {
            std::cout << Diagnostics::formatText(report);
        }
        return 0;
    }

    if (mode == "self-test") {
        std::string message;
        const int code = Diagnostics::selfTest(message);
        std::cout << message << "\n";
        return code;
    }

    // daemon 模式
    if (!Diagnostics::isRoot()) {
        std::cerr << "错误: joybridge-daemon 需要 Root 权限运行（当前 euid=" << geteuid() << "）\n";
        return 2;
    }

    std::signal(SIGTERM, handleSignal);
    std::signal(SIGINT, handleSignal);
    std::signal(SIGPIPE, SIG_IGN);

    DaemonApp app;
    app.setExternalStopFlag(&gSignalStop);
    Error error;
    if (!app.init(options, &error)) {
        std::cerr << "Daemon 启动失败: " << error.toString() << "\n";
        return 3;
    }
    return app.run();
}
