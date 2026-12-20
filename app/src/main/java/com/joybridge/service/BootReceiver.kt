package com.joybridge.service

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import com.joybridge.JoyBridgeApp
import kotlinx.coroutines.runBlocking

/** 开机自动启动（默认关闭，需用户在设置中明确开启）。 */
class BootReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        val action = intent.action ?: return
        if (action != Intent.ACTION_BOOT_COMPLETED && action != Intent.ACTION_MY_PACKAGE_REPLACED) return
        val app = context.applicationContext as? JoyBridgeApp ?: return
        val enabled = runBlocking { app.container.settingsRepository.current().autoStartOnBoot }
        if (!enabled) return
        try {
            MappingService.startService(context)
        } catch (_: Exception) {
            // 开机后台启动前台服务可能受系统限制，失败不应影响系统开机
        }
    }
}
