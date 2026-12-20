#include "DaemonApp.h"

#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>

#include "common/InputCodes.h"
#include "common/Logger.h"
#include "common/Time.h"
#include "common/Version.h"
#include "daemon/Diagnostics.h"
#include "device/DeviceClassifier.h"
#include "engine/MappingConfig.h"
#include "ipc/Protocol.h"

namespace joybridge {
namespace {

using json = nlohmann::json;

constexpr int64_t kMsToNs = 1000000LL;
constexpr size_t kMaxRawEvents = 200;
constexpr size_t kMaxCaptureEvents = 500;

std::string eventTypeName(uint16_t type) {
    switch (type) {
        case EV_SYN: return "SYN";
        case EV_KEY: return "KEY";
        case EV_ABS: return "ABS";
        case EV_REL: return "REL";
        case EV_MSC: return "MSC";
        default: return "EV_" + std::to_string(type);
    }
}

std::string eventCodeName(uint16_t type, uint16_t code) {
    if (type == EV_KEY) {
        const std::string canonical = canonicalButtonName(code);
        if (!canonical.empty()) return canonical;
        const std::string name = keyName(code);
        return name.empty() ? ("KEY_" + std::to_string(code)) : name;
    }
    if (type == EV_ABS) {
        const std::string canonical = canonicalAxisName(code);
        return canonical.empty() ? ("ABS_" + std::to_string(code)) : canonical;
    }
    if (type == EV_SYN) {
        if (code == SYN_REPORT) return "SYN_REPORT";
        if (code == SYN_DROPPED) return "SYN_DROPPED";
        if (code == SYN_CONFIG) return "SYN_CONFIG";
    }
    return std::to_string(code);
}

std::string canonicalOrKeyName(int code) {
    const std::string canonical = canonicalButtonName(code);
    if (!canonical.empty()) return canonical;
    const std::string name = keyName(code);
    return name.empty() ? ("KEY_" + std::to_string(code)) : name;
}

std::string hexId(uint16_t value) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%04X", static_cast<unsigned>(value));
    return std::string(buffer);
}

std::string kindName(InputKind kind) {
    switch (kind) {
        case InputKind::Button: return "Button";
        case InputKind::Axis: return "Axis";
        case InputKind::Hat: return "Hat";
        case InputKind::Trigger: return "Trigger";
    }
    return "Unknown";
}

void mkdirRecursive(const std::string& path) {
    if (path.empty()) return;
    std::string current;
    for (size_t i = 0; i < path.size(); ++i) {
        current.push_back(path[i]);
        if (path[i] == '/' && current.size() > 1) {
            ::mkdir(current.c_str(), 0755);
        }
    }
    ::mkdir(path.c_str(), 0755);
}

}  // namespace

DaemonApp::DaemonApp() = default;

DaemonApp::~DaemonApp() {
    releaseInstanceLock();
    if (epollFd_ >= 0) ::close(epollFd_);
    if (controlFd_ >= 0) ::close(controlFd_);
    if (timerFd_ >= 0) ::close(timerFd_);
}

bool DaemonApp::acquireInstanceLock(Error* error) {
    // 单实例保护：除了抽象 Socket 名称唯一外，再用运行目录文件锁防止不同 Socket 名称下出现双 Daemon
    // 同时创建同名虚拟输入设备 / 同时映射同一设备组。
    mkdirRecursive(options_.stateDir);
    const std::string lockPath = options_.stateDir + "/daemon.lock";
    const int fd = ::open(lockPath.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) {
        if (error) {
            *error = Error::make(ErrorCode::DAEMON_START_FAILED, "daemon", "lock", errno,
                                 "无法打开 Daemon 单实例锁文件: " + lockPath);
        }
        return false;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        const int err = errno;
        ::close(fd);
        if (error) {
            *error = Error::make(ErrorCode::DAEMON_START_FAILED, "daemon", "flock", err,
                                 "已有 JoyBridge Daemon 实例在运行（单实例锁被占用）");
        }
        return false;
    }
    // 写入当前 PID 便于诊断
    const std::string pidText = std::to_string(getpid()) + "\n";
    if (::ftruncate(fd, 0) == 0) {
        const ssize_t ignored = ::write(fd, pidText.data(), pidText.size());
        (void)ignored;
    }
    instanceLockFd_ = fd;
    return true;
}

void DaemonApp::releaseInstanceLock() {
    if (instanceLockFd_ >= 0) {
        ::flock(instanceLockFd_, LOCK_UN);
        ::close(instanceLockFd_);
        instanceLockFd_ = -1;
    }
}

bool DaemonApp::init(const DaemonOptions& options, Error* error) {
    options_ = options;
    if (options_.verbose) {
        Logger::instance().setMinLevel(LogLevel::Debug);
    }
    // 使用 CLOCK_BOOTTIME：跨深度休眠统计 Daemon 运行时长与心跳租约
    daemonStartNs_ = boottimeNs();
    mkdirRecursive(options_.stateDir);
    // 单实例锁：避免重复启动 Daemon 导致重复创建虚拟输入设备 / 重复独占同一设备组
    if (!acquireInstanceLock(error)) {
        return false;
    }

    // 1) 创建虚拟键盘与虚拟鼠标（失败时返回明确错误）
    Error uinputError;
    if (!uinput_.initialize(&uinputError)) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            setLastErrorLocked(uinputError);
        }
        if (error) *error = uinputError;
        return false;
    }

    // 2) 初始设备扫描
    {
        std::lock_guard<std::mutex> lock(mutex_);
        groups_ = DeviceManager::scanControllers();
        if (!groups_.empty()) {
            selectedGroupId_ = groups_.front().groupId;
        }
        logInfo("Daemon", "发现手柄数量: " + std::to_string(groups_.size()));
    }

    // 3) epoll / eventfd / timerfd
    epollFd_ = ::epoll_create1(EPOLL_CLOEXEC);
    controlFd_ = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    timerFd_ = ::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (epollFd_ < 0 || controlFd_ < 0 || timerFd_ < 0) {
        if (error) {
            *error = Error::make(ErrorCode::INTERNAL_ERROR, "daemon", "init", errno, "创建 epoll/eventfd/timerfd 失败");
        }
        return false;
    }
    struct epoll_event ev {};
    ev.events = EPOLLIN;
    ev.data.fd = controlFd_;
    ::epoll_ctl(epollFd_, EPOLL_CTL_ADD, controlFd_, &ev);
    ev.data.fd = timerFd_;
    ::epoll_ctl(epollFd_, EPOLL_CTL_ADD, timerFd_, &ev);

    // 4) 启动热插拔监控
    Error monitorError;
    if (!deviceManager_.startMonitor(
            [this](const std::vector<ControllerGroup>& groups,
                   const std::vector<std::string>& added,
                   const std::vector<std::string>& removed) { onDevicesChanged(groups, added, removed); },
            &monitorError)) {
        if (error) *error = monitorError;
        return false;
    }

    // 5) 启动 IPC 服务
    server_.setHandler([this](const SocketRequest& request) { return handleRequest(request); });
    Error ipcError;
    if (!server_.init(options_.socketName, options_.allowedUids, &ipcError)) {
        if (error) *error = ipcError;
        return false;
    }
    if (!server_.start(&ipcError)) {
        if (error) *error = ipcError;
        return false;
    }
    // IPC 服务成功监听后再写入 PID 文件：避免启动失败（如抽象 Socket 已被占用）时覆盖旧实例的 PID 记录
    {
        std::ofstream pidFile(options_.stateDir + "/daemon.pid", std::ios::trunc);
        if (pidFile.is_open()) {
            pidFile << getpid() << "\n";
        }
    }

    // 6) 可选：启动时加载配置
    if (!options_.profileFile.empty()) {
        std::ifstream file(options_.profileFile);
        if (!file.is_open()) {
            logWarn("Daemon", "无法打开配置文件: " + options_.profileFile);
        } else {
            std::stringstream buffer;
            buffer << file.rdbuf();
            Profile profile;
            std::vector<std::string> errors;
            if (ConfigLoader::parseString(buffer.str(), profile, errors)) {
                std::vector<std::string> loadErrors;
                std::lock_guard<std::mutex> lock(mutex_);
                if (engine_.loadProfile(profile, loadErrors)) {
                    logInfo("Daemon", "已加载启动配置: " + profile.profileId);
                }
            } else {
                std::string joined;
                for (const auto& e : errors) joined += e + "; ";
                logWarn("Daemon", "启动配置无效: " + joined);
            }
        }
    }

    logInfo("Daemon", std::string("JoyBridge Daemon ") + kJoyBridgeVersion + " 初始化完成，Socket: @" + options_.socketName);
    return true;
}

void DaemonApp::requestShutdown() {
    shutdownRequested_.store(true);
    shutdownCv_.notify_all();
}

void DaemonApp::wakeMappingLoop() {
    if (controlFd_ >= 0) {
        const uint64_t value = 1;
        const ssize_t ignored = ::write(controlFd_, &value, sizeof(value));
        (void)ignored;
    }
}

int DaemonApp::run() {
    running_.store(true);
    mappingThread_ = std::thread([this]() { mappingLoop(); });

    {
        std::unique_lock<std::mutex> lock(shutdownMutex_);
        while (!shutdownRequested_.load()) {
            if (externalStopFlag_ && externalStopFlag_->load()) {
                break;
            }
            shutdownCv_.wait_for(lock, std::chrono::milliseconds(100));
        }
    }
    logInfo("Daemon", "收到退出信号，开始安全关闭流程");

    // 安全关闭顺序：停止捕获 -> 停止映射/释放虚拟键 -> 释放独占 -> 销毁虚拟设备 -> 关闭 FD -> 退出
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (captureActive_) {
            lastCaptureResult_ = stopCaptureLocked();
        }
        stopMappingLocked(false, "服务关闭", true, false, "SHUTDOWN");
        engine_.unload();
        state_.releaseAll();
    }
    running_.store(false);
    wakeMappingLoop();
    if (mappingThread_.joinable()) {
        mappingThread_.join();
    }
    deviceManager_.stopMonitor();
    // 给 SHUTDOWN 响应留出发送时间
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    server_.stop();
    uinput_.shutdown();
    ::unlink((options_.stateDir + "/daemon.pid").c_str());
    releaseInstanceLock();
    logInfo("Daemon", "JoyBridge Daemon 已安全退出");
    return 0;
}

void DaemonApp::setLastErrorLocked(const Error& error) {
    lastError_ = error;
    if (!error.ok()) {
        logError(error.module.empty() ? "Daemon" : error.module, error.toString());
    }
}

bool DaemonApp::groupMatchesProfileLocked(const ControllerGroup& group) const {
    if (!engine_.hasProfile()) {
        return true;
    }
    const DeviceMatcher& matcher = engine_.profile().deviceMatcher;
    if (matcher.bus != "any" && matcher.bus != group.transport) {
        return false;
    }
    if (matcher.vendorId >= 0 && matcher.vendorId != static_cast<int>(group.vendor)) {
        return false;
    }
    if (matcher.productId >= 0 && matcher.productId != static_cast<int>(group.product)) {
        return false;
    }
    if (!matcher.nameContains.empty() && group.name.find(matcher.nameContains) == std::string::npos) {
        return false;
    }
    return true;
}

bool DaemonApp::startMappingLocked(bool observe, int leaseMs, const std::string& sessionId,
                                   std::string& errorCode, std::string& errorMessage) {
    if (mappingActive_) {
        // 幂等恢复：同一会话（Service 重连后）重复 START_MAPPING 不重复创建虚拟设备/重复 EVIOCGRAB，
        // 只刷新该会话的租约并返回当前状态。
        if (!observe && !observeOnly_ && heartbeatLease_.active() && !sessionId.empty() &&
            sessionId == heartbeatLease_.sessionId()) {
            heartbeatLease_.heartbeat(sessionId, 0, false, "SERVICE_OWNER", boottimeNs());
            logInfo("Daemon", "收到同一会话的重复 START_MAPPING，复用现有映射会话: " + sessionId);
            return true;
        }
        errorCode = "INVALID_STATE";
        errorMessage = "映射已在运行中";
        return false;
    }
    mappingState_ = "STARTING";
    lastIsolationFailure_ = nullptr;
    lastStopReason_.clear();
    lastStopCode_.clear();

    if (groups_.empty()) {
        mappingState_ = "FAILED";
        errorCode = "CONTROLLER_GROUP_NOT_FOUND";
        errorMessage = "未检测到手柄设备，请先连接蓝牙或 USB 手柄";
        return false;
    }
    if (!observe && !engine_.hasProfile()) {
        mappingState_ = "FAILED";
        errorCode = "CONFIG_INVALID";
        errorMessage = "尚未加载映射配置";
        return false;
    }

    // 选择目标手柄：优先已选设备，其次匹配配置的 deviceMatcher
    const ControllerGroup* target = nullptr;
    if (!selectedGroupId_.empty()) {
        target = DeviceManager::findGroup(groups_, selectedGroupId_);
    }
    if (target != nullptr && !observe && !groupMatchesProfileLocked(*target)) {
        target = nullptr;
    }
    if (target == nullptr) {
        for (const auto& group : groups_) {
            if (observe || groupMatchesProfileLocked(group)) {
                target = &group;
                break;
            }
        }
    }
    if (target == nullptr) {
        mappingState_ = "FAILED";
        errorCode = "CONTROLLER_GROUP_NOT_FOUND";
        errorMessage = "当前手柄与配置的设备匹配条件不符，或目标手柄不存在";
        return false;
    }
    if (target->nodes.empty()) {
        mappingState_ = "FAILED";
        errorCode = "CONTROLLER_GROUP_NOT_FOUND";
        errorMessage = "目标手柄没有可用的手柄输入节点";
        return false;
    }

    // 普通映射强制 EXCLUSIVE：全有或全无，只有目标控制器全部必要节点独占成功才允许启动映射。
    // 观察模式（仅手柄测试页使用）不抓取设备，不屏蔽原始输入。
    const bool exclusive = !observe;
    GrabAcquireResult acquire = grabManager_.acquire(*target, exclusive);
    if (!acquire.ok) {
        mappingState_ = "FAILED";
        lastIsolationFailure_ = isolationStatusToJson(acquire.status);
        setLastErrorLocked(Error::make(acquire.errorCode, "grab", "acquire", acquire.errnoValue, acquire.errorMessage));
        errorCode = errorCodeName(acquire.errorCode);
        errorMessage = acquire.errorMessage;
        return false;
    }

    // 将独占成功的输入节点注册到 epoll（read 与 grab 使用同一个 FD）
    std::vector<int> registeredFds;
    for (EvdevDevice* device : grabManager_.devices()) {
        if (!device || device->fd() < 0) continue;
        struct epoll_event ev {};
        ev.events = EPOLLIN;
        ev.data.fd = device->fd();
        if (::epoll_ctl(epollFd_, EPOLL_CTL_ADD, device->fd(), &ev) != 0) {
            const int err = errno;
            for (int fd : registeredFds) {
                ::epoll_ctl(epollFd_, EPOLL_CTL_DEL, fd, nullptr);
            }
            grabManager_.release();
            mappingState_ = "FAILED";
            Error error = Error::make(ErrorCode::INTERNAL_ERROR, "daemon", "epoll_ctl", err, "注册输入设备到 epoll 失败");
            setLastErrorLocked(error);
            errorCode = errorCodeName(error.code);
            errorMessage = error.message;
            return false;
        }
        registeredFds.push_back(device->fd());
    }

    fdToDevice_.clear();
    for (EvdevDevice* device : grabManager_.devices()) {
        if (device && device->fd() >= 0) {
            fdToDevice_[device->fd()] = device;
        }
    }

    // 选择主节点初始化标准化器
    const DeviceInfo* primary = &target->nodes.front();
    for (const auto& node : target->nodes) {
        if (node.path == target->primaryPath) {
            primary = &node;
            break;
        }
    }
    translator_.setDevice(*primary);
    TranslatorOptions translatorOptions;
    if (engine_.hasProfile()) {
        translatorOptions.combinedTriggers = engine_.profile().settings.triggerMode == "combined";
    }
    translator_.setOptions(translatorOptions);
    engine_.reset();

    // 独占建立后同步当前按键与轴状态：只更新内部快照，不喂给引擎，避免切换瞬间遗留按键触发动作
    EvdevDevice* primaryDevice = nullptr;
    for (EvdevDevice* device : grabManager_.devices()) {
        if (device && device->path() == primary->path) {
            primaryDevice = device;
            break;
        }
    }
    if (primaryDevice != nullptr) {
        std::vector<ControllerInput> synced;
        Error syncError;
        if (!translator_.resync(*primaryDevice, synced, &syncError, /*initialSync=*/true)) {
            logWarn("Daemon", "初始输入状态同步失败: " + syncError.toString());
        }
    }

    // 启动周期 tick 定时器
    int outputRate = 120;
    if (engine_.hasProfile()) {
        outputRate = std::clamp(engine_.profile().settings.outputRate, 20, 500);
    }
    const int64_t intervalNs = 1000000000LL / outputRate;
    struct itimerspec spec {};
    spec.it_interval.tv_sec = static_cast<time_t>(intervalNs / 1000000000LL);
    spec.it_interval.tv_nsec = static_cast<long>(intervalNs % 1000000000LL);
    spec.it_value = spec.it_interval;
    ::timerfd_settime(timerFd_, 0, &spec, nullptr);

    const int64_t nowBoot = boottimeNs();
    mappingActive_ = true;
    observeOnly_ = observe;
    mappingState_ = "RUNNING";
    activeGroupId_ = target->groupId;
    selectedGroupId_ = target->groupId;
    const std::string activeSessionId = heartbeatLease_.beginSession(sessionId, leaseMs, nowBoot);
    mappingStartedNs_ = nowBoot;
    lastInputPushNs_ = 0;
    calibrating_ = false;
    rawEvents_.clear();
    lastIsolationFailure_ = nullptr;
    // 若之前的捕获绑定的是其他控制器组，结束旧捕获
    if (captureActive_ && !captureGroupId_.empty() && captureGroupId_ != activeGroupId_) {
        lastCaptureResult_ = stopCaptureLocked();
    }

    if (observe) {
        logInfo("Daemon", "开始手柄测试（观察模式，不屏蔽原始输入）: " + target->name);
    } else {
        std::string paths;
        for (const auto& node : target->nodes) {
            if (!paths.empty()) paths += ",";
            paths += node.path;
        }
        logInfo("Daemon", "开始映射: " + target->name + " [独占输入 ACTIVE " + std::to_string(acquire.status.grabbedNodes) +
                              "/" + std::to_string(acquire.status.requiredNodes) + " 节点: " + paths +
                              " 会话=" + activeSessionId + " 租约=" + std::to_string(heartbeatLease_.leaseMs()) + "ms]");
    }
    server_.pushEvent("MAPPING_STARTED", statusLocked());
    return true;
}

void DaemonApp::stopMappingLocked(bool emergency, const std::string& reason, bool emitEvents,
                                  bool preserveFailureState, const std::string& code) {
    if (!mappingActive_) {
        return;
    }
    mappingState_ = "STOPPING";

    // 1) 从 epoll 注销并停止定时器
    for (EvdevDevice* device : grabManager_.devices()) {
        if (device && device->fd() >= 0) {
            ::epoll_ctl(epollFd_, EPOLL_CTL_DEL, device->fd(), nullptr);
        }
    }
    struct itimerspec spec {};
    ::timerfd_settime(timerFd_, 0, &spec, nullptr);

    // 2) 停止映射引擎并释放全部虚拟键盘按键与鼠标按键
    engine_.reset();
    state_.releaseAll();
    uinput_.releaseAll();

    // 3) 释放所有实体输入节点的 EVIOCGRAB 并关闭输入 FD（RAII 统一管理）
    grabManager_.release();
    fdToDevice_.clear();

    mappingActive_ = false;
    observeOnly_ = false;
    calibrating_ = false;
    activeGroupId_.clear();
    heartbeatLease_.endSession();
    translator_.reset();
    lastStopReason_ = reason;
    lastStopCode_ = code;

    if (preserveFailureState) {
        mappingState_ = "FAILED";
    } else {
        mappingState_ = "STOPPED";
        lastIsolationFailure_ = nullptr;
    }

    // 若捕获复用了映射设备，随映射结束一起结束
    if (captureActive_ && !captureOwnsDevices_) {
        captureActive_ = false;
        captureDeadlineNs_ = 0;
        captureGroupId_.clear();
        captureNodeCounts_.clear();
        captureEvents_.clear();
    }

    logInfo("Daemon", std::string(emergency ? "紧急停止: " : "停止映射: ") + reason +
                          (code.empty() ? "" : " [" + code + "]"));
    if (emitEvents) {
        server_.pushEvent("MAPPING_STOPPED", {{"reason", reason}, {"emergency", emergency}, {"code", code}});
    }
}

bool DaemonApp::rebuildIsolationForActiveGroupLocked(const ControllerGroup& newGroup,
                                                     std::string& errorCode,
                                                     std::string& errorMessage) {
    if (!mappingActive_) {
        errorCode = "INVALID_STATE";
        errorMessage = "映射未运行";
        return false;
    }
    // 1) 注销旧 FD
    for (EvdevDevice* device : grabManager_.devices()) {
        if (device && device->fd() >= 0) {
            ::epoll_ctl(epollFd_, EPOLL_CTL_DEL, device->fd(), nullptr);
        }
    }
    // 2) 释放旧独占与输出（节点拓扑变化期间安全释放全部虚拟输入）
    engine_.reset();
    state_.releaseAll();
    uinput_.releaseAll();
    grabManager_.release();
    fdToDevice_.clear();

    // 3) 对新节点集合执行全有或全无独占
    const bool exclusive = !observeOnly_;
    GrabAcquireResult acquire = grabManager_.acquire(newGroup, exclusive);
    if (!acquire.ok) {
        lastIsolationFailure_ = isolationStatusToJson(acquire.status);
        setLastErrorLocked(Error::make(acquire.errorCode, "grab", "rebuild", acquire.errnoValue, acquire.errorMessage));
        errorCode = errorCodeName(acquire.errorCode);
        errorMessage = acquire.errorMessage;
        return false;
    }

    // 4) 注册新 FD
    std::vector<int> registeredFds;
    for (EvdevDevice* device : grabManager_.devices()) {
        if (!device || device->fd() < 0) continue;
        struct epoll_event ev {};
        ev.events = EPOLLIN;
        ev.data.fd = device->fd();
        if (::epoll_ctl(epollFd_, EPOLL_CTL_ADD, device->fd(), &ev) != 0) {
            const int err = errno;
            for (int fd : registeredFds) {
                ::epoll_ctl(epollFd_, EPOLL_CTL_DEL, fd, nullptr);
            }
            grabManager_.release();
            lastIsolationFailure_ = nullptr;
            errorCode = "INTERNAL_ERROR";
            errorMessage = "重新注册输入设备到 epoll 失败（errno=" + std::to_string(err) + "）";
            setLastErrorLocked(Error::make(ErrorCode::INTERNAL_ERROR, "daemon", "rebuild-epoll", err, errorMessage));
            return false;
        }
        registeredFds.push_back(device->fd());
        fdToDevice_[device->fd()] = device;
    }

    // 5) 重新绑定标准化器主节点并同步状态（不喂引擎，避免遗留按键误触发）
    const DeviceInfo* primary = &newGroup.nodes.front();
    for (const auto& node : newGroup.nodes) {
        if (node.path == newGroup.primaryPath) {
            primary = &node;
            break;
        }
    }
    translator_.setDevice(*primary);
    TranslatorOptions translatorOptions;
    if (engine_.hasProfile()) {
        translatorOptions.combinedTriggers = engine_.profile().settings.triggerMode == "combined";
    }
    translator_.setOptions(translatorOptions);
    for (EvdevDevice* device : grabManager_.devices()) {
        if (device && device->path() == primary->path) {
            std::vector<ControllerInput> synced;
            Error syncError;
            translator_.resync(*device, synced, &syncError, /*initialSync=*/true);
            break;
        }
    }
    activeGroupId_ = newGroup.groupId;
    lastIsolationFailure_ = nullptr;
    logInfo("Daemon", "已重新建立独占: " + newGroup.groupId + " 节点 " +
                          std::to_string(acquire.status.grabbedNodes) + "/" + std::to_string(acquire.status.requiredNodes));
    return true;
}

void DaemonApp::mappingLoop() {
    constexpr int kMaxEvents = 16;
    struct epoll_event events[kMaxEvents];
    while (running_.load()) {
        const int n = ::epoll_wait(epollFd_, events, kMaxEvents, -1);
        if (n < 0) {
            if (errno == EINTR) continue;
            logError("Daemon", "epoll_wait 失败 errno=" + std::to_string(errno));
            break;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        const int64_t now = nowNs();
        bool deviceLost = false;
        for (int i = 0; i < n; ++i) {
            const int fd = events[i].data.fd;
            if (fd == controlFd_) {
                uint64_t value = 0;
                while (::read(controlFd_, &value, sizeof(value)) > 0) {
                }
            } else if (fd == timerFd_) {
                uint64_t expirations = 0;
                while (::read(timerFd_, &expirations, sizeof(expirations)) > 0) {
                }
                processTickLocked(now);
            } else {
                auto it = fdToDevice_.find(fd);
                if (it != fdToDevice_.end() && mappingActive_) {
                    std::vector<input_event> raw;
                    Error error;
                    const EvdevDevice::ReadResult result = it->second->readEvents(raw, &error);
                    if (result == EvdevDevice::ReadResult::Events) {
                        handleInputEventBatch(raw, *it->second);
                    } else if (result == EvdevDevice::ReadResult::Disconnected ||
                               result == EvdevDevice::ReadResult::Error) {
                        if (!error.ok()) {
                            setLastErrorLocked(error);
                        }
                        deviceLost = true;
                        break;
                    }
                    continue;
                }
                // 非映射状态下的输入捕获读取
                if (captureActive_) {
                    auto cit = captureFdMap_.find(fd);
                    if (cit != captureFdMap_.end()) {
                        std::vector<input_event> raw;
                        Error error;
                        const EvdevDevice::ReadResult result = cit->second->readEvents(raw, &error);
                        if (result == EvdevDevice::ReadResult::Events) {
                            for (const auto& ev : raw) {
                                recordRawEventLocked(ev, nowNs(), cit->second, true);
                            }
                        } else if (result == EvdevDevice::ReadResult::Disconnected ||
                                   result == EvdevDevice::ReadResult::Error) {
                            logWarn("Daemon", "输入捕获节点断开: " + cit->second->path());
                            ::epoll_ctl(epollFd_, EPOLL_CTL_DEL, fd, nullptr);
                            captureFdMap_.erase(cit);
                        }
                    }
                }
            }
        }
        if (deviceLost && mappingActive_) {
            logWarn("Daemon", "输入设备读取失败或已断开，自动停止映射并释放所有输出");
            stopMappingLocked(false, "手柄设备已断开，映射已自动停止", true, false, "INPUT_NODE_DISCONNECTED");
            server_.pushEvent("ENGINE_ERROR", {{"code", "INPUT_NODE_DISCONNECTED"},
                                                {"message", "手柄设备已断开，映射已自动停止"}});
        }
    }
}

void DaemonApp::handleInputEventBatch(const std::vector<input_event>& events, EvdevDevice& device) {
    for (const auto& ev : events) {
        const int64_t now = nowNs();
        recordRawEventLocked(ev, now, &device, captureActive_);
        if (ev.type == EV_SYN) {
            if (ev.code == SYN_DROPPED) {
                // 事件队列溢出：重新同步该设备按键/轴状态，防止状态不一致
                std::vector<ControllerInput> resynced;
                Error error;
                if (translator_.resync(device, resynced, &error)) {
                    if (!observeOnly_) {
                        for (const auto& input : resynced) {
                            engine_.onInputEvent(input, now);
                        }
                    }
                } else {
                    logWarn("Daemon", "SYN_DROPPED 恢复失败: " + error.toString());
                }
            }
            continue;
        }
        std::vector<ControllerInput> inputs;
        translator_.translate(ev, now, inputs);
        if (options_.verbose) {
            for (const auto& input : inputs) {
                traceInputLocked(device, input);
            }
        }
        if (observeOnly_) {
            continue;
        }
        for (const auto& input : inputs) {
            engine_.onInputEvent(input, now);
        }
    }
}

void DaemonApp::traceInputLocked(const EvdevDevice& device, const ControllerInput& input) const {
    char normalized[32];
    std::snprintf(normalized, sizeof(normalized), "%.4f", input.normalizedValue);
    const std::string message = "t=" + std::to_string(input.timestampNs) + " group=" + activeGroupId_ +
                                " device=" + device.path() + " name=" + nameForPathLocked(device.path()) +
                                " kind=" + kindName(input.kind) + " code=" + input.sourceName +
                                " raw=" + std::to_string(input.rawValue) + " normalized=" + normalized +
                                " pressed=" + (input.pressed ? "1" : "0");
    logDebug("InputTrace", message);
}

void DaemonApp::processTickLocked(int64_t nowNs) {
    // 输入捕获到期自动结束（不依赖映射是否运行）
    if (captureActive_ && captureDeadlineNs_ > 0 && nowNs >= captureDeadlineNs_) {
        lastCaptureResult_ = stopCaptureLocked();
        logInfo("Daemon", "输入捕获已到期并自动结束");
    }
    if (!mappingActive_) {
        return;
    }
    if (!observeOnly_) {
        engine_.tick(nowNs);
    }
    // 会话租约：使用 CLOCK_BOOTTIME（跨深度休眠计时）检查 Service 心跳，超时后安全停止。
    if (heartbeatLease_.active()) {
        const int64_t nowBoot = boottimeNs();
        if (heartbeatLease_.expired(nowBoot)) {
            const int64_t leaseMs = heartbeatLease_.leaseMs();
            logWarn("Daemon", "应用心跳租约超时（" + std::to_string(leaseMs) + "ms），进入安全停止状态");
            stopMappingLocked(false, "Daemon 心跳租约超时，映射已安全停止", true, false, "DAEMON_HEARTBEAT_TIMEOUT");
            server_.pushEvent("ENGINE_ERROR", {{"code", "DAEMON_HEARTBEAT_TIMEOUT"},
                                                {"message", "Daemon 心跳租约超时，映射已安全停止"}});
            return;
        }
    }
    publishInputStateLocked(nowNs);
}

void DaemonApp::publishInputStateLocked(int64_t nowNs) {
    if (server_.subscribedCount() <= 0) {
        return;
    }
    // 状态推送限频 20Hz，避免高频刷新拖慢输入循环
    if (nowNs - lastInputPushNs_ < 50 * kMsToNs) {
        return;
    }
    lastInputPushNs_ = nowNs;
    server_.pushEvent("INPUT_STATE_CHANGED", inputStateLocked());
}

void DaemonApp::onDevicesChanged(const std::vector<ControllerGroup>& groups,
                                 const std::vector<std::string>& added,
                                 const std::vector<std::string>& removed) {
    std::lock_guard<std::mutex> lock(mutex_);
    groups_ = groups;
    for (const auto& id : added) {
        const ControllerGroup* group = DeviceManager::findGroup(groups_, id);
        if (group) {
            logInfo("Daemon", "手柄已连接: " + group->name + " (" + group->transport + ") 节点数=" +
                                  std::to_string(group->nodes.size()));
            server_.pushEvent("DEVICE_CONNECTED", groupToJsonLocked(*group));
        }
    }
    for (const auto& id : removed) {
        logInfo("Daemon", "手柄已断开: " + id);
        server_.pushEvent("DEVICE_DISCONNECTED", {{"groupId", id}});
        if (selectedGroupId_ == id) {
            selectedGroupId_.clear();
        }
    }
    if (selectedGroupId_.empty() && !groups_.empty()) {
        selectedGroupId_ = groups_.front().groupId;
    }
    // 独立捕获模式下，捕获的控制器组消失则结束捕获
    if (captureActive_ && captureOwnsDevices_ && !captureGroupId_.empty() &&
        DeviceManager::findGroup(groups_, captureGroupId_) == nullptr) {
        lastCaptureResult_ = stopCaptureLocked();
    }
    if (!mappingActive_ || activeGroupId_.empty()) {
        return;
    }
    const ControllerGroup* updated = DeviceManager::findGroup(groups_, activeGroupId_);
    if (updated == nullptr) {
        logWarn("Daemon", "活动手柄已断开，自动停止映射并释放所有输出");
        stopMappingLocked(false, "手柄设备已断开，映射已自动停止", true, false, "INPUT_NODE_DISCONNECTED");
        server_.pushEvent("ENGINE_ERROR", {{"code", "INPUT_NODE_DISCONNECTED"},
                                            {"message", "手柄设备已断开，映射已自动停止"}});
        return;
    }
    // 检查活动手柄的输入节点集合是否变化（新节点出现 / 节点被重新创建 / event 编号变化）
    std::vector<std::string> currentPaths = grabManager_.nodePaths();
    std::vector<std::string> newPaths;
    newPaths.reserve(updated->nodes.size());
    for (const auto& node : updated->nodes) {
        newPaths.push_back(node.path);
    }
    std::sort(currentPaths.begin(), currentPaths.end());
    std::sort(newPaths.begin(), newPaths.end());
    if (currentPaths == newPaths) {
        return;
    }
    logWarn("Daemon", "活动手柄输入节点发生变化（旧 " + std::to_string(currentPaths.size()) + " 个，新 " +
                          std::to_string(newPaths.size()) + " 个），重新建立独占…");
    std::string errorCode;
    std::string errorMessage;
    if (!rebuildIsolationForActiveGroupLocked(*updated, errorCode, errorMessage)) {
        logError("Daemon", "重新建立独占失败: " + errorMessage);
        stopMappingLocked(false, "手柄输入节点发生变化，独占重建失败，映射已停止", true,
                          /*preserveFailureState=*/true, errorCode);
        server_.pushEvent("ENGINE_ERROR", {{"code", errorCode}, {"message", errorMessage}});
    }
}

void DaemonApp::recordRawEventLocked(const input_event& ev, int64_t timestampNs, EvdevDevice* device, bool capture) {
    if (ev.type != EV_KEY && ev.type != EV_ABS && !(ev.type == EV_SYN && ev.code == SYN_DROPPED)) {
        return;
    }
    RawEventRecord record;
    record.timestampNs = timestampNs;
    record.type = ev.type;
    record.code = ev.code;
    record.value = ev.value;
    if (device != nullptr) {
        record.devicePath = device->path();
        record.deviceName = nameForPathLocked(record.devicePath);
        record.groupId = groupIdForPathLocked(record.devicePath);
    }
    rawEvents_.push_back(record);
    while (rawEvents_.size() > kMaxRawEvents) {
        rawEvents_.pop_front();
    }
    if (capture) {
        captureNodeCounts_[record.devicePath] += 1;
        captureEvents_.push_back(record);
        while (captureEvents_.size() > kMaxCaptureEvents) {
            captureEvents_.pop_front();
        }
    }
}

std::string DaemonApp::nameForPathLocked(const std::string& path) const {
    for (const auto& group : groups_) {
        for (const auto& node : group.relatedNodes) {
            if (node.path == path) return node.name;
        }
    }
    return {};
}

std::string DaemonApp::groupIdForPathLocked(const std::string& path) const {
    for (const auto& group : groups_) {
        for (const auto& node : group.relatedNodes) {
            if (node.path == path) return group.groupId;
        }
    }
    if (!activeGroupId_.empty()) return activeGroupId_;
    if (!captureGroupId_.empty()) return captureGroupId_;
    return {};
}

json DaemonApp::rawEventToJson(const RawEventRecord& record) const {
    json j;
    j["timestampNs"] = record.timestampNs;
    j["type"] = record.type;
    j["typeName"] = eventTypeName(record.type);
    j["code"] = record.code;
    j["codeName"] = eventCodeName(record.type, record.code);
    j["value"] = record.value;
    j["devicePath"] = record.devicePath;
    j["deviceName"] = record.deviceName;
    j["groupId"] = record.groupId;
    return j;
}

// ---------------------- 输入捕获（诊断） ----------------------

bool DaemonApp::startCaptureLocked(const std::string& groupId, int durationMs, json& out,
                                   std::string& errorCode, std::string& errorMessage) {
    if (captureActive_) {
        errorCode = "INVALID_STATE";
        errorMessage = "已有进行中的输入捕获";
        return false;
    }
    const ControllerGroup* group = nullptr;
    if (!groupId.empty()) {
        group = DeviceManager::findGroup(groups_, groupId);
        if (group == nullptr) {
            errorCode = "CONTROLLER_GROUP_NOT_FOUND";
            errorMessage = "指定的控制器组不存在: " + groupId;
            return false;
        }
    } else if (mappingActive_ && !activeGroupId_.empty()) {
        group = DeviceManager::findGroup(groups_, activeGroupId_);
    }
    if (group == nullptr && !selectedGroupId_.empty()) {
        group = DeviceManager::findGroup(groups_, selectedGroupId_);
    }
    if (group == nullptr && !groups_.empty()) {
        group = &groups_.front();
    }
    if (group == nullptr) {
        errorCode = "CONTROLLER_GROUP_NOT_FOUND";
        errorMessage = "没有可捕获的手柄控制器组";
        return false;
    }

    const int64_t now = nowNs();
    captureGroupId_ = group->groupId;
    captureStartedNs_ = now;
    captureDeadlineNs_ = now + static_cast<int64_t>(durationMs) * kMsToNs;
    captureNodeCounts_.clear();
    captureEvents_.clear();

    if (mappingActive_ && group->groupId == activeGroupId_) {
        // 复用映射活动设备（已独占）进行捕获，不额外打开 FD
        captureOwnsDevices_ = false;
        captureActive_ = true;
        for (EvdevDevice* device : grabManager_.devices()) {
            if (device) captureNodeCounts_[device->path()] = 0;
        }
        out = captureResultLocked(false);
        return true;
    }

    // 独立捕获：打开该组全部输入节点（含 relatedNodes，便于确认事件实际来源），不独占（诊断用途）
    std::vector<const DeviceInfo*> nodes;
    std::set<std::string> seen;
    for (const auto& node : group->nodes) {
        if (seen.insert(node.path).second) nodes.push_back(&node);
    }
    for (const auto& node : group->relatedNodes) {
        if (seen.insert(node.path).second) nodes.push_back(&node);
    }
    captureDevices_.clear();
    captureFdMap_.clear();
    for (const DeviceInfo* node : nodes) {
        auto device = std::make_unique<EvdevDevice>();
        Error error;
        if (!device->open(node->path, &error)) {
            logWarn("Daemon", "输入捕获跳过无法打开的节点 " + node->path + ": " + error.toString());
            continue;
        }
        struct epoll_event ev {};
        ev.events = EPOLLIN;
        ev.data.fd = device->fd();
        if (::epoll_ctl(epollFd_, EPOLL_CTL_ADD, device->fd(), &ev) != 0) {
            logWarn("Daemon", "输入捕获注册 epoll 失败: " + node->path);
            device->close();
            continue;
        }
        captureFdMap_[device->fd()] = device.get();
        captureNodeCounts_[node->path] = 0;
        captureDevices_.push_back(std::move(device));
    }
    if (captureDevices_.empty()) {
        captureGroupId_.clear();
        captureDeadlineNs_ = 0;
        captureNodeCounts_.clear();
        errorCode = "INPUT_NODE_OPEN_FAILED";
        errorMessage = "无法打开该手柄组的任何输入节点";
        return false;
    }
    captureOwnsDevices_ = true;
    captureActive_ = true;
    if (!mappingActive_) {
        // 以 100ms 周期驱动 timerfd，检查捕获截止时间
        struct itimerspec spec {};
        spec.it_interval.tv_nsec = 100 * kMsToNs;
        spec.it_value.tv_nsec = 100 * kMsToNs;
        ::timerfd_settime(timerFd_, 0, &spec, nullptr);
    }
    out = captureResultLocked(false);
    return true;
}

json DaemonApp::captureResultLocked(bool includeEvents) const {
    json j;
    j["groupId"] = captureGroupId_.empty() ? json(nullptr) : json(captureGroupId_);
    j["active"] = captureActive_;
    j["startedNs"] = captureStartedNs_;
    json counts = json::object();
    for (const auto& entry : captureNodeCounts_) {
        counts[entry.first] = entry.second;
    }
    j["nodeCounts"] = counts;
    if (includeEvents) {
        json events = json::array();
        for (const auto& record : captureEvents_) {
            events.push_back(rawEventToJson(record));
        }
        j["events"] = events;
    }
    return j;
}

json DaemonApp::stopCaptureLocked() {
    json result = captureResultLocked(true);
    result["active"] = false;
    if (captureOwnsDevices_) {
        for (const auto& entry : captureFdMap_) {
            if (entry.first >= 0) {
                ::epoll_ctl(epollFd_, EPOLL_CTL_DEL, entry.first, nullptr);
            }
        }
        for (auto& device : captureDevices_) {
            if (device) device->close();
        }
        captureDevices_.clear();
        captureFdMap_.clear();
        if (!mappingActive_) {
            struct itimerspec spec {};
            ::timerfd_settime(timerFd_, 0, &spec, nullptr);
        }
    }
    captureActive_ = false;
    captureOwnsDevices_ = false;
    captureDeadlineNs_ = 0;
    captureGroupId_.clear();
    captureNodeCounts_.clear();
    captureEvents_.clear();
    return result;
}

// ---------------------- 隔离状态与输入审计 JSON ----------------------

json DaemonApp::isolationStatusToJson(const IsolationStatus& status) const {
    json j;
    j["mode"] = status.mode;
    j["state"] = isolationStateName(status.state);
    j["controllerGroupId"] = status.controllerGroupId.empty() ? json(nullptr) : json(status.controllerGroupId);
    j["requiredNodes"] = status.requiredNodes;
    j["grabbedNodes"] = status.grabbedNodes;
    json failed = json::array();
    for (const auto& node : status.failedNodes) {
        failed.push_back({{"path", node.path},
                          {"name", node.name},
                          {"errno", node.errnoValue},
                          {"error", node.error},
                          {"state", node.state}});
    }
    j["failedNodes"] = failed;
    json nodes = json::array();
    for (const auto& node : status.nodes) {
        nodes.push_back({{"path", node.path},
                         {"name", node.name},
                         {"required", node.required},
                         {"grabbed", node.grabbed},
                         {"state", node.state},
                         {"errno", node.errnoValue},
                         {"error", node.error}});
    }
    j["nodes"] = nodes;
    return j;
}

json DaemonApp::isolationJsonLocked() const {
    const IsolationStatus status = grabManager_.status();
    if (!mappingActive_ && status.state == IsolationState::Idle && mappingState_ == "FAILED" &&
        !lastIsolationFailure_.is_null()) {
        return lastIsolationFailure_;
    }
    return isolationStatusToJson(status);
}

json DaemonApp::auditNodeToJson(const DeviceInfo& info,
                                const ControllerGroup* group,
                                bool selectedForGrab,
                                const std::string& grabState) const {
    json j;
    j["eventPath"] = info.path;
    j["deviceName"] = info.name;
    j["busType"] = info.transport();
    j["busTypeCode"] = info.bustype;
    j["vendorId"] = hexId(info.vendor);
    j["productId"] = hexId(info.product);
    j["phys"] = info.phys;
    j["uniq"] = info.uniq;
    j["sysfsPath"] = info.sysfsPath;
    j["sysfsParent"] = info.sysfsParent;
    json evTypes = json::array();
    for (uint16_t type : info.evTypes) {
        evTypes.push_back(eventTypeName(type));
    }
    j["eventTypes"] = evTypes;
    json keys = json::array();
    for (uint16_t key : info.keys) {
        keys.push_back(canonicalOrKeyName(key));
    }
    j["keyCapabilities"] = keys;
    json axes = json::array();
    for (uint16_t axis : info.absAxes) {
        const std::string name = canonicalAxisName(axis);
        axes.push_back(name.empty() ? ("ABS_" + std::to_string(axis)) : name);
    }
    j["absCapabilities"] = axes;
    j["gamepadCandidate"] = DeviceClassifier::isGamepadInputNode(info);
    j["controllerGroupId"] = group != nullptr ? group->groupId : std::string();
    j["selectedForGrab"] = selectedForGrab;
    j["grabState"] = grabState;
    j["isVirtual"] = info.isVirtual();
    j["isJoyBridgeVirtual"] = DeviceClassifier::isJoyBridgeVirtual(info);
    return j;
}

json DaemonApp::buildInputAuditJson(const std::vector<DeviceInfo>& devices,
                                    const std::vector<ControllerGroup>& groups) const {
    // 路径 → 组与是否属于需要独占的节点集合
    std::map<std::string, const ControllerGroup*> nodeToGroup;
    std::map<std::string, bool> nodeSelected;
    for (const auto& group : groups) {
        for (const auto& node : group.relatedNodes) {
            nodeToGroup[node.path] = &group;
            nodeSelected[node.path] = false;
        }
        for (const auto& node : group.nodes) {
            nodeToGroup[node.path] = &group;
            nodeSelected[node.path] = true;
        }
    }
    const IsolationStatus isolation = grabManager_.status();
    std::map<std::string, std::string> grabStates;
    for (const auto& node : isolation.nodes) {
        grabStates[node.path] = node.state;
    }

    json audit = json::array();
    for (const auto& info : devices) {
        const ControllerGroup* group = nullptr;
        auto git = nodeToGroup.find(info.path);
        if (git != nodeToGroup.end()) {
            group = git->second;
        }
        const bool selectedForGrab = nodeSelected[info.path] && !DeviceClassifier::isJoyBridgeVirtual(info);
        std::string grabState = "NOT_ACTIVE";
        if (DeviceClassifier::isJoyBridgeVirtual(info)) {
            grabState = "EXCLUDED_VIRTUAL";
        } else {
            auto sit = grabStates.find(info.path);
            if (sit != grabStates.end()) {
                grabState = sit->second;
            } else if (selectedForGrab) {
                grabState = "NOT_GRABBED";
            }
        }
        audit.push_back(auditNodeToJson(info, group, selectedForGrab, grabState));
    }
    return audit;
}

// ---------------------- 状态 JSON ----------------------

json DaemonApp::inputStateLocked() const {
    const InputStateSnapshot& snapshot = translator_.snapshot();
    json j;
    json buttons = json::object();
    for (const auto& entry : snapshot.buttons) {
        buttons[entry.first] = entry.second;
    }
    json axes = json::object();
    for (const auto& entry : snapshot.axes) {
        axes[entry.first] = entry.second;
    }
    j["buttons"] = buttons;
    j["axes"] = axes;
    j["leftTrigger"] = snapshot.leftTrigger;
    j["rightTrigger"] = snapshot.rightTrigger;
    j["hatX"] = snapshot.hatX;
    j["hatY"] = snapshot.hatY;
    j["timestampNs"] = snapshot.timestampNs;
    j["mappingActive"] = mappingActive_;
    j["observeOnly"] = observeOnly_;
    j["mappingState"] = mappingState_;
    j["calibrating"] = calibrating_;
    return j;
}

json DaemonApp::groupToJsonLocked(const ControllerGroup& group) const {
    json j;
    j["groupId"] = group.groupId;
    j["name"] = group.name;
    j["busType"] = group.bus;
    j["transport"] = group.transport;
    j["vendorId"] = group.vendor;
    j["productId"] = group.product;
    j["phys"] = group.phys;
    j["uniq"] = group.uniq;
    j["sysfsParent"] = group.sysfsParent;
    j["primaryPath"] = group.primaryPath;
    j["connected"] = true;
    j["isActive"] = (group.groupId == activeGroupId_);
    j["isSelected"] = (group.groupId == selectedGroupId_);
    j["requiredNodeCount"] = group.nodes.size();
    json nodes = json::array();
    json keys = json::array();
    json absAxes = json::array();
    for (const auto& node : group.nodes) {
        json nodeJson;
        nodeJson["path"] = node.path;
        nodeJson["name"] = node.name;
        nodeJson["phys"] = node.phys;
        nodeJson["uniq"] = node.uniq;
        nodeJson["sysfsPath"] = node.sysfsPath;
        nodeJson["sysfsParent"] = node.sysfsParent;
        nodeJson["busType"] = node.bustype;
        nodeJson["vendorId"] = node.vendor;
        nodeJson["productId"] = node.product;
        nodeJson["version"] = node.version;
        nodeJson["capabilityFingerprint"] = node.capabilityFingerprint();
        nodeJson["gamepadCandidate"] = true;
        nodeJson["selectedForGrab"] = true;
        json nodeKeys = json::array();
        for (uint16_t key : node.keys) {
            const std::string canonical = canonicalButtonName(key);
            if (!canonical.empty()) {
                nodeKeys.push_back(canonical);
                keys.push_back(canonical);
            }
        }
        nodeJson["buttons"] = nodeKeys;
        json nodeAbs = json::array();
        for (uint16_t axis : node.absAxes) {
            const std::string axisName = canonicalAxisName(axis);
            auto infoIt = node.absInfo.find(axis);
            json axisJson;
            axisJson["code"] = axis;
            axisJson["name"] = axisName.empty() ? ("ABS_" + std::to_string(axis)) : axisName;
            if (infoIt != node.absInfo.end()) {
                axisJson["min"] = infoIt->second.minimum;
                axisJson["max"] = infoIt->second.maximum;
                axisJson["value"] = infoIt->second.value;
                axisJson["flat"] = infoIt->second.flat;
            }
            nodeAbs.push_back(axisJson);
            if (!axisName.empty()) {
                absAxes.push_back(axisJson);
            }
        }
        nodeJson["absAxes"] = nodeAbs;
        nodes.push_back(nodeJson);
    }
    j["nodes"] = nodes;
    j["buttons"] = keys;
    j["absAxes"] = absAxes;
    // 同物理父设备下的其他输入节点（仅审计/捕获，不参与独占）
    json related = json::array();
    for (const auto& node : group.relatedNodes) {
        related.push_back({{"path", node.path},
                           {"name", node.name},
                           {"sysfsParent", node.sysfsParent},
                           {"gamepadCandidate", DeviceClassifier::isGamepadInputNode(node)},
                           {"selectedForGrab", false}});
    }
    j["relatedNodes"] = related;
    return j;
}

json DaemonApp::statusLocked() const {
    json j;
    j["daemonVersion"] = kJoyBridgeVersion;
    j["protocolVersion"] = Protocol::kVersion;
    j["running"] = true;
    j["mappingActive"] = mappingActive_;
    j["observeOnly"] = observeOnly_;
    j["exclusive"] = mappingActive_ && !observeOnly_;
    j["mappingState"] = mappingState_;
    j["inputIsolation"] = isolationJsonLocked();
    j["profileLoaded"] = engine_.hasProfile();
    if (engine_.hasProfile()) {
        j["profileId"] = engine_.profile().profileId;
        j["profileName"] = engine_.profile().name;
    } else {
        j["profileId"] = nullptr;
        j["profileName"] = nullptr;
    }
    j["selectedDevice"] = selectedGroupId_.empty() ? json(nullptr) : json(selectedGroupId_);
    j["activeDevice"] = activeGroupId_.empty() ? json(nullptr) : json(activeGroupId_);
    j["activeDeviceName"] = nullptr;
    if (!activeGroupId_.empty()) {
        const ControllerGroup* group = DeviceManager::findGroup(groups_, activeGroupId_);
        if (group) {
            j["activeDeviceName"] = group->name;
        }
    }
    j["deviceCount"] = groups_.size();
    j["uinput"] = {{"keyboard", uinput_.keyboardReady()}, {"mouse", uinput_.mouseReady()}};
    j["socketName"] = options_.socketName;
    j["connectedClients"] = server_.connectionCount();
    const int64_t nowBoot = boottimeNs();
    j["leaseMs"] = heartbeatLease_.leaseMs();
    j["leaseRemainingMs"] = heartbeatLease_.remainingMs(nowBoot);
    j["sessionId"] = heartbeatLease_.active() ? json(heartbeatLease_.sessionId()) : json(nullptr);
    j["heartbeatType"] = heartbeatLease_.active() ? json(heartbeatLease_.heartbeatType()) : json(nullptr);
    j["heartbeatAcceptedCount"] = heartbeatLease_.acceptedCount();
    j["heartbeatRejectedCount"] = heartbeatLease_.rejectedCount();
    j["lastHeartbeatAgeMs"] = heartbeatLease_.lastHeartbeatAgeMs(nowBoot);
    j["heartbeatSequence"] = heartbeatLease_.lastSequence();
    j["lastStopReason"] = lastStopReason_.empty() ? json(nullptr) : json(lastStopReason_);
    j["lastStopCode"] = lastStopCode_.empty() ? json(nullptr) : json(lastStopCode_);
    j["uptimeMs"] = (nowBoot - daemonStartNs_) / kMsToNs;
    j["serverBootTimeMs"] = nowBoot / kMsToNs;
    j["heldKeys"] = state_.heldKeyCount();
    j["heldMouseButtons"] = state_.heldMouseButtonCount();
    if (lastError_.ok()) {
        j["lastError"] = nullptr;
    } else {
        j["lastError"] = {{"code", errorCodeName(lastError_.code)},
                          {"errno", lastError_.err},
                          {"module", lastError_.module},
                          {"operation", lastError_.operation},
                          {"message", lastError_.message},
                          {"timestampNs", lastError_.timestampNs}};
    }
    return j;
}

// ---------------------- IPC 指令处理 ----------------------

SocketResponse DaemonApp::handleRequest(const SocketRequest& request) {
    if (request.command == "PING") {
        return SocketResponse::success({{"pong", true}, {"version", Protocol::kVersion}, {"daemonVersion", kJoyBridgeVersion}});
    }
    if (request.command == "HEARTBEAT") {
        std::lock_guard<std::mutex> lock(mutex_);
        std::string sessionId;
        if (request.data.contains("sessionId") && request.data["sessionId"].is_string()) {
            sessionId = request.data["sessionId"].get<std::string>();
        }
        int64_t sequence = 0;
        if (request.data.contains("sequence") && request.data["sequence"].is_number_integer()) {
            sequence = request.data["sequence"].get<int64_t>();
        }
        const bool resetSequence = request.data.value("resetSequence", false);
        const std::string heartbeatType = request.data.value("heartbeatType", std::string("SERVICE_OWNER"));
        const int64_t nowBoot = boottimeNs();
        const HeartbeatLease::Result result =
            heartbeatLease_.heartbeat(sessionId, sequence, resetSequence, heartbeatType, nowBoot);
        if (result == HeartbeatLease::Result::NotActive) {
            // 当前没有活动映射：不刷新任何租约，明确返回 accepted=false 供客户端触发恢复
            return SocketResponse::success({{"accepted", false},
                                            {"mappingActive", mappingActive_},
                                            {"mappingState", mappingState_},
                                            {"leaseMs", 0},
                                            {"leaseRemainingMs", 0},
                                            {"sessionId", nullptr},
                                            {"heartbeatSequence", 0},
                                            {"serverBootTimeMs", nowBoot / kMsToNs}});
        }
        if (result != HeartbeatLease::Result::Accepted) {
            const char* code = result == HeartbeatLease::Result::OutOfOrder ? "HEARTBEAT_OUT_OF_ORDER"
                                                                             : "MAPPING_SESSION_EXPIRED";
            const std::string message = result == HeartbeatLease::Result::OutOfOrder
                                            ? "心跳序号未递增（旧连接重放或乱序）"
                                            : (result == HeartbeatLease::Result::InvalidSession
                                                   ? "心跳缺少当前映射会话的 sessionId"
                                                   : "心跳会话与当前映射会话不匹配");
            SocketResponse failure = SocketResponse::failure(code, message);
            failure.data = {{"accepted", false},
                            {"mappingActive", mappingActive_},
                            {"mappingState", mappingState_},
                            {"leaseMs", heartbeatLease_.leaseMs()},
                            {"leaseRemainingMs", heartbeatLease_.remainingMs(nowBoot)},
                            {"sessionId", heartbeatLease_.sessionId()},
                            {"heartbeatSequence", heartbeatLease_.lastSequence()}};
            return failure;
        }
        return SocketResponse::success({{"accepted", true},
                                        {"sessionId", heartbeatLease_.sessionId()},
                                        {"leaseMs", heartbeatLease_.leaseMs()},
                                        {"leaseRemainingMs", heartbeatLease_.remainingMs(nowBoot)},
                                        {"mappingActive", mappingActive_},
                                        {"mappingState", mappingState_},
                                        {"heartbeatSequence", heartbeatLease_.lastSequence()},
                                        {"serverBootTimeMs", nowBoot / kMsToNs}});
    }
    if (request.command == "GET_STATUS") return handleStatus();
    if (request.command == "LIST_DEVICES") return handleListDevices();
    if (request.command == "START_MAPPING") return handleStartMapping(request.data);
    if (request.command == "STOP_MAPPING") return handleStopMapping(false);
    if (request.command == "EMERGENCY_STOP") return handleStopMapping(true);
    if (request.command == "SELECT_DEVICE") return handleSelectDevice(request.data);
    if (request.command == "LOAD_PROFILE") return handleLoadProfile(request.data, false);
    if (request.command == "SAVE_PROFILE") return handleLoadProfile(request.data, true);
    if (request.command == "UPDATE_MAPPING") return handleLoadProfile(request.data, false);
    if (request.command == "SET_SENSITIVITY") {
        if (!request.data.contains("value") || !request.data["value"].is_number()) {
            return SocketResponse::failure("INVALID_ARGUMENT", "缺少数字参数 value");
        }
        const float value = request.data["value"].get<float>();
        if (value < 0.05f || value > 10.0f) {
            return SocketResponse::failure("INVALID_ARGUMENT", "灵敏度超出范围 [0.05, 10.0]");
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (!engine_.hasProfile()) {
            return SocketResponse::failure("CONFIG_INVALID", "尚未加载映射配置");
        }
        engine_.setSensitivity(value);
        return SocketResponse::success({{"sensitivity", engine_.profile().settings.sensitivity}});
    }
    if (request.command == "SET_DEADZONE") {
        if (!request.data.contains("value") || !request.data["value"].is_number()) {
            return SocketResponse::failure("INVALID_ARGUMENT", "缺少数字参数 value");
        }
        const float value = request.data["value"].get<float>();
        if (value < 0.0f || value > 0.9f) {
            return SocketResponse::failure("INVALID_ARGUMENT", "死区超出范围 [0.0, 0.9]");
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (!engine_.hasProfile()) {
            return SocketResponse::failure("CONFIG_INVALID", "尚未加载映射配置");
        }
        engine_.setDeadzone(value);
        return SocketResponse::success({{"deadzone", engine_.profile().settings.deadzone}});
    }
    if (request.command == "START_CALIBRATION") return handleCalibrationStart();
    if (request.command == "STOP_CALIBRATION") return handleCalibrationStop();
    if (request.command == "GET_DIAGNOSTICS") return handleDiagnostics();
    if (request.command == "GET_LOGS") return handleLogs(request.data);
    if (request.command == "GET_INPUT_STATE") return handleInputState();
    if (request.command == "GET_RAW_EVENTS") return handleRawEvents(request.data);
    if (request.command == "GET_INPUT_GROUPS") return handleGetInputGroups();
    if (request.command == "START_INPUT_CAPTURE") return handleStartInputCapture(request.data);
    if (request.command == "STOP_INPUT_CAPTURE") return handleStopInputCapture();
    if (request.command == "GET_INPUT_CAPTURE") return handleGetInputCapture();
    if (request.command == "SHUTDOWN") {
        SocketResponse response = handleStopMapping(false);
        requestShutdown();
        return response;
    }
    return SocketResponse::failure("UNKNOWN_COMMAND", "不支持的指令: " + request.command);
}

SocketResponse DaemonApp::handleStartMapping(const json& data) {
    bool observe = false;
    int leaseMs = options_.leaseMs;
    std::string sessionId;
    if (data.contains("observe") && data["observe"].is_boolean()) {
        observe = data["observe"].get<bool>();
    }
    if (data.contains("leaseMs") && data["leaseMs"].is_number_integer()) {
        leaseMs = data["leaseMs"].get<int>();
    }
    if (data.contains("sessionId") && data["sessionId"].is_string()) {
        sessionId = data["sessionId"].get<std::string>();
    }
    // 普通映射强制 EVIOCGRAB 独占：即使客户端传入 exclusive=false 也不会降级为非独占模式。
    // 观察模式仅允许通过 observe=true 由手柄测试页使用，不屏蔽原始输入。
    std::lock_guard<std::mutex> lock(mutex_);
    std::string errorCode;
    std::string errorMessage;
    if (!startMappingLocked(observe, leaseMs, sessionId, errorCode, errorMessage)) {
        SocketResponse response = SocketResponse::failure(errorCode, errorMessage);
        response.data = {{"errorCode", errorCode},
                         {"errorMessage", errorMessage},
                         {"mappingState", mappingState_},
                         {"inputIsolation", isolationJsonLocked()}};
        return response;
    }
    return SocketResponse::success(statusLocked());
}

SocketResponse DaemonApp::handleStopMapping(bool emergency) {
    std::lock_guard<std::mutex> lock(mutex_);
    stopMappingLocked(emergency, emergency ? "用户触发紧急停止" : "用户停止映射", true, false,
                      emergency ? "EMERGENCY_STOP" : "USER_STOP");
    return SocketResponse::success(statusLocked());
}

SocketResponse DaemonApp::handleSelectDevice(const json& data) {
    if (!data.contains("groupId") || !data["groupId"].is_string()) {
        return SocketResponse::failure("INVALID_ARGUMENT", "缺少字符串参数 groupId");
    }
    const std::string groupId = data["groupId"].get<std::string>();
    std::lock_guard<std::mutex> lock(mutex_);
    if (DeviceManager::findGroup(groups_, groupId) == nullptr) {
        return SocketResponse::failure("CONTROLLER_GROUP_NOT_FOUND", "指定手柄不存在或已断开");
    }
    selectedGroupId_ = groupId;
    return SocketResponse::success(statusLocked());
}

SocketResponse DaemonApp::handleLoadProfile(const json& data, bool save) {
    Profile profile;
    std::vector<std::string> errors;
    bool parsed = false;
    if (data.contains("profile") && data["profile"].is_object()) {
        parsed = ConfigLoader::parseJson(data["profile"], profile, errors);
    } else if (data.contains("profileJson") && data["profileJson"].is_string()) {
        parsed = ConfigLoader::parseString(data["profileJson"].get<std::string>(), profile, errors);
    } else {
        return SocketResponse::failure("INVALID_ARGUMENT", "缺少参数 profile（对象）或 profileJson（字符串）");
    }
    if (!parsed) {
        std::string joined;
        for (const auto& e : errors) {
            if (!joined.empty()) joined += "; ";
            joined += e;
        }
        return SocketResponse::failure("CONFIG_INVALID", joined);
    }

    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> loadErrors;
    if (!engine_.loadProfile(profile, loadErrors)) {
        std::string joined;
        for (const auto& e : loadErrors) {
            if (!joined.empty()) joined += "; ";
            joined += e;
        }
        return SocketResponse::failure("CONFIG_INVALID", joined);
    }
    // 配置切换时同步更新扳机模式并释放旧配置输出（engine_.loadProfile 内部已 reset；独占不受影响）
    TranslatorOptions translatorOptions;
    translatorOptions.combinedTriggers = profile.settings.triggerMode == "combined";
    translator_.setOptions(translatorOptions);
    if (save) {
        saveProfileFileLocked(profile);
    }
    logInfo("Daemon", "已加载配置: " + profile.profileId + " (" + profile.name + ")");
    server_.pushEvent("PROFILE_CHANGED", {{"profileId", profile.profileId}, {"name", profile.name}});
    return SocketResponse::success(statusLocked());
}

void DaemonApp::saveProfileFileLocked(const Profile& profile) {
    mkdirRecursive(options_.stateDir);
    const std::string path = options_.stateDir + "/current_profile.json";
    std::ofstream file(path, std::ios::trunc);
    if (!file.is_open()) {
        logWarn("Daemon", "保存配置文件失败: " + path);
        return;
    }
    file << ConfigLoader::toJson(profile).dump(2);
    logInfo("Daemon", "已保存配置文件: " + path);
}

SocketResponse DaemonApp::handleStatus() {
    std::lock_guard<std::mutex> lock(mutex_);
    return SocketResponse::success(statusLocked());
}

SocketResponse DaemonApp::handleListDevices() {
    std::lock_guard<std::mutex> lock(mutex_);
    json devices = json::array();
    for (const auto& group : groups_) {
        devices.push_back(groupToJsonLocked(group));
    }
    return SocketResponse::success({{"devices", devices},
                                    {"selectedDevice", selectedGroupId_.empty() ? json(nullptr) : json(selectedGroupId_)},
                                    {"activeDevice", activeGroupId_.empty() ? json(nullptr) : json(activeGroupId_)}});
}

SocketResponse DaemonApp::handleGetInputGroups() {
    // 设备与 sysfs 扫描不持锁执行，避免阻塞输入循环
    std::vector<DeviceInfo> allDevices = DeviceManager::scanAllDevices();
    std::vector<ControllerGroup> freshGroups = ControllerGroupScanner::scan(allDevices);
    std::lock_guard<std::mutex> lock(mutex_);
    json groupsJson = json::array();
    for (const auto& group : freshGroups) {
        groupsJson.push_back(groupToJsonLocked(group));
    }
    json result;
    result["groups"] = groupsJson;
    result["nodes"] = buildInputAuditJson(allDevices, freshGroups);
    result["isolation"] = isolationJsonLocked();
    result["mappingState"] = mappingState_;
    result["mappingActive"] = mappingActive_;
    result["observeOnly"] = observeOnly_;
    result["activeDevice"] = activeGroupId_.empty() ? json(nullptr) : json(activeGroupId_);
    result["selectedDevice"] = selectedGroupId_.empty() ? json(nullptr) : json(selectedGroupId_);
    return SocketResponse::success(result);
}

SocketResponse DaemonApp::handleStartInputCapture(const json& data) {
    std::string groupId;
    if (data.contains("groupId") && data["groupId"].is_string()) {
        groupId = data["groupId"].get<std::string>();
    }
    int durationMs = 5000;
    if (data.contains("durationMs") && data["durationMs"].is_number_integer()) {
        durationMs = std::clamp(data["durationMs"].get<int>(), 100, 60000);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    json out;
    std::string errorCode;
    std::string errorMessage;
    if (!startCaptureLocked(groupId, durationMs, out, errorCode, errorMessage)) {
        return SocketResponse::failure(errorCode, errorMessage);
    }
    logInfo("Daemon", "开始输入捕获: group=" + captureGroupId_ + " 时长=" + std::to_string(durationMs) + "ms 节点数=" +
                          std::to_string(captureNodeCounts_.size()));
    return SocketResponse::success(out);
}

SocketResponse DaemonApp::handleStopInputCapture() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!captureActive_) {
        if (!lastCaptureResult_.is_null()) {
            return SocketResponse::success(lastCaptureResult_);
        }
        return SocketResponse::failure("INVALID_STATE", "当前没有进行中的输入捕获");
    }
    lastCaptureResult_ = stopCaptureLocked();
    logInfo("Daemon", "输入捕获已停止");
    return SocketResponse::success(lastCaptureResult_);
}

SocketResponse DaemonApp::handleGetInputCapture() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (captureActive_) {
        return SocketResponse::success(captureResultLocked(true));
    }
    if (!lastCaptureResult_.is_null()) {
        return SocketResponse::success(lastCaptureResult_);
    }
    json empty;
    empty["active"] = false;
    empty["events"] = json::array();
    empty["nodeCounts"] = json::object();
    return SocketResponse::success(empty);
}

SocketResponse DaemonApp::handleDiagnostics() {
    // 采集系统/设备信息时不持有锁，避免阻塞输入处理
    json report = Diagnostics::collect(options_.socketName, false);
    std::vector<DeviceInfo> allDevices = DeviceManager::scanAllDevices();
    std::vector<ControllerGroup> freshGroups = ControllerGroupScanner::scan(allDevices);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        report["daemon"] = statusLocked();
        report["uinput"]["keyboard"] = uinput_.keyboardReady() ? "Ready" : "Not Ready";
        report["uinput"]["mouse"] = uinput_.mouseReady() ? "Ready" : "Not Ready";
        report["uinput"]["managedByDaemon"] = true;
        report["inputAudit"] = buildInputAuditJson(allDevices, freshGroups);
        json groupsJson = json::array();
        for (const auto& group : freshGroups) {
            groupsJson.push_back(groupToJsonLocked(group));
        }
        report["inputGroups"] = groupsJson;
    }
    return SocketResponse::success(report);
}

SocketResponse DaemonApp::handleLogs(const json& data) {
    int limit = 100;
    if (data.contains("limit") && data["limit"].is_number_integer()) {
        limit = std::clamp(data["limit"].get<int>(), 1, 500);
    }
    const auto entries = Logger::instance().recent(static_cast<size_t>(limit));
    json list = json::array();
    for (const auto& entry : entries) {
        list.push_back({{"timestampNs", entry.timestampNs},
                        {"level", logLevelName(entry.level)},
                        {"module", entry.module},
                        {"message", entry.message},
                        {"formatted", Logger::instance().formatEntry(entry)}});
    }
    return SocketResponse::success({{"entries", list}});
}

SocketResponse DaemonApp::handleInputState() {
    std::lock_guard<std::mutex> lock(mutex_);
    json state = inputStateLocked();
    json events = json::array();
    const size_t limit = std::min<size_t>(rawEvents_.size(), 30);
    for (size_t i = rawEvents_.size() - limit; i < rawEvents_.size(); ++i) {
        events.push_back(rawEventToJson(rawEvents_[i]));
    }
    state["rawEvents"] = events;
    return SocketResponse::success(state);
}

SocketResponse DaemonApp::handleRawEvents(const json& data) {
    int limit = 50;
    if (data.contains("limit") && data["limit"].is_number_integer()) {
        limit = std::clamp(data["limit"].get<int>(), 1, 200);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    json events = json::array();
    const size_t count = std::min<size_t>(rawEvents_.size(), static_cast<size_t>(limit));
    for (size_t i = rawEvents_.size() - count; i < rawEvents_.size(); ++i) {
        events.push_back(rawEventToJson(rawEvents_[i]));
    }
    return SocketResponse::success({{"events", events}, {"mappingActive", mappingActive_}});
}

SocketResponse DaemonApp::handleCalibrationStart() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!mappingActive_) {
        return SocketResponse::failure("INVALID_STATE", "请先开始手柄测试或映射，再进行摇杆校准");
    }
    translator_.beginCalibration();
    calibrating_ = true;
    return SocketResponse::success({{"calibrating", true}});
}

SocketResponse DaemonApp::handleCalibrationStop() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!calibrating_) {
        return SocketResponse::failure("INVALID_STATE", "当前没有进行中的校准");
    }
    std::map<std::string, AxisCalibrationData> calibration;
    translator_.finishCalibration(calibration);
    calibrating_ = false;
    json result = json::object();
    for (const auto& entry : calibration) {
        result[entry.first] = {{"centerOffset", entry.second.centerOffset},
                               {"scale", entry.second.scale},
                               {"invert", entry.second.invert}};
    }
    return SocketResponse::success({{"calibration", result}});
}

}  // namespace joybridge
