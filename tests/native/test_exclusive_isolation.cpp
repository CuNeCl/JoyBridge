#include <linux/input-event-codes.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "DeviceTestUtils.h"
#include "TestHarness.h"
#include "device/ControllerGroupGrabManager.h"
#include "device/DeviceManager.h"
#include "output/VirtualKeyboard.h"
#include "output/VirtualMouse.h"

using namespace joybridge;

// 独占有效性测试：使用两个不同的 evdev client（独立 open）验证：
// 1. JoyBridge（grab client）能读到事件；
// 2. 第二个独立客户端读不到事件；
// 3. 释放 EVIOCGRAB 后第二个客户端重新能读到事件。

TEST_CASE(exclusive_blocks_second_client_and_release_restores_events) {
    VirtualKeyboard keyboard;
    Error error;
    CHECK_TRUE(keyboard.create(&error));
    std::string path;
    CHECK_TRUE(jbtest::waitForEventPath(VirtualKeyboard::kDeviceName, path));

    // 第二个独立 evdev client（模拟 Android InputReader / 其他应用）
    EvdevDevice secondClient;
    CHECK_TRUE(secondClient.open(path, &error));
    jbtest::drainDevice(secondClient);

    ControllerGroupGrabManager manager;
    const ControllerGroup group = jbtest::makeGroupFromPaths("ctrl-isolation-single", {path});
    const GrabAcquireResult result = manager.acquire(group, true);
    CHECK_TRUE(result.ok);
    CHECK_EQ(result.status.grabbedNodes, 1);
    EvdevDevice* grabClient = manager.deviceAt(0);
    CHECK_TRUE(grabClient != nullptr);
    if (grabClient == nullptr) return;
    CHECK_EQ(grabClient->lastGrabFd(), grabClient->fd());
    CHECK_TRUE(grabClient->isGrabbed());
    jbtest::drainDevice(*grabClient);

    // 注入实体事件：按下 KEY_SPACE
    CHECK_TRUE(keyboard.keyDown(KEY_SPACE));
    bool grabGotAny = false;
    const bool grabSawPress = jbtest::readUntilEvent(*grabClient, EV_KEY, KEY_SPACE, 1, 800, &grabGotAny);
    CHECK_TRUE(grabSawPress);
    // 第二个客户端在独占期间不得收到任何事件
    const auto blockedEvents = jbtest::collectEvents(secondClient, 150);
    CHECK_TRUE(blockedEvents.empty());

    // 释放按键事件同样只到达 grab client
    CHECK_TRUE(keyboard.keyUp(KEY_SPACE));
    CHECK_TRUE(jbtest::readUntilEvent(*grabClient, EV_KEY, KEY_SPACE, 0, 800));
    const auto blockedRelease = jbtest::collectEvents(secondClient, 100);
    CHECK_TRUE(blockedRelease.empty());

    // 释放 EVIOCGRAB 后第二个客户端恢复正常接收
    manager.release();
    CHECK_FALSE(grabClient->isGrabbed());
    jbtest::drainDevice(secondClient);
    CHECK_TRUE(keyboard.keyDown(KEY_A));
    bool secondGotAny = false;
    const bool secondSawPress = jbtest::readUntilEvent(secondClient, EV_KEY, KEY_A, 1, 800, &secondGotAny);
    CHECK_TRUE(secondSawPress);
    CHECK_TRUE(keyboard.keyUp(KEY_A));
    CHECK_TRUE(jbtest::readUntilEvent(secondClient, EV_KEY, KEY_A, 0, 800));

    secondClient.close();
    keyboard.destroy();
}

TEST_CASE(exclusive_blocks_all_nodes_of_multi_node_controller) {
    VirtualKeyboard keyboard;
    VirtualMouse mouse;
    Error error;
    CHECK_TRUE(keyboard.create(&error));
    CHECK_TRUE(mouse.create(&error));
    std::string keyboardPath;
    std::string mousePath;
    CHECK_TRUE(jbtest::waitForEventPath(VirtualKeyboard::kDeviceName, keyboardPath));
    CHECK_TRUE(jbtest::waitForEventPath(VirtualMouse::kDeviceName, mousePath));

    EvdevDevice secondKeyboard;
    EvdevDevice secondMouse;
    CHECK_TRUE(secondKeyboard.open(keyboardPath, &error));
    CHECK_TRUE(secondMouse.open(mousePath, &error));
    jbtest::drainDevice(secondKeyboard);
    jbtest::drainDevice(secondMouse);

    ControllerGroupGrabManager manager;
    const ControllerGroup group = jbtest::makeGroupFromPaths("ctrl-isolation-multi", {keyboardPath, mousePath});
    const GrabAcquireResult result = manager.acquire(group, true);
    CHECK_TRUE(result.ok);
    CHECK_EQ(result.status.requiredNodes, 2);
    CHECK_EQ(result.status.grabbedNodes, 2);

    EvdevDevice* grabbedKeyboard = nullptr;
    EvdevDevice* grabbedMouse = nullptr;
    for (EvdevDevice* device : manager.devices()) {
        if (device->path() == keyboardPath) grabbedKeyboard = device;
        if (device->path() == mousePath) grabbedMouse = device;
    }
    CHECK_TRUE(grabbedKeyboard != nullptr);
    CHECK_TRUE(grabbedMouse != nullptr);
    if (grabbedKeyboard == nullptr || grabbedMouse == nullptr) return;
    jbtest::drainDevice(*grabbedKeyboard);
    jbtest::drainDevice(*grabbedMouse);

    // 键盘节点输出按键
    CHECK_TRUE(keyboard.keyDown(KEY_ENTER));
    CHECK_TRUE(jbtest::readUntilEvent(*grabbedKeyboard, EV_KEY, KEY_ENTER, 1, 800));
    CHECK_TRUE(jbtest::collectEvents(secondKeyboard, 120).empty());
    CHECK_TRUE(keyboard.keyUp(KEY_ENTER));
    CHECK_TRUE(jbtest::readUntilEvent(*grabbedKeyboard, EV_KEY, KEY_ENTER, 0, 800));
    CHECK_TRUE(jbtest::collectEvents(secondKeyboard, 80).empty());

    // 鼠标节点输出相对位移
    CHECK_TRUE(mouse.move(10, 5));
    CHECK_TRUE(jbtest::readUntilEvent(*grabbedMouse, EV_REL, REL_X, 10, 800));
    CHECK_TRUE(jbtest::collectEvents(secondMouse, 120).empty());

    // 释放独占后两个节点都恢复
    manager.release();
    jbtest::drainDevice(secondKeyboard);
    jbtest::drainDevice(secondMouse);
    CHECK_TRUE(keyboard.keyDown(KEY_B));
    CHECK_TRUE(jbtest::readUntilEvent(secondKeyboard, EV_KEY, KEY_B, 1, 800));
    CHECK_TRUE(keyboard.keyUp(KEY_B));
    CHECK_TRUE(mouse.move(7, 0));
    CHECK_TRUE(jbtest::readUntilEvent(secondMouse, EV_REL, REL_X, 7, 800));

    secondKeyboard.close();
    secondMouse.close();
    keyboard.destroy();
    mouse.destroy();
}

TEST_CASE(exclusive_on_real_controller_group_blocks_second_client) {
    const auto groups = DeviceManager::scanControllers();
    if (groups.empty()) {
        std::printf("  SKIP: 当前设备未连接手柄（真实手柄独占测试标记为 PENDING）\n");
        return;
    }
    const ControllerGroup& group = groups.front();
    std::printf("  使用控制器组 %s (%s)，节点数 %zu\n", group.groupId.c_str(), group.name.c_str(), group.nodes.size());
    CHECK_TRUE(!group.nodes.empty());

    // 第二个独立客户端打开主节点（模拟 Android 系统）
    EvdevDevice secondClient;
    Error error;
    CHECK_TRUE(secondClient.open(group.primaryPath, &error));
    jbtest::drainDevice(secondClient);

    ControllerGroupGrabManager manager;
    const GrabAcquireResult result = manager.acquire(group, true);
    CHECK_TRUE(result.ok);
    CHECK_EQ(result.status.requiredNodes, static_cast<int>(group.nodes.size()));
    CHECK_EQ(result.status.grabbedNodes, static_cast<int>(group.nodes.size()));

    EvdevDevice* grabDevice = nullptr;
    for (EvdevDevice* device : manager.devices()) {
        if (device->path() == group.primaryPath) grabDevice = device;
    }
    CHECK_TRUE(grabDevice != nullptr);
    if (grabDevice == nullptr) {
        manager.release();
        secondClient.close();
        return;
    }
    CHECK_EQ(grabDevice->lastGrabFd(), grabDevice->fd());
    jbtest::drainDevice(*grabDevice);

    // 通过 grab client 自身注入事件（与 sendevent 相同的内核注入路径）：
    // 独占期间只有 grab client 收到事件，第二个客户端收不到
    input_event press {};
    press.type = EV_KEY;
    press.code = BTN_SOUTH;
    press.value = 1;
    input_event syn {};
    syn.type = EV_SYN;
    syn.code = SYN_REPORT;
    syn.value = 0;
    CHECK_TRUE(grabDevice->injectEvent(press));
    CHECK_TRUE(grabDevice->injectEvent(syn));
    CHECK_TRUE(jbtest::readUntilEvent(*grabDevice, EV_KEY, BTN_SOUTH, 1, 800));
    const auto blocked = jbtest::collectEvents(secondClient, 150);
    CHECK_FALSE(jbtest::containsEvent(blocked, EV_KEY, BTN_SOUTH, 1));

    input_event release {};
    release.type = EV_KEY;
    release.code = BTN_SOUTH;
    release.value = 0;
    CHECK_TRUE(grabDevice->injectEvent(release));
    CHECK_TRUE(grabDevice->injectEvent(syn));
    CHECK_TRUE(jbtest::readUntilEvent(*grabDevice, EV_KEY, BTN_SOUTH, 0, 800));

    // 释放独占后，第二个客户端重新能够收到该节点的事件
    manager.release();
    jbtest::drainDevice(secondClient);
    // 使用仍打开的 secondClient 自身 fd 注入（非独占状态下事件分发给所有 client）
    input_event press2 {};
    press2.type = EV_KEY;
    press2.code = BTN_EAST;
    press2.value = 1;
    CHECK_TRUE(secondClient.injectEvent(press2));
    CHECK_TRUE(secondClient.injectEvent(syn));
    CHECK_TRUE(jbtest::readUntilEvent(secondClient, EV_KEY, BTN_EAST, 1, 800));
    input_event release2 {};
    release2.type = EV_KEY;
    release2.code = BTN_EAST;
    release2.value = 0;
    CHECK_TRUE(secondClient.injectEvent(release2));
    CHECK_TRUE(secondClient.injectEvent(syn));
    jbtest::drainDevice(secondClient);

    secondClient.close();
}

int main() {
    return jbtest::runAll();
}
