package com.joybridge

import com.joybridge.domain.model.DaemonStatus
import com.joybridge.domain.model.DiagnosticsReportDto
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.ipc.DaemonJson
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

class IsolationModelsTest {
    @Test
    fun parsesExclusiveActiveStatus() {
        val json = """
            {
              "daemonVersion": "0.1.0-mvp", "mappingActive": true, "observeOnly": false,
              "exclusive": true, "mappingState": "RUNNING",
              "inputIsolation": {
                "mode": "EXCLUSIVE", "state": "ACTIVE", "controllerGroupId": "ctrl-1",
                "requiredNodes": 3, "grabbedNodes": 3, "failedNodes": [],
                "nodes": [
                  {"path": "/dev/input/event2", "name": "Pad", "required": true, "grabbed": true, "state": "GRABBED", "errno": 0, "error": ""},
                  {"path": "/dev/input/event3", "name": "Pad", "required": true, "grabbed": true, "state": "GRABBED", "errno": 0, "error": ""},
                  {"path": "/dev/input/event4", "name": "Pad", "required": true, "grabbed": true, "state": "GRABBED", "errno": 0, "error": ""}
                ]
              }
            }
        """.trimIndent()
        val status = DaemonJson.json.decodeFromString(DaemonStatus.serializer(), json)
        assertTrue(status.mappingActive)
        assertEquals("RUNNING", status.mappingState)
        val isolation = status.inputIsolation
        assertNotNull(isolation)
        assertEquals("EXCLUSIVE", isolation!!.mode)
        assertEquals("ACTIVE", isolation.state)
        assertTrue(isolation.isExclusiveActive)
        assertFalse(isolation.isFailed)
        assertEquals(3, isolation.requiredNodes)
        assertEquals(3, isolation.grabbedNodes)
        assertEquals(3, isolation.nodes.size)
        assertTrue(isolation.nodes[0].grabbed)
        assertEquals("GRABBED", isolation.nodes[0].state)
    }

    @Test
    fun parsesFailedIsolationWithFailedNodes() {
        val json = """
            {
              "mappingActive": false, "mappingState": "FAILED",
              "inputIsolation": {
                "mode": "EXCLUSIVE", "state": "FAILED", "controllerGroupId": "ctrl-9",
                "requiredNodes": 2, "grabbedNodes": 0,
                "failedNodes": [
                  {"path": "/dev/input/event5", "name": "Pad", "required": true, "grabbed": false, "state": "FAILED", "errno": 16, "error": "EVIOCGRAB 独占失败 /dev/input/event5"}
                ],
                "nodes": [
                  {"path": "/dev/input/event4", "name": "Pad", "required": true, "grabbed": false, "state": "ROLLED_BACK", "errno": 0, "error": ""},
                  {"path": "/dev/input/event5", "name": "Pad", "required": true, "grabbed": false, "state": "FAILED", "errno": 16, "error": "EVIOCGRAB 独占失败 /dev/input/event5"}
                ]
              }
            }
        """.trimIndent()
        val status = DaemonJson.json.decodeFromString(DaemonStatus.serializer(), json)
        assertEquals("FAILED", status.mappingState)
        val isolation = status.inputIsolation!!
        assertTrue(isolation.isFailed)
        assertFalse(isolation.isExclusiveActive)
        assertEquals(0, isolation.grabbedNodes)
        assertEquals(1, isolation.failedNodes.size)
        assertEquals("/dev/input/event5", isolation.failedNodes[0].path)
        assertEquals(16, isolation.failedNodes[0].errno)
        assertEquals("ROLLED_BACK", isolation.nodes[0].state)
    }

    @Test
    fun parsesObserveModeIsolation() {
        val json = """
            {
              "mappingActive": true, "observeOnly": true, "mappingState": "RUNNING",
              "inputIsolation": {
                "mode": "OBSERVE", "state": "ACTIVE", "controllerGroupId": "ctrl-1",
                "requiredNodes": 0, "grabbedNodes": 0, "failedNodes": [],
                "nodes": [{"path": "/dev/input/event5", "name": "Pad", "required": false, "grabbed": false, "state": "OBSERVE", "errno": 0, "error": ""}]
              }
            }
        """.trimIndent()
        val status = DaemonJson.json.decodeFromString(DaemonStatus.serializer(), json)
        val isolation = status.inputIsolation!!
        assertEquals("OBSERVE", isolation.mode)
        assertFalse(isolation.isExclusiveActive)
        assertFalse(isolation.isFailed)
        assertEquals("OBSERVE", isolation.nodes[0].state)
    }

    @Test
    fun legacyStatusWithoutIsolationFieldsStillParses() {
        val status = DaemonJson.json.decodeFromString(DaemonStatus.serializer(), """{"mappingActive":false,"running":true}""")
        assertEquals("STOPPED", status.mappingState)
        assertEquals(null, status.inputIsolation)
    }

    @Test
    fun errorMessagesCoverExclusiveErrorCodes() {
        assertTrue(ErrorMessages.zh("EXCLUSIVE_INPUT_FAILED").contains("无法启用独占输入"))
        assertTrue(ErrorMessages.zh("CONTROLLER_GROUP_NOT_FOUND").contains("未找到目标手柄"))
        assertTrue(ErrorMessages.zh("INPUT_NODE_OPEN_FAILED").contains("无法打开手柄输入节点"))
        assertTrue(ErrorMessages.zh("INPUT_NODE_GRAB_FAILED", "输入节点 /dev/input/event5 独占失败（errno=16）").contains("手柄输入节点无法被独占"))
        assertTrue(ErrorMessages.zh("INPUT_NODE_GRAB_FAILED", "输入节点 /dev/input/event5 独占失败（errno=16）").contains("errno=16"))
        assertTrue(ErrorMessages.zh("INPUT_NODE_DISCONNECTED").contains("手柄输入节点已断开"))
        assertTrue(ErrorMessages.zh("INPUT_GROUP_CHANGED").contains("独占已失效"))
        assertTrue(ErrorMessages.zh("PARTIAL_GRAB_ROLLBACK").contains("已回滚"))
    }

    @Test
    fun parsesDiagnosticsInputAudit() {
        val json = """
            {
              "daemonVersion": "0.1.0-mvp", "architecture": "aarch64",
              "inputAudit": [
                {"eventPath": "/dev/input/event5", "deviceName": "Xiaomi Joystick", "busType": "unknown",
                 "vendorId": "1235", "productId": "0002", "sysfsPath": "/sys/devices/virtual/input/input5",
                 "sysfsParent": "/sys/devices/virtual/input/input5", "eventTypes": ["KEY", "ABS"],
                 "keyCapabilities": ["A", "B"], "absCapabilities": ["LEFT_STICK_X"], "gamepadCandidate": true,
                 "controllerGroupId": "ctrl-ab", "selectedForGrab": true, "grabState": "GRABBED"},
                {"eventPath": "/dev/input/event3", "deviceName": "Xiaomi mouse integration", "busType": "unknown",
                 "gamepadCandidate": false, "controllerGroupId": "", "selectedForGrab": false, "grabState": "NOT_ACTIVE"}
              ]
            }
        """.trimIndent()
        val report = DaemonJson.json.decodeFromString(DiagnosticsReportDto.serializer(), json)
        assertEquals(2, report.inputAudit.size)
        val controller = report.inputAudit[0]
        assertTrue(controller.gamepadCandidate)
        assertTrue(controller.selectedForGrab)
        assertEquals("GRABBED", controller.grabState)
        assertEquals("ctrl-ab", controller.controllerGroupId)
        assertEquals("Xiaomi mouse integration", report.inputAudit[1].deviceName)
        assertFalse(report.inputAudit[1].selectedForGrab)
    }
}
