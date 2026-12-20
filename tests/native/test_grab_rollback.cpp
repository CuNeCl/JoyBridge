#include <linux/input-event-codes.h>

#include <chrono>
#include <string>
#include <thread>

#include "DeviceTestUtils.h"
#include "TestHarness.h"
#include "device/ControllerGroupGrabManager.h"
#include "output/VirtualKeyboard.h"
#include "output/VirtualMouse.h"

using namespace joybridge;

TEST_CASE(rollback_keeps_partial_diagnostic_states) {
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
    // 顺序：键盘节点成功 -> /dev/null 失败 -> 鼠标节点未尝试
    const ControllerGroup group = jbtest::makeGroupFromPaths("ctrl-rollback-detail", {keyboardPath, "/dev/null", mousePath});
    const GrabAcquireResult result = manager.acquire(group, true);
    CHECK_FALSE(result.ok);
    CHECK_EQ(result.errorCode, ErrorCode::INPUT_NODE_GRAB_FAILED);
    CHECK_EQ(result.failedPath, std::string("/dev/null"));
    CHECK_TRUE(result.errorMessage.find("已回滚 1 个已抓取节点") != std::string::npos);
    CHECK_TRUE(result.errorMessage.find("未被屏蔽") != std::string::npos);

    const IsolationStatus status = manager.status();
    CHECK_EQ(status.state, IsolationState::Failed);
    CHECK_EQ(status.grabbedNodes, 0);
    CHECK_EQ(status.requiredNodes, 3);
    CHECK_EQ(status.nodes.size(), static_cast<size_t>(3));
    if (status.nodes.size() == 3) {
        CHECK_EQ(status.nodes[0].state, std::string("ROLLED_BACK"));
        CHECK_FALSE(status.nodes[0].grabbed);
        CHECK_EQ(status.nodes[1].state, std::string("FAILED"));
        CHECK_TRUE(status.nodes[1].errnoValue != 0);
        CHECK_EQ(status.nodes[2].state, std::string("NOT_ATTEMPTED"));
        CHECK_FALSE(status.nodes[2].grabbed);
    }
    CHECK_EQ(status.failedNodes.size(), static_cast<size_t>(1));
    if (status.failedNodes.size() == 1) {
        CHECK_EQ(status.failedNodes[0].path, std::string("/dev/null"));
        CHECK_TRUE(!status.failedNodes[0].error.empty());
    }
    // 失败后 devices 必须为空（全部 FD 已关闭）
    CHECK_TRUE(manager.devices().empty());
    // 未尝试节点也未被独占：重新用完整有效组申请独占应成功（键盘与鼠标均可用）
    const ControllerGroup validGroup = jbtest::makeGroupFromPaths("ctrl-rollback-valid", {keyboardPath, mousePath});
    const GrabAcquireResult retry = manager.acquire(validGroup, true);
    CHECK_TRUE(retry.ok);
    CHECK_EQ(manager.status().grabbedNodes, 2);
    manager.release();

    keyboard.destroy();
    mouse.destroy();
}

TEST_CASE(disconnect_while_grabbed_is_handled_safely) {
    VirtualKeyboard keyboard;
    Error error;
    CHECK_TRUE(keyboard.create(&error));
    std::string path;
    CHECK_TRUE(jbtest::waitForEventPath(VirtualKeyboard::kDeviceName, path));
    const ControllerGroup group = jbtest::makeGroupFromPaths("ctrl-rollback-disconnect", {path});

    ControllerGroupGrabManager manager;
    CHECK_TRUE(manager.acquire(group, true).ok);
    EvdevDevice* device = manager.deviceAt(0);
    CHECK_TRUE(device != nullptr);
    if (device == nullptr) return;

    // 模拟设备断开：销毁 uinput 设备后内核移除 event 节点
    keyboard.destroy();
    EvdevDevice::ReadResult lastResult = EvdevDevice::ReadResult::WouldBlock;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
    std::vector<input_event> events;
    while (std::chrono::steady_clock::now() < deadline) {
        events.clear();
        lastResult = device->readEvents(events, nullptr);
        if (lastResult == EvdevDevice::ReadResult::Disconnected || lastResult == EvdevDevice::ReadResult::Error) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    CHECK_TRUE(lastResult == EvdevDevice::ReadResult::Disconnected || lastResult == EvdevDevice::ReadResult::Error);

    // 设备断开后释放必须安全且不崩溃
    manager.release();
    CHECK_EQ(manager.status().state, IsolationState::Idle);
    CHECK_TRUE(manager.devices().empty());
    manager.release();
}

int main() {
    return jbtest::runAll();
}
