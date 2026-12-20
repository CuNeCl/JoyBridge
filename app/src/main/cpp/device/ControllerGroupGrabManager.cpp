#include "ControllerGroupGrabManager.h"

#include <cerrno>
#include <cstring>

#include "common/Logger.h"

namespace joybridge {

const char* isolationStateName(IsolationState state) {
    switch (state) {
        case IsolationState::Idle: return "IDLE";
        case IsolationState::Discovering: return "DISCOVERING";
        case IsolationState::Opening: return "OPENING";
        case IsolationState::Grabbing: return "GRABBING";
        case IsolationState::Active: return "ACTIVE";
        case IsolationState::Failed: return "FAILED";
        case IsolationState::Releasing: return "RELEASING";
    }
    return "IDLE";
}

ControllerGroupGrabManager::~ControllerGroupGrabManager() {
    release();
}

void ControllerGroupGrabManager::rollbackLocked(bool releaseGrab) {
    for (size_t i = 0; i < devices_.size(); ++i) {
        EvdevDevice* device = devices_[i].get();
        if (!device) continue;
        if (device->isGrabbed()) {
            if (releaseGrab) {
                Error error;
                if (!device->ungrab(&error)) {
                    logWarn("GrabManager", "回滚取消独占失败: " + error.toString());
                }
            }
            if (i < nodes_.size() && nodes_[i].state == "GRABBED") {
                nodes_[i].grabbed = false;
                nodes_[i].state = "ROLLED_BACK";
            }
        }
        if (i < nodes_.size() && nodes_[i].state == "OPENED") {
            // 已打开但尚未尝试 grab 的节点（因前面节点失败而中止）标记为未尝试
            nodes_[i].state = "NOT_ATTEMPTED";
        }
        device->close();
    }
    devices_.clear();
    grabbed_ = 0;
}

GrabAcquireResult ControllerGroupGrabManager::acquire(const ControllerGroup& group, bool exclusive) {
    std::lock_guard<std::mutex> lock(mutex_);
    GrabAcquireResult result;
    if (state_ == IsolationState::Active || !devices_.empty()) {
        result.ok = false;
        result.errorCode = ErrorCode::INVALID_ARGUMENT;
        result.errorMessage = "独占输入已激活或尚未释放，不能重复申请";
        result.status = statusLocked();
        return result;
    }

    mode_ = exclusive ? "EXCLUSIVE" : "OBSERVE";
    groupId_ = group.groupId;
    devices_.clear();
    nodes_.clear();
    required_ = 0;
    grabbed_ = 0;
    state_ = IsolationState::Discovering;

    if (group.nodes.empty()) {
        state_ = IsolationState::Failed;
        result.ok = false;
        result.errorCode = ErrorCode::CONTROLLER_GROUP_NOT_FOUND;
        result.errorMessage = "控制器组没有可独占的输入节点";
        result.status = statusLocked();
        return result;
    }

    required_ = exclusive ? static_cast<int>(group.nodes.size()) : 0;
    nodes_.reserve(group.nodes.size());
    for (const auto& node : group.nodes) {
        IsolationNodeStatus status;
        status.path = node.path;
        status.name = node.name;
        status.required = exclusive;
        status.state = "NOT_ATTEMPTED";
        nodes_.push_back(std::move(status));
    }

    // 阶段一：打开全部目标节点并保持长期 FD
    state_ = IsolationState::Opening;
    devices_.reserve(group.nodes.size());
    for (size_t i = 0; i < group.nodes.size(); ++i) {
        auto device = std::make_unique<EvdevDevice>();
        Error error;
        if (!device->open(group.nodes[i].path, &error)) {
            nodes_[i].state = "FAILED";
            nodes_[i].errnoValue = error.err;
            nodes_[i].error = error.message;
            rollbackLocked(false);
            state_ = IsolationState::Failed;
            result.ok = false;
            result.errorCode = ErrorCode::INPUT_NODE_OPEN_FAILED;
            result.errnoValue = error.err;
            result.failedPath = group.nodes[i].path;
            result.errorMessage = "无法打开输入节点 " + group.nodes[i].path + "（errno=" +
                                  std::to_string(error.err) + " " + std::strerror(error.err) + "）";
            result.status = statusLocked();
            logError("GrabManager", result.errorMessage);
            return result;
        }
        devices_.push_back(std::move(device));
        nodes_[i].state = "OPENED";
    }

    if (!exclusive) {
        // 观察模式：不独占，仅保持 FD 供读取
        for (auto& node : nodes_) {
            node.state = "OBSERVE";
            node.grabbed = false;
        }
        grabbed_ = 0;
        state_ = IsolationState::Active;
        result.ok = true;
        result.status = statusLocked();
        return result;
    }

    // 阶段二：使用各自 FD 逐一执行 EVIOCGRAB（与 read 使用同一 evdev client）
    state_ = IsolationState::Grabbing;
    int grabbedCount = 0;
    for (size_t i = 0; i < devices_.size(); ++i) {
        Error error;
        if (!devices_[i]->grab(&error)) {
            const std::string failedPath = nodes_[i].path;
            const int failedErrno = error.err;
            nodes_[i].grabbed = false;
            nodes_[i].state = "FAILED";
            nodes_[i].errnoValue = failedErrno;
            nodes_[i].error = error.message;
            int rolledBackCount = 0;
            for (const auto& node : nodes_) {
                if (node.state == "GRABBED") ++rolledBackCount;
            }
            rollbackLocked(true);
            state_ = IsolationState::Failed;
            result.ok = false;
            result.errorCode = ErrorCode::INPUT_NODE_GRAB_FAILED;
            result.errnoValue = failedErrno;
            result.failedPath = failedPath;
            result.errorMessage = "输入节点 " + failedPath + " 独占失败（errno=" + std::to_string(failedErrno) + " " +
                                  std::strerror(failedErrno) + "）；已回滚 " + std::to_string(rolledBackCount) +
                                  " 个已抓取节点，实体手柄原始输入未被屏蔽";
            result.status = statusLocked();
            logError("GrabManager", result.errorMessage);
            return result;
        }
        nodes_[i].grabbed = true;
        nodes_[i].state = "GRABBED";
        ++grabbedCount;
    }
    grabbed_ = grabbedCount;

    // 防御性一致性检查：必须全部必要节点都成功独占
    if (grabbed_ != required_ || devices_.size() != static_cast<size_t>(required_)) {
        rollbackLocked(true);
        state_ = IsolationState::Failed;
        result.ok = false;
        result.errorCode = ErrorCode::EXCLUSIVE_INPUT_FAILED;
        result.errorMessage = "独占节点数量不一致（需要 " + std::to_string(required_) + "，实际 " +
                              std::to_string(grabbedCount) + "），已回滚全部独占";
        result.status = statusLocked();
        logError("GrabManager", result.errorMessage);
        return result;
    }

    state_ = IsolationState::Active;
    result.ok = true;
    result.status = statusLocked();
    logInfo("GrabManager", "独占输入已激活: " + groupId_ + " 节点 " + std::to_string(grabbed_) + "/" +
                               std::to_string(required_));
    return result;
}

void ControllerGroupGrabManager::release() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ == IsolationState::Idle && devices_.empty() && nodes_.empty()) {
        return;
    }
    state_ = IsolationState::Releasing;
    for (auto& device : devices_) {
        if (!device) continue;
        if (device->isGrabbed()) {
            Error error;
            if (!device->ungrab(&error)) {
                logWarn("GrabManager", "取消独占失败: " + error.toString());
            }
        }
        device->close();
    }
    devices_.clear();
    for (auto& node : nodes_) {
        node.grabbed = false;
        if (node.state == "GRABBED" || node.state == "OPENED" || node.state == "OBSERVE" ||
            node.state == "ROLLED_BACK" || node.state == "NOT_ATTEMPTED") {
            node.state = "RELEASED";
        }
    }
    nodes_.clear();
    grabbed_ = 0;
    required_ = 0;
    groupId_.clear();
    mode_ = "EXCLUSIVE";
    state_ = IsolationState::Idle;
}

bool ControllerGroupGrabManager::isActive() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != IsolationState::Active) {
        return false;
    }
    if (mode_ == "OBSERVE") {
        return !devices_.empty();
    }
    return required_ > 0 && grabbed_ == required_ && devices_.size() == static_cast<size_t>(required_);
}

IsolationStatus ControllerGroupGrabManager::statusLocked() const {
    IsolationStatus status;
    status.mode = mode_;
    status.state = state_;
    status.controllerGroupId = groupId_;
    status.requiredNodes = required_;
    status.grabbedNodes = grabbed_;
    status.nodes = nodes_;
    for (const auto& node : nodes_) {
        if (node.state == "FAILED") {
            status.failedNodes.push_back(node);
        }
    }
    return status;
}

IsolationStatus ControllerGroupGrabManager::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return statusLocked();
}

std::vector<EvdevDevice*> ControllerGroupGrabManager::devices() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<EvdevDevice*> list;
    list.reserve(devices_.size());
    for (const auto& device : devices_) {
        list.push_back(device.get());
    }
    return list;
}

std::vector<std::string> ControllerGroupGrabManager::nodePaths() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> paths;
    paths.reserve(nodes_.size());
    for (const auto& node : nodes_) {
        paths.push_back(node.path);
    }
    return paths;
}

EvdevDevice* ControllerGroupGrabManager::deviceAt(size_t index) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (index >= devices_.size()) {
        return nullptr;
    }
    return devices_[index].get();
}

}  // namespace joybridge
