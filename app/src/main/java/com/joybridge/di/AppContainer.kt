package com.joybridge.di

import android.app.Application
import android.content.Context
import androidx.room.Room
import com.joybridge.data.database.JoyBridgeDatabase
import com.joybridge.data.datastore.SettingsRepository
import com.joybridge.data.repository.ProfileRepositoryImpl
import com.joybridge.domain.repository.ProfileRepository
import com.joybridge.ipc.DaemonClient
import com.joybridge.power.AndroidPowerStateMonitor
import com.joybridge.power.AndroidWakeLockBackend
import com.joybridge.power.BatteryOptimizationManager
import com.joybridge.power.WakeLockManager
import com.joybridge.root.DaemonController
import com.joybridge.root.DaemonInstaller
import com.joybridge.root.RootManager
import com.joybridge.service.BackgroundConfig
import com.joybridge.service.BackgroundStatusRepository
import com.joybridge.service.DaemonConnectionManager
import com.joybridge.service.MappingSessionStore
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch
import java.io.File

/** 手动依赖容器：避免引入额外 DI 框架，保持构建简单可控。 */
class AppContainer(private val app: Application) {
    val appContext: Context get() = app
    val applicationScope = CoroutineScope(SupervisorJob() + Dispatchers.Default)

    private val database: JoyBridgeDatabase by lazy {
        Room.databaseBuilder(app, JoyBridgeDatabase::class.java, "joybridge.db")
            .fallbackToDestructiveMigration()
            .build()
    }

    val profileRepository: ProfileRepository by lazy { ProfileRepositoryImpl(database) }
    val settingsRepository: SettingsRepository by lazy { SettingsRepository(app) }
    val rootManager: RootManager by lazy { RootManager() }
    val daemonClient: DaemonClient by lazy { DaemonClient() }
    val daemonInstaller: DaemonInstaller by lazy { DaemonInstaller(app, rootManager) }
    val daemonController: DaemonController by lazy {
        val versionName = runCatching {
            app.packageManager.getPackageInfo(app.packageName, 0).versionName
        }.getOrNull().orEmpty()
        DaemonController(rootManager, daemonInstaller, daemonClient, app.applicationInfo.uid, versionName)
    }
    val connectionManager: DaemonConnectionManager by lazy {
        DaemonConnectionManager(applicationScope, daemonClient, daemonController, settingsRepository)
    }

    // 后台运行 / 待机可靠性模块（单进程内共享，Service 为唯一写入者）
    val mappingSessionStore: MappingSessionStore by lazy {
        MappingSessionStore(File(app.filesDir, BackgroundConfig.SESSION_FILE_NAME))
    }
    val backgroundStatus: BackgroundStatusRepository by lazy { BackgroundStatusRepository() }
    val wakeLockManager: WakeLockManager by lazy { WakeLockManager(AndroidWakeLockBackend(app)) }
    val powerStateMonitor: AndroidPowerStateMonitor by lazy { AndroidPowerStateMonitor(app) }
    val batteryOptimizationManager: BatteryOptimizationManager by lazy { BatteryOptimizationManager(app) }

    init {
        applicationScope.launch {
            runCatching { profileRepository.ensureSeeded() }
        }
    }
}
