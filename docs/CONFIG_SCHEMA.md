# 配置文件 Schema

配置文件为 JSON，`schemaVersion` 当前为 `1`。Native（`ConfigLoader`）与 Android（`ProfileJson` + `ProfileValidator`）使用一致的字段与校验规则；未知字段会被视为解析错误（防止拼写错误被静默忽略）。

## 1. 完整示例

```json
{
  "schemaVersion": 1,
  "profileId": "desktop_control",
  "name": "桌面控制",
  "description": "使用手柄控制 Android 桌面",
  "enabled": true,
  "deviceMatcher": {
    "bus": "any",
    "vendorId": null,
    "productId": null,
    "nameContains": null
  },
  "settings": {
    "deadzone": 0.15,
    "squareDeadzone": false,
    "sensitivity": 1.0,
    "acceleration": 1.2,
    "curveGamma": 2.0,
    "outputRate": 120,
    "triggerThreshold": 0.5,
    "triggerReleaseThreshold": 0.35,
    "mouseSpeed": 1200.0,
    "scrollSpeed": 8.0,
    "wasdEnterThreshold": 0.5,
    "wasdExitThreshold": 0.35,
    "triggerMode": "auto"
  },
  "mappings": [
    {
      "id": "a_to_space",
      "source": { "type": "button", "code": "A" },
      "mode": "hold",
      "action": { "type": "key", "code": "SPACE" }
    },
    {
      "id": "lb_a_copy",
      "source": { "type": "button", "code": "A" },
      "require": ["LB"],
      "mode": "hold",
      "action": { "type": "key_combination", "codes": ["LEFTCTRL", "C"] }
    },
    {
      "id": "b_to_right",
      "source": { "type": "button", "code": "B" },
      "mode": "hold",
      "action": { "type": "mouse_button", "code": "RIGHT" }
    },
    {
      "id": "left_stick_mouse",
      "source": { "type": "stick", "code": "LEFT_STICK" },
      "mode": "analog",
      "action": { "type": "mouse_move", "sensitivity": 1.5, "invertX": false, "invertY": false }
    }
  ]
}
```

## 2. 字段说明与范围

### 顶层
| 字段 | 必填 | 约束 |
| --- | --- | --- |
| schemaVersion | 是 | 整数，必须为 1 |
| profileId | 是 | 1–64 字符，仅 `[A-Za-z0-9_.-]` |
| name | 是 | 非空 |
| description | 否 | 字符串，默认 "" |
| enabled | 否 | 布尔，默认 true |
| deviceMatcher | 否 | 见下 |
| settings | 否 | 见下 |
| mappings | 是 | 数组，可为空 |

### deviceMatcher
| 字段 | 约束 |
| --- | --- |
| bus | `any` / `usb` / `bluetooth` / `virtual`，默认 any |
| vendorId | 整数或 null（null 不限制） |
| productId | 整数或 null |
| nameContains | 字符串或 null（设备名包含匹配） |

启动映射时优先使用已选手柄；若不匹配配置的 matcher 则尝试其他匹配的手柄，仍无匹配则返回 `CONFIG_INVALID`。

### settings
| 字段 | 默认 | 范围 | 说明 |
| --- | --- | --- | --- |
| deadzone | 0.15 | 0.0–0.9 | 径向死区（方形死区时为逐轴） |
| squareDeadzone | false | bool | true 使用方形死区 |
| sensitivity | 1.0 | 0.05–10.0 | 全局灵敏度（与规则灵敏度相乘） |
| acceleration | 1.2 | 0.1–5.0 | 速度曲线指数 |
| curveGamma | 2.0 | 0.1–5.0 | 死区后幅度响应曲线指数 |
| outputRate | 120 | 20–500 | 鼠标/WASD tick 频率（Hz） |
| triggerThreshold | 0.5 | 0.05–0.95 | 扳机按下阈值 |
| triggerReleaseThreshold | 0.35 | 0.0–0.9 | 必须 < triggerThreshold |
| mouseSpeed | 1200 | 10–20000 | 满偏转像素/秒 |
| scrollSpeed | 8 | 0.1–100 | 满偏转滚轮格/秒 |
| wasdEnterThreshold | 0.5 | 0.05–0.95 | WASD 进入阈值 |
| wasdExitThreshold | 0.35 | 0.0–0.9 | 必须 < wasdEnterThreshold |
| triggerMode | "auto" | auto / combined | combined 时 ABS_Z 拆分为 LT/RT |

### mappings[]（rule）
| 字段 | 必填 | 约束 |
| --- | --- | --- |
| id | 是 | 唯一，非空 |
| source.type | 是 | button / android_key / stick / hat / trigger / axis |
| source.code | 是 | 见来源表（android_key 接受 ANDROID_* 或 KEYCODE_* 别名，规范化为 ANDROID_*） |
| require | 否 | 按钮名称数组（仅 button 来源有意义）；不能等于来源按钮 |
| mode | 否 | hold / toggle / tap / double_tap / long_press / short_press / repeat / analog / threshold，默认 hold |
| action.type | 是 | key / key_combination / mouse_button / mouse_move / mouse_scroll / wasd / arrow_keys |
| action.code | 视类型 | key：键名；mouse_button：LEFT/RIGHT/MIDDLE/BACK/FORWARD |
| action.codes | 视类型 | key_combination：1–8 个键名 |
| action.sensitivity | 否 | mouse_move：0.05–10，默认 1 |
| action.amount | 否 | mouse_scroll：0.1–100，默认 1 |
| action.invertX/invertY | 否 | bool |
| action.threshold / releaseThreshold | 否 | trigger 来源覆盖阈值，release < threshold 且 threshold > 全局 triggerReleaseThreshold |
| repeatIntervalMs | 否 | repeat 模式：10–2000，默认 50 |
| longPressMs | 否 | long_press 模式：100–5000，默认 500 |
| tapDurationMs | 否 | tap / double_tap：10–500，默认 40 |

#### 来源 code 取值
- button：`A B X Y LB RB LT RT SELECT START MODE L3 R3 DPAD_UP DPAD_DOWN DPAD_LEFT DPAD_RIGHT C Z`（也可使用 `ANDROID_*` 作为 button 来源）
- android_key：`ANDROID_BACK` / `ANDROID_MENU` / `ANDROID_HOME` / `ANDROID_VOLUME_UP` / `ANDROID_VOLUME_DOWN` / `ANDROID_POWER` / `ANDROID_SEARCH` / `ANDROID_APP_SWITCH` / `ANDROID_VOICE_ASSIST` / `ANDROID_CAMERA` / `ANDROID_MUTE` / `ANDROID_MEDIA_PLAY_PAUSE` / `ANDROID_MEDIA_NEXT` / `ANDROID_MEDIA_PREVIOUS` / `ANDROID_SLEEP` / `ANDROID_WAKEUP`（也接受 `KEYCODE_*` 别名）；未为该按键配置映射时自动透传保持原生行为
- stick：`LEFT_STICK` / `RIGHT_STICK`
- hat：`DPAD` / `HAT0`（四方向整体，用于 arrow_keys/wasd）或 `DPAD_*`（等同于按钮）
- trigger：`LT` / `RT` / `LEFT_TRIGGER` / `RIGHT_TRIGGER`
- axis：`LEFT_STICK_X` / `LEFT_STICK_Y` / `RIGHT_STICK_X` / `RIGHT_STICK_Y` / `LEFT_TRIGGER` / `RIGHT_TRIGGER`

#### 模式（mode）说明
- `hold`：按住保持（Android 原生按键长按由按住时长原生识别）
- `toggle`：按一次开启、再按一次关闭
- `tap`：按下立即触发一次短按脉冲（tapDurationMs 默认 40）
- `short_press`：松开时触发短按脉冲；若同一来源的长按规则本次已触发则抑制短按
- `long_press`：按住超过 longPressMs 后触发，松开释放（与 short_press 搭配区分同一按键短按/长按）
- `double_tap` / `repeat` / `analog` / `threshold`：同前

#### Android 原生按键（action.code / action.codes 与 android_key 来源通用）
| 标准名（ANDROID_*） | Android 别名 | Linux 键码 | 说明 |
| --- | --- | --- | --- |
| ANDROID_BACK | KEYCODE_BACK | KEY_BACK(158) | 返回键；短按返回，长按由系统/应用处理 |
| ANDROID_MENU | KEYCODE_MENU | KEY_MENU(139) | 菜单键 |
| ANDROID_HOME | KEYCODE_HOME | KEY_HOMEPAGE(172) | 主页键；短按回桌面，长按唤起助手（视系统） |
| ANDROID_VOLUME_UP | KEYCODE_VOLUME_UP | KEY_VOLUMEUP(115) | 音量 +；短按一档，长按连续调节 |
| ANDROID_VOLUME_DOWN | KEYCODE_VOLUME_DOWN | KEY_VOLUMEDOWN(114) | 音量 -；短按一档，长按连续调节 |
| ANDROID_POWER | KEYCODE_POWER | KEY_POWER(116) | 电源键；短按锁屏/亮屏，长按电源菜单 |
| ANDROID_SEARCH | KEYCODE_SEARCH | KEY_SEARCH(217) | 搜索键 |
| ANDROID_APP_SWITCH | KEYCODE_APP_SWITCH | KEY_APPSELECT(580) | 最近任务 |
| ANDROID_VOICE_ASSIST | KEYCODE_VOICE_ASSIST / KEYCODE_ASSIST | KEY_VOICECOMMAND(582) | 语音助手 |
| ANDROID_CAMERA | KEYCODE_CAMERA | KEY_CAMERA(212) | 相机键 |
| ANDROID_MUTE | KEYCODE_MUTE | KEY_MUTE(113) | 静音键 |
| ANDROID_MEDIA_PLAY_PAUSE / _NEXT / _PREVIOUS | KEYCODE_MEDIA_* | KEY_PLAYPAUSE(164) / KEY_NEXTSONG(163) / KEY_PREVIOUSSONG(165) | 媒体控制 |
| ANDROID_SLEEP / ANDROID_WAKEUP | KEYCODE_SLEEP / KEYCODE_WAKEUP | KEY_SLEEP(142) / KEY_WAKEUP(143) | 休眠/唤醒 |

#### 键名（action.code / action.codes）
不带 `KEY_` 前缀，例如：`ESC ENTER SPACE TAB BACKSPACE DELETE HOME END PAGEUP PAGEDOWN INSERT UP DOWN LEFT RIGHT LEFTCTRL RIGHTCTRL LEFTSHIFT RIGHTSHIFT LEFTALT RIGHTALT LEFTMETA RIGHTMETA CAPSLOCK A–Z 0–9 MINUS EQUAL LEFTBRACE RIGHTBRACE BACKSLASH SEMICOLON APOSTROPHE GRAVE COMMA DOT SLASH F1–F12 VOLUMEUP VOLUMEDOWN MUTE PLAYPAUSE NEXTSONG PREVIOUSSONG POWER BACK FORWARD HOMEPAGE REFRESH SYSRQ PAUSE MENU` 以及全部 `ANDROID_*` / `KEYCODE_*` 安卓系统键名（完整列表见 `common/InputCodes.cpp` 与 Android `KeyCatalog`）。常用别名：`RETURN/ESCAPE/CTRL/SHIFT/ALT/META/WIN/DEL/PGUP/PGDN/INS/SPACEBAR/PRTSC`。注意旧键名 `MENU` 仍解析为 `KEY_COMPOSE`（兼容既有配置），Android 菜单键请使用 `ANDROID_MENU` / `KEYCODE_MENU` / `KEY_MENU`；旧 `HOME` 为 `KEY_HOME(102)`（行首），Android 主页键请使用 `ANDROID_HOME` / `KEYCODE_HOME` / `HOMEPAGE`。

## 3. 模式与来源/动作兼容性

- `analog` 仅用于 stick / trigger / axis 来源；动作只能是 `mouse_move` / `mouse_scroll` / `wasd` / `arrow_keys`。
- `mouse_move` 必须 analog，来源为 stick 或 axis。
- `wasd` 必须 analog + stick 来源。
- `arrow_keys` 来源为 stick（analog）或 hat（hold/analog）。
- 其他动作（key / key_combination / mouse_button）不能与 analog 组合。
- 同一来源、同一模式、同一 require、同一动作签名的重复规则视为冲突。

## 4. 校验与升级

- 导入/加载失败不会覆盖当前有效配置：Native 先编译校验后替换；Android 导入先完整校验再写库，重复 profileId 自动追加 `_2` 后缀。
- `schemaVersion` 不匹配返回「不支持的配置版本」。未来版本升级可在 `ConfigLoader` 与 `ProfileValidator` 中增加迁移函数。
- 内置示例见 `configs/default/desktop_control.json` 与 `configs/default/fps_wasd.json`（Android 内置副本位于 `DefaultProfiles.kt`，两者内容一致）。
