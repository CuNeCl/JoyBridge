#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "engine/MappingConfig.h"
#include "engine/MouseVelocityController.h"
#include "engine/StateManager.h"
#include "engine/StickToKeyboardController.h"
#include "input/ControllerInput.h"
#include "input/InputState.h"
#include "output/OutputSink.h"

namespace joybridge {

// 配置驱动的映射引擎：不硬编码任何映射规则，所有行为由 Profile 决定。
class MappingEngine {
public:
    MappingEngine(StateManager* stateManager, OutputSink* sink);

    // 加载配置；配置无效时保持原状态不变并返回 false。
    bool loadProfile(const Profile& profile, std::vector<std::string>& errors);
    void unload();
    bool hasProfile() const { return profileLoaded_; }
    const Profile& profile() const { return profile_; }

    // 处理标准化输入事件（在输入线程/事件循环中调用）。
    void onInputEvent(const ControllerInput& input, int64_t nowNs);

    // 周期驱动：鼠标速度积分、WASD/方向键更新、连发/长按/点击脉冲。
    void tick(int64_t nowNs);

    // 释放全部输出并清空运行时状态。
    void reset();

    // 实时调整参数（写入当前配置并同步运行时控制器）。
    void setSensitivity(float sensitivity);
    void setDeadzone(float deadzone);

    const InputStateSnapshot& inputSnapshot() const { return inputSnapshot_; }

private:
    enum class ActionKind { Key, KeyCombination, MouseButton, MouseMove, MouseScroll, Wasd, ArrowKeys };
    enum class Mode { Hold, Toggle, Tap, DoubleTap, LongPress, ShortPress, Repeat, Analog, Threshold };
    enum class SourceKind { Button, Stick, Hat, Trigger, Axis };

    struct CompiledRule {
        MappingRule rule;
        SourceKind sourceKind = SourceKind::Button;
        Mode mode = Mode::Hold;
        ActionKind action = ActionKind::Key;
        int mouseButtonCode = 0;
        float triggerPressThreshold = 0.5f;
        float triggerReleaseThreshold = 0.35f;

        // 运行时状态
        bool conditionSatisfied = false;
        bool active = false;
        bool longPressFired = false;
        bool pendingPulse = false;
        int64_t pulseReleaseNs = 0;
        int64_t pressStartNs = 0;
        int64_t lastTapNs = 0;
        int64_t nextRepeatNs = 0;
        int lastDirectionMask = 0;

        StickToKeyboardController stickKeyboard;
        MouseVelocityController mouseVelocity;
    };

    void compileRule(const MappingRule& rule, const ProfileSettings& settings, CompiledRule& out);
    void configureAnalogRules();
    void initSnapshotDefaults();
    void updateInputSnapshot(int64_t nowNs);

    void evaluateDiscreteRules(int64_t nowNs);
    bool isConditionSatisfied(const CompiledRule& rule) const;
    bool isSourcePressed(const CompiledRule& rule) const;
    bool allRequirePressed(const CompiledRule& rule) const;
    bool isComboSuppressed(const CompiledRule& rule) const;
    void applySatisfiedChange(CompiledRule& rule, bool satisfied, int64_t nowNs);

    void activateRule(CompiledRule& rule);
    void deactivateRule(CompiledRule& rule);
    void retriggerRule(CompiledRule& rule);
    void releaseDirectionKeys(CompiledRule& rule);

    void tickAnalogRules(float dtSeconds);
    void updateDirectionKeys(CompiledRule& rule, int newMask, int upKey, int downKey, int leftKey, int rightKey);
    void flushMouseOutput();

    bool buttonPressed(const std::string& name) const;
    float axisValue(const std::string& name) const;
    float triggerValueFor(const std::string& code) const;

    StateManager* state_ = nullptr;
    OutputSink* sink_ = nullptr;

    Profile profile_;
    bool profileLoaded_ = false;
    std::vector<CompiledRule> rules_;
    // 已被用户映射规则接管的 Android 原生系统按键（标准名 ANDROID_*）；
    // 不在此集合中的 Android 原生按键按下/释放时直接透传为同名虚拟按键，保持系统原生行为。
    std::set<std::string> mappedAndroidKeys_;

    std::map<std::string, bool> buttons_;
    std::map<std::string, float> axes_;
    float leftTrigger_ = 0.0f;
    float rightTrigger_ = 0.0f;
    int hatX_ = 0;
    int hatY_ = 0;

    InputStateSnapshot inputSnapshot_;

    float mouseAccumX_ = 0.0f;
    float mouseAccumY_ = 0.0f;
    float scrollAccumV_ = 0.0f;
    float scrollAccumH_ = 0.0f;
    int64_t lastTickNs_ = 0;
};

}  // namespace joybridge
