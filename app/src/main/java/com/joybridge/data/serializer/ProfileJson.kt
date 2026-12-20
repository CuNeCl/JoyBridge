package com.joybridge.data.serializer

import com.joybridge.domain.model.ProfileDto
import kotlinx.serialization.json.Json

/** 配置 JSON 编解码：严格模式，未知字段会被视为错误，避免拼写错误被静默忽略。 */
object ProfileJson {
    private val strictJson = Json {
        encodeDefaults = true
        explicitNulls = true
        ignoreUnknownKeys = false
        prettyPrint = true
        isLenient = false
    }

    private val lenientJson = Json {
        encodeDefaults = true
        explicitNulls = true
        ignoreUnknownKeys = true
        prettyPrint = true
    }

    fun encode(profile: ProfileDto): String = strictJson.encodeToString(ProfileDto.serializer(), profile)

    fun decode(text: String): Result<ProfileDto> = runCatching {
        strictJson.decodeFromString(ProfileDto.serializer(), text)
    }

    fun decodeLenient(text: String): Result<ProfileDto> = runCatching {
        lenientJson.decodeFromString(ProfileDto.serializer(), text)
    }
}
