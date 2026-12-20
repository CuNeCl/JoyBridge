package com.joybridge.ui.controller

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.DaemonStatus
import com.joybridge.domain.model.InputStateDto
import com.joybridge.domain.model.RawEventDto
import com.joybridge.service.MappingService
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

data class ControllerTestUiState(
    val status: DaemonStatus? = null,
    val connected: Boolean = false,
    val inputState: InputStateDto? = null,
    val rawEvents: List<RawEventDto> = emptyList(),
    val lastError: String? = null,
)

class ControllerTestViewModel(private val container: AppContainer) : ViewModel() {
    private val cm = container.connectionManager
    private val rawEvents = MutableStateFlow<List<RawEventDto>>(emptyList())
    private var pollJob: Job? = null

    val uiState: StateFlow<ControllerTestUiState> = combine(
        cm.status,
        cm.connected,
        cm.inputState,
        rawEvents,
        cm.lastError,
    ) { status, connected, inputState, events, error ->
        ControllerTestUiState(status, connected, inputState, events, error)
    }.stateIn(viewModelScope, SharingStarted.WhileSubscribed(5000), ControllerTestUiState())

    init {
        viewModelScope.launch {
            cm.status.collectLatest { status ->
                if (status?.mappingActive == true) {
                    startPolling()
                } else {
                    stopPolling()
                    rawEvents.value = emptyList()
                }
            }
        }
    }

    private fun startPolling() {
        if (pollJob?.isActive == true) return
        pollJob = viewModelScope.launch {
            while (isActive) {
                cm.getRawEvents(40).onSuccess { rawEvents.value = it }
                delay(250)
            }
        }
    }

    private fun stopPolling() {
        pollJob?.cancel()
        pollJob = null
    }

    fun onScreenVisible() {
        viewModelScope.launch {
            if (cm.connected.value) {
                cm.refreshStatus()
                cm.getRawEvents(40).onSuccess { rawEvents.value = it }
            }
        }
    }

    /** 离开测试页面时，如果当前是观察模式则自动停止，避免持续占用设备。 */
    fun onLeaveScreen() {
        viewModelScope.launch {
            val status = cm.status.value
            if (status?.mappingActive == true && status.observeOnly) {
                MappingService.stopMapping(container.appContext)
            }
        }
    }
}
