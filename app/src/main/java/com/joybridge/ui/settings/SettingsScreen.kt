package com.joybridge.ui.settings

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.joybridge.di.AppContainer
import com.joybridge.power.BackgroundPolicyManager
import com.joybridge.service.ServiceState
import com.joybridge.ui.components.LabeledValueRow
import com.joybridge.ui.components.SectionCard

@Composable
fun SettingsScreen(
    container: AppContainer,
    onNavigate: (String) -> Unit,
    viewModel: SettingsViewModel = viewModel { SettingsViewModel(container) },
) {
    val state by viewModel.uiState.collectAsStateWithLifecycle()
    val context = LocalContext.current
    val settings = state.settings
    val power = state.power
    val background = state.background
    val green = Color(0xFF16A34A)
    val red = MaterialTheme.colorScheme.error
    val amber = Color(0xFFD97706)

    LaunchedEffect(Unit) { viewModel.refreshPower() }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(PaddingValues(horizontal = 16.dp, vertical = 10.dp)),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.weight(1f)) {
                Text("后台运行与待机", style = MaterialTheme.typography.titleLarge)
                Text(
                    "后台映射、屏幕关闭持续运行、自动恢复与电源策略诊断",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
            OutlinedButton(onClick = { viewModel.refreshPower() }) { Text("刷新状态") }
        }

        if (!state.message.isNullOrBlank()) {
            Text(
                state.message ?: "",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.primary,
            )
            TextButton(onClick = { viewModel.clearMessage() }) { Text("知道了") }
        }

        SectionCard(title = "后台映射", subtitle = "由 Foreground Service 独立负责映射生命周期") {
            SwitchRow(
                label = "后台映射",
                checked = settings.backgroundMappingEnabled,
                onChange = { viewModel.setBackgroundMapping(it) },
            )
            Text(
                "启用后，即使离开 JoyBridge，手柄映射仍会继续运行。\n" +
                    "关闭后，离开应用（Activity 进入后台）时将自动停止映射并释放虚拟键鼠与独占。",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Spacer(Modifier.height(6.dp))
            LabeledValueRow(
                "当前服务",
                when (state.serviceState) {
                    ServiceState.STOPPED -> "已停止"
                    ServiceState.FAILED -> "失败（等待手动重试）"
                    ServiceState.SCREEN_OFF_ACTIVE -> "待机映射中（屏幕关闭）"
                    ServiceState.BACKGROUND_RUNNING -> "后台运行中"
                    ServiceState.RECONNECTING, ServiceState.CONNECTION_ERROR -> "正在恢复连接"
                    ServiceState.RECOVERING -> "正在恢复映射"
                    else -> "映射运行中"
                },
                valueColor = if (state.serviceState == ServiceState.FAILED) red else green,
            )
        }

        SectionCard(title = "屏幕关闭持续运行", subtitle = "PARTIAL_WAKE_LOCK 仅保持 CPU 工作，不阻止正常熄屏") {
            SwitchRow(
                label = "屏幕关闭时保持映射",
                checked = settings.screenOffKeepAlive,
                onChange = { viewModel.setScreenOffKeepAlive(it) },
            )
            Text(
                "屏幕关闭持续运行：\n" +
                    "启用后，屏幕关闭时仍保持 CPU 工作，以确保手柄映射和后台输入服务不中断。\n" +
                    "这会增加待机耗电。\n\n" +
                    "JoyBridge 仅在「映射已确认 ACTIVE 且开启本选项」时持有 PARTIAL_WAKE_LOCK，" +
                    "停止映射、紧急停止、映射失败或关闭本选项时立即释放；不会使用保持屏幕常亮的方式。",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Spacer(Modifier.height(6.dp))
            val wl = background.wakeLock
            LabeledValueRow(
                "CPU 唤醒锁",
                when {
                    wl.held -> "已持有（${wl.tag}）"
                    wl.requested -> "请求中（未持有）"
                    else -> "未持有"
                },
                valueColor = when {
                    wl.held -> green
                    wl.requested -> amber
                    else -> MaterialTheme.colorScheme.onSurface
                },
            )
            if (!wl.lastError.isNullOrBlank()) {
                LabeledValueRow("唤醒锁错误", wl.lastError ?: "", valueColor = red)
            }
        }

        SectionCard(title = "自动恢复", subtitle = "系统回收服务进程后尝试恢复原映射会话") {
            SwitchRow(
                label = "系统回收服务后尝试恢复映射",
                checked = settings.autoResumeOnServiceRestart,
                onChange = { viewModel.setAutoResume(it) },
            )
            Text(
                "开启后使用 START_STICKY 并持久化用户明确启动过的映射会话；服务重建时校验 Root、原 Daemon 会话与手柄，" +
                    "Daemon 仍在映射时只恢复心跳（不重复创建虚拟设备或重复独占），Daemon 退出时重新启动并新建会话。" +
                    "5 分钟内最多自动完整重启 3 次；独占失败、Root 不可用或设备不存在时停止并报告，不绕过系统强行停止。",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Spacer(Modifier.height(6.dp))
            SwitchRow(
                label = "开机自动启动服务（需要系统允许）",
                checked = settings.autoStartOnBoot,
                onChange = { viewModel.setAutoStartOnBoot(it) },
            )
        }

        SectionCard(title = "电源状态与限制", subtitle = "真实读取 PowerManager，不伪造待机保护结论") {
            LabeledValueRow("屏幕交互", if (power.interactive) "亮屏（交互中）" else "熄屏 / 非交互")
            LabeledValueRow("Doze（Device Idle）", if (power.deviceIdleMode) "是" else "否", valueColor = if (power.deviceIdleMode) amber else MaterialTheme.colorScheme.onSurface)
            LabeledValueRow("Light Doze", if (power.lightIdleMode) "是" else "否")
            LabeledValueRow("省电模式", if (power.powerSaveMode) "已开启" else "未开启")
            LabeledValueRow(
                "Low Power Standby",
                when {
                    !power.lowPowerStandbySupported -> "不支持（Android 13+ 才提供）"
                    power.lowPowerStandbyEnabled && power.exemptFromLowPowerStandby -> "已开启（本应用已豁免）"
                    power.lowPowerStandbyEnabled -> "已开启（未豁免，可能忽略 WakeLock）"
                    else -> "未开启"
                },
                valueColor = if (power.wakeLockMayBeIgnored) red else MaterialTheme.colorScheme.onSurface,
            )
            LabeledValueRow(
                "电池优化白名单",
                if (state.batteryOptimizationIgnored) "已忽略电池优化" else "未加入白名单",
                valueColor = if (state.batteryOptimizationIgnored) green else amber,
            )
            if (power.warnings.isNotEmpty()) {
                Spacer(Modifier.height(6.dp))
                power.warnings.forEach { warning ->
                    Text("• $warning", style = MaterialTheme.typography.bodySmall, color = amber)
                }
            }
            Spacer(Modifier.height(4.dp))
            Text(
                "说明：Android 13+ 的 Low Power Standby 可能在屏幕关闭后忽略 Foreground Service 持有的 WakeLock；" +
                    "此时即使 Root、服务与 WakeLock 均正常，也不保证 CPU 持续运行，JoyBridge 不会显示「待机保护已完全生效」。",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }

        SectionCard(title = "电池优化与厂商后台限制", subtitle = "按厂商识别设置入口，路径可能随系统版本变化") {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                Button(
                    onClick = {
                        val intent = container.batteryOptimizationManager.requestIgnoreIntent()
                        val ok = runCatching { context.startActivity(intent) }.isSuccess
                        if (ok) {
                            viewModel.postMessage("已打开电池优化设置；返回后请点击「刷新状态」确认。加入白名单不代表一定不会被系统终止。")
                        } else {
                            viewModel.postMessage("无法打开电池优化设置，请在系统设置中手动将 JoyBridge 设为不受电池优化限制。")
                        }
                    },
                    modifier = Modifier.weight(1f),
                ) { Text("电池优化设置") }
                OutlinedButton(
                    onClick = {
                        val ok = runCatching {
                            context.startActivity(BackgroundPolicyManager.appDetailsIntent(context))
                        }.isSuccess
                        if (ok) viewModel.postMessage("已打开应用详情设置；返回后点击「刷新状态」。") else viewModel.postMessage("无法打开应用详情设置。")
                    },
                    modifier = Modifier.weight(1f),
                ) { Text("应用详情") }
            }
            Spacer(Modifier.height(8.dp))
            Text(
                "识别到的厂商：${state.guidance.displayName}",
                style = MaterialTheme.typography.titleSmall,
            )
            Spacer(Modifier.height(4.dp))
            state.guidance.steps.forEachIndexed { index, step ->
                Text("${index + 1}. $step", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            Spacer(Modifier.height(4.dp))
            Text(
                state.guidance.notes,
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Spacer(Modifier.height(8.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                OutlinedButton(
                    onClick = {
                        val intent = BackgroundPolicyManager.autoStartIntent(context, power.manufacturer, power.brand)
                        if (intent != null) {
                            val ok = runCatching { context.startActivity(intent) }.isSuccess
                            viewModel.postMessage(if (ok) "已尝试打开厂商自启动管理页。" else "厂商自启动页无法打开，请按上方步骤手动设置。")
                        } else {
                            viewModel.postMessage("当前系统未提供通用自启动页入口，请按上方步骤在系统设置中手动配置。")
                        }
                    },
                    modifier = Modifier.weight(1f),
                ) { Text("尝试打开自启动设置") }
                OutlinedButton(
                    onClick = { onNavigate("diagnostics") },
                    modifier = Modifier.weight(1f),
                ) { Text("后台运行诊断") }
            }
        }

        SectionCard(title = "后台运行诊断摘要", subtitle = "完整数据见诊断页") {
            val svc = background.service
            val hb = background.heartbeat
            val rec = background.recovery
            LabeledValueRow("服务运行时长", if (svc.uptimeMs > 0) "${svc.uptimeMs / 1000} 秒" else "—")
            LabeledValueRow("服务重启次数", svc.restartCount.toString())
            LabeledValueRow("心跳状态", hb.state)
            LabeledValueRow("心跳成功 / 失败", "${hb.successCount} / ${hb.failureCount}")
            LabeledValueRow("Daemon 剩余租约", "${hb.daemonLeaseRemainingMs} ms")
            LabeledValueRow("自动恢复次数", "${rec.restartCount}（窗口内 ${rec.restartsInWindow}/${rec.maxFullRestarts}）")
            if (!background.error?.message.isNullOrBlank()) {
                LabeledValueRow("最近后台错误", background.error?.message ?: "", valueColor = red)
            }
            Spacer(Modifier.height(4.dp))
            TextButton(onClick = { onNavigate("diagnostics") }) { Text("查看完整后台运行诊断") }
        }
        Spacer(Modifier.height(8.dp))
    }
}

@Composable
private fun SwitchRow(label: String, checked: Boolean, onChange: (Boolean) -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(label, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
        Switch(checked = checked, onCheckedChange = onChange)
    }
}
