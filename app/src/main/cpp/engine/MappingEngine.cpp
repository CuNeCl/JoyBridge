#include "MappingEngine.h"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <cmath>

#include "common/InputCodes.h"
#include "common/Logger.h"

namespace joybridge {
namespace {

constexpr int64_t kMsToNs = 1000000LL;
constexpr int64_t kDoubleTapWindowNs = 300LL * kMsToNs;

}  // namespace

MappingEngine::MappingEngine(StateManager* stateManager, OutputSink* sink)
    : state_(stateManager), sink_(sink) {}

void MappingEngine::compileRule(const MappingRule& rule, const ProfileSettings& settings, CompiledRule& out) {
    out = CompiledRule{};
    out.rule = rule;

    if (rule.sourceType == "button") {
        out.sourceKind = SourceKind::Button;
    } else if (rule.sourceType == "android_key") {
        // Android 原生系统按键作为映射来源：与普通按钮同构（标准名 ANDROID_*）
        out.sourceKind = SourceKind::Button;
        const std::string canonical = canonicalAndroidKeyName(rule.sourceCode);
        if (!canonical.empty()) {
            out.rule.sourceCode = canonical;
        }
    } else if (rule.sourceType == "stick") {
        out.sourceKind = SourceKind::Stick;
    } else if (rule.sourceType == "hat") {
        // 具体方向 DPAD_UP 等与普通按钮同构；DPAD/HAT0 为聚合十字键
        if (rule.sourceCode == "DPAD_UP" || rule.sourceCode == "DPAD_DOWN" ||
            rule.sourceCode == "DPAD_LEFT" || rule.sourceCode == "DPAD_RIGHT") {
            out.sourceKind = SourceKind::Button;
        } else {
            out.sourceKind = SourceKind::Hat;
        }
    } else if (rule.sourceType == "trigger") {
        out.sourceKind = SourceKind::Trigger;
    } else {
        out.sourceKind = SourceKind::Axis;
    }

    if (rule.mode == "hold") out.mode = Mode::Hold;
    else if (rule.mode == "toggle") out.mode = Mode::Toggle;
    else if (rule.mode == "tap") out.mode = Mode::Tap;
    else if (rule.mode == "double_tap") out.mode = Mode::DoubleTap;
    else if (rule.mode == "long_press") out.mode = Mode::LongPress;
    else if (rule.mode == "short_press") out.mode = Mode::ShortPress;
    else if (rule.mode == "repeat") out.mode = Mode::Repeat;
    else if (rule.mode == "analog") out.mode = Mode::Analog;
    else out.mode = Mode::Threshold;

    if (rule.actionType == "key") {
        out.action = ActionKind::Key;
        if (out.rule.keyCodes.size() != 1) {
            const int code = keyCodeFromName(rule.actionCode);
            out.rule.keyCodes.clear();
            if (code >= 0) {
                out.rule.keyCodes.push_back(code);
            }
        }
    } else if (rule.actionType == "key_combination") {
        out.action = ActionKind::KeyCombination;
    } else if (rule.actionType == "mouse_button") {
        out.action = ActionKind::MouseButton;
        out.mouseButtonCode = mouseButtonCodeFromName(rule.actionCode);
    } else if (rule.actionType == "mouse_move") {
        out.action = ActionKind::MouseMove;
    } else if (rule.actionType == "mouse_scroll") {
        out.action = ActionKind::MouseScroll;
    } else if (rule.actionType == "wasd") {
        out.action = ActionKind::Wasd;
    } else {
        out.action = ActionKind::ArrowKeys;
    }

    out.triggerPressThreshold = rule.threshold >= 0.0f ? rule.threshold : settings.triggerThreshold;
    out.triggerReleaseThreshold = rule.exitThreshold >= 0.0f ? rule.exitThreshold : settings.triggerReleaseThreshold;
    if (out.triggerReleaseThreshold >= out.triggerPressThreshold) {
        out.triggerReleaseThreshold = std::max(0.0f, out.triggerPressThreshold - 0.05f);
    }
}

void MappingEngine::configureAnalogRules() {
    const ProfileSettings& s = profile_.settings;
    for (auto& r : rules_) {
        if (r.sourceKind == SourceKind::Stick || r.sourceKind == SourceKind::Hat) {
            StickToKeyboardController::Config config;
            config.enterThreshold = s.wasdEnterThreshold;
            config.exitThreshold = s.wasdExitThreshold;
            config.invertX = r.rule.invertX;
            config.invertY = r.rule.invertY;
            r.stickKeyboard.configure(config);
            r.lastDirectionMask = 0;

            MouseVelocityController::Config mouseConfig;
            mouseConfig.deadzone = s.deadzone;
            mouseConfig.squareDeadzone = s.squareDeadzone;
            mouseConfig.curveGamma = s.curveGamma;
            mouseConfig.sensitivity = s.sensitivity * r.rule.sensitivity;
            mouseConfig.acceleration = s.acceleration;
            mouseConfig.baseSpeed = s.mouseSpeed;
            mouseConfig.invertX = r.rule.invertX;
            mouseConfig.invertY = r.rule.invertY;
            r.mouseVelocity.configure(mouseConfig);
        }
    }
}

void MappingEngine::initSnapshotDefaults() {
    inputSnapshot_ = InputStateSnapshot{};
    for (const char* name : {"LEFT_STICK_X", "LEFT_STICK_Y", "RIGHT_STICK_X", "RIGHT_STICK_Y"}) {
        if (axes_.find(name) == axes_.end()) {
            axes_[name] = 0.0f;
        }
    }
    for (const char* name : {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "SELECT", "START", "MODE", "L3", "R3",
                             "DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT"}) {
        if (buttons_.find(name) == buttons_.end()) {
            buttons_[name] = false;
        }
    }
    for (const auto& name : allAndroidKeyNames()) {
        if (buttons_.find(name) == buttons_.end()) {
            buttons_[name] = false;
        }
    }
    inputSnapshot_.buttons = buttons_;
    inputSnapshot_.axes = axes_;
    inputSnapshot_.leftTrigger = leftTrigger_;
    inputSnapshot_.rightTrigger = rightTrigger_;
    inputSnapshot_.hatX = hatX_;
    inputSnapshot_.hatY = hatY_;
}

bool MappingEngine::loadProfile(const Profile& profile, std::vector<std::string>& errors) {
    errors.clear();
    if (!ConfigLoader::validate(profile, errors)) {
        return false;
    }
    // 先编译全部规则，确保配置整体有效后再替换运行时状态。
    std::vector<CompiledRule> compiled;
    compiled.reserve(profile.mappings.size());
    for (const auto& rule : profile.mappings) {
        CompiledRule item;
        compileRule(rule, profile.settings, item);
        compiled.push_back(std::move(item));
    }

    reset();
    profile_ = profile;
    profileLoaded_ = true;
    rules_ = std::move(compiled);
    configureAnalogRules();
    initSnapshotDefaults();
    // 记录被映射规则接管的 Android 原生系统按键：未接管的按键将保持透传（原生行为）
    mappedAndroidKeys_.clear();
    for (const auto& rule : rules_) {
        if (rule.sourceKind == SourceKind::Button && isAndroidNativeKeyName(rule.rule.sourceCode)) {
            mappedAndroidKeys_.insert(canonicalAndroidKeyName(rule.rule.sourceCode));
        }
    }
    logInfo("MappingEngine", "已加载配置 " + profile_.profileId + "，规则数 " + std::to_string(rules_.size()));
    return true;
}

void MappingEngine::unload() {
    reset();
    profileLoaded_ = false;
    rules_.clear();
    mappedAndroidKeys_.clear();
    profile_ = Profile{};
}

void MappingEngine::reset() {
    for (auto& rule : rules_) {
        if (rule.active) {
            deactivateRule(rule);
        }
        releaseDirectionKeys(rule);
        rule.conditionSatisfied = false;
        rule.longPressFired = false;
        rule.pendingPulse = false;
        rule.lastTapNs = 0;
        rule.lastDirectionMask = 0;
        rule.stickKeyboard.reset();
    }
    // 兜底释放所有输出，确保任何情况下不遗留按下状态。
    if (state_) {
        state_->releaseAll();
    }
    if (sink_) {
        sink_->releaseAll();
    }
    buttons_.clear();
    mappedAndroidKeys_.clear();
    for (const auto& rule : rules_) {
        if (rule.sourceKind == SourceKind::Button && isAndroidNativeKeyName(rule.rule.sourceCode)) {
            mappedAndroidKeys_.insert(canonicalAndroidKeyName(rule.rule.sourceCode));
        }
    }
    axes_.clear();
    leftTrigger_ = 0.0f;
    rightTrigger_ = 0.0f;
    hatX_ = 0;
    hatY_ = 0;
    mouseAccumX_ = 0.0f;
    mouseAccumY_ = 0.0f;
    scrollAccumV_ = 0.0f;
    scrollAccumH_ = 0.0f;
    lastTickNs_ = 0;
    inputSnapshot_ = InputStateSnapshot{};
}

bool MappingEngine::buttonPressed(const std::string& name) const {
    auto it = buttons_.find(name);
    return it != buttons_.end() && it->second;
}

float MappingEngine::axisValue(const std::string& name) const {
    auto it = axes_.find(name);
    return it != axes_.end() ? it->second : 0.0f;
}

float MappingEngine::triggerValueFor(const std::string& code) const {
    if (code == "LT" || code == "LEFT_TRIGGER") {
        return std::max(leftTrigger_, buttonPressed("LT") ? 1.0f : 0.0f);
    }
    if (code == "RT" || code == "RIGHT_TRIGGER") {
        return std::max(rightTrigger_, buttonPressed("RT") ? 1.0f : 0.0f);
    }
    return 0.0f;
}

bool MappingEngine::isSourcePressed(const CompiledRule& rule) const {
    switch (rule.sourceKind) {
        case SourceKind::Button:
            return buttonPressed(rule.rule.sourceCode);
        case SourceKind::Hat:
            return buttonPressed("DPAD_UP") || buttonPressed("DPAD_DOWN") || buttonPressed("DPAD_LEFT") ||
                   buttonPressed("DPAD_RIGHT");
        case SourceKind::Trigger:
            return triggerValueFor(rule.rule.sourceCode) > rule.triggerReleaseThreshold;
        case SourceKind::Stick:
        case SourceKind::Axis: {
            // 离散模式下的摇杆/轴来源：任一轴幅度超过进入阈值视为按下
            if (rule.rule.sourceCode == "LEFT_STICK") {
                return std::fabs(axisValue("LEFT_STICK_X")) >= profile_.settings.wasdEnterThreshold ||
                       std::fabs(axisValue("LEFT_STICK_Y")) >= profile_.settings.wasdEnterThreshold;
            }
            if (rule.rule.sourceCode == "RIGHT_STICK") {
                return std::fabs(axisValue("RIGHT_STICK_X")) >= profile_.settings.wasdEnterThreshold ||
                       std::fabs(axisValue("RIGHT_STICK_Y")) >= profile_.settings.wasdEnterThreshold;
            }
            return std::fabs(axisValue(rule.rule.sourceCode)) >= profile_.settings.wasdEnterThreshold;
        }
    }
    return false;
}

bool MappingEngine::allRequirePressed(const CompiledRule& rule) const {
    for (const auto& req : rule.rule.requireButtons) {
        if (!buttonPressed(req)) {
            return false;
        }
    }
    return true;
}

bool MappingEngine::isComboSuppressed(const CompiledRule& rule) const {
    if (rule.sourceKind != SourceKind::Button || !rule.rule.requireButtons.empty()) {
        return false;
    }
    // 同一来源按钮存在当前满足的组合规则时，抑制普通规则，避免重复触发。
    for (const auto& other : rules_) {
        if (other.sourceKind != SourceKind::Button) continue;
        if (other.rule.requireButtons.empty()) continue;
        if (other.rule.sourceCode != rule.rule.sourceCode) continue;
        if (buttonPressed(other.rule.sourceCode) && allRequirePressed(other)) {
            return true;
        }
    }
    return false;
}

bool MappingEngine::isConditionSatisfied(const CompiledRule& rule) const {
    if (rule.sourceKind == SourceKind::Trigger) {
        const float value = triggerValueFor(rule.rule.sourceCode);
        if (!rule.conditionSatisfied) {
            return value >= rule.triggerPressThreshold;
        }
        // 迟滞：保持在按下状态直到低于/等于释放阈值
        return value > rule.triggerReleaseThreshold;
    }
    return isSourcePressed(rule) && allRequirePressed(rule) && !isComboSuppressed(rule);
}

void MappingEngine::onInputEvent(const ControllerInput& input, int64_t nowNs) {
    if (!profileLoaded_) {
        return;
    }
    bool discreteChanged = false;
    switch (input.kind) {
        case InputKind::Button: {
            const bool previous = buttonPressed(input.sourceName);
            if (previous != input.pressed) {
                buttons_[input.sourceName] = input.pressed;
                discreteChanged = true;
                // Android 原生系统按键：若用户没有为该按键配置任何映射规则，则按原生键码透传到虚拟键盘，
                // 保持系统原生行为（BACK/HOME/VOLUME/POWER/SEARCH 等，按住即长按）。
                if (isAndroidNativeKeyName(input.sourceName)) {
                    const std::string canonical = canonicalAndroidKeyName(input.sourceName);
                    if (mappedAndroidKeys_.find(canonical) == mappedAndroidKeys_.end()) {
                        const int linuxCode = androidKeyCodeFromName(canonical);
                        if (linuxCode >= 0 && state_ != nullptr) {
                            const std::string owner = "passthrough:" + canonical;
                            if (input.pressed) {
                                state_->acquireKey(linuxCode, owner);
                            } else {
                                state_->releaseKey(linuxCode, owner);
                            }
                        }
                    }
                }
            }
            break;
        }
        case InputKind::Axis:
            axes_[input.sourceName] = input.normalizedValue;
            break;
        case InputKind::Trigger:
            if (input.sourceName == "LEFT_TRIGGER") {
                leftTrigger_ = input.normalizedValue;
            } else if (input.sourceName == "RIGHT_TRIGGER") {
                rightTrigger_ = input.normalizedValue;
            }
            discreteChanged = true;
            break;
        case InputKind::Hat:
            if (input.sourceName == "HAT0_X") {
                hatX_ = input.rawValue > 0 ? 1 : (input.rawValue < 0 ? -1 : 0);
            } else if (input.sourceName == "HAT0_Y") {
                hatY_ = input.rawValue > 0 ? 1 : (input.rawValue < 0 ? -1 : 0);
            }
            discreteChanged = true;
            break;
    }
    updateInputSnapshot(nowNs);
    if (discreteChanged) {
        evaluateDiscreteRules(nowNs);
    }
}

void MappingEngine::updateInputSnapshot(int64_t nowNs) {
    inputSnapshot_.buttons = buttons_;
    inputSnapshot_.axes = axes_;
    inputSnapshot_.leftTrigger = leftTrigger_;
    inputSnapshot_.rightTrigger = rightTrigger_;
    inputSnapshot_.hatX = hatX_;
    inputSnapshot_.hatY = hatY_;
    inputSnapshot_.timestampNs = nowNs;
}

void MappingEngine::evaluateDiscreteRules(int64_t nowNs) {
    for (auto& rule : rules_) {
        if (rule.mode == Mode::Analog) {
            continue;
        }
        const bool satisfied = isConditionSatisfied(rule);
        if (satisfied == rule.conditionSatisfied) {
            continue;
        }
        rule.conditionSatisfied = satisfied;
        applySatisfiedChange(rule, satisfied, nowNs);
    }
}

void MappingEngine::applySatisfiedChange(CompiledRule& rule, bool satisfied, int64_t nowNs) {
    switch (rule.mode) {
        case Mode::Hold:
        case Mode::Threshold:
            if (satisfied) {
                activateRule(rule);
            } else {
                deactivateRule(rule);
            }
            break;
        case Mode::Toggle:
            if (satisfied) {
                if (rule.active) {
                    deactivateRule(rule);
                } else {
                    activateRule(rule);
                }
            }
            break;
        case Mode::Tap:
            if (satisfied) {
                activateRule(rule);
                rule.pendingPulse = true;
                rule.pulseReleaseNs = nowNs + static_cast<int64_t>(rule.rule.tapDurationMs) * kMsToNs;
            }
            break;
        case Mode::DoubleTap:
            if (satisfied) {
                if (rule.lastTapNs != 0 && nowNs - rule.lastTapNs <= kDoubleTapWindowNs) {
                    rule.lastTapNs = 0;
                    activateRule(rule);
                    rule.pendingPulse = true;
                    rule.pulseReleaseNs = nowNs + static_cast<int64_t>(rule.rule.tapDurationMs) * kMsToNs;
                } else {
                    rule.lastTapNs = nowNs;
                }
            }
            break;
        case Mode::LongPress:
            if (satisfied) {
                rule.pressStartNs = nowNs;
                rule.longPressFired = false;
            } else {
                // 保留 longPressFired 直到下一次按下，供同一来源的 short_press 规则判断本次是否为长按
                if (rule.active) {
                    deactivateRule(rule);
                }
            }
            break;
        case Mode::ShortPress:
            if (!satisfied) {
                // 短按：在松开时触发一次脉冲；若同一来源的长按规则本次已触发，则抑制短按
                bool longPressTriggered = false;
                for (const auto& other : rules_) {
                    if (other.mode == Mode::LongPress && other.sourceKind == rule.sourceKind &&
                        other.rule.sourceCode == rule.rule.sourceCode && other.longPressFired) {
                        longPressTriggered = true;
                        break;
                    }
                }
                if (!longPressTriggered) {
                    activateRule(rule);
                    rule.pendingPulse = true;
                    rule.pulseReleaseNs = nowNs + static_cast<int64_t>(rule.rule.tapDurationMs) * kMsToNs;
                }
            }
            break;
        case Mode::Repeat:
            if (satisfied) {
                activateRule(rule);
                rule.nextRepeatNs = nowNs + static_cast<int64_t>(rule.rule.repeatIntervalMs) * kMsToNs;
            } else {
                deactivateRule(rule);
            }
            break;
        case Mode::Analog:
            break;
    }
}

void MappingEngine::activateRule(CompiledRule& rule) {
    if (rule.active) {
        return;
    }
    const std::string owner = rule.rule.id;
    switch (rule.action) {
        case ActionKind::Key:
        case ActionKind::KeyCombination:
            for (int code : rule.rule.keyCodes) {
                if (state_) {
                    state_->acquireKey(code, owner);
                }
            }
            rule.active = true;
            break;
        case ActionKind::MouseButton:
            if (rule.mouseButtonCode > 0 && state_) {
                state_->acquireMouseButton(rule.mouseButtonCode, owner);
            }
            rule.active = true;
            break;
        default:
            // 模拟类动作不通过离散激活持有
            break;
    }
}

void MappingEngine::deactivateRule(CompiledRule& rule) {
    if (!rule.active) {
        return;
    }
    const std::string owner = rule.rule.id;
    switch (rule.action) {
        case ActionKind::Key:
        case ActionKind::KeyCombination:
            for (auto it = rule.rule.keyCodes.rbegin(); it != rule.rule.keyCodes.rend(); ++it) {
                if (state_) {
                    state_->releaseKey(*it, owner);
                }
            }
            break;
        case ActionKind::MouseButton:
            if (rule.mouseButtonCode > 0 && state_) {
                state_->releaseMouseButton(rule.mouseButtonCode, owner);
            }
            break;
        default:
            break;
    }
    rule.active = false;
}

void MappingEngine::retriggerRule(CompiledRule& rule) {
    const std::string owner = rule.rule.id;
    switch (rule.action) {
        case ActionKind::Key:
        case ActionKind::KeyCombination:
            for (auto it = rule.rule.keyCodes.rbegin(); it != rule.rule.keyCodes.rend(); ++it) {
                if (state_) state_->releaseKey(*it, owner);
            }
            for (int code : rule.rule.keyCodes) {
                if (state_) state_->acquireKey(code, owner);
            }
            break;
        case ActionKind::MouseButton:
            if (rule.mouseButtonCode > 0 && state_) {
                state_->releaseMouseButton(rule.mouseButtonCode, owner);
                state_->acquireMouseButton(rule.mouseButtonCode, owner);
            }
            break;
        default:
            break;
    }
}

void MappingEngine::releaseDirectionKeys(CompiledRule& rule) {
    if (!state_) {
        return;
    }
    int keys[4] = {0, 0, 0, 0};
    if (rule.action == ActionKind::Wasd) {
        keys[0] = KEY_W; keys[1] = KEY_S; keys[2] = KEY_A; keys[3] = KEY_D;
    } else if (rule.action == ActionKind::ArrowKeys) {
        keys[0] = KEY_UP; keys[1] = KEY_DOWN; keys[2] = KEY_LEFT; keys[3] = KEY_RIGHT;
    } else {
        return;
    }
    const std::string owner = rule.rule.id;
    for (int key : keys) {
        state_->releaseKey(key, owner);
    }
    rule.lastDirectionMask = 0;
}

void MappingEngine::updateDirectionKeys(CompiledRule& rule, int newMask, int upKey, int downKey, int leftKey, int rightKey) {
    if (!state_) {
        return;
    }
    const std::string owner = rule.rule.id;
    const int diff = rule.lastDirectionMask ^ newMask;
    if (diff == 0) {
        return;
    }
    const int bits[4] = {StickToKeyboardController::kUp, StickToKeyboardController::kDown,
                         StickToKeyboardController::kLeft, StickToKeyboardController::kRight};
    const int keys[4] = {upKey, downKey, leftKey, rightKey};
    for (int i = 0; i < 4; ++i) {
        if ((diff & bits[i]) == 0) {
            continue;
        }
        if (newMask & bits[i]) {
            state_->acquireKey(keys[i], owner);
        } else {
            state_->releaseKey(keys[i], owner);
        }
    }
    rule.lastDirectionMask = newMask;
}

void MappingEngine::tick(int64_t nowNs) {
    if (!profileLoaded_) {
        return;
    }
    float dtSeconds = 0.0f;
    if (lastTickNs_ != 0 && nowNs > lastTickNs_) {
        dtSeconds = static_cast<float>(static_cast<double>(nowNs - lastTickNs_) / 1e9);
    }
    lastTickNs_ = nowNs;

    for (auto& rule : rules_) {
        if (rule.pendingPulse && nowNs >= rule.pulseReleaseNs) {
            rule.pendingPulse = false;
            deactivateRule(rule);
        }
        if (rule.mode == Mode::LongPress && rule.conditionSatisfied && !rule.longPressFired &&
            nowNs - rule.pressStartNs >= static_cast<int64_t>(rule.rule.longPressMs) * kMsToNs) {
            rule.longPressFired = true;
            activateRule(rule);
        }
        if (rule.mode == Mode::Repeat && rule.active && nowNs >= rule.nextRepeatNs) {
            rule.nextRepeatNs = nowNs + static_cast<int64_t>(rule.rule.repeatIntervalMs) * kMsToNs;
            retriggerRule(rule);
        }
    }

    tickAnalogRules(dtSeconds);
    flushMouseOutput();
    updateInputSnapshot(nowNs);
}

void MappingEngine::tickAnalogRules(float dtSeconds) {
    float totalDx = 0.0f;
    float totalDy = 0.0f;
    float scrollV = 0.0f;
    float scrollH = 0.0f;
    const float scrollSpeed = profile_.settings.scrollSpeed;

    for (auto& rule : rules_) {
        // 方向键输出（WASD/方向键）无论 hold 还是 analog 模式都在周期 tick 中按当前摇杆/十字键状态更新
        const bool directionRule = (rule.action == ActionKind::Wasd || rule.action == ActionKind::ArrowKeys) &&
                                   (rule.sourceKind == SourceKind::Stick || rule.sourceKind == SourceKind::Hat ||
                                    rule.sourceKind == SourceKind::Axis);
        if (rule.mode != Mode::Analog && !directionRule) {
            continue;
        }
        if (rule.sourceKind == SourceKind::Stick || rule.sourceKind == SourceKind::Axis) {
            std::string xName;
            std::string yName;
            if (rule.rule.sourceCode == "LEFT_STICK") {
                xName = "LEFT_STICK_X";
                yName = "LEFT_STICK_Y";
            } else if (rule.rule.sourceCode == "RIGHT_STICK") {
                xName = "RIGHT_STICK_X";
                yName = "RIGHT_STICK_Y";
            } else if (rule.rule.sourceCode == "LEFT_STICK_X" || rule.rule.sourceCode == "LEFT_STICK_Y" ||
                       rule.rule.sourceCode == "RIGHT_STICK_X" || rule.rule.sourceCode == "RIGHT_STICK_Y") {
                xName = rule.rule.sourceCode;
            } else {
                continue;
            }
            const float x = axisValue(xName);
            const float y = yName.empty() ? 0.0f : axisValue(yName);
            switch (rule.action) {
                case ActionKind::MouseMove: {
                    float dx = 0.0f;
                    float dy = 0.0f;
                    rule.mouseVelocity.computeDelta(x, y, dtSeconds, dx, dy);
                    totalDx += dx;
                    totalDy += dy;
                    break;
                }
                case ActionKind::MouseScroll: {
                    float sx = x;
                    float sy = y;
                    if (rule.rule.invertX) sx = -sx;
                    if (rule.rule.invertY) sy = -sy;
                    // 摇杆向上（y 为负）产生正的滚轮值（向上滚动）
                    scrollV += (-sy) * scrollSpeed * rule.rule.scrollAmount * dtSeconds;
                    scrollH += sx * scrollSpeed * rule.rule.scrollAmount * dtSeconds;
                    break;
                }
                case ActionKind::Wasd: {
                    const int mask = rule.stickKeyboard.update(x, y);
                    updateDirectionKeys(rule, mask, KEY_W, KEY_S, KEY_A, KEY_D);
                    break;
                }
                case ActionKind::ArrowKeys: {
                    const int mask = rule.stickKeyboard.update(x, y);
                    updateDirectionKeys(rule, mask, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT);
                    break;
                }
                default:
                    break;
            }
        } else if (rule.sourceKind == SourceKind::Trigger) {
            if (rule.action == ActionKind::MouseScroll) {
                const float value = triggerValueFor(rule.rule.sourceCode);
                scrollV += (-value) * scrollSpeed * rule.rule.scrollAmount * dtSeconds;
            }
        } else if (rule.sourceKind == SourceKind::Hat) {
            if (rule.action == ActionKind::ArrowKeys || rule.action == ActionKind::Wasd) {
                int mask = 0;
                if (buttonPressed("DPAD_UP")) mask |= StickToKeyboardController::kUp;
                if (buttonPressed("DPAD_DOWN")) mask |= StickToKeyboardController::kDown;
                if (buttonPressed("DPAD_LEFT")) mask |= StickToKeyboardController::kLeft;
                if (buttonPressed("DPAD_RIGHT")) mask |= StickToKeyboardController::kRight;
                if (rule.rule.invertX) {
                    const int left = (mask & StickToKeyboardController::kLeft) ? 1 : 0;
                    const int right = (mask & StickToKeyboardController::kRight) ? 1 : 0;
                    mask &= ~(StickToKeyboardController::kLeft | StickToKeyboardController::kRight);
                    if (left) mask |= StickToKeyboardController::kRight;
                    if (right) mask |= StickToKeyboardController::kLeft;
                }
                if (rule.rule.invertY) {
                    const int up = (mask & StickToKeyboardController::kUp) ? 1 : 0;
                    const int down = (mask & StickToKeyboardController::kDown) ? 1 : 0;
                    mask &= ~(StickToKeyboardController::kUp | StickToKeyboardController::kDown);
                    if (up) mask |= StickToKeyboardController::kDown;
                    if (down) mask |= StickToKeyboardController::kUp;
                }
                if (rule.action == ActionKind::Wasd) {
                    updateDirectionKeys(rule, mask, KEY_W, KEY_S, KEY_A, KEY_D);
                } else {
                    updateDirectionKeys(rule, mask, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT);
                }
            }
        }
    }

    mouseAccumX_ += totalDx;
    mouseAccumY_ += totalDy;
    scrollAccumV_ += scrollV;
    scrollAccumH_ += scrollH;
}

void MappingEngine::flushMouseOutput() {
    if (!sink_) {
        return;
    }
    const int dx = static_cast<int>(mouseAccumX_);
    const int dy = static_cast<int>(mouseAccumY_);
    if (dx != 0 || dy != 0) {
        mouseAccumX_ -= static_cast<float>(dx);
        mouseAccumY_ -= static_cast<float>(dy);
        sink_->mouseMove(dx, dy);
    }
    const int vertical = static_cast<int>(scrollAccumV_);
    const int horizontal = static_cast<int>(scrollAccumH_);
    if (vertical != 0 || horizontal != 0) {
        scrollAccumV_ -= static_cast<float>(vertical);
        scrollAccumH_ -= static_cast<float>(horizontal);
        sink_->mouseScroll(vertical, horizontal);
    }
}

void MappingEngine::setSensitivity(float sensitivity) {
    profile_.settings.sensitivity = std::clamp(sensitivity, 0.05f, 10.0f);
    configureAnalogRules();
}

void MappingEngine::setDeadzone(float deadzone) {
    profile_.settings.deadzone = std::clamp(deadzone, 0.0f, 0.9f);
    configureAnalogRules();
}

}  // namespace joybridge
