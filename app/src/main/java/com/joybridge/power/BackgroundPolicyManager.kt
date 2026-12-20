package com.joybridge.power

import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.provider.Settings

data class OemGuidance(
    val oemKey: String,
    val displayName: String,
    val steps: List<String>,
    val notes: String = "不同厂商、系统版本与机型的菜单路径可能不同，请以实际系统设置页为准。",
)

/**
 * 厂商后台限制识别与引导：按 Build.MANUFACTURER / BRAND 做可扩展映射，
 * 设置入口仅在确认可解析时打开，找不到时回退应用详情页，不假设所有设备都有相同入口。
 */
object BackgroundPolicyManager {
    fun detectOemKey(manufacturer: String?, brand: String?): String {
        val text = "${manufacturer.orEmpty()} ${brand.orEmpty()}".lowercase()
        return when {
            text.contains("xiaomi") || text.contains("redmi") || text.contains("poco") -> "xiaomi"
            text.contains("honor") -> "honor"
            text.contains("huawei") -> "huawei"
            text.contains("oneplus") -> "oneplus"
            text.contains("realme") -> "oppo"
            text.contains("oppo") -> "oppo"
            text.contains("vivo") || text.contains("iqoo") -> "vivo"
            text.contains("samsung") -> "samsung"
            text.contains("meizu") -> "meizu"
            else -> "other"
        }
    }

    fun guidanceFor(manufacturer: String?, brand: String?, model: String?, sdkInt: Int): OemGuidance {
        val key = detectOemKey(manufacturer, brand)
        val common = listOf(
            "允许 JoyBridge 后台运行（应用信息 → 省电策略/电池 → 无限制）",
            "允许 JoyBridge 自启动（如系统提供该开关）",
            "在最近任务中锁定 JoyBridge，避免一键清理终止后台服务",
        )
        return when (key) {
            "xiaomi" -> OemGuidance(
                oemKey = key,
                displayName = "Xiaomi / Redmi",
                steps = listOf(
                    "设置 → 应用设置 → 应用管理 → JoyBridge → 自启动：开启",
                    "应用信息 → 省电策略 → 选择「无限制」",
                    "最近任务卡片下拉锁定 JoyBridge",
                ) + common.take(1),
            )
            "huawei" -> OemGuidance(
                oemKey = key,
                displayName = "Huawei",
                steps = listOf(
                    "设置 → 应用 → 应用启动管理 → JoyBridge → 关闭自动管理，允许自启动/关联启动/后台活动",
                    "电池 → 更多电池设置 → 休眠时始终保持网络连接（可选）",
                    "最近任务中锁定 JoyBridge",
                ),
            )
            "honor" -> OemGuidance(
                oemKey = key,
                displayName = "Honor",
                steps = listOf(
                    "设置 → 应用 → 应用启动管理 → JoyBridge → 关闭自动管理，允许后台活动",
                    "电池 → 省电优化 → JoyBridge → 不优化",
                    "最近任务中锁定 JoyBridge",
                ),
            )
            "oppo" -> OemGuidance(
                oemKey = key,
                displayName = "OPPO / OnePlus / realme",
                steps = listOf(
                    "设置 → 电池 → 应用耗电管理 → JoyBridge → 允许后台运行 / 允许自启动",
                    "应用信息 → 电池 → 不限制后台使用",
                    "最近任务中锁定 JoyBridge",
                ),
            )
            "oneplus" -> OemGuidance(
                oemKey = key,
                displayName = "OnePlus",
                steps = listOf(
                    "设置 → 应用 → 应用管理 → JoyBridge → 电池 → 不优化",
                    "允许自启动与后台活动",
                    "最近任务中锁定 JoyBridge",
                ),
            )
            "vivo" -> OemGuidance(
                oemKey = key,
                displayName = "vivo / iQOO",
                steps = listOf(
                    "设置 → 应用与权限 → 权限管理 → 自启动 → 允许 JoyBridge",
                    "i管家 → 应用管理 → 权限管理 → 后台高耗电 → 允许 JoyBridge",
                    "最近任务中锁定 JoyBridge",
                ),
            )
            "samsung" -> OemGuidance(
                oemKey = key,
                displayName = "Samsung",
                steps = listOf(
                    "设置 → 电池 → 后台使用限制 → 从不休眠的应用 → 添加 JoyBridge",
                    "应用信息 → 电池 → 不受限制",
                    "关闭「自适应电池」对 JoyBridge 的限制（可选）",
                ),
            )
            "meizu" -> OemGuidance(
                oemKey = key,
                displayName = "Meizu",
                steps = listOf(
                    "手机管家 → 权限管理 → 后台管理 → 允许 JoyBridge 后台运行",
                    "设置 → 电池 → 省电模式 → 应用白名单添加 JoyBridge",
                ),
            )
            else -> OemGuidance(
                oemKey = key,
                displayName = if (manufacturer.isNullOrBlank()) "通用 Android" else "$manufacturer ${model.orEmpty()}".trim(),
                steps = listOf(
                    "应用信息 → 电池 → 允许后台活动 / 不限制电池使用",
                    "允许 JoyBridge 自启动（如系统提供该开关）",
                    "最近任务中锁定 JoyBridge",
                ),
            )
        }
    }

    /** 尝试打开厂商自启动管理页；仅当组件可解析时返回 Intent，否则返回 null（调用方回退应用详情页）。 */
    fun autoStartIntent(context: Context, manufacturer: String?, brand: String?): Intent? {
        val key = detectOemKey(manufacturer, brand)
        val component = when (key) {
            "xiaomi" -> ComponentName(
                "com.miui.securitycenter",
                "com.miui.permcenter.autostart.AutoStartManagementActivity",
            )
            "huawei", "honor" -> ComponentName(
                "com.huawei.systemmanager",
                "com.huawei.systemmanager.startupmgr.ui.StartupNormalAppListActivity",
            )
            "oppo" -> ComponentName(
                "com.coloros.safecenter",
                "com.coloros.safecenter.permission.startup.StartupAppListActivity",
            )
            "vivo" -> ComponentName(
                "com.iqoo.secure",
                "com.iqoo.secure.ui.phoneoptimize.BgStartUpManager",
            )
            "samsung" -> ComponentName(
                "com.samsung.android.lool",
                "com.samsung.android.sm.ui.battery.BatteryActivity",
            )
            else -> null
        } ?: return null
        val intent = Intent().setComponent(component).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        return if (runCatching { intent.resolveActivity(context.packageManager) != null }.getOrDefault(false)) {
            intent
        } else {
            null
        }
    }

    fun appDetailsIntent(context: Context): Intent = Intent(
        Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
        android.net.Uri.parse("package:${context.packageName}"),
    ).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
}
