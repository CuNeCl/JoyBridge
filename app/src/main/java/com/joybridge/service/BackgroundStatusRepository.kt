package com.joybridge.service

import com.joybridge.diagnostics.BackgroundDiagnosticsSnapshot
import com.joybridge.diagnostics.BackgroundError
import com.joybridge.diagnostics.DaemonDiagnostics
import com.joybridge.diagnostics.HeartbeatDiagnostics
import com.joybridge.diagnostics.PowerDiagnostics
import com.joybridge.diagnostics.RecoveryDiagnostics
import com.joybridge.diagnostics.ServiceDiagnostics
import com.joybridge.diagnostics.WakeLockDiagnostics
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/**
 * 后台运行状态中心：MappingService 是唯一写入者，UI 只订阅读取（只读解耦）。
 * 所有数据来自 Service/HeartbeatManager/WakeLockManager/PowerStateMonitor/DaemonRecoveryManager 的真实状态。
 */
class BackgroundStatusRepository {
    private val _serviceState = MutableStateFlow(ServiceState.STOPPED)
    val serviceState: StateFlow<ServiceState> = _serviceState

    private val _service = MutableStateFlow(ServiceDiagnostics())
    val service: StateFlow<ServiceDiagnostics> = _service

    private val _heartbeat = MutableStateFlow(HeartbeatDiagnostics())
    val heartbeat: StateFlow<HeartbeatDiagnostics> = _heartbeat

    private val _daemon = MutableStateFlow(DaemonDiagnostics())
    val daemon: StateFlow<DaemonDiagnostics> = _daemon

    private val _wakeLock = MutableStateFlow(WakeLockDiagnostics())
    val wakeLock: StateFlow<WakeLockDiagnostics> = _wakeLock

    private val _power = MutableStateFlow(PowerDiagnostics())
    val power: StateFlow<PowerDiagnostics> = _power

    private val _recovery = MutableStateFlow(RecoveryDiagnostics())
    val recovery: StateFlow<RecoveryDiagnostics> = _recovery

    private val _error = MutableStateFlow<BackgroundError?>(null)
    val error: StateFlow<BackgroundError?> = _error

    private val _snapshot = MutableStateFlow(BackgroundDiagnosticsSnapshot())
    val snapshot: StateFlow<BackgroundDiagnosticsSnapshot> = _snapshot

    fun updateServiceState(state: ServiceState) {
        _serviceState.value = state
    }

    fun updateService(diagnostics: ServiceDiagnostics) {
        _service.value = diagnostics
    }

    fun updateHeartbeat(diagnostics: HeartbeatDiagnostics) {
        _heartbeat.value = diagnostics
    }

    fun updateDaemon(diagnostics: DaemonDiagnostics) {
        _daemon.value = diagnostics
    }

    fun updateWakeLock(diagnostics: WakeLockDiagnostics) {
        _wakeLock.value = diagnostics
    }

    fun updatePower(diagnostics: PowerDiagnostics) {
        _power.value = diagnostics
    }

    fun updateRecovery(diagnostics: RecoveryDiagnostics) {
        _recovery.value = diagnostics
    }

    fun updateError(error: BackgroundError?) {
        _error.value = error
    }

    fun updateSnapshot(snapshot: BackgroundDiagnosticsSnapshot) {
        _snapshot.value = snapshot
    }

    fun updatePowerSnapshotOnly(diagnostics: PowerDiagnostics) {
        _power.value = diagnostics
        _snapshot.value = _snapshot.value.copy(power = diagnostics)
    }
}
