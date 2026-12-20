package com.joybridge

import com.joybridge.data.database.ProfileDao
import com.joybridge.data.database.ProfileEntity
import com.joybridge.data.repository.ProfileRepositoryImpl
import com.joybridge.data.serializer.ProfileJson
import com.joybridge.domain.model.MappingActionDto
import com.joybridge.domain.model.MappingDto
import com.joybridge.domain.model.MappingSourceDto
import com.joybridge.domain.model.ProfileDto
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ProfileRepositoryTest {
    private class FakeProfileDao : ProfileDao {
        private val state = MutableStateFlow<List<ProfileEntity>>(emptyList())

        override fun observeAll(): Flow<List<ProfileEntity>> = state.map { list ->
            list.sortedWith(compareByDescending<ProfileEntity> { it.isDefault }.thenByDescending { it.updatedAt })
        }

        override suspend fun getAll(): List<ProfileEntity> = state.value

        override suspend fun get(id: String): ProfileEntity? = state.value.firstOrNull { it.profileId == id }

        override suspend fun getDefault(): ProfileEntity? = state.value.firstOrNull { it.isDefault }

        override suspend fun count(): Int = state.value.size

        override suspend fun upsert(entity: ProfileEntity) {
            state.value = state.value.filterNot { it.profileId == entity.profileId } + entity
        }

        override suspend fun upsertAll(entities: List<ProfileEntity>) {
            state.value = state.value.filterNot { existing -> entities.any { it.profileId == existing.profileId } } + entities
        }

        override suspend fun delete(id: String) {
            state.value = state.value.filterNot { it.profileId == id }
        }

        override suspend fun clearDefault() {
            state.value = state.value.map { it.copy(isDefault = false) }
        }

        override suspend fun markDefault(id: String) {
            state.value = state.value.map { if (it.profileId == id) it.copy(isDefault = true) else it }
        }
    }

    private fun repo(dao: FakeProfileDao) = ProfileRepositoryImpl(dao) { block -> block() }

    @Test
    fun seedsBuiltInProfilesOnFirstUse() = runTest {
        val dao = FakeProfileDao()
        val repository = repo(dao)
        repository.ensureSeeded()
        val all = dao.getAll()
        assertEquals(2, all.size)
        assertEquals("desktop_control", dao.getDefault()?.profileId)
        assertNotNull(repository.getProfile("fps_wasd"))
        // 幂等：再次调用不会重复插入
        repository.ensureSeeded()
        assertEquals(2, dao.getAll().size)
    }

    @Test
    fun saveRejectsInvalidProfileAndKeepsExisting() = runTest {
        val dao = FakeProfileDao()
        val repository = repo(dao)
        repository.ensureSeeded()
        val invalid = ProfileDto(
            profileId = "desktop_control",
            name = "坏配置",
            mappings = listOf(
                MappingDto("r1", MappingSourceDto("button", "A"), mode = "hold", action = MappingActionDto("key", code = "NOT_A_KEY")),
            ),
        )
        val result = repository.save(invalid)
        assertTrue(result.isFailure)
        assertTrue(result.exceptionOrNull()!!.message!!.contains("目标键码不存在"))
        assertEquals("桌面控制", repository.getProfile("desktop_control")?.name)
    }

    @Test
    fun saveUpdateAndDuplicateAndRename() = runTest {
        val dao = FakeProfileDao()
        val repository = repo(dao)
        repository.ensureSeeded()

        val profile = repository.getProfile("fps_wasd")!!
        val updated = profile.copy(name = "FPS 改", mappings = profile.mappings.take(3))
        assertTrue(repository.save(updated).isSuccess)
        assertEquals(3, repository.getProfile("fps_wasd")?.mappings?.size)

        val duplicate = repository.duplicate("fps_wasd", "FPS 副本").getOrThrow()
        assertEquals("fps_wasd_2", duplicate.profileId)
        assertEquals("FPS 副本", duplicate.name)
        assertFalse(dao.get("fps_wasd_2")!!.isDefault)

        assertTrue(repository.rename("fps_wasd_2", "新名字").isSuccess)
        assertEquals("新名字", repository.getProfile("fps_wasd_2")?.name)
        assertTrue(repository.rename("fps_wasd_2", "  ").isFailure)
    }

    @Test
    fun setDefaultAndDeleteBehavior() = runTest {
        val dao = FakeProfileDao()
        val repository = repo(dao)
        repository.ensureSeeded()
        assertTrue(repository.setDefault("fps_wasd").isSuccess)
        assertEquals("fps_wasd", dao.getDefault()?.profileId)

        // 删除当前默认配置后自动选择新的默认配置
        assertTrue(repository.delete("fps_wasd").isSuccess)
        assertEquals("desktop_control", dao.getDefault()?.profileId)

        // 至少保留一个配置：仅剩一个时删除失败
        assertTrue(repository.delete("desktop_control").isFailure)
        assertNotNull(dao.getDefault())

        // 恢复默认示例后重新出现两个内置配置，此时可以继续删除
        repository.restoreDefaults()
        assertEquals(2, dao.getAll().size)
        assertTrue(repository.delete("fps_wasd").isSuccess)
        assertEquals(1, dao.getAll().size)
    }

    @Test
    fun importValidatesBeforeWriting() = runTest {
        val dao = FakeProfileDao()
        val repository = repo(dao)
        repository.ensureSeeded()

        val bad = repository.importJson("""{"schemaVersion":1,"profileId":"bad","name":"bad","mappings":[{"id":"x","source":{"type":"button","code":"A"},"mode":"hold","action":{"type":"key","code":"NOPE"}}]}""")
        assertTrue(bad.isFailure)
        assertNull(repository.getProfile("bad"))
        assertEquals(2, dao.getAll().size)

        val validJson = """
            {"schemaVersion":1,"profileId":"custom_import","name":"导入配置","mappings":[
              {"id":"a_space","source":{"type":"button","code":"A"},"mode":"hold","action":{"type":"key","code":"SPACE"}}
            ]}
        """.trimIndent()
        val imported = repository.importJson(validJson).getOrThrow()
        assertEquals("custom_import", imported.profileId)
        assertEquals(1, repository.getProfile("custom_import")?.mappings?.size)

        // 重复 ID 导入时自动生成新 ID，不覆盖已有配置
        val importedAgain = repository.importJson(validJson).getOrThrow()
        assertEquals("custom_import_2", importedAgain.profileId)
        assertEquals(1, repository.getProfile("custom_import")?.mappings?.size)
    }

    @Test
    fun exportProducesValidJson() = runTest {
        val dao = FakeProfileDao()
        val repository = repo(dao)
        repository.ensureSeeded()
        val exported = repository.exportJson("desktop_control").getOrThrow()
        val decoded = ProfileJson.decode(exported).getOrThrow()
        assertEquals("desktop_control", decoded.profileId)
        assertEquals(12, decoded.mappings.size)
    }

    @Test
    fun restoreDefaultsKeepsCustomProfiles() = runTest {
        val dao = FakeProfileDao()
        val repository = repo(dao)
        repository.ensureSeeded()

        val desktop = repository.getProfile("desktop_control")!!
        repository.save(desktop.copy(name = "被改过的桌面", mappings = emptyList())).getOrThrow()
        repository.save(ProfileDto(profileId = "my_custom", name = "我的配置")).getOrThrow()

        repository.restoreDefaults().getOrThrow()
        assertEquals("桌面控制", repository.getProfile("desktop_control")?.name)
        assertEquals(12, repository.getProfile("desktop_control")?.mappings?.size)
        assertNotNull(repository.getProfile("my_custom"))
    }
}
