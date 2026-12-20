package com.joybridge.ui.diagnostics

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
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
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.service.MappingService
import com.joybridge.service.NativeInputProbe
import com.joybridge.ui.components.EmptyHint
import com.joybridge.ui.components.LabeledValueRow
import com.joybridge.ui.components.SectionCard
import com.joybridge.ui.theme.MonoStyle

@Composable
fun DiagnosticsScreen(
    container: AppContainer,
    onNavigate: (String) -> Unit = {},
    viewModel: DiagnosticsViewModel = viewModel { DiagnosticsViewModel(container) },
) {
    val state by viewModel.uiState.collectAsStateWithLifecycle()
    val probeState by NativeInputProbe.state.collectAsStateWithLifecycle()
    val context = LocalContext.current
    var showDaemonLog by remember { mutableStateOf(false) }
    var showLogs by remember { mutableStateOf(false) }

    LaunchedEffect(Unit) { viewModel.refresh() }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(PaddingValues(horizontal = 16.dp, vertical = 10.dp)),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.weight(1f)) {
                Text("诊断", style = MaterialTheme.typography.titleLarge)
                Text("环境、Root、SELinux、uinput 与 Daemon 运行状态", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            OutlinedButton(onClick = { viewModel.refresh() }, enabled = !state.loading) {
                Text(if (state.loading) "检测中…" else "刷新")
            }
        }

        SectionCard(title = "系统环境") {
            val report = state.report
            LabeledValueRow("Android", "${android.os.Build.VERSION.RELEASE}（SDK ${android.os.Build.VERSION.SDK_INT}）")
            LabeledValueRow("设备", "${android.os.Build.MANUFACTURER} ${android.os.Build.MODEL}")
            LabeledValueRow("ABI", android.os.Build.SUPPORTED_ABIS.joinToString(", "))
            LabeledValueRow("架构", report?.architecture ?: "未获取（Daemon 未运行）")
            LabeledValueRow("内核版本", report?.kernel ?: "未获取（Daemon 未运行）")
        }

        SectionCard(title = "Root 与 SELinux") {
            val root = state.rootState
            LabeledValueRow(
                "Root 检测",
                when {
                    root == null -> "检测中…"
                    root.available -> "可用 · ${root.backendDisplayName}（uid=0）"
                    else -> root.error ?: "不可用"
                },
                valueColor = if (root?.available == true) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.error,
            )
            LabeledValueRow("SELinux", root?.selinux ?: "Unknown")
            if (state.selinuxContexts.isNotBlank()) {
                Spacer(Modifier.height(4.dp))
                Text("设备上下文", style = MaterialTheme.typography.titleSmall)
                Text(state.selinuxContexts, style = MonoStyle, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            if (state.avcLog.isNotBlank()) {
                Spacer(Modifier.height(4.dp))
                Text("最近 AVC 拒绝记录", style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.error)
                Text(state.avcLog, style = MonoStyle, color = MaterialTheme.colorScheme.error)
            }
            Spacer(Modifier.height(4.dp))
            Text(
                "JoyBridge 保持 SELinux 为 Enforcing，不会通过 setenforce 0 绕过权限限制。",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }

        SectionCard(title = "输入与虚拟设备") {
            val report = state.report
            val status = state.status
            LabeledValueRow("evdev 设备数", report?.inputDevices?.size?.toString() ?: "未获取")
            LabeledValueRow(
                "已连接手柄",
                report?.controllers?.joinToString("；") { "${it.name}（${ErrorMessages.transportName(it.transport)}）" }
                    ?: state.status?.activeDeviceName
                    ?: "无",
            )
            LabeledValueRow("uinput 设备", if (report == null) "未获取" else if (report.uinput.exists) "存在（${report.uinput.path}）" else "不存在")
            LabeledValueRow("虚拟键盘", report?.uinput?.keyboard ?: if (status?.uinput?.keyboard == true) "Ready" else "—")
            LabeledValueRow("虚拟鼠标", report?.uinput?.mouse ?: if (status?.uinput?.mouse == true) "Ready" else "—")
            LabeledValueRow("Socket", "@${report?.socket?.name ?: "joybridge-daemon-v1"} · ${if (report?.socket?.daemonRunning == true) "已监听" else "未监听"}")
            LabeledValueRow("Daemon 状态", if (state.connected) "运行中 · v${status?.daemonVersion ?: "?"}" else "未连接")
            LabeledValueRow(
                "最后错误",
                state.lastError ?: status?.lastError?.let { ErrorMessages.zh(it.code, it.message) } ?: "无",
                valueColor = if (state.lastError != null || status?.lastError != null) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface,
            )
        }

        SectionCard(title = "输入隔离诊断", subtitle = "EVIOCGRAB 独占状态与各输入节点接管情况") {
            val status = state.status
            val isolation = status?.inputIsolation
            val report = state.report
            val controllerName = status?.activeDeviceName
                ?: report?.controllers?.firstOrNull()?.name
                ?: "—"
            LabeledValueRow("实体控制器", controllerName)
            LabeledValueRow("ControllerGroupId", isolation?.controllerGroupId ?: status?.selectedDevice ?: "—")
            LabeledValueRow("独占模式", isolation?.mode ?: "—")
            LabeledValueRow(
                "独占状态",
                isolation?.state ?: "IDLE",
                valueColor = when (isolation?.state) {
                    "ACTIVE" -> MaterialTheme.colorScheme.primary
                    "FAILED" -> MaterialTheme.colorScheme.error
                    else -> MaterialTheme.colorScheme.onSurface
                },
            )
            LabeledValueRow("需要独占节点", (isolation?.requiredNodes ?: 0).toString())
            LabeledValueRow("已独占节点", (isolation?.grabbedNodes ?: 0).toString())
            val failedNodes = isolation?.failedNodes.orEmpty()
            LabeledValueRow(
                "独占失败节点",
                if (failedNodes.isEmpty()) "无" else failedNodes.joinToString("；") { "${it.path}（errno=${it.errno}）" },
                valueColor = if (failedNodes.isNotEmpty()) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface,
            )
            val nodes = isolation?.nodes.orEmpty()
            if (nodes.isNotEmpty()) {
                Spacer(Modifier.height(4.dp))
                Text("节点 EVIOCGRAB 状态", style = MaterialTheme.typography.titleSmall)
                nodes.forEach { node ->
                    Text(
                        "${node.path}  ${node.state}${if (node.grabbed) " (GRABBED)" else ""}" +
                            if (node.error.isNotBlank()) "  ${node.error}" else "",
                        style = MonoStyle,
                        color = if (node.grabbed) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
            val audit = report?.inputAudit.orEmpty()
            if (audit.isNotEmpty()) {
                Spacer(Modifier.height(6.dp))
                Text("输入节点审计（★ 为需要独占的手柄输入节点）", style = MaterialTheme.typography.titleSmall)
                audit.forEach { node ->
                    val mark = if (node.selectedForGrab) "★" else "·"
                    Text(
                        "$mark ${node.eventPath} ${node.deviceName}\n   group=${node.controllerGroupId.ifBlank { "-" }}  " +
                            "grab=${node.grabState}  candidate=${node.gamepadCandidate}\n   sysfsParent=${node.sysfsParent.ifBlank { "-" }}",
                        style = MonoStyle,
                        color = if (node.selectedForGrab) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
        }

        SectionCard(title = "Android 原生手柄事件探针", subtitle = "验证独占是否真实屏蔽到达 Android 应用层的原始手柄事件") {
            LabeledValueRow("按键事件计数", "${probeState.keyEvents} 次")
            LabeledValueRow("摇杆/运动事件计数", "${probeState.motionEvents} 次")
            LabeledValueRow("最近事件", probeState.lastEvent.ifBlank { "无" })
            LabeledValueRow("虚拟键盘系统按键计数", "${probeState.systemKeyEvents} 次")
            LabeledValueRow("最近系统按键事件", probeState.lastSystemKeyEvent.ifBlank { "无" })
            Text(
                "原始手柄计数在独占映射运行时应保持为 0；观察模式或映射停止时操作/注入手柄，计数会增加。" +
                    "系统按键事件用于确认 BACK/HOME/VOLUME/POWER/SEARCH 等安卓原生按键已被 Android 正确分发。",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            TextButton(onClick = { NativeInputProbe.reset() }) { Text("重置计数") }
        }

        SectionCard(title = "后台运行诊断", subtitle = "Service / Heartbeat / WakeLock / 电源策略 / Daemon / 自动恢复（真实运行数据）") {
            val bg = state.background
            val svc = bg.service
            val hb = bg.heartbeat
            val wl = bg.wakeLock
            val power = state.power
            val daemon = bg.daemon
            val recovery = bg.recovery

            Text("Service 状态", style = MaterialTheme.typography.titleSmall)
            LabeledValueRow("前台服务", if (svc.isForeground) "运行中" else "未运行")
            LabeledValueRow("状态机状态", svc.state)
            LabeledValueRow("运行时长", formatDuration(svc.uptimeMs))
            LabeledValueRow("Service 重启次数", svc.restartCount.toString())
            LabeledValueRow("服务进程 PID", svc.pid.toString())
            LabeledValueRow("通知状态", svc.notificationState)
            LabeledValueRow("最近任务移除次数", svc.taskRemovedCount.toString())

            Spacer(Modifier.height(8.dp))
            Text("Heartbeat 状态", style = MaterialTheme.typography.titleSmall)
            LabeledValueRow("心跳 Owner", hb.owner)
            LabeledValueRow(
                "心跳状态",
                hb.state,
                valueColor = when (hb.state) {
                    "HEALTHY" -> MaterialTheme.colorScheme.primary
                    "FAILED" -> MaterialTheme.colorScheme.error
                    "DEGRADED", "RECONNECTING", "RECOVERING" -> MaterialTheme.colorScheme.tertiary
                    else -> MaterialTheme.colorScheme.onSurface
                },
            )
            LabeledValueRow("发送间隔 / 超时", "${hb.intervalMs} ms / ${hb.timeoutMs} ms")
            LabeledValueRow("成功 / 失败次数", "${hb.successCount} / ${hb.failureCount}")
            LabeledValueRow("连续失败次数", hb.consecutiveFailureCount.toString())
            LabeledValueRow("最后成功距今", if (hb.lastSuccessAgeMs >= 0) "${hb.lastSuccessAgeMs} ms" else "—")
            LabeledValueRow("最近心跳延迟", hb.lastLatencyMs?.let { "$it ms" } ?: "—")
            LabeledValueRow("Daemon 剩余租约", "${hb.daemonLeaseRemainingMs} ms")
            LabeledValueRow("心跳会话 / 序号", "${hb.sessionId ?: "—"} / ${hb.sequence}")
            if (!hb.lastErrorCode.isNullOrBlank()) {
                LabeledValueRow("最近心跳错误", "${hb.lastErrorCode} · ${hb.lastErrorMessage ?: ""}", valueColor = MaterialTheme.colorScheme.error)
            }

            Spacer(Modifier.height(8.dp))
            Text("WakeLock 状态", style = MaterialTheme.typography.titleSmall)
            LabeledValueRow("用户启用", if (state.settings.screenOffKeepAlive) "是" else "否")
            LabeledValueRow("是否请求", if (wl.requested) "是" else "否")
            LabeledValueRow("当前持有", if (wl.held) "是（${wl.tag}）" else "否", valueColor = if (wl.held) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface)
            LabeledValueRow("获取时间", wl.acquiredAtElapsedMs?.let { "${formatDuration(it)}（开机后）" } ?: "—")
            LabeledValueRow("释放时间", wl.releasedAtElapsedMs?.let { "${formatDuration(it)}（开机后）" } ?: "—")
            LabeledValueRow("累计持有时长", formatDuration(wl.totalHeldMs))
            if (!wl.lastError.isNullOrBlank()) {
                LabeledValueRow("WakeLock 错误", wl.lastError ?: "", valueColor = MaterialTheme.colorScheme.error)
            }

            Spacer(Modifier.height(8.dp))
            Text("电源状态", style = MaterialTheme.typography.titleSmall)
            LabeledValueRow("屏幕交互", if (power.interactive) "亮屏" else "熄屏 / 非交互")
            LabeledValueRow("Doze / Light Doze", "${if (power.deviceIdleMode) "是" else "否"} / ${if (power.lightIdleMode) "是" else "否"}")
            LabeledValueRow("省电模式", if (power.powerSaveMode) "已开启" else "未开启")
            LabeledValueRow(
                "电池优化白名单",
                if (state.batteryOptimizationIgnored) "已忽略电池优化" else "未加入白名单",
                valueColor = if (state.batteryOptimizationIgnored) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.tertiary,
            )
            LabeledValueRow(
                "Low Power Standby",
                when {
                    !power.lowPowerStandbySupported -> "不支持（Android 13+）"
                    power.lowPowerStandbyEnabled && power.exemptFromLowPowerStandby -> "已开启（已豁免）"
                    power.lowPowerStandbyEnabled -> "已开启（未豁免，可能忽略 WakeLock）"
                    else -> "未开启"
                },
                valueColor = if (power.wakeLockMayBeIgnored) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface,
            )
            LabeledValueRow("厂商后台限制提示", "见设置页厂商引导（${power.manufacturer.ifBlank { "未知" }}）")
            if (power.warnings.isNotEmpty()) {
                Spacer(Modifier.height(4.dp))
                power.warnings.forEach { warning ->
                    Text("• $warning", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.tertiary)
                }
            }

            Spacer(Modifier.height(8.dp))
            Text("Daemon 状态", style = MaterialTheme.typography.titleSmall)
            LabeledValueRow("进程存在 / Socket", "${if (daemon.running) "是" else "否"} / ${if (daemon.ipcConnected) "已连接" else "未连接"}")
            LabeledValueRow("映射状态 / 独占", "${daemon.mappingState} / ${if (daemon.exclusiveInputActive) "ACTIVE" else "未启用"}")
            LabeledValueRow("虚拟键盘 / 鼠标", "${if (daemon.uinputKeyboard) "就绪" else "未就绪"} / ${if (daemon.uinputMouse) "就绪" else "未就绪"}")
            LabeledValueRow("Daemon 会话", daemon.sessionId ?: "—")
            LabeledValueRow("Daemon 租约剩余", "${daemon.leaseRemainingMs} ms")
            LabeledValueRow("心跳接受 / 拒绝", "${daemon.heartbeatAcceptedCount} / ${daemon.heartbeatRejectedCount}")
            if (!daemon.lastStopReason.isNullOrBlank()) {
                LabeledValueRow("最近停止原因", "${daemon.lastStopReason}（${daemon.lastStopCode ?: "-"}）")
            }

            Spacer(Modifier.height(8.dp))
            Text("自动恢复", style = MaterialTheme.typography.titleSmall)
            LabeledValueRow("重连次数 / 完整重启次数", "${recovery.reconnectCount} / ${recovery.restartCount}")
            LabeledValueRow("5 分钟窗口内重启", "${recovery.restartsInWindow} / ${recovery.maxFullRestarts}")
            LabeledValueRow("退避序列", recovery.reconnectDelaysMs.joinToString("/") { "${it / 1000}s" })
            LabeledValueRow("最近恢复结果", recovery.lastOutcome ?: "—")
            if (!recovery.lastErrorCode.isNullOrBlank()) {
                LabeledValueRow("最近恢复错误", "${recovery.lastErrorCode} · ${recovery.lastErrorMessage ?: ""}", valueColor = MaterialTheme.colorScheme.error)
            }
            if (!bg.error?.message.isNullOrBlank()) {
                LabeledValueRow("当前后台错误", "${bg.error?.code} · ${bg.error?.message}（${bg.error?.recoveryResult ?: "-"}）", valueColor = MaterialTheme.colorScheme.error)
            }
        }

        SectionCard(title = "全局设置") {
            Text(
                "普通映射始终强制使用 EVIOCGRAB 独占输入（全有或全无），独占失败会取消映射并保留实体手柄原始输入；" +
                    "观察模式仅在「手柄测试」页手动使用，不屏蔽原始输入。",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Spacer(Modifier.height(6.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Button(onClick = {
                    val clipboard = context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
                    clipboard.setPrimaryClip(ClipData.newPlainText("JoyBridge Diagnostics", viewModel.buildReportText()))
                }, modifier = Modifier.weight(1f)) { Text("复制诊断报告") }
                OutlinedButton(onClick = { MappingService.stopService(context) }, modifier = Modifier.weight(1f)) {
                    Text("停止服务")
                }
            }
            Spacer(Modifier.height(6.dp))
            OutlinedButton(onClick = { onNavigate("settings") }, modifier = Modifier.fillMaxWidth()) {
                Text("后台运行与待机设置")
            }
        }

        SectionCard(
            title = "最近诊断日志",
            subtitle = "Native Daemon 日志（最近 ${state.logs.size} 条）",
            trailing = {
                TextButton(onClick = { showDaemonLog = true }) { Text("Daemon 输出") }
            },
        ) {
            if (state.logs.isEmpty()) {
                EmptyHint(if (state.daemonLogTail.isNotBlank()) "Daemon 已启动但暂无日志接口数据，点击「Daemon 输出」查看" else "暂无日志")
            } else {
                state.logs.takeLast(25).reversed().forEach { entry ->
                    Text(
                        "${entry.level} [${entry.module}] ${entry.message}",
                        style = MonoStyle,
                        color = when (entry.level) {
                            "ERROR" -> MaterialTheme.colorScheme.error
                            "WARN" -> MaterialTheme.colorScheme.tertiary
                            else -> MaterialTheme.colorScheme.onSurfaceVariant
                        },
                    )
                }
                if (state.logs.size > 25) {
                    TextButton(onClick = { showLogs = true }) { Text("查看全部 ${state.logs.size} 条") }
                }
            }
        }
        Spacer(Modifier.height(8.dp))
    }

    if (showDaemonLog || showLogs) {
        val title = if (showLogs) "Daemon 日志" else "Daemon 标准输出"
        val text = if (showLogs) {
            state.logs.joinToString("\n") { it.formatted.ifBlank { "${it.level} [${it.module}] ${it.message}" } }
        } else {
            state.daemonLogTail.ifBlank { "（暂无输出）" }
        }
        androidx.compose.material3.AlertDialog(
            onDismissRequest = {
                showDaemonLog = false
                showLogs = false
            },
            title = { Text(title) },
            text = {
                Text(
                    text,
                    style = MonoStyle,
                    modifier = Modifier.height(420.dp).verticalScroll(rememberScrollState()),
                )
            },
            confirmButton = {
                TextButton(onClick = {
                    showDaemonLog = false
                    showLogs = false
                }) { Text("关闭") }
            },
        )
    }
}

private fun formatDuration(ms: Long): String {
    if (ms <= 0) return "0 秒"
    val totalSeconds = ms / 1000
    val hours = totalSeconds / 3600
    val minutes = (totalSeconds % 3600) / 60
    val seconds = totalSeconds % 60
    return when {
        hours > 0 -> "${hours} 小时 ${minutes} 分 ${seconds} 秒"
        minutes > 0 -> "${minutes} 分 ${seconds} 秒"
        else -> "${seconds} 秒"
    }
}
