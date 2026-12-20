#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace joybridge {

struct DeviceMatcher {
    std::string bus = "any";  // any | usb | bluetooth | virtual
    int vendorId = -1;
    int productId = -1;
    std::string nameContains;
};

struct ProfileSettings {
    float deadzone = 0.15f;
    bool squareDeadzone = false;
    float sensitivity = 1.0f;
    float acceleration = 1.2f;
    float curveGamma = 2.0f;
    int outputRate = 120;
    float triggerThreshold = 0.5f;
    float triggerReleaseThreshold = 0.35f;
    float mouseSpeed = 1200.0f;  // 满偏转时的像素/秒
    float scrollSpeed = 8.0f;    // 满偏转时的滚轮格/秒
    float wasdEnterThreshold = 0.5f;
    float wasdExitThreshold = 0.35f;
    std::string triggerMode = "auto";  // auto | combined
};

struct MappingRule {
    std::string id;
    std::string sourceType;  // button | stick | hat | trigger | axis
    std::string sourceCode;  // A / LEFT_STICK / DPAD / LT ...
    std::vector<std::string> requireButtons;
    std::string mode = "hold";  // hold | toggle | tap | double_tap | long_press | repeat | analog | threshold

    std::string actionType;  // key | key_combination | mouse_button | mouse_move | mouse_scroll | wasd | arrow_keys
    std::string actionCode;  // 原始动作码（如 "SPACE" / "RIGHT"）
    std::vector<int> keyCodes;  // 解析后的 Linux KEY_* 代码（按触发顺序）
    int mouseButtonCode = 0;

    float sensitivity = 1.0f;
    float scrollAmount = 1.0f;
    int repeatIntervalMs = 50;
    int longPressMs = 500;
    int tapDurationMs = 40;
    float threshold = -1.0f;       // <0 时使用 settings.triggerThreshold
    float exitThreshold = -1.0f;   // <0 时使用 settings.triggerReleaseThreshold
    bool invertX = false;
    bool invertY = false;
};

struct Profile {
    int schemaVersion = 1;
    std::string profileId;
    std::string name;
    std::string description;
    bool enabled = true;
    DeviceMatcher deviceMatcher;
    ProfileSettings settings;
    std::vector<MappingRule> mappings;
};

class ConfigLoader {
public:
    static constexpr int kSupportedSchemaVersion = 1;

    // 解析并验证配置；失败时返回 false 并填充 errors（中文可读），不修改 out 以外的状态。
    static bool parseJson(const nlohmann::json& root, Profile& out, std::vector<std::string>& errors);
    static bool parseString(const std::string& text, Profile& out, std::vector<std::string>& errors);

    // 校验已解析的 Profile（解析阶段会调用）。
    static bool validate(const Profile& profile, std::vector<std::string>& errors);

    static nlohmann::json toJson(const Profile& profile);
};

}  // namespace joybridge
