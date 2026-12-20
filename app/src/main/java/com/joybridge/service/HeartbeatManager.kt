package com.joybridge.service

import android.os.SystemClock
import com.joybridge.diagnostics.HeartbeatDiagnostics
import com.joybridge.domain.model.HeartbeatAck
import com.joybridge.ipc.DaemonIpcException
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

enum class HeartbeatHealth {
    IDLE,
    HEALTHY,
    DEGRADED,
    RECONNECTING,
    RECOVERING,
    FAILED,
}

interface HeartbeatTransport {
    suspend fun sendHeartbeat(
        sessionId: String,
        sequence: Long,
        heartbeatType: String,
        resetSequence: Boolean,
    ): Result<HeartbeatAck>
}

data class HeartbeatFailure(
    val code: String,
    val message: String,
    val consecutiveFailures: Int,
    val sequence: Long,
)

/**
 * 单一 HeartbeatOwner：只由 MappingService 在独立 ServiceScope 中启动，UI 不得创建/启动第二套心跳。
 * 只有真实成功的 IPC 心跳才会更新 lastSuccessAt / 成功计数；失败不会被伪造成成功。
 */
class HeartbeatManager(
    private val scope: CoroutineScope,
    private val transport: HeartbeatTransport,
    private val clock: () -> Long = { SystemClock.elapsedRealtime() },
    val intervalMs: Long = BackgroundConfig.HEARTBEAT_INTERVAL_MS,
    val timeoutMs: Long = BackgroundConfig.HEARTBEAT_TIMEOUT_MS,
    private val onFailure: (HeartbeatFailure) -> Unit = {},
    private val onAck: (HeartbeatAck) -> Unit = {},
) {
    private val stateLock = Any()
    private val _diagnostics = MutableStateFlow(
        HeartbeatDiagnostics(
            owner = BackgroundConfig.HEARTBEAT_OWNER,
            intervalMs = intervalMs,
            timeoutMs = timeoutMs,
        ),
    )
    val diagnostics: StateFlow<HeartbeatDiagnostics> = _diagnostics

    private var job: Job? = null
    private var activeSessionId: String? = null
    private var sequence = 0L
    private var lastSentAt: Long? = null
    private var lastSuccessAt: Long? = null
    private var sessionStartedAt: Long? = null
    private var lastLatency: Long? = null
    private var successCount = 0L
    private var failureCount = 0L
    private var consecutiveFailures = 0
    private var state: HeartbeatHealth = HeartbeatHealth.IDLE
    private var lastErrorCode: String? = null
    private var lastErrorMessage: String? = null
    private var daemonLeaseRemainingMs = 0L
    private var daemonMappingActive = false
    private var lastAckSequence = 0L
    private var firstHeartbeatAfterStart = true

    /** 启动心跳循环；重复调用返回 null（单 Owner 保护）。 */
    fun start(sessionId: String, initialSequence: Long = 0L, resetSequence: Boolean = true): Job? =
        synchronized(stateLock) {
            if (job?.isActive == true) {
                return null
            }
            val now = clock()
            activeSessionId = sessionId
            sequence = initialSequence
            firstHeartbeatAfterStart = resetSequence
            sessionStartedAt = now
            lastSentAt = null
            lastSuccessAt = null
            lastLatency = null
            successCount = 0
            failureCount = 0
            consecutiveFailures = 0
            lastErrorCode = null
            lastErrorMessage = null
            daemonLeaseRemainingMs = 0
            daemonMappingActive = false
            lastAckSequence = 0
            state = HeartbeatHealth.IDLE
            publishLocked(now)
            val newJob = scope.launch {
                while (isActive) {
                    runOnce()
                    delay(intervalMs)
                }
            }
            job = newJob
            newJob
        }

    fun isRunning(): Boolean = synchronized(stateLock) { job?.isActive == true }

    fun currentJob(): Job? = synchronized(stateLock) { job }

    fun markRecovering() {
        synchronized(stateLock) {
            if (job?.isActive == true && state != HeartbeatHealth.IDLE && state != HeartbeatHealth.FAILED) {
                state = HeartbeatHealth.RECOVERING
                publishLocked(clock())
            }
        }
    }

    fun markFailed(code: String, message: String) {
        val failedJob: Job?
        synchronized(stateLock) {
            state = HeartbeatHealth.FAILED
            lastErrorCode = code
            lastErrorMessage = message
            daemonLeaseRemainingMs = 0
            publishLocked(clock())
            failedJob = job
            job = null
        }
        failedJob?.cancel()
    }

    fun stop() {
        val currentJob: Job?
        synchronized(stateLock) {
            currentJob = job
            job = null
            activeSessionId = null
            state = HeartbeatHealth.IDLE
            daemonLeaseRemainingMs = 0
            daemonMappingActive = false
            publishLocked(clock())
        }
        currentJob?.cancel()
    }

    fun isLeaseExpired(nowMs: Long = clock()): Boolean = synchronized(stateLock) {
        if (activeSessionId == null) return false
        val base = lastSuccessAt ?: sessionStartedAt ?: return false
        nowMs - base >= timeoutMs
    }

    fun estimatedLeaseRemainingMs(nowMs: Long = clock()): Long = synchronized(stateLock) {
        if (activeSessionId == null || lastSuccessAt == null) return 0L
        val elapsedSinceAck = (nowMs - lastSuccessAt!!).coerceAtLeast(0)
        (daemonLeaseRemainingMs - elapsedSinceAck).coerceAtLeast(0)
    }

    private suspend fun runOnce() {
        val sessionId: String
        val seq: Long
        val reset: Boolean
        val sentAt: Long
        synchronized(stateLock) {
            sessionId = activeSessionId ?: return
            sequence += 1
            seq = sequence
            reset = firstHeartbeatAfterStart
            firstHeartbeatAfterStart = false
            sentAt = clock()
            lastSentAt = sentAt
            publishLocked(sentAt)
        }
        val result = try {
            transport.sendHeartbeat(sessionId, seq, BackgroundConfig.HEARTBEAT_TYPE, reset)
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            Result.failure(e)
        }
        val now = clock()
        if (result.isSuccess) {
            val ack = result.getOrThrow()
            if (ack.accepted) {
                var sessionMatched = false
                synchronized(stateLock) {
                    if (activeSessionId == sessionId) {
                        sessionMatched = true
                        successCount++
                        consecutiveFailures = 0
                        lastSuccessAt = now
                        lastLatency = (now - sentAt).coerceAtLeast(0)
                        lastErrorCode = null
                        lastErrorMessage = null
                        daemonLeaseRemainingMs = ack.leaseRemainingMs
                        daemonMappingActive = ack.mappingActive
                        lastAckSequence = if (ack.heartbeatSequence > 0) ack.heartbeatSequence else seq
                        state = HeartbeatHealth.HEALTHY
                        publishLocked(now)
                    }
                }
                if (sessionMatched) {
                    onAck(ack)
                }
            } else {
                recordFailure(sessionId, "MAPPING_NOT_ACTIVE", "Daemon 报告当前没有活动映射会话", seq, now)
            }
        } else {
            val error = result.exceptionOrNull()
            val code = (error as? DaemonIpcException)?.code ?: "HEARTBEAT_SEND_FAILED"
            recordFailure(sessionId, code, error?.message ?: "心跳发送失败", seq, now)
        }
    }

    private fun recordFailure(sessionId: String, code: String, message: String, seq: Long, now: Long) {
        var failure: HeartbeatFailure? = null
        synchronized(stateLock) {
            if (activeSessionId != sessionId) return
            failureCount++
            consecutiveFailures++
            lastErrorCode = code
            lastErrorMessage = message
            state = if (consecutiveFailures == 1) HeartbeatHealth.DEGRADED else HeartbeatHealth.RECONNECTING
            publishLocked(now)
            failure = HeartbeatFailure(code, message, consecutiveFailures, seq)
        }
        failure?.let { onFailure(it) }
    }

    private fun publishLocked(now: Long) {
        val lastSuccess = lastSuccessAt
        val lastSent = lastSentAt
        _diagnostics.value = HeartbeatDiagnostics(
            owner = BackgroundConfig.HEARTBEAT_OWNER,
            state = state.name,
            sessionId = activeSessionId,
            intervalMs = intervalMs,
            timeoutMs = timeoutMs,
            sequence = sequence,
            successCount = successCount,
            failureCount = failureCount,
            consecutiveFailureCount = consecutiveFailures,
            lastSentAtElapsedMs = lastSent,
            lastSuccessAtElapsedMs = lastSuccess,
            lastSuccessAgeMs = lastSuccess?.let { (now - it).coerceAtLeast(0) } ?: -1,
            lastLatencyMs = lastLatency,
            lastErrorCode = lastErrorCode,
            lastErrorMessage = lastErrorMessage,
            daemonLeaseRemainingMs = estimatedLeaseRemainingLocked(now),
            daemonMappingActive = daemonMappingActive,
            lastAckSequence = lastAckSequence,
        )
    }

    private fun estimatedLeaseRemainingLocked(now: Long): Long {
        val lastSuccess = lastSuccessAt ?: return 0L
        if (activeSessionId == null) return 0L
        val elapsed = (now - lastSuccess).coerceAtLeast(0)
        return (daemonLeaseRemainingMs - elapsed).coerceAtLeast(0)
    }
}
