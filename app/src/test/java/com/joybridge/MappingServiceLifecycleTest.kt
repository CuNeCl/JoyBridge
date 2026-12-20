package com.joybridge

import com.joybridge.diagnostics.BackgroundError
import com.joybridge.diagnostics.HeartbeatDiagnostics
import com.joybridge.domain.model.DaemonStatus
import com.joybridge.domain.model.InputIsolationDto
import com.joybridge.service.MappingServiceStateMachine
import com.joybridge.service.NotificationContentBuilder
import com.joybridge.service.NotificationState
import com.joybridge.service.ServiceState
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicReference

class MappingServiceLifecycleTest {
    @Test
    fun validLifecyclePathHasNoInvalidTransitionsAndKeepsHistory() {
        val machine = MappingServiceStateMachine()
        val path = listOf(
            ServiceState.STARTING,
            ServiceState.FOREGROUND_ACTIVE,
            ServiceState.ROOT_INITIALIZING,
            ServiceState.DAEMON_CONNECTING,
            ServiceState.MAPPING_ACTIVE,
            ServiceState.BACKGROUND_RUNNING,
            ServiceState.SCREEN_OFF_ACTIVE,
            ServiceState.MAPPING_ACTIVE,
            ServiceState.CONNECTION_ERROR,
            ServiceState.RECONNECTING,
            ServiceState.RECOVERING,
            ServiceState.MAPPING_ACTIVE,
            ServiceState.STOPPED,
        )
        var now = 0L
        path.forEach { next ->
            now += 100
            assertTrue(machine.transition(next, "step-$next", now))
            assertEquals(next, machine.current())
        }
        assertEquals(0, machine.invalidTransitionCount())
        val history = machine.historySnapshot()
        assertEquals(path.size, history.size)
        assertEquals(ServiceState.MAPPING_ACTIVE, history.last().previous)
        assertEquals(ServiceState.STOPPED, history.last().state)
        assertEquals(1300L, history.last().timestampElapsedMs)
    }

    @Test
    fun repeatedStartAndStopAreIdempotent() {
        val machine = MappingServiceStateMachine()
        machine.transition(ServiceState.STARTING, "start")
        val historyAfterStart = machine.historySnapshot().size
        machine.transition(ServiceState.STARTING, "duplicate start")
        assertEquals(historyAfterStart, machine.historySnapshot().size)
        machine.transition(ServiceState.FOREGROUND_ACTIVE, "foreground")
        machine.transition(ServiceState.MAPPING_ACTIVE, "mapping")
        machine.transition(ServiceState.STOPPED, "stop")
        val historyAfterStop = machine.historySnapshot().size
        machine.transition(ServiceState.STOPPED, "duplicate stop")
        assertEquals(historyAfterStop, machine.historySnapshot().size)
        assertEquals(0, machine.invalidTransitionCount())
    }

    @Test
    fun failedStateIsReachableAndRecoverable() {
        val machine = MappingServiceStateMachine(ServiceState.MAPPING_ACTIVE)
        machine.transition(ServiceState.FAILED, "root lost")
        assertEquals(ServiceState.FAILED, machine.current())
        assertEquals(0, machine.invalidTransitionCount())
        machine.transition(ServiceState.STARTING, "user retry")
        machine.transition(ServiceState.MAPPING_ACTIVE, "restarted")
        assertEquals(ServiceState.MAPPING_ACTIVE, machine.current())
    }

    @Test
    fun unexpectedTransitionStillAppliedButCounted() {
        val machine = MappingServiceStateMachine(ServiceState.MAPPING_ACTIVE)
        machine.transition(ServiceState.ROOT_INITIALIZING, "unexpected")
        assertEquals(ServiceState.ROOT_INITIALIZING, machine.current())
        assertEquals(1, machine.invalidTransitionCount())
    }

    @Test
    fun concurrentTransitionsAreThreadSafe() {
        val machine = MappingServiceStateMachine(ServiceState.MAPPING_ACTIVE)
        val threads = 8
        val iterations = 100
        val startLatch = CountDownLatch(1)
        val doneLatch = CountDownLatch(threads)
        val failure = AtomicReference<Throwable?>(null)
        repeat(threads) { index ->
            Thread {
                try {
                    startLatch.await()
                    repeat(iterations) { i ->
                        if ((index + i) % 2 == 0) {
                            machine.transition(ServiceState.BACKGROUND_RUNNING, "t$index")
                        } else {
                            machine.transition(ServiceState.SCREEN_OFF_ACTIVE, "t$index")
                        }
                    }
                } catch (t: Throwable) {
                    failure.compareAndSet(null, t)
                } finally {
                    doneLatch.countDown()
                }
            }.start()
        }
        startLatch.countDown()
        assertTrue(doneLatch.await(5, TimeUnit.SECONDS))
        assertEquals(null, failure.get())
        val current = machine.current()
        assertTrue(
            current == ServiceState.BACKGROUND_RUNNING || current == ServiceState.SCREEN_OFF_ACTIVE ||
                current == ServiceState.MAPPING_ACTIVE,
        )
        assertTrue(machine.historySnapshot().size <= 50)
        assertTrue(machine.historySnapshot().isNotEmpty())
    }

    @Test
    fun notificationContentReflectsRealState() {
        val isolation = InputIsolationDto(mode = "EXCLUSIVE", state = "ACTIVE", requiredNodes = 2, grabbedNodes = 2)
        val status = DaemonStatus(
            running = true,
            mappingActive = true,
            exclusive = true,
            mappingState = "RUNNING",
            inputIsolation = isolation,
            activeDeviceName = "Xbox Controller",
            profileName = "桌面控制",
        )
        val healthy = HeartbeatDiagnostics(state = "HEALTHY", daemonLeaseRemainingMs = 30000)

        val running = NotificationContentBuilder.build(
            state = NotificationState.RUNNING,
            status = status,
            error = null,
            wakeLockHeld = true,
            wakeLockRequested = true,
            heartbeat = healthy,
        )
        assertEquals("JoyBridge 正在后台运行", running.title)
        assertTrue(running.bigText.contains("Xbox Controller"))
        assertTrue(running.bigText.contains("桌面控制"))
        assertTrue(running.bigText.contains("独占映射中"))
        assertTrue(running.bigText.contains("心跳：正常"))
        assertTrue(running.bigText.contains("CPU 唤醒：已启用"))
        assertTrue(running.showStopAction)

        val screenOff = NotificationContentBuilder.build(
            state = NotificationState.SCREEN_OFF_ACTIVE,
            status = status,
            error = null,
            wakeLockHeld = true,
            wakeLockRequested = true,
            heartbeat = healthy,
        )
        assertEquals("JoyBridge 待机映射中", screenOff.title)
        assertTrue(screenOff.bigText.contains("CPU 唤醒：已启用"))
        assertTrue(screenOff.bigText.contains("实体输入隔离：有效"))
        assertTrue(screenOff.bigText.contains("心跳：正常"))
        assertFalse(screenOff.bigText.contains("租约剩余"))

        val reconnecting = NotificationContentBuilder.build(
            state = NotificationState.RECONNECTING,
            status = status,
            error = BackgroundError(code = "IPC_CONNECTION_LOST", message = "与后台服务的连接已断开"),
            wakeLockHeld = true,
            wakeLockRequested = true,
            heartbeat = HeartbeatDiagnostics(state = "RECONNECTING", consecutiveFailureCount = 3),
        )
        assertEquals("JoyBridge 正在恢复连接", reconnecting.title)
        assertTrue(reconnecting.text.contains("正在重新连接"))
        assertFalse(reconnecting.bigText.contains("独占映射中"))

        val recovering = NotificationContentBuilder.build(
            state = NotificationState.RECOVERING,
            status = null,
            error = BackgroundError(code = "DAEMON_PROCESS_EXITED", message = "Daemon 进程已退出"),
            wakeLockHeld = false,
            wakeLockRequested = false,
            heartbeat = HeartbeatDiagnostics(state = "RECONNECTING"),
        )
        assertEquals("JoyBridge 正在恢复映射", recovering.title)
        assertTrue(recovering.bigText.contains("恢复中"))

        val degraded = NotificationContentBuilder.build(
            state = NotificationState.DEGRADED,
            status = status,
            error = null,
            wakeLockHeld = false,
            wakeLockRequested = true,
            heartbeat = HeartbeatDiagnostics(state = "DEGRADED", consecutiveFailureCount = 1),
        )
        assertEquals("JoyBridge 后台连接异常", degraded.title)
        assertTrue(degraded.bigText.contains("降级"))
        assertTrue(degraded.bigText.contains("请求中（未持有）"))

        val failed = NotificationContentBuilder.build(
            state = NotificationState.FAILED,
            status = null,
            error = BackgroundError(
                code = "DAEMON_HEARTBEAT_TIMEOUT",
                message = "Daemon 心跳租约超时，映射已安全停止",
                recoveryResult = "自动恢复失败",
            ),
            wakeLockHeld = false,
            wakeLockRequested = false,
            heartbeat = HeartbeatDiagnostics(state = "FAILED"),
        )
        assertEquals("JoyBridge 映射已安全停止", failed.title)
        assertTrue(failed.bigText.contains("Daemon 心跳租约超时"))
        assertTrue(failed.bigText.contains("DAEMON_HEARTBEAT_TIMEOUT"))
        assertTrue(failed.bigText.contains("自动恢复失败"))
        assertTrue(failed.showStopAction)

        val stopped = NotificationContentBuilder.build(
            state = NotificationState.STOPPED,
            status = null,
            error = null,
            wakeLockHeld = false,
            wakeLockRequested = false,
            heartbeat = HeartbeatDiagnostics(),
        )
        assertEquals("JoyBridge 已停止映射", stopped.title)
        assertFalse(stopped.showStopAction)

        val observe = NotificationContentBuilder.build(
            state = NotificationState.RUNNING,
            status = status.copy(observeOnly = true, exclusive = false),
            error = null,
            wakeLockHeld = false,
            wakeLockRequested = false,
            heartbeat = healthy,
            observeOnly = true,
        )
        assertTrue(observe.bigText.contains("手柄测试中（观察模式）"))
        assertTrue(observe.bigText.contains("CPU 唤醒：未启用"))
    }
}
