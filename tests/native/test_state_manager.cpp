#include <linux/input-event-codes.h>

#include "MockOutputSink.h"
#include "TestHarness.h"
#include "engine/StateManager.h"

using namespace joybridge;

TEST_CASE(state_manager_reference_counting) {
    jbtest::MockOutputSink sink;
    StateManager state(&sink);

    state.acquireKey(KEY_SPACE, "rule_a");
    CHECK_EQ(sink.countEvents("key", KEY_SPACE, true), 1);
    CHECK_TRUE(state.isKeyHeld(KEY_SPACE));

    // 第二个来源按下：输出仍保持按下，不重复发送按下事件
    state.acquireKey(KEY_SPACE, "rule_b");
    CHECK_EQ(sink.countEvents("key", KEY_SPACE, true), 1);
    CHECK_EQ(state.heldKeyCount(), static_cast<size_t>(1));

    // 同一来源重复按下是幂等的
    state.acquireKey(KEY_SPACE, "rule_b");
    CHECK_EQ(state.heldKeyCount(), static_cast<size_t>(1));

    // 第一个来源释放：Space 必须保持按下
    state.releaseKey(KEY_SPACE, "rule_a");
    CHECK_EQ(sink.countEvents("key", KEY_SPACE, false), 0);
    CHECK_TRUE(state.isKeyHeld(KEY_SPACE));

    // 最后一个来源释放：发送释放事件
    state.releaseKey(KEY_SPACE, "rule_b");
    CHECK_EQ(sink.countEvents("key", KEY_SPACE, false), 1);
    CHECK_FALSE(state.isKeyHeld(KEY_SPACE));
    CHECK_EQ(state.heldKeyCount(), static_cast<size_t>(0));

    // 释放不存在的持有者不会误发事件
    state.releaseKey(KEY_SPACE, "rule_c");
    CHECK_EQ(sink.countEvents("key", KEY_SPACE, false), 1);
}

TEST_CASE(state_manager_mouse_buttons) {
    jbtest::MockOutputSink sink;
    StateManager state(&sink);
    state.acquireMouseButton(BTN_LEFT, "a");
    state.acquireMouseButton(BTN_LEFT, "b");
    CHECK_EQ(sink.countEvents("mouse_button", BTN_LEFT, true), 1);
    state.releaseMouseButton(BTN_LEFT, "a");
    CHECK_EQ(sink.countEvents("mouse_button", BTN_LEFT, false), 0);
    state.releaseMouseButton(BTN_LEFT, "b");
    CHECK_EQ(sink.countEvents("mouse_button", BTN_LEFT, false), 1);
    CHECK_FALSE(state.isMouseButtonHeld(BTN_LEFT));
}

TEST_CASE(state_manager_release_all) {
    jbtest::MockOutputSink sink;
    StateManager state(&sink);
    state.acquireKey(KEY_SPACE, "a");
    state.acquireKey(KEY_LEFTCTRL, "b");
    state.acquireKey(KEY_C, "b");
    state.acquireMouseButton(BTN_RIGHT, "c");
    CHECK_EQ(state.heldKeyCount(), static_cast<size_t>(3));
    CHECK_EQ(state.heldMouseButtonCount(), static_cast<size_t>(1));

    state.releaseAll();
    CHECK_EQ(state.heldKeyCount(), static_cast<size_t>(0));
    CHECK_EQ(state.heldMouseButtonCount(), static_cast<size_t>(0));
    CHECK_EQ(sink.countEvents("key", KEY_SPACE, false), 1);
    CHECK_EQ(sink.countEvents("key", KEY_LEFTCTRL, false), 1);
    CHECK_EQ(sink.countEvents("key", KEY_C, false), 1);
    CHECK_EQ(sink.countEvents("mouse_button", BTN_RIGHT, false), 1);
    CHECK_EQ(sink.releaseAllCount, 1);

    // 再次 releaseAll 不产生额外事件
    const size_t before = sink.events.size();
    state.releaseAll();
    CHECK_EQ(sink.events.size(), before);
}

int main() {
    return jbtest::runAll();
}
