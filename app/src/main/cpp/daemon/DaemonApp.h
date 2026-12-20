#pragma once

#include <nlohmann/json.hpp>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "common/Error.h"
#include "daemon/HeartbeatLease.h"
#include "device/ControllerGroupGrabManager.h"
#include "device/DeviceManager.h"
#include "device/EvdevDevice.h"
#include "engine/MappingEngine.h"
#include "engine/StateManager.h"
#include "input/InputTranslator.h"
#include "ipc/SocketServer.h"
#include "output/UinputManager.h"

namespace joybridge {

struct DaemonOptions {
    std::string socketName = "joybridge-daemon-v1";
    std::vector<uid_t> allowedUids;
    std::string stateDir = "/data/local/tmp/joybridge";
    std::string profileFile;
    // 普通映射始终使用 EVIOCGRAB 独占；该字段保留用于 CLI 兼容（不再允许关闭映射独占）
    bool exclusive = true;
    // 应用心跳租约超时（默认 45 秒；Service 心跳 5 秒一次；过短会在待机/卡顿时误停映射）
    int leaseMs = HeartbeatLease::kDefaultLeaseMs;
    bool verbose = false;
};

class DaemonApp {
public:
    DaemonApp();
    ~DaemonApp();

    bool init(const DaemonOptions& options, Error* error = nullptr);
    int run();
    void requestShutdown();
    void setExternalStopFlag(std::atomic<bool>* flag) { externalStopFlag_ = flag; }

private:
    struct RawEventRecord {
        int64_t timestampNs = 0;
        uint16_t type = 0;
        uint16_t code = 0;
        int32_t value = 0;
        std::string devicePath;
        std::string deviceName;
        std::string groupId;
    };

    // IPC 指令处理
    SocketResponse handleRequest(const SocketRequest& request);
    SocketResponse handleStartMapping(const nlohmann::json& data);
    SocketResponse handleStopMapping(bool emergency);
    SocketResponse handleSelectDevice(const nlohmann::json& data);
    SocketResponse handleLoadProfile(const nlohmann::json& data, bool save);
    SocketResponse handleStatus();
    SocketResponse handleListDevices();
    SocketResponse handleDiagnostics();
    SocketResponse handleLogs(const nlohmann::json& data);
    SocketResponse handleInputState();
    SocketResponse handleRawEvents(const nlohmann::json& data);
    SocketResponse handleCalibrationStart();
    SocketResponse handleCalibrationStop();
    SocketResponse handleGetInputGroups();
    SocketResponse handleStartInputCapture(const nlohmann::json& data);
    SocketResponse handleStopInputCapture();
    SocketResponse handleGetInputCapture();

    // 映射生命周期（除特别说明外均在 mutex_ 持有时调用）
    bool startMappingLocked(bool observe, int leaseMs, const std::string& sessionId,
                            std::string& errorCode, std::string& errorMessage);
    bool acquireInstanceLock(Error* error);
    void releaseInstanceLock();
    void stopMappingLocked(bool emergency, const std::string& reason, bool emitEvents,
                           bool preserveFailureState = false, const std::string& code = "");
    bool rebuildIsolationForActiveGroupLocked(const ControllerGroup& newGroup,
                                              std::string& errorCode,
                                              std::string& errorMessage);
    void mappingLoop();
    void handleInputEventBatch(const std::vector<input_event>& events, EvdevDevice& device);
    void processTickLocked(int64_t nowNs);
    void publishInputStateLocked(int64_t nowNs);
    void onDevicesChanged(const std::vector<ControllerGroup>& groups,
                          const std::vector<std::string>& added,
                          const std::vector<std::string>& removed);
    bool groupMatchesProfileLocked(const ControllerGroup& group) const;
    void recordRawEventLocked(const input_event& ev, int64_t timestampNs, EvdevDevice* device, bool capture);
    void traceInputLocked(const EvdevDevice& device, const ControllerInput& input) const;
    void wakeMappingLoop();
    void setLastErrorLocked(const Error& error);

    // 输入捕获（诊断）
    bool startCaptureLocked(const std::string& groupId, int durationMs, nlohmann::json& out,
                            std::string& errorCode, std::string& errorMessage);
    nlohmann::json stopCaptureLocked();
    nlohmann::json captureResultLocked(bool includeEvents) const;

    // 状态与审计 JSON
    nlohmann::json isolationStatusToJson(const IsolationStatus& status) const;
    nlohmann::json isolationJsonLocked() const;
    nlohmann::json buildInputAuditJson(const std::vector<DeviceInfo>& devices,
                                       const std::vector<ControllerGroup>& groups) const;
    nlohmann::json auditNodeToJson(const DeviceInfo& info,
                                   const ControllerGroup* group,
                                   bool selectedForGrab,
                                   const std::string& grabState) const;
    nlohmann::json statusLocked() const;
    nlohmann::json inputStateLocked() const;
    nlohmann::json groupToJsonLocked(const ControllerGroup& group) const;
    nlohmann::json rawEventToJson(const RawEventRecord& record) const;
    std::string nameForPathLocked(const std::string& path) const;
    std::string groupIdForPathLocked(const std::string& path) const;
    void saveProfileFileLocked(const Profile& profile);

    DaemonOptions options_;
    std::mutex mutex_;
    std::atomic<bool> running_{false};
    std::atomic<bool> shutdownRequested_{false};
    std::atomic<bool>* externalStopFlag_ = nullptr;
    std::mutex shutdownMutex_;
    std::condition_variable shutdownCv_;

    // 注意成员构造顺序：output_ 依赖 uinput_，state_ 依赖 output_，engine_ 依赖 state_/output_
    UinputManager uinput_;
    UinputOutput output_{&uinput_};
    StateManager state_{&output_};
    MappingEngine engine_{&state_, &output_};
    InputTranslator translator_;
    DeviceManager deviceManager_;
    SocketServer server_;

    std::vector<ControllerGroup> groups_;
    std::string selectedGroupId_;
    std::string activeGroupId_;
    ControllerGroupGrabManager grabManager_;
    std::map<int, EvdevDevice*> fdToDevice_;

    bool mappingActive_ = false;
    bool observeOnly_ = false;
    std::string mappingState_ = "STOPPED";  // STOPPED / STARTING / RUNNING / STOPPING / FAILED
    bool calibrating_ = false;
    HeartbeatLease heartbeatLease_;
    std::string lastStopReason_;
    std::string lastStopCode_;
    int64_t mappingStartedNs_ = 0;
    int64_t daemonStartNs_ = 0;
    int64_t lastInputPushNs_ = 0;
    int instanceLockFd_ = -1;
    Error lastError_;
    nlohmann::json lastIsolationFailure_ = nullptr;
    std::deque<RawEventRecord> rawEvents_;

    // 输入捕获状态
    bool captureActive_ = false;
    bool captureOwnsDevices_ = false;  // true: 非映射状态下独立打开设备；false: 复用映射活动设备
    std::string captureGroupId_;
    int64_t captureStartedNs_ = 0;
    int64_t captureDeadlineNs_ = 0;
    std::vector<std::unique_ptr<EvdevDevice>> captureDevices_;
    std::map<int, EvdevDevice*> captureFdMap_;
    std::map<std::string, int> captureNodeCounts_;
    std::deque<RawEventRecord> captureEvents_;
    nlohmann::json lastCaptureResult_ = nullptr;

    std::thread mappingThread_;
    int epollFd_ = -1;
    int controlFd_ = -1;
    int timerFd_ = -1;
};

}  // namespace joybridge
