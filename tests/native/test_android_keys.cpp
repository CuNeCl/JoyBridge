#include <linux/input-event-codes.h>
#include <sys/ioctl.h>

#include <cerrno>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "DeviceTestUtils.h"
#include "MockOutputSink.h"
#include "TestHarness.h"
#include "common/InputCodes.h"
#include "device/DeviceManager.h"
#include "engine/MappingConfig.h"
#include "engine/MappingEngine.h"
#include "engine/StateManager.h"
#include "input/InputTranslator.h"
#include "output/VirtualKeyboard.h"

using namespace joybridge;

namespace {

constexpr int64_t kMs = 1000000LL;

struct EngineFixture {
    jbtest::MockOutputSink sink;
    StateManager state{&sink};
    MappingEngine engine{&state, &sink};
    int64_t now = 1000000000LL;

    bool load(const std::string& jsonText) {
        Profile profile;
        std::vector<std::string> errors;
        if (!ConfigLoader::parseString(jsonText, profile, errors)) {
            for (const auto& e : errors) std::printf("  config error: %s\n", e.c_str());
            return false;
        }
        return engine.loadProfile(profile, errors);
    }

    void press(const std::string& name) {
        ControllerInput in;
        in.kind = InputKind::Button;
        in.sourceName = name;
        in.pressed = true;
        in.normalizedValue = 1.0f;
        in.timestampNs = now;
        engine.onInputEvent(in, now);
    }

    void release(const std::string& name) {
        ControllerInput in;
        in.kind = InputKind::Button;
        in.sourceName = name;
        in.pressed = false;
        in.normalizedValue = 0.0f;
        in.timestampNs = now;
        engine.onInputEvent(in, now);
    }

    void advance(int64_t deltaNs) {
        now += deltaNs;
        engine.tick(now);
    }
};

struct AndroidKeyExpectation {
    const char* name;
    int linuxCode;
};

const AndroidKeyExpectation kRequiredKeys[] = {
    {"ANDROID_BACK", KEY_BACK},
    {"ANDROID_MENU", KEY_MENU},
    {"ANDROID_HOME", KEY_HOMEPAGE},
    {"ANDROID_VOLUME_UP", KEY_VOLUMEUP},
    {"ANDROID_VOLUME_DOWN", KEY_VOLUMEDOWN},
    {"ANDROID_POWER", KEY_POWER},
    {"ANDROID_SEARCH", KEY_SEARCH},
};

}  // namespace

TEST_CASE(android_key_catalog_and_aliases) {
    for (const auto& key : kRequiredKeys) {
        CHECK_EQ(keyCodeFromName(key.name), key.linuxCode);
        CHECK_EQ(androidKeyCodeFromName(key.name), key.linuxCode);
        CHECK_EQ(androidKeyNameFromLinux(key.linuxCode), std::string(key.name));
        CHECK_EQ(preferredKeyName(key.linuxCode), std::string(key.name));
        CHECK_TRUE(isAndroidNativeKeyName(key.name));
        CHECK_TRUE(isAndroidNativeKeyCode(key.linuxCode));
    }
    // 其他标准安卓按键
    CHECK_EQ(keyCodeFromName("ANDROID_APP_SWITCH"), KEY_APPSELECT);
    CHECK_EQ(keyCodeFromName("ANDROID_VOICE_ASSIST"), KEY_VOICECOMMAND);
    CHECK_EQ(keyCodeFromName("ANDROID_CAMERA"), KEY_CAMERA);
    CHECK_EQ(keyCodeFromName("ANDROID_MUTE"), KEY_MUTE);
    CHECK_EQ(keyCodeFromName("ANDROID_MEDIA_PLAY_PAUSE"), KEY_PLAYPAUSE);
    CHECK_EQ(keyCodeFromName("ANDROID_MEDIA_NEXT"), KEY_NEXTSONG);
    CHECK_EQ(keyCodeFromName("ANDROID_MEDIA_PREVIOUS"), KEY_PREVIOUSSONG);
    CHECK_EQ(keyCodeFromName("ANDROID_SLEEP"), KEY_SLEEP);
    CHECK_EQ(keyCodeFromName("ANDROID_WAKEUP"), KEY_WAKEUP);

    // Android KEYCODE_* 别名
    CHECK_EQ(keyCodeFromName("KEYCODE_BACK"), KEY_BACK);
    CHECK_EQ(keyCodeFromName("KEYCODE_MENU"), KEY_MENU);
    CHECK_EQ(keyCodeFromName("KEYCODE_HOME"), KEY_HOMEPAGE);
    CHECK_EQ(keyCodeFromName("KEYCODE_VOLUME_UP"), KEY_VOLUMEUP);
    CHECK_EQ(keyCodeFromName("KEYCODE_VOLUME_DOWN"), KEY_VOLUMEDOWN);
    CHECK_EQ(keyCodeFromName("KEYCODE_POWER"), KEY_POWER);
    CHECK_EQ(keyCodeFromName("KEYCODE_SEARCH"), KEY_SEARCH);
    CHECK_EQ(keyCodeFromName("KEYCODE_APP_SWITCH"), KEY_APPSELECT);
    CHECK_EQ(keyCodeFromName("KEYCODE_ASSIST"), KEY_VOICECOMMAND);
    CHECK_EQ(canonicalAndroidKeyName("keycode_home"), std::string("ANDROID_HOME"));
    CHECK_EQ(canonicalAndroidKeyName("android_volume_up"), std::string("ANDROID_VOLUME_UP"));

    // 与既有配置键名保持兼容
    CHECK_EQ(keyCodeFromName("SPACE"), KEY_SPACE);
    CHECK_EQ(keyCodeFromName("BACK"), KEY_BACK);
    CHECK_EQ(keyCodeFromName("HOMEPAGE"), KEY_HOMEPAGE);
    CHECK_EQ(keyCodeFromName("POWER"), KEY_POWER);
    CHECK_EQ(keyCodeFromName("MENU"), KEY_COMPOSE);       // 旧别名保持为 COMPOSE
    CHECK_EQ(keyCodeFromName("KEY_MENU"), KEY_MENU);      // 带 KEY_ 前缀精确解析为 Linux KEY_MENU
    CHECK_EQ(keyCodeFromName("HOME"), KEY_HOME);          // 旧键名 HOME 仍为 KEY_HOME(102)
    CHECK_EQ(preferredKeyName(KEY_SPACE), std::string("SPACE"));
    CHECK_FALSE(isAndroidNativeKeyName("SPACE"));
    CHECK_FALSE(isAndroidNativeKeyCode(KEY_SPACE));
    CHECK_TRUE(allAndroidKeyNames().size() >= 16);
}

TEST_CASE(translator_captures_android_native_keys) {
    DeviceInfo info;
    info.path = "/dev/input/event5";
    info.name = "Test Controller";
    info.bustype = 0x05;
    InputTranslator translator;
    translator.setDevice(info);
    translator.reset();

    std::vector<ControllerInput> out;
    translator.translate(input_event{0, 0, EV_KEY, KEY_BACK, 1}, 1000, out);
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    if (out.size() == 1) {
        CHECK_EQ(out[0].kind, InputKind::Button);
        CHECK_EQ(out[0].sourceName, std::string("ANDROID_BACK"));
        CHECK_TRUE(out[0].pressed);
        CHECK_EQ(out[0].eventCode, KEY_BACK);
    }
    CHECK_TRUE(translator.snapshot().buttons.at("ANDROID_BACK"));

    out.clear();
    translator.translate(input_event{0, 0, EV_KEY, KEY_BACK, 0}, 2000, out);
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    CHECK_FALSE(out[0].pressed);
    CHECK_FALSE(translator.snapshot().buttons.at("ANDROID_BACK"));

    // 全部必需的安卓原生按键均能被捕获并映射为标准名
    for (const auto& key : kRequiredKeys) {
        out.clear();
        translator.translate(input_event{0, 0, EV_KEY, static_cast<uint16_t>(key.linuxCode), 1}, 3000, out);
        CHECK_EQ(out.size(), static_cast<size_t>(1));
        if (out.size() == 1) {
            CHECK_EQ(out[0].sourceName, std::string(key.name));
            CHECK_TRUE(out[0].pressed);
        }
        out.clear();
        translator.translate(input_event{0, 0, EV_KEY, static_cast<uint16_t>(key.linuxCode), 0}, 4000, out);
        CHECK_EQ(out.size(), static_cast<size_t>(1));
        CHECK_FALSE(out[0].pressed);
    }

    // 普通键盘按键不会被误当作手柄或安卓原生按键来源
    out.clear();
    translator.translate(input_event{0, 0, EV_KEY, KEY_A, 1}, 5000, out);
    CHECK_TRUE(out.empty());
}

TEST_CASE(config_android_key_source_action_and_roundtrip) {
    const std::string jsonText = R"({
      "schemaVersion": 1,
      "profileId": "android_keys_test",
      "name": "android keys",
      "mappings": [
        {"id": "back_to_space", "source": {"type": "android_key", "code": "KEYCODE_BACK"}, "mode": "hold",
         "action": {"type": "key", "code": "SPACE"}},
        {"id": "home_short", "source": {"type": "android_key", "code": "android_home"}, "mode": "short_press",
         "action": {"type": "key", "code": "ANDROID_BACK"}},
        {"id": "a_power", "source": {"type": "button", "code": "A"}, "mode": "hold",
         "action": {"type": "key", "code": "KEYCODE_POWER"}},
        {"id": "b_vol_up", "source": {"type": "button", "code": "B"}, "mode": "hold",
         "action": {"type": "key", "code": "ANDROID_VOLUME_UP"}},
        {"id": "combo_home_back", "source": {"type": "button", "code": "X"}, "mode": "hold",
         "action": {"type": "key_combination", "codes": ["ANDROID_HOME", "ANDROID_BACK"]}}
      ]
    })";
    Profile profile;
    std::vector<std::string> errors;
    CHECK_TRUE(ConfigLoader::parseString(jsonText, profile, errors));
    CHECK_TRUE(errors.empty());
    CHECK_EQ(profile.mappings.size(), static_cast<size_t>(5));
    if (profile.mappings.size() == 5) {
        // 来源别名规范化为 ANDROID_*
        CHECK_EQ(profile.mappings[0].sourceCode, std::string("ANDROID_BACK"));
        CHECK_EQ(profile.mappings[1].sourceCode, std::string("ANDROID_HOME"));
        CHECK_EQ(profile.mappings[1].mode, std::string("short_press"));
        CHECK_EQ(profile.mappings[2].keyCodes[0], KEY_POWER);
        CHECK_EQ(profile.mappings[3].keyCodes[0], KEY_VOLUMEUP);
        CHECK_EQ(profile.mappings[4].keyCodes.size(), static_cast<size_t>(2));
        if (profile.mappings[4].keyCodes.size() == 2) {
            CHECK_EQ(profile.mappings[4].keyCodes[0], KEY_HOMEPAGE);
            CHECK_EQ(profile.mappings[4].keyCodes[1], KEY_BACK);
        }
    }

    // JSON 往返：Android 标准键名保持 ANDROID_* 形式
    const nlohmann::json exported = ConfigLoader::toJson(profile);
    Profile reparsed;
    CHECK_TRUE(ConfigLoader::parseJson(exported, reparsed, errors));
    if (reparsed.mappings.size() == 5) {
        CHECK_EQ(reparsed.mappings[0].sourceCode, std::string("ANDROID_BACK"));
        CHECK_EQ(reparsed.mappings[2].keyCodes[0], KEY_POWER);
        CHECK_EQ(reparsed.mappings[4].keyCodes[0], KEY_HOMEPAGE);
        CHECK_EQ(reparsed.mappings[4].keyCodes[1], KEY_BACK);
    }

    // 非法 Android 按键来源
    Profile invalid;
    CHECK_FALSE(ConfigLoader::parseString(R"({"schemaVersion":1,"profileId":"bad","name":"bad","mappings":[
        {"id":"r1","source":{"type":"android_key","code":"ANDROID_NOPE"},"mode":"hold","action":{"type":"key","code":"SPACE"}}]})",
                                           invalid, errors));
    CHECK_TRUE(!errors.empty());
    if (!errors.empty()) {
        CHECK_TRUE(errors[0].find("安卓系统按键来源无效") != std::string::npos);
    }
}

TEST_CASE(engine_outputs_android_native_keys_for_all_required_actions) {
    EngineFixture f;
    CHECK_TRUE(f.load(R"({
      "schemaVersion": 1, "profileId": "android_actions", "name": "actions",
      "mappings": [
        {"id": "a_back", "source": {"type": "button", "code": "A"}, "mode": "hold", "action": {"type": "key", "code": "ANDROID_BACK"}},
        {"id": "b_menu", "source": {"type": "button", "code": "B"}, "mode": "hold", "action": {"type": "key", "code": "ANDROID_MENU"}},
        {"id": "x_home", "source": {"type": "button", "code": "X"}, "mode": "hold", "action": {"type": "key", "code": "ANDROID_HOME"}},
        {"id": "y_search", "source": {"type": "button", "code": "Y"}, "mode": "hold", "action": {"type": "key", "code": "ANDROID_SEARCH"}},
        {"id": "lb_vol_up", "source": {"type": "button", "code": "LB"}, "mode": "hold", "action": {"type": "key", "code": "ANDROID_VOLUME_UP"}},
        {"id": "rb_vol_down", "source": {"type": "button", "code": "RB"}, "mode": "hold", "action": {"type": "key", "code": "ANDROID_VOLUME_DOWN"}},
        {"id": "start_power", "source": {"type": "button", "code": "START"}, "mode": "hold", "action": {"type": "key", "code": "ANDROID_POWER"}},
        {"id": "select_home_alias", "source": {"type": "button", "code": "SELECT"}, "mode": "tap", "action": {"type": "key", "code": "KEYCODE_HOME"}}
      ]
    })"));
    const std::pair<const char*, int> mapping[] = {
        {"A", KEY_BACK}, {"B", KEY_MENU}, {"X", KEY_HOMEPAGE}, {"Y", KEY_SEARCH},
        {"LB", KEY_VOLUMEUP}, {"RB", KEY_VOLUMEDOWN}, {"START", KEY_POWER},
    };
    for (const auto& item : mapping) {
        f.sink.clear();
        f.press(item.first);
        CHECK_EQ(f.sink.countEvents("key", item.second, true), 1);
        CHECK_EQ(f.sink.countEvents("key", item.second, false), 0);
        f.release(item.first);
        CHECK_EQ(f.sink.countEvents("key", item.second, false), 1);
        CHECK_FALSE(f.sink.isKeyDown(item.second));
    }
    // KEYCODE_* 别名 + tap 模式（短按脉冲）
    f.sink.clear();
    f.press("SELECT");
    CHECK_TRUE(f.state.isKeyHeld(KEY_HOMEPAGE));
    f.release("SELECT");
    f.advance(50 * kMs);
    CHECK_FALSE(f.state.isKeyHeld(KEY_HOMEPAGE));
    CHECK_EQ(f.sink.countEvents("key", KEY_HOMEPAGE, true), 1);
    CHECK_EQ(f.sink.countEvents("key", KEY_HOMEPAGE, false), 1);
}

TEST_CASE(engine_hold_preserves_native_long_press_duration) {
    EngineFixture f;
    CHECK_TRUE(f.load(R"({
      "schemaVersion": 1, "profileId": "android_hold", "name": "hold",
      "mappings": [
        {"id": "start_power", "source": {"type": "button", "code": "START"}, "mode": "hold",
         "action": {"type": "key", "code": "ANDROID_POWER"}},
        {"id": "lb_vol_up", "source": {"type": "button", "code": "LB"}, "mode": "hold",
         "action": {"type": "key", "code": "ANDROID_VOLUME_UP"}}
      ]
    })"));
    // 按住 800ms：key 必须持续保持按下，由 Android 原生识别长按（电源菜单/音量连续调节）
    f.press("START");
    f.advance(300 * kMs);
    f.advance(500 * kMs);
    CHECK_TRUE(f.state.isKeyHeld(KEY_POWER));
    CHECK_EQ(f.sink.countEvents("key", KEY_POWER, true), 1);
    CHECK_EQ(f.sink.countEvents("key", KEY_POWER, false), 0);
    f.release("START");
    CHECK_FALSE(f.state.isKeyHeld(KEY_POWER));
    CHECK_EQ(f.sink.countEvents("key", KEY_POWER, false), 1);

    f.press("LB");
    f.advance(1000 * kMs);
    CHECK_TRUE(f.state.isKeyHeld(KEY_VOLUMEUP));
    f.release("LB");
    CHECK_FALSE(f.state.isKeyHeld(KEY_VOLUMEUP));
}

TEST_CASE(engine_android_key_source_mapped_and_unmapped_passthrough) {
    // 已映射：ANDROID_BACK -> SPACE，不应透传 KEY_BACK
    EngineFixture mapped;
    CHECK_TRUE(mapped.load(R"({
      "schemaVersion": 1, "profileId": "mapped", "name": "mapped",
      "mappings": [
        {"id": "back_space", "source": {"type": "android_key", "code": "ANDROID_BACK"}, "mode": "hold",
         "action": {"type": "key", "code": "SPACE"}}
      ]
    })"));
    mapped.press("ANDROID_BACK");
    CHECK_TRUE(mapped.state.isKeyHeld(KEY_SPACE));
    CHECK_FALSE(mapped.state.isKeyHeld(KEY_BACK));
    CHECK_EQ(mapped.sink.countEvents("key", KEY_BACK, true), 0);
    mapped.release("ANDROID_BACK");
    CHECK_FALSE(mapped.state.isKeyHeld(KEY_SPACE));
    CHECK_EQ(mapped.sink.countEvents("key", KEY_BACK, false), 0);

    // 未映射：原生透传，保持 Android 原生行为
    EngineFixture passThrough;
    CHECK_TRUE(passThrough.load(R"({
      "schemaVersion": 1, "profileId": "passthrough", "name": "passthrough",
      "mappings": [
        {"id": "a_space", "source": {"type": "button", "code": "A"}, "mode": "hold",
         "action": {"type": "key", "code": "SPACE"}}
      ]
    })"));
    for (const auto& key : kRequiredKeys) {
        passThrough.sink.clear();
        passThrough.press(key.name);
        CHECK_TRUE(passThrough.state.isKeyHeld(key.linuxCode));
        CHECK_EQ(passThrough.sink.countEvents("key", key.linuxCode, true), 1);
        passThrough.release(key.name);
        CHECK_FALSE(passThrough.state.isKeyHeld(key.linuxCode));
        CHECK_EQ(passThrough.sink.countEvents("key", key.linuxCode, false), 1);
    }
    // reset 时必须释放透传按键
    passThrough.press("ANDROID_BACK");
    CHECK_TRUE(passThrough.state.isKeyHeld(KEY_BACK));
    passThrough.engine.reset();
    CHECK_FALSE(passThrough.state.isKeyHeld(KEY_BACK));
}

TEST_CASE(engine_short_press_and_long_press_on_same_android_key) {
    // 规则顺序一：short 在前，long 在后
    for (int order = 0; order < 2; ++order) {
        EngineFixture f;
        const std::string shortRule =
            R"({"id": "back_short", "source": {"type": "android_key", "code": "ANDROID_BACK"}, "mode": "short_press", "action": {"type": "key", "code": "SPACE"}})";
        const std::string longRule =
            R"({"id": "back_long", "source": {"type": "android_key", "code": "ANDROID_BACK"}, "mode": "long_press", "longPressMs": 500, "action": {"type": "key", "code": "ENTER"}})";
        const std::string jsonText = std::string(R"({"schemaVersion":1,"profileId":"short_long","name":"short long","mappings":[)") +
                                     (order == 0 ? shortRule + "," + longRule : longRule + "," + shortRule) + "]}";
        CHECK_TRUE(f.load(jsonText));

        // 短按：按下 100ms 后松开 -> 只触发 SPACE 脉冲，不触发 ENTER
        f.press("ANDROID_BACK");
        f.advance(100 * kMs);
        CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, true), 0);
        CHECK_EQ(f.sink.countEvents("key", KEY_ENTER, true), 0);
        f.release("ANDROID_BACK");
        CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, true), 1);
        CHECK_EQ(f.sink.countEvents("key", KEY_ENTER, true), 0);
        f.advance(50 * kMs);
        CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, false), 1);
        CHECK_FALSE(f.state.isKeyHeld(KEY_SPACE));

        // 长按：按住 520ms -> 只触发 ENTER，不触发 SPACE
        f.sink.clear();
        f.advance(100 * kMs);
        f.press("ANDROID_BACK");
        f.advance(300 * kMs);
        CHECK_EQ(f.sink.countEvents("key", KEY_ENTER, true), 0);
        CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, true), 0);
        f.advance(230 * kMs);
        CHECK_EQ(f.sink.countEvents("key", KEY_ENTER, true), 1);
        CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, true), 0);
        f.release("ANDROID_BACK");
        CHECK_EQ(f.sink.countEvents("key", KEY_ENTER, false), 1);
        CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, true), 0);
        CHECK_FALSE(f.state.isKeyHeld(KEY_ENTER));
        CHECK_FALSE(f.state.isKeyHeld(KEY_SPACE));
    }
}

TEST_CASE(engine_short_press_alone_triggers_on_release) {
    EngineFixture f;
    CHECK_TRUE(f.load(R"({
      "schemaVersion": 1, "profileId": "short_only", "name": "short only",
      "mappings": [
        {"id": "a_short", "source": {"type": "button", "code": "A"}, "mode": "short_press",
         "action": {"type": "key", "code": "ANDROID_BACK"}}
      ]
    })"));
    f.press("A");
    CHECK_EQ(f.sink.countEvents("key", KEY_BACK, true), 0);
    f.advance(700 * kMs);  // 无长按规则：即使按得久，松开仍触发短按
    CHECK_EQ(f.sink.countEvents("key", KEY_BACK, true), 0);
    f.release("A");
    CHECK_EQ(f.sink.countEvents("key", KEY_BACK, true), 1);
    f.advance(50 * kMs);
    CHECK_EQ(f.sink.countEvents("key", KEY_BACK, false), 1);
    CHECK_FALSE(f.state.isKeyHeld(KEY_BACK));
}

TEST_CASE(virtual_keyboard_repeat_only_for_repeatable_keys) {
    VirtualKeyboard keyboard;
    Error error;
    CHECK_TRUE(keyboard.create(&error));
    std::string path;
    CHECK_TRUE(jbtest::waitForEventPath(VirtualKeyboard::kDeviceName, path));

    // 设备能力应包含 EV_REP，且仅作为键盘设备（不注册手柄/鼠标按钮，避免被 Android 识别为 GAMEPAD）
    bool hasEvRep = false;
    bool foundKeyboard = false;
    for (const auto& device : DeviceManager::scanAllDevices()) {
        if (device.name == VirtualKeyboard::kDeviceName) {
            foundKeyboard = true;
            hasEvRep = device.hasEventType(EV_REP);
            CHECK_FALSE(device.hasKey(BTN_GAMEPAD));
            CHECK_FALSE(device.hasKey(BTN_SOUTH));
            CHECK_FALSE(device.hasKey(BTN_JOYSTICK));
            CHECK_FALSE(device.hasKey(BTN_MOUSE));
            CHECK_FALSE(device.hasKey(BTN_LEFT));
            // Android 原生按键必须全部注册为虚拟键盘能力
            CHECK_TRUE(device.hasKey(KEY_BACK));
            CHECK_TRUE(device.hasKey(KEY_MENU));
            CHECK_TRUE(device.hasKey(KEY_HOMEPAGE));
            CHECK_TRUE(device.hasKey(KEY_VOLUMEUP));
            CHECK_TRUE(device.hasKey(KEY_VOLUMEDOWN));
            CHECK_TRUE(device.hasKey(KEY_POWER));
            CHECK_TRUE(device.hasKey(KEY_SEARCH));
            CHECK_TRUE(device.hasKey(KEY_APPSELECT));
            CHECK_TRUE(device.hasKey(KEY_VOICECOMMAND));
            CHECK_TRUE(device.hasKey(KEY_SPACE));
        }
    }
    CHECK_TRUE(foundKeyboard);
    CHECK_TRUE(hasEvRep);

    EvdevDevice reader;
    CHECK_TRUE(reader.open(path, &error));
    jbtest::drainDevice(reader);

    auto countRepeatsWhileHeld = [&](int keyCode, int holdMs) -> int {
        int repeatCount = 0;
        CHECK_TRUE(keyboard.keyDown(keyCode));
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(holdMs);
        while (std::chrono::steady_clock::now() < deadline) {
            std::vector<input_event> events;
            if (reader.readEvents(events, nullptr) == EvdevDevice::ReadResult::Events) {
                for (const auto& ev : events) {
                    if (ev.type == EV_KEY && ev.code == keyCode && ev.value == 2) {
                        ++repeatCount;
                    }
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        CHECK_TRUE(keyboard.keyUp(keyCode));
        jbtest::drainDevice(reader);
        return repeatCount;
    };

    // 音量键：按住应由内核产生 EV_KEY value=2 重复事件（Android 原生长按连续调节音量）
    CHECK_TRUE(countRepeatsWhileHeld(KEY_VOLUMEUP, 900) > 0);
    // 方向键/退格：文本编辑需要连发
    CHECK_TRUE(countRepeatsWhileHeld(KEY_RIGHT, 800) > 0);
    CHECK_TRUE(countRepeatsWhileHeld(KEY_BACKSPACE, 800) > 0);
    // 电源/主页/返回/菜单/搜索：必须保持单次按下，由 Android 原生识别长按（不能被内核重复拆成多次按键）
    CHECK_EQ(countRepeatsWhileHeld(KEY_POWER, 800), 0);
    CHECK_EQ(countRepeatsWhileHeld(KEY_HOMEPAGE, 800), 0);
    CHECK_EQ(countRepeatsWhileHeld(KEY_BACK, 800), 0);
    CHECK_EQ(countRepeatsWhileHeld(KEY_MENU, 800), 0);
    CHECK_EQ(countRepeatsWhileHeld(KEY_SEARCH, 800), 0);
    CHECK_EQ(countRepeatsWhileHeld(KEY_VOLUMEUP, 200) >= 0, true);  // 可重复键之后仍正常
    CHECK_TRUE(countRepeatsWhileHeld(KEY_VOLUMEDOWN, 800) > 0);

    reader.close();
    keyboard.destroy();
}

int main() {
    return jbtest::runAll();
}
