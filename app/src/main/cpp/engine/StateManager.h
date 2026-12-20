#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "output/OutputSink.h"

namespace joybridge {

// 统一输出状态管理：同一输出键/鼠标按键可被多个输入来源持有，使用引用计数聚合。
// 只有最后一个持有者释放时才向上层发送释放事件，避免多输入源互相覆盖导致按键卡住。
class StateManager {
public:
    explicit StateManager(OutputSink* sink = nullptr);

    void setSink(OutputSink* sink) { sink_ = sink; }

    void acquireKey(int keyCode, const std::string& owner);
    void releaseKey(int keyCode, const std::string& owner);

    void acquireMouseButton(int mouseButton, const std::string& owner);
    void releaseMouseButton(int mouseButton, const std::string& owner);

    // 释放全部输出（设备断开/停止映射/配置切换/异常恢复时调用）。
    void releaseAll();

    bool isKeyHeld(int keyCode) const;
    bool isMouseButtonHeld(int mouseButton) const;
    size_t heldKeyCount() const;
    size_t heldMouseButtonCount() const;
    std::vector<int> heldKeys() const;
    std::vector<int> heldMouseButtons() const;

private:
    OutputSink* sink_ = nullptr;
    std::map<int, std::set<std::string>> keys_;          // keyCode -> owners
    std::map<int, std::set<std::string>> mouseButtons_;  // BTN_* -> owners
};

}  // namespace joybridge
