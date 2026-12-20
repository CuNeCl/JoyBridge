#include "UinputManager.h"

#include "common/Logger.h"

namespace joybridge {

bool UinputManager::initialize(Error* error) {
    shutdown();
    Error keyboardError;
    if (keyboard_.create(&keyboardError)) {
        keyboardReady_ = true;
    } else {
        logError("UinputManager", "虚拟键盘创建失败: " + keyboardError.toString());
        if (error) {
            *error = keyboardError;
        }
        return false;
    }
    Error mouseError;
    if (mouse_.create(&mouseError)) {
        mouseReady_ = true;
    } else {
        logError("UinputManager", "虚拟鼠标创建失败: " + mouseError.toString());
        // 键盘已创建，回滚避免半初始化状态
        keyboard_.destroy();
        keyboardReady_ = false;
        if (error) {
            *error = mouseError;
        }
        return false;
    }
    logInfo("UinputManager", "虚拟键盘与虚拟鼠标已就绪");
    return true;
}

void UinputManager::shutdown() {
    if (keyboardReady_) {
        keyboard_.destroy();
        keyboardReady_ = false;
    }
    if (mouseReady_) {
        mouse_.destroy();
        mouseReady_ = false;
    }
}

void UinputManager::releaseAll() {
    if (keyboardReady_) {
        keyboard_.releaseAll();
    }
    if (mouseReady_) {
        mouse_.releaseAll();
    }
}

bool UinputOutput::keyEvent(int keyCode, bool down) {
    if (!manager_ || !manager_->keyboardReady()) {
        return false;
    }
    return down ? manager_->keyboard().keyDown(keyCode) : manager_->keyboard().keyUp(keyCode);
}

bool UinputOutput::mouseButtonEvent(int mouseButton, bool down) {
    if (!manager_ || !manager_->mouseReady()) {
        return false;
    }
    return down ? manager_->mouse().buttonDown(mouseButton) : manager_->mouse().buttonUp(mouseButton);
}

bool UinputOutput::mouseMove(int dx, int dy) {
    if (!manager_ || !manager_->mouseReady()) {
        return false;
    }
    return manager_->mouse().move(dx, dy);
}

bool UinputOutput::mouseScroll(int vertical, int horizontal) {
    if (!manager_ || !manager_->mouseReady()) {
        return false;
    }
    return manager_->mouse().scroll(vertical, horizontal);
}

void UinputOutput::releaseAll() {
    if (manager_) {
        manager_->releaseAll();
    }
}

}  // namespace joybridge
