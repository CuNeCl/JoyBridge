package com.joybridge

import com.joybridge.ipc.IpcCodec
import com.joybridge.ipc.IpcFrame
import com.joybridge.ipc.IpcProtocolException
import com.joybridge.ipc.ProtocolConstants
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test

class IpcProtocolTest {
    private fun frame(payload: String): ByteArray {
        val body = payload.toByteArray(Charsets.UTF_8)
        val out = ByteArray(4 + body.size)
        out[0] = (body.size ushr 24).toByte()
        out[1] = (body.size ushr 16).toByte()
        out[2] = (body.size ushr 8).toByte()
        out[3] = body.size.toByte()
        System.arraycopy(body, 0, out, 4, body.size)
        return out
    }

    @Test
    fun encodeRequestUsesBigEndianLengthPrefix() {
        val bytes = IpcCodec.encodeRequest("PING", 7, buildJsonObject { put("k", "v") })
        val length = ((bytes[0].toInt() and 0xFF) shl 24) or
            ((bytes[1].toInt() and 0xFF) shl 16) or
            ((bytes[2].toInt() and 0xFF) shl 8) or
            (bytes[3].toInt() and 0xFF)
        assertEquals(bytes.size - 4, length)
        val body = String(bytes, 4, length, Charsets.UTF_8)
        assertTrue(body.contains("\"v\":1"))
        assertTrue(body.contains("\"type\":\"request\""))
        assertTrue(body.contains("\"command\":\"PING\""))
        assertTrue(body.contains("\"id\":7"))
    }

    @Test
    fun decodesResponseAndEventFrames() {
        val okFrame = frame("""{"v":1,"type":"response","id":5,"ok":true,"data":{"mappingActive":true}}""")
        val (frames, rest) = IpcCodec.extractFrames(okFrame)
        assertEquals(1, frames.size)
        assertEquals(0, rest.size)
        val response = frames[0] as IpcFrame.Response
        assertTrue(response.ok)
        assertEquals(5L, response.id)
        assertTrue(response.data["mappingActive"].toString().contains("true"))

        val errFrame = frame("""{"v":1,"type":"response","id":6,"ok":false,"data":{},"error":{"code":"CONFIG_INVALID","message":"bad"}}""")
        val errResponse = IpcCodec.extractFrames(errFrame).first[0] as IpcFrame.Response
        assertFalse(errResponse.ok)
        assertEquals("CONFIG_INVALID", errResponse.errorCode)
        assertEquals("bad", errResponse.errorMessage)

        val eventFrame = frame("""{"v":1,"type":"event","event":"DEVICE_CONNECTED","data":{"name":"pad"}}""")
        val event = IpcCodec.extractFrames(eventFrame).first[0] as IpcFrame.Event
        assertEquals("DEVICE_CONNECTED", event.event)
        assertEquals("pad", event.data["name"].toString().trim('"'))
    }

    @Test
    fun handlesPartialAndConcatenatedFrames() {
        val f1 = frame("""{"v":1,"type":"response","id":1,"ok":true,"data":{}}""")
        val f2 = frame("""{"v":1,"type":"event","event":"MAPPING_STARTED","data":{}}""")
        val partial = f1.copyOfRange(0, f1.size - 3)
        val (frames, rest) = IpcCodec.extractFrames(partial)
        assertTrue(frames.isEmpty())
        assertEquals(partial.size, rest.size)

        val combined = f1 + f2 + f2.copyOfRange(0, 5)
        val (all, remaining) = IpcCodec.extractFrames(combined)
        assertEquals(2, all.size)
        assertEquals(5, remaining.size)
    }

    @Test
    fun rejectsInvalidFrames() {
        // 长度超限
        val huge = byteArrayOf(0x00, 0x10, 0x00, 0x01)
        try {
            IpcCodec.extractFrames(huge)
            fail("expected IpcProtocolException")
        } catch (e: IpcProtocolException) {
            assertTrue(e.message!!.contains("消息长度非法"))
        }
        // 零长度
        try {
            IpcCodec.extractFrames(byteArrayOf(0, 0, 0, 0))
            fail("expected IpcProtocolException")
        } catch (e: IpcProtocolException) {
            assertNotNull(e.message)
        }
        // 版本不匹配
        try {
            IpcCodec.extractFrames(frame("""{"v":99,"type":"response","id":1,"ok":true,"data":{}}"""))
            fail("expected IpcProtocolException")
        } catch (e: IpcProtocolException) {
            assertTrue(e.message!!.contains("协议版本不匹配"))
        }
        // 非法 JSON
        try {
            IpcCodec.extractFrames(frame("{broken"))
            fail("expected IpcProtocolException")
        } catch (e: IpcProtocolException) {
            assertNotNull(e.message)
        }
    }

    @Test
    fun commandWhitelistContainsProtocolCommands() {
        val required = setOf(
            "PING", "HEARTBEAT", "GET_STATUS", "LIST_DEVICES", "START_MAPPING", "STOP_MAPPING",
            "SELECT_DEVICE", "LOAD_PROFILE", "SAVE_PROFILE", "UPDATE_MAPPING", "SET_SENSITIVITY",
            "SET_DEADZONE", "START_CALIBRATION", "STOP_CALIBRATION", "GET_DIAGNOSTICS", "GET_LOGS",
            "EMERGENCY_STOP", "SHUTDOWN", "SUBSCRIBE_EVENTS",
            "GET_INPUT_GROUPS", "START_INPUT_CAPTURE", "STOP_INPUT_CAPTURE", "GET_INPUT_CAPTURE",
        )
        assertTrue(ProtocolConstants.COMMANDS.containsAll(required))
        assertFalse(ProtocolConstants.COMMANDS.contains("SHELL"))
        assertFalse(ProtocolConstants.COMMANDS.contains("EXEC"))
    }

    @Test
    fun decodesJsonDataObject() {
        val json: JsonObject = buildJsonObject { put("value", 1.5) }
        assertEquals("1.5", json["value"].toString())
    }
}
