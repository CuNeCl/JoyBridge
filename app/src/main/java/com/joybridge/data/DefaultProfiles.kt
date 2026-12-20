package com.joybridge.data

import com.joybridge.data.serializer.ProfileJson
import com.joybridge.domain.model.ProfileDto

/** 内置示例配置（首次启动写入数据库，可自由编辑/删除/恢复默认）。 */
object DefaultProfiles {
    val DESKTOP_CONTROL_JSON = """
{
  "schemaVersion": 1,
  "profileId": "desktop_control",
  "name": "桌面控制",
  "description": "使用手柄控制 Android 桌面：左摇杆移动鼠标、A/B 点击、右摇杆滚轮、十字键方向键",
  "enabled": true,
  "deviceMatcher": { "bus": "any", "vendorId": null, "productId": null, "nameContains": null },
  "settings": {
    "deadzone": 0.15, "squareDeadzone": false, "sensitivity": 1.0, "acceleration": 1.2, "curveGamma": 2.0,
    "outputRate": 120, "triggerThreshold": 0.5, "triggerReleaseThreshold": 0.35,
    "mouseSpeed": 1200.0, "scrollSpeed": 8.0, "wasdEnterThreshold": 0.5, "wasdExitThreshold": 0.35, "triggerMode": "auto"
  },
  "mappings": [
    { "id": "left_stick_mouse", "source": { "type": "stick", "code": "LEFT_STICK" }, "mode": "analog", "action": { "type": "mouse_move", "sensitivity": 1.5 } },
    { "id": "right_stick_scroll", "source": { "type": "stick", "code": "RIGHT_STICK" }, "mode": "analog", "action": { "type": "mouse_scroll", "amount": 1.0 } },
    { "id": "a_mouse_left", "source": { "type": "button", "code": "A" }, "mode": "hold", "action": { "type": "mouse_button", "code": "LEFT" } },
    { "id": "b_mouse_right", "source": { "type": "button", "code": "B" }, "mode": "hold", "action": { "type": "mouse_button", "code": "RIGHT" } },
    { "id": "x_enter", "source": { "type": "button", "code": "X" }, "mode": "hold", "action": { "type": "key", "code": "ENTER" } },
    { "id": "y_esc", "source": { "type": "button", "code": "Y" }, "mode": "hold", "action": { "type": "key", "code": "ESC" } },
    { "id": "lb_ctrl", "source": { "type": "button", "code": "LB" }, "mode": "hold", "action": { "type": "key", "code": "LEFTCTRL" } },
    { "id": "rb_alt", "source": { "type": "button", "code": "RB" }, "mode": "hold", "action": { "type": "key", "code": "LEFTALT" } },
    { "id": "lb_a_copy", "source": { "type": "button", "code": "A" }, "require": ["LB"], "mode": "hold", "action": { "type": "key_combination", "codes": ["LEFTCTRL", "C"] } },
    { "id": "dpad_arrows", "source": { "type": "hat", "code": "DPAD" }, "mode": "hold", "action": { "type": "arrow_keys" } },
    { "id": "start_enter", "source": { "type": "button", "code": "START" }, "mode": "hold", "action": { "type": "key", "code": "ENTER" } },
    { "id": "select_esc", "source": { "type": "button", "code": "SELECT" }, "mode": "hold", "action": { "type": "key", "code": "ESC" } }
  ]
}
""".trimIndent()

    val FPS_WASD_JSON = """
{
  "schemaVersion": 1,
  "profileId": "fps_wasd",
  "name": "游戏 WASD",
  "description": "左摇杆映射 WASD，右摇杆映射鼠标，LT/RT 映射鼠标左右键",
  "enabled": true,
  "deviceMatcher": { "bus": "any", "vendorId": null, "productId": null, "nameContains": null },
  "settings": {
    "deadzone": 0.15, "squareDeadzone": false, "sensitivity": 1.0, "acceleration": 1.2, "curveGamma": 2.0,
    "outputRate": 120, "triggerThreshold": 0.5, "triggerReleaseThreshold": 0.35,
    "mouseSpeed": 1400.0, "scrollSpeed": 8.0, "wasdEnterThreshold": 0.5, "wasdExitThreshold": 0.35, "triggerMode": "auto"
  },
  "mappings": [
    { "id": "left_stick_wasd", "source": { "type": "stick", "code": "LEFT_STICK" }, "mode": "analog", "action": { "type": "wasd" } },
    { "id": "right_stick_mouse", "source": { "type": "stick", "code": "RIGHT_STICK" }, "mode": "analog", "action": { "type": "mouse_move", "sensitivity": 1.0 } },
    { "id": "a_jump", "source": { "type": "button", "code": "A" }, "mode": "hold", "action": { "type": "key", "code": "SPACE" } },
    { "id": "b_mouse_right", "source": { "type": "button", "code": "B" }, "mode": "hold", "action": { "type": "mouse_button", "code": "RIGHT" } },
    { "id": "x_reload", "source": { "type": "button", "code": "X" }, "mode": "hold", "action": { "type": "key", "code": "R" } },
    { "id": "y_use", "source": { "type": "button", "code": "Y" }, "mode": "hold", "action": { "type": "key", "code": "E" } },
    { "id": "lt_mouse_left", "source": { "type": "trigger", "code": "LT" }, "mode": "hold", "action": { "type": "mouse_button", "code": "LEFT" } },
    { "id": "rt_mouse_middle", "source": { "type": "trigger", "code": "RT" }, "mode": "hold", "action": { "type": "mouse_button", "code": "MIDDLE" } },
    { "id": "lb_shift", "source": { "type": "button", "code": "LB" }, "mode": "hold", "action": { "type": "key", "code": "LEFTSHIFT" } },
    { "id": "rb_ctrl", "source": { "type": "button", "code": "RB" }, "mode": "hold", "action": { "type": "key", "code": "LEFTCTRL" } },
    { "id": "dpad_arrows", "source": { "type": "hat", "code": "DPAD" }, "mode": "hold", "action": { "type": "arrow_keys" } },
    { "id": "start_enter", "source": { "type": "button", "code": "START" }, "mode": "hold", "action": { "type": "key", "code": "ENTER" } },
    { "id": "select_esc", "source": { "type": "button", "code": "SELECT" }, "mode": "hold", "action": { "type": "key", "code": "ESC" } }
  ]
}
""".trimIndent()

    fun defaultProfiles(): List<Pair<ProfileDto, Boolean>> {
        val desktop = ProfileJson.decode(DESKTOP_CONTROL_JSON).getOrThrow()
        val fps = ProfileJson.decode(FPS_WASD_JSON).getOrThrow()
        return listOf(desktop to true, fps to false)
    }
}
