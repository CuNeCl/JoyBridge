package com.joybridge.ui.settings

import android.os.SystemClock
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.joybridge.data.datastore.AppSettings
import com.joybridge.di.AppContainer
import com.joybridge.diagnostics.BackgroundDiagnosticsSnapshot
import com.joybridge.diagnostics.PowerDiagnostics
import com.joybridge.power.BackgroundPolicyManager
import com.joybridge.power.OemGuidance
import com.joybridge.service.ServiceState
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

data class SettingsUiState(
    val settings: AppSettings = AppSettings(),
    val power: PowerDiagnostics = PowerDiagnostics(),
    val background: BackgroundDiagnosticsSnapshot = BackgroundDiagnosticsSnapshot(),
    val serviceState: ServiceState = ServiceState.STOPPED,
    val batteryOptimizationIgnored: Boolean = false,
    val guidance: OemGuidance = BackgroundPolicyManager.guidanceFor("", "", "", 0),
    val message: String? = null,
)

class SettingsViewModel(private val container: AppContainer) : ViewModel() {
    private val _uiState = MutableStateFlow(SettingsUiState())
    val uiState: StateFlow<SettingsUiState> = _uiState

    init {
        viewModelScope.launch {
            container.settingsRepository.settings.collect { settings ->
                _uiState.update { it.copy(settings = settings) }
            }
        }
        viewModelScope.launch {
            container.backgroundStatus.snapshot.collect { snapshot ->
                _uiState.update { it.copy(background = snapshot) }
            }
        }
        viewModelScope.launch {
            container.backgroundStatus.serviceState.collect { state ->
                _uiState.update { it.copy(serviceState = state) }
            }
        }
        refreshPower()
    }

    fun refreshPower() {
        val now = SystemClock.elapsedRealtime()
        val power = container.powerStateMonitor.snapshot(now)
        val ignored = container.batteryOptimizationManager.isIgnoringBatteryOptimizations()
        val guidance = BackgroundPolicyManager.guidanceFor(
            manufacturer = power.manufacturer,
            brand = power.brand,
            model = power.model,
            sdkInt = power.sdkInt,
        )
        _uiState.update {
            it.copy(
                power = power,
                batteryOptimizationIgnored = ignored,
                guidance = guidance,
            )
        }
    }

    fun setBackgroundMapping(enabled: Boolean) {
        viewModelScope.launch { container.settingsRepository.setBackgroundMappingEnabled(enabled) }
    }

    fun setScreenOffKeepAlive(enabled: Boolean) {
        viewModelScope.launch { container.settingsRepository.setScreenOffKeepAlive(enabled) }
    }

    fun setAutoResume(enabled: Boolean) {
        viewModelScope.launch { container.settingsRepository.setAutoResumeOnServiceRestart(enabled) }
    }

    fun setAutoStartOnBoot(enabled: Boolean) {
        viewModelScope.launch { container.settingsRepository.setAutoStartOnBoot(enabled) }
    }

    fun postMessage(message: String) {
        _uiState.update { it.copy(message = message) }
    }

    fun clearMessage() {
        _uiState.update { it.copy(message = null) }
    }
}
