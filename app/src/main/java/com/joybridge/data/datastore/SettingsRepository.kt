package com.joybridge.data.datastore

import android.content.Context
import androidx.datastore.core.DataStore
import androidx.datastore.preferences.core.Preferences
import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.preferencesDataStore
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map

private val Context.joyBridgeDataStore: DataStore<Preferences> by preferencesDataStore(name = "joybridge_settings")

data class AppSettings(
    val selectedProfileId: String? = null,
    val exclusiveMode: Boolean = false,
    val autoStartOnBoot: Boolean = false,
    val backgroundMappingEnabled: Boolean = true,
    val screenOffKeepAlive: Boolean = true,
    val autoResumeOnServiceRestart: Boolean = true,
)

class SettingsRepository(private val context: Context) {
    private object Keys {
        val selectedProfileId = stringPreferencesKey("selected_profile_id")
        val exclusiveMode = booleanPreferencesKey("exclusive_mode")
        val autoStartOnBoot = booleanPreferencesKey("auto_start_on_boot")
        val backgroundMappingEnabled = booleanPreferencesKey("background_mapping_enabled")
        val screenOffKeepAlive = booleanPreferencesKey("screen_off_keep_alive")
        val autoResumeOnServiceRestart = booleanPreferencesKey("auto_resume_on_service_restart")
    }

    val settings: Flow<AppSettings> = context.joyBridgeDataStore.data.map { prefs ->
        AppSettings(
            selectedProfileId = prefs[Keys.selectedProfileId],
            exclusiveMode = prefs[Keys.exclusiveMode] ?: false,
            autoStartOnBoot = prefs[Keys.autoStartOnBoot] ?: false,
            backgroundMappingEnabled = prefs[Keys.backgroundMappingEnabled] ?: true,
            screenOffKeepAlive = prefs[Keys.screenOffKeepAlive] ?: true,
            autoResumeOnServiceRestart = prefs[Keys.autoResumeOnServiceRestart] ?: true,
        )
    }

    suspend fun setSelectedProfileId(profileId: String) {
        context.joyBridgeDataStore.edit { it[Keys.selectedProfileId] = profileId }
    }

    suspend fun setExclusiveMode(enabled: Boolean) {
        context.joyBridgeDataStore.edit { it[Keys.exclusiveMode] = enabled }
    }

    suspend fun setAutoStartOnBoot(enabled: Boolean) {
        context.joyBridgeDataStore.edit { it[Keys.autoStartOnBoot] = enabled }
    }

    suspend fun setBackgroundMappingEnabled(enabled: Boolean) {
        context.joyBridgeDataStore.edit { it[Keys.backgroundMappingEnabled] = enabled }
    }

    suspend fun setScreenOffKeepAlive(enabled: Boolean) {
        context.joyBridgeDataStore.edit { it[Keys.screenOffKeepAlive] = enabled }
    }

    suspend fun setAutoResumeOnServiceRestart(enabled: Boolean) {
        context.joyBridgeDataStore.edit { it[Keys.autoResumeOnServiceRestart] = enabled }
    }

    suspend fun current(): AppSettings = settings.first()
}
