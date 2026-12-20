package com.joybridge.service

import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update

data class NativeInputProbeState(
    val keyEvents: Int = 0,
    val motionEvents: Int = 0,
    val lastEvent: String = "",
    val systemKeyEvents: Int = 0,
    val lastSystemKeyEvent: String = "",
    val lastTimestampMs: Long = 0,
)

/**
 * Android 应用层输入探针：
 * 1. 记录 Activity 实际收到的 SOURCE_GAMEPAD / SOURCE_JOYSTICK 原始手柄事件（独占生效时应保持为 0）；
 * 2. 记录由 JoyBridge 虚拟键盘送达 Android 应用层的系统按键事件（如 KEYCODE_BACK/MENU/SEARCH 等），
 *    用于验证安卓原生按键映射已被 Android 正确识别与分发。
 */
object NativeInputProbe {
    private const val VIRTUAL_KEYBOARD_NAME = "JoyBridge Virtual Keyboard"

    private val _state = MutableStateFlow(NativeInputProbeState())
    val state: StateFlow<NativeInputProbeState> = _state

    private fun isGamepadSource(source: Int): Boolean {
        return (source and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
            (source and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
    }

    fun onKeyEvent(event: KeyEvent) {
        val now = System.currentTimeMillis()
        if (isGamepadSource(event.source)) {
            _state.update {
                it.copy(
                    keyEvents = it.keyEvents + 1,
                    lastEvent = "KEY ${KeyEvent.keyCodeToString(event.keyCode)} action=${event.action}",
                    lastTimestampMs = now,
                )
            }
            return
        }
        val deviceName = event.device?.name ?: return
        if (deviceName == VIRTUAL_KEYBOARD_NAME) {
            _state.update {
                it.copy(
                    systemKeyEvents = it.systemKeyEvents + 1,
                    lastSystemKeyEvent = "${KeyEvent.keyCodeToString(event.keyCode)} action=${event.action} repeat=${event.repeatCount}",
                    lastTimestampMs = now,
                )
            }
        }
    }

    fun onMotionEvent(event: MotionEvent) {
        if (!isGamepadSource(event.source)) return
        _state.update {
            it.copy(
                motionEvents = it.motionEvents + 1,
                lastEvent = "MOTION source=0x${event.source.toString(16)} " +
                    "X=${"%.2f".format(event.getAxisValue(MotionEvent.AXIS_X))} " +
                    "Y=${"%.2f".format(event.getAxisValue(MotionEvent.AXIS_Y))} " +
                    "RX=${"%.2f".format(event.getAxisValue(MotionEvent.AXIS_RX))} " +
                    "RY=${"%.2f".format(event.getAxisValue(MotionEvent.AXIS_RY))}",
                lastTimestampMs = System.currentTimeMillis(),
            )
        }
    }

    fun reset() {
        _state.value = NativeInputProbeState()
    }
}
