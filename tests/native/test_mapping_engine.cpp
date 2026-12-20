#include <linux/input-event-codes.h>

#include <string>

#include "MockOutputSink.h"
#include "TestHarness.h"
#include "engine/MappingConfig.h"
#include "engine/MappingEngine.h"
#include "engine/StateManager.h"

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

    void axis(const std::string& name, float value) {
        ControllerInput in;
        in.kind = InputKind::Axis;
        in.sourceName = name;
        in.normalizedValue = value;
        in.timestampNs = now;
        engine.onInputEvent(in, now);
    }

    void trigger(const std::string& name, float value) {
        ControllerInput in;
        in.kind = InputKind::Trigger;
        in.sourceName = name;
        in.normalizedValue = value;
        in.timestampNs = now;
        engine.onInputEvent(in, now);
    }

    void advance(int64_t deltaNs) {
        now += deltaNs;
        engine.tick(now);
    }
};

const char* kButtonKeyProfile = R"({
  "schemaVersion": 1,
  "profileId": "test_button_key",
  "name": "test",
  "settings": {"deadzone": 0.1, "curveGamma": 1.0, "acceleration": 1.0, "mouseSpeed": 1000, "outputRate": 100},
  "mappings": [
    {"id": "a_space", "source": {"type": "button", "code": "A"}, "mode": "hold", "action": {"type": "key", "code": "SPACE"}},
    {"id": "b_space", "source": {"type": "button", "code": "B"}, "mode": "hold", "action": {"type": "key", "code": "SPACE"}},
    {"id": "b_right", "source": {"type": "button", "code": "B"}, "mode": "hold", "action": {"type": "mouse_button", "code": "RIGHT"}}
  ]
})";

}  // namespace

TEST_CASE(engine_button_hold_key) {
    EngineFixture f;
    CHECK_TRUE(f.load(kButtonKeyProfile));
    f.press("A");
    CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, true), 1);
    CHECK_TRUE(f.state.isKeyHeld(KEY_SPACE));
    f.release("A");
    CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, false), 1);
    CHECK_FALSE(f.state.isKeyHeld(KEY_SPACE));
}

TEST_CASE(engine_multi_source_refcount_and_mouse_button) {
    EngineFixture f;
    CHECK_TRUE(f.load(kButtonKeyProfile));
    f.press("A");
    f.press("B");
    // A 与 B 都映射 Space：Space 只按下一次，B 同时触发鼠标右键
    CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, true), 1);
    CHECK_TRUE(f.state.isKeyHeld(KEY_SPACE));
    CHECK_TRUE(f.state.isMouseButtonHeld(BTN_RIGHT));
    f.release("A");
    // A 松开后 Space 仍由 B 保持
    CHECK_TRUE(f.state.isKeyHeld(KEY_SPACE));
    CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, false), 0);
    f.release("B");
    CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, false), 1);
    CHECK_EQ(f.sink.countEvents("mouse_button", BTN_RIGHT, false), 1);
    CHECK_FALSE(f.state.isKeyHeld(KEY_SPACE));
    CHECK_FALSE(f.state.isMouseButtonHeld(BTN_RIGHT));
}

TEST_CASE(engine_combo_rule_and_plain_rule_suppression) {
    EngineFixture f;
    CHECK_TRUE(f.load(R"({
      "schemaVersion": 1,
      "profileId": "test_combo",
      "name": "combo",
      "mappings": [
        {"id": "a_space", "source": {"type": "button", "code": "A"}, "mode": "hold", "action": {"type": "key", "code": "SPACE"}},
        {"id": "lb_a_copy", "source": {"type": "button", "code": "A"}, "require": ["LB"], "mode": "hold",
         "action": {"type": "key_combination", "codes": ["LEFTCTRL", "C"]}},
        {"id": "rb_b_alt_tab", "source": {"type": "button", "code": "B"}, "require": ["RB"], "mode": "hold",
         "action": {"type": "key_combination", "codes": ["LEFTALT", "TAB"]}}
      ]
    })"));
    // LB + A -> Ctrl + C，且抑制普通 A -> Space
    f.press("LB");
    CHECK_FALSE(f.state.isKeyHeld(KEY_SPACE));
    f.press("A");
    CHECK_FALSE(f.state.isKeyHeld(KEY_SPACE));
    CHECK_TRUE(f.state.isKeyHeld(KEY_LEFTCTRL));
    CHECK_TRUE(f.state.isKeyHeld(KEY_C));
    f.release("A");
    CHECK_FALSE(f.state.isKeyHeld(KEY_LEFTCTRL));
    CHECK_FALSE(f.state.isKeyHeld(KEY_C));
    f.release("LB");

    // 单独按 A 仍然触发 Space
    f.press("A");
    CHECK_TRUE(f.state.isKeyHeld(KEY_SPACE));
    f.release("A");
    CHECK_FALSE(f.state.isKeyHeld(KEY_SPACE));

    // 先按 B 再按 RB（顺序无关）：条件满足时触发组合键
    f.press("B");
    CHECK_FALSE(f.state.isKeyHeld(KEY_LEFTALT));
    f.press("RB");
    CHECK_TRUE(f.state.isKeyHeld(KEY_LEFTALT));
    CHECK_TRUE(f.state.isKeyHeld(KEY_TAB));
    f.release("B");
    CHECK_FALSE(f.state.isKeyHeld(KEY_TAB));
    f.release("RB");
    CHECK_FALSE(f.state.isKeyHeld(KEY_LEFTALT));
}

TEST_CASE(engine_toggle_tap_long_press_repeat_double_tap_modes) {
    EngineFixture f;
    CHECK_TRUE(f.load(R"({
      "schemaVersion": 1,
      "profileId": "test_modes",
      "name": "modes",
      "mappings": [
        {"id": "a_toggle_right", "source": {"type": "button", "code": "A"}, "mode": "toggle",
         "action": {"type": "mouse_button", "code": "RIGHT"}},
        {"id": "x_tap_enter", "source": {"type": "button", "code": "X"}, "mode": "tap", "tapDurationMs": 40,
         "action": {"type": "key", "code": "ENTER"}},
        {"id": "y_long_esc", "source": {"type": "button", "code": "Y"}, "mode": "long_press", "longPressMs": 500,
         "action": {"type": "key", "code": "ESC"}},
        {"id": "lb_repeat", "source": {"type": "button", "code": "LB"}, "mode": "repeat", "repeatIntervalMs": 50,
         "action": {"type": "key", "code": "SPACE"}},
        {"id": "rb_double_tab", "source": {"type": "button", "code": "RB"}, "mode": "double_tap", "tapDurationMs": 30,
         "action": {"type": "key", "code": "TAB"}}
      ]
    })"));

    // toggle：按一次保持，再按一次释放
    f.press("A");
    f.release("A");
    CHECK_TRUE(f.state.isMouseButtonHeld(BTN_RIGHT));
    f.press("A");
    f.release("A");
    CHECK_FALSE(f.state.isMouseButtonHeld(BTN_RIGHT));

    // tap：按下立即触发，经过 tapDurationMs 后自动释放
    f.press("X");
    CHECK_TRUE(f.state.isKeyHeld(KEY_ENTER));
    f.advance(20 * kMs);
    CHECK_TRUE(f.state.isKeyHeld(KEY_ENTER));
    f.advance(30 * kMs);
    CHECK_FALSE(f.state.isKeyHeld(KEY_ENTER));
    f.release("X");

    // long_press：短按不触发，超过阈值后触发，松开释放
    f.press("Y");
    f.advance(300 * kMs);
    CHECK_FALSE(f.state.isKeyHeld(KEY_ESC));
    f.advance(220 * kMs);
    CHECK_TRUE(f.state.isKeyHeld(KEY_ESC));
    f.release("Y");
    CHECK_FALSE(f.state.isKeyHeld(KEY_ESC));

    // repeat：按住期间周期性重新触发
    f.press("LB");
    CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, true), 1);
    f.advance(60 * kMs);
    CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, false), 1);
    CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, true), 2);
    f.release("LB");
    CHECK_FALSE(f.state.isKeyHeld(KEY_SPACE));

    // double_tap：单次不触发，窗口内第二次按下触发脉冲
    f.press("RB");
    f.release("RB");
    CHECK_FALSE(f.state.isKeyHeld(KEY_TAB));
    f.advance(100 * kMs);
    f.press("RB");
    CHECK_TRUE(f.state.isKeyHeld(KEY_TAB));
    f.release("RB");
    f.advance(40 * kMs);
    CHECK_FALSE(f.state.isKeyHeld(KEY_TAB));
}

TEST_CASE(engine_stick_to_mouse_velocity_and_fraction_accumulation) {
    EngineFixture f;
    CHECK_TRUE(f.load(R"({
      "schemaVersion": 1,
      "profileId": "test_stick_mouse",
      "name": "stick mouse",
      "settings": {"deadzone": 0.1, "curveGamma": 1.0, "acceleration": 1.0, "mouseSpeed": 1000, "outputRate": 100},
      "mappings": [
        {"id": "left_stick_mouse", "source": {"type": "stick", "code": "LEFT_STICK"}, "mode": "analog",
         "action": {"type": "mouse_move", "sensitivity": 1.0}}
      ]
    })"));
    // 第一次 tick 只建立时间基准
    f.advance(0);
    f.axis("LEFT_STICK_X", 1.0f);
    f.advance(10 * kMs);
    CHECK_EQ(f.sink.totalMouseDx(), 10);
    CHECK_EQ(f.sink.totalMouseDy(), 0);

    // 死区内不产生移动
    f.sink.clear();
    f.axis("LEFT_STICK_X", 0.05f);
    f.advance(10 * kMs);
    CHECK_EQ(f.sink.totalMouseDx(), 0);

    // 小数累积：低幅度时每周期不足 1 像素，但累积后不会丢失微小位移
    f.sink.clear();
    f.axis("LEFT_STICK_X", 0.15f);  // 处理后幅度 (0.15-0.1)/0.9 = 0.0556 -> 0.556px/10ms
    f.advance(10 * kMs);
    CHECK_EQ(f.sink.totalMouseDx(), 0);
    f.advance(10 * kMs);
    CHECK_EQ(f.sink.totalMouseDx(), 1);
    int total = 0;
    for (int i = 0; i < 18; ++i) {
        f.advance(10 * kMs);
    }
    total = f.sink.totalMouseDx();
    CHECK_TRUE(total >= 9 && total <= 11);  // 20 个周期 ≈ 11.1px

    // 灵敏度实时调整后位移翻倍
    f.sink.clear();
    f.engine.setSensitivity(2.0f);
    f.axis("LEFT_STICK_X", 1.0f);
    f.advance(10 * kMs);
    CHECK_EQ(f.sink.totalMouseDx(), 20);
}

TEST_CASE(engine_stick_to_wasd_hysteresis_diagonal) {
    EngineFixture f;
    CHECK_TRUE(f.load(R"({
      "schemaVersion": 1,
      "profileId": "test_stick_wasd",
      "name": "stick wasd",
      "settings": {"wasdEnterThreshold": 0.5, "wasdExitThreshold": 0.35},
      "mappings": [
        {"id": "left_stick_wasd", "source": {"type": "stick", "code": "LEFT_STICK"}, "mode": "analog",
         "action": {"type": "wasd"}}
      ]
    })"));
    f.advance(0);
    // 向上推 -> W
    f.axis("LEFT_STICK_Y", -0.8f);
    f.advance(10 * kMs);
    CHECK_TRUE(f.state.isKeyHeld(KEY_W));
    CHECK_FALSE(f.state.isKeyHeld(KEY_S));

    // 同时向左 -> W + A（斜向）
    f.axis("LEFT_STICK_X", -0.8f);
    f.advance(10 * kMs);
    CHECK_TRUE(f.state.isKeyHeld(KEY_W));
    CHECK_TRUE(f.state.isKeyHeld(KEY_A));

    // 回落到迟滞区间（0.35~0.5）：保持按下
    f.axis("LEFT_STICK_Y", -0.4f);
    f.advance(10 * kMs);
    CHECK_TRUE(f.state.isKeyHeld(KEY_W));

    // 低于退出阈值：释放 W，A 仍保持
    f.axis("LEFT_STICK_Y", -0.3f);
    f.advance(10 * kMs);
    CHECK_FALSE(f.state.isKeyHeld(KEY_W));
    CHECK_TRUE(f.state.isKeyHeld(KEY_A));

    // 回到死区：释放全部
    f.axis("LEFT_STICK_X", 0.0f);
    f.axis("LEFT_STICK_Y", 0.0f);
    f.advance(10 * kMs);
    CHECK_FALSE(f.state.isKeyHeld(KEY_A));
    CHECK_EQ(f.state.heldKeyCount(), static_cast<size_t>(0));
}

TEST_CASE(engine_hat_to_arrow_keys) {
    EngineFixture f;
    CHECK_TRUE(f.load(R"({
      "schemaVersion": 1,
      "profileId": "test_hat_arrows",
      "name": "hat arrows",
      "mappings": [
        {"id": "dpad_arrows", "source": {"type": "hat", "code": "DPAD"}, "mode": "hold", "action": {"type": "arrow_keys"}},
        {"id": "dpad_down_space", "source": {"type": "button", "code": "DPAD_DOWN"}, "mode": "hold",
         "action": {"type": "key", "code": "SPACE"}}
      ]
    })"));
    f.advance(0);
    f.press("DPAD_UP");
    f.advance(10 * kMs);
    CHECK_TRUE(f.state.isKeyHeld(KEY_UP));
    f.press("DPAD_RIGHT");
    f.advance(10 * kMs);
    CHECK_TRUE(f.state.isKeyHeld(KEY_UP));
    CHECK_TRUE(f.state.isKeyHeld(KEY_RIGHT));
    f.release("DPAD_UP");
    f.advance(10 * kMs);
    CHECK_FALSE(f.state.isKeyHeld(KEY_UP));
    CHECK_TRUE(f.state.isKeyHeld(KEY_RIGHT));
    f.release("DPAD_RIGHT");
    f.advance(10 * kMs);
    CHECK_FALSE(f.state.isKeyHeld(KEY_RIGHT));

    // 方向键按钮单独映射
    f.press("DPAD_DOWN");
    CHECK_TRUE(f.state.isKeyHeld(KEY_SPACE));
    f.release("DPAD_DOWN");
    CHECK_FALSE(f.state.isKeyHeld(KEY_SPACE));
}

TEST_CASE(engine_trigger_threshold_hysteresis) {
    EngineFixture f;
    CHECK_TRUE(f.load(R"({
      "schemaVersion": 1,
      "profileId": "test_trigger",
      "name": "trigger",
      "settings": {"triggerThreshold": 0.5, "triggerReleaseThreshold": 0.35},
      "mappings": [
        {"id": "lt_click", "source": {"type": "trigger", "code": "LT"}, "mode": "hold",
         "action": {"type": "mouse_button", "code": "LEFT"}}
      ]
    })"));
    f.trigger("LEFT_TRIGGER", 0.4f);
    CHECK_FALSE(f.state.isMouseButtonHeld(BTN_LEFT));
    f.trigger("LEFT_TRIGGER", 0.55f);
    CHECK_TRUE(f.state.isMouseButtonHeld(BTN_LEFT));
    // 迟滞区间内保持
    f.trigger("LEFT_TRIGGER", 0.4f);
    CHECK_TRUE(f.state.isMouseButtonHeld(BTN_LEFT));
    // 低于释放阈值才释放
    f.trigger("LEFT_TRIGGER", 0.3f);
    CHECK_FALSE(f.state.isMouseButtonHeld(BTN_LEFT));
}

TEST_CASE(engine_right_stick_scroll) {
    EngineFixture f;
    CHECK_TRUE(f.load(R"({
      "schemaVersion": 1,
      "profileId": "test_scroll",
      "name": "scroll",
      "settings": {"scrollSpeed": 10, "deadzone": 0.1},
      "mappings": [
        {"id": "right_stick_scroll", "source": {"type": "stick", "code": "RIGHT_STICK"}, "mode": "analog",
         "action": {"type": "mouse_scroll", "amount": 1.0}}
      ]
    })"));
    f.advance(0);
    f.axis("RIGHT_STICK_Y", -1.0f);
    for (int i = 0; i < 12; ++i) {
        f.advance(10 * kMs);
    }
    // 每 10ms 累积 0.1 格，约 12 个周期后输出 1 格以上
    CHECK_TRUE(f.sink.totalScrollVertical() >= 1);
}

TEST_CASE(engine_reset_releases_all_outputs) {
    EngineFixture f;
    CHECK_TRUE(f.load(kButtonKeyProfile));
    f.press("A");
    f.press("B");
    CHECK_TRUE(f.state.isKeyHeld(KEY_SPACE));
    CHECK_TRUE(f.state.isMouseButtonHeld(BTN_RIGHT));
    f.engine.reset();
    CHECK_FALSE(f.state.isKeyHeld(KEY_SPACE));
    CHECK_FALSE(f.state.isMouseButtonHeld(BTN_RIGHT));
    CHECK_EQ(f.sink.countEvents("key", KEY_SPACE, false), 1);
    CHECK_EQ(f.sink.countEvents("mouse_button", BTN_RIGHT, false), 1);
    CHECK_EQ(f.state.heldKeyCount(), static_cast<size_t>(0));
}

TEST_CASE(engine_invalid_profile_keeps_previous) {
    EngineFixture f;
    CHECK_TRUE(f.load(kButtonKeyProfile));
    Profile invalid;
    std::vector<std::string> errors;
    CHECK_FALSE(ConfigLoader::parseString(R"({
      "schemaVersion": 1, "profileId": "bad", "name": "bad",
      "mappings": [{"id": "x", "source": {"type": "button", "code": "A"}, "mode": "hold",
                    "action": {"type": "key", "code": "NOT_A_REAL_KEY"}}]
    })", invalid, errors));
    CHECK_FALSE(errors.empty());
    CHECK_TRUE(f.engine.hasProfile());
    CHECK_EQ(f.engine.profile().profileId, std::string("test_button_key"));
    f.press("A");
    CHECK_TRUE(f.state.isKeyHeld(KEY_SPACE));
}

int main() {
    return jbtest::runAll();
}
