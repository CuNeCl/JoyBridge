#include "StickToKeyboardController.h"

#include <algorithm>
#include <cmath>

namespace joybridge {

void StickToKeyboardController::configure(const Config& config) {
    config_ = config;
    config_.enterThreshold = std::clamp(config_.enterThreshold, 0.05f, 0.95f);
    config_.exitThreshold = std::clamp(config_.exitThreshold, 0.0f, config_.enterThreshold - 0.01f);
    activeMask_ = 0;
}

bool StickToKeyboardController::axisActive(bool current, float value, float thresholdEnter, float thresholdExit) const {
    // value 为方向化的正幅度（例如向上为 -y，向下为 y），避免同一轴同时触发相反方向。
    if (current) {
        return value >= thresholdExit;
    }
    return value >= thresholdEnter;
}

int StickToKeyboardController::update(float x, float y) {
    x = std::clamp(x, -1.0f, 1.0f);
    y = std::clamp(y, -1.0f, 1.0f);
    if (config_.invertX) x = -x;
    if (config_.invertY) y = -y;

    // y 向下为正，因此向上是 -y；x 向右为正。
    const bool upActive = axisActive((activeMask_ & kUp) != 0, -y, config_.enterThreshold, config_.exitThreshold);
    const bool downActive = axisActive((activeMask_ & kDown) != 0, y, config_.enterThreshold, config_.exitThreshold);
    const bool leftActive = axisActive((activeMask_ & kLeft) != 0, -x, config_.enterThreshold, config_.exitThreshold);
    const bool rightActive = axisActive((activeMask_ & kRight) != 0, x, config_.enterThreshold, config_.exitThreshold);

    int mask = 0;
    if (upActive) mask |= kUp;
    if (downActive) mask |= kDown;
    if (leftActive) mask |= kLeft;
    if (rightActive) mask |= kRight;
    activeMask_ = mask;
    return mask;
}

int StickToKeyboardController::keyForDirection(int directionBit, int upKey, int downKey, int leftKey, int rightKey) {
    switch (directionBit) {
        case kUp: return upKey;
        case kDown: return downKey;
        case kLeft: return leftKey;
        case kRight: return rightKey;
        default: return -1;
    }
}

}  // namespace joybridge
