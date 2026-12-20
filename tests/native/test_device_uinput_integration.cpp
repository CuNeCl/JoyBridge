#include <linux/input-event-codes.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <thread>

#include "TestHarness.h"
#include "device/DeviceClassifier.h"
#include "device/DeviceManager.h"
#include "device/EvdevDevice.h"
#include "output/VirtualKeyboard.h"
#include "output/VirtualMouse.h"

using namespace joybridge;

namespace {

// uinput 设备节点由内核异步创建，轮询等待 /dev/input/event* 出现。
bool waitForDevice(const std::string& name, int timeoutMs, DeviceInfo& outInfo) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        for (const auto& device : DeviceManager::scanAllDevices()) {
            if (device.name == name) {
                outInfo = device;
                return true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return false;
}

}  // namespace

TEST_CASE(device_scan_and_controller_detection) {
    const auto devices = DeviceManager::scanAllDevices();
    CHECK_TRUE(!devices.empty());
    for (const auto& device : devices) {
        std::printf("  device %s \"%s\" bus=0x%x vendor=0x%x product=0x%x controller=%d\n",
                    device.path.c_str(), device.name.c_str(), device.bustype, device.vendor, device.product,
                    device.isGameController ? 1 : 0);
    }
    const auto groups = DeviceManager::scanControllers();
    for (const auto& group : groups) {
        std::printf("  controller \"%s\" transport=%s group=%s nodes=%zu\n",
                    group.name.c_str(), group.transport.c_str(), group.groupId.c_str(), group.nodes.size());
        CHECK_TRUE(!group.groupId.empty());
        CHECK_TRUE(!group.primaryPath.empty());
        CHECK_TRUE(!DeviceClassifier::isJoyBridgeVirtual(group.nodes.front()));
    }
}

TEST_CASE(uinput_virtual_keyboard_creation_and_output) {
    Error error;
    VirtualKeyboard keyboard;
    CHECK_TRUE(keyboard.create(&error));
    CHECK_TRUE(keyboard.isCreated());

    // 创建后的虚拟键盘应被系统枚举到，且被识别为 JoyBridge 虚拟设备、不是手柄
    DeviceInfo device;
    const bool found = waitForDevice(VirtualKeyboard::kDeviceName, 2000, device);
    CHECK_TRUE(found);
    if (found) {
        CHECK_TRUE(DeviceClassifier::isJoyBridgeVirtual(device));
        CHECK_FALSE(device.isGameController);
        CHECK_TRUE(device.hasKey(KEY_SPACE));
        CHECK_TRUE(device.hasKey(KEY_W));
        CHECK_TRUE(device.hasKey(KEY_LEFTCTRL));
        CHECK_TRUE(device.hasKey(KEY_ENTER));
        CHECK_EQ(device.bustype, VirtualKeyboard::kBusType);
        CHECK_EQ(device.vendor, VirtualKeyboard::kVendorId);
        CHECK_EQ(device.product, VirtualKeyboard::kProductId);
    }

    CHECK_TRUE(keyboard.keyDown(KEY_SPACE));
    CHECK_TRUE(keyboard.isKeyDown(KEY_SPACE));
    CHECK_TRUE(keyboard.keyUp(KEY_SPACE));
    CHECK_FALSE(keyboard.isKeyDown(KEY_SPACE));

    CHECK_TRUE(keyboard.keyDown(KEY_W));
    CHECK_TRUE(keyboard.keyDown(KEY_A));
    CHECK_TRUE(keyboard.releaseAll());
    CHECK_FALSE(keyboard.isKeyDown(KEY_W));
    CHECK_FALSE(keyboard.isKeyDown(KEY_A));

    keyboard.destroy();
    CHECK_FALSE(keyboard.isCreated());
}

TEST_CASE(uinput_virtual_mouse_creation_and_output) {
    Error error;
    VirtualMouse mouse;
    CHECK_TRUE(mouse.create(&error));
    CHECK_TRUE(mouse.isCreated());

    DeviceInfo device;
    const bool found = waitForDevice(VirtualMouse::kDeviceName, 2000, device);
    CHECK_TRUE(found);
    if (found) {
        CHECK_TRUE(DeviceClassifier::isJoyBridgeVirtual(device));
        CHECK_FALSE(device.isGameController);
        CHECK_TRUE(device.hasRel(REL_X));
        CHECK_TRUE(device.hasRel(REL_Y));
        CHECK_TRUE(device.hasRel(REL_WHEEL));
        CHECK_TRUE(device.hasRel(REL_HWHEEL));
#ifdef REL_WHEEL_HI_RES
        // 不能声明 HI_RES：Android 16 会因此忽略经典 REL_WHEEL 导致滚轮失效
        CHECK_FALSE(device.hasRel(REL_WHEEL_HI_RES));
#endif
        CHECK_TRUE(device.hasKey(BTN_LEFT));
        CHECK_TRUE(device.hasKey(BTN_RIGHT));
        CHECK_TRUE(device.hasKey(BTN_MIDDLE));
    }

    CHECK_TRUE(mouse.move(10, -5));
    CHECK_TRUE(mouse.move(0, 0));  // 零位移不应写事件
    CHECK_TRUE(mouse.scroll(1, 0));
    CHECK_TRUE(mouse.buttonDown(BTN_LEFT));
    CHECK_TRUE(mouse.isButtonDown(BTN_LEFT));
    CHECK_TRUE(mouse.buttonUp(BTN_LEFT));
    CHECK_FALSE(mouse.isButtonDown(BTN_LEFT));
    CHECK_TRUE(mouse.buttonDown(BTN_RIGHT));
    CHECK_TRUE(mouse.releaseAll());
    CHECK_FALSE(mouse.isButtonDown(BTN_RIGHT));

    mouse.destroy();
    CHECK_FALSE(mouse.isCreated());

    // 虚拟鼠标/键盘绝不能出现在控制器列表中
    for (const auto& group : DeviceManager::scanControllers()) {
        CHECK_TRUE(group.name != VirtualMouse::kDeviceName);
        CHECK_TRUE(group.name != VirtualKeyboard::kDeviceName);
    }
}

TEST_CASE(evdev_open_read_state_and_grab) {
    const auto groups = DeviceManager::scanControllers();
    if (groups.empty()) {
        std::printf("  SKIP: 当前设备未连接手柄\n");
        return;
    }
    const auto& group = groups.front();
    EvdevDevice device;
    Error error;
    CHECK_TRUE(device.open(group.primaryPath, &error));
    DeviceInfo info;
    CHECK_TRUE(device.queryInfo(info, &error));
    CHECK_TRUE(info.isGameController);
    CHECK_EQ(info.name, group.name);
    CHECK_TRUE(info.hasEventType(EV_KEY));
    CHECK_TRUE(info.hasEventType(EV_ABS));

    std::vector<input_event> events;
    const auto result = device.readEvents(events, &error);
    CHECK_TRUE(result == EvdevDevice::ReadResult::WouldBlock || result == EvdevDevice::ReadResult::Events);

    std::vector<uint16_t> pressedKeys;
    CHECK_TRUE(device.getKeyState(pressedKeys, &error));
    AbsAxisInfo axis;
    CHECK_TRUE(device.getAbsState(ABS_X, axis, &error));
    CHECK_TRUE(axis.supported);
    CHECK_TRUE(axis.maximum > axis.minimum);

    if (geteuid() == 0 && device.isWritable()) {
        CHECK_TRUE(device.grab(&error));
        CHECK_TRUE(device.isGrabbed());
        CHECK_TRUE(device.ungrab(&error));
        CHECK_FALSE(device.isGrabbed());
    } else {
        std::printf("  SKIP grab: 需要 root 与可写设备节点\n");
    }
    device.close();
    CHECK_FALSE(device.isOpen());
}

int main() {
    return jbtest::runAll();
}
