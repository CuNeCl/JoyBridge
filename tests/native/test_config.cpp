#include <linux/input-event-codes.h>
#include <nlohmann/json.hpp>

#include "TestHarness.h"
#include "engine/MappingConfig.h"

using namespace joybridge;
using json = nlohmann::json;

namespace {

const char* kDesktopProfile = R"({
  "schemaVersion": 1,
  "profileId": "desktop_control",
  "name": "桌面控制",
  "description": "使用手柄控制 Android 桌面",
  "enabled": true,
  "deviceMatcher": {"bus": "any", "vendorId": null, "productId": null, "nameContains": null},
  "settings": {"deadzone": 0.15, "sensitivity": 1.0, "acceleration": 1.2, "outputRate": 120},
  "mappings": [
    {"id": "a_to_space", "source": {"type": "button", "code": "A"}, "mode": "hold", "action": {"type": "key", "code": "SPACE"}},
    {"id": "b_to_right", "source": {"type": "button", "code": "B"}, "mode": "hold", "action": {"type": "mouse_button", "code": "RIGHT"}},
    {"id": "left_stick_mouse", "source": {"type": "stick", "code": "LEFT_STICK"}, "mode": "analog", "action": {"type": "mouse_move", "sensitivity": 1.5}}
  ]
})";

bool expectInvalid(const std::string& text, const std::string& keyword) {
    Profile profile;
    std::vector<std::string> errors;
    const bool ok = ConfigLoader::parseString(text, profile, errors);
    if (ok) {
        std::printf("  expected invalid but parsed ok: %s\n", keyword.c_str());
        return false;
    }
    std::string joined;
    for (const auto& e : errors) joined += e + "; ";
    if (joined.find(keyword) == std::string::npos) {
        std::printf("  expected error containing '%s' but got: %s\n", keyword.c_str(), joined.c_str());
        return false;
    }
    return true;
}

}  // namespace

TEST_CASE(config_parse_valid_profile) {
    Profile profile;
    std::vector<std::string> errors;
    CHECK_TRUE(ConfigLoader::parseString(kDesktopProfile, profile, errors));
    CHECK_TRUE(errors.empty());
    CHECK_EQ(profile.profileId, std::string("desktop_control"));
    CHECK_EQ(profile.name, std::string("桌面控制"));
    CHECK_EQ(profile.mappings.size(), static_cast<size_t>(3));
    CHECK_NEAR(profile.settings.deadzone, 0.15f, 1e-6);
    CHECK_EQ(profile.mappings[0].id, std::string("a_to_space"));
    CHECK_EQ(profile.mappings[0].keyCodes.size(), static_cast<size_t>(1));
    if (profile.mappings[0].keyCodes.size() == 1) {
        CHECK_EQ(profile.mappings[0].keyCodes[0], KEY_SPACE);
    }
    CHECK_EQ(profile.mappings[1].mouseButtonCode, BTN_RIGHT);
    CHECK_NEAR(profile.mappings[2].sensitivity, 1.5f, 1e-6);
}

TEST_CASE(config_round_trip_to_json) {
    Profile profile;
    std::vector<std::string> errors;
    CHECK_TRUE(ConfigLoader::parseString(kDesktopProfile, profile, errors));
    const json exported = ConfigLoader::toJson(profile);
    Profile reparsed;
    CHECK_TRUE(ConfigLoader::parseJson(exported, reparsed, errors));
    CHECK_EQ(reparsed.profileId, profile.profileId);
    CHECK_EQ(reparsed.mappings.size(), profile.mappings.size());
    if (reparsed.mappings.size() == 3) {
        CHECK_TRUE(!reparsed.mappings[0].keyCodes.empty() && reparsed.mappings[0].keyCodes[0] == KEY_SPACE);
        CHECK_EQ(reparsed.mappings[1].mouseButtonCode, BTN_RIGHT);
        CHECK_EQ(reparsed.mappings[2].actionType, std::string("mouse_move"));
    }
}

TEST_CASE(config_schema_version_checks) {
    CHECK_TRUE(expectInvalid(R"({"profileId":"a","name":"n","mappings":[]})", "schemaVersion"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":2,"profileId":"a","name":"n","mappings":[]})", "不支持的配置版本"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"name":"n","mappings":[]})", "profileId"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","mappings":[]})", "name"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n"})", "mappings"));
    CHECK_TRUE(expectInvalid("not json at all", "JSON 语法错误"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a b","name":"n","mappings":[]})", "profileId 非法"));
}

TEST_CASE(config_numeric_range_validation) {
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","settings":{"deadzone":1.5},"mappings":[]})", "deadzone"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","settings":{"curveGamma":0.0},"mappings":[]})", "curveGamma"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","settings":{"sensitivity":100},"mappings":[]})", "sensitivity"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","settings":{"outputRate":5000},"mappings":[]})", "outputRate"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","settings":{"triggerThreshold":0.4,"triggerReleaseThreshold":0.6},"mappings":[]})", "triggerReleaseThreshold"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","settings":{"wasdEnterThreshold":0.4,"wasdExitThreshold":0.6},"mappings":[]})", "wasdExitThreshold"));
}

TEST_CASE(config_source_and_action_validation) {
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","mappings":[
        {"id":"r1","source":{"type":"button","code":"NOPE"},"mode":"hold","action":{"type":"key","code":"SPACE"}}]})", "来源按钮不存在"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","mappings":[
        {"id":"r1","source":{"type":"joystick","code":"A"},"mode":"hold","action":{"type":"key","code":"SPACE"}}]})", "来源类型无效"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","mappings":[
        {"id":"r1","source":{"type":"button","code":"A"},"mode":"hold","action":{"type":"key","code":"NOT_A_KEY"}}]})", "目标键码不存在"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","mappings":[
        {"id":"r1","source":{"type":"button","code":"A"},"mode":"hold","action":{"type":"teleport","code":"X"}}]})", "输出动作类型无效"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","mappings":[
        {"id":"r1","source":{"type":"button","code":"A"},"mode":"hold","action":{"type":"mouse_button","code":"SIDEWAYS"}}]})", "鼠标按键无效"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","mappings":[
        {"id":"r1","source":{"type":"button","code":"A"},"mode":"analog","action":{"type":"mouse_move"}}]})", "analog 模式只能用于"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","mappings":[
        {"id":"r1","source":{"type":"button","code":"A"},"mode":"hold","action":{"type":"wasd"}}]})", "wasd 动作需要"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","mappings":[
        {"id":"r1","source":{"type":"button","code":"A"},"require":["A"],"mode":"hold","action":{"type":"key","code":"SPACE"}}]})", "不能与来源按钮相同"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","mappings":[
        {"id":"r1","source":{"type":"button","code":"A"},"require":["LB"],"mode":"hold","action":{"type":"key_combination","codes":[]}}]})", "至少一个有效键码"));
}

TEST_CASE(config_conflict_validation) {
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","mappings":[
        {"id":"dup","source":{"type":"button","code":"A"},"mode":"hold","action":{"type":"key","code":"SPACE"}},
        {"id":"dup","source":{"type":"button","code":"B"},"mode":"hold","action":{"type":"key","code":"ENTER"}}]})", "id 重复"));
    CHECK_TRUE(expectInvalid(R"({"schemaVersion":1,"profileId":"a","name":"n","mappings":[
        {"id":"r1","source":{"type":"button","code":"A"},"mode":"hold","action":{"type":"key","code":"SPACE"}},
        {"id":"r2","source":{"type":"button","code":"A"},"mode":"hold","action":{"type":"key","code":"SPACE"}}]})", "与已有规则冲突"));
}

int main() {
    return jbtest::runAll();
}
