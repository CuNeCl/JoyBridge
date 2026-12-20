package com.joybridge

import com.joybridge.data.serializer.ProfileJson
import com.joybridge.data.serializer.ProfileValidator
import com.joybridge.domain.model.ButtonCatalog
import com.joybridge.domain.model.KeyCatalog
import com.joybridge.domain.model.MappingActionDto
import com.joybridge.domain.model.MappingCatalog
import com.joybridge.domain.model.MappingDto
import com.joybridge.domain.model.MappingEditorRules
import com.joybridge.domain.model.MappingSourceDto
import com.joybridge.domain.model.ProfileDto
import com.joybridge.domain.model.ProfileSettingsDto
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

class AndroidKeysTest {
    private val requiredAndroidKeys = listOf(
        "ANDROID_BACK", "ANDROID_MENU", "ANDROID_HOME", "ANDROID_VOLUME_UP",
        "ANDROID_VOLUME_DOWN", "ANDROID_POWER", "ANDROID_SEARCH",
    )

    @Test
    fun catalogProvidesAllRequiredAndroidKeysWithDescriptions() {
        assertTrue("安卓系统键" in KeyCatalog.categories)
        for (name in requiredAndroidKeys) {
            assertTrue("missing $name", name in KeyCatalog.androidKeyNames)
            assertTrue("invalid $name", name in KeyCatalog.validNames)
            val option = KeyCatalog.keys.firstOrNull { it.name == name }
            assertNotNull("option $name", option)
            assertTrue(option!!.label.contains("KEYCODE_"))
            assertTrue("description missing for $name", option.description.isNotBlank())
            assertEquals("安卓系统键", option.category)
            assertTrue(KeyCatalog.descriptionFor(name).contains("长按"))
        }
        assertEquals(requiredAndroidKeys.size + 9, KeyCatalog.androidKeys.size)
        assertTrue(KeyCatalog.androidKeys.any { it.name == "ANDROID_APP_SWITCH" })
        assertTrue(KeyCatalog.androidKeys.any { it.name == "ANDROID_VOICE_ASSIST" })
        assertTrue(KeyCatalog.androidKeys.any { it.name == "ANDROID_MEDIA_PLAY_PAUSE" })
    }

    @Test
    fun androidKeycodeAliasesAreRecognized() {
        assertEquals("ANDROID_BACK", KeyCatalog.canonicalAndroidKeyName("KEYCODE_BACK"))
        assertEquals("ANDROID_MENU", KeyCatalog.canonicalAndroidKeyName("KEYCODE_MENU"))
        assertEquals("ANDROID_HOME", KeyCatalog.canonicalAndroidKeyName("KEYCODE_HOME"))
        assertEquals("ANDROID_VOLUME_UP", KeyCatalog.canonicalAndroidKeyName("KEYCODE_VOLUME_UP"))
        assertEquals("ANDROID_VOLUME_DOWN", KeyCatalog.canonicalAndroidKeyName("KEYCODE_VOLUME_DOWN"))
        assertEquals("ANDROID_POWER", KeyCatalog.canonicalAndroidKeyName("KEYCODE_POWER"))
        assertEquals("ANDROID_SEARCH", KeyCatalog.canonicalAndroidKeyName("KEYCODE_SEARCH"))
        assertEquals("ANDROID_APP_SWITCH", KeyCatalog.canonicalAndroidKeyName("KEYCODE_APP_SWITCH"))
        assertEquals("ANDROID_VOICE_ASSIST", KeyCatalog.canonicalAndroidKeyName("KEYCODE_ASSIST"))
        assertTrue(KeyCatalog.isAndroidKeyName("KEYCODE_HOME"))
        assertTrue(KeyCatalog.isAndroidKeyName("android_power"))
        assertFalse(KeyCatalog.isAndroidKeyName("SPACE"))
        assertTrue("KEYCODE_HOME" in KeyCatalog.validNames)
        assertTrue(KeyCatalog.validNames.containsAll(requiredAndroidKeys))
        // 旧键名保持兼容
        assertTrue("SPACE" in KeyCatalog.validNames)
        assertTrue("BACK" in KeyCatalog.validNames)
        assertTrue("HOMEPAGE" in KeyCatalog.validNames)
    }

    @Test
    fun buttonCatalogAndSourceLabelsSupportAndroidKeys() {
        for (name in requiredAndroidKeys) {
            assertTrue(name in ButtonCatalog.validNames)
            assertTrue(ButtonCatalog.labelFor(name).isNotBlank())
        }
        assertEquals("返回键（KEYCODE_BACK）", ButtonCatalog.labelFor("ANDROID_BACK"))
        assertEquals("主页键（KEYCODE_HOME）", MappingCatalog.sourceLabel("android_key", "ANDROID_HOME"))
        assertTrue(MappingCatalog.sourceTypes.contains("android_key"))
        assertTrue(MappingCatalog.modes.any { it.name == "short_press" && it.description.isNotBlank() })
        val action = MappingActionDto("key", code = "ANDROID_VOLUME_UP")
        assertTrue(MappingCatalog.describeAction(action, ProfileSettingsDto()).contains("音量 +"))
    }

    @Test
    fun validatorAcceptsAndroidKeySourceActionsAndShortLongModes() {
        val profile = ProfileDto(
            profileId = "android_keys",
            name = "安卓系统键",
            mappings = listOf(
                MappingDto(
                    id = "back_to_space",
                    source = MappingSourceDto("android_key", "ANDROID_BACK"),
                    mode = "hold",
                    action = MappingActionDto("key", code = "SPACE"),
                ),
                MappingDto(
                    id = "home_to_enter",
                    source = MappingSourceDto("android_key", "KEYCODE_HOME"),
                    mode = "hold",
                    action = MappingActionDto("key", code = "ANDROID_BACK"),
                ),
                MappingDto(
                    id = "a_volume_up",
                    source = MappingSourceDto("button", "A"),
                    mode = "hold",
                    action = MappingActionDto("key", code = "KEYCODE_VOLUME_UP"),
                ),
                MappingDto(
                    id = "b_power",
                    source = MappingSourceDto("button", "B"),
                    mode = "hold",
                    action = MappingActionDto("key", code = "ANDROID_POWER"),
                ),
                MappingDto(
                    id = "x_short_search",
                    source = MappingSourceDto("button", "X"),
                    mode = "short_press",
                    action = MappingActionDto("key", code = "ANDROID_SEARCH"),
                ),
                MappingDto(
                    id = "x_long_menu",
                    source = MappingSourceDto("button", "X"),
                    mode = "long_press",
                    longPressMs = 500,
                    action = MappingActionDto("key", code = "ANDROID_MENU"),
                ),
                MappingDto(
                    id = "combo",
                    source = MappingSourceDto("button", "Y"),
                    mode = "hold",
                    action = MappingActionDto("key_combination", codes = listOf("ANDROID_HOME", "ANDROID_BACK")),
                ),
            ),
        )
        val errors = ProfileValidator.validate(profile)
        assertTrue("unexpected errors: $errors", errors.isEmpty())

        // JSON 往返保持 android_key 来源与 ANDROID_* 动作键名
        val decoded = ProfileJson.decode(ProfileJson.encode(profile)).getOrThrow()
        assertEquals(profile, decoded)
    }

    @Test
    fun validatorRejectsInvalidAndroidKeySourceAndModeCombination() {
        val base = ProfileDto(profileId = "p", name = "p")
        val invalidSource = MappingDto(
            id = "r1",
            source = MappingSourceDto("android_key", "ANDROID_NOPE"),
            mode = "hold",
            action = MappingActionDto("key", code = "SPACE"),
        )
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(invalidSource))).any { it.contains("安卓系统按键来源无效") })

        val invalidMode = MappingDto(
            id = "r2",
            source = MappingSourceDto("android_key", "ANDROID_BACK"),
            mode = "analog",
            action = MappingActionDto("mouse_move"),
        )
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(invalidMode))).any { it.contains("analog 模式只能用于") })

        val invalidKey = MappingDto(
            id = "r3",
            source = MappingSourceDto("button", "A"),
            mode = "hold",
            action = MappingActionDto("key", code = "ANDROID_NOT_REAL"),
        )
        assertTrue(ProfileValidator.validate(base.copy(mappings = listOf(invalidKey))).any { it.contains("目标键码不存在") })
    }

    @Test
    fun editorRulesSupportAndroidKeySourceAndShortPressMode() {
        val androidSource = MappingSourceDto("android_key", "ANDROID_BACK")
        assertEquals(listOf("key", "key_combination", "mouse_button"), MappingEditorRules.allowedActionTypes(androidSource))
        assertEquals(listOf("key", "key_combination", "mouse_button"), MappingEditorRules.allowedActionTypes(MappingSourceDto("button", "A")))
        val buttonModes = MappingEditorRules.allowedModes(MappingSourceDto("button", "A"), "key")
        assertTrue("short_press" in buttonModes)
        assertTrue("long_press" in buttonModes)
        assertTrue("short_press" in MappingEditorRules.allowedModes(androidSource, "key"))
        assertTrue("short_press" in MappingEditorRules.allowedModes(MappingSourceDto("trigger", "LT"), "key"))
        assertFalse("short_press" in MappingEditorRules.allowedModes(MappingSourceDto("stick", "LEFT_STICK"), "mouse_move"))
        assertEquals("hold", MappingEditorRules.defaultModeFor(androidSource, "key"))
    }
}
