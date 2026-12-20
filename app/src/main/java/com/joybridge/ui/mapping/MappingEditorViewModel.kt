package com.joybridge.ui.mapping

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.joybridge.data.serializer.ProfileValidator
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.DaemonStatus
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.domain.model.InputStateDto
import com.joybridge.domain.model.MappingDto
import com.joybridge.domain.model.ProfileDto
import com.joybridge.domain.model.ProfileSummary
import com.joybridge.ipc.DaemonIpcException
import com.joybridge.service.MappingService
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

data class MappingEditorUiState(
    val profiles: List<ProfileSummary> = emptyList(),
    val profile: ProfileDto? = null,
    val selectedProfileId: String? = null,
    val inputState: InputStateDto? = null,
    val connected: Boolean = false,
    val status: DaemonStatus? = null,
    val message: String? = null,
)

class MappingEditorViewModel(private val container: AppContainer) : ViewModel() {
    private val cm = container.connectionManager
    private val _uiState = MutableStateFlow(MappingEditorUiState())
    val uiState: StateFlow<MappingEditorUiState> = _uiState

    private var observeStartedForCapture = false

    init {
        viewModelScope.launch {
            container.profileRepository.profiles.collect { list ->
                _uiState.update { it.copy(profiles = list) }
            }
        }
        viewModelScope.launch {
            container.settingsRepository.settings.collect { settings ->
                if (_uiState.value.profile == null) {
                    loadProfileInternal(settings.selectedProfileId)
                }
            }
        }
        viewModelScope.launch {
            cm.inputState.collect { state -> _uiState.update { it.copy(inputState = state) } }
        }
        viewModelScope.launch {
            cm.connected.collect { connected -> _uiState.update { it.copy(connected = connected) } }
        }
        viewModelScope.launch {
            cm.status.collect { status -> _uiState.update { it.copy(status = status) } }
        }
    }

    private suspend fun loadProfileInternal(profileId: String?) {
        val profile = (if (profileId != null) container.profileRepository.getProfile(profileId) else null)
            ?: container.profileRepository.getDefaultProfile()
            ?: return
        _uiState.update { it.copy(profile = profile, selectedProfileId = profile.profileId) }
    }

    fun selectProfile(profileId: String) {
        viewModelScope.launch {
            loadProfileInternal(profileId)
            container.settingsRepository.setSelectedProfileId(profileId)
            if (cm.serviceRunning.value) {
                MappingService.selectProfile(container.appContext, profileId)
            }
        }
    }

    fun generateMappingId(sourceCode: String, actionType: String): String {
        val existing = _uiState.value.profile?.mappings?.map { it.id }?.toSet() ?: emptySet()
        return com.joybridge.domain.model.MappingEditorRules.generateMappingId(sourceCode, actionType, existing)
    }

    /** 保存/更新映射；返回校验错误列表（空表示成功）。 */
    fun addOrUpdateMapping(mapping: MappingDto): List<String> {
        val profile = _uiState.value.profile ?: return listOf("尚未加载配置")
        val updatedMappings = profile.mappings.toMutableList()
        val index = updatedMappings.indexOfFirst { it.id == mapping.id }
        if (index >= 0) updatedMappings[index] = mapping else updatedMappings.add(mapping)
        val updatedProfile = profile.copy(mappings = updatedMappings)
        val errors = ProfileValidator.validate(updatedProfile)
        if (errors.isNotEmpty()) return errors
        _uiState.update { it.copy(profile = updatedProfile, message = "已保存映射") }
        persistAndApply(updatedProfile)
        return emptyList()
    }

    fun deleteMapping(mappingId: String) {
        val profile = _uiState.value.profile ?: return
        val updated = profile.copy(mappings = profile.mappings.filterNot { it.id == mappingId })
        val errors = ProfileValidator.validate(updated)
        if (errors.isNotEmpty()) {
            _uiState.update { it.copy(message = errors.first()) }
            return
        }
        _uiState.update { it.copy(profile = updated, message = "已删除映射") }
        persistAndApply(updated)
    }

    private fun persistAndApply(profile: ProfileDto) {
        viewModelScope.launch {
            val saveResult = container.profileRepository.save(profile)
            if (saveResult.isFailure) {
                _uiState.update { it.copy(message = "保存失败：${saveResult.exceptionOrNull()?.message}") }
                return@launch
            }
            if (cm.serviceRunning.value) {
                // UI 只发送指令：由 MappingService 负责热更新配置到 Daemon
                MappingService.updateConfiguration(container.appContext)
            }
        }
    }

    fun clearMessage() {
        _uiState.update { it.copy(message = null) }
    }

    /** 开始捕获前确保处于观察模式（不独占、不输出）；通过 Service 指令启动并等待状态确认。 */
    fun beginCaptureObservation(onResult: (String?) -> Unit) {
        viewModelScope.launch {
            val status = cm.status.value
            if (status?.mappingActive == true) {
                onResult(null)
                return@launch
            }
            if (!cm.serviceRunning.value && !cm.connected.value) {
                onResult("后台服务未连接，请先启动服务")
                return@launch
            }
            container.connectionManager.clearLastError()
            MappingService.startTest(container.appContext)
            var waited = 0
            while (waited < 5000) {
                delay(200)
                waited += 200
                val current = cm.status.value
                if (current?.mappingActive == true && current.observeOnly) {
                    observeStartedForCapture = true
                    onResult(null)
                    return@launch
                }
                val error = cm.lastError.value
                if (!error.isNullOrBlank()) {
                    onResult(error)
                    return@launch
                }
            }
            onResult("启动观察模式超时，请重试")
        }
    }

    fun endCaptureObservation() {
        if (!observeStartedForCapture) return
        observeStartedForCapture = false
        viewModelScope.launch {
            val status = cm.status.value
            if (status?.mappingActive == true && status.observeOnly) {
                MappingService.stopMapping(container.appContext)
            }
        }
    }
}
