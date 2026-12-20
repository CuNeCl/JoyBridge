#include <linux/input-event-codes.h>

#include <string>
#include <vector>

#include "TestHarness.h"
#include "device/ControllerGroupScanner.h"
#include "device/DeviceClassifier.h"

using namespace joybridge;

namespace {

DeviceInfo makeNode(const std::string& path,
                    const std::string& name,
                    uint16_t vendor,
                    uint16_t product,
                    const std::string& sysfsParent,
                    const std::string& uniq = "",
                    const std::string& phys = "") {
    DeviceInfo info;
    info.path = path;
    info.name = name;
    info.bustype = 0x05;  // BUS_BLUETOOTH
    info.vendor = vendor;
    info.product = product;
    info.sysfsParent = sysfsParent;
    info.sysfsPath = sysfsParent.empty() ? "" : sysfsParent + "/input/input0";
    info.uniq = uniq;
    info.phys = phys;
    return info;
}

void addGamepadCaps(DeviceInfo& info) {
    info.evTypes = {EV_KEY, EV_ABS, EV_SYN};
    info.keys = {BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_START, BTN_SELECT};
    info.absAxes = {ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_HAT0X, ABS_HAT0Y};
    for (uint16_t axis : info.absAxes) {
        AbsAxisInfo axisInfo;
        axisInfo.supported = true;
        axisInfo.minimum = -32768;
        axisInfo.maximum = 32767;
        info.absInfo[axis] = axisInfo;
    }
    info.isGameController = DeviceClassifier::isGameController(info);
}

void addAxisOnlyCaps(DeviceInfo& info) {
    info.evTypes = {EV_ABS, EV_SYN};
    info.absAxes = {ABS_X, ABS_Y};
    AbsAxisInfo axisInfo;
    axisInfo.supported = true;
    axisInfo.minimum = -32768;
    axisInfo.maximum = 32767;
    info.absInfo[ABS_X] = axisInfo;
    info.absInfo[ABS_Y] = axisInfo;
    info.isGameController = DeviceClassifier::isGameController(info);
}

void addButtonOnlyCaps(DeviceInfo& info) {
    info.evTypes = {EV_KEY, EV_SYN};
    info.keys = {BTN_SOUTH, BTN_EAST};
    info.isGameController = DeviceClassifier::isGameController(info);
}

void addKeyboardCaps(DeviceInfo& info) {
    info.evTypes = {EV_KEY, EV_SYN};
    info.keys = {KEY_A, KEY_B, KEY_ENTER, KEY_SPACE};
    info.isGameController = DeviceClassifier::isGameController(info);
}

void addMouseCaps(DeviceInfo& info) {
    info.evTypes = {EV_KEY, EV_REL, EV_SYN};
    info.keys = {BTN_LEFT, BTN_RIGHT, BTN_MOUSE};
    info.relAxes = {REL_X, REL_Y, REL_WHEEL};
    info.isGameController = DeviceClassifier::isGameController(info);
}

void addTouchscreenCaps(DeviceInfo& info) {
    info.evTypes = {EV_KEY, EV_ABS, EV_SYN};
    info.keys = {BTN_TOUCH, KEY_ENTER};
    info.absAxes = {ABS_X, ABS_Y, ABS_MT_POSITION_X, ABS_MT_POSITION_Y};
    info.isGameController = DeviceClassifier::isGameController(info);
}

}  // namespace

TEST_CASE(classifier_distinguishes_gamepad_input_nodes) {
    DeviceInfo gamepad = makeNode("/dev/input/event2", "Pad", 0x045E, 0x02FD, "/sys/devices/x/0005:045E:02FD.0001");
    addGamepadCaps(gamepad);
    DeviceInfo axisOnly = makeNode("/dev/input/event3", "Pad", 0x045E, 0x02FD, "/sys/devices/x/0005:045E:02FD.0001");
    addAxisOnlyCaps(axisOnly);
    DeviceInfo buttonOnly = makeNode("/dev/input/event4", "Pad", 0x045E, 0x02FD, "/sys/devices/x/0005:045E:02FD.0001");
    addButtonOnlyCaps(buttonOnly);
    DeviceInfo keyboard = makeNode("/dev/input/event5", "Keyboard", 0x1234, 0x0001, "/sys/devices/x/kbd");
    addKeyboardCaps(keyboard);
    DeviceInfo mouse = makeNode("/dev/input/event6", "Mouse", 0x1234, 0x0002, "/sys/devices/x/mouse");
    addMouseCaps(mouse);
    DeviceInfo touch = makeNode("/dev/input/event1", "Touch", 0x1234, 0x0003, "/sys/devices/x/touch");
    addTouchscreenCaps(touch);

    CHECK_TRUE(DeviceClassifier::isGamepadInputNode(gamepad));
    CHECK_TRUE(DeviceClassifier::isGamepadInputNode(axisOnly));
    CHECK_TRUE(DeviceClassifier::isGamepadInputNode(buttonOnly));
    CHECK_FALSE(DeviceClassifier::isGamepadInputNode(keyboard));
    CHECK_FALSE(DeviceClassifier::isGamepadInputNode(mouse));
    CHECK_FALSE(DeviceClassifier::isGamepadInputNode(touch));

    DeviceInfo virtualKeyboard = makeNode("/dev/input/event9", "JoyBridge Virtual Keyboard", 0x4A42, 0x0001, "");
    virtualKeyboard.bustype = 0x06;
    addKeyboardCaps(virtualKeyboard);
    CHECK_FALSE(DeviceClassifier::isGamepadInputNode(virtualKeyboard));

    // 绝对鼠标/指针设备（BTN_MOUSE + ABS_X/ABS_Y，无手柄按钮）不应被误判为手柄输入节点
    DeviceInfo absoluteMouse = makeNode("/dev/input/event3", "Absolute Mouse", 0x80EE, 0xCAFE, "/sys/devices/x/mouse");
    absoluteMouse.evTypes = {EV_KEY, EV_ABS, EV_SYN};
    absoluteMouse.keys = {BTN_MOUSE, KEY_VOLUMEUP, KEY_VOLUMEDOWN};
    absoluteMouse.absAxes = {ABS_X, ABS_Y};
    CHECK_FALSE(DeviceClassifier::isGamepadInputNode(absoluteMouse));

    // 真机平板常见电容手写笔（如 NVTCapacitivePen）：带 BTN_TOOL_PEN/BTN_STYLUS + ABS_X/Y，无手柄按键，
    // 不能被识别为手柄或手柄输入节点（否则映射会错误抢占手写笔）。
    DeviceInfo stylus = makeNode("/dev/input/event12", "NVTCapacitivePenP81c", 0x0000, 0x0000, "/sys/devices/x/pen");
    stylus.evTypes = {EV_KEY, EV_ABS, EV_SYN};
    stylus.keys = {BTN_TOOL_PEN, BTN_TOUCH, BTN_STYLUS, BTN_STYLUS2};
    stylus.absAxes = {ABS_X, ABS_Y, ABS_PRESSURE, ABS_TILT_X, ABS_TILT_Y};
    stylus.isGameController = DeviceClassifier::isGameController(stylus);
    CHECK_FALSE(stylus.isGameController);
    CHECK_FALSE(DeviceClassifier::isGamepadInputNode(stylus));

    // 单点触摸屏（BTN_TOUCH + ABS_X/Y，无 ABS_MT 与手柄按键）同样不是手柄
    DeviceInfo singleTouch = makeNode("/dev/input/event13", "SingleTouch", 0x0000, 0x0000, "/sys/devices/x/touch");
    singleTouch.evTypes = {EV_KEY, EV_ABS, EV_SYN};
    singleTouch.keys = {BTN_TOUCH};
    singleTouch.absAxes = {ABS_X, ABS_Y};
    singleTouch.isGameController = DeviceClassifier::isGameController(singleTouch);
    CHECK_FALSE(singleTouch.isGameController);
    CHECK_FALSE(DeviceClassifier::isGamepadInputNode(singleTouch));

    // 真机指纹手势 uinput 设备（uinput-fpc）：仅方向键 + ABS_Z，无手柄按键/摇杆/十字键，不能误判为手柄
    DeviceInfo fingerprint = makeNode("/dev/input/event16", "uinput-fpc", 0x0000, 0x0000, "/sys/devices/x/fpc");
    fingerprint.evTypes = {EV_KEY, EV_ABS, EV_SYN};
    fingerprint.keys = {KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT};
    fingerprint.absAxes = {ABS_Z};
    fingerprint.isGameController = DeviceClassifier::isGameController(fingerprint);
    CHECK_FALSE(fingerprint.isGameController);
    CHECK_FALSE(DeviceClassifier::isGamepadInputNode(fingerprint));
}

TEST_CASE(group_scanner_merges_controller_nodes_and_keeps_sibling_keyboard_out_of_grab) {
    const std::string hidParent = "/sys/devices/virtual/misc/uhid/0005:045E:02FD.0003";
    DeviceInfo gamepad = makeNode("/dev/input/event2", "Xbox Wireless Controller", 0x045E, 0x02FD, hidParent, "aa:bb:cc:dd:ee:01", "aa:bb:cc:dd:ee:01");
    addGamepadCaps(gamepad);
    DeviceInfo axisOnly = makeNode("/dev/input/event3", "Xbox Wireless Controller", 0x045E, 0x02FD, hidParent, "aa:bb:cc:dd:ee:01", "aa:bb:cc:dd:ee:01");
    addAxisOnlyCaps(axisOnly);
    DeviceInfo siblingKeyboard = makeNode("/dev/input/event4", "Xbox Wireless Controller Consumer Control", 0x045E, 0x02FD, hidParent, "aa:bb:cc:dd:ee:01", "aa:bb:cc:dd:ee:01");
    addKeyboardCaps(siblingKeyboard);

    const auto groups = ControllerGroupScanner::scan({gamepad, axisOnly, siblingKeyboard});
    CHECK_EQ(groups.size(), static_cast<size_t>(1));
    if (groups.size() == 1) {
        const auto& group = groups[0];
        CHECK_EQ(group.nodes.size(), static_cast<size_t>(2));          // 手柄节点 + 轴子节点需要独占
        CHECK_EQ(group.relatedNodes.size(), static_cast<size_t>(3));   // 同物理父设备的全部节点用于审计
        CHECK_EQ(group.primaryPath, std::string("/dev/input/event2"));
        CHECK_EQ(group.uniq, std::string("aa:bb:cc:dd:ee:01"));
        CHECK_EQ(group.sysfsParent, hidParent);
        CHECK_TRUE(group.groupId.rfind("ctrl-", 0) == 0);
        // 同物理设备的键盘节点只在 relatedNodes 中，不被选中独占
        bool keyboardInNodes = false;
        bool keyboardInRelated = false;
        for (const auto& node : group.nodes) {
            if (node.path == "/dev/input/event4") keyboardInNodes = true;
        }
        for (const auto& node : group.relatedNodes) {
            if (node.path == "/dev/input/event4") keyboardInRelated = true;
        }
        CHECK_FALSE(keyboardInNodes);
        CHECK_TRUE(keyboardInRelated);
    }
}

TEST_CASE(group_scanner_does_not_merge_identical_models) {
    DeviceInfo first = makeNode("/dev/input/event2", "Xbox Wireless Controller", 0x045E, 0x02FD,
                                "/sys/devices/virtual/misc/uhid/0005:045E:02FD.0001", "aa:bb:cc:dd:ee:01", "aa:bb:cc:dd:ee:01");
    addGamepadCaps(first);
    DeviceInfo second = makeNode("/dev/input/event3", "Xbox Wireless Controller", 0x045E, 0x02FD,
                                 "/sys/devices/virtual/misc/uhid/0005:045E:02FD.0002", "aa:bb:cc:dd:ee:02", "aa:bb:cc:dd:ee:02");
    addGamepadCaps(second);

    const auto groups = ControllerGroupScanner::scan({first, second});
    CHECK_EQ(groups.size(), static_cast<size_t>(2));
    if (groups.size() == 2) {
        CHECK_TRUE(groups[0].groupId != groups[1].groupId);
        CHECK_EQ(groups[0].nodes.size(), static_cast<size_t>(1));
        CHECK_EQ(groups[1].nodes.size(), static_cast<size_t>(1));
    }
}

TEST_CASE(group_scanner_merges_by_uniq_or_phys_when_sysfs_missing) {
    DeviceInfo a = makeNode("/dev/input/event2", "Pad", 0x045E, 0x02FD, "", "unique-1", "");
    addGamepadCaps(a);
    DeviceInfo b = makeNode("/dev/input/event3", "Pad", 0x045E, 0x02FD, "", "unique-1", "");
    addAxisOnlyCaps(b);
    const auto groups = ControllerGroupScanner::scan({a, b});
    CHECK_EQ(groups.size(), static_cast<size_t>(1));
    if (groups.size() == 1) {
        CHECK_EQ(groups[0].nodes.size(), static_cast<size_t>(2));
    }

    DeviceInfo c = makeNode("/dev/input/event4", "Pad", 0x045E, 0x02FD, "", "", "usb-port-1.2/input0");
    addGamepadCaps(c);
    DeviceInfo d = makeNode("/dev/input/event5", "Pad", 0x045E, 0x02FD, "", "", "usb-port-1.2/input1");
    addAxisOnlyCaps(d);
    const auto groupsByPhys = ControllerGroupScanner::scan({c, d});
    CHECK_EQ(groupsByPhys.size(), static_cast<size_t>(1));
    if (groupsByPhys.size() == 1) {
        CHECK_EQ(groupsByPhys[0].nodes.size(), static_cast<size_t>(2));
    }
}

TEST_CASE(group_scanner_never_merges_by_name_vid_pid_only) {
    DeviceInfo a = makeNode("/dev/input/event2", "Same Pad", 0x045E, 0x02FD, "");
    addGamepadCaps(a);
    DeviceInfo b = makeNode("/dev/input/event3", "Same Pad", 0x045E, 0x02FD, "");
    addGamepadCaps(b);
    const auto groups = ControllerGroupScanner::scan({a, b});
    CHECK_EQ(groups.size(), static_cast<size_t>(2));
    if (groups.size() == 2) {
        CHECK_TRUE(groups[0].groupId != groups[1].groupId);
    }
}

TEST_CASE(group_scanner_excludes_virtual_non_controller_devices) {
    DeviceInfo keyboard = makeNode("/dev/input/event4", "Xiaomi Input", 0x1234, 0x0001, "/sys/devices/virtual/input/input4");
    addKeyboardCaps(keyboard);
    DeviceInfo mouse = makeNode("/dev/input/event3", "Mouse", 0x80EE, 0xCAFE, "/sys/devices/virtual/input/input3");
    addMouseCaps(mouse);
    DeviceInfo touch = makeNode("/dev/input/event0", "Touchscreen", 0x1234, 0x0002, "/sys/devices/virtual/input/input0");
    addTouchscreenCaps(touch);
    DeviceInfo virtualPad = makeNode("/dev/input/event9", "JoyBridge Virtual Keyboard", 0x4A42, 0x0001, "");
    virtualPad.bustype = 0x06;
    addKeyboardCaps(virtualPad);
    DeviceInfo virtualMouse = makeNode("/dev/input/event10", "JoyBridge Virtual Mouse", 0x4A42, 0x0002, "");
    virtualMouse.bustype = 0x06;
    addMouseCaps(virtualMouse);

    const auto groups = ControllerGroupScanner::scan({keyboard, mouse, touch, virtualPad, virtualMouse});
    CHECK_EQ(groups.size(), static_cast<size_t>(0));
}

TEST_CASE(group_id_is_stable_across_event_node_renumbering) {
    const std::string hidParent = "/sys/devices/pci0000:00/usb1/1-2/1-2:1.0/0003:045E:028E.0001";
    DeviceInfo beforePad = makeNode("/dev/input/event2", "Xbox 360 Pad", 0x045E, 0x028E, hidParent, "", "usb-1.2/input0");
    addGamepadCaps(beforePad);
    DeviceInfo beforeAxis = makeNode("/dev/input/event3", "Xbox 360 Pad", 0x045E, 0x028E, hidParent, "", "usb-1.2/input0");
    addAxisOnlyCaps(beforeAxis);
    const auto before = ControllerGroupScanner::scan({beforePad, beforeAxis});
    CHECK_EQ(before.size(), static_cast<size_t>(1));

    // 重新连接后 event 节点号发生变化，物理身份不变
    DeviceInfo afterPad = makeNode("/dev/input/event7", "Xbox 360 Pad", 0x045E, 0x028E, hidParent, "", "usb-1.2/input0");
    addGamepadCaps(afterPad);
    DeviceInfo afterAxis = makeNode("/dev/input/event8", "Xbox 360 Pad", 0x045E, 0x028E, hidParent, "", "usb-1.2/input0");
    addAxisOnlyCaps(afterAxis);
    const auto after = ControllerGroupScanner::scan({afterPad, afterAxis});
    CHECK_EQ(after.size(), static_cast<size_t>(1));
    if (before.size() == 1 && after.size() == 1) {
        CHECK_EQ(before[0].groupId, after[0].groupId);
        CHECK_EQ(before[0].primaryPath, std::string("/dev/input/event2"));
        CHECK_EQ(after[0].primaryPath, std::string("/dev/input/event7"));
    }
}

TEST_CASE(physical_matcher_key_priority) {
    DeviceInfo info = makeNode("/dev/input/event2", "Pad", 1, 2, "/sys/parent", "uniq-x", "phys-x");
    CHECK_EQ(PhysicalDeviceMatcher::physicalKey(info), std::string("sysfs:/sys/parent"));
    info.sysfsParent.clear();
    CHECK_EQ(PhysicalDeviceMatcher::physicalKey(info), std::string("uniq:uniq-x"));
    info.uniq.clear();
    CHECK_EQ(PhysicalDeviceMatcher::physicalKey(info), std::string("phys:phys-x"));
    info.phys.clear();
    CHECK_EQ(PhysicalDeviceMatcher::physicalKey(info), std::string("node:/dev/input/event2"));

    DeviceInfo a = makeNode("/dev/input/event2", "Pad", 1, 2, "/sys/parent-a");
    DeviceInfo b = makeNode("/dev/input/event3", "Pad", 1, 2, "/sys/parent-a");
    DeviceInfo c = makeNode("/dev/input/event4", "Pad", 1, 2, "/sys/parent-b");
    CHECK_TRUE(PhysicalDeviceMatcher::samePhysicalDevice(a, b));
    CHECK_FALSE(PhysicalDeviceMatcher::samePhysicalDevice(a, c));
}

int main() {
    return jbtest::runAll();
}
