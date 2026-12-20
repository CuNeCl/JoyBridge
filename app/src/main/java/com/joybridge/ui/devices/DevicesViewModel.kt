package com.joybridge.ui.devices

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.ControllerDeviceDto
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.ipc.DaemonIpcException
import com.joybridge.service.MappingService
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch

data class DevicesUiState(
    val devices: List<ControllerDeviceDto> = emptyList(),
    val connected: Boolean = false,
    val selectedDevice: String? = null,
    val activeDevice: String? = null,
    val mappingActive: Boolean = false,
    val loading: Boolean = false,
    val message: String? = null,
)

class DevicesViewModel(private val container: AppContainer) : ViewModel() {
    private val cm = container.connectionManager
    private val loading = MutableStateFlow(false)
    private val message = MutableStateFlow<String?>(null)

    val uiState: StateFlow<DevicesUiState> = combine(
        cm.devices,
        cm.connected,
        cm.status,
        loading,
        message,
    ) { devices, connected, status, loading, message ->
        DevicesUiState(
            devices = devices,
            connected = connected,
            selectedDevice = status?.selectedDevice,
            activeDevice = status?.activeDevice,
            mappingActive = status?.mappingActive == true,
            loading = loading,
            message = message,
        )
    }.stateIn(viewModelScope, SharingStarted.WhileSubscribed(5000), DevicesUiState())

    fun refresh() {
        viewModelScope.launch {
            loading.value = true
            try {
                if (!cm.connected.value) {
                    message.value = "后台服务尚未启动，请先在首页点击「开始映射」或进入「手柄测试」"
                } else {
                    cm.refreshDevices()
                    cm.refreshStatus()
                    message.value = if (cm.devices.value.isEmpty()) "未检测到手柄设备" else null
                }
            } finally {
                loading.value = false
            }
        }
    }

    fun selectDevice(groupId: String) {
        viewModelScope.launch {
            if (cm.serviceRunning.value) {
                MappingService.selectDevice(container.appContext, groupId)
                message.value = "已选择手柄：$groupId"
                return@launch
            }
            val result = cm.selectDevice(groupId)
            message.value = if (result.isSuccess) {
                "已选择手柄：${result.getOrNull()?.activeDeviceName ?: groupId}"
            } else {
                ErrorMessages.zh((result.exceptionOrNull() as? DaemonIpcException)?.code, result.exceptionOrNull()?.message)
            }
        }
    }

    fun clearMessage() {
        message.value = null
    }
}
