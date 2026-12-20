#include <linux/input-event-codes.h>

#include "TestHarness.h"
#include "device/DeviceInfo.h"
#include "input/InputTranslator.h"

using namespace joybridge;

namespace {

DeviceInfo makeDevice() {
    DeviceInfo info;
    info.path = "/dev/input/event5";
    info.name = "Test Controller";
    info.bustype = 0x05;
    info.vendor = 0x045e;
    info.product = 0x028e;
    auto addAbs = [&info](uint16_t code, int min, int max) {
        AbsAxisInfo axis;
        axis.supported = true;
        axis.minimum = min;
        axis.maximum = max;
        info.absInfo[code] = axis;
        info.absAxes.push_back(code);
    };
    addAbs(ABS_X, -1000000, 1000000);
    addAbs(ABS_Y, -1000000, 1000000);
    addAbs(ABS_RX, 0, 1);
    addAbs(ABS_RY, 0, 1);
    addAbs(ABS_Z, -1000000, 1000000);
    addAbs(ABS_RZ, -1000000, 1000000);
    addAbs(ABS_HAT0X, -1, 1);
    addAbs(ABS_HAT0Y, -1, 1);
    return info;
}

input_event keyEvent(uint16_t code, int value) {
    input_event ev {};
    ev.type = EV_KEY;
    ev.code = code;
    ev.value = value;
    return ev;
}

input_event absEvent(uint16_t code, int value) {
    input_event ev {};
    ev.type = EV_ABS;
    ev.code = code;
    ev.value = value;
    return ev;
}

}  // namespace

TEST_CASE(translator_buttons_and_axes) {
    InputTranslator translator;
    translator.setDevice(makeDevice());
    translator.reset();

    std::vector<ControllerInput> out;
    translator.translate(keyEvent(BTN_SOUTH, 1), 1000, out);
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    CHECK_EQ(out[0].sourceName, std::string("A"));
    CHECK_TRUE(out[0].pressed);
    CHECK_EQ(out[0].kind, InputKind::Button);
    CHECK_TRUE(translator.snapshot().buttons.at("A"));

    out.clear();
    translator.translate(keyEvent(BTN_EAST, 0), 2000, out);
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    CHECK_FALSE(out[0].pressed);

    out.clear();
    translator.translate(absEvent(ABS_X, 500000), 3000, out);
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    CHECK_EQ(out[0].sourceName, std::string("LEFT_STICK_X"));
    CHECK_EQ(out[0].kind, InputKind::Axis);
    CHECK_NEAR(out[0].normalizedValue, 0.5f, 1e-3);

    out.clear();
    translator.translate(absEvent(ABS_Y, -1000000), 4000, out);
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    CHECK_NEAR(out[0].normalizedValue, -1.0f, 1e-3);

    // 数字扳机按键（BTN_TL2）作为 LT 按钮输出
    out.clear();
    translator.translate(keyEvent(BTN_TL2, 1), 5000, out);
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    CHECK_EQ(out[0].sourceName, std::string("LT"));
    CHECK_TRUE(out[0].pressed);

    // 非手柄事件忽略
    out.clear();
    input_event msc {};
    msc.type = EV_MSC;
    msc.code = MSC_SCAN;
    msc.value = 1;
    translator.translate(msc, 6000, out);
    CHECK_TRUE(out.empty());
}

TEST_CASE(translator_trigger_axis_and_combined_mode) {
    InputTranslator translator;
    translator.setDevice(makeDevice());

    std::vector<ControllerInput> out;
    translator.translate(absEvent(ABS_Z, 500000), 1000, out);
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    CHECK_EQ(out[0].sourceName, std::string("LEFT_TRIGGER"));
    CHECK_EQ(out[0].kind, InputKind::Trigger);
    CHECK_NEAR(out[0].normalizedValue, 0.5f, 1e-3);

    out.clear();
    translator.translate(absEvent(ABS_RZ, -1000000), 2000, out);
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    CHECK_EQ(out[0].sourceName, std::string("RIGHT_TRIGGER"));
    CHECK_NEAR(out[0].normalizedValue, 0.0f, 1e-6);

    // 组合扳机轴模式：ABS_Z 负半轴 = LT，正半轴 = RT
    TranslatorOptions options;
    options.combinedTriggers = true;
    translator.setOptions(options);
    out.clear();
    translator.translate(absEvent(ABS_Z, -500000), 3000, out);
    CHECK_EQ(out.size(), static_cast<size_t>(2));
    CHECK_EQ(out[0].sourceName, std::string("LEFT_TRIGGER"));
    CHECK_NEAR(out[0].normalizedValue, 0.5f, 1e-3);
    CHECK_EQ(out[1].sourceName, std::string("RIGHT_TRIGGER"));
    CHECK_NEAR(out[1].normalizedValue, 0.0f, 1e-6);
}

TEST_CASE(translator_hat_generates_dpad_buttons) {
    InputTranslator translator;
    translator.setDevice(makeDevice());
    std::vector<ControllerInput> out;

    translator.translate(absEvent(ABS_HAT0X, -1), 1000, out);
    bool foundHat = false;
    bool foundDpad = false;
    for (const auto& input : out) {
        if (input.kind == InputKind::Hat && input.sourceName == "HAT0_X" && input.normalizedValue == -1.0f) foundHat = true;
        if (input.kind == InputKind::Button && input.sourceName == "DPAD_LEFT" && input.pressed) foundDpad = true;
    }
    CHECK_TRUE(foundHat);
    CHECK_TRUE(foundDpad);
    CHECK_TRUE(translator.snapshot().buttons.at("DPAD_LEFT"));

    out.clear();
    translator.translate(absEvent(ABS_HAT0X, 0), 2000, out);
    bool released = false;
    for (const auto& input : out) {
        if (input.kind == InputKind::Button && input.sourceName == "DPAD_LEFT" && !input.pressed) released = true;
    }
    CHECK_TRUE(released);

    // BTN_DPAD_* 按钮与 hat 合并
    out.clear();
    translator.translate(keyEvent(BTN_DPAD_UP, 1), 3000, out);
    CHECK_TRUE(translator.snapshot().buttons.at("DPAD_UP"));
    out.clear();
    translator.translate(keyEvent(BTN_DPAD_UP, 0), 4000, out);
    CHECK_FALSE(translator.snapshot().buttons.at("DPAD_UP"));
}

TEST_CASE(translator_stick_calibration) {
    InputTranslator translator;
    translator.setDevice(makeDevice());
    translator.beginCalibration();
    std::vector<ControllerInput> out;
    translator.translate(absEvent(ABS_X, 100000), 1000, out);
    translator.translate(absEvent(ABS_X, 100000), 2000, out);
    translator.translate(absEvent(ABS_Y, -100000), 3000, out);
    std::map<std::string, AxisCalibrationData> calibration;
    translator.finishCalibration(calibration);
    CHECK_TRUE(calibration.count("LEFT_STICK_X") == 1);
    CHECK_NEAR(calibration["LEFT_STICK_X"].centerOffset, 0.1f, 1e-3);
    CHECK_NEAR(calibration["LEFT_STICK_Y"].centerOffset, -0.1f, 1e-3);

    // 校准后同位置输入应归零
    out.clear();
    translator.translate(absEvent(ABS_X, 100000), 4000, out);
    CHECK_NEAR(out[0].normalizedValue, 0.0f, 1e-3);
}

int main() {
    return jbtest::runAll();
}
