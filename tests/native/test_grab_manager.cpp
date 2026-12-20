#include <linux/input-event-codes.h>

#include <cerrno>
#include <string>

#include "DeviceTestUtils.h"
#include "TestHarness.h"
#include "device/ControllerGroupGrabManager.h"
#include "output/VirtualKeyboard.h"
#include "output/VirtualMouse.h"

using namespace joybridge;

TEST_CASE(grab_manager_single_node_activate_and_release) {
    VirtualKeyboard keyboard;
    Error error;
    CHECK_TRUE(keyboard.create(&error));
    std::string path;
    CHECK_TRUE(jbtest::waitForEventPath(VirtualKeyboard::kDeviceName, path));

    ControllerGroupGrabManager manager;
    CHECK_EQ(manager.status().state, IsolationState::Idle);
    CHECK_FALSE(manager.isActive());

    const ControllerGroup group = jbtest::makeGroupFromPaths("ctrl-test-single", {path});
    const GrabAcquireResult result = manager.acquire(group, true);
    CHECK_TRUE(result.ok);
    CHECK_EQ(result.errorCode, ErrorCode::OK);
    CHECK_TRUE(manager.isActive());

    const IsolationStatus status = manager.status();
    CHECK_EQ(status.state, IsolationState::Active);
    CHECK_EQ(status.mode, std::string("EXCLUSIVE"));
    CHECK_EQ(status.controllerGroupId, std::string("ctrl-test-single"));
    CHECK_EQ(status.requiredNodes, 1);
    CHECK_EQ(status.grabbedNodes, 1);
    CHECK_EQ(status.nodes.size(), static_cast<size_t>(1));
    if (status.nodes.size() == 1) {
        CHECK_TRUE(status.nodes[0].grabbed);
        CHECK_EQ(status.nodes[0].state, std::string("GRABBED"));
        CHECK_EQ(status.nodes[0].path, path);
    }
    CHECK_TRUE(status.failedNodes.empty());
    CHECK_EQ(manager.devices().size(), static_cast<size_t>(1));
    if (manager.deviceAt(0) != nullptr) {
        // 读取 FD 与 grab FD 必须是同一个 evdev client（同一 fd）
        CHECK_EQ(manager.deviceAt(0)->lastGrabFd(), manager.deviceAt(0)->fd());
        CHECK_TRUE(manager.deviceAt(0)->isGrabbed());
    }

    manager.release();
    CHECK_FALSE(manager.isActive());
    const IsolationStatus afterRelease = manager.status();
    CHECK_EQ(afterRelease.state, IsolationState::Idle);
    CHECK_EQ(afterRelease.requiredNodes, 0);
    CHECK_EQ(afterRelease.grabbedNodes, 0);
    CHECK_TRUE(afterRelease.nodes.empty());
    CHECK_TRUE(manager.devices().empty());

    keyboard.destroy();
}

TEST_CASE(grab_manager_multi_node_grab_and_release) {
    VirtualKeyboard keyboard;
    VirtualMouse mouse;
    Error error;
    CHECK_TRUE(keyboard.create(&error));
    CHECK_TRUE(mouse.create(&error));
    std::string keyboardPath;
    std::string mousePath;
    CHECK_TRUE(jbtest::waitForEventPath(VirtualKeyboard::kDeviceName, keyboardPath));
    CHECK_TRUE(jbtest::waitForEventPath(VirtualMouse::kDeviceName, mousePath));

    ControllerGroupGrabManager manager;
    const ControllerGroup group = jbtest::makeGroupFromPaths("ctrl-test-multi", {keyboardPath, mousePath});
    const GrabAcquireResult result = manager.acquire(group, true);
    CHECK_TRUE(result.ok);
    const IsolationStatus status = manager.status();
    CHECK_EQ(status.state, IsolationState::Active);
    CHECK_EQ(status.requiredNodes, 2);
    CHECK_EQ(status.grabbedNodes, 2);
    CHECK_EQ(status.nodes.size(), static_cast<size_t>(2));
    CHECK_EQ(manager.devices().size(), static_cast<size_t>(2));
    for (const auto& node : status.nodes) {
        CHECK_TRUE(node.grabbed);
        CHECK_EQ(node.state, std::string("GRABBED"));
    }
    manager.release();
    CHECK_EQ(manager.status().state, IsolationState::Idle);
    CHECK_TRUE(manager.devices().empty());

    keyboard.destroy();
    mouse.destroy();
}

TEST_CASE(grab_manager_grab_failure_rolls_back_all_nodes) {
    VirtualKeyboard keyboard;
    VirtualMouse mouse;
    Error error;
    CHECK_TRUE(keyboard.create(&error));
    CHECK_TRUE(mouse.create(&error));
    std::string keyboardPath;
    std::string mousePath;
    CHECK_TRUE(jbtest::waitForEventPath(VirtualKeyboard::kDeviceName, keyboardPath));
    CHECK_TRUE(jbtest::waitForEventPath(VirtualMouse::kDeviceName, mousePath));

    ControllerGroupGrabManager manager;
    // 第二个节点 /dev/null 可打开但 EVIOCGRAB 失败（ENOTTY），第三个节点尚未尝试
    const ControllerGroup group = jbtest::makeGroupFromPaths("ctrl-test-rollback", {keyboardPath, "/dev/null", mousePath});
    const GrabAcquireResult result = manager.acquire(group, true);
    CHECK_FALSE(result.ok);
    CHECK_EQ(result.errorCode, ErrorCode::INPUT_NODE_GRAB_FAILED);
    CHECK_EQ(result.failedPath, std::string("/dev/null"));
    CHECK_TRUE(result.errnoValue != 0);
    CHECK_TRUE(result.errorMessage.find("/dev/null") != std::string::npos);
    CHECK_FALSE(manager.isActive());
    CHECK_TRUE(manager.devices().empty());

    const IsolationStatus status = manager.status();
    CHECK_EQ(status.state, IsolationState::Failed);
    CHECK_EQ(status.requiredNodes, 3);
    CHECK_EQ(status.grabbedNodes, 0);
    CHECK_EQ(status.nodes.size(), static_cast<size_t>(3));
    if (status.nodes.size() == 3) {
        CHECK_EQ(status.nodes[0].state, std::string("ROLLED_BACK"));
        CHECK_FALSE(status.nodes[0].grabbed);
        CHECK_EQ(status.nodes[1].state, std::string("FAILED"));
        CHECK_EQ(status.nodes[1].errnoValue, result.errnoValue);
        CHECK_EQ(status.nodes[2].state, std::string("NOT_ATTEMPTED"));
        CHECK_FALSE(status.nodes[2].grabbed);
    }
    CHECK_EQ(status.failedNodes.size(), static_cast<size_t>(1));
    if (status.failedNodes.size() == 1) {
        CHECK_EQ(status.failedNodes[0].path, std::string("/dev/null"));
    }

    // 回滚后第一个节点必须已释放独占：用仅含键盘节点的组重新申请独占应成功
    const ControllerGroup cleanGroup = jbtest::makeGroupFromPaths("ctrl-test-clean", {keyboardPath});
    const GrabAcquireResult retry = manager.acquire(cleanGroup, true);
    CHECK_TRUE(retry.ok);
    CHECK_EQ(manager.status().grabbedNodes, 1);
    manager.release();

    keyboard.destroy();
    mouse.destroy();
}

TEST_CASE(grab_manager_open_failure_returns_specific_error) {
    ControllerGroupGrabManager manager;
    const ControllerGroup group = jbtest::makeGroupFromPaths("ctrl-test-open-fail", {"/dev/input/event_missing_xyz"});
    const GrabAcquireResult result = manager.acquire(group, true);
    CHECK_FALSE(result.ok);
    CHECK_EQ(result.errorCode, ErrorCode::INPUT_NODE_OPEN_FAILED);
    CHECK_EQ(result.errnoValue, ENOENT);
    CHECK_EQ(result.failedPath, std::string("/dev/input/event_missing_xyz"));
    const IsolationStatus status = manager.status();
    CHECK_EQ(status.state, IsolationState::Failed);
    CHECK_EQ(status.grabbedNodes, 0);
    CHECK_EQ(status.nodes.size(), static_cast<size_t>(1));
    if (status.nodes.size() == 1) {
        CHECK_EQ(status.nodes[0].state, std::string("FAILED"));
    }
    manager.release();
    CHECK_EQ(manager.status().state, IsolationState::Idle);
}

TEST_CASE(grab_manager_repeat_acquire_and_release_are_safe) {
    VirtualKeyboard keyboard;
    Error error;
    CHECK_TRUE(keyboard.create(&error));
    std::string path;
    CHECK_TRUE(jbtest::waitForEventPath(VirtualKeyboard::kDeviceName, path));
    const ControllerGroup group = jbtest::makeGroupFromPaths("ctrl-test-repeat", {path});

    ControllerGroupGrabManager manager;
    CHECK_TRUE(manager.acquire(group, true).ok);
    // 重复启动不会重复申请 grab
    const GrabAcquireResult second = manager.acquire(group, true);
    CHECK_FALSE(second.ok);
    CHECK_EQ(second.errorCode, ErrorCode::INVALID_ARGUMENT);
    CHECK_EQ(manager.status().grabbedNodes, 1);

    manager.release();
    manager.release();  // 重复停止安全
    CHECK_EQ(manager.status().state, IsolationState::Idle);

    // 释放后可重新申请独占
    CHECK_TRUE(manager.acquire(group, true).ok);
    CHECK_EQ(manager.status().grabbedNodes, 1);
    manager.release();
    keyboard.destroy();
}

TEST_CASE(grab_manager_observe_mode_does_not_grab) {
    VirtualKeyboard keyboard;
    Error error;
    CHECK_TRUE(keyboard.create(&error));
    std::string path;
    CHECK_TRUE(jbtest::waitForEventPath(VirtualKeyboard::kDeviceName, path));
    const ControllerGroup group = jbtest::makeGroupFromPaths("ctrl-test-observe", {path});

    ControllerGroupGrabManager manager;
    const GrabAcquireResult result = manager.acquire(group, false);
    CHECK_TRUE(result.ok);
    const IsolationStatus status = manager.status();
    CHECK_EQ(status.state, IsolationState::Active);
    CHECK_EQ(status.mode, std::string("OBSERVE"));
    CHECK_EQ(status.requiredNodes, 0);
    CHECK_EQ(status.grabbedNodes, 0);
    CHECK_EQ(status.nodes.size(), static_cast<size_t>(1));
    if (status.nodes.size() == 1) {
        CHECK_FALSE(status.nodes[0].grabbed);
        CHECK_EQ(status.nodes[0].state, std::string("OBSERVE"));
    }
    CHECK_TRUE(manager.isActive());
    if (manager.deviceAt(0) != nullptr) {
        CHECK_FALSE(manager.deviceAt(0)->isGrabbed());
    }
    manager.release();
    CHECK_EQ(manager.status().state, IsolationState::Idle);
    keyboard.destroy();
}

TEST_CASE(grab_manager_empty_group_fails_with_controller_group_not_found) {
    ControllerGroupGrabManager manager;
    ControllerGroup empty;
    empty.groupId = "ctrl-empty";
    const GrabAcquireResult result = manager.acquire(empty, true);
    CHECK_FALSE(result.ok);
    CHECK_EQ(result.errorCode, ErrorCode::CONTROLLER_GROUP_NOT_FOUND);
    CHECK_EQ(manager.status().state, IsolationState::Failed);
    CHECK_EQ(manager.status().requiredNodes, 0);
    CHECK_EQ(manager.status().grabbedNodes, 0);
    manager.release();
}

int main() {
    return jbtest::runAll();
}
