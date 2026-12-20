package com.joybridge

import com.joybridge.service.MappingSessionState
import com.joybridge.service.MappingSessionStore
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.nio.file.Files

class MappingSessionStoreTest {
    private fun tempFile(): File {
        val dir = Files.createTempDirectory("jb-session-test").toFile()
        return File(dir, "mapping_session.json")
    }

    @Test
    fun saveAndLoadRoundTrip() {
        val file = tempFile()
        val store = MappingSessionStore(file)
        val state = MappingSessionState(
            wasMappingActive = true,
            autoResume = true,
            profileId = "desktop_control",
            controllerGroupId = "controller-001",
            sessionId = "session-uuid-1",
            screenOffKeepAlive = true,
            lastKnownState = "RUNNING",
            lastHeartbeatSequence = 42,
            serviceRestartCount = 2,
            updatedAtElapsedMs = 123456,
        )
        assertTrue(store.save(state))
        val loaded = store.load()
        assertEquals(state, loaded)
        assertTrue(file.exists())
        assertFalse(File(file.parentFile, "${file.name}.tmp").exists())
    }

    @Test
    fun clearResetsIntentButKeepsRestartCount() {
        val file = tempFile()
        val store = MappingSessionStore(file)
        store.save(
            MappingSessionState(
                wasMappingActive = true,
                profileId = "p1",
                sessionId = "s1",
                serviceRestartCount = 4,
                lastKnownState = "RUNNING",
            ),
        )
        assertTrue(store.clear())
        val cleared = store.load()
        assertFalse(cleared.wasMappingActive)
        assertNull(cleared.sessionId)
        assertNull(cleared.profileId)
        assertEquals("STOPPED", cleared.lastKnownState)
        assertEquals(4, cleared.serviceRestartCount)
    }

    @Test
    fun missingOrCorruptedFileFallsBackToDefault() {
        val file = tempFile()
        val store = MappingSessionStore(file)
        assertEquals(MappingSessionState(), store.load())

        file.writeText("{not valid json", Charsets.UTF_8)
        val loaded = store.load()
        assertEquals(MappingSessionState(), loaded)
        assertFalse(loaded.wasMappingActive)
    }

    @Test
    fun secondSaveOverwritesPreviousState() {
        val file = tempFile()
        val store = MappingSessionStore(file)
        store.save(MappingSessionState(wasMappingActive = true, sessionId = "old", serviceRestartCount = 1))
        store.save(MappingSessionState(wasMappingActive = true, sessionId = "new", serviceRestartCount = 2))
        val loaded = store.load()
        assertEquals("new", loaded.sessionId)
        assertEquals(2, loaded.serviceRestartCount)
    }
}
