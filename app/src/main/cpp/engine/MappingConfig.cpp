#include "MappingConfig.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>

#include "common/InputCodes.h"

namespace joybridge {
namespace {

using json = nlohmann::json;

bool isNumber(const json& value) {
    return value.is_number_integer() || value.is_number_unsigned() || value.is_number_float();
}

void readFloat(const json& obj, const char* key, float& target, float minValue, float maxValue,
               const std::string& context, std::vector<std::string>& errors) {
    if (!obj.contains(key) || obj[key].is_null()) {
        return;
    }
    const json& value = obj[key];
    if (!isNumber(value)) {
        errors.push_back(context + "." + key + " 必须是数字");
        return;
    }
    const float v = value.get<float>();
    if (v < minValue || v > maxValue) {
        errors.push_back(context + "." + key + " 超出范围 [" + std::to_string(minValue) + ", " + std::to_string(maxValue) + "]");
        return;
    }
    target = v;
}

void readInt(const json& obj, const char* key, int& target, int minValue, int maxValue,
             const std::string& context, std::vector<std::string>& errors) {
    if (!obj.contains(key) || obj[key].is_null()) {
        return;
    }
    const json& value = obj[key];
    if (!value.is_number_integer() && !value.is_number_unsigned()) {
        errors.push_back(context + "." + key + " 必须是整数");
        return;
    }
    const int v = value.get<int>();
    if (v < minValue || v > maxValue) {
        errors.push_back(context + "." + key + " 超出范围 [" + std::to_string(minValue) + ", " + std::to_string(maxValue) + "]");
        return;
    }
    target = v;
}

void readBool(const json& obj, const char* key, bool& target, const std::string& context,
              std::vector<std::string>& errors) {
    if (!obj.contains(key) || obj[key].is_null()) {
        return;
    }
    if (!obj[key].is_boolean()) {
        errors.push_back(context + "." + key + " 必须是布尔值");
        return;
    }
    target = obj[key].get<bool>();
}

void readString(const json& obj, const char* key, std::string& target, const std::string& context,
                std::vector<std::string>& errors) {
    if (!obj.contains(key) || obj[key].is_null()) {
        return;
    }
    if (!obj[key].is_string()) {
        errors.push_back(context + "." + key + " 必须是字符串");
        return;
    }
    target = obj[key].get<std::string>();
}

bool isSupportedButtonSource(const std::string& code) {
    return buttonCodeFromCanonical(code) >= 0;
}

std::string normalizeCode(const std::string& code) {
    std::string out = code;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

std::string sortedRequireKey(const std::vector<std::string>& require) {
    std::vector<std::string> copy;
    copy.reserve(require.size());
    for (const auto& item : require) copy.push_back(normalizeCode(item));
    std::sort(copy.begin(), copy.end());
    std::string joined;
    for (const auto& item : copy) {
        joined += item;
        joined += "+";
    }
    return joined;
}

bool isValidSourceType(const std::string& type) {
    return type == "button" || type == "stick" || type == "hat" || type == "trigger" || type == "axis" ||
           type == "android_key";
}

bool isValidMode(const std::string& mode) {
    return mode == "hold" || mode == "toggle" || mode == "tap" || mode == "double_tap" || mode == "long_press" ||
           mode == "repeat" || mode == "analog" || mode == "threshold" || mode == "short_press";
}

bool isValidActionType(const std::string& type) {
    return type == "key" || type == "key_combination" || type == "mouse_button" || type == "mouse_move" ||
           type == "mouse_scroll" || type == "wasd" || type == "arrow_keys";
}

bool isValidProfileId(const std::string& id) {
    if (id.empty() || id.size() > 64) {
        return false;
    }
    for (unsigned char c : id) {
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.')) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool ConfigLoader::parseJson(const nlohmann::json& root, Profile& out, std::vector<std::string>& errors) {
    errors.clear();
    if (!root.is_object()) {
        errors.push_back("配置根节点必须是 JSON 对象");
        return false;
    }
    Profile profile;
    profile.schemaVersion = kSupportedSchemaVersion;
    if (!root.contains("schemaVersion") || !root["schemaVersion"].is_number_integer()) {
        errors.push_back("缺少必填字段 schemaVersion（整数）");
    } else {
        profile.schemaVersion = root["schemaVersion"].get<int>();
        if (profile.schemaVersion != kSupportedSchemaVersion) {
            errors.push_back("不支持的配置版本 schemaVersion=" + std::to_string(profile.schemaVersion) +
                             "，当前仅支持版本 " + std::to_string(kSupportedSchemaVersion));
        }
    }

    if (!root.contains("profileId") || !root["profileId"].is_string()) {
        errors.push_back("缺少必填字段 profileId");
    } else {
        profile.profileId = root["profileId"].get<std::string>();
    }
    if (!root.contains("name") || !root["name"].is_string()) {
        errors.push_back("缺少必填字段 name");
    } else {
        profile.name = root["name"].get<std::string>();
    }
    readString(root, "description", profile.description, "profile", errors);
    readBool(root, "enabled", profile.enabled, "profile", errors);

    if (root.contains("deviceMatcher") && !root["deviceMatcher"].is_null()) {
        if (!root["deviceMatcher"].is_object()) {
            errors.push_back("deviceMatcher 必须是对象");
        } else {
            const json& matcher = root["deviceMatcher"];
            readString(matcher, "bus", profile.deviceMatcher.bus, "deviceMatcher", errors);
            if (matcher.contains("vendorId") && !matcher["vendorId"].is_null()) {
                if (!matcher["vendorId"].is_number_integer()) {
                    errors.push_back("deviceMatcher.vendorId 必须是整数或 null");
                } else {
                    profile.deviceMatcher.vendorId = matcher["vendorId"].get<int>();
                }
            }
            if (matcher.contains("productId") && !matcher["productId"].is_null()) {
                if (!matcher["productId"].is_number_integer()) {
                    errors.push_back("deviceMatcher.productId 必须是整数或 null");
                } else {
                    profile.deviceMatcher.productId = matcher["productId"].get<int>();
                }
            }
            if (matcher.contains("nameContains") && !matcher["nameContains"].is_null()) {
                if (!matcher["nameContains"].is_string()) {
                    errors.push_back("deviceMatcher.nameContains 必须是字符串或 null");
                } else {
                    profile.deviceMatcher.nameContains = matcher["nameContains"].get<std::string>();
                }
            }
        }
    }

    if (root.contains("settings") && !root["settings"].is_null()) {
        if (!root["settings"].is_object()) {
            errors.push_back("settings 必须是对象");
        } else {
            const json& s = root["settings"];
            readFloat(s, "deadzone", profile.settings.deadzone, 0.0f, 0.9f, "settings", errors);
            readBool(s, "squareDeadzone", profile.settings.squareDeadzone, "settings", errors);
            readFloat(s, "sensitivity", profile.settings.sensitivity, 0.05f, 10.0f, "settings", errors);
            readFloat(s, "acceleration", profile.settings.acceleration, 0.1f, 5.0f, "settings", errors);
            readFloat(s, "curveGamma", profile.settings.curveGamma, 0.1f, 5.0f, "settings", errors);
            readInt(s, "outputRate", profile.settings.outputRate, 20, 500, "settings", errors);
            readFloat(s, "triggerThreshold", profile.settings.triggerThreshold, 0.05f, 0.95f, "settings", errors);
            readFloat(s, "triggerReleaseThreshold", profile.settings.triggerReleaseThreshold, 0.0f, 0.9f, "settings", errors);
            readFloat(s, "mouseSpeed", profile.settings.mouseSpeed, 10.0f, 20000.0f, "settings", errors);
            readFloat(s, "scrollSpeed", profile.settings.scrollSpeed, 0.1f, 100.0f, "settings", errors);
            readFloat(s, "wasdEnterThreshold", profile.settings.wasdEnterThreshold, 0.05f, 0.95f, "settings", errors);
            readFloat(s, "wasdExitThreshold", profile.settings.wasdExitThreshold, 0.0f, 0.9f, "settings", errors);
            readString(s, "triggerMode", profile.settings.triggerMode, "settings", errors);
            if (profile.settings.triggerMode != "auto" && profile.settings.triggerMode != "combined") {
                errors.push_back("settings.triggerMode 只能是 auto 或 combined");
            }
            if (profile.settings.triggerReleaseThreshold >= profile.settings.triggerThreshold) {
                errors.push_back("settings.triggerReleaseThreshold 必须小于 triggerThreshold（形成迟滞）");
            }
            if (profile.settings.wasdExitThreshold >= profile.settings.wasdEnterThreshold) {
                errors.push_back("settings.wasdExitThreshold 必须小于 wasdEnterThreshold（形成迟滞）");
            }
        }
    }

    if (!root.contains("mappings") || !root["mappings"].is_array()) {
        errors.push_back("缺少必填字段 mappings（数组）");
    } else {
        int index = 0;
        for (const json& item : root["mappings"]) {
            const std::string ctx = "mappings[" + std::to_string(index) + "]";
            ++index;
            if (!item.is_object()) {
                errors.push_back(ctx + " 必须是对象");
                continue;
            }
            MappingRule rule;
            readString(item, "id", rule.id, ctx, errors);
            readString(item, "mode", rule.mode, ctx, errors);

            if (!item.contains("source") || !item["source"].is_object()) {
                errors.push_back(ctx + ".source 必须是对象");
                continue;
            }
            const json& source = item["source"];
            readString(source, "type", rule.sourceType, ctx + ".source", errors);
            readString(source, "code", rule.sourceCode, ctx + ".source", errors);
            rule.sourceCode = normalizeCode(rule.sourceCode);
            if (rule.sourceType == "android_key") {
                // 接受 ANDROID_BACK / KEYCODE_BACK 等写法，统一规范化为 ANDROID_* 标准名称
                const std::string canonical = canonicalAndroidKeyName(rule.sourceCode);
                if (!canonical.empty()) {
                    rule.sourceCode = canonical;
                }
            }

            if (item.contains("require") && !item["require"].is_null()) {
                if (!item["require"].is_array()) {
                    errors.push_back(ctx + ".require 必须是按钮名称数组");
                } else {
                    for (const json& req : item["require"]) {
                        if (!req.is_string()) {
                            errors.push_back(ctx + ".require 只能包含字符串");
                        } else {
                            rule.requireButtons.push_back(normalizeCode(req.get<std::string>()));
                        }
                    }
                }
            }

            if (!item.contains("action") || !item["action"].is_object()) {
                errors.push_back(ctx + ".action 必须是对象");
                continue;
            }
            const json& action = item["action"];
            readString(action, "type", rule.actionType, ctx + ".action", errors);
            readString(action, "code", rule.actionCode, ctx + ".action", errors);
            readFloat(action, "sensitivity", rule.sensitivity, 0.05f, 10.0f, ctx + ".action", errors);
            readFloat(action, "amount", rule.scrollAmount, 0.1f, 100.0f, ctx + ".action", errors);
            readBool(action, "invertX", rule.invertX, ctx + ".action", errors);
            readBool(action, "invertY", rule.invertY, ctx + ".action", errors);
            readFloat(action, "threshold", rule.threshold, 0.05f, 0.95f, ctx + ".action", errors);
            readFloat(action, "releaseThreshold", rule.exitThreshold, 0.0f, 0.9f, ctx + ".action", errors);
            readInt(item, "repeatIntervalMs", rule.repeatIntervalMs, 10, 2000, ctx, errors);
            readInt(item, "longPressMs", rule.longPressMs, 100, 5000, ctx, errors);
            readInt(item, "tapDurationMs", rule.tapDurationMs, 10, 500, ctx, errors);

            // 单个键动作：解析 action.code 为 Linux 键码
            if (rule.actionType == "key" && rule.keyCodes.empty()) {
                const int keyCode = keyCodeFromName(rule.actionCode);
                if (keyCode >= 0) {
                    rule.keyCodes.push_back(keyCode);
                }
            }
            // 鼠标按键动作：解析 action.code 为 Linux BTN_* 代码
            if (rule.actionType == "mouse_button") {
                const int buttonCode = mouseButtonCodeFromName(rule.actionCode);
                if (buttonCode >= 0) {
                    rule.mouseButtonCode = buttonCode;
                }
            }

            // key_combination 的 codes 数组
            if (action.contains("codes") && !action["codes"].is_null()) {
                if (!action["codes"].is_array()) {
                    errors.push_back(ctx + ".action.codes 必须是字符串数组");
                } else {
                    for (const json& codeItem : action["codes"]) {
                        if (!codeItem.is_string()) {
                            errors.push_back(ctx + ".action.codes 只能包含字符串");
                            continue;
                        }
                        const std::string keyName = codeItem.get<std::string>();
                        const int keyCode = keyCodeFromName(keyName);
                        if (keyCode < 0) {
                            errors.push_back(ctx + ".action.codes 包含不存在的键码: " + keyName);
                        } else {
                            rule.keyCodes.push_back(keyCode);
                        }
                    }
                }
            }
            profile.mappings.push_back(std::move(rule));
        }
    }

    if (!errors.empty()) {
        return false;
    }
    if (!validate(profile, errors)) {
        return false;
    }
    out = std::move(profile);
    return true;
}

bool ConfigLoader::parseString(const std::string& text, Profile& out, std::vector<std::string>& errors) {
    errors.clear();
    try {
        const json root = json::parse(text);
        return parseJson(root, out, errors);
    } catch (const json::parse_error& e) {
        errors.push_back(std::string("JSON 语法错误: ") + e.what());
        return false;
    }
}

bool ConfigLoader::validate(const Profile& profile, std::vector<std::string>& errors) {
    if (profile.schemaVersion != kSupportedSchemaVersion) {
        errors.push_back("不支持的 schemaVersion: " + std::to_string(profile.schemaVersion));
    }
    if (!isValidProfileId(profile.profileId)) {
        errors.push_back("profileId 非法：只能包含字母、数字、下划线、短横线和点，长度 1-64");
    }
    if (profile.name.empty()) {
        errors.push_back("配置名称不能为空");
    }
    if (profile.deviceMatcher.bus != "any" && profile.deviceMatcher.bus != "usb" &&
        profile.deviceMatcher.bus != "bluetooth" && profile.deviceMatcher.bus != "virtual") {
        errors.push_back("deviceMatcher.bus 只能是 any/usb/bluetooth/virtual");
    }
    const ProfileSettings& s = profile.settings;
    if (s.deadzone < 0.0f || s.deadzone > 0.9f) {
        errors.push_back("死区参数非法：deadzone 必须在 0.0 到 0.9 之间");
    }
    if (s.curveGamma < 0.1f || s.curveGamma > 5.0f) {
        errors.push_back("曲线参数非法：curveGamma 必须在 0.1 到 5.0 之间");
    }
    if (s.sensitivity < 0.05f || s.sensitivity > 10.0f) {
        errors.push_back("灵敏度参数非法：sensitivity 必须在 0.05 到 10.0 之间");
    }
    if (s.outputRate < 20 || s.outputRate > 500) {
        errors.push_back("输出频率参数非法：outputRate 必须在 20 到 500 之间");
    }
    if (s.triggerReleaseThreshold >= s.triggerThreshold) {
        errors.push_back("扳机迟滞参数非法：releaseThreshold 必须小于 threshold");
    }

    std::set<std::string> ids;
    std::set<std::string> conflictKeys;
    for (const MappingRule& rule : profile.mappings) {
        const std::string ctx = "映射规则 " + (rule.id.empty() ? std::string("<未命名>") : rule.id);
        if (rule.id.empty()) {
            errors.push_back("映射规则缺少 id");
        } else if (!ids.insert(rule.id).second) {
            errors.push_back("映射规则 id 重复: " + rule.id);
        }
        if (!isValidSourceType(rule.sourceType)) {
            errors.push_back(ctx + " 的来源类型无效: " + rule.sourceType);
            continue;
        }
        if (!isValidMode(rule.mode)) {
            errors.push_back(ctx + " 的映射模式无效: " + rule.mode);
            continue;
        }
        if (!isValidActionType(rule.actionType)) {
            errors.push_back(ctx + " 的输出动作类型无效: " + rule.actionType);
            continue;
        }

        // 来源编码校验
        if (rule.sourceType == "button") {
            if (!isSupportedButtonSource(rule.sourceCode)) {
                errors.push_back(ctx + " 的来源按钮不存在: " + rule.sourceCode);
            }
        } else if (rule.sourceType == "stick") {
            if (rule.sourceCode != "LEFT_STICK" && rule.sourceCode != "RIGHT_STICK") {
                errors.push_back(ctx + " 的摇杆来源无效: " + rule.sourceCode + "（应为 LEFT_STICK/RIGHT_STICK）");
            }
        } else if (rule.sourceType == "hat") {
            if (rule.sourceCode != "DPAD" && rule.sourceCode != "HAT0" && !isSupportedButtonSource(rule.sourceCode)) {
                errors.push_back(ctx + " 的十字键来源无效: " + rule.sourceCode + "（应为 DPAD/HAT0 或 DPAD_*）");
            }
        } else if (rule.sourceType == "trigger") {
            if (rule.sourceCode != "LT" && rule.sourceCode != "RT" && rule.sourceCode != "LEFT_TRIGGER" &&
                rule.sourceCode != "RIGHT_TRIGGER") {
                errors.push_back(ctx + " 的扳机来源无效: " + rule.sourceCode + "（应为 LT/RT）");
            }
        } else if (rule.sourceType == "axis") {
            if (axisCodeFromCanonical(rule.sourceCode) < 0) {
                errors.push_back(ctx + " 的轴来源无效: " + rule.sourceCode);
            }
        } else if (rule.sourceType == "android_key") {
            if (!isAndroidNativeKeyName(rule.sourceCode)) {
                errors.push_back(ctx + " 的安卓系统按键来源无效: " + rule.sourceCode +
                                 "（应为 ANDROID_BACK/ANDROID_MENU/ANDROID_HOME/ANDROID_VOLUME_UP/" +
                                 "ANDROID_VOLUME_DOWN/ANDROID_POWER/ANDROID_SEARCH 等）");
            }
        }

        for (const auto& req : rule.requireButtons) {
            if (!isSupportedButtonSource(req)) {
                errors.push_back(ctx + " 的组合条件包含不存在的按钮: " + req);
            }
            if (rule.sourceType == "button" && req == rule.sourceCode) {
                errors.push_back(ctx + " 的组合条件不能与来源按钮相同: " + req);
            }
        }

        // 模式与来源/动作的兼容性
        if (rule.mode == "analog") {
            if (rule.sourceType != "stick" && rule.sourceType != "trigger" && rule.sourceType != "axis") {
                errors.push_back(ctx + "：analog 模式只能用于摇杆/扳机/轴来源");
            }
            if (rule.actionType != "mouse_move" && rule.actionType != "mouse_scroll" &&
                rule.actionType != "wasd" && rule.actionType != "arrow_keys") {
                errors.push_back(ctx + "：analog 模式的输出动作只能是 mouse_move/mouse_scroll/wasd/arrow_keys");
            }
        }
        if (rule.actionType == "mouse_move") {
            if (rule.sourceType != "stick" && rule.sourceType != "axis") {
                errors.push_back(ctx + "：mouse_move 动作需要摇杆或轴来源");
            }
            if (rule.mode != "analog") {
                errors.push_back(ctx + "：mouse_move 动作必须使用 analog 模式");
            }
        }
        if (rule.actionType == "wasd" && (rule.sourceType != "stick" || rule.mode != "analog")) {
            errors.push_back(ctx + "：wasd 动作需要 stick 来源与 analog 模式");
        }
        if (rule.actionType == "arrow_keys") {
            if (rule.sourceType != "stick" && rule.sourceType != "hat") {
                errors.push_back(ctx + "：arrow_keys 动作需要 stick 或 hat 来源");
            }
        }
        if (rule.actionType == "mouse_scroll" && rule.sourceType == "button" && rule.mode == "analog") {
            errors.push_back(ctx + "：按钮来源不能使用 analog 模式");
        }

        // 动作参数校验
        if (rule.actionType == "key") {
            if (rule.keyCodes.size() != 1) {
                const int keyCode = keyCodeFromName(rule.actionCode);
                if (keyCode < 0) {
                    errors.push_back(ctx + " 的目标键码不存在: " + rule.actionCode);
                }
            }
        } else if (rule.actionType == "key_combination") {
            if (rule.keyCodes.empty()) {
                errors.push_back(ctx + "：key_combination 需要至少一个有效键码（action.codes）");
            } else if (rule.keyCodes.size() > 8) {
                errors.push_back(ctx + "：key_combination 最多支持 8 个键码");
            }
        } else if (rule.actionType == "mouse_button") {
            if (mouseButtonCodeFromName(rule.actionCode) < 0) {
                errors.push_back(ctx + " 的鼠标按键无效: " + rule.actionCode);
            }
        }
        if (rule.threshold >= 0.0f && rule.exitThreshold >= 0.0f && rule.exitThreshold >= rule.threshold) {
            errors.push_back(ctx + "：releaseThreshold 必须小于 threshold");
        }
        if (rule.threshold > 0.0f && rule.threshold <= s.triggerReleaseThreshold) {
            errors.push_back(ctx + "：threshold 必须大于全局 triggerReleaseThreshold");
        }

        // 映射冲突：相同来源、相同组合条件、相同模式且相同输出动作视为重复冲突；
        // 同一按键映射到多个不同动作（例如同时触发键盘键与鼠标键）是允许的。
        std::string actionSignature = rule.actionType + ":";
        if (rule.actionType == "key") {
            actionSignature += rule.actionCode.empty() && rule.keyCodes.size() == 1 ? preferredKeyName(rule.keyCodes[0]) : rule.actionCode;
        } else if (rule.actionType == "key_combination") {
            for (int code : rule.keyCodes) actionSignature += preferredKeyName(code) + "+";
        } else if (rule.actionType == "mouse_button") {
            actionSignature += rule.actionCode;
        }
        const std::string conflictKey = rule.sourceType + "|" + rule.sourceCode + "|" + rule.mode + "|" +
                                        sortedRequireKey(rule.requireButtons) + "|" + actionSignature;
        if (!conflictKeys.insert(conflictKey).second) {
            errors.push_back(ctx + " 与已有规则冲突（相同来源/组合条件/模式）");
        }
    }
    return errors.empty();
}

nlohmann::json ConfigLoader::toJson(const Profile& profile) {
    json root;
    root["schemaVersion"] = profile.schemaVersion;
    root["profileId"] = profile.profileId;
    root["name"] = profile.name;
    root["description"] = profile.description;
    root["enabled"] = profile.enabled;

    json matcher;
    matcher["bus"] = profile.deviceMatcher.bus;
    matcher["vendorId"] = profile.deviceMatcher.vendorId >= 0 ? json(profile.deviceMatcher.vendorId) : json(nullptr);
    matcher["productId"] = profile.deviceMatcher.productId >= 0 ? json(profile.deviceMatcher.productId) : json(nullptr);
    matcher["nameContains"] = profile.deviceMatcher.nameContains.empty() ? json(nullptr) : json(profile.deviceMatcher.nameContains);
    root["deviceMatcher"] = matcher;

    const ProfileSettings& s = profile.settings;
    root["settings"] = {
        {"deadzone", s.deadzone},
        {"squareDeadzone", s.squareDeadzone},
        {"sensitivity", s.sensitivity},
        {"acceleration", s.acceleration},
        {"curveGamma", s.curveGamma},
        {"outputRate", s.outputRate},
        {"triggerThreshold", s.triggerThreshold},
        {"triggerReleaseThreshold", s.triggerReleaseThreshold},
        {"mouseSpeed", s.mouseSpeed},
        {"scrollSpeed", s.scrollSpeed},
        {"wasdEnterThreshold", s.wasdEnterThreshold},
        {"wasdExitThreshold", s.wasdExitThreshold},
        {"triggerMode", s.triggerMode},
    };

    json mappings = json::array();
    for (const MappingRule& rule : profile.mappings) {
        json item;
        item["id"] = rule.id;
        item["source"] = {{"type", rule.sourceType}, {"code", rule.sourceCode}};
        if (!rule.requireButtons.empty()) {
            item["require"] = rule.requireButtons;
        }
        item["mode"] = rule.mode;
        json action;
        action["type"] = rule.actionType;
        if (rule.actionType == "key") {
            action["code"] = rule.actionCode.empty() ? preferredKeyName(rule.keyCodes.empty() ? -1 : rule.keyCodes[0]) : rule.actionCode;
        } else if (rule.actionType == "key_combination") {
            json codes = json::array();
            for (int code : rule.keyCodes) {
                codes.push_back(preferredKeyName(code));
            }
            action["codes"] = codes;
        } else if (rule.actionType == "mouse_button") {
            action["code"] = rule.actionCode;
        } else if (rule.actionType == "mouse_move") {
            action["sensitivity"] = rule.sensitivity;
            action["invertX"] = rule.invertX;
            action["invertY"] = rule.invertY;
        } else if (rule.actionType == "mouse_scroll") {
            action["amount"] = rule.scrollAmount;
        } else if (rule.actionType == "wasd") {
            action["sensitivity"] = rule.sensitivity;
            action["invertX"] = rule.invertX;
            action["invertY"] = rule.invertY;
        } else if (rule.actionType == "arrow_keys") {
            action["invertX"] = rule.invertX;
            action["invertY"] = rule.invertY;
        }
        if (rule.mode == "repeat") {
            item["repeatIntervalMs"] = rule.repeatIntervalMs;
        }
        if (rule.mode == "long_press") {
            item["longPressMs"] = rule.longPressMs;
        }
        if (rule.mode == "tap" || rule.mode == "double_tap") {
            item["tapDurationMs"] = rule.tapDurationMs;
        }
        item["action"] = action;
        mappings.push_back(item);
    }
    root["mappings"] = mappings;
    return root;
}

}  // namespace joybridge
