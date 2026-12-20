package com.joybridge.service

import kotlinx.serialization.Serializable
import kotlinx.serialization.encodeToString
import kotlinx.serialization.json.Json
import java.io.File
import java.nio.file.Files
import java.nio.file.StandardCopyOption

/**
 * 持久化的映射会话意图（用户意图 + 最近配置 + 会话标识），不是运行时真实状态。
 * 真实状态始终以 IPC 查询 Daemon 为准。
 */
@Serializable
data class MappingSessionState(
    val wasMappingActive: Boolean = false,
    val autoResume: Boolean = true,
    val profileId: String? = null,
    val controllerGroupId: String? = null,
    val sessionId: String? = null,
    val screenOffKeepAlive: Boolean = true,
    val lastKnownState: String = "STOPPED",
    val lastHeartbeatSequence: Long = 0,
    val serviceRestartCount: Int = 0,
    val updatedAtElapsedMs: Long = 0,
)

/**
 * 映射会话存储：单文件 JSON，临时文件 + 原子替换写入，损坏时安全回退默认值。
 * 单进程内使用（Service 与 UI 同进程），不涉及多进程 DataStore 问题。
 */
class MappingSessionStore(
    private val file: File,
    private val json: Json = Json {
        ignoreUnknownKeys = true
        encodeDefaults = true
        prettyPrint = true
    },
) {
    private val lock = Any()

    fun load(): MappingSessionState = synchronized(lock) {
        if (!file.exists()) return MappingSessionState()
        try {
            val text = file.readText(Charsets.UTF_8)
            if (text.isBlank()) return MappingSessionState()
            json.decodeFromString(MappingSessionState.serializer(), text)
        } catch (_: Exception) {
            MappingSessionState()
        }
    }

    fun save(state: MappingSessionState): Boolean = synchronized(lock) {
        try {
            file.parentFile?.mkdirs()
            val temp = File(file.parentFile, "${file.name}.tmp")
            temp.writeText(json.encodeToString(MappingSessionState.serializer(), state), Charsets.UTF_8)
            try {
                Files.move(
                    temp.toPath(),
                    file.toPath(),
                    StandardCopyOption.REPLACE_EXISTING,
                    StandardCopyOption.ATOMIC_MOVE,
                )
            } catch (_: Exception) {
                Files.move(temp.toPath(), file.toPath(), StandardCopyOption.REPLACE_EXISTING)
            }
            true
        } catch (_: Exception) {
            false
        }
    }

    fun clear(serviceRestartCount: Int = load().serviceRestartCount): Boolean =
        save(MappingSessionState(serviceRestartCount = serviceRestartCount))
}
