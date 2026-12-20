package com.joybridge.ui.dashboard

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.DaemonStatus
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.domain.model.ProfileSummary
import com.joybridge.root.RootState
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch

data class DashboardUiState(
    val rootChecking: Boolean = false,
    val rootState: RootState? = null,
    val status: DaemonStatus? = null,
    val connected: Boolean = false,
    val serviceRunning: Boolean = false,
    val busy: Boolean = false,
    val lastError: String? = null,
    val selectedProfileId: String? = null,
    val selectedProfileName: String? = null,
    val selectedProfileMappingCount: Int = 0,
    val activeDeviceName: String? = null,
    val activeDeviceTransport: String? = null,
)

class DashboardViewModel(private val container: AppContainer) : ViewModel() {
    private val cm = container.connectionManager
    private val rootState = MutableStateFlow<RootState?>(null)
    private val rootChecking = MutableStateFlow(false)

    private data class Base(
        val root: RootState?,
        val rootChecking: Boolean,
        val status: DaemonStatus?,
        val connected: Boolean,
        val serviceRunning: Boolean,
    )

    val uiState: StateFlow<DashboardUiState> = combine(
        rootState,
        rootChecking,
        cm.status,
        cm.connected,
        cm.serviceRunning,
    ) { root, checking, status, connected, serviceRunning ->
        Base(root, checking, status, connected, serviceRunning)
    }.combine(
        combine(
            cm.lastError,
            container.settingsRepository.settings,
            container.profileRepository.profiles,
            cm.devices,
            cm.busy,
        ) { error, settings, profiles, devices, busy ->
            ErrorAndSettings(error, settings.selectedProfileId, profiles, devices.map { it.groupId to it }, busy)
        },
    ) { base, extra ->
        val selectedId = extra.selectedProfileId
        val defaultProfile = extra.profiles.firstOrNull { it.isDefault } ?: extra.profiles.firstOrNull()
        val selected: ProfileSummary? = extra.profiles.firstOrNull { it.profileId == selectedId } ?: defaultProfile
        val deviceId = base.status?.activeDevice ?: base.status?.selectedDevice
        val device = extra.devices.firstOrNull { it.first == deviceId }?.second
        DashboardUiState(
            rootChecking = base.rootChecking,
            rootState = base.root,
            status = base.status,
            connected = base.connected,
            serviceRunning = base.serviceRunning,
            busy = extra.busy,
            lastError = extra.error,
            selectedProfileId = selected?.profileId,
            selectedProfileName = selected?.name,
            selectedProfileMappingCount = selected?.mappingCount ?: 0,
            activeDeviceName = base.status?.activeDeviceName ?: device?.name,
            activeDeviceTransport = device?.transport,
        )
    }.stateIn(viewModelScope, SharingStarted.WhileSubscribed(5000), DashboardUiState())

    private data class ErrorAndSettings(
        val error: String?,
        val selectedProfileId: String?,
        val profiles: List<ProfileSummary>,
        val devices: List<Pair<String, com.joybridge.domain.model.ControllerDeviceDto>>,
        val busy: Boolean,
    )

    fun refreshAll() {
        viewModelScope.launch {
            rootChecking.value = true
            rootState.value = container.rootManager.detect()
            rootChecking.value = false
        }
        viewModelScope.launch {
            if (cm.connected.value) {
                cm.refreshStatus()
                cm.refreshDevices()
            }
        }
    }

    fun lastErrorMessage(state: DashboardUiState): String? {
        val daemonError = state.status?.lastError
        return state.lastError ?: daemonError?.let { ErrorMessages.zh(it.code, it.message) }
    }
}
