package com.joybridge

import com.joybridge.domain.model.DaemonStatus
import com.joybridge.ipc.DaemonIpcException
import com.joybridge.service.DaemonRecoveryManager
import com.joybridge.service.RecoveryOperations
import com.joybridge.service.RecoveryOutcome
import com.joybridge.service.RecoveryRequest
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.launch
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

@OptIn(ExperimentalCoroutinesApi::class)
class DaemonRecoveryManagerTest {
    private class FakeRecoveryOps(var now: () -> Long = { 0L }) : RecoveryOperations {
        var reachable = false
        var rootAvailable = true
        var processRunning = true
        var statusHandler: () -> Result<DaemonStatus> = {
            Result.failure(DaemonIpcException("IPC_FAILED", "not connected"))
        }
        var ensureResult: () -> Result<Unit> = { Result.success(Unit) }
        var loadProfileResult: () -> Result<Unit> = { Result.success(Unit) }
        var startMappingHandler: (String) -> Result<DaemonStatus> = { sessionId ->
            Result.success(
                DaemonStatus(
                    running = true,
                    mappingActive = true,
                    exclusive = true,
                    mappingState = "RUNNING",
                    sessionId = sessionId,
                    activeDevice = "controller-001",
                    profileId = "desktop_control",
                ),
            )
        }
        var stopResult: () -> Result<DaemonStatus> = { Result.success(DaemonStatus()) }

        val reachableTimes = mutableListOf<Long>()
        var ensureCalls = 0
        var loadProfileCalls = 0
        val startSessionIds = mutableListOf<String>()

        override suspend fun isSocketReachable(): Boolean {
            reachableTimes += now()
            return reachable
        }

        override suspend fun queryStatus(): Result<DaemonStatus> = statusHandler()

        override suspend fun isRootAvailable(): Boolean = rootAvailable

        override suspend fun isDaemonProcessRunning(): Boolean = processRunning

        override suspend fun ensureDaemonRunning(): Result<Unit> {
            ensureCalls++
            return ensureResult()
        }

        override suspend fun loadProfile(profileId: String): Result<Unit> {
            loadProfileCalls++
            return loadProfileResult()
        }

        override suspend fun startMapping(sessionId: String, leaseMs: Long): Result<DaemonStatus> {
            startSessionIds += sessionId
            return startMappingHandler(sessionId)
        }

        override suspend fun stopMapping(): Result<DaemonStatus> = stopResult()
    }

    private fun activeStatus(sessionId: String) = DaemonStatus(
        running = true,
        mappingActive = true,
        exclusive = true,
        mappingState = "RUNNING",
        sessionId = sessionId,
        activeDevice = "controller-001",
        profileId = "desktop_control",
    )

    @Test
    fun resumesExistingSessionWithoutRestartingMapping() = runTest {
        val ops = FakeRecoveryOps { testScheduler.currentTime }
        ops.reachable = true
        ops.statusHandler = { Result.success(activeStatus("session-1")) }
        val manager = DaemonRecoveryManager(ops, clock = { testScheduler.currentTime })
        val outcome = manager.recover(RecoveryRequest(sessionId = "session-1", profileId = "desktop_control"))
        assertTrue(outcome is RecoveryOutcome.ResumedExistingSession)
        assertEquals("session-1", (outcome as RecoveryOutcome.ResumedExistingSession).status.sessionId)
        // 原会话仍在映射：不得重复 START_MAPPING、不得重启 Daemon
        assertEquals(0, ops.ensureCalls)
        assertTrue(ops.startSessionIds.isEmpty())
        assertEquals(0, ops.loadProfileCalls)
        val d = manager.diagnostics.value
        assertEquals(1, d.reconnectCount)
        assertEquals(0, d.restartCount)
        assertEquals("RESUMED_EXISTING_SESSION", d.lastOutcome)
        assertNull(d.lastErrorCode)
    }

    @Test
    fun rejectsSessionOwnedByAnotherOwner() = runTest {
        val ops = FakeRecoveryOps { testScheduler.currentTime }
        ops.reachable = true
        ops.statusHandler = { Result.success(activeStatus("other-session")) }
        val manager = DaemonRecoveryManager(ops, clock = { testScheduler.currentTime })
        val outcome = manager.recover(RecoveryRequest(sessionId = "session-1", profileId = "p"))
        assertTrue(outcome is RecoveryOutcome.Failed)
        assertEquals("MAPPING_SESSION_EXPIRED", (outcome as RecoveryOutcome.Failed).code)
        assertTrue(ops.startSessionIds.isEmpty())
        assertEquals(0, ops.ensureCalls)
        assertEquals("FAILED", manager.diagnostics.value.lastOutcome)
    }

    @Test
    fun retriesSocketErrorsWithExponentialBackoffThenResumes() = runTest {
        val ops = FakeRecoveryOps { testScheduler.currentTime }
        ops.reachable = false
        ops.processRunning = true
        ops.rootAvailable = true
        val manager = DaemonRecoveryManager(ops, clock = { testScheduler.currentTime })
        var outcome: RecoveryOutcome? = null
        val job = launch {
            outcome = manager.recover(RecoveryRequest(sessionId = "session-1", profileId = "p"))
        }
        runCurrent()
        assertEquals(listOf(0L), ops.reachableTimes)

        advanceTimeBy(1000)
        runCurrent()
        assertEquals(listOf(0L, 1000L), ops.reachableTimes)

        advanceTimeBy(2000)
        runCurrent()
        assertEquals(listOf(0L, 1000L, 3000L), ops.reachableTimes)

        advanceTimeBy(4000)
        runCurrent()
        assertEquals(listOf(0L, 1000L, 3000L, 7000L), ops.reachableTimes)

        // 第 5 次尝试前恢复连通且原会话仍在映射
        ops.reachable = true
        ops.statusHandler = { Result.success(activeStatus("session-1")) }
        advanceTimeBy(8000)
        runCurrent()
        assertEquals(listOf(0L, 1000L, 3000L, 7000L, 15000L), ops.reachableTimes)
        job.join()
        assertTrue(outcome is RecoveryOutcome.ResumedExistingSession)
        assertEquals(5, manager.diagnostics.value.reconnectCount)
        assertEquals(0, manager.diagnostics.value.restartCount)
    }

    @Test
    fun daemonProcessExitedTriggersFullRestartWithNewSession() = runTest {
        val ops = FakeRecoveryOps { testScheduler.currentTime }
        ops.reachable = false
        ops.processRunning = false
        ops.rootAvailable = true
        val manager = DaemonRecoveryManager(
            ops,
            clock = { testScheduler.currentTime },
            sessionIdFactory = { "new-session-1" },
        )
        val outcome = manager.recover(RecoveryRequest(sessionId = "old-session", profileId = "desktop_control"))
        assertTrue(outcome is RecoveryOutcome.RestartedMapping)
        val restarted = outcome as RecoveryOutcome.RestartedMapping
        assertEquals("new-session-1", restarted.newSessionId)
        assertEquals(listOf("new-session-1"), ops.startSessionIds)
        assertEquals(1, ops.ensureCalls)
        assertEquals(1, ops.loadProfileCalls)
        val d = manager.diagnostics.value
        assertEquals(1, d.restartCount)
        assertEquals(1, d.restartsInWindow)
        assertEquals("RESTARTED_MAPPING", d.lastOutcome)
    }

    @Test
    fun reachableButMappingStoppedTriggersFullRestart() = runTest {
        val ops = FakeRecoveryOps { testScheduler.currentTime }
        ops.reachable = true
        ops.statusHandler = {
            Result.success(
                DaemonStatus(
                    running = true,
                    mappingActive = false,
                    mappingState = "STOPPED",
                    sessionId = null,
                    lastStopCode = "DAEMON_HEARTBEAT_TIMEOUT",
                ),
            )
        }
        val manager = DaemonRecoveryManager(
            ops,
            clock = { testScheduler.currentTime },
            sessionIdFactory = { "new-session-2" },
        )
        val outcome = manager.recover(RecoveryRequest(sessionId = "old-session", profileId = "desktop_control"))
        assertTrue(outcome is RecoveryOutcome.RestartedMapping)
        assertEquals("new-session-2", (outcome as RecoveryOutcome.RestartedMapping).newSessionId)
        assertEquals(1, ops.ensureCalls)
        assertEquals(1, ops.loadProfileCalls)
    }

    @Test
    fun limitsFullRestartsToThreePerFiveMinutes() = runTest {
        val ops = FakeRecoveryOps { testScheduler.currentTime }
        ops.reachable = true
        ops.statusHandler = {
            Result.success(DaemonStatus(running = true, mappingActive = false, mappingState = "STOPPED"))
        }
        // ensureDaemonRunning 失败：每次尝试都消耗一次完整重启额度并按退避重试
        ops.ensureResult = { Result.failure(IllegalStateException("daemon start failed")) }
        val manager = DaemonRecoveryManager(ops, clock = { testScheduler.currentTime })
        var outcome: RecoveryOutcome? = null
        val job = launch {
            outcome = manager.recover(RecoveryRequest(sessionId = "old", profileId = "p"))
        }
        runCurrent()
        advanceTimeBy(1000); runCurrent()
        advanceTimeBy(2000); runCurrent()
        advanceTimeBy(4000); runCurrent()
        job.join()
        assertTrue(outcome is RecoveryOutcome.Failed)
        val failed = outcome as RecoveryOutcome.Failed
        assertEquals("AUTO_RECOVERY_FAILED", failed.code)
        assertEquals(4, failed.attempts)
        assertEquals(3, ops.ensureCalls)
        assertEquals(3, manager.diagnostics.value.restartCount)
        assertEquals(3, manager.diagnostics.value.restartsInWindow)
    }

    @Test
    fun rootUnavailableFailsFastWithoutFakeSuccess() = runTest {
        val ops = FakeRecoveryOps { testScheduler.currentTime }
        ops.reachable = false
        ops.rootAvailable = false
        ops.processRunning = false
        val manager = DaemonRecoveryManager(ops, clock = { testScheduler.currentTime })
        val outcome = manager.recover(RecoveryRequest(sessionId = "s", profileId = "p"))
        assertTrue(outcome is RecoveryOutcome.Failed)
        assertEquals("ROOT_SESSION_FAILED", (outcome as RecoveryOutcome.Failed).code)
        assertEquals(1, outcome.attempts)
        assertEquals(0, ops.ensureCalls)
        assertTrue(ops.startSessionIds.isEmpty())
    }

    @Test
    fun exclusiveFailureStopsRecoveryWithoutInfiniteRetry() = runTest {
        val ops = FakeRecoveryOps { testScheduler.currentTime }
        ops.reachable = false
        ops.processRunning = false
        ops.rootAvailable = true
        ops.startMappingHandler = { Result.failure(DaemonIpcException("EXCLUSIVE_INPUT_FAILED", "grab failed")) }
        val manager = DaemonRecoveryManager(
            ops,
            clock = { testScheduler.currentTime },
            sessionIdFactory = { "new-session-x" },
        )
        val outcome = manager.recover(RecoveryRequest(sessionId = "old", profileId = "p"))
        assertTrue(outcome is RecoveryOutcome.Failed)
        assertEquals("EXCLUSIVE_INPUT_FAILED", (outcome as RecoveryOutcome.Failed).code)
        assertEquals(1, ops.startSessionIds.size)
        assertEquals(1, ops.ensureCalls)
        assertEquals(1, manager.diagnostics.value.restartCount)
    }

    @Test
    fun controllerDisconnectedStopsRecovery() = runTest {
        val ops = FakeRecoveryOps { testScheduler.currentTime }
        ops.reachable = false
        ops.processRunning = false
        ops.startMappingHandler = { Result.failure(DaemonIpcException("CONTROLLER_GROUP_NOT_FOUND", "no controller")) }
        val manager = DaemonRecoveryManager(
            ops,
            clock = { testScheduler.currentTime },
            sessionIdFactory = { "new-session-y" },
        )
        val outcome = manager.recover(RecoveryRequest(sessionId = "old", profileId = "p"))
        assertTrue(outcome is RecoveryOutcome.Failed)
        assertEquals("CONTROLLER_DISCONNECTED", (outcome as RecoveryOutcome.Failed).code)
        assertEquals(1, ops.startSessionIds.size)
    }

    @Test
    fun autoResumeDisabledDoesNotRestartMapping() = runTest {
        val ops = FakeRecoveryOps { testScheduler.currentTime }
        ops.reachable = true
        ops.statusHandler = {
            Result.success(DaemonStatus(running = true, mappingActive = false, mappingState = "STOPPED"))
        }
        val manager = DaemonRecoveryManager(ops, clock = { testScheduler.currentTime })
        val outcome = manager.recover(
            RecoveryRequest(sessionId = "old", profileId = "p", autoResume = false),
        )
        assertTrue(outcome is RecoveryOutcome.Failed)
        assertEquals("MAPPING_SESSION_EXPIRED", (outcome as RecoveryOutcome.Failed).code)
        assertEquals(0, ops.ensureCalls)
        assertTrue(ops.startSessionIds.isEmpty())
    }

    @Test
    fun configReloadFailureStopsRecovery() = runTest {
        val ops = FakeRecoveryOps { testScheduler.currentTime }
        ops.reachable = false
        ops.processRunning = false
        ops.loadProfileResult = { Result.failure(DaemonIpcException("CONFIG_INVALID", "missing profile")) }
        val manager = DaemonRecoveryManager(
            ops,
            clock = { testScheduler.currentTime },
            sessionIdFactory = { "new-session-z" },
        )
        val outcome = manager.recover(RecoveryRequest(sessionId = "old", profileId = "missing"))
        assertTrue(outcome is RecoveryOutcome.Failed)
        assertEquals("CONFIG_INVALID", (outcome as RecoveryOutcome.Failed).code)
        assertTrue(ops.startSessionIds.isEmpty())
    }
}
