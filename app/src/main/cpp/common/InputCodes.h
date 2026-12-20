#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace joybridge {

// 手柄标准输入名称（与平台/厂商无关的统一输入模型）
// 按钮: A B X Y LB RB LT RT SELECT START MODE L3 R3 DPAD_UP DPAD_DOWN DPAD_LEFT DPAD_RIGHT C Z
// 摇杆轴: LEFT_STICK_X LEFT_STICK_Y RIGHT_STICK_X RIGHT_STICK_Y
// 扳机轴: LEFT_TRIGGER RIGHT_TRIGGER
// 十字键轴: HAT0_X HAT0_Y

// 将 Linux EV_KEY 代码映射为标准按钮名称，非手柄按钮返回空串。
std::string canonicalButtonName(int keyCode);

// 标准按钮名称 -> Linux 按键代码，未知返回 -1。
int buttonCodeFromCanonical(const std::string& name);

// 将 Linux EV_ABS 代码映射为标准轴名称，未知返回空串。
std::string canonicalAxisName(int absCode);

// 标准轴名称 -> Linux EV_ABS 代码，未知返回 -1。
int axisCodeFromCanonical(const std::string& name);

// 输出按键名称（不带 KEY_ 前缀，例如 "SPACE"、"A"、"LEFTCTRL"）-> Linux KEY_* 代码。
// 同时接受带 KEY_ 前缀的完整名称与少量常用别名。未知返回 -1。
int keyCodeFromName(const std::string& name);

// Linux KEY_* 代码 -> 不带 KEY_ 前缀的名称，未知返回空串。
std::string keyName(int keyCode);

// ---------------------- Android 原生系统按键 ----------------------
// 标准名称：ANDROID_BACK / ANDROID_MENU / ANDROID_HOME / ANDROID_VOLUME_UP / ANDROID_VOLUME_DOWN /
//          ANDROID_POWER / ANDROID_SEARCH / ANDROID_APP_SWITCH / ANDROID_VOICE_ASSIST / ANDROID_CAMERA /
//          ANDROID_MUTE / ANDROID_MEDIA_PLAY_PAUSE / ANDROID_MEDIA_NEXT / ANDROID_MEDIA_PREVIOUS /
//          ANDROID_SLEEP / ANDROID_WAKEUP
// 配置中同时接受 Android 风格别名（如 KEYCODE_BACK / KEYCODE_HOME / KEYCODE_VOLUME_UP 等）。

// Linux EV_KEY 代码 -> Android 标准名称，非 Android 原生按键返回空串。
std::string androidKeyNameFromLinux(int keyCode);

// Android 标准名称或 KEYCODE_* 别名 -> 规范化标准名称（如 KEYCODE_BACK -> ANDROID_BACK），未知返回空串。
std::string canonicalAndroidKeyName(const std::string& name);

// Android 标准名称或 KEYCODE_* 别名 -> Linux 按键代码，未知返回 -1。
int androidKeyCodeFromName(const std::string& name);

bool isAndroidNativeKeyCode(int keyCode);
bool isAndroidNativeKeyName(const std::string& name);

// 输出名称：Android 原生按键优先返回 ANDROID_* 标准名称，其余等同 keyName()。
std::string preferredKeyName(int keyCode);

// 全部 Android 原生按键标准名称列表。
const std::vector<std::string>& allAndroidKeyNames();

// 鼠标按钮名称（LEFT/RIGHT/MIDDLE/BACK/FORWARD）-> Linux BTN_* 代码。
int mouseButtonCodeFromName(const std::string& name);
std::string mouseButtonName(int buttonCode);

// 是否为手柄按钮（用于设备识别与输入过滤）。
bool isGamepadButtonCode(int keyCode);

}  // namespace joybridge
