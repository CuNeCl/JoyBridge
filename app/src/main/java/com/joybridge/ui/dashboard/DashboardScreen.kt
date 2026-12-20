package com.joybridge.ui.dashboard

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.BugReport
import androidx.compose.material.icons.filled.Mouse
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Stop
import androidx.compose.material.icons.filled.Warning
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.service.MappingService
import com.joybridge.ui.components.ButtonRow
import com.joybridge.ui.components.LabeledValueRow
import com.joybridge.ui.components.SectionCard
import com.joybridge.ui.components.StatusDot
import com.joybridge.ui.components.StatusPill

@Composable
fun DashboardScreen(
    container: AppContainer,
    onNavigate: (String) -> Unit,
    viewModel: DashboardViewModel = viewModel { DashboardViewModel(container) },
) {
    val state by viewModel.uiState.collectAsStateWithLifecycle()
    val context = LocalContext.current
    val status = state.status
    val mappingActive = status?.mappingActive == true
    val observeOnly = status?.observeOnly == true
    val errorMessage = viewModel.lastErrorMessage(state)

    LaunchedEffect(Unit) { viewModel.refreshAll() }

    val green = Color(0xFF16A34A)
    val red = MaterialTheme.colorScheme.error
    val amber = Color(0xFFD97706)
    val isolation = status?.inputIsolation
    val isolationFailed = status?.mappingState == "FAILED" || isolation?.isFailed == true
    val mappingStateText = when {
        status == null -> "映射已停止 · 实体手柄原生输入正常"
        status.mappingState == "STARTING" -> "正在建立手柄独占…"
        observeOnly && mappingActive -> "手柄测试中（观察模式，不屏蔽原始输入）"
        mappingActive && isolation?.isExclusiveActive == true -> "映射运行中 · 独占输入已启用"
        isolationFailed -> "无法启用独占输入"
        status.mappingState == "STOPPED" -> "映射已停止 · 实体手柄原生输入正常"
        else -> "待机"
    }
    val mappingStateColor = when {
        mappingActive && isolation?.isExclusiveActive == true -> green
        observeOnly && mappingActive -> amber
        isolationFailed -> red
        else -> MaterialTheme.colorScheme.onSurface
    }
    val isolationText = when {
        isolation == null -> "—"
        isolation.mode == "OBSERVE" && mappingActive -> "观察模式：不屏蔽实体手柄原生输入"
        isolation.isExclusiveActive ->
            "已屏蔽实体手柄原生输入 · 已接管 ${isolation.grabbedNodes} / ${isolation.requiredNodes} 个输入节点"
        isolation.isFailed -> {
            val failed = isolation.failedNodes.joinToString("；") { "${it.path}（errno=${it.errno}）" }
            "独占失败：${failed.ifBlank { "未知节点" }}"
        }
        else -> "未启用（映射未运行，实体手柄原生输入正常）"
    }
    val isolationColor = when {
        isolation?.isExclusiveActive == true -> green
        isolation?.isFailed == true -> red
        else -> MaterialTheme.colorScheme.onSurface
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(PaddingValues(horizontal = 16.dp, vertical = 12.dp)),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        SectionCard(
            title = "运行状态",
            subtitle = "底层 Native 映射引擎与 Root 服务",
            trailing = {
                IconButton(onClick = { viewModel.refreshAll() }) {
                    Icon(Icons.Default.Refresh, contentDescription = "刷新")
                }
            },
        ) {
            val rootState = state.rootState
            val rootAvailable = rootState?.available == true
            LabeledValueRow(
                label = "Root 状态",
                value = when {
                    state.rootChecking -> "检测中…"
                    rootAvailable -> "可用 · ${rootState?.backendDisplayName}（uid=0）"
                    else -> rootState?.error ?: "未检测到 Root 权限"
                },
                valueColor = if (rootAvailable) green else red,
                trailing = { StatusDot(if (rootAvailable) green else red) },
            )
            LabeledValueRow(
                label = "Daemon 状态",
                value = if (state.connected && status != null) "运行中 · v${status.daemonVersion}" else "未连接（开始映射时自动启动）",
                valueColor = if (state.connected) green else MaterialTheme.colorScheme.onSurfaceVariant,
                trailing = { StatusDot(if (state.connected) green else MaterialTheme.colorScheme.outline) },
            )
            LabeledValueRow(
                label = "当前手柄",
                value = state.activeDeviceName ?: "未连接手柄",
            )
            LabeledValueRow(
                label = "连接方式",
                value = state.activeDeviceTransport?.let { ErrorMessages.transportName(it) } ?: "—",
            )
            LabeledValueRow(
                label = "当前配置",
                value = status?.profileName ?: state.selectedProfileName ?: "未选择配置",
                trailing = {
                    if (state.selectedProfileMappingCount > 0) {
                        StatusPill("${state.selectedProfileMappingCount} 条映射", MaterialTheme.colorScheme.primary)
                    }
                },
            )
            LabeledValueRow(
                label = "映射状态",
                value = mappingStateText,
                valueColor = mappingStateColor,
            )
            LabeledValueRow(
                label = "独占状态",
                value = isolationText,
                valueColor = isolationColor,
            )
            LabeledValueRow(
                label = "引擎状态",
                value = when {
                    status == null -> "—"
                    status.uinput.keyboard && status.uinput.mouse -> "虚拟键盘 / 虚拟鼠标就绪"
                    status.uinput.keyboard -> "仅虚拟键盘就绪，虚拟鼠标异常"
                    else -> "虚拟输入设备未就绪"
                },
                valueColor = if (status?.uinput?.keyboard == true && status.uinput.mouse) green else amber,
            )
            LabeledValueRow(
                label = "最近错误",
                value = errorMessage ?: "无",
                valueColor = if (errorMessage != null) red else MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }

        if (isolationFailed) {
            Card(
                modifier = Modifier.fillMaxWidth(),
                colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.errorContainer),
            ) {
                Column(modifier = Modifier.padding(16.dp)) {
                    Text(
                        "无法启用独占输入",
                        style = MaterialTheme.typography.titleMedium,
                        color = MaterialTheme.colorScheme.onErrorContainer,
                    )
                    Spacer(Modifier.height(4.dp))
                    Text(
                        "部分手柄输入节点无法被接管。映射已取消，实体手柄原始输入未被屏蔽。",
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onErrorContainer,
                    )
                    isolation?.failedNodes?.forEach { node ->
                        Spacer(Modifier.height(4.dp))
                        Text(
                            "• ${node.path}：errno=${node.errno} ${node.error}",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onErrorContainer,
                        )
                    }
                }
            }
        }

        SectionCard(title = "主要操作", subtitle = "开始映射后无需保持 JoyBridge 在前台") {
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                if (mappingActive && !observeOnly) {
                    Button(
                        onClick = { MappingService.stopMapping(context) },
                        modifier = Modifier.weight(1f).height(48.dp),
                    ) {
                        Icon(Icons.Default.Stop, contentDescription = null, modifier = Modifier.size(18.dp))
                        Spacer(Modifier.width(6.dp))
                        Text("停止映射")
                    }
                } else {
                    Button(
                        onClick = { MappingService.startMapping(context) },
                        enabled = !state.busy,
                        modifier = Modifier.weight(1f).height(48.dp),
                    ) {
                        Icon(Icons.Default.PlayArrow, contentDescription = null, modifier = Modifier.size(20.dp))
                        Spacer(Modifier.width(6.dp))
                        Text(
                            when {
                                state.busy -> "正在启动…"
                                state.connected -> "开始映射"
                                else -> "启动并开始映射"
                            },
                        )
                    }
                }
                OutlinedButton(
                    onClick = { onNavigate("profiles") },
                    modifier = Modifier.weight(1f).height(48.dp),
                ) {
                    Text("选择配置")
                }
            }
            Spacer(Modifier.height(8.dp))
            Text(
                "普通映射始终使用 EVIOCGRAB 独占输入并屏蔽实体手柄原生输入；观察模式仅用于「手柄测试」页。",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Spacer(Modifier.height(10.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                FilledTonalButton(
                    onClick = { onNavigate("controller") },
                    modifier = Modifier.weight(1f).height(46.dp),
                ) {
                    Text("手柄测试")
                }
                FilledTonalButton(
                    onClick = { onNavigate("devices") },
                    modifier = Modifier.weight(1f).height(46.dp),
                ) {
                    Text("设备列表")
                }
            }
            Spacer(Modifier.height(10.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                OutlinedButton(
                    onClick = { onNavigate("mouse") },
                    modifier = Modifier.weight(1f).height(44.dp),
                ) {
                    Icon(Icons.Default.Mouse, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(6.dp))
                    Text("鼠标设置")
                }
                OutlinedButton(
                    onClick = { onNavigate("diagnostics") },
                    modifier = Modifier.weight(1f).height(44.dp),
                ) {
                    Icon(Icons.Default.BugReport, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(6.dp))
                    Text("诊断")
                }
            }
            Spacer(Modifier.height(10.dp))
            OutlinedButton(
                onClick = { onNavigate("settings") },
                modifier = Modifier.fillMaxWidth().height(44.dp),
            ) {
                Text("后台运行与待机设置")
            }
            Spacer(Modifier.height(14.dp))
            Button(
                onClick = { MappingService.emergencyStop(context) },
                modifier = Modifier.fillMaxWidth().height(50.dp),
                colors = ButtonDefaults.buttonColors(containerColor = red, contentColor = Color.White),
            ) {
                Icon(Icons.Default.Warning, contentDescription = null, modifier = Modifier.size(20.dp))
                Spacer(Modifier.width(8.dp))
                Text("紧急停止（立即释放所有虚拟按键）", fontWeight = FontWeight.SemiBold)
            }
        }

        if (!state.connected) {
            SectionCard(title = "首次使用提示") {
                Text(
                    "1. 确保设备已获取 Root 权限，并在 Root 管理器中授权 JoyBridge。\n" +
                        "2. 通过蓝牙或 USB 连接手柄。\n" +
                        "3. 点击「启动并开始映射」，应用会自动部署并启动 Native Daemon。\n" +
                        "4. 如需体验按键与摇杆，可先进入「手柄测试」进行观察模式测试。",
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
        Spacer(Modifier.height(8.dp))
    }
}
