package com.joybridge

import com.joybridge.data.serializer.ProfileValidator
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
import org.junit.Assert.assertTrue
import org.junit.Test

class MappingEditorRulesTest {
    @Test
    fun sourceForSlotMapsSlotsToCorrectKinds() {
        assertEquals(MappingSourceDto("button", "A"), MappingEditorRules.sourceForSlot("A"))
        assertEquals(MappingSourceDto("button", "DPAD_UP"), MappingEditorRules.sourceForSlot("DPAD_UP"))
        assertEquals(MappingSourceDto("stick", "LEFT_STICK"), MappingEditorRules.sourceForSlot("LEFT_STICK"))
        assertEquals(MappingSourceDto("stick", "RIGHT_STICK"), MappingEditorRules.sourceForSlot("RIGHT_STICK"))
        assertEquals(MappingSourceDto("trigger", "LT"), MappingEditorRules.sourceForSlot("LT"))
        assertEquals(MappingSourceDto("trigger", "RT"), MappingEditorRules.sourceForSlot("RT"))
    }

    @Test
    fun actionTypesAndModesDependOnSource() {
        val stick = MappingSourceDto("stick", "LEFT_STICK")
        val button = MappingSourceDto("button", "A")
        val trigger = MappingSourceDto("trigger", "LT")
        val hat = MappingSourceDto("hat", "DPAD")

        assertEquals(listOf("mouse_move", "mouse_scroll", "wasd", "arrow_keys"), MappingEditorRules.allowedActionTypes(stick))
        assertEquals(listOf("key", "key_combination", "mouse_button"), MappingEditorRules.allowedActionTypes(button))
        assertTrue("mouse_scroll" in MappingEditorRules.allowedActionTypes(trigger))
        assertFalse("mouse_move" in MappingEditorRules.allowedActionTypes(trigger))
        assertEquals(listOf("arrow_keys", "wasd"), MappingEditorRules.allowedActionTypes(hat))

        assertEquals(listOf("analog"), MappingEditorRules.allowedModes(stick, "mouse_move"))
        assertEquals(listOf("analog"), MappingEditorRules.allowedModes(stick, "wasd"))
        assertEquals(listOf("analog"), MappingEditorRules.allowedModes(stick, "arrow_keys"))
        assertEquals(listOf("hold"), MappingEditorRules.allowedModes(hat, "arrow_keys"))
        assertTrue("hold" in MappingEditorRules.allowedModes(button, "key"))
        assertTrue("toggle" in MappingEditorRules.allowedModes(button, "key"))
        assertFalse("analog" in MappingEditorRules.allowedModes(button, "key"))
        assertTrue("threshold" in MappingEditorRules.allowedModes(trigger, "key"))
    }

    @Test
    fun defaultModeMatchesAction() {
        val stick = MappingSourceDto("stick", "LEFT_STICK")
        val button = MappingSourceDto("button", "A")
        assertEquals("analog", MappingEditorRules.defaultModeFor(stick, "mouse_move"))
        assertEquals("analog", MappingEditorRules.defaultModeFor(stick, "wasd"))
        assertEquals("analog", MappingEditorRules.defaultModeFor(stick, "arrow_keys"))
        assertEquals("hold", MappingEditorRules.defaultModeFor(button, "key"))
        assertEquals("hold", MappingEditorRules.defaultModeFor(button, "mouse_button"))
    }

    @Test
    fun generatesUniqueMappingIds() {
        assertEquals("a_key", MappingEditorRules.generateMappingId("A", "key", emptySet()))
        assertEquals("a_key_2", MappingEditorRules.generateMappingId("A", "key", setOf("a_key")))
        assertEquals("a_key_3", MappingEditorRules.generateMappingId("A", "key", setOf("a_key", "a_key_2")))
        assertEquals("left_stick_mouse_move", MappingEditorRules.generateMappingId("LEFT_STICK", "mouse_move", emptySet()))
    }

    @Test
    fun editorGeneratedRulesPassValidation() {
        val rules = listOf(
            MappingDto(
                id = MappingEditorRules.generateMappingId("A", "key", emptySet()),
                source = MappingSourceDto("button", "A"),
                mode = "hold",
                action = MappingActionDto("key", code = "SPACE"),
            ),
            MappingDto(
                id = MappingEditorRules.generateMappingId("LEFT_STICK", "mouse_move", setOf("a_key")),
                source = MappingSourceDto("stick", "LEFT_STICK"),
                mode = "analog",
                action = MappingActionDto("mouse_move", sensitivity = 1.5f, invertX = false, invertY = false),
            ),
            MappingDto(
                id = "dpad_arrow_keys",
                source = MappingSourceDto("hat", "DPAD"),
                mode = "hold",
                action = MappingActionDto("arrow_keys"),
            ),
            MappingDto(
                id = "lt_mouse_button",
                source = MappingSourceDto("trigger", "LT"),
                mode = "hold",
                action = MappingActionDto("mouse_button", code = "LEFT", threshold = 0.5f, releaseThreshold = 0.35f),
            ),
            MappingDto(
                id = "lb_a_copy",
                source = MappingSourceDto("button", "A"),
                require = listOf("LB"),
                mode = "hold",
                action = MappingActionDto("key_combination", codes = listOf("LEFTCTRL", "C")),
            ),
        )
        val profile = ProfileDto(
            profileId = "editor_test",
            name = "编辑器生成",
            settings = ProfileSettingsDto(),
            mappings = rules,
        )
        assertTrue(ProfileValidator.validate(profile).isEmpty())
    }

    @Test
    fun catalogsProvideLabelsAndDescriptions() {
        assertTrue("SPACE" in KeyCatalog.validNames)
        assertTrue("LEFTCTRL" in KeyCatalog.validNames)
        assertTrue(KeyCatalog.validNames.containsAll(KeyCatalog.keys.map { it.name }))
        assertEquals("空格 Space", KeyCatalog.labelFor("SPACE"))

        val settings = ProfileSettingsDto()
        assertEquals(
            "LB (左肩键) + A",
            MappingCatalog.describeSource(MappingSourceDto("button", "A"), listOf("LB")),
        )
        assertEquals("左摇杆", MappingCatalog.describeSource(MappingSourceDto("stick", "LEFT_STICK"), null))
        assertEquals("鼠标左键", MappingCatalog.describeAction(MappingActionDto("mouse_button", code = "LEFT"), settings))
        assertEquals("组合键 左 Ctrl + C", MappingCatalog.describeAction(MappingActionDto("key_combination", codes = listOf("LEFTCTRL", "C")), settings))
        assertTrue(MappingCatalog.describeAction(MappingActionDto("wasd"), settings).contains("WASD"))
        assertEquals("模拟", MappingCatalog.modeLabel("analog"))
    }
}
