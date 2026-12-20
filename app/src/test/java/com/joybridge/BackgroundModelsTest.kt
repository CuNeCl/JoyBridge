package com.joybridge

import com.joybridge.diagnostics.BackgroundDiagnosticsSnapshot
import com.joybridge.diagnostics.BackgroundError
import com.joybridge.diagnostics.HeartbeatDiagnostics
import com.joybridge.domain.model.DaemonStatus
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.domain.model.HeartbeatAck
import com.joybridge.ipc.DaemonEvent
import com.joybridge.ipc.DaemonJson
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

class BackgroundModelsTest {
    private val json = Json { ignoreUnknownKeys = true; encodeDefaults = true; explicitNulls = false }

    @Test
    fun decodesHeartbeatAckWithSessionAndLeaseFields() {
        val raw = """{"accepted":true,"sessionId":"sess-1","leaseMs":45000,"leaseRemainingMs":44900,
            "mappingActive":true,"mappingState":"RUNNING","heartbeatSequence":12,"serverBootTimeMs":123456,
            "futureField":1}"""
        val ack = json.decodeFromString(HeartbeatAck.serializer(), raw)
        assertTrue(ack.accepted)
        assertEquals("sess-1", ack.sessionId)
        assertEquals(45000L, ack.leaseMs)
        assertEquals(44900L, ack.leaseRemainingMs)
        assertTrue(ack.mappingActive)
        assertEquals("RUNNING", ack.mappingState)
        assertEquals(12L, ack.heartbeatSequence)
        assertEquals(123456L, ack.serverBootTimeMs)
    }

    @Test
    fun decodesDaemonStatusWithBackgroundFields() {
        val raw = """{"daemonVersion":"0.1.0","protocolVersion":1,"running":true,"mappingActive":true,
            "exclusive":true,"mappingState":"RUNNING","leaseMs":45000,"leaseRemainingMs":42000,
            "sessionId":"sess-1","heartbeatType":"SERVICE_OWNER","heartbeatAcceptedCount":5,
            "heartbeatRejectedCount":2,"lastHeartbeatAgeMs":800,"heartbeatSequence":5,
            "lastStopReason":"用户停止映射","lastStopCode":"USER_STOP","serverBootTimeMs":99999}"""
        val status = json.decodeFromString(DaemonStatus.serializer(), raw)
        assertTrue(status.mappingActive)
        assertEquals(42000L, status.leaseRemainingMs)
        assertEquals("sess-1", status.sessionId)
        assertEquals("SERVICE_OWNER", status.heartbeatType)
        assertEquals(5L, status.heartbeatAcceptedCount)
        assertEquals(2L, status.heartbeatRejectedCount)
        assertEquals(800L, status.lastHeartbeatAgeMs)
        assertEquals(5L, status.heartbeatSequence)
        assertEquals("USER_STOP", status.lastStopCode)
    }

    @Test
    fun parsesMappingStoppedEventCode() {
        val data = Json.parseToJsonElement(
            """{"reason":"Daemon 心跳租约超时，映射已安全停止","emergency":false,"code":"DAEMON_HEARTBEAT_TIMEOUT"}""",
        ) as JsonObject
        val event = DaemonJson.parseEvent("MAPPING_STOPPED", data)
        assertTrue(event is DaemonEvent.MappingStopped)
        val stopped = event as DaemonEvent.MappingStopped
        assertEquals("DAEMON_HEARTBEAT_TIMEOUT", stopped.code)
        assertFalse(stopped.emergency)
        assertTrue(stopped.reason.contains("心跳租约超时"))
    }

    @Test
    fun diagnosticsSnapshotSerializesAllSections() {
        val snapshot = BackgroundDiagnosticsSnapshot(
            heartbeat = HeartbeatDiagnostics(state = "HEALTHY", successCount = 10, daemonLeaseRemainingMs = 44000),
            error = BackgroundError(code = "IPC_CONNECTION_LOST", message = "连接已断开", recoveryResult = "已恢复"),
        )
        val text = snapshot.toJson()
        assertTrue(text.contains("\"service\""))
        assertTrue(text.contains("\"heartbeat\""))
        assertTrue(text.contains("\"daemon\""))
        assertTrue(text.contains("\"wakeLock\""))
        assertTrue(text.contains("\"power\""))
        assertTrue(text.contains("\"recovery\""))
        assertTrue(text.contains("HEALTHY"))
        assertTrue(text.contains("IPC_CONNECTION_LOST"))
        assertTrue(text.contains("JoyBridge:MappingCpu"))
    }

    @Test
    fun errorMessagesCoverBackgroundErrorTaxonomy() {
        val codes = listOf(
            "SERVICE_DESTROYED",
            "HEARTBEAT_SEND_FAILED",
            "DAEMON_HEARTBEAT_TIMEOUT",
            "IPC_CONNECTION_LOST",
            "ROOT_SESSION_FAILED",
            "DAEMON_PROCESS_EXITED",
            "WAKELOCK_NOT_HELD",
            "LOW_POWER_STANDBY_RESTRICTED",
            "DEVICE_IDLE_RESTRICTED",
            "CONTROLLER_DISCONNECTED",
            "MAPPING_SESSION_EXPIRED",
            "AUTO_RECOVERY_FAILED",
        )
        for (code in codes) {
            val text = ErrorMessages.zh(code)
            assertNotNull(text)
            assertFalse("错误码 $code 缺少中文说明", text == "发生未知错误。")
        }
        assertTrue(ErrorMessages.zh("DAEMON_HEARTBEAT_TIMEOUT").contains("心跳租约超时"))
    }
}
