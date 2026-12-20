package com.joybridge.service

import android.os.SystemClock

/** 后台映射服务状态机（对应 docs/RECOVERY_STRATEGY.md）。 */
enum class ServiceState {
    STOPPED,
    STARTING,
    FOREGROUND_ACTIVE,
    ROOT_INITIALIZING,
    DAEMON_CONNECTING,
    MAPPING_ACTIVE,
    BACKGROUND_RUNNING,
    SCREEN_OFF_ACTIVE,
    CONNECTION_ERROR,
    RECONNECTING,
    RECOVERING,
    FAILED,
}

data class ServiceStateChange(
    val state: ServiceState,
    val previous: ServiceState,
    val reason: String,
    val timestampElapsedMs: Long,
)

/**
 * 线程安全的状态机：所有状态切换经内部锁串行化，并保留最近 50 次切换历史供诊断。
 * 非法切换仍会落地（避免服务卡死在旧状态），但会累加 invalidTransitionCount 供测试/诊断发现。
 */
class MappingServiceStateMachine(
    initial: ServiceState = ServiceState.STOPPED,
    private val clock: () -> Long = { SystemClock.elapsedRealtime() },
) {
    private val lock = Any()
    private var state: ServiceState = initial
    private var invalidCount: Int = 0
    private val history = ArrayDeque<ServiceStateChange>()

    fun current(): ServiceState = synchronized(lock) { state }

    fun transition(next: ServiceState, reason: String = "", nowMs: Long = clock()): Boolean = synchronized(lock) {
        val previous = state
        if (previous == next) {
            return true
        }
        if (next !in allowedTransitions[previous].orEmpty()) {
            invalidCount++
        }
        state = next
        history.addLast(ServiceStateChange(next, previous, reason, nowMs))
        while (history.size > 50) {
            history.removeFirst()
        }
        true
    }

    fun historySnapshot(): List<ServiceStateChange> = synchronized(lock) { history.toList() }

    fun invalidTransitionCount(): Int = synchronized(lock) { invalidCount }

    fun forceReset(next: ServiceState = ServiceState.STOPPED, reason: String = "force reset") = synchronized(lock) {
        state = next
        history.addLast(ServiceStateChange(next, next, reason, clock()))
        while (history.size > 50) {
            history.removeFirst()
        }
    }

    companion object {
        val allowedTransitions: Map<ServiceState, Set<ServiceState>> = mapOf(
            ServiceState.STOPPED to setOf(
                ServiceState.STARTING, ServiceState.FOREGROUND_ACTIVE, ServiceState.FAILED,
            ),
            ServiceState.STARTING to setOf(
                ServiceState.FOREGROUND_ACTIVE, ServiceState.ROOT_INITIALIZING,
                ServiceState.DAEMON_CONNECTING, ServiceState.FAILED, ServiceState.STOPPED,
            ),
            ServiceState.FOREGROUND_ACTIVE to setOf(
                ServiceState.ROOT_INITIALIZING, ServiceState.DAEMON_CONNECTING,
                ServiceState.MAPPING_ACTIVE, ServiceState.STARTING, ServiceState.FAILED, ServiceState.STOPPED,
            ),
            ServiceState.ROOT_INITIALIZING to setOf(
                ServiceState.DAEMON_CONNECTING, ServiceState.RECOVERING, ServiceState.FAILED, ServiceState.STOPPED,
            ),
            ServiceState.DAEMON_CONNECTING to setOf(
                ServiceState.FOREGROUND_ACTIVE, ServiceState.MAPPING_ACTIVE, ServiceState.RECOVERING,
                ServiceState.CONNECTION_ERROR, ServiceState.FAILED, ServiceState.STOPPED,
            ),
            ServiceState.MAPPING_ACTIVE to setOf(
                ServiceState.BACKGROUND_RUNNING, ServiceState.SCREEN_OFF_ACTIVE, ServiceState.CONNECTION_ERROR,
                ServiceState.RECONNECTING, ServiceState.RECOVERING, ServiceState.FAILED, ServiceState.STOPPED,
            ),
            ServiceState.BACKGROUND_RUNNING to setOf(
                ServiceState.MAPPING_ACTIVE, ServiceState.SCREEN_OFF_ACTIVE, ServiceState.CONNECTION_ERROR,
                ServiceState.RECONNECTING, ServiceState.RECOVERING, ServiceState.FAILED, ServiceState.STOPPED,
            ),
            ServiceState.SCREEN_OFF_ACTIVE to setOf(
                ServiceState.MAPPING_ACTIVE, ServiceState.BACKGROUND_RUNNING, ServiceState.CONNECTION_ERROR,
                ServiceState.RECONNECTING, ServiceState.RECOVERING, ServiceState.FAILED, ServiceState.STOPPED,
            ),
            ServiceState.CONNECTION_ERROR to setOf(
                ServiceState.RECONNECTING, ServiceState.RECOVERING, ServiceState.MAPPING_ACTIVE,
                ServiceState.BACKGROUND_RUNNING, ServiceState.SCREEN_OFF_ACTIVE,
                ServiceState.FAILED, ServiceState.STOPPED,
            ),
            ServiceState.RECONNECTING to setOf(
                ServiceState.RECOVERING, ServiceState.MAPPING_ACTIVE, ServiceState.BACKGROUND_RUNNING,
                ServiceState.SCREEN_OFF_ACTIVE, ServiceState.FAILED, ServiceState.STOPPED,
            ),
            ServiceState.RECOVERING to setOf(
                ServiceState.MAPPING_ACTIVE, ServiceState.BACKGROUND_RUNNING, ServiceState.SCREEN_OFF_ACTIVE,
                ServiceState.FAILED, ServiceState.STOPPED,
            ),
            ServiceState.FAILED to setOf(
                ServiceState.STOPPED, ServiceState.STARTING, ServiceState.FOREGROUND_ACTIVE,
            ),
        )
    }
}
