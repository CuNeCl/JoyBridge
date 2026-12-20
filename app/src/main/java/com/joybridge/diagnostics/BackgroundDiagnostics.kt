package com.joybridge.diagnostics

import kotlinx.serialization.Serializable
import kotlinx.serialization.encodeToString
import kotlinx.serialization.json.Json

/** 后台运行诊断数据结构：全部字段来自真实运行状态，不允许硬编码伪造。 */
@Serializable
data class ServiceDiagnostics(
    val state: String = "STOPPED",
    val isForeground: Boolean = false,
    val isStarted: Boolean = false,
    val isDestroyed: Boolean = false,
    val restartCount: Int = 0,
    val startedAtElapsedMs: Long = 0,
    val uptimeMs: Long = 0,
    val pid: Int = 0,
    val notificationState: String = "STOPPED",
    val taskRemovedCount: Int = 0,
    val invalidTransitionCount: Int = 0,
)

@Serializable
data class HeartbeatDiagnostics(
    val owner: String = "MappingService",
    val state: String = "IDLE",
    val sessionId: String? = null,
    val intervalMs: Long = 5000,
    val timeoutMs: Long = 45000,
    val sequence: Long = 0,
    val successCount: Long = 0,
    val failureCount: Long = 0,
    val consecutiveFailureCount: Int = 0,
    val lastSentAtElapsedMs: Long? = null,
    val lastSuccessAtElapsedMs: Long? = null,
    val lastSuccessAgeMs: Long = -1,
    val lastLatencyMs: Long? = null,
    val lastErrorCode: String? = null,
    val lastErrorMessage: String? = null,
    val daemonLeaseRemainingMs: Long = 0,
    val daemonMappingActive: Boolean = false,
    val lastAckSequence: Long = 0,
)

@Serializable
data class DaemonDiagnostics(
    val running: Boolean = false,
    val ipcConnected: Boolean = false,
    val mappingActive: Boolean = false,
    val mappingState: String = "STOPPED",
    val exclusiveInputActive: Boolean = false,
    val sessionId: String? = null,
    val leaseRemainingMs: Long = 0,
    val heartbeatAcceptedCount: Long = 0,
    val heartbeatRejectedCount: Long = 0,
    val uinputKeyboard: Boolean = false,
    val uinputMouse: Boolean = false,
    val activeDeviceName: String? = null,
    val profileName: String? = null,
    val daemonUptimeMs: Long = 0,
    val lastStopReason: String? = null,
    val lastStopCode: String? = null,
)

@Serializable
data class WakeLockDiagnostics(
    val requested: Boolean = false,
    val held: Boolean = false,
    val tag: String = "JoyBridge:MappingCpu",
    val acquiredAtElapsedMs: Long? = null,
    val releasedAtElapsedMs: Long? = null,
    val totalHeldMs: Long = 0,
    val holdCount: Int = 0,
    val releaseCount: Int = 0,
    val lastError: String? = null,
)

@Serializable
data class PowerDiagnostics(
    val interactive: Boolean = true,
    val powerSaveMode: Boolean = false,
    val deviceIdleMode: Boolean = false,
    val lightIdleMode: Boolean = false,
    val lowPowerStandbySupported: Boolean = false,
    val lowPowerStandbyEnabled: Boolean = false,
    val lowPowerStandbyExemptSupported: Boolean = false,
    val exemptFromLowPowerStandby: Boolean = false,
    val batteryOptimizationIgnored: Boolean = false,
    val keyguardLocked: Boolean = false,
    val manufacturer: String = "",
    val brand: String = "",
    val model: String = "",
    val sdkInt: Int = 0,
    val warnings: List<String> = emptyList(),
    val restrictionCodes: List<String> = emptyList(),
    val updatedAtElapsedMs: Long = 0,
) {
    /** Low Power Standby 开启且未获豁免时，系统可能忽略 Foreground Service 持有的 WakeLock。 */
    val wakeLockMayBeIgnored: Boolean
        get() = lowPowerStandbyEnabled && !exemptFromLowPowerStandby
}

@Serializable
data class RecoveryDiagnostics(
    val reconnectCount: Int = 0,
    val restartCount: Int = 0,
    val restartsInWindow: Int = 0,
    val maxFullRestarts: Int = 3,
    val restartWindowMs: Long = 300000,
    val reconnectDelaysMs: List<Long> = listOf(1000, 2000, 4000, 8000, 10000),
    val lastOutcome: String? = null,
    val lastErrorCode: String? = null,
    val lastErrorMessage: String? = null,
    val lastAttemptAtElapsedMs: Long? = null,
)

@Serializable
data class BackgroundError(
    val code: String = "",
    val message: String = "",
    val timestampElapsedMs: Long = 0,
    val recoveryResult: String? = null,
)

@Serializable
data class BackgroundDiagnosticsSnapshot(
    val service: ServiceDiagnostics = ServiceDiagnostics(),
    val heartbeat: HeartbeatDiagnostics = HeartbeatDiagnostics(),
    val daemon: DaemonDiagnostics = DaemonDiagnostics(),
    val wakeLock: WakeLockDiagnostics = WakeLockDiagnostics(),
    val power: PowerDiagnostics = PowerDiagnostics(),
    val recovery: RecoveryDiagnostics = RecoveryDiagnostics(),
    val error: BackgroundError? = null,
    val generatedAtElapsedMs: Long = 0,
) {
    fun toJson(): String = PRETTY_JSON.encodeToString(serializer(), this)

    companion object {
        private val PRETTY_JSON = Json {
            prettyPrint = true
            encodeDefaults = true
            explicitNulls = false
        }
    }
}
