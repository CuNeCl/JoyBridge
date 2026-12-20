package com.joybridge

import com.joybridge.data.DefaultProfiles
import com.joybridge.data.serializer.ProfileJson
import com.joybridge.data.serializer.ProfileValidator
import com.joybridge.domain.model.MappingActionDto
import com.joybridge.domain.model.MappingDto
import com.joybridge.domain.model.MappingSourceDto
import com.joybridge.domain.model.ProfileDto
import com.joybridge.domain.model.ProfileSettingsDto
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ProfileValidatorTest {
    @Test
    fun defaultProfilesAreValid() {
        val profiles = DefaultProfiles.defaultProfiles()
        val desktop = profiles[0].first
        val fps = profiles[1].first
        assertTrue(profiles[0].second)
        assertFalse(profiles[1].second)
        assertTrue(ProfileValidator.validate(desktop).isEmpty())
        assertTrue(ProfileValidator.validate(fps).isEmpty())
        assertEquals("desktop_control", desktop.profileId)
        assertEquals(12, desktop.mappings.size)
    }

    @Test
    fun jsonRoundTripPreservesProfile() {
        val desktop = DefaultProfiles.defaultProfiles()[0].first
        val encoded = ProfileJson.encode(desktop)
        val decoded = ProfileJson.decode(encoded).getOrThrow()
        assertEquals(desktop, decoded)
        val again = ProfileJson.decode(ProfileJson.encode(decoded)).getOrThrow()
        assertEquals(desktop, again)
    }

    @Test
    fun rejectsUnsupportedSchemaAndInvalidIds() {
        val base = ProfileDto(profileId = "ok", name = "ok")
        assertTrue(ProfileValidator.validate(base.copy(schemaVersion = 2)).any { it.contains("不支持的配置版本") })
        assertTrue(ProfileValidator.validate(base.copy(profileId = "bad id")).any { it.contains("profileId 非法") })
        assertTrue(ProfileValidator.validate(base.copy(name = " ")).any { it.contains("名称不能为空") })
        assertTrue(ProfileValidator.validate(base.copy(deviceMatcher = base.deviceMatcher.copy(bus = "serial"))).any { it.contains("deviceMatcher.bus") })
    }

    @Test
    fun rejectsInvalidSettingsRanges() {
        val base = ProfileDto(profileId = "p", name = "p")
        assertTrue(ProfileValidator.validate(base.copy(settings = ProfileSettingsDto(deadzone = 1.5f))).any { it.contains("deadzone") })
        assertTrue(ProfileValidator.validate(base.copy(settings = ProfileSettingsDto(curveGamma = 0f))).any { it.contains("curveGamma") })
        assertTrue(ProfileValidator.validate(base.copy(settings = ProfileSettingsDto(sensitivity = 99f))).any { it.contains("sensitivity") })
        assertTrue(ProfileValidator.validate(base.copy(settings = ProfileSettingsDto(outputRate = 5000))).any { it.contains("outputRate") })
        assertTrue(ProfileValidator.validate(base.copy(settings = ProfileSettingsDto(triggerThreshold = 0.4f, triggerReleaseThreshold = 0.6f))).any { it.contains("releaseThreshold") })
        assertTrue(ProfileValidator.validate(base.copy(settings = ProfileSettingsDto(wasdEnterThreshold = 0.4f, wasdExitThreshold = 0.6f))).any { it.contains("exitThreshold") })
    }

    @Test
    fun rejectsInvalidSourcesAndActions() {
        val base = ProfileDto(profileId = "p", name = "p")
        fun rule(sourceType: String, sourceCode: String, mode: String, action: MappingActionDto) = MappingDto(
            id = "r1",
            source = MappingSourceDto(sourceType, sourceCode),
            mode = mode,
            action = action,
        )
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(rule("button", "NOPE", "hold", MappingActionDto("key", code = "SPACE"))))).any { it.contains("来源按钮不存在") })
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(rule("button", "A", "hold", MappingActionDto("key", code = "NOT_A_KEY"))))).any { it.contains("目标键码不存在") })
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(rule("button", "A", "hold", MappingActionDto("teleport", code = "X"))))).any { it.contains("输出动作类型无效") })
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(rule("button", "A", "hold", MappingActionDto("mouse_button", code = "SIDEWAYS"))))).any { it.contains("鼠标按键无效") })
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(rule("button", "A", "analog", MappingActionDto("mouse_move"))))).any { it.contains("analog 模式只能用于") })
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(rule("button", "A", "hold", MappingActionDto("wasd"))))).any { it.contains("wasd 动作需要") })
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(rule("button", "A", "hold", MappingActionDto("key_combination", codes = emptyList()))))).any { it.contains("至少一个有效键码") })
    }

    @Test
    fun rejectsDuplicateIdsAndConflicts() {
        val base = ProfileDto(profileId = "p", name = "p")
        val r1 = MappingDto("dup", MappingSourceDto("button", "A"), mode = "hold", action = MappingActionDto("key", code = "SPACE"))
        val r2 = MappingDto("dup", MappingSourceDto("button", "B"), mode = "hold", action = MappingActionDto("key", code = "ENTER"))
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(r1, r2))).any { it.contains("id 重复") })

        val r3 = MappingDto("r2", MappingSourceDto("button", "A"), mode = "hold", action = MappingActionDto("key", code = "SPACE"))
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(r1, r3))).any { it.contains("与已有规则冲突") })

        // 同一按键映射到不同动作是允许的
        val r4 = MappingDto("r3", MappingSourceDto("button", "A"), mode = "hold", action = MappingActionDto("mouse_button", code = "LEFT"))
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(r1, r4))).isEmpty())
    }

    @Test
    fun requireSameAsSourceIsRejected() {
        val profile = ProfileDto(
            profileId = "p",
            name = "p",
            mappings = listOf(
                MappingDto(
                    id = "r1",
                    source = MappingSourceDto("button", "A"),
                    require = listOf("A"),
                    mode = "hold",
                    action = MappingActionDto("key", code = "SPACE"),
                ),
            ),
        )
        assertTrue(ProfileValidator.validate(profile).any { it.contains("不能与来源按钮相同") })
    }

    @Test
    fun invalidJsonFailsDecodeWithMessage() {
        val result = ProfileJson.decode("{ not json")
        assertTrue(result.isFailure)
        assertNotNull(ProfileValidator.decodeErrorToMessage(result.exceptionOrNull()!!))
    }
}
