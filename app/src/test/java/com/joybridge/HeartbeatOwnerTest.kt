package com.joybridge

import com.joybridge.domain.model.HeartbeatAck
import com.joybridge.ipc.DaemonIpcException
import com.joybridge.service.BackgroundConfig
import com.joybridge.service.HeartbeatFailure
import com.joybridge.service.HeartbeatManager
import com.joybridge.service.HeartbeatTransport
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

@OptIn(ExperimentalCoroutinesApi::class)
class HeartbeatOwnerTest {
    private class FakeTransport : HeartbeatTransport {
        data class Call(val sessionId: String, val sequence: Long, val type: String, val resetSequence: Boolean)

        val calls = mutableListOf<Call>()
        var handler: (String, Long) -> Result<HeartbeatAck> = { _, seq ->
            Result.success(
                HeartbeatAck(
                    accepted = true,
                    sessionId = "s",
                    leaseMs = 45000,
                    leaseRemainingMs = 45000,
                    mappingActive = true,
                    mappingState = "RUNNING",
                    heartbeatSequence = seq,
                ),
            )
        }

        override suspend fun sendHeartbeat(
            sessionId: String,
            sequence: Long,
            heartbeatType: String,
            resetSequence: Boolean,
        ): Result<HeartbeatAck> {
            calls += Call(sessionId, sequence, heartbeatType, resetSequence)
            return handler(sessionId, sequence)
        }
    }

    @Test
    fun singleOwnerStartsOneLoopAndSendsServiceOwnerHeartbeat() = runTest {
        val transport = FakeTransport()
        val failures = mutableListOf<HeartbeatFailure>()
        val manager = HeartbeatManager(
            scope = backgroundScope,
            transport = transport,
            clock = { testScheduler.currentTime },
            onFailure = { failures += it },
        )
        val job = manager.start("session-1")
        assertNotNull(job)
        // 重复启动保护：同一时间只允许一个心跳循环
        assertNull(manager.start("session-1"))
        assertNull(manager.start("session-2"))
        assertTrue(manager.isRunning())

        runCurrent()
        assertEquals(1, transport.calls.size)
        assertEquals("session-1", transport.calls[0].sessionId)
        assertEquals(1L, transport.calls[0].sequence)
        assertEquals(BackgroundConfig.HEARTBEAT_TYPE, transport.calls[0].type)
        assertTrue(transport.calls[0].resetSequence)

        val d1 = manager.diagnostics.value
        assertEquals("MappingService", d1.owner)
        assertEquals("HEALTHY", d1.state)
        assertEquals(1L, d1.successCount)
        assertEquals(0L, d1.failureCount)
        assertEquals(45000L, d1.daemonLeaseRemainingMs)
        assertTrue(d1.daemonMappingActive)
        assertEquals(0L, d1.lastLatencyMs)
        assertTrue(failures.isEmpty())

        advanceTimeBy(BackgroundConfig.HEARTBEAT_INTERVAL_MS)
        runCurrent()
        assertEquals(2, transport.calls.size)
        assertEquals(2L, transport.calls[1].sequence)
        assertFalse(transport.calls[1].resetSequence)
        assertEquals(2L, manager.diagnostics.value.successCount)

        manager.stop()
        assertFalse(manager.isRunning())
        assertEquals("IDLE", manager.diagnostics.value.state)
        // 停止幂等
        manager.stop()
        assertEquals("IDLE", manager.diagnostics.value.state)
    }

    @Test
    fun failureDegradesThenReconnectsWithoutFakingSuccess() = runTest {
        val transport = FakeTransport()
        transport.handler = { _, _ -> Result.failure(DaemonIpcException("IPC_FAILED", "socket closed")) }
        val failures = mutableListOf<HeartbeatFailure>()
        val manager = HeartbeatManager(
            scope = backgroundScope,
            transport = transport,
            clock = { testScheduler.currentTime },
            onFailure = { failures += it },
        )
        manager.start("session-1")
        runCurrent()
        var d = manager.diagnostics.value
        assertEquals("DEGRADED", d.state)
        assertEquals(1L, d.failureCount)
        assertEquals(1, d.consecutiveFailureCount)
        assertEquals(0L, d.successCount)
        assertEquals(-1L, d.lastSuccessAtElapsedMs ?: -1L)
        assertEquals("IPC_FAILED", d.lastErrorCode)
        assertEquals(1, failures.size)

        advanceTimeBy(BackgroundConfig.HEARTBEAT_INTERVAL_MS)
        runCurrent()
        d = manager.diagnostics.value
        assertEquals("RECONNECTING", d.state)
        assertEquals(2L, d.failureCount)
        assertEquals(2, d.consecutiveFailureCount)
        assertEquals(0L, d.successCount)
        assertEquals(2, failures.size)

        // 恢复成功后才更新成功计数与 lastSuccessAt
        transport.handler = { _, seq ->
            Result.success(HeartbeatAck(accepted = true, leaseRemainingMs = 44000, mappingActive = true, heartbeatSequence = seq))
        }
        advanceTimeBy(BackgroundConfig.HEARTBEAT_INTERVAL_MS)
        runCurrent()
        d = manager.diagnostics.value
        assertEquals("HEALTHY", d.state)
        assertEquals(1L, d.successCount)
        assertEquals(2L, d.failureCount)
        assertEquals(0, d.consecutiveFailureCount)
        assertNotNull(d.lastSuccessAtElapsedMs)
        assertEquals(0L, d.lastSuccessAgeMs)
        assertEquals(44000L, d.daemonLeaseRemainingMs)
        manager.stop()
    }

    @Test
    fun notAcceptedAckCountsAsFailure() = runTest {
        val transport = FakeTransport()
        transport.handler = { _, _ ->
            Result.success(HeartbeatAck(accepted = false, mappingActive = false, mappingState = "STOPPED"))
        }
        val manager = HeartbeatManager(
            scope = backgroundScope,
            transport = transport,
            clock = { testScheduler.currentTime },
        )
        manager.start("session-1")
        runCurrent()
        val d = manager.diagnostics.value
        assertEquals("DEGRADED", d.state)
        assertEquals("MAPPING_NOT_ACTIVE", d.lastErrorCode)
        assertEquals(1L, d.failureCount)
        assertEquals(0L, d.successCount)
        assertFalse(d.daemonMappingActive)
        manager.stop()
    }

    @Test
    fun leaseExpiryUsesLastSuccessAndTimeout() = runTest {
        val transport = FakeTransport()
        val manager = HeartbeatManager(
            scope = backgroundScope,
            transport = transport,
            clock = { testScheduler.currentTime },
        )
        manager.start("session-1")
        runCurrent()
        // 第一次成功在 t=0；t=5000 的第二次心跳成功刷新租约
        assertEquals(45000L, manager.estimatedLeaseRemainingMs())
        advanceTimeBy(10000)
        assertEquals(40000L, manager.estimatedLeaseRemainingMs())
        assertFalse(manager.isLeaseExpired())

        // 之后全部失败：租约按最后成功时间（t=5000）计算，45 秒后到期
        transport.handler = { _, _ -> Result.failure(DaemonIpcException("IPC_FAILED", "down")) }
        advanceTimeBy(39000) // t=49000，距最后成功 44000ms
        runCurrent()
        assertFalse(manager.isLeaseExpired())
        advanceTimeBy(1000) // t=50000，距最后成功 45000ms
        runCurrent()
        assertTrue(manager.isLeaseExpired())
        assertEquals(0L, manager.estimatedLeaseRemainingMs())
        manager.stop()
        // 停止后不再视为活动会话
        assertFalse(manager.isLeaseExpired())
    }

    @Test
    fun markFailedAndRestartWithNewSessionResetsSequence() = runTest {
        val transport = FakeTransport()
        val manager = HeartbeatManager(
            scope = backgroundScope,
            transport = transport,
            clock = { testScheduler.currentTime },
        )
        manager.start("session-a", initialSequence = 7, resetSequence = true)
        runCurrent()
        assertEquals(8L, transport.calls[0].sequence)
        manager.markFailed("MAPPING_SESSION_EXPIRED", "expired")
        assertEquals("FAILED", manager.diagnostics.value.state)
        assertFalse(manager.isRunning())

        // 新会话重新从 1 开始，并重新声明 resetSequence
        val job = manager.start("session-b", initialSequence = 0, resetSequence = true)
        assertNotNull(job)
        runCurrent()
        assertEquals(2, transport.calls.size)
        assertEquals("session-b", transport.calls[1].sessionId)
        assertEquals(1L, transport.calls[1].sequence)
        assertTrue(transport.calls[1].resetSequence)
        assertEquals("HEALTHY", manager.diagnostics.value.state)
        assertEquals(1L, manager.diagnostics.value.successCount)
        manager.stop()
    }

    @Test
    fun markRecoveringKeepsStateObservable() = runTest {
        val transport = FakeTransport()
        transport.handler = { _, _ -> Result.failure(DaemonIpcException("IPC_FAILED", "down")) }
        val manager = HeartbeatManager(
            scope = backgroundScope,
            transport = transport,
            clock = { testScheduler.currentTime },
        )
        manager.start("session-1")
        runCurrent()
        assertEquals("DEGRADED", manager.diagnostics.value.state)
        manager.markRecovering()
        assertEquals("RECOVERING", manager.diagnostics.value.state)
        manager.stop()
        assertEquals("IDLE", manager.diagnostics.value.state)
    }
}
