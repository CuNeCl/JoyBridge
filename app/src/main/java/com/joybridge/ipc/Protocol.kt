package com.joybridge.ipc

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.booleanOrNull
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.contentOrNull
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.longOrNull
import kotlinx.serialization.json.put

object ProtocolConstants {
    const val VERSION = 1
    const val MAX_MESSAGE_BYTES = 64 * 1024
    const val DEFAULT_SOCKET_NAME = "joybridge-daemon-v1"

    val COMMANDS: Set<String> = setOf(
        "PING", "HEARTBEAT", "GET_STATUS", "LIST_DEVICES", "START_MAPPING", "STOP_MAPPING",
        "SELECT_DEVICE", "LOAD_PROFILE", "SAVE_PROFILE", "UPDATE_MAPPING", "SET_SENSITIVITY",
        "SET_DEADZONE", "START_CALIBRATION", "STOP_CALIBRATION", "GET_DIAGNOSTICS", "GET_LOGS",
        "GET_INPUT_STATE", "GET_RAW_EVENTS", "SUBSCRIBE_EVENTS", "UNSUBSCRIBE_EVENTS",
        "GET_INPUT_GROUPS", "START_INPUT_CAPTURE", "STOP_INPUT_CAPTURE", "GET_INPUT_CAPTURE",
        "EMERGENCY_STOP", "SHUTDOWN",
    )
}

class IpcProtocolException(message: String) : Exception(message)

class DaemonIpcException(val code: String, override val message: String) : Exception(message)

sealed interface IpcFrame {
    data class Response(
        val id: Long,
        val ok: Boolean,
        val data: JsonObject,
        val errorCode: String?,
        val errorMessage: String?,
    ) : IpcFrame

    data class Event(val event: String, val data: JsonObject) : IpcFrame
}

/** 与 Native ipc/Protocol.cpp 对应的帧编解码（4 字节大端长度 + JSON）。 */
object IpcCodec {
    private val json = Json { ignoreUnknownKeys = true }

    fun encodeRequest(command: String, id: Long, data: JsonObject = buildJsonObject { }): ByteArray {
        val body = buildJsonObject {
            put("v", ProtocolConstants.VERSION)
            put("type", "request")
            put("id", id)
            put("command", command)
            put("data", data)
        }.toString().toByteArray(Charsets.UTF_8)
        val out = ByteArray(4 + body.size)
        out[0] = (body.size ushr 24).toByte()
        out[1] = (body.size ushr 16).toByte()
        out[2] = (body.size ushr 8).toByte()
        out[3] = body.size.toByte()
        System.arraycopy(body, 0, out, 4, body.size)
        return out
    }

    /**
     * 从缓冲区提取所有完整帧，返回 (帧列表, 剩余未消费字节)。
     * 非法长度/JSON/版本/类型抛出 IpcProtocolException。
     */
    fun extractFrames(buffer: ByteArray): Pair<List<IpcFrame>, ByteArray> {
        val frames = mutableListOf<IpcFrame>()
        var offset = 0
        while (buffer.size - offset >= 4) {
            val length = ((buffer[offset].toInt() and 0xFF) shl 24) or
                ((buffer[offset + 1].toInt() and 0xFF) shl 16) or
                ((buffer[offset + 2].toInt() and 0xFF) shl 8) or
                (buffer[offset + 3].toInt() and 0xFF)
            if (length <= 0 || length > ProtocolConstants.MAX_MESSAGE_BYTES) {
                throw IpcProtocolException("消息长度非法: $length")
            }
            if (buffer.size - offset - 4 < length) {
                break
            }
            val payload = String(buffer, offset + 4, length, Charsets.UTF_8)
            frames += decodePayload(payload)
            offset += 4 + length
        }
        val remaining = if (offset >= buffer.size) ByteArray(0) else buffer.copyOfRange(offset, buffer.size)
        return frames to remaining
    }

    private fun decodePayload(payload: String): IpcFrame {
        val obj = try {
            json.parseToJsonElement(payload) as? JsonObject
        } catch (e: Exception) {
            null
        } ?: throw IpcProtocolException("消息不是合法 JSON 对象")
        val version = obj["v"]?.jsonPrimitive?.longOrNull?.toInt() ?: 0
        if (version != ProtocolConstants.VERSION) {
            throw IpcProtocolException("协议版本不匹配: 服务端=$version 客户端=${ProtocolConstants.VERSION}")
        }
        return when (obj["type"]?.jsonPrimitive?.contentOrNull) {
            "response" -> {
                val error = obj["error"] as? JsonObject
                IpcFrame.Response(
                    id = obj["id"]?.jsonPrimitive?.longOrNull ?: 0L,
                    ok = obj["ok"]?.jsonPrimitive?.booleanOrNull ?: false,
                    data = obj["data"] as? JsonObject ?: buildJsonObject { },
                    errorCode = error?.get("code")?.jsonPrimitive?.contentOrNull,
                    errorMessage = error?.get("message")?.jsonPrimitive?.contentOrNull,
                )
            }
            "event" -> {
                val event = obj["event"]?.jsonPrimitive?.contentOrNull
                    ?: throw IpcProtocolException("事件缺少 event 名称")
                IpcFrame.Event(event, obj["data"] as? JsonObject ?: buildJsonObject { })
            }
            else -> throw IpcProtocolException("未知消息类型")
        }
    }
}
