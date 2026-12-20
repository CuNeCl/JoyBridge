package com.joybridge.domain.model

import kotlinx.serialization.Serializable

@Serializable
data class DaemonError(
    val code: String = "",
    val errno: Int = 0,
    val module: String = "",
    val operation: String = "",
    val message: String = "",
    val timestampNs: Long = 0,
)

@Serializable
data class UinputState(
    val keyboard: Boolean = false,
    val mouse: Boolean = false,
)

@Serializable
data class IsolationNodeDto(
    val path: String = "",
    val name: String = "",
    val required: Boolean = true,
    val grabbed: Boolean = false,
    val state: String = "",
    val errno: Int = 0,
    val error: String = "",
)

@Serializable
data class InputIsolationDto(
    val mode: String = "EXCLUSIVE",
    val state: String = "IDLE",
    val controllerGroupId: String? = null,
    val requiredNodes: Int = 0,
    val grabbedNodes: Int = 0,
    val failedNodes: List<IsolationNodeDto> = emptyList(),
    val nodes: List<IsolationNodeDto> = emptyList(),
) {
    val isExclusiveActive: Boolean
        get() = mode == "EXCLUSIVE" && state == "ACTIVE" && requiredNodes > 0 && grabbedNodes == requiredNodes

    val isFailed: Boolean
        get() = state == "FAILED"
}

@Serializable
data class InputNodeAuditDto(
    val eventPath: String = "",
    val deviceName: String = "",
    val busType: String = "",
    val busTypeCode: Int = 0,
    val vendorId: String = "",
    val productId: String = "",
    val phys: String = "",
    val uniq: String = "",
    val sysfsPath: String = "",
    val sysfsParent: String = "",
    val eventTypes: List<String> = emptyList(),
    val keyCapabilities: List<String> = emptyList(),
    val absCapabilities: List<String> = emptyList(),
    val gamepadCandidate: Boolean = false,
    val controllerGroupId: String = "",
    val selectedForGrab: Boolean = false,
    val grabState: String = "NOT_ACTIVE",
    val isVirtual: Boolean = false,
    val isJoyBridgeVirtual: Boolean = false,
)

@Serializable
data class DaemonStatus(
    val daemonVersion: String = "",
    val protocolVersion: Int = 0,
    val running: Boolean = false,
    val mappingActive: Boolean = false,
    val observeOnly: Boolean = false,
    val exclusive: Boolean = false,
    val mappingState: String = "STOPPED",
    val inputIsolation: InputIsolationDto? = null,
    val profileLoaded: Boolean = false,
    val profileId: String? = null,
    val profileName: String? = null,
    val selectedDevice: String? = null,
    val activeDevice: String? = null,
    val activeDeviceName: String? = null,
    val deviceCount: Int = 0,
    val uinput: UinputState = UinputState(),
    val socketName: String = "",
    val connectedClients: Int = 0,
    val leaseMs: Long = 0,
    val leaseRemainingMs: Long = 0,
    val sessionId: String? = null,
    val heartbeatType: String? = null,
    val heartbeatAcceptedCount: Long = 0,
    val heartbeatRejectedCount: Long = 0,
    val lastHeartbeatAgeMs: Long = -1,
    val heartbeatSequence: Long = 0,
    val lastStopReason: String? = null,
    val lastStopCode: String? = null,
    val serverBootTimeMs: Long = 0,
    val uptimeMs: Long = 0,
    val heldKeys: Int = 0,
    val heldMouseButtons: Int = 0,
    val lastError: DaemonError? = null,
)

@Serializable
data class HeartbeatAck(
    val accepted: Boolean = true,
    val sessionId: String? = null,
    val leaseMs: Long = 0,
    val leaseRemainingMs: Long = 0,
    val mappingActive: Boolean = false,
    val mappingState: String = "STOPPED",
    val heartbeatSequence: Long = 0,
    val serverBootTimeMs: Long = 0,
)

@Serializable
data class AbsAxisDto(
    val code: Int = 0,
    val name: String = "",
    val min: Int = 0,
    val max: Int = 0,
    val value: Int = 0,
    val flat: Int = 0,
)

@Serializable
data class DeviceNodeDto(
    val path: String = "",
    val name: String = "",
    val phys: String = "",
    val uniq: String = "",
    val busType: Int = 0,
    val vendorId: Int = 0,
    val productId: Int = 0,
    val version: Int = 0,
    val capabilityFingerprint: String = "",
    val buttons: List<String> = emptyList(),
    val absAxes: List<AbsAxisDto> = emptyList(),
)

@Serializable
data class ControllerDeviceDto(
    val groupId: String = "",
    val name: String = "",
    val busType: Int = 0,
    val transport: String = "unknown",
    val vendorId: Int = 0,
    val productId: Int = 0,
    val phys: String = "",
    val uniq: String = "",
    val primaryPath: String = "",
    val connected: Boolean = false,
    val isActive: Boolean = false,
    val isSelected: Boolean = false,
    val nodes: List<DeviceNodeDto> = emptyList(),
    val buttons: List<String> = emptyList(),
    val absAxes: List<AbsAxisDto> = emptyList(),
)

@Serializable
data class DeviceListResponse(
    val devices: List<ControllerDeviceDto> = emptyList(),
    val selectedDevice: String? = null,
    val activeDevice: String? = null,
)

@Serializable
data class RawEventDto(
    val timestampNs: Long = 0,
    val type: Int = 0,
    val typeName: String = "",
    val code: Int = 0,
    val codeName: String = "",
    val value: Int = 0,
    val devicePath: String = "",
    val deviceName: String = "",
    val groupId: String = "",
)

@Serializable
data class InputStateDto(
    val buttons: Map<String, Boolean> = emptyMap(),
    val axes: Map<String, Float> = emptyMap(),
    val leftTrigger: Float = 0f,
    val rightTrigger: Float = 0f,
    val hatX: Int = 0,
    val hatY: Int = 0,
    val timestampNs: Long = 0,
    val mappingActive: Boolean = false,
    val observeOnly: Boolean = false,
    val calibrating: Boolean = false,
    val rawEvents: List<RawEventDto> = emptyList(),
)

@Serializable
data class LogEntryDto(
    val timestampNs: Long = 0,
    val level: String = "",
    val module: String = "",
    val message: String = "",
    val formatted: String = "",
)

@Serializable
data class LogsResponse(
    val entries: List<LogEntryDto> = emptyList(),
)

@Serializable
data class RawEventsResponse(
    val events: List<RawEventDto> = emptyList(),
    val mappingActive: Boolean = false,
)

@Serializable
data class CalibrationAxisDto(
    val centerOffset: Float = 0f,
    val scale: Float = 1f,
    val invert: Boolean = false,
)

@Serializable
data class CalibrationResponse(
    val calibration: Map<String, CalibrationAxisDto> = emptyMap(),
)

@Serializable
data class DiagnosticsUinputDto(
    val path: String = "/dev/uinput",
    val exists: Boolean = false,
    val accessible: Boolean = false,
    val errno: Int = 0,
    val keyboard: String = "Not Tested",
    val mouse: String = "Not Tested",
    val keyboardError: String? = null,
    val mouseError: String? = null,
    val managedByDaemon: Boolean = false,
)

@Serializable
data class DiagnosticsControllerDto(
    val groupId: String = "",
    val name: String = "",
    val transport: String = "unknown",
    val busType: Int = 0,
    val vendorId: Int = 0,
    val productId: Int = 0,
    val primaryPath: String = "",
    val nodeCount: Int = 0,
)

@Serializable
data class DiagnosticsSocketDto(
    val name: String = "",
    val daemonRunning: Boolean = false,
)

@Serializable
data class DiagnosticsDeviceDto(
    val path: String = "",
    val name: String = "",
    val phys: String = "",
    val uniq: String = "",
    val busType: Int = 0,
    val transport: String = "unknown",
    val vendorId: Int = 0,
    val productId: Int = 0,
    val version: Int = 0,
    val isGameController: Boolean = false,
    val isVirtual: Boolean = false,
    val isJoyBridgeVirtual: Boolean = false,
    val capabilityFingerprint: String = "",
    val keys: List<String> = emptyList(),
    val absAxes: List<AbsAxisDto> = emptyList(),
)

@Serializable
data class DiagnosticsReportDto(
    val daemonVersion: String = "",
    val architecture: String = "",
    val kernel: String = "",
    val androidVersion: String = "",
    val androidSdk: Int = 0,
    val root: Boolean = false,
    val euid: Int = -1,
    val selinux: String = "Unknown",
    val uinput: DiagnosticsUinputDto = DiagnosticsUinputDto(),
    val inputDevices: List<DiagnosticsDeviceDto> = emptyList(),
    val controllers: List<DiagnosticsControllerDto> = emptyList(),
    val socket: DiagnosticsSocketDto = DiagnosticsSocketDto(),
    val daemon: DaemonStatus? = null,
    val inputAudit: List<InputNodeAuditDto> = emptyList(),
    val inputGroups: List<ControllerDeviceDto> = emptyList(),
    val result: String = "",
)

/** 把底层错误码转换为用户可读的中文提示。 */
object ErrorMessages {
    fun zh(code: String?, fallback: String? = null): String {
        val base = when (code) {
            "ROOT_NOT_AVAILABLE" -> "未检测到 Root 权限。"
            "DEVICE_NOT_FOUND" -> "未找到手柄设备，或手柄已断开。"
            "DEVICE_OPEN_FAILED" -> "无法打开手柄输入设备。"
            "DEVICE_READ_FAILED" -> "读取手柄输入失败。"
            "DEVICE_GRAB_FAILED" -> "设备被其他程序独占，无法进入独占模式。"
            "UINPUT_NOT_AVAILABLE" -> "当前内核没有提供可用的 uinput 接口。"
            "UINPUT_CREATE_FAILED" -> "无法创建虚拟输入设备。"
            "UINPUT_WRITE_FAILED" -> "写入虚拟输入设备失败。"
            "IPC_FAILED" -> "应用与后台服务通信失败。"
            "CONFIG_INVALID" -> "映射配置无效。"
            "DAEMON_START_FAILED" -> "后台映射服务启动失败。"
            "DAEMON_STOP_FAILED" -> "后台映射服务停止失败。"
            "INVALID_ARGUMENT" -> "参数无效。"
            "PERMISSION_DENIED" -> "权限被拒绝，请检查 Root 授权或 SELinux 策略。"
            "SELINUX_DENIED" -> "SELinux 阻止访问目标输入设备。"
            "TIMEOUT" -> "操作超时。"
            "INVALID_STATE" -> "当前状态不允许该操作。"
            "NOT_SUPPORTED" -> "当前设备或内核不支持该功能。"
            "UNKNOWN_COMMAND" -> "服务端不支持该指令。"
            "EXCLUSIVE_INPUT_FAILED" -> "无法启用独占输入。"
            "CONTROLLER_GROUP_NOT_FOUND" -> "未找到目标手柄设备。"
            "INPUT_NODE_OPEN_FAILED" -> "无法打开手柄输入节点。"
            "INPUT_NODE_GRAB_FAILED" -> "手柄输入节点无法被独占。"
            "INPUT_NODE_DISCONNECTED" -> "手柄输入节点已断开。"
            "INPUT_GROUP_CHANGED" -> "手柄输入节点发生变化，独占已失效。"
            "PARTIAL_GRAB_ROLLBACK" -> "部分输入节点独占失败，已回滚全部独占。"
            "SERVICE_DESTROYED" -> "后台映射服务已被系统销毁。"
            "HEARTBEAT_SEND_FAILED" -> "心跳发送失败。"
            "DAEMON_HEARTBEAT_TIMEOUT" -> "Daemon 心跳租约超时，映射已安全停止。"
            "IPC_CONNECTION_LOST" -> "与后台服务的连接已断开。"
            "ROOT_SESSION_FAILED" -> "Root 权限不可用，无法恢复后台服务。"
            "DAEMON_PROCESS_EXITED" -> "Native Daemon 进程已退出。"
            "WAKELOCK_NOT_HELD" -> "CPU 唤醒锁未持有，屏幕关闭后可能暂停映射。"
            "LOW_POWER_STANDBY_RESTRICTED" -> "系统低功耗待机可能忽略 WakeLock，屏幕关闭后无法保证映射持续运行。"
            "DEVICE_IDLE_RESTRICTED" -> "系统处于 Doze 深度空闲，后台能力可能受限。"
            "CONTROLLER_DISCONNECTED" -> "手柄已断开，映射已安全停止。"
            "MAPPING_SESSION_EXPIRED" -> "映射会话已失效。"
            "AUTO_RECOVERY_FAILED" -> "自动恢复失败，已停止自动重启，请手动重试。"
            "HEARTBEAT_OUT_OF_ORDER" -> "心跳序号异常（旧连接重放或乱序）。"
            "MAPPING_NOT_ACTIVE" -> "Daemon 当前没有活动映射会话。"
            else -> null
        }
        return when {
            base != null && !fallback.isNullOrBlank() && fallback != base -> "$base（$fallback）"
            base != null -> base
            !fallback.isNullOrBlank() -> fallback
            else -> "发生未知错误。"
        }
    }

    fun transportName(transport: String): String = when (transport) {
        "bluetooth" -> "蓝牙"
        "usb" -> "USB"
        "virtual" -> "虚拟设备"
        else -> "未知连接"
    }
}
