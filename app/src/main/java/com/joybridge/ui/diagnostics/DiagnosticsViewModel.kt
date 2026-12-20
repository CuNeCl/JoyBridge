package com.joybridge.ui.diagnostics

import android.os.Build
import android.os.SystemClock
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.joybridge.data.datastore.AppSettings
import com.joybridge.di.AppContainer
import com.joybridge.diagnostics.BackgroundDiagnosticsSnapshot
import com.joybridge.diagnostics.PowerDiagnostics
import com.joybridge.domain.model.DaemonStatus
import com.joybridge.domain.model.DiagnosticsReportDto
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.domain.model.LogEntryDto
import com.joybridge.root.RootState
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

data class DiagnosticsUiState(
    val loading: Boolean = false,
    val rootState: RootState? = null,
    val report: DiagnosticsReportDto? = null,
    val logs: List<LogEntryDto> = emptyList(),
    val daemonLogTail: String = "",
    val selinuxContexts: String = "",
    val avcLog: String = "",
    val connected: Boolean = false,
    val status: DaemonStatus? = null,
    val settings: AppSettings = AppSettings(),
    val background: BackgroundDiagnosticsSnapshot = BackgroundDiagnosticsSnapshot(),
    val power: PowerDiagnostics = PowerDiagnostics(),
    val batteryOptimizationIgnored: Boolean = false,
    val lastError: String? = null,
)

class DiagnosticsViewModel(private val container: AppContainer) : ViewModel() {
    private val cm = container.connectionManager
    private val _uiState = MutableStateFlow(DiagnosticsUiState())
    val uiState: StateFlow<DiagnosticsUiState> = _uiState

    init {
        viewModelScope.launch {
            container.settingsRepository.settings.collect { settings ->
                _uiState.update { it.copy(settings = settings) }
            }
        }
        viewModelScope.launch {
            cm.connected.collect { connected -> _uiState.update { it.copy(connected = connected) } }
        }
        viewModelScope.launch {
            cm.status.collect { status -> _uiState.update { it.copy(status = status) } }
        }
        viewModelScope.launch {
            container.backgroundStatus.snapshot.collect { snapshot ->
                _uiState.update { it.copy(background = snapshot) }
            }
        }
        refreshPower()
    }

    fun refreshPower() {
        val power = container.powerStateMonitor.snapshot(SystemClock.elapsedRealtime())
        val ignored = container.batteryOptimizationManager.isIgnoringBatteryOptimizations()
        _uiState.update { state ->
            state.copy(
                power = power,
                batteryOptimizationIgnored = ignored,
                background = state.background.copy(power = power),
            )
        }
    }

    fun refresh() {
        viewModelScope.launch {
            _uiState.update { it.copy(loading = true) }
            val root = container.rootManager.detect()
            val report = if (cm.connected.value) cm.getDiagnostics().getOrNull() else null
            val logs = if (cm.connected.value) cm.getLogs(120).getOrNull() ?: emptyList() else emptyList()
            val daemonTail = runCatching { container.daemonController.readDaemonLogTail(80) }.getOrDefault("")
            val contexts = runCatching { container.rootManager.readSelinuxContexts() }.getOrDefault("")
            val avc = runCatching { container.rootManager.readRecentAvc() }.getOrDefault("")
            val power = container.powerStateMonitor.snapshot(SystemClock.elapsedRealtime())
            val ignored = container.batteryOptimizationManager.isIgnoringBatteryOptimizations()
            _uiState.update {
                it.copy(
                    loading = false,
                    rootState = root,
                    report = report,
                    logs = logs,
                    daemonLogTail = daemonTail,
                    selinuxContexts = contexts,
                    avcLog = avc,
                    power = power,
                    batteryOptimizationIgnored = ignored,
                    background = it.background.copy(power = power),
                    lastError = cm.lastError.value,
                )
            }
        }
    }

    fun buildReportText(): String {
        val state = _uiState.value
        val report = state.report
        val root = state.rootState
        val status = state.status
        val background = state.background.copy(power = state.power)
        return buildString {
            appendLine("JoyBridge 诊断报告")
            appendLine("Android 版本: ${Build.VERSION.RELEASE} (SDK ${Build.VERSION.SDK_INT})")
            appendLine("设备型号: ${Build.MANUFACTURER} ${Build.MODEL}")
            appendLine("ABI: ${Build.SUPPORTED_ABIS.joinToString(", ")}")
            appendLine("内核: ${report?.kernel ?: "未获取（Daemon 未运行）"}")
            appendLine("架构: ${report?.architecture ?: "未知"}")
            appendLine("Root: ${if (root?.available == true) "可用 · ${root.backendDisplayName} (uid=0)" else "不可用 · ${root?.error ?: "未知"}"}")
            appendLine("SELinux: ${root?.selinux ?: "Unknown"}")
            appendLine("Daemon: ${if (state.connected) "运行中 v${status?.daemonVersion ?: "?"} (mapping=${status?.mappingActive == true}, observe=${status?.observeOnly == true}, session=${status?.sessionId ?: "-"}, leaseRemainingMs=${status?.leaseRemainingMs ?: 0})" else "未连接"}")
            appendLine("uinput: ${if (report != null) "存在=${report.uinput.exists}, 可访问=${report.uinput.accessible}, 键盘=${report.uinput.keyboard}, 鼠标=${report.uinput.mouse}" else "未获取"}")
            appendLine("evdev 设备数: ${report?.inputDevices?.size ?: 0}")
            appendLine("已识别手柄: ${report?.controllers?.joinToString("; ") { "${it.name}(${ErrorMessages.transportName(it.transport)})" } ?: "无"}")
            appendLine("Socket: @${report?.socket?.name ?: "joybridge-daemon-v1"} daemonRunning=${report?.socket?.daemonRunning ?: false}")
            appendLine("电池优化白名单: ${if (state.batteryOptimizationIgnored) "已忽略" else "未加入"}")
            appendLine("最近错误: ${state.lastError ?: status?.lastError?.let { ErrorMessages.zh(it.code, it.message) } ?: "无"}")
            appendLine("SELinux 上下文:")
            appendLine(state.selinuxContexts.ifBlank { "  (未获取)" })
            if (state.avcLog.isNotBlank()) {
                appendLine("最近 AVC 拒绝:")
                appendLine(state.avcLog)
            }
            appendLine("后台运行诊断 JSON:")
            appendLine(background.toJson())
        }
    }
}
