#pragma once

#include <string>
#include <vector>

#include "output/OutputSink.h"

namespace jbtest {

struct OutputEvent {
    std::string kind;  // key | mouse_button | mouse_move | mouse_scroll | release_all
    int code = 0;
    bool down = false;
    int dx = 0;
    int dy = 0;
};

class MockOutputSink : public joybridge::OutputSink {
public:
    std::vector<OutputEvent> events;
    int releaseAllCount = 0;

    bool keyEvent(int keyCode, bool down) override {
        events.push_back({"key", keyCode, down, 0, 0});
        return true;
    }
    bool mouseButtonEvent(int mouseButton, bool down) override {
        events.push_back({"mouse_button", mouseButton, down, 0, 0});
        return true;
    }
    bool mouseMove(int dx, int dy) override {
        events.push_back({"mouse_move", 0, false, dx, dy});
        return true;
    }
    bool mouseScroll(int vertical, int horizontal) override {
        events.push_back({"mouse_scroll", vertical, false, horizontal, 0});
        return true;
    }
    void releaseAll() override {
        ++releaseAllCount;
        events.push_back({"release_all", 0, false, 0, 0});
    }

    int countEvents(const std::string& kind, int code, bool down) const {
        int count = 0;
        for (const auto& e : events) {
            if (e.kind == kind && e.code == code && e.down == down) ++count;
        }
        return count;
    }

    bool isKeyDown(int code) const {
        bool state = false;
        for (const auto& e : events) {
            if (e.kind == "key" && e.code == code) state = e.down;
        }
        return state;
    }

    bool isMouseButtonDown(int code) const {
        bool state = false;
        for (const auto& e : events) {
            if (e.kind == "mouse_button" && e.code == code) state = e.down;
        }
        return state;
    }

    int totalMouseDx() const {
        int total = 0;
        for (const auto& e : events) {
            if (e.kind == "mouse_move") total += e.dx;
        }
        return total;
    }

    int totalMouseDy() const {
        int total = 0;
        for (const auto& e : events) {
            if (e.kind == "mouse_move") total += e.dy;
        }
        return total;
    }

    int totalScrollVertical() const {
        int total = 0;
        for (const auto& e : events) {
            if (e.kind == "mouse_scroll") total += e.code;
        }
        return total;
    }

    void clear() { events.clear(); }
};

}  // namespace jbtest
