package com.joybridge

import com.joybridge.root.CommandExecutor
import com.joybridge.root.RootManager
import com.joybridge.root.RootResult
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class RootManagerTest {
    private class FakeExecutor(private val handler: (String) -> RootResult) : CommandExecutor {
        val executed = mutableListOf<String>()
        override fun execute(command: String, timeoutMs: Long): RootResult {
            executed += command
            return handler(command)
        }
    }

    @Test
    fun detectsMagiskRoot() = runTest {
        val executor = FakeExecutor { command ->
            when {
                command == "id" -> RootResult(0, "uid=0(root) gid=0(root) context=u:r:magisk:s0")
                command.startsWith("su -v") -> RootResult(0, "MAGISK 27.0")
                command.startsWith("getenforce") -> RootResult(0, "Enforcing")
                else -> RootResult(0, "")
            }
        }
        val state = RootManager(executor).detect()
        assertTrue(state.available)
        assertEquals("magisk", state.backend)
        assertEquals("Magisk", state.backendDisplayName)
        assertEquals(0, state.uid)
        assertEquals("Enforcing", state.selinux)
        assertNull(state.error)
    }

    @Test
    fun detectsKernelSuAndApatchAndStandardSu() = runTest {
        val manager = RootManager(FakeExecutor { RootResult(0, "") })
        assertEquals("kernelsu", manager.detectBackend("KernelSU 1.0", "uid=0"))
        assertEquals("apatch", manager.detectBackend("APatch 10", "uid=0"))
        assertEquals("magisk", manager.detectBackend("", "uid=0(root) context=u:r:magisk:s0"))
        assertEquals("su", manager.detectBackend("", "uid=0(root) context=u:r:su:s0"))
        assertEquals("su", manager.detectBackend("Superuser", "uid=0"))
    }

    @Test
    fun reportsUnavailableWhenSuMissing() = runTest {
        val executor = FakeExecutor { RootResult(-1, "无法启动 su: Cannot run program \"su\"") }
        val state = RootManager(executor).detect()
        assertFalse(state.available)
        assertEquals("none", state.backend)
        assertTrue(state.error!!.contains("su"))
    }

    @Test
    fun reportsUnavailableWhenNotRootUid() = runTest {
        val executor = FakeExecutor { command ->
            when {
                command == "id" -> RootResult(0, "uid=10123(u0_a123) gid=10123")
                else -> RootResult(0, "")
            }
        }
        val state = RootManager(executor).detect()
        assertFalse(state.available)
        assertEquals(10123, state.uid)
        assertTrue(state.error!!.contains("未获得 root 身份"))
    }

    @Test
    fun reportsTimeout() = runTest {
        val executor = FakeExecutor { RootResult(-1, "", timedOut = true) }
        val state = RootManager(executor).detect()
        assertFalse(state.available)
        assertTrue(state.error!!.contains("超时"))
    }

    @Test
    fun runAsRootPassesCommandThrough() = runTest {
        val executor = FakeExecutor { RootResult(0, "ok") }
        val result = RootManager(executor).runAsRoot("getenforce", 3000)
        assertTrue(result.ok)
        assertEquals("getenforce", executor.executed.last())
    }
}
