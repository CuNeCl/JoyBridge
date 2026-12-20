package com.joybridge.ui.profiles

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.domain.model.ProfileDto
import com.joybridge.domain.model.ProfileSummary
import com.joybridge.ipc.DaemonIpcException
import com.joybridge.service.MappingService
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

data class ProfilesUiState(
    val profiles: List<ProfileSummary> = emptyList(),
    val selectedProfileId: String? = null,
    val defaultProfileId: String? = null,
    val connected: Boolean = false,
    val daemonProfileId: String? = null,
    val message: String? = null,
)

class ProfilesViewModel(private val container: AppContainer) : ViewModel() {
    private val cm = container.connectionManager
    private val _uiState = MutableStateFlow(ProfilesUiState())
    val uiState: StateFlow<ProfilesUiState> = _uiState

    init {
        viewModelScope.launch {
            container.profileRepository.profiles.collect { list ->
                _uiState.update { state ->
                    state.copy(
                        profiles = list,
                        defaultProfileId = list.firstOrNull { it.isDefault }?.profileId,
                    )
                }
            }
        }
        viewModelScope.launch {
            container.settingsRepository.settings.collect { settings ->
                _uiState.update { it.copy(selectedProfileId = settings.selectedProfileId) }
            }
        }
        viewModelScope.launch {
            cm.connected.collect { connected -> _uiState.update { it.copy(connected = connected) } }
        }
        viewModelScope.launch {
            cm.status.collect { status -> _uiState.update { it.copy(daemonProfileId = status?.profileId) } }
        }
    }

    fun clearMessage() {
        _uiState.update { it.copy(message = null) }
    }

    fun useProfile(profileId: String) {
        viewModelScope.launch {
            container.settingsRepository.setSelectedProfileId(profileId)
            _uiState.update { it.copy(selectedProfileId = profileId) }
            val profile = container.profileRepository.getProfile(profileId) ?: return@launch
            if (cm.serviceRunning.value) {
                // UI 不直接操作 Daemon：通过 Service 指令热更新配置
                MappingService.selectProfile(container.appContext, profileId)
                _uiState.update { it.copy(message = "已切换到配置：${profile.name}") }
            } else {
                _uiState.update { it.copy(message = "已选择配置：${profile.name}（开始映射时生效）") }
            }
        }
    }

    fun createProfile(profileId: String, name: String) {
        viewModelScope.launch {
            val id = profileId.trim()
            val profile = ProfileDto(
                profileId = id,
                name = name.trim(),
                description = "自定义配置",
                mappings = emptyList(),
            )
            val result = container.profileRepository.save(profile)
            _uiState.update {
                it.copy(message = result.fold({ "已创建配置：${profile.name}" }, { e -> "创建失败：${e.message}" }))
            }
        }
    }

    fun duplicateProfile(profileId: String, newName: String) {
        viewModelScope.launch {
            val result = container.profileRepository.duplicate(profileId, newName)
            _uiState.update {
                it.copy(message = result.fold({ p -> "已复制为：${p.name}" }, { e -> "复制失败：${e.message}" }))
            }
        }
    }

    fun renameProfile(profileId: String, newName: String) {
        viewModelScope.launch {
            val result = container.profileRepository.rename(profileId, newName)
            _uiState.update {
                it.copy(message = result.fold({ "已重命名" }, { e -> "重命名失败：${e.message}" }))
            }
        }
    }

    fun deleteProfile(profileId: String) {
        viewModelScope.launch {
            val result = container.profileRepository.delete(profileId)
            _uiState.update {
                it.copy(message = result.fold({ "已删除配置" }, { e -> "删除失败：${e.message}" }))
            }
        }
    }

    fun setDefaultProfile(profileId: String) {
        viewModelScope.launch {
            val result = container.profileRepository.setDefault(profileId)
            _uiState.update {
                it.copy(message = result.fold({ "已设为默认配置" }, { e -> "设置失败：${e.message}" }))
            }
        }
    }

    fun importJson(text: String, onSuccess: () -> Unit) {
        viewModelScope.launch {
            val result = container.profileRepository.importJson(text)
            result.onSuccess { profile ->
                _uiState.update { it.copy(message = "已导入配置：${profile.name}") }
                onSuccess()
            }.onFailure { error ->
                _uiState.update { it.copy(message = "导入失败：${error.message}") }
            }
        }
    }

    suspend fun exportJson(profileId: String): Result<String> = container.profileRepository.exportJson(profileId)

    fun restoreDefaults() {
        viewModelScope.launch {
            val result = container.profileRepository.restoreDefaults()
            if (result.isSuccess && cm.serviceRunning.value) {
                // 若后台服务正在运行，通过 Service 指令同步重新加载配置
                MappingService.updateConfiguration(container.appContext)
            }
            _uiState.update {
                it.copy(message = result.fold({ "已恢复默认示例配置" }, { e -> "恢复失败：${e.message}" }))
            }
        }
    }
}
