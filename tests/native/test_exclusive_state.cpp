#include <linux/input-event-codes.h>

#include <string>

#include "DeviceTestUtils.h"
#include "TestHarness.h"
#include "device/ControllerGroupGrabManager.h"
#include "output/VirtualKeyboard.h"

using namespace joybridge;

TEST_CASE(isolation_state_names_match_protocol) {
    CHECK_EQ(std::string(isolationStateName(IsolationState::Idle)), std::string("IDLE"));
    CHECK_EQ(std::string(isolationStateName(IsolationState::Discovering)), std::string("DISCOVERING"));
    CHECK_EQ(std::string(isolationStateName(IsolationState::Opening)), std::string("OPENING"));
    CHECK_EQ(std::string(isolationStateName(IsolationState::Grabbing)), std::string("GRABBING"));
    CHECK_EQ(std::string(isolationStateName(IsolationState::Active)), std::string("ACTIVE"));
    CHECK_EQ(std::string(isolationStateName(IsolationState::Failed)), std::string("FAILED"));
    CHECK_EQ(std::string(isolationStateName(IsolationState::Releasing)), std::string("RELEASING"));
}

TEST_CASE(isolation_lifecycle_idle_to_active_to_idle) {
    VirtualKeyboard keyboard;
    Error error;
    CHECK_TRUE(keyboard.create(&error));
    std::string path;
    CHECK_TRUE(jbtest::waitForEventPath(VirtualKeyboard::kDeviceName, path));
    const ControllerGroup group = jbtest::makeGroupFromPaths("ctrl-state-lifecycle", {path});

    ControllerGroupGrabManager manager;
    CHECK_EQ(manager.status().state, IsolationState::Idle);
    CHECK_EQ(manager.status().mode, std::string("EXCLUSIVE"));
    CHECK_FALSE(manager.isActive());

    const GrabAcquireResult result = manager.acquire(group, true);
    CHECK_TRUE(result.ok);
    CHECK_EQ(manager.status().state, IsolationState::Active);
    CHECK_EQ(result.status.state, IsolationState::Active);
    CHECK_EQ(result.status.grabbedNodes, result.status.requiredNodes);
    CHECK_TRUE(manager.isActive());

    manager.release();
    CHECK_EQ(manager.status().state, IsolationState::Idle);
    CHECK_FALSE(manager.isActive());
    // 释放后状态清空，不残留 grabbed 节点
    CHECK_TRUE(manager.status().nodes.empty());
    CHECK_EQ(manager.status().controllerGroupId, std::string());

    keyboard.destroy();
}

TEST_CASE(isolation_failed_then_release_returns_to_idle) {
    ControllerGroupGrabManager manager;
    const ControllerGroup badGroup = jbtest::makeGroupFromPaths("ctrl-state-failed", {"/dev/null"});
    const GrabAcquireResult result = manager.acquire(badGroup, true);
    CHECK_FALSE(result.ok);
    CHECK_EQ(manager.status().state, IsolationState::Failed);
    CHECK_FALSE(manager.isActive());
    // 失败状态保留诊断信息（节点与失败原因）直到 release 或下次 acquire
    CHECK_EQ(manager.status().nodes.size(), static_cast<size_t>(1));
    CHECK_EQ(manager.status().failedNodes.size(), static_cast<size_t>(1));

    manager.release();
    CHECK_EQ(manager.status().state, IsolationState::Idle);
    CHECK_TRUE(manager.status().nodes.empty());
    CHECK_TRUE(manager.status().failedNodes.empty());
}

TEST_CASE(isolation_status_reports_failure_without_becoming_active) {
    VirtualKeyboard keyboard;
    Error error;
    CHECK_TRUE(keyboard.create(&error));
    std::string path;
    CHECK_TRUE(jbtest::waitForEventPath(VirtualKeyboard::kDeviceName, path));
    const ControllerGroup group = jbtest::makeGroupFromPaths("ctrl-state-partial", {path, "/dev/null"});

    ControllerGroupGrabManager manager;
    const GrabAcquireResult result = manager.acquire(group, true);
    CHECK_FALSE(result.ok);
    CHECK_FALSE(manager.isActive());
    CHECK_EQ(manager.status().state, IsolationState::Failed);
    CHECK_EQ(manager.status().grabbedNodes, 0);
    CHECK_EQ(manager.status().requiredNodes, 2);
    CHECK_EQ(manager.status().failedNodes.size(), static_cast<size_t>(1));
    // 失败后不能遗留任何已 grab 的 FD
    CHECK_TRUE(manager.devices().empty());
    manager.release();
    keyboard.destroy();
}

int main() {
    return jbtest::runAll();
}
