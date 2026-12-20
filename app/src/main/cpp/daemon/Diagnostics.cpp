#include "Diagnostics.h"

#include <fcntl.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#include "common/InputCodes.h"
#include "common/Version.h"
#include "device/DeviceClassifier.h"
#include "device/DeviceManager.h"
#include "device/EvdevDevice.h"
#include "ipc/SocketClient.h"
#include "output/VirtualKeyboard.h"
#include "output/VirtualMouse.h"

namespace joybridge {
namespace {

using json = nlohmann::json;

std::string canonicalOrKeyName(int code) {
    const std::string canonical = canonicalButtonName(code);
    if (!canonical.empty()) {
        return canonical;
    }
    const std::string name = keyName(code);
    if (!name.empty()) {
        return name;
    }
    return "KEY_" + std::to_string(code);
}

json deviceToJson(const DeviceInfo& info) {
    json j;
    j["path"] = info.path;
    j["name"] = info.name;
    j["phys"] = info.phys;
    j["uniq"] = info.uniq;
    j["sysfsPath"] = info.sysfsPath;
    j["sysfsParent"] = info.sysfsParent;
    j["busType"] = info.bustype;
    j["transport"] = info.transport();
    j["vendorId"] = info.vendor;
    j["productId"] = info.product;
    j["version"] = info.version;
    j["isGameController"] = info.isGameController;
    j["isVirtual"] = info.isVirtual();
    j["isJoyBridgeVirtual"] = DeviceClassifier::isJoyBridgeVirtual(info);
    j["capabilityFingerprint"] = info.capabilityFingerprint();

    json keys = json::array();
    for (uint16_t key : info.keys) {
        keys.push_back(canonicalOrKeyName(key));
    }
    j["keys"] = keys;

    json absAxes = json::array();
    for (uint16_t axis : info.absAxes) {
        json item;
        item["code"] = axis;
        const std::string axisName = canonicalAxisName(axis);
        item["name"] = axisName.empty() ? ("ABS_" + std::to_string(axis)) : axisName;
        auto it = info.absInfo.find(axis);
        if (it != info.absInfo.end()) {
            item["value"] = it->second.value;
            item["min"] = it->second.minimum;
            item["max"] = it->second.maximum;
            item["flat"] = it->second.flat;
            item["fuzz"] = it->second.fuzz;
        }
        absAxes.push_back(item);
    }
    j["absAxes"] = absAxes;
    return j;
}

}  // namespace

bool Diagnostics::isRoot() {
    return geteuid() == 0;
}

std::string Diagnostics::systemProperty(const char* name) {
#ifdef __ANDROID__
    char value[PROP_VALUE_MAX] = {};
    const int len = __system_property_get(name, value);
    if (len > 0) {
        return std::string(value, static_cast<size_t>(len));
    }
#else
    (void)name;
#endif
    return {};
}

std::string Diagnostics::kernelRelease() {
    struct utsname uts {};
    if (uname(&uts) == 0) {
        return std::string(uts.release) + " " + uts.version;
    }
    return "unknown";
}

std::string Diagnostics::selinuxStatus() {
    std::ifstream file("/sys/fs/selinux/enforce");
    if (!file.is_open()) {
        return "Disabled";
    }
    std::string value;
    std::getline(file, value);
    if (value == "1") return "Enforcing";
    if (value == "0") return "Permissive";
    return "Unknown";
}

bool Diagnostics::isDaemonRunning(const std::string& socketName) {
    SocketClient client;
    Error error;
    if (!client.connectTo(socketName, &error)) {
        return false;
    }
    SocketResponse response;
    const bool ok = client.sendRequest("PING", json::object(), response, &error, 800);
    client.close();
    return ok && response.ok;
}

int Diagnostics::selfTest(std::string& message) {
    // 1) evdev 扫描能力
    const auto devices = DeviceManager::scanAllDevices();
    // 2) uinput 真实创建与销毁测试
    Error error;
    VirtualKeyboard keyboard;
    if (!keyboard.create(&error)) {
        message = "虚拟键盘自检失败: " + error.toString();
        return 2;
    }
    keyboard.destroy();
    VirtualMouse mouse;
    if (!mouse.create(&error)) {
        message = "虚拟鼠标自检失败: " + error.toString();
        return 3;
    }
    mouse.destroy();
    std::ostringstream oss;
    oss << "self-test OK: evdev_devices=" << devices.size() << ", uinput keyboard/mouse created and destroyed";
    message = oss.str();
    return 0;
}

json Diagnostics::collect(const std::string& socketName, bool testUinput) {
    json report;
    report["daemonVersion"] = kJoyBridgeVersion;

    struct utsname uts {};
    std::string arch = "unknown";
    if (uname(&uts) == 0) {
        arch = uts.machine;
    }
    report["architecture"] = arch;
    report["kernel"] = kernelRelease();
    const std::string androidVersion = systemProperty("ro.build.version.release");
    const std::string androidSdk = systemProperty("ro.build.version.sdk");
    report["androidVersion"] = androidVersion;
    report["androidSdk"] = androidSdk.empty() ? 0 : std::atoi(androidSdk.c_str());
    report["root"] = isRoot();
    report["euid"] = static_cast<int>(geteuid());
    report["selinux"] = selinuxStatus();

    // uinput 检查
    json uinput;
    uinput["path"] = "/dev/uinput";
    const bool exists = access("/dev/uinput", F_OK) == 0;
    uinput["exists"] = exists;
    int openErrno = 0;
    const int fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        ::close(fd);
        uinput["accessible"] = true;
        uinput["errno"] = 0;
    } else {
        openErrno = errno;
        uinput["accessible"] = false;
        uinput["errno"] = openErrno;
    }
    if (testUinput) {
        Error error;
        VirtualKeyboard keyboard;
        if (keyboard.create(&error)) {
            keyboard.destroy();
            uinput["keyboard"] = "OK";
        } else {
            uinput["keyboard"] = "FAILED";
            uinput["keyboardError"] = error.toString();
        }
        VirtualMouse mouse;
        if (mouse.create(&error)) {
            mouse.destroy();
            uinput["mouse"] = "OK";
        } else {
            uinput["mouse"] = "FAILED";
            uinput["mouseError"] = error.toString();
        }
    } else {
        uinput["keyboard"] = "Not Tested";
        uinput["mouse"] = "Not Tested";
    }
    report["uinput"] = uinput;

    // evdev 设备
    const auto devices = DeviceManager::scanAllDevices();
    json inputDevices = json::array();
    for (const auto& device : devices) {
        inputDevices.push_back(deviceToJson(device));
    }
    report["inputDevices"] = inputDevices;

    const auto controllers = DeviceManager::scanControllers();
    json controllerArray = json::array();
    for (const auto& group : controllers) {
        controllerArray.push_back({
            {"groupId", group.groupId},
            {"name", group.name},
            {"transport", group.transport},
            {"busType", group.bus},
            {"vendorId", group.vendor},
            {"productId", group.product},
            {"primaryPath", group.primaryPath},
            {"nodeCount", group.nodes.size()},
        });
    }
    report["controllers"] = controllerArray;

    report["socket"] = {{"name", socketName}, {"daemonRunning", isDaemonRunning(socketName)}};

    const bool uinputOk = uinput["accessible"].get<bool>() && (uinput["keyboard"] == "OK" || !testUinput);
    const bool envReady = uinputOk && !controllers.empty();
    report["result"] = envReady ? "Environment inspection completed."
                                : "Environment inspection completed with warnings.";
    return report;
}

std::string Diagnostics::formatText(const json& report) {
    std::ostringstream oss;
    oss << "JoyBridge Diagnostics\n\n";
    oss << "Architecture: " << report.value("architecture", "unknown") << "\n";
    oss << "Kernel: " << report.value("kernel", "unknown") << "\n";
    if (report.value("androidVersion", "").empty()) {
        oss << "Android: (not Android)\n";
    } else {
        oss << "Android: " << report.value("androidVersion", "") << " (SDK " << report.value("androidSdk", 0) << ")\n";
    }
    oss << "Root: " << (report.value("root", false) ? "Available" : "Not Available")
        << " (euid=" << report.value("euid", -1) << ")\n";
    oss << "SELinux: " << report.value("selinux", "Unknown") << "\n\n";

    oss << "Input devices:\n";
    const json& devices = report["inputDevices"];
    if (devices.empty()) {
        oss << "  (none)\n";
    }
    int index = 0;
    for (const auto& device : devices) {
        oss << "  [" << index++ << "] " << device.value("path", "") << " \"" << device.value("name", "") << "\""
            << " (bus=0x" << std::hex << device.value("busType", 0) << std::dec
            << " vendor=0x" << std::hex << device.value("vendorId", 0)
            << " product=0x" << device.value("productId", 0) << std::dec
            << ", " << device.value("transport", "unknown")
            << ", controller=" << (device.value("isGameController", false) ? "true" : "false")
            << ", virtual=" << (device.value("isVirtual", false) ? "true" : "false") << ")\n";
        if (device.value("isGameController", false)) {
            oss << "      keys:";
            int count = 0;
            for (const auto& key : device["keys"]) {
                if (count < 24) {
                    oss << " " << key.get<std::string>();
                }
                ++count;
            }
            if (count > 24) oss << " ...(+" << (count - 24) << ")";
            oss << "\n      abs:";
            for (const auto& axis : device["absAxes"]) {
                oss << " " << axis.value("name", "") << "[" << axis.value("min", 0) << ".." << axis.value("max", 0)
                    << ", value=" << axis.value("value", 0) << "]";
            }
            oss << "\n";
        }
    }

    oss << "\nControllers:\n";
    const json& controllers = report["controllers"];
    if (controllers.empty()) {
        oss << "  (none)\n";
    }
    index = 0;
    for (const auto& controller : controllers) {
        oss << "  Controller " << index++ << ": " << controller.value("name", "")
            << " (" << controller.value("transport", "unknown") << ", group=" << controller.value("groupId", "")
            << ", node=" << controller.value("primaryPath", "") << ")\n";
    }

    const json& uinput = report["uinput"];
    oss << "\nUinput:\n";
    oss << "  Device: " << (uinput.value("exists", false) ? "Available" : "Missing")
        << " (" << uinput.value("path", "/dev/uinput")
        << (uinput.value("accessible", false) ? "" : ", inaccessible errno=" + std::to_string(uinput.value("errno", 0)))
        << ")\n";
    oss << "  Keyboard: " << uinput.value("keyboard", "Not Tested") << "\n";
    oss << "  Mouse: " << uinput.value("mouse", "Not Tested") << "\n";
    if (uinput.contains("keyboardError")) {
        oss << "  Keyboard Error: " << uinput.value("keyboardError", "") << "\n";
    }
    if (uinput.contains("mouseError")) {
        oss << "  Mouse Error: " << uinput.value("mouseError", "") << "\n";
    }

    const json& socket = report["socket"];
    oss << "\nSocket:\n  @" << socket.value("name", "") << ": "
        << (socket.value("daemonRunning", false) ? "daemon running" : "not running") << "\n";

    oss << "\nResult:\n  " << report.value("result", "") << "\n";
    return oss.str();
}

}  // namespace joybridge
