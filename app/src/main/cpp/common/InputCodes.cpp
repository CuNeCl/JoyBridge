#include "InputCodes.h"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <unordered_map>

namespace joybridge {
namespace {

struct KeyNameEntry {
    int code;
    const char* name;
};

// 常用 Linux KEY_* 名称表（名称不含 KEY_ 前缀）。
const KeyNameEntry kKeyNames[] = {
    {KEY_ESC, "ESC"},
    {KEY_1, "1"},
    {KEY_2, "2"},
    {KEY_3, "3"},
    {KEY_4, "4"},
    {KEY_5, "5"},
    {KEY_6, "6"},
    {KEY_7, "7"},
    {KEY_8, "8"},
    {KEY_9, "9"},
    {KEY_0, "0"},
    {KEY_MINUS, "MINUS"},
    {KEY_EQUAL, "EQUAL"},
    {KEY_BACKSPACE, "BACKSPACE"},
    {KEY_TAB, "TAB"},
    {KEY_Q, "Q"},
    {KEY_W, "W"},
    {KEY_E, "E"},
    {KEY_R, "R"},
    {KEY_T, "T"},
    {KEY_Y, "Y"},
    {KEY_U, "U"},
    {KEY_I, "I"},
    {KEY_O, "O"},
    {KEY_P, "P"},
    {KEY_LEFTBRACE, "LEFTBRACE"},
    {KEY_RIGHTBRACE, "RIGHTBRACE"},
    {KEY_ENTER, "ENTER"},
    {KEY_LEFTCTRL, "LEFTCTRL"},
    {KEY_A, "A"},
    {KEY_S, "S"},
    {KEY_D, "D"},
    {KEY_F, "F"},
    {KEY_G, "G"},
    {KEY_H, "H"},
    {KEY_J, "J"},
    {KEY_K, "K"},
    {KEY_L, "L"},
    {KEY_SEMICOLON, "SEMICOLON"},
    {KEY_APOSTROPHE, "APOSTROPHE"},
    {KEY_GRAVE, "GRAVE"},
    {KEY_LEFTSHIFT, "LEFTSHIFT"},
    {KEY_BACKSLASH, "BACKSLASH"},
    {KEY_Z, "Z"},
    {KEY_X, "X"},
    {KEY_C, "C"},
    {KEY_V, "V"},
    {KEY_B, "B"},
    {KEY_N, "N"},
    {KEY_M, "M"},
    {KEY_COMMA, "COMMA"},
    {KEY_DOT, "DOT"},
    {KEY_SLASH, "SLASH"},
    {KEY_RIGHTSHIFT, "RIGHTSHIFT"},
    {KEY_KPASTERISK, "KPASTERISK"},
    {KEY_LEFTALT, "LEFTALT"},
    {KEY_SPACE, "SPACE"},
    {KEY_CAPSLOCK, "CAPSLOCK"},
    {KEY_F1, "F1"},
    {KEY_F2, "F2"},
    {KEY_F3, "F3"},
    {KEY_F4, "F4"},
    {KEY_F5, "F5"},
    {KEY_F6, "F6"},
    {KEY_F7, "F7"},
    {KEY_F8, "F8"},
    {KEY_F9, "F9"},
    {KEY_F10, "F10"},
    {KEY_NUMLOCK, "NUMLOCK"},
    {KEY_SCROLLLOCK, "SCROLLLOCK"},
    {KEY_KP7, "KP7"},
    {KEY_KP8, "KP8"},
    {KEY_KP9, "KP9"},
    {KEY_KPMINUS, "KPMINUS"},
    {KEY_KP4, "KP4"},
    {KEY_KP5, "KP5"},
    {KEY_KP6, "KP6"},
    {KEY_KPPLUS, "KPPLUS"},
    {KEY_KP1, "KP1"},
    {KEY_KP2, "KP2"},
    {KEY_KP3, "KP3"},
    {KEY_KP0, "KP0"},
    {KEY_KPDOT, "KPDOT"},
    {KEY_F11, "F11"},
    {KEY_F12, "F12"},
    {KEY_KPENTER, "KPENTER"},
    {KEY_RIGHTCTRL, "RIGHTCTRL"},
    {KEY_KPSLASH, "KPSLASH"},
    {KEY_SYSRQ, "SYSRQ"},
    {KEY_RIGHTALT, "RIGHTALT"},
    {KEY_HOME, "HOME"},
    {KEY_UP, "UP"},
    {KEY_PAGEUP, "PAGEUP"},
    {KEY_LEFT, "LEFT"},
    {KEY_RIGHT, "RIGHT"},
    {KEY_END, "END"},
    {KEY_DOWN, "DOWN"},
    {KEY_PAGEDOWN, "PAGEDOWN"},
    {KEY_INSERT, "INSERT"},
    {KEY_DELETE, "DELETE"},
    {KEY_MUTE, "MUTE"},
    {KEY_VOLUMEDOWN, "VOLUMEDOWN"},
    {KEY_VOLUMEUP, "VOLUMEUP"},
    {KEY_POWER, "POWER"},
    {KEY_PAUSE, "PAUSE"},
    {KEY_LEFTMETA, "LEFTMETA"},
    {KEY_RIGHTMETA, "RIGHTMETA"},
    {KEY_COMPOSE, "COMPOSE"},
    {KEY_PRINT, "PRINT"},
    {KEY_PLAYPAUSE, "PLAYPAUSE"},
    {KEY_NEXTSONG, "NEXTSONG"},
    {KEY_PREVIOUSSONG, "PREVIOUSSONG"},
    {KEY_BACK, "BACK"},
    {KEY_FORWARD, "FORWARD"},
    {KEY_HOMEPAGE, "HOMEPAGE"},
    {KEY_REFRESH, "REFRESH"},
    {KEY_MENU, "MENU"},
    {KEY_SEARCH, "SEARCH"},
    {KEY_CAMERA, "CAMERA"},
    {KEY_SLEEP, "SLEEP"},
    {KEY_WAKEUP, "WAKEUP"},
    {KEY_APPSELECT, "APPSELECT"},
    {KEY_VOICECOMMAND, "VOICECOMMAND"},
};

struct AndroidKeyEntry {
    const char* canonical;
    int linuxCode;
    const char* androidKeycode;
};

// Android Generic.kl 标准映射（KEYCODE_* -> Linux EV_KEY 代码）。
const AndroidKeyEntry kAndroidKeys[] = {
    {"ANDROID_BACK", KEY_BACK, "KEYCODE_BACK"},
    {"ANDROID_MENU", KEY_MENU, "KEYCODE_MENU"},
    {"ANDROID_HOME", KEY_HOMEPAGE, "KEYCODE_HOME"},
    {"ANDROID_VOLUME_UP", KEY_VOLUMEUP, "KEYCODE_VOLUME_UP"},
    {"ANDROID_VOLUME_DOWN", KEY_VOLUMEDOWN, "KEYCODE_VOLUME_DOWN"},
    {"ANDROID_POWER", KEY_POWER, "KEYCODE_POWER"},
    {"ANDROID_SEARCH", KEY_SEARCH, "KEYCODE_SEARCH"},
    {"ANDROID_APP_SWITCH", KEY_APPSELECT, "KEYCODE_APP_SWITCH"},
    {"ANDROID_VOICE_ASSIST", KEY_VOICECOMMAND, "KEYCODE_VOICE_ASSIST"},
    {"ANDROID_CAMERA", KEY_CAMERA, "KEYCODE_CAMERA"},
    {"ANDROID_MUTE", KEY_MUTE, "KEYCODE_MUTE"},
    {"ANDROID_MEDIA_PLAY_PAUSE", KEY_PLAYPAUSE, "KEYCODE_MEDIA_PLAY_PAUSE"},
    {"ANDROID_MEDIA_NEXT", KEY_NEXTSONG, "KEYCODE_MEDIA_NEXT"},
    {"ANDROID_MEDIA_PREVIOUS", KEY_PREVIOUSSONG, "KEYCODE_MEDIA_PREVIOUS"},
    {"ANDROID_SLEEP", KEY_SLEEP, "KEYCODE_SLEEP"},
    {"ANDROID_WAKEUP", KEY_WAKEUP, "KEYCODE_WAKEUP"},
};

struct ButtonNameEntry {
    int code;
    const char* name;
};

const ButtonNameEntry kButtonNames[] = {
    {BTN_SOUTH, "A"},
    {BTN_EAST, "B"},
    {BTN_NORTH, "X"},
    {BTN_WEST, "Y"},
    {BTN_TL, "LB"},
    {BTN_TR, "RB"},
    {BTN_TL2, "LT"},
    {BTN_TR2, "RT"},
    {BTN_SELECT, "SELECT"},
    {BTN_START, "START"},
    {BTN_MODE, "MODE"},
    {BTN_THUMBL, "L3"},
    {BTN_THUMBR, "R3"},
    {BTN_DPAD_UP, "DPAD_UP"},
    {BTN_DPAD_DOWN, "DPAD_DOWN"},
    {BTN_DPAD_LEFT, "DPAD_LEFT"},
    {BTN_DPAD_RIGHT, "DPAD_RIGHT"},
    {BTN_C, "C"},
    {BTN_Z, "Z"},
};

struct AxisNameEntry {
    int code;
    const char* name;
};

const AxisNameEntry kAxisNames[] = {
    {ABS_X, "LEFT_STICK_X"},
    {ABS_Y, "LEFT_STICK_Y"},
    {ABS_RX, "RIGHT_STICK_X"},
    {ABS_RY, "RIGHT_STICK_Y"},
    {ABS_Z, "LEFT_TRIGGER"},
    {ABS_RZ, "RIGHT_TRIGGER"},
    {ABS_GAS, "RIGHT_TRIGGER"},
    {ABS_BRAKE, "LEFT_TRIGGER"},
    {ABS_HAT0X, "HAT0_X"},
    {ABS_HAT0Y, "HAT0_Y"},
};

std::string upperCopy(const std::string& input) {
    std::string out = input;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

}  // namespace

std::string canonicalButtonName(int keyCode) {
    for (const auto& entry : kButtonNames) {
        if (entry.code == keyCode) {
            return entry.name;
        }
    }
    return {};
}

int buttonCodeFromCanonical(const std::string& name) {
    const std::string upper = upperCopy(name);
    for (const auto& entry : kButtonNames) {
        if (upper == entry.name) {
            return entry.code;
        }
    }
    return -1;
}

std::string canonicalAxisName(int absCode) {
    for (const auto& entry : kAxisNames) {
        if (entry.code == absCode) {
            return entry.name;
        }
    }
    return {};
}

int axisCodeFromCanonical(const std::string& name) {
    const std::string upper = upperCopy(name);
    for (const auto& entry : kAxisNames) {
        if (upper == entry.name) {
            return entry.code;
        }
    }
    return -1;
}

int keyCodeFromName(const std::string& name) {
    if (name.empty()) {
        return -1;
    }
    std::string upper = upperCopy(name);
    // Android 原生按键标准名称或 KEYCODE_* 别名优先解析
    if (upper.rfind("ANDROID_", 0) == 0 || upper.rfind("KEYCODE_", 0) == 0) {
        const int androidCode = androidKeyCodeFromName(upper);
        if (androidCode >= 0) {
            return androidCode;
        }
    }
    const bool hadKeyPrefix = upper.rfind("KEY_", 0) == 0;
    if (hadKeyPrefix) {
        upper = upper.substr(4);
    }
    // 常用别名（仅对不带 KEY_ 前缀的名称生效，避免 KEY_MENU 被旧别名 MENU->COMPOSE 覆盖）
    if (!hadKeyPrefix) {
        static const std::unordered_map<std::string, std::string> kAliases = {
            {"RETURN", "ENTER"}, {"ESCAPE", "ESC"}, {"CTRL", "LEFTCTRL"}, {"SHIFT", "LEFTSHIFT"},
            {"ALT", "LEFTALT"}, {"META", "LEFTMETA"}, {"WIN", "LEFTMETA"}, {"DEL", "DELETE"},
            {"PGUP", "PAGEUP"}, {"PGDN", "PAGEDOWN"}, {"INS", "INSERT"}, {"SPACEBAR", "SPACE"},
            {"MENU", "COMPOSE"}, {"PRTSC", "SYSRQ"},
        };
        auto alias = kAliases.find(upper);
        if (alias != kAliases.end()) {
            upper = alias->second;
        }
    }
    for (const auto& entry : kKeyNames) {
        if (upper == entry.name) {
            return entry.code;
        }
    }
    // 支持纯数字键盘码（如 "KEY_30"）？不接受，避免配置歧义。
    return -1;
}

std::string androidKeyNameFromLinux(int keyCode) {
    for (const auto& entry : kAndroidKeys) {
        if (entry.linuxCode == keyCode) {
            return entry.canonical;
        }
    }
    return {};
}

std::string canonicalAndroidKeyName(const std::string& name) {
    const std::string upper = upperCopy(name);
    if (upper.empty()) {
        return {};
    }
    for (const auto& entry : kAndroidKeys) {
        if (upper == entry.canonical || upper == entry.androidKeycode) {
            return entry.canonical;
        }
    }
    // 兼容少量别名
    static const std::unordered_map<std::string, std::string> kAliases = {
        {"KEYCODE_ASSIST", "ANDROID_VOICE_ASSIST"},
        {"ANDROID_ASSIST", "ANDROID_VOICE_ASSIST"},
        {"ANDROID_HOMEPAGE", "ANDROID_HOME"},
        {"ANDROID_VOLUMEUP", "ANDROID_VOLUME_UP"},
        {"ANDROID_VOLUMEDOWN", "ANDROID_VOLUME_DOWN"},
        {"KEYCODE_MEDIA_PLAYPAUSE", "ANDROID_MEDIA_PLAY_PAUSE"},
        {"KEYCODE_VOLUMEUP", "ANDROID_VOLUME_UP"},
        {"KEYCODE_VOLUMEDOWN", "ANDROID_VOLUME_DOWN"},
    };
    auto alias = kAliases.find(upper);
    if (alias != kAliases.end()) {
        return alias->second;
    }
    return {};
}

int androidKeyCodeFromName(const std::string& name) {
    const std::string canonical = canonicalAndroidKeyName(name);
    if (canonical.empty()) {
        return -1;
    }
    for (const auto& entry : kAndroidKeys) {
        if (canonical == entry.canonical) {
            return entry.linuxCode;
        }
    }
    return -1;
}

bool isAndroidNativeKeyCode(int keyCode) {
    return !androidKeyNameFromLinux(keyCode).empty();
}

bool isAndroidNativeKeyName(const std::string& name) {
    return !canonicalAndroidKeyName(name).empty();
}

std::string preferredKeyName(int keyCode) {
    const std::string androidName = androidKeyNameFromLinux(keyCode);
    if (!androidName.empty()) {
        return androidName;
    }
    return keyName(keyCode);
}

const std::vector<std::string>& allAndroidKeyNames() {
    static const std::vector<std::string> names = []() {
        std::vector<std::string> list;
        for (const auto& entry : kAndroidKeys) {
            list.emplace_back(entry.canonical);
        }
        return list;
    }();
    return names;
}

std::string keyName(int keyCode) {
    for (const auto& entry : kKeyNames) {
        if (entry.code == keyCode) {
            return entry.name;
        }
    }
    return {};
}

int mouseButtonCodeFromName(const std::string& name) {
    const std::string upper = upperCopy(name);
    if (upper == "LEFT") return BTN_LEFT;
    if (upper == "RIGHT") return BTN_RIGHT;
    if (upper == "MIDDLE") return BTN_MIDDLE;
    if (upper == "BACK") return BTN_BACK;
    if (upper == "FORWARD") return BTN_FORWARD;
    if (upper == "SIDE") return BTN_SIDE;
    if (upper == "EXTRA") return BTN_EXTRA;
    return -1;
}

std::string mouseButtonName(int buttonCode) {
    switch (buttonCode) {
        case BTN_LEFT: return "LEFT";
        case BTN_RIGHT: return "RIGHT";
        case BTN_MIDDLE: return "MIDDLE";
        case BTN_BACK: return "BACK";
        case BTN_FORWARD: return "FORWARD";
        case BTN_SIDE: return "SIDE";
        case BTN_EXTRA: return "EXTRA";
        default: return {};
    }
}

bool isGamepadButtonCode(int keyCode) {
    return !canonicalButtonName(keyCode).empty();
}

}  // namespace joybridge
