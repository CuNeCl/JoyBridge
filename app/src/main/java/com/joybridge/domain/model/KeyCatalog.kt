package com.joybridge.domain.model

data class KeyOption(
    val name: String,
    val label: String,
    val category: String,
    val description: String = "",
)

/** 与 Native common/InputCodes.cpp 保持一致的键码/按钮目录。 */
object KeyCatalog {
    /** Android 原生系统按键（与 Android Generic.kl 标准映射一致）。 */
    val androidKeys: List<KeyOption> = listOf(
        KeyOption(
            "ANDROID_BACK", "返回键（KEYCODE_BACK）", "安卓系统键",
            "短按：返回上一级；长按：由系统/应用原生处理（部分系统可关闭应用或触发多任务）",
        ),
        KeyOption(
            "ANDROID_MENU", "菜单键（KEYCODE_MENU）", "安卓系统键",
            "短按：打开菜单；长按：由系统原生处理（部分设备为系统菜单/助手）",
        ),
        KeyOption(
            "ANDROID_HOME", "主页键（KEYCODE_HOME）", "安卓系统键",
            "短按：回到桌面；长按：由系统原生处理（如唤起语音助手）",
        ),
        KeyOption(
            "ANDROID_VOLUME_UP", "音量 +（KEYCODE_VOLUME_UP）", "安卓系统键",
            "短按：音量加一档；长按：连续调节音量（部分系统锁屏时为下一曲；部分系统如小米 HyperOS 首次按键仅弹出音量面板，再次按键或按住长按才会调节音量，建议使用「按住」模式）",
        ),
        KeyOption(
            "ANDROID_VOLUME_DOWN", "音量 -（KEYCODE_VOLUME_DOWN）", "安卓系统键",
            "短按：音量减一档；长按：连续调节音量（部分系统锁屏时为上一曲；部分系统如小米 HyperOS 首次按键仅弹出音量面板，再次按键或按住长按才会调节音量，建议使用「按住」模式）",
        ),
        KeyOption(
            "ANDROID_POWER", "电源键（KEYCODE_POWER）", "安卓系统键",
            "短按：锁屏/亮屏；长按：弹出电源菜单（关机/重启/紧急呼叫）",
        ),
        KeyOption(
            "ANDROID_SEARCH", "搜索键（KEYCODE_SEARCH）", "安卓系统键",
            "短按：搜索；长按：由系统原生处理（部分系统为语音搜索/助手）",
        ),
        KeyOption(
            "ANDROID_APP_SWITCH", "最近任务（KEYCODE_APP_SWITCH）", "安卓系统键",
            "短按：打开最近任务列表；长按：由系统处理",
        ),
        KeyOption(
            "ANDROID_VOICE_ASSIST", "语音助手（KEYCODE_VOICE_ASSIST）", "安卓系统键",
            "唤起系统语音助手/助理",
        ),
        KeyOption(
            "ANDROID_CAMERA", "相机键（KEYCODE_CAMERA）", "安卓系统键",
            "短按：打开相机；长按：由相机应用原生处理",
        ),
        KeyOption(
            "ANDROID_MUTE", "静音键（KEYCODE_MUTE）", "安卓系统键",
            "切换静音状态",
        ),
        KeyOption(
            "ANDROID_MEDIA_PLAY_PAUSE", "媒体播放/暂停（KEYCODE_MEDIA_PLAY_PAUSE）", "安卓系统键",
            "短按：播放/暂停当前媒体；长按：由系统或媒体应用处理",
        ),
        KeyOption(
            "ANDROID_MEDIA_NEXT", "媒体下一曲（KEYCODE_MEDIA_NEXT）", "安卓系统键",
            "切换到下一首/下一个媒体",
        ),
        KeyOption(
            "ANDROID_MEDIA_PREVIOUS", "媒体上一曲（KEYCODE_MEDIA_PREVIOUS）", "安卓系统键",
            "切换到上一首/上一个媒体",
        ),
        KeyOption(
            "ANDROID_SLEEP", "休眠键（KEYCODE_SLEEP）", "安卓系统键",
            "使设备进入休眠状态",
        ),
        KeyOption(
            "ANDROID_WAKEUP", "唤醒键（KEYCODE_WAKEUP）", "安卓系统键",
            "唤醒设备",
        ),
    )

    val keys: List<KeyOption> = listOf(
        // 常用
        KeyOption("SPACE", "空格 Space", "常用"),
        KeyOption("ENTER", "回车 Enter", "常用"),
        KeyOption("ESC", "退出 Esc", "常用"),
        KeyOption("TAB", "制表 Tab", "常用"),
        KeyOption("BACKSPACE", "退格 Backspace", "常用"),
        KeyOption("DELETE", "删除 Delete", "常用"),
        KeyOption("HOME", "Home（行首）", "常用"),
        KeyOption("END", "End", "常用"),
        KeyOption("PAGEUP", "PageUp", "常用"),
        KeyOption("PAGEDOWN", "PageDown", "常用"),
        KeyOption("INSERT", "Insert", "常用"),
        // 方向键
        KeyOption("UP", "↑ 上", "方向键"),
        KeyOption("DOWN", "↓ 下", "方向键"),
        KeyOption("LEFT", "← 左", "方向键"),
        KeyOption("RIGHT", "→ 右", "方向键"),
        // 修饰键
        KeyOption("LEFTCTRL", "左 Ctrl", "修饰键"),
        KeyOption("RIGHTCTRL", "右 Ctrl", "修饰键"),
        KeyOption("LEFTSHIFT", "左 Shift", "修饰键"),
        KeyOption("RIGHTSHIFT", "右 Shift", "修饰键"),
        KeyOption("LEFTALT", "左 Alt", "修饰键"),
        KeyOption("RIGHTALT", "右 Alt", "修饰键"),
        KeyOption("LEFTMETA", "左 Meta/Win", "修饰键"),
        KeyOption("RIGHTMETA", "右 Meta/Win", "修饰键"),
        KeyOption("CAPSLOCK", "CapsLock", "修饰键"),
        // 字母
        KeyOption("A", "A", "字母"), KeyOption("B", "B", "字母"), KeyOption("C", "C", "字母"),
        KeyOption("D", "D", "字母"), KeyOption("E", "E", "字母"), KeyOption("F", "F", "字母"),
        KeyOption("G", "G", "字母"), KeyOption("H", "H", "字母"), KeyOption("I", "I", "字母"),
        KeyOption("J", "J", "字母"), KeyOption("K", "K", "字母"), KeyOption("L", "L", "字母"),
        KeyOption("M", "M", "字母"), KeyOption("N", "N", "字母"), KeyOption("O", "O", "字母"),
        KeyOption("P", "P", "字母"), KeyOption("Q", "Q", "字母"), KeyOption("R", "R", "字母"),
        KeyOption("S", "S", "字母"), KeyOption("T", "T", "字母"), KeyOption("U", "U", "字母"),
        KeyOption("V", "V", "字母"), KeyOption("W", "W", "字母"), KeyOption("X", "X", "字母"),
        KeyOption("Y", "Y", "字母"), KeyOption("Z", "Z", "字母"),
        // 数字与符号
        KeyOption("1", "1", "数字符号"), KeyOption("2", "2", "数字符号"), KeyOption("3", "3", "数字符号"),
        KeyOption("4", "4", "数字符号"), KeyOption("5", "5", "数字符号"), KeyOption("6", "6", "数字符号"),
        KeyOption("7", "7", "数字符号"), KeyOption("8", "8", "数字符号"), KeyOption("9", "9", "数字符号"),
        KeyOption("0", "0", "数字符号"),
        KeyOption("MINUS", "-", "数字符号"), KeyOption("EQUAL", "=", "数字符号"),
        KeyOption("LEFTBRACE", "[", "数字符号"), KeyOption("RIGHTBRACE", "]", "数字符号"),
        KeyOption("BACKSLASH", "\\", "数字符号"), KeyOption("SEMICOLON", ";", "数字符号"),
        KeyOption("APOSTROPHE", "'", "数字符号"), KeyOption("GRAVE", "`", "数字符号"),
        KeyOption("COMMA", ",", "数字符号"), KeyOption("DOT", ".", "数字符号"),
        KeyOption("SLASH", "/", "数字符号"),
        // 功能键
        KeyOption("F1", "F1", "功能键"), KeyOption("F2", "F2", "功能键"), KeyOption("F3", "F3", "功能键"),
        KeyOption("F4", "F4", "功能键"), KeyOption("F5", "F5", "功能键"), KeyOption("F6", "F6", "功能键"),
        KeyOption("F7", "F7", "功能键"), KeyOption("F8", "F8", "功能键"), KeyOption("F9", "F9", "功能键"),
        KeyOption("F10", "F10", "功能键"), KeyOption("F11", "F11", "功能键"), KeyOption("F12", "F12", "功能键"),
        // 媒体与系统
        KeyOption("VOLUMEUP", "音量 +（旧键名）", "媒体"),
        KeyOption("VOLUMEDOWN", "音量 -（旧键名）", "媒体"),
        KeyOption("MUTE", "静音", "媒体"),
        KeyOption("PLAYPAUSE", "播放/暂停", "媒体"),
        KeyOption("NEXTSONG", "下一曲", "媒体"),
        KeyOption("PREVIOUSSONG", "上一曲", "媒体"),
        KeyOption("POWER", "电源键（旧键名）", "媒体"),
        KeyOption("BACK", "返回键（旧键名）", "媒体"),
        KeyOption("FORWARD", "前进", "媒体"),
        KeyOption("HOMEPAGE", "主页键（旧键名）", "媒体"),
        KeyOption("REFRESH", "刷新", "媒体"),
        KeyOption("SYSRQ", "PrintScreen", "媒体"),
        KeyOption("PAUSE", "Pause", "媒体"),
        KeyOption("MENU", "Menu（旧别名→COMPOSE）", "媒体"),
    ) + androidKeys

    private val aliases = setOf(
        "RETURN", "ESCAPE", "CTRL", "SHIFT", "ALT", "META", "WIN", "DEL", "PGUP", "PGDN", "INS", "SPACEBAR", "PRTSC",
        // Android KEYCODE_* 别名（与 Native InputCodes 一致）
        "KEYCODE_BACK", "KEYCODE_MENU", "KEYCODE_HOME", "KEYCODE_VOLUME_UP", "KEYCODE_VOLUME_DOWN",
        "KEYCODE_POWER", "KEYCODE_SEARCH", "KEYCODE_APP_SWITCH", "KEYCODE_VOICE_ASSIST", "KEYCODE_ASSIST",
        "KEYCODE_CAMERA", "KEYCODE_MUTE", "KEYCODE_MEDIA_PLAY_PAUSE", "KEYCODE_MEDIA_NEXT",
        "KEYCODE_MEDIA_PREVIOUS", "KEYCODE_SLEEP", "KEYCODE_WAKEUP",
        "ANDROID_HOMEPAGE", "ANDROID_ASSIST", "ANDROID_VOLUMEUP", "ANDROID_VOLUMEDOWN",
    )

    private val androidAliasMap: Map<String, String> = mapOf(
        "KEYCODE_BACK" to "ANDROID_BACK",
        "KEYCODE_MENU" to "ANDROID_MENU",
        "KEYCODE_HOME" to "ANDROID_HOME",
        "KEYCODE_VOLUME_UP" to "ANDROID_VOLUME_UP",
        "KEYCODE_VOLUME_DOWN" to "ANDROID_VOLUME_DOWN",
        "KEYCODE_POWER" to "ANDROID_POWER",
        "KEYCODE_SEARCH" to "ANDROID_SEARCH",
        "KEYCODE_APP_SWITCH" to "ANDROID_APP_SWITCH",
        "KEYCODE_VOICE_ASSIST" to "ANDROID_VOICE_ASSIST",
        "KEYCODE_ASSIST" to "ANDROID_VOICE_ASSIST",
        "KEYCODE_CAMERA" to "ANDROID_CAMERA",
        "KEYCODE_MUTE" to "ANDROID_MUTE",
        "KEYCODE_MEDIA_PLAY_PAUSE" to "ANDROID_MEDIA_PLAY_PAUSE",
        "KEYCODE_MEDIA_NEXT" to "ANDROID_MEDIA_NEXT",
        "KEYCODE_MEDIA_PREVIOUS" to "ANDROID_MEDIA_PREVIOUS",
        "KEYCODE_SLEEP" to "ANDROID_SLEEP",
        "KEYCODE_WAKEUP" to "ANDROID_WAKEUP",
        "ANDROID_HOMEPAGE" to "ANDROID_HOME",
        "ANDROID_ASSIST" to "ANDROID_VOICE_ASSIST",
        "ANDROID_VOLUMEUP" to "ANDROID_VOLUME_UP",
        "ANDROID_VOLUMEDOWN" to "ANDROID_VOLUME_DOWN",
    )

    val androidKeyNames: Set<String> = androidKeys.map { it.name }.toSet()

    val validNames: Set<String> = keys.map { it.name }.toSet() + aliases

    val categories: List<String> = listOf("常用", "安卓系统键", "方向键", "修饰键", "字母", "数字符号", "功能键", "媒体")

    /** 规范化 Android 原生按键名称（ANDROID_* / KEYCODE_* 别名），非 Android 按键返回 null。 */
    fun canonicalAndroidKeyName(name: String): String? {
        val upper = name.uppercase()
        if (upper in androidKeyNames) return upper
        return androidAliasMap[upper]
    }

    fun isAndroidKeyName(name: String): Boolean = canonicalAndroidKeyName(name) != null

    fun labelFor(name: String): String {
        val canonical = canonicalAndroidKeyName(name) ?: name
        return keys.firstOrNull { it.name == canonical }?.label ?: name
    }

    fun descriptionFor(name: String): String {
        val canonical = canonicalAndroidKeyName(name) ?: name
        return keys.firstOrNull { it.name == canonical }?.description.orEmpty()
    }

    fun keysInCategory(category: String): List<KeyOption> = keys.filter { it.category == category }
}

object ButtonCatalog {
    val buttons: List<String> = listOf(
        "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "SELECT", "START", "MODE", "L3", "R3",
        "DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT", "C", "Z",
    )

    /** Android 原生系统按键也可作为 button 来源使用（与 android_key 来源等价）。 */
    val validNames: Set<String> = buttons.toSet() + KeyCatalog.androidKeyNames

    fun labelFor(name: String): String = when (name) {
        "A" -> "A"
        "B" -> "B"
        "X" -> "X"
        "Y" -> "Y"
        "LB" -> "LB (左肩键)"
        "RB" -> "RB (右肩键)"
        "LT" -> "LT (左扳机)"
        "RT" -> "RT (右扳机)"
        "SELECT" -> "SELECT"
        "START" -> "START"
        "MODE" -> "MODE / Home"
        "L3" -> "L3 (左摇杆按下)"
        "R3" -> "R3 (右摇杆按下)"
        "DPAD_UP" -> "十字键 ↑"
        "DPAD_DOWN" -> "十字键 ↓"
        "DPAD_LEFT" -> "十字键 ←"
        "DPAD_RIGHT" -> "十字键 →"
        "C" -> "C"
        "Z" -> "Z"
        else -> if (KeyCatalog.isAndroidKeyName(name)) KeyCatalog.labelFor(name) else name
    }

    fun isDpadDirection(name: String): Boolean = name.startsWith("DPAD_")
}

data class ModeOption(val name: String, val label: String, val description: String)

object MappingCatalog {
    val modes: List<ModeOption> = listOf(
        ModeOption("hold", "按住", "按住时持续触发，松开即释放（长按场景：按住期间 Android 原生识别长按）"),
        ModeOption("toggle", "切换", "按一次开启，再按一次关闭"),
        ModeOption("tap", "点击", "按下时立即触发一次短按脉冲（默认 40ms）"),
        ModeOption("short_press", "短按", "松开时触发一次短按；若同一来源的长按已触发，则本次不触发（与「长按」搭配区分短按/长按）"),
        ModeOption("long_press", "长按", "按住超过阈值时间后触发，松开释放（与「短按」搭配可区分同一按键的短按/长按）"),
        ModeOption("double_tap", "双击", "300ms 内双击触发"),
        ModeOption("repeat", "连发", "按住期间周期性重复触发"),
        ModeOption("analog", "模拟", "摇杆/扳机连续模拟输出"),
        ModeOption("threshold", "阈值", "超过阈值时触发（带迟滞）"),
    )

    val sourceTypes: List<String> = listOf("button", "android_key", "stick", "hat", "trigger", "axis")
    val actionTypes: List<String> = listOf("key", "key_combination", "mouse_button", "mouse_move", "mouse_scroll", "wasd", "arrow_keys")
    val mouseButtons: List<String> = listOf("LEFT", "RIGHT", "MIDDLE", "BACK", "FORWARD")

    val sticks: List<String> = listOf("LEFT_STICK", "RIGHT_STICK")
    val hats: List<String> = listOf("DPAD", "HAT0")
    val triggers: List<String> = listOf("LT", "RT")
    val axes: List<String> = listOf("LEFT_STICK_X", "LEFT_STICK_Y", "RIGHT_STICK_X", "RIGHT_STICK_Y", "LEFT_TRIGGER", "RIGHT_TRIGGER")

    fun modeLabel(mode: String): String = modes.firstOrNull { it.name == mode }?.label ?: mode

    fun sourceLabel(type: String, code: String): String = when (type) {
        "button" -> ButtonCatalog.labelFor(code)
        "android_key" -> KeyCatalog.labelFor(code)
        "stick" -> if (code == "RIGHT_STICK") "右摇杆" else "左摇杆"
        "hat" -> "十字键"
        "trigger" -> when (code) {
            "LT", "LEFT_TRIGGER" -> "LT 扳机"
            "RT", "RIGHT_TRIGGER" -> "RT 扳机"
            else -> code
        }
        "axis" -> when (code) {
            "LEFT_STICK_X" -> "左摇杆 X"
            "LEFT_STICK_Y" -> "左摇杆 Y"
            "RIGHT_STICK_X" -> "右摇杆 X"
            "RIGHT_STICK_Y" -> "右摇杆 Y"
            else -> code
        }
        else -> code
    }

    fun mouseButtonLabel(code: String): String = when (code) {
        "LEFT" -> "鼠标左键"
        "RIGHT" -> "鼠标右键"
        "MIDDLE" -> "鼠标中键"
        "BACK" -> "鼠标侧键（后退）"
        "FORWARD" -> "鼠标侧键（前进）"
        else -> "鼠标 $code"
    }

    fun describeSource(source: MappingSourceDto, require: List<String>?): String {
        val base = sourceLabel(source.type, source.code)
        if (require.isNullOrEmpty()) return base
        return require.joinToString(" + ") { ButtonCatalog.labelFor(it) } + " + " + base
    }

    fun describeAction(action: MappingActionDto, settings: ProfileSettingsDto): String = when (action.type) {
        "key" -> "键盘 ${KeyCatalog.labelFor(action.code.orEmpty())}"
        "key_combination" -> "组合键 " + (action.codes ?: emptyList()).joinToString(" + ") { KeyCatalog.labelFor(it) }
        "mouse_button" -> mouseButtonLabel(action.code.orEmpty())
        "mouse_move" -> "鼠标移动（灵敏度 ×${action.sensitivity ?: 1f}）"
        "mouse_scroll" -> "鼠标滚轮（速度 ×${action.amount ?: 1f}）"
        "wasd" -> "WASD 方向键"
        "arrow_keys" -> "方向键 ↑↓←→"
        else -> action.type
    }
}
