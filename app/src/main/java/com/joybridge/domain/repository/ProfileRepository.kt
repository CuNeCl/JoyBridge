package com.joybridge.domain.repository

import com.joybridge.domain.model.ProfileDto
import com.joybridge.domain.model.ProfileSummary
import kotlinx.coroutines.flow.Flow

interface ProfileRepository {
    val profiles: Flow<List<ProfileSummary>>

    suspend fun ensureSeeded()
    suspend fun getProfile(profileId: String): ProfileDto?
    suspend fun getDefaultProfile(): ProfileDto?
    suspend fun save(profile: ProfileDto): Result<Unit>
    suspend fun delete(profileId: String): Result<Unit>
    suspend fun duplicate(profileId: String, newName: String): Result<ProfileDto>
    suspend fun rename(profileId: String, newName: String): Result<Unit>
    suspend fun setDefault(profileId: String): Result<Unit>
    suspend fun importJson(text: String): Result<ProfileDto>
    suspend fun exportJson(profileId: String): Result<String>
    suspend fun restoreDefaults(): Result<Unit>
}
