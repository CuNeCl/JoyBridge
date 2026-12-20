#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "common/Error.h"
#include "device/ControllerGroupScanner.h"
#include "device/EvdevDevice.h"

namespace joybridge {

enum class IsolationState { Idle, Discovering, Opening, Grabbing, Active, Failed, Releasing };

const char* isolationStateName(IsolationState state);

struct IsolationNodeStatus {
    std::string path;
    std::string name;
    bool required = true;
    bool grabbed = false;
    std::string state;  // NOT_ATTEMPTED / OPENED / GRABBED / FAILED / OBSERVE / RELEASED
    int errnoValue = 0;
    std::string error;
};

struct IsolationStatus {
    std::string mode = "EXCLUSIVE";  // EXCLUSIVE | OBSERVE
    IsolationState state = IsolationState::Idle;
    std::string controllerGroupId;
    int requiredNodes = 0;
    int grabbedNodes = 0;
    std::vector<IsolationNodeStatus> nodes;
    std::vector<IsolationNodeStatus> failedNodes;
};

struct GrabAcquireResult {
    bool ok = false;
    ErrorCode errorCode = ErrorCode::OK;
    int errnoValue = 0;
    std::string errorMessage;
    std::string failedPath;
    IsolationStatus status;
};

// 统一管理目标控制器组内全部输入节点：打开、EVIOCGRAB 独占、读取 FD、释放与失败回滚。
// 核心原则：
// 1. 全有或全无：只有全部必要节点独占成功才进入 Active，任何失败都回滚已抓取节点并关闭全部 FD；
// 2. 同一 EvdevDevice 的同一个 FD 用于 EVIOCGRAB 与 read（同一 evdev client）；
// 3. 只有 ioctl 实际返回成功后才将节点标记为 grabbed。
class ControllerGroupGrabManager {
public:
    ControllerGroupGrabManager() = default;
    ~ControllerGroupGrabManager();
    ControllerGroupGrabManager(const ControllerGroupGrabManager&) = delete;
    ControllerGroupGrabManager& operator=(const ControllerGroupGrabManager&) = delete;

    // exclusive=true：全节点 EVIOCGRAB；exclusive=false：观察模式（仅打开 FD，不独占）。
    GrabAcquireResult acquire(const ControllerGroup& group, bool exclusive = true);
    // 释放全部独占并关闭 FD；幂等。
    void release();

    bool isActive() const;
    IsolationStatus status() const;
    std::vector<EvdevDevice*> devices() const;
    std::vector<std::string> nodePaths() const;
    EvdevDevice* deviceAt(size_t index) const;

private:
    void rollbackLocked(bool releaseGrab);
    IsolationStatus statusLocked() const;

    mutable std::mutex mutex_;
    IsolationState state_ = IsolationState::Idle;
    std::string mode_ = "EXCLUSIVE";
    std::string groupId_;
    std::vector<std::unique_ptr<EvdevDevice>> devices_;
    std::vector<IsolationNodeStatus> nodes_;
    int required_ = 0;
    int grabbed_ = 0;
};

}  // namespace joybridge
