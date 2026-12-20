package com.joybridge.data.repository

import androidx.room.withTransaction
import com.joybridge.data.DefaultProfiles
import com.joybridge.data.database.JoyBridgeDatabase
import com.joybridge.data.database.ProfileDao
import com.joybridge.data.database.ProfileEntity
import com.joybridge.data.serializer.ProfileJson
import com.joybridge.data.serializer.ProfileValidator
import com.joybridge.domain.model.ProfileDto
import com.joybridge.domain.model.ProfileSummary
import com.joybridge.domain.repository.ProfileRepository
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.map

class ProfileRepositoryImpl(
    private val dao: ProfileDao,
    private val runInTransaction: suspend (suspend () -> Unit) -> Unit,
) : ProfileRepository {
    constructor(database: JoyBridgeDatabase) : this(
        database.profileDao(),
        { block -> database.withTransaction { block() } },
    )

    override val profiles: Flow<List<ProfileSummary>> = dao.observeAll().map { list ->
        list.map { entity ->
            ProfileSummary(
                profileId = entity.profileId,
                name = entity.name,
                description = entity.description,
                enabled = entity.enabled,
                isDefault = entity.isDefault,
                mappingCount = entity.mappingCount,
                updatedAt = entity.updatedAt,
            )
        }
    }

    override suspend fun ensureSeeded() {
        if (dao.count() > 0) return
        val entities = DefaultProfiles.defaultProfiles().map { (profile, isDefault) ->
            profile.toEntity(isDefault = isDefault, updatedAt = System.currentTimeMillis())
        }
        dao.upsertAll(entities)
    }

    override suspend fun getProfile(profileId: String): ProfileDto? {
        ensureSeeded()
        val entity = dao.get(profileId) ?: return null
        return ProfileJson.decode(entity.json).getOrNull()
    }

    override suspend fun getDefaultProfile(): ProfileDto? {
        ensureSeeded()
        val entity = dao.getDefault() ?: dao.getAll().firstOrNull() ?: return null
        return ProfileJson.decode(entity.json).getOrNull()
    }

    override suspend fun save(profile: ProfileDto): Result<Unit> = runCatching {
        ensureSeeded()
        val errors = ProfileValidator.validate(profile)
        if (errors.isNotEmpty()) {
            throw IllegalArgumentException(errors.joinToString("；"))
        }
        val existing = dao.get(profile.profileId)
        val isDefault = existing?.isDefault ?: false
        dao.upsert(profile.toEntity(isDefault = isDefault, updatedAt = System.currentTimeMillis()))
    }

    override suspend fun delete(profileId: String): Result<Unit> = runCatching {
        ensureSeeded()
        val all = dao.getAll()
        if (all.size <= 1) throw IllegalStateException("至少需要保留一个配置文件")
        val target = dao.get(profileId) ?: return@runCatching
        runInTransaction {
            dao.delete(profileId)
            if (target.isDefault) {
                val next = dao.getAll().firstOrNull() ?: return@runInTransaction
                dao.clearDefault()
                dao.markDefault(next.profileId)
            }
        }
    }

    override suspend fun duplicate(profileId: String, newName: String): Result<ProfileDto> = runCatching {
        ensureSeeded()
        val source = getProfile(profileId) ?: throw IllegalStateException("原配置不存在")
        val newId = generateUniqueId(profileId)
        val copy = source.copy(
            profileId = newId,
            name = newName.ifBlank { "${source.name} 副本" },
        )
        val errors = ProfileValidator.validate(copy)
        if (errors.isNotEmpty()) throw IllegalArgumentException(errors.joinToString("；"))
        dao.upsert(copy.toEntity(isDefault = false, updatedAt = System.currentTimeMillis()))
        copy
    }

    override suspend fun rename(profileId: String, newName: String): Result<Unit> = runCatching {
        ensureSeeded()
        val name = newName.trim()
        if (name.isEmpty()) throw IllegalArgumentException("名称不能为空")
        val profile = getProfile(profileId) ?: throw IllegalStateException("配置不存在")
        val updated = profile.copy(name = name)
        dao.upsert(updated.toEntity(isDefault = dao.get(profileId)?.isDefault ?: false, updatedAt = System.currentTimeMillis()))
    }

    override suspend fun setDefault(profileId: String): Result<Unit> = runCatching {
        ensureSeeded()
        val target = dao.get(profileId) ?: throw IllegalStateException("配置不存在")
        runInTransaction {
            dao.clearDefault()
            dao.markDefault(profileId)
            // 重新写回以确保 Flow 观察到 isDefault 变化
            dao.upsert(target.copy(isDefault = true))
        }
    }

    override suspend fun importJson(text: String): Result<ProfileDto> = runCatching {
        ensureSeeded()
        val decoded = ProfileJson.decode(text).getOrElse { error ->
            throw IllegalArgumentException(ProfileValidator.decodeErrorToMessage(error))
        }
        val errors = ProfileValidator.validate(decoded)
        if (errors.isNotEmpty()) throw IllegalArgumentException(errors.joinToString("；"))
        // 导入失败不会覆盖当前有效配置：全部校验通过后才写入
        val existingIds = dao.getAll().map { it.profileId }.toSet()
        val finalProfile = if (decoded.profileId in existingIds) {
            decoded.copy(profileId = generateUniqueId(decoded.profileId), name = "${decoded.name}（导入）")
        } else {
            decoded
        }
        dao.upsert(finalProfile.toEntity(isDefault = false, updatedAt = System.currentTimeMillis()))
        finalProfile
    }

    override suspend fun exportJson(profileId: String): Result<String> = runCatching {
        val profile = getProfile(profileId) ?: throw IllegalStateException("配置不存在")
        ProfileJson.encode(profile)
    }

    override suspend fun restoreDefaults(): Result<Unit> = runCatching {
        val now = System.currentTimeMillis()
        val defaults = DefaultProfiles.defaultProfiles()
        val existing = dao.getAll().associateBy { it.profileId }
        runInTransaction {
            // 恢复默认配置：重建内置示例，保留用户自建的其他配置
            for ((profile, isDefault) in defaults) {
                val keepDefault = existing[profile.profileId]?.isDefault ?: isDefault
                dao.upsert(profile.toEntity(isDefault = keepDefault, updatedAt = now))
            }
            if (dao.getDefault() == null) {
                val first = dao.getAll().firstOrNull() ?: return@runInTransaction
                dao.markDefault(first.profileId)
            }
        }
    }

    private suspend fun generateUniqueId(base: String): String {
        val existingIds = dao.getAll().map { it.profileId }.toSet()
        var index = 2
        while (true) {
            val candidate = "${base}_$index"
            if (candidate !in existingIds) return candidate
            index++
        }
    }

    private fun ProfileDto.toEntity(isDefault: Boolean, updatedAt: Long): ProfileEntity = ProfileEntity(
        profileId = profileId,
        name = name,
        description = description,
        enabled = enabled,
        isDefault = isDefault,
        mappingCount = mappings.size,
        updatedAt = updatedAt,
        json = ProfileJson.encode(this),
    )
}
