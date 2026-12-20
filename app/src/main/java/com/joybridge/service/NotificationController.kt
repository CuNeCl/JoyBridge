package com.joybridge.service

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.os.Build
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import com.joybridge.MainActivity
import com.joybridge.R
import com.joybridge.diagnostics.BackgroundError
import com.joybridge.diagnostics.HeartbeatDiagnostics
import com.joybridge.domain.model.DaemonStatus
import com.joybridge.domain.model.ErrorMessages

/** 常驻通知状态：与后台状态机/心跳/电源状态对应，反映真实运行状态。 */
enum class NotificationState {
    STARTING,
    RUNNING,
    BACKGROUND_RUNNING,
    SCREEN_OFF_ACTIVE,
    RECONNECTING,
    RECOVERING,
    DEGRADED,
    FAILED,
    STOPPED,
}

data class NotificationContent(
    val state: NotificationState,
    val title: String,
    val text: String,
    val bigText: String,
    val showStopAction: Boolean,
)

/** 纯函数构建通知文案，便于单元测试验证各状态不会伪装成固定文案。 */
object NotificationContentBuilder {
    fun build(
        state: NotificationState,
        status: DaemonStatus?,
        error: BackgroundError?,
        wakeLockHeld: Boolean,
        wakeLockRequested: Boolean,
        heartbeat: HeartbeatDiagnostics,
        observeOnly: Boolean = false,
    ): NotificationContent {
        val deviceName = status?.activeDeviceName ?: "未连接手柄"
        val profileName = status?.profileName ?: "未加载配置"
        val isolationText = if (status?.inputIsolation?.isExclusiveActive == true) "有效" else "未启用"
        val wakeText = if (wakeLockHeld) "已启用" else if (wakeLockRequested) "请求中（未持有）" else "未启用"
        val heartbeatText = when (heartbeat.state) {
            "HEALTHY" -> "正常"
            "DEGRADED" -> "降级（连续失败 ${heartbeat.consecutiveFailureCount} 次）"
            "RECONNECTING" -> "重连中"
            "RECOVERING" -> "恢复中"
            "FAILED" -> "失败"
            else -> "未启动"
        }
        val mappingText = when {
            observeOnly -> "手柄测试中（观察模式）"
            status == null -> "待确认"
            status.mappingActive && status.exclusive -> "独占映射中"
            status.mappingActive -> "映射中"
            else -> "已停止"
        }
        return when (state) {
            NotificationState.STARTING -> NotificationContent(
                state = state,
                title = "JoyBridge 正在启动映射",
                text = "正在初始化后台服务…",
                bigText = "映射状态：启动中\n服务：初始化\nDaemon：连接中",
                showStopAction = true,
            )
            NotificationState.RUNNING, NotificationState.BACKGROUND_RUNNING -> NotificationContent(
                state = state,
                title = "JoyBridge 正在后台运行",
                text = "$deviceName · $profileName · $mappingText",
                bigText = buildString {
                    append("映射状态：").append(mappingText).append('\n')
                    append("手柄：").append(deviceName).append('\n')
                    append("配置：").append(profileName).append('\n')
                    append("服务：正常\n")
                    append("Daemon：").append(if (status?.running == true) "正常" else "未连接").append('\n')
                    append("心跳：").append(heartbeatText).append('\n')
                    append("CPU 唤醒：").append(wakeText)
                },
                showStopAction = true,
            )
            NotificationState.SCREEN_OFF_ACTIVE -> NotificationContent(
                state = state,
                title = "JoyBridge 待机映射中",
                text = "屏幕关闭 · CPU 唤醒：$wakeText",
                bigText = buildString {
                    append("映射状态：").append(mappingText).append('\n')
                    append("CPU 唤醒：").append(wakeText).append('\n')
                    append("Daemon：").append(if (status?.running == true) "正常" else "未连接").append('\n')
                    append("实体输入隔离：").append(isolationText).append('\n')
                    // 不把随心跳变化的租约毫秒数写入通知，避免熄屏期间每 5 秒触发一次通知更新
                    append("心跳：").append(heartbeatText)
                },
                showStopAction = true,
            )
            NotificationState.RECONNECTING -> NotificationContent(
                state = state,
                title = "JoyBridge 正在恢复连接",
                text = "Daemon 通信出现短暂异常，正在重新连接。",
                bigText = buildString {
                    append("映射状态：待确认\n")
                    append("心跳：").append(heartbeatText).append('\n')
                    if (!error?.code.isNullOrBlank()) {
                        append("原因：").append(error?.message ?: error?.code).append('\n')
                    }
                    append("正在按指数退避重连 Native Daemon。")
                },
                showStopAction = true,
            )
            NotificationState.RECOVERING -> NotificationContent(
                state = state,
                title = "JoyBridge 正在恢复映射",
                text = "正在校验 Root、Daemon 与原映射会话…",
                bigText = buildString {
                    append("映射状态：恢复中\n")
                    append("心跳：").append(heartbeatText).append('\n')
                    if (!error?.message.isNullOrBlank()) {
                        append("原因：").append(error?.message).append('\n')
                    }
                    append("恢复结果将在确认后更新。")
                },
                showStopAction = true,
            )
            NotificationState.DEGRADED -> NotificationContent(
                state = state,
                title = "JoyBridge 后台连接异常",
                text = "Daemon 通信出现短暂异常。",
                bigText = buildString {
                    append("映射状态：").append(mappingText).append('\n')
                    append("心跳：").append(heartbeatText).append('\n')
                    append("CPU 唤醒：").append(wakeText).append('\n')
                    if (!error?.message.isNullOrBlank()) {
                        append("原因：").append(error?.message)
                    }
                },
                showStopAction = true,
            )
            NotificationState.FAILED -> NotificationContent(
                state = state,
                title = "JoyBridge 映射已安全停止",
                text = error?.message ?: "后台映射已停止，请查看运行诊断。",
                bigText = buildString {
                    append("原因：").append(error?.message ?: "未知错误").append('\n')
                    if (!error?.code.isNullOrBlank()) {
                        append("错误码：").append(error?.code).append('\n')
                    }
                    append("恢复结果：").append(error?.recoveryResult ?: "未恢复").append('\n')
                    append("请查看运行诊断，或重新开始映射。")
                },
                showStopAction = true,
            )
            NotificationState.STOPPED -> NotificationContent(
                state = state,
                title = "JoyBridge 已停止映射",
                text = "映射已停止，实体手柄原生输入正常。",
                bigText = "映射状态：已停止\n实体手柄原生输入：正常",
                showStopAction = false,
            )
        }
    }
}

/**
 * 常驻通知控制器：创建专用 Notification Channel、构建 PendingIntent 与更新通知。
 * 通知只反映真实状态，不用于替代服务保活。
 */
class NotificationController(private val context: Context) {
    companion object {
        const val CHANNEL_ID = "joybridge_background"
        const val NOTIFICATION_ID = 1001
        private const val REQUEST_OPEN = 1
        private const val REQUEST_STOP = 2
    }

    private val appContext = context.applicationContext

    fun ensureChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val manager = appContext.getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager ?: return
            if (manager.getNotificationChannel(CHANNEL_ID) == null) {
                val channel = NotificationChannel(
                    CHANNEL_ID,
                    "JoyBridge 后台运行",
                    NotificationManager.IMPORTANCE_LOW,
                ).apply {
                    description = "显示后台映射状态、心跳与待机通知，并提供停止映射操作"
                    setShowBadge(false)
                }
                manager.createNotificationChannel(channel)
            }
        }
    }

    fun buildNotification(content: NotificationContent): Notification {
        ensureChannel()
        val openIntent = Intent(appContext, MainActivity::class.java).apply {
            flags = Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP
        }
        val openPending = PendingIntent.getActivity(
            appContext,
            REQUEST_OPEN,
            openIntent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        )
        val stopIntent = Intent(appContext, MappingService::class.java).setAction(MappingService.ACTION_STOP_MAPPING)
        val stopPending = PendingIntent.getService(
            appContext,
            REQUEST_STOP,
            stopIntent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        )
        val builder = NotificationCompat.Builder(appContext, CHANNEL_ID)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle(content.title)
            .setContentText(content.text)
            .setStyle(NotificationCompat.BigTextStyle().bigText(content.bigText))
            .setContentIntent(openPending)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setPriority(NotificationCompat.PRIORITY_LOW)
            .setCategory(NotificationCompat.CATEGORY_SERVICE)
            .addAction(0, "打开应用", openPending)
        if (content.showStopAction) {
            builder.addAction(0, "停止映射", stopPending)
        }
        return builder.build()
    }

    fun update(content: NotificationContent) {
        try {
            NotificationManagerCompat.from(appContext).notify(NOTIFICATION_ID, buildNotification(content))
        } catch (_: SecurityException) {
            // Android 13+ 未授予通知权限时忽略更新，前台服务本身仍保持运行
        }
    }

    fun cancel() {
        try {
            NotificationManagerCompat.from(appContext).cancel(NOTIFICATION_ID)
        } catch (_: SecurityException) {
        }
    }

    fun errorText(error: BackgroundError): String = ErrorMessages.zh(error.code, error.message)
}
