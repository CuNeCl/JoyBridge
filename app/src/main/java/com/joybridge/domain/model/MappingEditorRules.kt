package com.joybridge.domain.model

/** 映射编辑器的纯逻辑规则（可单元测试，不依赖 Android 框架）。 */
object MappingEditorRules {
    fun sourceForSlot(code: String): MappingSourceDto = when (code) {
        "LEFT_STICK", "RIGHT_STICK" -> MappingSourceDto("stick", code)
        "LT", "RT" -> MappingSourceDto("trigger", code)
        else -> MappingSourceDto("button", code)
    }

    fun allowedActionTypes(source: MappingSourceDto): List<String> = when (source.type) {
        "stick" -> listOf("mouse_move", "mouse_scroll", "wasd", "arrow_keys")
        "trigger" -> listOf("key", "key_combination", "mouse_button", "mouse_scroll")
        "hat" -> if (source.code == "DPAD" || source.code == "HAT0") listOf("arrow_keys", "wasd") else listOf("key", "key_combination", "mouse_button")
        "axis" -> listOf("mouse_move", "mouse_scroll", "wasd", "arrow_keys")
        else -> listOf("key", "key_combination", "mouse_button")
    }

    fun allowedModes(source: MappingSourceDto, actionType: String): List<String> = when {
        actionType == "mouse_move" || actionType == "wasd" || actionType == "mouse_scroll" -> listOf("analog")
        actionType == "arrow_keys" -> if (source.type == "stick") listOf("analog") else listOf("hold")
        source.type == "trigger" -> listOf("hold", "threshold", "toggle", "tap", "double_tap", "long_press", "short_press", "repeat")
        else -> listOf("hold", "toggle", "tap", "double_tap", "long_press", "short_press", "repeat")
    }

    fun defaultModeFor(source: MappingSourceDto, actionType: String): String = when {
        actionType == "mouse_move" || actionType == "wasd" || actionType == "mouse_scroll" -> "analog"
        actionType == "arrow_keys" -> if (source.type == "stick") "analog" else "hold"
        else -> "hold"
    }

    fun actionTypeLabel(type: String): String = when (type) {
        "key" -> "键盘按键"
        "key_combination" -> "组合键"
        "mouse_button" -> "鼠标按键"
        "mouse_move" -> "鼠标移动"
        "mouse_scroll" -> "鼠标滚轮"
        "wasd" -> "WASD"
        "arrow_keys" -> "方向键"
        else -> type
    }

    fun generateMappingId(sourceCode: String, actionType: String, existingIds: Set<String>): String {
        val base = "${sourceCode.lowercase()}_$actionType"
        if (base !in existingIds) return base
        var index = 2
        while ("${base}_$index" in existingIds) index++
        return "${base}_$index"
    }
}
