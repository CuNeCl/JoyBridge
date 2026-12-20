package com.joybridge.service

import com.joybridge.data.datastore.SettingsRepository
import com.joybridge.domain.model.CalibrationResponse
import com.joybridge.domain.model.ControllerDeviceDto
import com.joybridge.domain.model.DaemonStatus
import com.joybridge.domain.model.DiagnosticsReportDto
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.domain.model.HeartbeatAck
import com.joybridge.domain.model.InputStateDto
import com.joybridge.domain.model.LogEntryDto
import com.joybridge.domain.model.ProfileDto
import com.joybridge.domain.model.RawEventDto
import com.joybridge.ipc.DaemonClient
import com.joybridge.ipc.DaemonEvent
import com.joybridge.ipc.DaemonIpcException
import com.joybridge.root.DaemonController
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch

/**
 * 应用进程内的 Daemon 连接状态中心：持有 IPC 客户端、运行状态、设备列表与实时输入状态。
 * Service 与 ViewModel 共享同一实例。
 */
class DaemonConnectionManager(
    private val scope: CoroutineScope,
    val client: DaemonClient,
    private val controller: DaemonController,
    private val settingsRepository: SettingsRepository,
) {
    val events: SharedFlow<DaemonEvent> get() = client.events
    val connected: StateFlow<Boolean> get() = client.connected

    private val _status = MutableStateFlow<DaemonStatus?>(null)
    val status: StateFlow<DaemonStatus?> = _status

    private val _devices = MutableStateFlow<List<ControllerDeviceDto>>(emptyList())
    val devices: StateFlow<List<ControllerDeviceDto>> = _devices

    private val _inputState = MutableStateFlow<InputStateDto?>(null)
    val inputState: StateFlow<InputStateDto?> = _inputState

    private val _lastError = MutableStateFlow<String?>(null)
    val lastError: StateFlow<String?> = _lastError

    private val _serviceRunning = MutableStateFlow(false)
    val serviceRunning: StateFlow<Boolean> = _serviceRunning

    private val _busy = MutableStateFlow(false)
    val busy: StateFlow<Boolean> = _busy

    init {
        scope.launch {
            client.events.collect { event -> handleEvent(event) }
        }
        scope.launch {
            client.connected.collectLatest { isConnected ->
                if (!isConnected) {
                    _status.value = null
                    _inputState.value = null
                }
            }
        }
    }

    private suspend fun handleEvent(event: DaemonEvent) {
        when (event) {
            is DaemonEvent.InputStateChanged -> _inputState.value = event.state
            is DaemonEvent.MappingStarted -> {
                _status.value = event.status
                refreshDevicesQuietly()
            }
            is DaemonEvent.MappingStopped -> refreshStatusQuietly()
            is DaemonEvent.ProfileChanged -> refreshStatusQuietly()
            is DaemonEvent.DeviceConnected, is DaemonEvent.DeviceDisconnected -> {
                refreshStatusQuietly()
                refreshDevicesQuietly()
            }
            is DaemonEvent.EngineError -> {
                _lastError.value = ErrorMessages.zh(event.code, event.message)
                refreshStatusQuietly()
            }
            else -> Unit
        }
    }

    private suspend fun refreshStatusQuietly() {
        runCatching { client.getStatus().getOrNull()?.let { _status.value = it } }
    }

    private suspend fun refreshDevicesQuietly() {
        runCatching { client.listDevices().getOrNull()?.let { _devices.value = it.devices } }
    }

    fun setServiceRunning(running: Boolean) {
        _serviceRunning.value = running
    }

    fun updateLastError(message: String?) {
        _lastError.value = message
    }

    fun clearLastError() {
        _lastError.value = null
    }

    suspend fun refreshStatus(): Result<DaemonStatus> {
        val result = client.getStatus()
        result.onSuccess { _status.value = it }
        return result
    }

    suspend fun refreshDevices(): Result<List<ControllerDeviceDto>> {
        val result = client.listDevices()
        result.onSuccess { _devices.value = it.devices }
        return result.map { it.devices }
    }

    /** 确保 Root Daemon 已部署、启动并连接成功。 */
    suspend fun ensureConnected(): Result<Unit> = runCatching {
        _busy.value = true
        try {
            controller.ensureRunning().getOrThrow()
            client.getStatus().getOrThrow().let { _status.value = it }
            client.listDevices().getOrThrow().let { _devices.value = it.devices }
            _lastError.value = null
        } finally {
            _busy.value = false
        }
    }

    suspend fun loadProfile(profile: ProfileDto, save: Boolean = false): Result<DaemonStatus> =
        client.loadProfile(profile, save).onSuccess { _status.value = it }.onFailure { reportIpcFailure(it) }

    /**
     * 普通映射始终请求 EVIOCGRAB 独占输入（Daemon 侧也会强制独占，不会降级为非独占）。
     * sessionId 用于 Daemon 侧会话归属校验；leaseMs 默认 45 秒（Service 心跳 5 秒一次）。
     */
    suspend fun startMapping(
        leaseMs: Long = BackgroundConfig.DAEMON_LEASE_MS,
        sessionId: String? = null,
    ): Result<DaemonStatus> {
        return client.startMapping(observe = false, exclusive = true, leaseMs = leaseMs, sessionId = sessionId)
            .onSuccess { _status.value = it }
            .onFailure { error ->
                reportIpcFailure(error)
                // 拉取 Daemon 的 FAILED 隔离详情，供 UI 展示失败节点
                runCatching { client.getStatus().getOrNull()?.let { _status.value = it } }
            }
    }

    suspend fun startObserve(
        leaseMs: Long = BackgroundConfig.DAEMON_LEASE_MS,
        sessionId: String? = null,
    ): Result<DaemonStatus> =
        client.startMapping(observe = true, exclusive = false, leaseMs = leaseMs, sessionId = sessionId)
            .onSuccess { _status.value = it }
            .onFailure { reportIpcFailure(it) }

    suspend fun stopMapping(): Result<DaemonStatus> =
        client.stopMapping().onSuccess { _status.value = it }.onFailure { reportIpcFailure(it) }

    suspend fun emergencyStop(): Result<DaemonStatus> =
        client.emergencyStop().onSuccess { _status.value = it }.onFailure { reportIpcFailure(it) }

    suspend fun selectDevice(groupId: String): Result<DaemonStatus> =
        client.selectDevice(groupId).onSuccess { _status.value = it; refreshDevicesQuietly() }

    /** 仅由 MappingService 的 HeartbeatManager 调用；UI 不得直接发送心跳。 */
    suspend fun sendHeartbeat(
        sessionId: String,
        sequence: Long,
        heartbeatType: String = BackgroundConfig.HEARTBEAT_TYPE,
        resetSequence: Boolean = false,
    ): Result<HeartbeatAck> = client.heartbeat(sessionId, sequence, heartbeatType, resetSequence)

    fun updateStatusFromDaemon(status: DaemonStatus) {
        _status.value = status
    }

    suspend fun shutdownDaemon(): Result<Unit> = runCatching { controller.stopDaemon().getOrThrow() }

    suspend fun setSensitivityLive(value: Float): Result<Unit> =
        client.setSensitivity(value).map { }.onFailure { reportIpcFailure(it) }

    suspend fun setDeadzoneLive(value: Float): Result<Unit> =
        client.setDeadzone(value).map { }.onFailure { reportIpcFailure(it) }

    suspend fun startCalibration(): Result<Unit> =
        client.startCalibration().map { }.onFailure { reportIpcFailure(it) }

    suspend fun stopCalibration(): Result<CalibrationResponse> =
        client.stopCalibration().onFailure { reportIpcFailure(it) }

    suspend fun getDiagnostics(): Result<DiagnosticsReportDto> = client.getDiagnostics()

    suspend fun getLogs(limit: Int = 100): Result<List<LogEntryDto>> = client.getLogs(limit)

    suspend fun getInputState(): Result<InputStateDto> = client.getInputState()

    suspend fun getRawEvents(limit: Int = 50): Result<List<RawEventDto>> = client.getRawEvents(limit)

    private fun reportIpcFailure(error: Throwable) {
        val code = (error as? DaemonIpcException)?.code
        _lastError.value = ErrorMessages.zh(code, error.message)
    }
}
