#include "StateManager.h"

#include "common/Logger.h"

namespace joybridge {

StateManager::StateManager(OutputSink* sink) : sink_(sink) {}

void StateManager::acquireKey(int keyCode, const std::string& owner) {
    auto& owners = keys_[keyCode];
    if (owners.count(owner) != 0) {
        return;  // 幂等：同一持有者重复按下不重复计数
    }
    const bool wasEmpty = owners.empty();
    owners.insert(owner);
    if (wasEmpty && sink_) {
        sink_->keyEvent(keyCode, true);
    }
}

void StateManager::releaseKey(int keyCode, const std::string& owner) {
    auto it = keys_.find(keyCode);
    if (it == keys_.end()) {
        return;
    }
    if (it->second.erase(owner) == 0) {
        return;
    }
    if (it->second.empty()) {
        keys_.erase(it);
        if (sink_) {
            sink_->keyEvent(keyCode, false);
        }
    }
}

void StateManager::acquireMouseButton(int mouseButton, const std::string& owner) {
    auto& owners = mouseButtons_[mouseButton];
    if (owners.count(owner) != 0) {
        return;
    }
    const bool wasEmpty = owners.empty();
    owners.insert(owner);
    if (wasEmpty && sink_) {
        sink_->mouseButtonEvent(mouseButton, true);
    }
}

void StateManager::releaseMouseButton(int mouseButton, const std::string& owner) {
    auto it = mouseButtons_.find(mouseButton);
    if (it == mouseButtons_.end()) {
        return;
    }
    if (it->second.erase(owner) == 0) {
        return;
    }
    if (it->second.empty()) {
        mouseButtons_.erase(it);
        if (sink_) {
            sink_->mouseButtonEvent(mouseButton, false);
        }
    }
}

void StateManager::releaseAll() {
    if (keys_.empty() && mouseButtons_.empty()) {
        return;  // 幂等：没有按下的输出时不重复发送释放事件
    }
    std::vector<int> keys;
    keys.reserve(keys_.size());
    for (const auto& entry : keys_) {
        keys.push_back(entry.first);
    }
    std::vector<int> buttons;
    buttons.reserve(mouseButtons_.size());
    for (const auto& entry : mouseButtons_) {
        buttons.push_back(entry.first);
    }
    keys_.clear();
    mouseButtons_.clear();
    if (!sink_) {
        return;
    }
    for (int key : keys) {
        sink_->keyEvent(key, false);
    }
    for (int button : buttons) {
        sink_->mouseButtonEvent(button, false);
    }
    sink_->releaseAll();
}

bool StateManager::isKeyHeld(int keyCode) const {
    auto it = keys_.find(keyCode);
    return it != keys_.end() && !it->second.empty();
}

bool StateManager::isMouseButtonHeld(int mouseButton) const {
    auto it = mouseButtons_.find(mouseButton);
    return it != mouseButtons_.end() && !it->second.empty();
}

size_t StateManager::heldKeyCount() const {
    return keys_.size();
}

size_t StateManager::heldMouseButtonCount() const {
    return mouseButtons_.size();
}

std::vector<int> StateManager::heldKeys() const {
    std::vector<int> out;
    out.reserve(keys_.size());
    for (const auto& entry : keys_) {
        out.push_back(entry.first);
    }
    return out;
}

std::vector<int> StateManager::heldMouseButtons() const {
    std::vector<int> out;
    out.reserve(mouseButtons_.size());
    for (const auto& entry : mouseButtons_) {
        out.push_back(entry.first);
    }
    return out;
}

}  // namespace joybridge
