#include "InputState.h"

namespace joybridge {

void InputState::reset() {
    snapshot_ = InputStateSnapshot{};
}

void InputState::setButton(const std::string& name, bool pressed) {
    snapshot_.buttons[name] = pressed;
}

void InputState::setAxis(const std::string& name, float normalized) {
    snapshot_.axes[name] = normalized;
}

void InputState::setTrigger(bool left, float value) {
    if (left) {
        snapshot_.leftTrigger = value;
    } else {
        snapshot_.rightTrigger = value;
    }
}

void InputState::setHat(int x, int y) {
    snapshot_.hatX = x;
    snapshot_.hatY = y;
}

bool InputState::isPressed(const std::string& name) const {
    auto it = snapshot_.buttons.find(name);
    return it != snapshot_.buttons.end() && it->second;
}

float InputState::axisValue(const std::string& name) const {
    auto it = snapshot_.axes.find(name);
    return it != snapshot_.axes.end() ? it->second : 0.0f;
}

}  // namespace joybridge
