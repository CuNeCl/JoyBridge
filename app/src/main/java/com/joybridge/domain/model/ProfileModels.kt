package com.joybridge.domain.model

import kotlinx.serialization.Serializable

/** 与 docs/CONFIG_SCHEMA.md 及 Native ConfigLoader 完全对应的配置模型。 */
@Serializable
data class DeviceMatcherDto(
    val bus: String = "any",
    val vendorId: Int? = null,
    val productId: Int? = null,
    val nameContains: String? = null,
)

@Serializable
data class ProfileSettingsDto(
    val deadzone: Float = 0.15f,
    val squareDeadzone: Boolean = false,
    val sensitivity: Float = 1.0f,
    val acceleration: Float = 1.2f,
    val curveGamma: Float = 2.0f,
    val outputRate: Int = 120,
    val triggerThreshold: Float = 0.5f,
    val triggerReleaseThreshold: Float = 0.35f,
    val mouseSpeed: Float = 1200f,
    val scrollSpeed: Float = 8f,
    val wasdEnterThreshold: Float = 0.5f,
    val wasdExitThreshold: Float = 0.35f,
    val triggerMode: String = "auto",
)

@Serializable
data class MappingSourceDto(
    val type: String,
    val code: String,
)

@Serializable
data class MappingActionDto(
    val type: String,
    val code: String? = null,
    val codes: List<String>? = null,
    val sensitivity: Float? = null,
    val amount: Float? = null,
    val invertX: Boolean? = null,
    val invertY: Boolean? = null,
    val threshold: Float? = null,
    val releaseThreshold: Float? = null,
)

@Serializable
data class MappingDto(
    val id: String,
    val source: MappingSourceDto,
    val require: List<String>? = null,
    val mode: String = "hold",
    val action: MappingActionDto,
    val repeatIntervalMs: Int? = null,
    val longPressMs: Int? = null,
    val tapDurationMs: Int? = null,
)

@Serializable
data class ProfileDto(
    val schemaVersion: Int = 1,
    val profileId: String,
    val name: String,
    val description: String = "",
    val enabled: Boolean = true,
    val deviceMatcher: DeviceMatcherDto = DeviceMatcherDto(),
    val settings: ProfileSettingsDto = ProfileSettingsDto(),
    val mappings: List<MappingDto> = emptyList(),
)

data class ProfileSummary(
    val profileId: String,
    val name: String,
    val description: String,
    val enabled: Boolean,
    val isDefault: Boolean,
    val mappingCount: Int,
    val updatedAt: Long,
)
