package com.joybridge.data.serializer

import com.joybridge.domain.model.ButtonCatalog
import com.joybridge.domain.model.KeyCatalog
import com.joybridge.domain.model.MappingActionDto
import com.joybridge.domain.model.MappingDto
import com.joybridge.domain.model.ProfileDto
import com.joybridge.domain.model.ProfileSettingsDto

/** 配置校验：与 Native ConfigLoader::validate 保持一致的中文错误提示。 */
object ProfileValidator {
    private val profileIdRegex = Regex("^[A-Za-z0-9_.-]{1,64}$")

    private val validModes = setOf("hold", "toggle", "tap", "double_tap", "long_press", "short_press", "repeat", "analog", "threshold")
    private val validSourceTypes = setOf("button", "android_key", "stick", "hat", "trigger", "axis")
    private val validActionTypes = setOf("key", "key_combination", "mouse_button", "mouse_move", "mouse_scroll", "wasd", "arrow_keys")
    private val validMouseButtons = setOf("LEFT", "RIGHT", "MIDDLE", "BACK", "FORWARD", "SIDE", "EXTRA")

    fun validate(profile: ProfileDto): List<String> {
        val errors = mutableListOf<String>()
        if (profile.schemaVersion != 1) {
            errors += "不支持的配置版本 schemaVersion=${profile.schemaVersion}，当前仅支持版本 1"
        }
        if (!profileIdRegex.matches(profile.profileId)) {
            errors += "profileId 非法：只能包含字母、数字、下划线、短横线和点，长度 1-64"
        }
        if (profile.name.isBlank()) {
            errors += "配置名称不能为空"
        }
        if (profile.deviceMatcher.bus !in setOf("any", "usb", "bluetooth", "virtual")) {
            errors += "deviceMatcher.bus 只能是 any/usb/bluetooth/virtual"
        }
        validateSettings(profile.settings, errors)

        val ids = mutableSetOf<String>()
        val conflicts = mutableSetOf<String>()
        for (rule in profile.mappings) {
            validateRule(rule, profile.settings, errors)
            if (rule.id.isBlank()) {
                errors += "映射规则缺少 id"
            } else if (!ids.add(rule.id)) {
                errors += "映射规则 id 重复: ${rule.id}"
            }
            val conflictKey = buildString {
                append(rule.source.type).append('|').append(rule.source.code).append('|').append(rule.mode).append('|')
                append(rule.require.orEmpty().map { it.uppercase() }.sorted().joinToString("+")).append('|')
                append(actionSignature(rule.action))
            }
            if (!conflicts.add(conflictKey)) {
                errors += "映射规则 ${rule.id} 与已有规则冲突（相同来源/组合条件/模式/输出动作）"
            }
        }
        return errors
    }

    private fun validateSettings(s: ProfileSettingsDto, errors: MutableList<String>) {
        if (s.deadzone < 0f || s.deadzone > 0.9f) errors += "死区参数非法：deadzone 必须在 0.0 到 0.9 之间"
        if (s.curveGamma < 0.1f || s.curveGamma > 5.0f) errors += "曲线参数非法：curveGamma 必须在 0.1 到 5.0 之间"
        if (s.sensitivity < 0.05f || s.sensitivity > 10.0f) errors += "灵敏度参数非法：sensitivity 必须在 0.05 到 10.0 之间"
        if (s.acceleration < 0.1f || s.acceleration > 5.0f) errors += "加速度参数非法：acceleration 必须在 0.1 到 5.0 之间"
        if (s.outputRate < 20 || s.outputRate > 500) errors += "输出频率参数非法：outputRate 必须在 20 到 500 之间"
        if (s.triggerThreshold < 0.05f || s.triggerThreshold > 0.95f) errors += "扳机阈值参数非法：triggerThreshold 必须在 0.05 到 0.95 之间"
        if (s.triggerReleaseThreshold >= s.triggerThreshold) errors += "扳机迟滞参数非法：releaseThreshold 必须小于 threshold"
        if (s.mouseSpeed < 10f || s.mouseSpeed > 20000f) errors += "鼠标速度参数非法：mouseSpeed 必须在 10 到 20000 之间"
        if (s.scrollSpeed < 0.1f || s.scrollSpeed > 100f) errors += "滚轮速度参数非法：scrollSpeed 必须在 0.1 到 100 之间"
        if (s.wasdEnterThreshold < 0.05f || s.wasdEnterThreshold > 0.95f) errors += "WASD 进入阈值参数非法"
        if (s.wasdExitThreshold >= s.wasdEnterThreshold) errors += "WASD 迟滞参数非法：exitThreshold 必须小于 enterThreshold"
        if (s.triggerMode != "auto" && s.triggerMode != "combined") errors += "settings.triggerMode 只能是 auto 或 combined"
    }

    private fun validateRule(rule: MappingDto, settings: ProfileSettingsDto, errors: MutableList<String>) {
        val ctx = "映射规则 ${rule.id.ifBlank { "<未命名>" }}"
        if (rule.source.type !in validSourceTypes) {
            errors += "$ctx 的来源类型无效: ${rule.source.type}"
            return
        }
        if (rule.mode !in validModes) {
            errors += "$ctx 的映射模式无效: ${rule.mode}"
            return
        }
        if (rule.action.type !in validActionTypes) {
            errors += "$ctx 的输出动作类型无效: ${rule.action.type}"
            return
        }
        val code = rule.source.code.uppercase()
        when (rule.source.type) {
            "button" -> if (code !in ButtonCatalog.validNames) errors += "$ctx 的来源按钮不存在: $code"
            "android_key" -> if (!KeyCatalog.isAndroidKeyName(code)) {
                errors += "$ctx 的安卓系统按键来源无效: $code（应为 ANDROID_BACK/ANDROID_MENU/ANDROID_HOME/" +
                    "ANDROID_VOLUME_UP/ANDROID_VOLUME_DOWN/ANDROID_POWER/ANDROID_SEARCH 等）"
            }
            "stick" -> if (code != "LEFT_STICK" && code != "RIGHT_STICK") errors += "$ctx 的摇杆来源无效: $code（应为 LEFT_STICK/RIGHT_STICK）"
            "hat" -> if (code != "DPAD" && code != "HAT0" && code !in ButtonCatalog.validNames) {
                errors += "$ctx 的十字键来源无效: $code（应为 DPAD/HAT0 或 DPAD_*）"
            }
            "trigger" -> if (code !in setOf("LT", "RT", "LEFT_TRIGGER", "RIGHT_TRIGGER")) {
                errors += "$ctx 的扳机来源无效: $code（应为 LT/RT）"
            }
            "axis" -> if (code !in setOf("LEFT_STICK_X", "LEFT_STICK_Y", "RIGHT_STICK_X", "RIGHT_STICK_Y", "LEFT_TRIGGER", "RIGHT_TRIGGER")) {
                errors += "$ctx 的轴来源无效: $code"
            }
        }
        for (req in rule.require.orEmpty()) {
            val upper = req.uppercase()
            if (upper !in ButtonCatalog.validNames) errors += "$ctx 的组合条件包含不存在的按钮: $upper"
            if (rule.source.type == "button" && upper == code) errors += "$ctx 的组合条件不能与来源按钮相同: $upper"
        }

        if (rule.mode == "analog") {
            if (rule.source.type !in setOf("stick", "trigger", "axis")) {
                errors += "$ctx：analog 模式只能用于摇杆/扳机/轴来源"
            }
            if (rule.action.type !in setOf("mouse_move", "mouse_scroll", "wasd", "arrow_keys")) {
                errors += "$ctx：analog 模式的输出动作只能是 mouse_move/mouse_scroll/wasd/arrow_keys"
            }
        }
        if (rule.action.type == "mouse_move") {
            if (rule.source.type != "stick" && rule.source.type != "axis") errors += "$ctx：mouse_move 动作需要摇杆或轴来源"
            if (rule.mode != "analog") errors += "$ctx：mouse_move 动作必须使用 analog 模式"
        }
        if (rule.action.type == "wasd" && (rule.source.type != "stick" || rule.mode != "analog")) {
            errors += "$ctx：wasd 动作需要 stick 来源与 analog 模式"
        }
        if (rule.action.type == "arrow_keys" && rule.source.type != "stick" && rule.source.type != "hat") {
            errors += "$ctx：arrow_keys 动作需要 stick 或 hat 来源"
        }

        when (rule.action.type) {
            "key" -> {
                val key = rule.action.code?.uppercase()
                if (key.isNullOrEmpty() || key !in KeyCatalog.validNames) {
                    errors += "$ctx 的目标键码不存在: ${rule.action.code.orEmpty()}"
                }
            }
            "key_combination" -> {
                val codes = rule.action.codes.orEmpty()
                if (codes.isEmpty()) {
                    errors += "$ctx：key_combination 需要至少一个有效键码（action.codes）"
                } else if (codes.size > 8) {
                    errors += "$ctx：key_combination 最多支持 8 个键码"
                } else {
                    for (item in codes) {
                        if (item.uppercase() !in KeyCatalog.validNames) errors += "$ctx 的目标键码不存在: $item"
                    }
                }
            }
            "mouse_button" -> if (rule.action.code.orEmpty().uppercase() !in validMouseButtons) {
                errors += "$ctx 的鼠标按键无效: ${rule.action.code.orEmpty()}"
            }
        }
        val threshold = rule.action.threshold
        val release = rule.action.releaseThreshold
        if (threshold != null && release != null && release >= threshold) {
            errors += "$ctx：releaseThreshold 必须小于 threshold"
        }
        if (threshold != null && threshold <= settings.triggerReleaseThreshold) {
            errors += "$ctx：threshold 必须大于全局 triggerReleaseThreshold"
        }
    }

    private fun actionSignature(action: MappingActionDto): String = when (action.type) {
        "key" -> "key:${action.code.orEmpty().uppercase()}"
        "key_combination" -> "key_combination:" + action.codes.orEmpty().joinToString("+") { it.uppercase() }
        "mouse_button" -> "mouse_button:${action.code.orEmpty().uppercase()}"
        else -> action.type
    }

    /** 将原始 JSON 解析错误转换为可读中文提示。 */
    fun decodeErrorToMessage(error: Throwable): String {
        val raw = error.message.orEmpty()
        return "配置 JSON 解析失败：${raw.take(200)}"
    }
}
