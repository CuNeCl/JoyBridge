package com.joybridge.power

import android.annotation.SuppressLint
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.PowerManager
import android.provider.Settings

/**
 * 电池优化白名单管理：只使用系统公开 API/Intent，不自动反复弹窗，
 * 不声称加入白名单后一定不会被系统终止。
 */
class BatteryOptimizationManager(private val context: Context) {
    private val appContext = context.applicationContext

    fun isIgnoringBatteryOptimizations(): Boolean = runCatching {
        val pm = appContext.getSystemService(Context.POWER_SERVICE) as? PowerManager
        pm?.isIgnoringBatteryOptimizations(appContext.packageName) ?: false
    }.getOrDefault(false)

    /**
     * 打开系统电池优化设置：
     * 优先请求将本应用加入白名单（系统弹窗），不可用时退回电池优化列表页。
     */
    @SuppressLint("BatteryLife")
    fun requestIgnoreIntent(): Intent {
        val direct = Intent(
            Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS,
            Uri.parse("package:${appContext.packageName}"),
        )
        return if (direct.resolveActivity(appContext.packageManager) != null) {
            direct
        } else {
            Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS)
        }
    }

    fun settingsListIntent(): Intent = Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS)

    fun appDetailsIntent(): Intent = Intent(
        Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
        Uri.parse("package:${appContext.packageName}"),
    ).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
}
