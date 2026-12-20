package com.joybridge.ui.mouse

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.joybridge.data.serializer.ProfileValidator
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.domain.model.InputStateDto
import com.joybridge.domain.model.MappingActionDto
import com.joybridge.domain.model.ProfileDto
import com.joybridge.domain.model.ProfileSettingsDto
import com.joybridge.domain.model.ProfileSummary
import com.joybridge.ipc.DaemonIpcException
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import java.util.Locale

data class MouseSettingsUiState(
    val profiles: List<ProfileSummary> = emptyList(),
    val profile: ProfileDto? = null,
    val selectedProfileId: String? = null,
    val inputState: InputStateDto? = null,
    val connected: Boolean = false,
    val mappingActive: Boolean = false,
    val calibrating: Boolean = false,
    val calibrationText: String? = null,
    val message: String? = null,
)

class MouseSettingsViewModel(private val container: AppContainer) : ViewModel() {
    private val cm = container.connectionManager
    private val _uiState = MutableStateFlow(MouseSettingsUiState())
    val uiState: StateFlow<MouseSettingsUiState> = _uiState

    init {
        viewModelScope.launch {
            container.profileRepository.profiles.collect { list -> _uiState.update { it.copy(profiles = list) } }
        }
        viewModelScope.launch {
            container.settingsRepository.settings.collect { settings ->
                if (_uiState.value.profile == null) loadProfileInternal(settings.selectedProfileId)
            }
        }
        viewModelScope.launch {
            cm.inputState.collect { state -> _uiState.update { it.copy(inputState = state) } }
        }
        viewModelScope.launch {
            cm.connected.collect { connected -> _uiState.update { it.copy(connected = connected) } }
        }
        viewModelScope.launch {
            cm.status.collect { status ->
                _uiState.update {
                    it.copy(
                        mappingActive = status?.mappingActive == true,
                        calibrating = if (status?.mappingActive == true) it.calibrating else false,
                    )
                }
            }
        }
    }

    private suspend fun loadProfileInternal(profileId: String?) {
        val profile = (if (profileId != null) container.profileRepository.getProfile(profileId) else null)
            ?: container.profileRepository.getDefaultProfile()
            ?: return
        _uiState.update { it.copy(profile = profile, selectedProfileId = profile.profileId, calibrationText = null) }
    }

    fun selectProfile(profileId: String) {
        viewModelScope.launch {
            loadProfileInternal(profileId)
            container.settingsRepository.setSelectedProfileId(profileId)
            if (cm.serviceRunning.value) {
                com.joybridge.service.MappingService.selectProfile(container.appContext, profileId)
            }
        }
    }

    /** 更新设置（仅本地草稿 + 校验），返回是否有效。 */
    fun updateSettings(transform: (ProfileSettingsDto) -> ProfileSettingsDto): Boolean {
        val profile = _uiState.value.profile ?: return false
        val updated = profile.copy(settings = transform(profile.settings))
        val errors = ProfileValidator.validate(updated)
        if (errors.isNotEmpty()) {
            _uiState.update { it.copy(message = errors.first()) }
            return false
        }
        _uiState.update { it.copy(profile = updated, message = null) }
        return true
    }

    fun updateMouseMoveRule(ruleId: String, transform: (MappingActionDto) -> MappingActionDto) {
        val profile = _uiState.value.profile ?: return
        val updatedMappings = profile.mappings.map { rule ->
            if (rule.id == ruleId && rule.action.type == "mouse_move") rule.copy(action = transform(rule.action)) else rule
        }
        val updated = profile.copy(mappings = updatedMappings)
        val errors = ProfileValidator.validate(updated)
        if (errors.isNotEmpty()) {
            _uiState.update { it.copy(message = errors.first()) }
            return
        }
        _uiState.update { it.copy(profile = updated, message = null) }
    }

    fun liveApplyDeadzone(value: Float) {
        updateSettings { it.copy(deadzone = value.coerceIn(0f, 0.9f)) }
        viewModelScope.launch {
            if (_uiState.value.mappingActive && cm.connected.value) {
                cm.setDeadzoneLive(value.coerceIn(0f, 0.9f))
            }
        }
    }

    fun liveApplySensitivity(value: Float) {
        updateSettings { it.copy(sensitivity = value.coerceIn(0.05f, 10f)) }
        viewModelScope.launch {
            if (_uiState.value.mappingActive && cm.connected.value) {
                cm.setSensitivityLive(value.coerceIn(0.05f, 10f))
            }
        }
    }

    fun applyProfile() {
        val profile = _uiState.value.profile ?: return
        val errors = ProfileValidator.validate(profile)
        if (errors.isNotEmpty()) {
            _uiState.update { it.copy(message = errors.first()) }
            return
        }
        viewModelScope.launch {
            val save = container.profileRepository.save(profile)
            if (save.isFailure) {
                _uiState.update { it.copy(message = "保存失败：${save.exceptionOrNull()?.message}") }
                return@launch
            }
            if (cm.serviceRunning.value) {
                // UI 只发送指令：由 MappingService 负责热更新配置到 Daemon
                com.joybridge.service.MappingService.updateConfiguration(container.appContext)
            }
            _uiState.update { it.copy(message = "已保存并应用") }
        }
    }

    fun toggleCalibration() {
        val state = _uiState.value
        if (!state.mappingActive) {
            _uiState.update { it.copy(message = "请先在首页开始映射或进入手柄测试（观察模式），再进行摇杆校准") }
            return
        }
        viewModelScope.launch {
            if (!state.calibrating) {
                cm.startCalibration().onSuccess {
                    _uiState.update { it.copy(calibrating = true, calibrationText = "校准中：请保持摇杆静止…", message = null) }
                }.onFailure { error ->
                    _uiState.update { it.copy(message = ErrorMessages.zh((error as? DaemonIpcException)?.code, error.message)) }
                }
            } else {
                cm.stopCalibration().onSuccess { response ->
                    val text = if (response.calibration.isEmpty()) {
                        "未采集到有效轴数据（请轻微推动摇杆后再完成校准）"
                    } else {
                        response.calibration.entries.joinToString("\n") { (axis, data) ->
                            String.format(Locale.US, "%s: 中心偏移 %+.3f, 缩放 %.2f", axis, data.centerOffset, data.scale)
                        }
                    }
                    _uiState.update { it.copy(calibrating = false, calibrationText = text, message = "校准完成") }
                }.onFailure { error ->
                    _uiState.update {
                        it.copy(
                            calibrating = false,
                            message = ErrorMessages.zh((error as? DaemonIpcException)?.code, error.message),
                        )
                    }
                }
            }
        }
    }
}
