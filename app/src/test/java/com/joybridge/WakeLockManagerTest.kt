package com.joybridge

import com.joybridge.power.WakeLockBackend
import com.joybridge.power.WakeLockManager
import com.joybridge.service.BackgroundConfig
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class WakeLockManagerTest {
    private class FakeBackend : WakeLockBackend {
        var failAcquire = false
        var held = false
        var acquireCalls = 0
        var releaseCalls = 0
        var lastTag: String? = null

        override fun acquire(tag: String): Boolean {
            acquireCalls++
            lastTag = tag
            if (failAcquire) return false
            held = true
            return true
        }

        override fun release() {
            releaseCalls++
            held = false
        }

        override fun isHeld(): Boolean = held
    }

    @Test
    fun acquireAndReleaseAreIdempotentWithFixedTag() {
        val backend = FakeBackend()
        var now = 1000L
        val manager = WakeLockManager(backend, clock = { now })
        assertEquals("JoyBridge:MappingCpu", manager.tag)
        assertEquals(BackgroundConfig.WAKE_LOCK_TAG, manager.tag)

        assertTrue(manager.acquire("test"))
        assertTrue(manager.isHeld())
        assertEquals(1, backend.acquireCalls)
        assertEquals("JoyBridge:MappingCpu", backend.lastTag)

        // 重复获取不产生第二个 WakeLock
        assertTrue(manager.acquire("test-again"))
        assertEquals(1, backend.acquireCalls)
        assertEquals(1, manager.diagnostics.value.holdCount)

        now = 3500L
        assertFalse(manager.release("test"))
        assertFalse(manager.isHeld())
        assertEquals(1, backend.releaseCalls)
        assertEquals(2500L, manager.diagnostics.value.totalHeldMs)
        assertEquals(1000L, manager.diagnostics.value.acquiredAtElapsedMs)
        assertEquals(3500L, manager.diagnostics.value.releasedAtElapsedMs)

        // 重复释放安全且不调用底层
        assertFalse(manager.release("again"))
        assertEquals(1, backend.releaseCalls)
        assertEquals(1, manager.diagnostics.value.releaseCount)
    }

    @Test
    fun setDesiredOnlyHoldsWhenRequested() {
        val backend = FakeBackend()
        var now = 0L
        val manager = WakeLockManager(backend, clock = { now })
        assertFalse(manager.setDesired(false, "idle"))
        assertFalse(manager.isHeld())
        assertEquals(0, backend.acquireCalls)

        assertTrue(manager.setDesired(true, "mapping active"))
        assertTrue(manager.isHeld())
        assertTrue(manager.diagnostics.value.requested)
        assertEquals(1, backend.acquireCalls)

        now = 5000L
        assertTrue(manager.setDesired(true, "still active"))
        assertEquals(1, backend.acquireCalls)
        assertEquals(5000L, manager.snapshot(now).totalHeldMs)

        now = 8000L
        assertFalse(manager.setDesired(false, "mapping stopped"))
        assertFalse(manager.isHeld())
        assertEquals(1, backend.releaseCalls)
        assertFalse(manager.diagnostics.value.requested)
        assertEquals(8000L, manager.snapshot(now).totalHeldMs)
    }

    @Test
    fun acquireFailureIsReportedAndNotHeld() {
        val backend = FakeBackend().apply { failAcquire = true }
        val manager = WakeLockManager(backend, clock = { 100L })
        assertFalse(manager.acquire("fail"))
        assertFalse(manager.isHeld())
        assertNotNull(manager.diagnostics.value.lastError)
        assertEquals(0, manager.diagnostics.value.holdCount)

        // 后续恢复成功时清除错误
        backend.failAcquire = false
        assertTrue(manager.acquire("retry"))
        assertTrue(manager.isHeld())
        assertNull(manager.diagnostics.value.lastError)
        assertEquals(1, manager.diagnostics.value.holdCount)
    }

    @Test
    fun accumulatesHeldDurationAcrossMultipleHolds() {
        val backend = FakeBackend()
        var now = 1000L
        val manager = WakeLockManager(backend, clock = { now })
        manager.acquire("first")
        now = 3500L
        manager.release("first")
        now = 5000L
        manager.acquire("second")
        val snapshot = manager.snapshot(7000L)
        assertEquals(2500L + 2000L, snapshot.totalHeldMs)
        assertEquals(2, snapshot.holdCount)
        assertEquals(1, snapshot.releaseCount)
        assertTrue(snapshot.held)
    }

    @Test
    fun releaseWithoutHoldDoesNotTouchBackend() {
        val backend = FakeBackend()
        val manager = WakeLockManager(backend, clock = { 0L })
        assertFalse(manager.release("none"))
        assertEquals(0, backend.releaseCalls)
        assertFalse(manager.diagnostics.value.held)
    }
}
