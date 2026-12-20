package com.joybridge.service

import android.os.SystemClock
import com.joybridge.diagnostics.RecoveryDiagnostics
import com.joybridge.domain.model.DaemonStatus
import com.joybridge.ipc.DaemonIpcException
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.isActive
import java.util.UUID

/** 恢复流程依赖的操作集合：生产环境由 MappingService 通过 DaemonController/DaemonConnectionManager 实现。 */
interface RecoveryOperations {
    suspend fun isSocketReachable(): Boolean
    suspend fun queryStatus(): Result<DaemonStatus>
    suspend fun isRootAvailable(): Boolean
    suspend fun isDaemonProcessRunning(): Boolean
    suspend fun ensureDaemonRunning(): Result<Unit>
    suspend fun loadProfile(profileId: String): Result<Unit>
    suspend fun startMapping(sessionId: String, leaseMs: Long): Result<DaemonStatus>
    suspend fun stopMapping(): Result<DaemonStatus>
}

data class RecoveryRequest(
    val sessionId: String,
    val profileId: String?,
    val controllerGroupId: String? = null,
    val autoResume: Boolean = true,
    val leaseMs: Long = BackgroundConfig.DAEMON_LEASE_MS,
)

sealed interface RecoveryOutcome {
    /** Daemon 仍在按原会话映射：只恢复心跳，不重复 START_MAPPING / 不重复创建虚拟设备或独占。 */
    data class ResumedExistingSession(val status: DaemonStatus) : RecoveryOutcome

    /** Daemon 已停止/退出：重新启动并建立新的映射会话。 */
    data class RestartedMapping(val status: DaemonStatus, val newSessionId: String) : RecoveryOutcome

    data class Failed(val code: String, val message: String, val attempts: Int) : RecoveryOutcome

    data object Cancelled : RecoveryOutcome
}

/**
 * Daemon 连接自动恢复：
 * - IPC 短暂错误按 1/2/4/8/10 秒指数退避重连；
 * - 重连后先 GET_STATUS 识别原会话，仍在映射则只恢复心跳；
 * - Daemon 退出/映射已停止时才完整重启（受 5 分钟最多 3 次限制）；
 * - Root 不可用、独占失败、设备不存在、会话被其他所有者占用均不假装成功、不无限重试。
 */
class DaemonRecoveryManager(
    private val ops: RecoveryOperations,
    private val clock: () -> Long = { SystemClock.elapsedRealtime() },
    private val reconnectDelaysMs: LongArray = BackgroundConfig.RECONNECT_DELAYS_MS,
    private val maxFullRestarts: Int = BackgroundConfig.MAX_FULL_RESTARTS,
    private val restartWindowMs: Long = BackgroundConfig.RESTART_WINDOW_MS,
    private val sessionIdFactory: () -> String = { UUID.randomUUID().toString() },
) {
    private val lock = Any()
    private val _diagnostics = MutableStateFlow(
        RecoveryDiagnostics(
            maxFullRestarts = maxFullRestarts,
            restartWindowMs = restartWindowMs,
            reconnectDelaysMs = reconnectDelaysMs.toList(),
        ),
    )
    val diagnostics: StateFlow<RecoveryDiagnostics> = _diagnostics

    private var reconnectCount = 0
    private var restartCount = 0
    private val fullRestartTimestamps = ArrayDeque<Long>()
    private var lastOutcome: String? = null
    private var lastErrorCode: String? = null
    private var lastErrorMessage: String? = null
    private var lastAttemptAt: Long? = null

    suspend fun recover(request: RecoveryRequest): RecoveryOutcome {
        var attempts = 0
        var delayIndex = 0
        while (currentCoroutineContext().isActive) {
            attempts++
            synchronized(lock) { lastAttemptAt = clock() }
            publish()
            val outcome = attemptOnce(request, attempts)
            if (outcome != null) {
                finish(outcome)
                return outcome
            }
            val waitMs = reconnectDelaysMs[delayIndex.coerceAtMost(reconnectDelaysMs.lastIndex)]
            delayIndex++
            delay(waitMs)
        }
        val cancelled = RecoveryOutcome.Cancelled
        finish(cancelled)
        return cancelled
    }

    private suspend fun attemptOnce(request: RecoveryRequest, attempts: Int): RecoveryOutcome? {
        if (ops.isSocketReachable()) {
            val status = ops.queryStatus().getOrNull()
            if (status != null) {
                if (status.mappingActive) {
                    return if (request.sessionId.isNotEmpty() && status.sessionId == request.sessionId) {
                        synchronized(lock) { reconnectCount++ }
                        publish()
                        RecoveryOutcome.ResumedExistingSession(status)
                    } else {
                        fail("MAPPING_SESSION_EXPIRED", "Daemon 上的映射会话已变更或不属于当前服务，拒绝接管", attempts)
                    }
                }
                // Daemon 可达但映射已停止（心跳租约超时 / 手柄断开 / Daemon 重启）：走完整恢复
                return fullRestart(request, "DAEMON_MAPPING_STOPPED", attempts)
            }
            synchronized(lock) { reconnectCount++ }
            publish()
            return null
        }
        if (!ops.isRootAvailable()) {
            return fail("ROOT_SESSION_FAILED", "Root 权限不可用，无法恢复后台服务", attempts)
        }
        if (!ops.isDaemonProcessRunning()) {
            return fullRestart(request, "DAEMON_PROCESS_EXITED", attempts)
        }
        // Daemon 进程仍在但 Socket 暂时不可达：指数退避重连
        synchronized(lock) { reconnectCount++ }
        publish()
        return null
    }

    private suspend fun fullRestart(request: RecoveryRequest, reason: String, attempts: Int): RecoveryOutcome? {
        if (!request.autoResume) {
            return fail("MAPPING_SESSION_EXPIRED", "映射会话已结束，且自动恢复未开启（$reason）", attempts)
        }
        if (!ops.isRootAvailable()) {
            return fail("ROOT_SESSION_FAILED", "Root 权限不可用，无法恢复映射", attempts)
        }
        val now = clock()
        synchronized(lock) {
            pruneWindowLocked(now)
            if (fullRestartTimestamps.size >= maxFullRestarts) {
                return fail(
                    "AUTO_RECOVERY_FAILED",
                    "5 分钟内自动恢复次数已达上限（$maxFullRestarts 次），已停止自动重启，请手动重试",
                    attempts,
                )
            }
            fullRestartTimestamps.addLast(now)
            restartCount++
            lastErrorCode = reason
            lastErrorMessage = "正在尝试完整恢复（$reason）"
        }
        publish()
        // 1) 确保 Daemon 运行（若仍在运行则复用，不会重复创建）
        val ensure = ops.ensureDaemonRunning()
        if (ensure.isFailure) {
            val error = ensure.exceptionOrNull()
            synchronized(lock) {
                lastErrorCode = "DAEMON_PROCESS_EXITED"
                lastErrorMessage = error?.message ?: "无法重新启动 Native Daemon"
            }
            publish()
            return null
        }
        // 2) 重新加载配置
        val profileId = request.profileId
        if (!profileId.isNullOrBlank()) {
            val loaded = ops.loadProfile(profileId)
            if (loaded.isFailure) {
                val error = loaded.exceptionOrNull()
                return fail("CONFIG_INVALID", "重新加载映射配置失败：${error?.message ?: "配置不存在"}", attempts)
            }
        }
        // 3) 新建会话并重新执行全有或全无 EVIOCGRAB 独占
        val newSessionId = sessionIdFactory()
        val started = ops.startMapping(newSessionId, request.leaseMs)
        if (started.isSuccess) {
            synchronized(lock) {
                lastErrorCode = null
                lastErrorMessage = null
            }
            publish()
            return RecoveryOutcome.RestartedMapping(started.getOrThrow(), newSessionId)
        }
        val error = started.exceptionOrNull()
        val code = (error as? DaemonIpcException)?.code ?: "AUTO_RECOVERY_FAILED"
        val message = error?.message ?: "重新启动映射失败"
        val mapped = when (code) {
            "CONTROLLER_GROUP_NOT_FOUND", "DEVICE_NOT_FOUND", "DEVICE_OPEN_FAILED" ->
                "CONTROLLER_DISCONNECTED" to "手柄不存在或已断开，无法恢复映射（$message）"
            "EXCLUSIVE_INPUT_FAILED", "INPUT_NODE_GRAB_FAILED", "PARTIAL_GRAB_ROLLBACK",
            "INPUT_NODE_OPEN_FAILED", "INPUT_GROUP_CHANGED", "DEVICE_GRAB_FAILED" ->
                "EXCLUSIVE_INPUT_FAILED" to "无法重新建立输入独占，已停止自动恢复（$message）"
            "CONFIG_INVALID" -> "CONFIG_INVALID" to "映射配置无效，无法恢复映射（$message）"
            else -> "AUTO_RECOVERY_FAILED" to "自动恢复映射失败（$code: $message）"
        }
        return fail(mapped.first, mapped.second, attempts)
    }

    private fun fail(code: String, message: String, attempts: Int): RecoveryOutcome.Failed {
        synchronized(lock) {
            lastErrorCode = code
            lastErrorMessage = message
        }
        publish()
        return RecoveryOutcome.Failed(code, message, attempts)
    }

    private fun finish(outcome: RecoveryOutcome) {
        synchronized(lock) {
            lastOutcome = when (outcome) {
                is RecoveryOutcome.ResumedExistingSession -> "RESUMED_EXISTING_SESSION"
                is RecoveryOutcome.RestartedMapping -> "RESTARTED_MAPPING"
                is RecoveryOutcome.Failed -> "FAILED"
                RecoveryOutcome.Cancelled -> "CANCELLED"
            }
            if (outcome is RecoveryOutcome.Failed) {
                lastErrorCode = outcome.code
                lastErrorMessage = outcome.message
            }
        }
        publish()
    }

    private fun pruneWindowLocked(now: Long) {
        while (fullRestartTimestamps.isNotEmpty() && now - fullRestartTimestamps.first() > restartWindowMs) {
            fullRestartTimestamps.removeFirst()
        }
    }

    private fun publish() {
        _diagnostics.value = synchronized(lock) {
            RecoveryDiagnostics(
                reconnectCount = reconnectCount,
                restartCount = restartCount,
                restartsInWindow = fullRestartTimestamps.size,
                maxFullRestarts = maxFullRestarts,
                restartWindowMs = restartWindowMs,
                reconnectDelaysMs = reconnectDelaysMs.toList(),
                lastOutcome = lastOutcome,
                lastErrorCode = lastErrorCode,
                lastErrorMessage = lastErrorMessage,
                lastAttemptAtElapsedMs = lastAttemptAt,
            )
        }
    }
}
