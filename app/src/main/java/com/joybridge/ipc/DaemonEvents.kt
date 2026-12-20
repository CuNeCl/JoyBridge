package com.joybridge.ipc

import com.joybridge.domain.model.ControllerDeviceDto
import com.joybridge.domain.model.DaemonStatus
import com.joybridge.domain.model.InputStateDto
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.contentOrNull
import kotlinx.serialization.json.jsonPrimitive

sealed interface DaemonEvent {
    data class InputStateChanged(val state: InputStateDto) : DaemonEvent
    data class DeviceConnected(val device: ControllerDeviceDto) : DaemonEvent
    data class DeviceDisconnected(val groupId: String) : DaemonEvent
    data class MappingStarted(val status: DaemonStatus) : DaemonEvent
    data class MappingStopped(val reason: String, val emergency: Boolean, val code: String = "") : DaemonEvent
    data class ProfileChanged(val profileId: String, val name: String) : DaemonEvent
    data class EngineError(val code: String, val message: String) : DaemonEvent
    data class DiagnosticUpdated(val data: JsonObject) : DaemonEvent
    data class Unknown(val name: String, val data: JsonObject) : DaemonEvent
}

object DaemonJson {
    val json: Json = Json {
        ignoreUnknownKeys = true
        encodeDefaults = true
        explicitNulls = false
    }

    fun parseEvent(name: String, data: JsonObject): DaemonEvent = try {
        when (name) {
            "INPUT_STATE_CHANGED" -> DaemonEvent.InputStateChanged(json.decodeFromJsonElement(InputStateDto.serializer(), data))
            "DEVICE_CONNECTED" -> DaemonEvent.DeviceConnected(json.decodeFromJsonElement(ControllerDeviceDto.serializer(), data))
            "DEVICE_DISCONNECTED" -> DaemonEvent.DeviceDisconnected(data["groupId"]?.jsonPrimitive?.contentOrNull.orEmpty())
            "MAPPING_STARTED" -> DaemonEvent.MappingStarted(json.decodeFromJsonElement(DaemonStatus.serializer(), data))
            "MAPPING_STOPPED" -> DaemonEvent.MappingStopped(
                reason = data["reason"]?.jsonPrimitive?.contentOrNull.orEmpty(),
                emergency = data["emergency"]?.jsonPrimitive?.contentOrNull?.toBooleanStrictOrNull() ?: false,
                code = data["code"]?.jsonPrimitive?.contentOrNull.orEmpty(),
            )
            "PROFILE_CHANGED" -> DaemonEvent.ProfileChanged(
                profileId = data["profileId"]?.jsonPrimitive?.contentOrNull.orEmpty(),
                name = data["name"]?.jsonPrimitive?.contentOrNull.orEmpty(),
            )
            "ENGINE_ERROR" -> DaemonEvent.EngineError(
                code = data["code"]?.jsonPrimitive?.contentOrNull.orEmpty(),
                message = data["message"]?.jsonPrimitive?.contentOrNull.orEmpty(),
            )
            "DIAGNOSTIC_UPDATED" -> DaemonEvent.DiagnosticUpdated(data)
            else -> DaemonEvent.Unknown(name, data)
        }
    } catch (e: Exception) {
        DaemonEvent.Unknown(name, data)
    }
}
