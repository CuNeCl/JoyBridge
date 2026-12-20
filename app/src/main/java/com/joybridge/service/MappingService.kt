package com.joybridge.service

import android.Manifest
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.os.Process
import android.os.SystemClock
import android.util.Log
import androidx.core.content.ContextCompat
import com.joybridge.JoyBridgeApp
import com.joybridge.di.AppContainer
import com.joybridge.diagnostics.BackgroundDiagnosticsSnapshot
import com.joybridge.diagnostics.BackgroundError
import com.joybridge.diagnostics.DaemonDiagnostics
import com.joybridge.diagnostics.ServiceDiagnostics
import com.joybridge.domain.model.DaemonStatus
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.domain.model.HeartbeatAck
import com.joybridge.domain.model.ProfileDto
import com.joybridge.ipc.DaemonEvent
import com.joybridge.ipc.DaemonIpcException
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.collect
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import java.util.UUID

/**
 * 后台映射控制服务：
 * - 唯一负责映射生命周期、Daemon 启停、Root 校验、IPC 生命周期、心跳（HeartbeatOwner）、
 *   WakeLock、故障恢复、会话状态、常驻通知与后台运行诊断；
 * - UI 只通过 Intent 命令控制（START/STOP/RESTART/SELECT_PROFILE/QUERY_STATUS/UPDATE_CONFIGURATION/
 *   EMERGENCY_STOP）并订阅 BackgroundStatusRepository 状态，不参与心跳、不持有 WakeLock；
 * - 所有后台任务运行在 Service 自己的 serviceScope 中，Activity 销毁/Compose 重组不影响心跳。
 */
class MappingService : Service() {
    companion object {
        private const val TAG = "JoyBridgeService"

        const val ACTION_START_SERVICE = "com.joybridge.action.START_SERVICE"
        const val ACTION_START_MAPPING = "com.joybridge.action.START_MAPPING"
        const val ACTION_RESTART_MAPPING = "com.joybridge.action.RESTART_MAPPING"
        const val ACTION_START_TEST = "com.joybridge.action.START_TEST"
        const val ACTION_STOP_MAPPING = "com.joybridge.action.STOP_MAPPING"
        const val ACTION_EMERGENCY_STOP = "com.joybridge.action.EMERGENCY_STOP"
        const val ACTION_STOP_SERVICE = "com.joybridge.action.STOP_SERVICE"
        const val ACTION_SELECT_PROFILE = "com.joybridge.action.SELECT_PROFILE"
        const val ACTION_UPDATE_CONFIGURATION = "com.joybridge.action.UPDATE_CONFIGURATION"
        const val ACTION_SELECT_DEVICE = "com.joybridge.action.SELECT_DEVICE"
        const val ACTION_QUERY_STATUS = "com.joybridge.action.QUERY_STATUS"
        const val ACTION_RESTORE = "com.joybridge.action.RESTORE"

        const val EXTRA_EXCLUSIVE = "exclusive"
        const val EXTRA_PROFILE_ID = "profileId"
        const val EXTRA_GROUP_ID = "groupId"

        @Volatile
        private var activeInstance: MappingService? = null

        @Volatile
        private var uiVisibleHint: Boolean = false

        fun startService(context: Context) = send(context, ACTION_START_SERVICE)
        fun startMapping(context: Context, exclusive: Boolean? = null) {
            val intent = Intent(context, MappingService::class.java).setAction(ACTION_START_MAPPING)
            if (exclusive != null) intent.putExtra(EXTRA_EXCLUSIVE, exclusive)
            startForegroundServiceCompat(context, intent)
        }
        fun restartMapping(context: Context) = send(context, ACTION_RESTART_MAPPING)
        fun startTest(context: Context) = send(context, ACTION_START_TEST)
        fun stopMapping(context: Context) = send(context, ACTION_STOP_MAPPING)
        fun emergencyStop(context: Context) = send(context, ACTION_EMERGENCY_STOP)
        fun stopService(context: Context) = send(context, ACTION_STOP_SERVICE)
        fun selectProfile(context: Context, profileId: String) {
            val intent = Intent(context, MappingService::class.java)
                .setAction(ACTION_SELECT_PROFILE)
                .putExtra(EXTRA_PROFILE_ID, profileId)
            startForegroundServiceCompat(context, intent)
        }
        fun updateConfiguration(context: Context) = send(context, ACTION_UPDATE_CONFIGURATION)
        fun selectDevice(context: Context, groupId: String) {
            val intent = Intent(context, MappingService::class.java)
                .setAction(ACTION_SELECT_DEVICE)
                .putExtra(EXTRA_GROUP_ID, groupId)
            startForegroundServiceCompat(context, intent)
        }
        fun queryStatus(context: Context) = send(context, ACTION_QUERY_STATUS)

        /** UI 可见性通知（同进程回调，不通过 Intent 启动/停止服务）。 */
        fun notifyUiVisibility(context: Context, visible: Boolean) {
            uiVisibleHint = visible
            activeInstance?.onUiVisibilityChanged(visible)
        }

        private fun send(context: Context, action: String) {
            val intent = Intent(context, MappingService::class.java).setAction(action)
            startForegroundServiceCompat(context, intent)
        }

        private fun startForegroundServiceCompat(context: Context, intent: Intent) {
            try {
                ContextCompat.startForegroundService(context, intent)
            } catch (e: Exception) {
                Log.w(TAG, "startForegroundService 失败: ${e.message}")
                runCatching { context.startService(intent) }
            }
        }
    }

    private val serviceScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val workMutex = Mutex()
    private val stateLock = Any()
    private val notificationLock = Any()

    private lateinit var container: AppContainer
    private lateinit var sessionStore: MappingSessionStore
    private lateinit var statusRepository: BackgroundStatusRepository
    private lateinit var notificationController: NotificationController
    private lateinit var stateMachine: MappingServiceStateMachine
    private lateinit var heartbeatManager: HeartbeatManager
    private lateinit var recoveryManager: DaemonRecoveryManager
    private lateinit var wakeLockManager: com.joybridge.power.WakeLockManager
    private lateinit var powerStateMonitor: com.joybridge.power.AndroidPowerStateMonitor

    private var heartbeatJob: Job? = null
    private var connectionMonitorJob: Job? = null
    private var watchdogMonitorJob: Job? = null
    private var recoveryJob: Job? = null
    private var diagnosticsJob: Job? = null
    private var settingsJob: Job? = null
    private var eventsJob: Job? = null

    private var activeSession: MappingSessionState? = null
    private var observeActive = false
    private var observeSessionId: String? = null
    private var mappingConfirmed = false
    private var uiVisible = false
    private var isDestroyed = false
    private var taskRemovedCount = 0
    private var lastDaemonStatus: DaemonStatus? = null
    private var screenOffKeepAlive = true
    private var backgroundMappingEnabled = true
    private var autoResumeEnabled = true
    private var serviceRestartCount = 0

    @Volatile
    private var serviceForeground = false

    @Volatile
    private var stopInProgress = false

    @Volatile
    private var notificationState = NotificationState.STOPPED

    private var serviceStartedAtElapsed = 0L
    private var lastNotificationContent: NotificationContent? = null

    override fun onCreate() {
        super.onCreate()
        container = (application as JoyBridgeApp).container
        sessionStore = container.mappingSessionStore
        statusRepository = container.backgroundStatus
        notificationController = NotificationController(this)
        wakeLockManager = container.wakeLockManager
        powerStateMonitor = container.powerStateMonitor
        stateMachine = MappingServiceStateMachine(ServiceState.STOPPED) { now() }
        activeInstance = this
        serviceStartedAtElapsed = now()

        // 1) 立即进入前台（必须在 5 秒内完成，不能先做 Root/设备/Socket 等待）
        notificationController.ensureChannel()
        heartbeatManager = HeartbeatManager(
            scope = serviceScope,
            transport = object : HeartbeatTransport {
                override suspend fun sendHeartbeat(
                    sessionId: String,
                    sequence: Long,
                    heartbeatType: String,
                    resetSequence: Boolean,
                ): Result<HeartbeatAck> = container.connectionManager.sendHeartbeat(
                    sessionId = sessionId,
                    sequence = sequence,
                    heartbeatType = heartbeatType,
                    resetSequence = resetSequence,
                )
            },
            onFailure = { failure -> onHeartbeatFailure(failure) },
            onAck = { ack -> onHeartbeatAck(ack) },
        )
        recoveryManager = DaemonRecoveryManager(ServiceRecoveryOperations())

        // 2) 加载持久化会话意图；若上次映射仍在进行说明服务/进程被重建，累计重启次数
        val stored = sessionStore.load()
        serviceRestartCount = stored.serviceRestartCount
        if (stored.wasMappingActive) {
            serviceRestartCount++
            sessionStore.save(stored.copy(serviceRestartCount = serviceRestartCount))
        }
        synchronized(stateLock) {
            screenOffKeepAlive = stored.screenOffKeepAlive
            autoResumeEnabled = stored.autoResume
            // 服务在 Activity 已可见时由用户点击启动：继承 UI 可见性提示，避免初始误判为后台
            uiVisible = uiVisibleHint
        }
        stateMachine.transition(ServiceState.STARTING, "service onCreate")

        // 3) 构建初始通知并进入前台
        val startContent = buildNotificationContent(NotificationState.STARTING)
        synchronized(notificationLock) {
            lastNotificationContent = startContent
            notificationState = NotificationState.STARTING
        }
        startForegroundCompat(notificationController.buildNotification(startContent))
        serviceForeground = true
        container.connectionManager.setServiceRunning(true)
        publishServiceState()

        // 4) 收集设置变化（屏幕关闭持续运行 / 自动恢复 / 后台映射）
        settingsJob = serviceScope.launch {
            container.settingsRepository.settings.collect { settings ->
                val previousScreenOff = synchronized(stateLock) { screenOffKeepAlive }
                val previousAutoResume = synchronized(stateLock) { autoResumeEnabled }
                synchronized(stateLock) {
                    screenOffKeepAlive = settings.screenOffKeepAlive
                    autoResumeEnabled = settings.autoResumeOnServiceRestart
                    backgroundMappingEnabled = settings.backgroundMappingEnabled
                }
                val session = synchronized(stateLock) { activeSession }
                if (session != null &&
                    (session.autoResume != settings.autoResumeOnServiceRestart ||
                        session.screenOffKeepAlive != settings.screenOffKeepAlive)
                ) {
                    val updated = session.copy(
                        autoResume = settings.autoResumeOnServiceRestart,
                        screenOffKeepAlive = settings.screenOffKeepAlive,
                        updatedAtElapsedMs = now(),
                    )
                    synchronized(stateLock) { activeSession = updated }
                    sessionStore.save(updated)
                }
                if (previousScreenOff != settings.screenOffKeepAlive) {
                    syncWakeLock("settings changed")
                    refreshDerivedStateAndNotify("screenOffKeepAlive changed")
                }
                if (previousAutoResume != settings.autoResumeOnServiceRestart) {
                    publishDiagnostics()
                }
            }
        }

        // 5) 收集 Daemon 事件（映射停止/引擎错误/设备断开时立即校验状态）
        eventsJob = serviceScope.launch {
            container.connectionManager.events.collect { event -> handleDaemonEvent(event) }
        }

        // 6) 启动后台监控与诊断任务
        startMonitoringJobs()
        publishDiagnostics()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (!serviceForeground) {
            val content = buildNotificationContent(NotificationState.STARTING)
            startForegroundCompat(notificationController.buildNotification(content))
            serviceForeground = true
        }
        val action = intent?.action ?: ACTION_RESTORE
        val extra = intent?.getStringExtra(EXTRA_PROFILE_ID) ?: intent?.getStringExtra(EXTRA_GROUP_ID)
        serviceScope.launch {
            workMutex.withLock {
                handleAction(action, extra)
            }
        }
        return START_STICKY
    }

    /** 用户从最近任务划掉 JoyBridge 不等于停止映射：不调用 stopSelf，保持服务/心跳/WakeLock。 */
    override fun onTaskRemoved(rootIntent: Intent?) {
        synchronized(stateLock) { taskRemovedCount++ }
        Log.i(TAG, "任务从最近任务移除：保持后台映射服务运行（taskRemovedCount=${taskRemovedCount}）")
        publishDiagnostics()
        super.onTaskRemoved(rootIntent)
    }

    private fun onUiVisibilityChanged(visible: Boolean) {
        synchronized(stateLock) { uiVisible = visible }
        serviceScope.launch {
            if (!visible) {
                if (!synchronized(stateLock) { backgroundMappingEnabled }) {
                    workMutex.withLock {
                        if (hasActiveSession() && !stopInProgress) {
                            stopMappingInternal("后台映射已关闭，离开应用后自动停止", clearSession = true, stopServiceAfter = true)
                        }
                    }
                    return@launch
                }
                refreshDerivedStateAndNotify("ui background")
            } else {
                refreshDerivedStateAndNotify("ui foreground")
            }
        }
    }

    private fun startForegroundCompat(notification: android.app.Notification) {
        val type = resolveForegroundServiceType()
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q && type != 0) {
                startForeground(NotificationController.NOTIFICATION_ID, notification, type)
            } else {
                startForeground(NotificationController.NOTIFICATION_ID, notification)
            }
        } catch (e: SecurityException) {
            // Android 14+ connectedDevice 前置权限未满足时回退到清单同时声明的 specialUse 类型
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q &&
                type != ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE
            ) {
                startForeground(
                    NotificationController.NOTIFICATION_ID,
                    notification,
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE,
                )
            } else {
                throw e
            }
        }
    }

    private fun resolveForegroundServiceType(): Int {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return 0
        val canUseConnectedDevice = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            ContextCompat.checkSelfPermission(this, Manifest.permission.BLUETOOTH_CONNECT) ==
                PackageManager.PERMISSION_GRANTED
        } else {
            true
        }
        return if (canUseConnectedDevice) {
            ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE
        } else {
            ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE
        }
    }

    private fun stopForegroundCompatAndSelf() {
        serviceForeground = false
        notificationController.cancel()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
            stopForeground(STOP_FOREGROUND_REMOVE)
        } else {
            @Suppress("DEPRECATION")
            stopForeground(true)
        }
        stopSelf()
    }

    // ------------------------- 命令处理 -------------------------

    private suspend fun handleAction(action: String, extra: String?) {
        when (action) {
            ACTION_START_SERVICE -> ensureReadyAndLoad()
            ACTION_START_MAPPING -> startMappingInternal()
            ACTION_RESTART_MAPPING -> {
                stopMappingInternal("用户重启映射", clearSession = true, stopServiceAfter = false)
                startMappingInternal()
            }
            ACTION_START_TEST -> startObserveInternal()
            ACTION_STOP_MAPPING -> stopMappingInternal("用户停止映射", clearSession = true, stopServiceAfter = true)
            ACTION_EMERGENCY_STOP -> emergencyStopInternal()
            ACTION_STOP_SERVICE -> {
                stopMappingInternal("停止服务", clearSession = true, stopServiceAfter = false)
                runCatching { container.connectionManager.shutdownDaemon() }
                stopForegroundCompatAndSelf()
            }
            ACTION_SELECT_PROFILE -> selectProfileInternal(extra)
            ACTION_UPDATE_CONFIGURATION -> updateConfigurationInternal()
            ACTION_SELECT_DEVICE -> selectDeviceInternal(extra)
            ACTION_QUERY_STATUS -> queryStatusInternal()
            ACTION_RESTORE -> restoreSessionInternal()
            else -> Log.w(TAG, "未知指令: $action")
        }
    }

    private suspend fun ensureReadyAndLoad() {
        val cm = container.connectionManager
        // 显式启动服务（非系统重建恢复）时清理可能残留的旧会话意图，避免空闲服务被回收后误恢复映射
        if (!hasActiveSession()) {
            sessionStore.clear(serviceRestartCount = serviceRestartCount)
        }
        setState(ServiceState.ROOT_INITIALIZING, "服务就绪：检查 Root")
        val root = container.rootManager.detect()
        if (!root.available) {
            setBackgroundError("ROOT_SESSION_FAILED", "Root 权限不可用：${root.error ?: "请检查 Root 授权"}")
            stateMachine.transition(ServiceState.FAILED, "Root 不可用")
            updateNotification(NotificationState.FAILED, force = true)
            publishDiagnostics()
            return
        }
        setState(ServiceState.DAEMON_CONNECTING, "服务就绪：连接 Daemon")
        val ensure = cm.ensureConnected()
        if (ensure.isFailure) {
            val error = ensure.exceptionOrNull()
            val code = (error as? DaemonIpcException)?.code ?: "DAEMON_START_FAILED"
            setBackgroundError(code, ErrorMessages.zh(code, error?.message))
            stateMachine.transition(ServiceState.FAILED, "无法连接 Daemon")
            updateNotification(NotificationState.FAILED, force = true)
            publishDiagnostics()
            return
        }
        val settings = container.settingsRepository.current()
        val profile = resolveProfile(settings.selectedProfileId)
        if (profile == null) {
            setBackgroundError("CONFIG_INVALID", "没有可用的映射配置")
            stateMachine.transition(ServiceState.FAILED, "没有可用的映射配置")
            updateNotification(NotificationState.FAILED, force = true)
            publishDiagnostics()
            return
        }
        cm.loadProfile(profile, save = false).onFailure { error ->
            setBackgroundError("CONFIG_INVALID", ErrorMessages.zh((error as? DaemonIpcException)?.code, error.message))
        }
        clearBackgroundError()
        stateMachine.transition(ServiceState.FOREGROUND_ACTIVE, "服务就绪")
        updateNotification(NotificationState.RUNNING, force = true)
        publishDiagnostics()
    }

    private suspend fun startMappingInternal() {
        val cm = container.connectionManager
        try {
            // 已有活动会话（含恢复中/观察模式）：不重复启动、不覆盖现有会话
            if (hasActiveSession() || recoveryJob?.isActive == true) {
                refreshDerivedStateAndNotify("start ignored: already active")
                return
            }
            clearBackgroundError()
            setState(ServiceState.STARTING, "开始映射")
            updateNotification(NotificationState.STARTING, force = true)
            setState(ServiceState.ROOT_INITIALIZING, "开始映射：检查 Root")
            val root = container.rootManager.detect()
            if (!root.available) {
                failSession("ROOT_SESSION_FAILED", "Root 权限不可用：${root.error ?: "请检查 Root 授权"}")
                return
            }
            setState(ServiceState.DAEMON_CONNECTING, "开始映射：连接 Native Daemon")
            val ensure = cm.ensureConnected()
            if (ensure.isFailure) {
                val error = ensure.exceptionOrNull()
                val code = (error as? DaemonIpcException)?.code ?: "DAEMON_START_FAILED"
                failSession(
                    if (code == "IPC_FAILED" || code == "TIMEOUT") "IPC_CONNECTION_LOST" else code,
                    ErrorMessages.zh(code, error?.message),
                )
                return
            }
            val settings = container.settingsRepository.current()
            val profile = resolveProfile(settings.selectedProfileId)
            if (profile == null) {
                failSession("CONFIG_INVALID", "没有可用的映射配置")
                return
            }
            cm.loadProfile(profile, save = false).getOrThrow()
            val sessionId = UUID.randomUUID().toString()
            val session = MappingSessionState(
                wasMappingActive = true,
                autoResume = settings.autoResumeOnServiceRestart,
                profileId = profile.profileId,
                controllerGroupId = null,
                sessionId = sessionId,
                screenOffKeepAlive = settings.screenOffKeepAlive,
                lastKnownState = "STARTING",
                lastHeartbeatSequence = 0,
                serviceRestartCount = serviceRestartCount,
                updatedAtElapsedMs = now(),
            )
            synchronized(stateLock) {
                activeSession = session
                observeActive = false
                observeSessionId = null
                mappingConfirmed = false
            }
            sessionStore.save(session)
            val result = cm.startMapping(leaseMs = BackgroundConfig.DAEMON_LEASE_MS, sessionId = sessionId)
            if (result.isFailure) {
                val error = result.exceptionOrNull()
                val code = (error as? DaemonIpcException)?.code ?: "DAEMON_START_FAILED"
                // 拉取 Daemon 的 FAILED 隔离详情供 UI 展示失败节点
                runCatching { cm.refreshStatus() }
                failSession(code, ErrorMessages.zh(code, error?.message))
                return
            }
            val status = result.getOrThrow()
            onMappingStarted(status, session)
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            val code = (e as? DaemonIpcException)?.code ?: "DAEMON_START_FAILED"
            failSession(code, ErrorMessages.zh(code, e.message))
        }
    }

    private suspend fun startObserveInternal() {
        val cm = container.connectionManager
        try {
            // 已有活动映射/观察会话：不重复启动，避免破坏当前会话
            if (hasActiveSession() || recoveryJob?.isActive == true) {
                return
            }
            // 观察模式不持久化会话：清理可能残留的旧会话意图
            sessionStore.clear(serviceRestartCount = serviceRestartCount)
            clearBackgroundError()
            setState(ServiceState.ROOT_INITIALIZING, "手柄测试：检查 Root")
            val root = container.rootManager.detect()
            if (!root.available) {
                failSession("ROOT_SESSION_FAILED", "Root 权限不可用：${root.error ?: "请检查 Root 授权"}")
                return
            }
            setState(ServiceState.DAEMON_CONNECTING, "手柄测试：连接 Native Daemon")
            val ensure = cm.ensureConnected()
            if (ensure.isFailure) {
                val error = ensure.exceptionOrNull()
                val code = (error as? DaemonIpcException)?.code ?: "DAEMON_START_FAILED"
                failSession(code, ErrorMessages.zh(code, error?.message))
                return
            }
            val sessionId = UUID.randomUUID().toString()
            val result = cm.startObserve(leaseMs = BackgroundConfig.DAEMON_LEASE_MS, sessionId = sessionId)
            if (result.isFailure) {
                val error = result.exceptionOrNull()
                val code = (error as? DaemonIpcException)?.code ?: "DAEMON_START_FAILED"
                failSession(code, ErrorMessages.zh(code, error?.message))
                return
            }
            val status = result.getOrThrow()
            synchronized(stateLock) {
                activeSession = null
                observeActive = true
                observeSessionId = sessionId
                mappingConfirmed = status.mappingActive
                lastDaemonStatus = status
            }
            stateMachine.transition(ServiceState.MAPPING_ACTIVE, "手柄测试（观察模式）")
            heartbeatManager.stop()
            heartbeatManager.start(sessionId, initialSequence = 0, resetSequence = true)?.let { heartbeatJob = it }
            syncWakeLock("观察模式不持有 WakeLock")
            refreshDerivedStateAndNotify("observe started")
            publishDiagnostics()
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            val code = (e as? DaemonIpcException)?.code ?: "DAEMON_START_FAILED"
            failSession(code, ErrorMessages.zh(code, e.message))
        }
    }

    private suspend fun onMappingStarted(status: DaemonStatus, session: MappingSessionState) {
        val updated = session.copy(
            wasMappingActive = true,
            controllerGroupId = status.activeDevice ?: session.controllerGroupId,
            profileId = status.profileId ?: session.profileId,
            lastKnownState = "RUNNING",
            updatedAtElapsedMs = now(),
        )
        synchronized(stateLock) {
            activeSession = updated
            mappingConfirmed = status.mappingActive
            lastDaemonStatus = status
        }
        sessionStore.save(updated)
        clearBackgroundError()
        stateMachine.transition(ServiceState.MAPPING_ACTIVE, "映射已激活")
        heartbeatManager.stop()
        heartbeatManager.start(updated.sessionId ?: "", initialSequence = updated.lastHeartbeatSequence, resetSequence = true)
            ?.let { heartbeatJob = it }
        syncWakeLock("映射已激活")
        refreshDerivedStateAndNotify("mapping started")
        publishDiagnostics()
    }

    private suspend fun stopMappingInternal(reason: String, clearSession: Boolean, stopServiceAfter: Boolean) {
        stopInProgress = true
        try {
            recoveryJob?.cancel()
            recoveryJob = null
            heartbeatManager.stop()
            heartbeatJob = null
            val hadActive = synchronized(stateLock) {
                activeSession != null || observeActive
            }
            if (hadActive) {
                runCatching { container.connectionManager.stopMapping() }
            }
            synchronized(stateLock) {
                activeSession = null
                observeActive = false
                observeSessionId = null
                mappingConfirmed = false
            }
            if (clearSession) {
                sessionStore.clear(serviceRestartCount = serviceRestartCount)
            }
            wakeLockManager.setDesired(false, "停止映射: $reason")
            statusRepository.updateWakeLock(wakeLockManager.snapshot(now()))
            clearBackgroundError()
            stateMachine.transition(ServiceState.STOPPED, reason)
            updateNotification(NotificationState.STOPPED, force = true)
            publishDiagnostics()
        } finally {
            stopInProgress = false
        }
        if (stopServiceAfter) {
            stopForegroundCompatAndSelf()
        }
    }

    private suspend fun emergencyStopInternal() {
        stopInProgress = true
        try {
            recoveryJob?.cancel()
            recoveryJob = null
            heartbeatManager.stop()
            heartbeatJob = null
            val result = runCatching { container.connectionManager.emergencyStop().getOrThrow() }
            if (result.isFailure) {
                // IPC 不可达时直接终止 Daemon 进程：内核回收 uinput 与 EVIOCGRAB，立即释放所有虚拟按键
                runCatching { container.daemonController.stopDaemon() }
            }
            synchronized(stateLock) {
                activeSession = null
                observeActive = false
                observeSessionId = null
                mappingConfirmed = false
            }
            sessionStore.clear(serviceRestartCount = serviceRestartCount)
            wakeLockManager.setDesired(false, "紧急停止")
            statusRepository.updateWakeLock(wakeLockManager.snapshot(now()))
            clearBackgroundError()
            stateMachine.transition(ServiceState.STOPPED, "紧急停止")
            publishDiagnostics()
        } finally {
            stopInProgress = false
        }
        stopForegroundCompatAndSelf()
    }

    private suspend fun selectProfileInternal(profileId: String?) {
        val id = profileId ?: container.settingsRepository.current().selectedProfileId
        val profile = resolveProfile(id) ?: return
        val session = synchronized(stateLock) { activeSession }
        if (session != null) {
            val updated = session.copy(profileId = profile.profileId, updatedAtElapsedMs = now())
            synchronized(stateLock) { activeSession = updated }
            sessionStore.save(updated)
        }
        if (container.connectionManager.connected.value) {
            container.connectionManager.loadProfile(profile, save = false).onFailure { error ->
                val code = (error as? DaemonIpcException)?.code ?: "CONFIG_INVALID"
                setBackgroundError(code, ErrorMessages.zh(code, error.message))
            }
        }
        publishDiagnostics()
    }

    private suspend fun updateConfigurationInternal() {
        val settings = container.settingsRepository.current()
        val profile = resolveProfile(settings.selectedProfileId) ?: return
        val session = synchronized(stateLock) { activeSession }
        if (session != null && session.profileId != profile.profileId) {
            val updated = session.copy(profileId = profile.profileId, updatedAtElapsedMs = now())
            synchronized(stateLock) { activeSession = updated }
            sessionStore.save(updated)
        }
        if (container.connectionManager.connected.value) {
            container.connectionManager.loadProfile(profile, save = false).onFailure { error ->
                val code = (error as? DaemonIpcException)?.code ?: "CONFIG_INVALID"
                setBackgroundError(code, ErrorMessages.zh(code, error.message))
            }
        }
        publishDiagnostics()
    }

    private suspend fun selectDeviceInternal(groupId: String?) {
        if (groupId.isNullOrBlank()) return
        container.connectionManager.selectDevice(groupId).onFailure { error ->
            val code = (error as? DaemonIpcException)?.code ?: "CONTROLLER_GROUP_NOT_FOUND"
            setBackgroundError(code, ErrorMessages.zh(code, error.message))
        }
        publishDiagnostics()
    }

    private suspend fun queryStatusInternal() {
        if (container.connectionManager.connected.value) {
            runCatching { container.connectionManager.refreshStatus() }
            runCatching { container.connectionManager.refreshDevices() }
        }
        publishDiagnostics()
    }

    private suspend fun restoreSessionInternal() {
        val stored = sessionStore.load()
        if (!stored.wasMappingActive || stored.sessionId.isNullOrBlank()) {
            stateMachine.transition(ServiceState.STOPPED, "服务重建：没有需要恢复的映射会话")
            publishDiagnostics()
            stopForegroundCompatAndSelf()
            return
        }
        val settings = container.settingsRepository.current()
        val allowAutoResume = settings.autoResumeOnServiceRestart && stored.autoResume
        if (!allowAutoResume) {
            sessionStore.clear(serviceRestartCount = serviceRestartCount)
            setBackgroundError("MAPPING_SESSION_EXPIRED", "服务曾被系统回收，自动恢复未开启，映射未恢复", "未恢复（自动恢复关闭）")
            stateMachine.transition(ServiceState.STOPPED, "自动恢复未开启")
            publishDiagnostics()
            stopForegroundCompatAndSelf()
            return
        }
        synchronized(stateLock) {
            activeSession = stored.copy(wasMappingActive = true)
            observeActive = false
            observeSessionId = null
            mappingConfirmed = false
            autoResumeEnabled = true
        }
        setState(ServiceState.STARTING, "服务重建：准备恢复映射会话")
        updateNotification(NotificationState.RECOVERING, force = true)
        setState(ServiceState.ROOT_INITIALIZING, "恢复：检查 Root")
        val root = container.rootManager.detect()
        if (!root.available) {
            failSession("ROOT_SESSION_FAILED", "Root 权限不可用，无法恢复映射：${root.error ?: "请重新授权"}", "恢复失败")
            return
        }
        stateMachine.transition(ServiceState.RECOVERING, "恢复：校验原 Daemon 会话")
        updateNotification(NotificationState.RECOVERING, force = true)
        publishDiagnostics()
        if (recoveryJob?.isActive == true) return
        recoveryJob = serviceScope.launch {
            val outcome = try {
                recoveryManager.recover(
                    RecoveryRequest(
                        sessionId = stored.sessionId ?: "",
                        profileId = stored.profileId,
                        controllerGroupId = stored.controllerGroupId,
                        autoResume = true,
                        leaseMs = BackgroundConfig.DAEMON_LEASE_MS,
                    ),
                )
            } catch (e: CancellationException) {
                RecoveryOutcome.Cancelled
            }
            if (!stopInProgress) {
                handleRecoveryOutcome(outcome)
            }
        }
    }

    // ------------------------- 心跳与恢复 -------------------------

    private fun onHeartbeatAck(ack: HeartbeatAck) {
        val status = synchronized(stateLock) { lastDaemonStatus }
        if (status != null) {
            val updated = status.copy(
                leaseRemainingMs = ack.leaseRemainingMs,
                mappingActive = ack.mappingActive,
                heartbeatSequence = ack.heartbeatSequence,
                heartbeatAcceptedCount = status.heartbeatAcceptedCount + 1,
            )
            synchronized(stateLock) { lastDaemonStatus = updated }
        }
        val current = stateMachine.current()
        if (current == ServiceState.CONNECTION_ERROR || current == ServiceState.RECONNECTING) {
            refreshDerivedStateAndNotify("heartbeat recovered")
        }
        publishDiagnostics()
    }

    private fun onHeartbeatFailure(failure: HeartbeatFailure) {
        if (stopInProgress || !hasActiveSession()) return
        triggerRecovery(failure.code, failure.message)
    }

    private fun triggerRecovery(code: String, message: String) {
        val session = synchronized(stateLock) { activeSession }
        if (session == null) {
            if (synchronized(stateLock) { observeActive }) {
                serviceScope.launch { failSession(code, message, "观察模式已停止") }
            }
            return
        }
        if (stopInProgress || synchronized(stateLock) { isDestroyed }) return
        if (recoveryJob?.isActive == true) return
        setState(ServiceState.CONNECTION_ERROR, "心跳异常: $code")
        setState(ServiceState.RECONNECTING, "开始自动恢复连接")
        setBackgroundError(code, ErrorMessages.zh(code, message), "正在尝试恢复连接")
        updateNotification(NotificationState.RECONNECTING, force = true)
        publishDiagnostics()
        recoveryJob = serviceScope.launch {
            val outcome = try {
                recoveryManager.recover(
                    RecoveryRequest(
                        sessionId = session.sessionId ?: "",
                        profileId = session.profileId,
                        controllerGroupId = session.controllerGroupId,
                        autoResume = session.autoResume && synchronized(stateLock) { autoResumeEnabled },
                        leaseMs = BackgroundConfig.DAEMON_LEASE_MS,
                    ),
                )
            } catch (e: CancellationException) {
                RecoveryOutcome.Cancelled
            }
            if (!stopInProgress) {
                handleRecoveryOutcome(outcome)
            }
        }
    }

    private suspend fun handleRecoveryOutcome(outcome: RecoveryOutcome) {
        if (stopInProgress) return
        when (outcome) {
            is RecoveryOutcome.ResumedExistingSession -> {
                val session = synchronized(stateLock) { activeSession } ?: return
                val status = outcome.status
                val updated = session.copy(
                    controllerGroupId = status.activeDevice ?: session.controllerGroupId,
                    profileId = status.profileId ?: session.profileId,
                    lastKnownState = "RUNNING",
                    updatedAtElapsedMs = now(),
                )
                synchronized(stateLock) {
                    activeSession = updated
                    mappingConfirmed = status.mappingActive
                    lastDaemonStatus = status
                }
                sessionStore.save(updated)
                clearBackgroundError()
                if (!heartbeatManager.isRunning()) {
                    heartbeatManager.start(
                        updated.sessionId ?: "",
                        initialSequence = updated.lastHeartbeatSequence,
                        resetSequence = true,
                    )?.let { heartbeatJob = it }
                }
                stateMachine.transition(ServiceState.MAPPING_ACTIVE, "已恢复原映射会话（未重复启动映射）")
                syncWakeLock("恢复原会话")
                refreshDerivedStateAndNotify("recovered existing session")
                publishDiagnostics()
            }
            is RecoveryOutcome.RestartedMapping -> {
                val session = synchronized(stateLock) { activeSession } ?: return
                val status = outcome.status
                val updated = session.copy(
                    sessionId = outcome.newSessionId,
                    controllerGroupId = status.activeDevice ?: session.controllerGroupId,
                    profileId = status.profileId ?: session.profileId,
                    lastKnownState = "RUNNING",
                    lastHeartbeatSequence = 0,
                    updatedAtElapsedMs = now(),
                )
                synchronized(stateLock) {
                    activeSession = updated
                    mappingConfirmed = status.mappingActive
                    lastDaemonStatus = status
                }
                sessionStore.save(updated)
                clearBackgroundError()
                heartbeatManager.stop()
                heartbeatManager.start(outcome.newSessionId, initialSequence = 0, resetSequence = true)
                    ?.let { heartbeatJob = it }
                stateMachine.transition(ServiceState.MAPPING_ACTIVE, "已重启 Daemon 并建立新映射会话")
                syncWakeLock("恢复映射")
                refreshDerivedStateAndNotify("restarted mapping")
                publishDiagnostics()
            }
            is RecoveryOutcome.Failed -> {
                failSession(outcome.code, outcome.message, "自动恢复失败")
            }
            RecoveryOutcome.Cancelled -> Unit
        }
    }

    private suspend fun failSession(code: String, message: String, recoveryResult: String? = null) {
        stopInProgress = true
        try {
            recoveryJob?.cancel()
            recoveryJob = null
            heartbeatManager.markFailed(code, message)
            heartbeatManager.stop()
            heartbeatJob = null
            synchronized(stateLock) {
                activeSession = null
                observeActive = false
                observeSessionId = null
                mappingConfirmed = false
            }
            sessionStore.clear(serviceRestartCount = serviceRestartCount)
            wakeLockManager.setDesired(false, "映射失败: $code")
            statusRepository.updateWakeLock(wakeLockManager.snapshot(now()))
            setBackgroundError(code, message, recoveryResult)
            stateMachine.transition(ServiceState.FAILED, "$code: $message")
            updateNotification(NotificationState.FAILED, force = true)
            publishDiagnostics()
        } finally {
            stopInProgress = false
        }
    }

    // ------------------------- 后台监控 -------------------------

    private fun startMonitoringJobs() {
        if (connectionMonitorJob?.isActive != true) {
            connectionMonitorJob = serviceScope.launch {
                while (isActive) {
                    delay(5000)
                    monitorConnectionOnce()
                }
            }
        }
        if (watchdogMonitorJob?.isActive != true) {
            watchdogMonitorJob = serviceScope.launch {
                var tick = 0
                while (isActive) {
                    delay(2000)
                    tick++
                    watchdogOnce(refreshPower = tick % 5 == 0)
                }
            }
        }
        if (diagnosticsJob?.isActive != true) {
            diagnosticsJob = serviceScope.launch {
                while (isActive) {
                    publishDiagnostics()
                    delay(2000)
                }
            }
        }
    }

    private suspend fun handleDaemonEvent(event: DaemonEvent) {
        when (event) {
            is DaemonEvent.MappingStarted -> {
                synchronized(stateLock) { lastDaemonStatus = event.status }
                if (hasActiveSession()) monitorConnectionOnce()
            }
            is DaemonEvent.MappingStopped -> if (hasActiveSession()) monitorConnectionOnce()
            is DaemonEvent.EngineError -> if (hasActiveSession()) monitorConnectionOnce()
            is DaemonEvent.DeviceDisconnected -> if (hasActiveSession()) monitorConnectionOnce()
            else -> Unit
        }
    }

    private suspend fun monitorConnectionOnce() {
        if (stopInProgress || !hasActiveSession()) return
        if (!workMutex.tryLock()) return
        try {
            if (stopInProgress || !hasActiveSession()) return
            if (recoveryJob?.isActive == true) return
            val cm = container.connectionManager
            if (!cm.connected.value) return
            val result = cm.refreshStatus()
            if (result.isFailure) return
            val status = result.getOrThrow()
            synchronized(stateLock) { lastDaemonStatus = status }
            if (status.mappingActive) {
                synchronized(stateLock) { mappingConfirmed = true }
                val session = synchronized(stateLock) { activeSession }
                if (session != null && status.activeDevice != null && status.activeDevice != session.controllerGroupId) {
                    val updated = session.copy(controllerGroupId = status.activeDevice, updatedAtElapsedMs = now())
                    synchronized(stateLock) { activeSession = updated }
                    sessionStore.save(updated)
                }
                syncWakeLock("状态刷新")
                return
            }
            // Daemon 侧映射已停止（且不是本服务主动停止：stopInProgress 已过滤）
            synchronized(stateLock) { mappingConfirmed = false }
            syncWakeLock("Daemon 映射已停止")
            val session = synchronized(stateLock) { activeSession }
            val observe = synchronized(stateLock) { observeActive }
            val code = status.lastStopCode
            val reason = status.lastStopReason
            if (observe) {
                heartbeatManager.stop()
                heartbeatJob = null
                synchronized(stateLock) {
                    observeActive = false
                    observeSessionId = null
                }
                stateMachine.transition(ServiceState.STOPPED, reason ?: "观察模式已停止")
                updateNotification(NotificationState.STOPPED, force = true)
                publishDiagnostics()
                stopForegroundCompatAndSelf()
                return
            }
            if (session == null) return
            val sessionEndedOnDaemon = status.sessionId == null || status.sessionId != session.sessionId
            if (sessionEndedOnDaemon) {
                // 会话在 Daemon 侧已结束（租约超时 / Daemon 重启）：交给恢复流程决定是否完整恢复
                triggerRecovery(
                    when (code) {
                        "DAEMON_HEARTBEAT_TIMEOUT" -> "DAEMON_HEARTBEAT_TIMEOUT"
                        "CONTROLLER_DISCONNECTED", "INPUT_NODE_DISCONNECTED" -> "CONTROLLER_DISCONNECTED"
                        else -> code?.takeIf { it.isNotBlank() } ?: "MAPPING_SESSION_EXPIRED"
                    },
                    reason ?: "Daemon 映射会话已结束",
                )
                return
            }
            val mappedCode = when (code) {
                "CONTROLLER_DISCONNECTED", "INPUT_NODE_DISCONNECTED", "CONTROLLER_GROUP_NOT_FOUND" -> "CONTROLLER_DISCONNECTED"
                "DAEMON_HEARTBEAT_TIMEOUT" -> "DAEMON_HEARTBEAT_TIMEOUT"
                "EXCLUSIVE_INPUT_FAILED", "PARTIAL_GRAB_ROLLBACK", "INPUT_NODE_GRAB_FAILED",
                "INPUT_NODE_OPEN_FAILED", "INPUT_GROUP_CHANGED", "DEVICE_GRAB_FAILED" -> "EXCLUSIVE_INPUT_FAILED"
                "USER_STOP", "EMERGENCY_STOP", "SHUTDOWN" -> "MAPPING_SESSION_EXPIRED"
                else -> "MAPPING_SESSION_EXPIRED"
            }
            failSession(mappedCode, reason ?: ErrorMessages.zh(mappedCode, code), "已安全停止")
        } finally {
            workMutex.unlock()
        }
    }

    private suspend fun watchdogOnce(refreshPower: Boolean) {
        if (refreshPower) {
            val snapshot = powerStateMonitor.snapshot(now())
            statusRepository.updatePowerSnapshotOnly(snapshot)
        }
        if (!hasActiveSession()) {
            publishDiagnostics()
            return
        }
        if (recoveryJob?.isActive != true && !stopInProgress && heartbeatManager.isLeaseExpired(now())) {
            failSession("DAEMON_HEARTBEAT_TIMEOUT", "Daemon 心跳租约超时，映射已安全停止", "未恢复")
            return
        }
        syncWakeLock("watchdog")
        refreshDerivedStateAndNotify("watchdog")
        publishDiagnostics()
    }

    private fun refreshDerivedStateAndNotify(trigger: String) {
        val session = synchronized(stateLock) { activeSession }
        val observe = synchronized(stateLock) { observeActive }
        val confirmed = synchronized(stateLock) { mappingConfirmed }
        val visible = synchronized(stateLock) { uiVisible }
        if (session == null && !observe) return
        val current = stateMachine.current()
        if (current == ServiceState.FAILED || current == ServiceState.STOPPED) return
        val recoveryActive = recoveryJob?.isActive == true
        val interactive = powerStateMonitor.isInteractive()
        val nextState = when {
            recoveryActive -> if (current == ServiceState.RECONNECTING || current == ServiceState.CONNECTION_ERROR) {
                ServiceState.RECONNECTING
            } else {
                ServiceState.RECOVERING
            }
            !confirmed -> current
            !interactive -> ServiceState.SCREEN_OFF_ACTIVE
            !visible -> ServiceState.BACKGROUND_RUNNING
            else -> ServiceState.MAPPING_ACTIVE
        }
        if (nextState != current) {
            stateMachine.transition(nextState, trigger)
        }
        val hb = heartbeatManager.diagnostics.value
        val notification = when {
            stateMachine.current() == ServiceState.SCREEN_OFF_ACTIVE -> NotificationState.SCREEN_OFF_ACTIVE
            recoveryActive -> if (hb.state == "RECONNECTING") NotificationState.RECOVERING else NotificationState.RECONNECTING
            hb.state == "DEGRADED" -> NotificationState.DEGRADED
            hb.state == "RECONNECTING" -> NotificationState.RECONNECTING
            stateMachine.current() == ServiceState.BACKGROUND_RUNNING -> NotificationState.BACKGROUND_RUNNING
            else -> NotificationState.RUNNING
        }
        updateNotification(notification)
        publishServiceState()
    }

    // ------------------------- 通知与诊断 -------------------------

    private fun buildNotificationContent(state: NotificationState): NotificationContent {
        val status = synchronized(stateLock) { lastDaemonStatus } ?: container.connectionManager.status.value
        val shouldHold = synchronized(stateLock) { activeSession != null && mappingConfirmed && screenOffKeepAlive && !observeActive }
        return NotificationContentBuilder.build(
            state = state,
            status = status,
            error = statusRepository.error.value,
            wakeLockHeld = wakeLockManager.isHeld(),
            wakeLockRequested = shouldHold,
            heartbeat = heartbeatManager.diagnostics.value,
            observeOnly = synchronized(stateLock) { observeActive },
        )
    }

    private fun updateNotification(state: NotificationState, force: Boolean = false) {
        if (synchronized(stateLock) { isDestroyed }) return
        val content = buildNotificationContent(state)
        synchronized(notificationLock) {
            if (!force && content == lastNotificationContent && state == notificationState) return
            lastNotificationContent = content
            notificationState = state
        }
        notificationController.update(content)
    }

    private fun syncWakeLock(reason: String) {
        val shouldHold = synchronized(stateLock) {
            activeSession != null && mappingConfirmed && screenOffKeepAlive && !observeActive
        }
        wakeLockManager.setDesired(shouldHold, reason)
        val wl = wakeLockManager.snapshot(now())
        statusRepository.updateWakeLock(wl)
        if (shouldHold && !wl.held) {
            if (statusRepository.error.value == null) {
                statusRepository.updateError(
                    BackgroundError(
                        code = "WAKELOCK_NOT_HELD",
                        message = wl.lastError ?: "CPU 唤醒锁未持有，屏幕关闭后可能暂停映射",
                        timestampElapsedMs = now(),
                        recoveryResult = "未持有",
                    ),
                )
            }
        } else if (!shouldHold && statusRepository.error.value?.code == "WAKELOCK_NOT_HELD") {
            statusRepository.updateError(null)
        }
    }

    private fun setState(next: ServiceState, reason: String) {
        stateMachine.transition(next, reason)
        publishServiceState()
    }

    private fun setBackgroundError(code: String, message: String, recoveryResult: String? = null) {
        statusRepository.updateError(
            BackgroundError(
                code = code,
                message = message,
                timestampElapsedMs = now(),
                recoveryResult = recoveryResult,
            ),
        )
        container.connectionManager.updateLastError(ErrorMessages.zh(code, message))
    }

    private fun clearBackgroundError() {
        statusRepository.updateError(null)
        container.connectionManager.clearLastError()
    }

    private fun hasActiveSession(): Boolean = synchronized(stateLock) { activeSession != null || observeActive }

    private suspend fun resolveProfile(profileId: String?): ProfileDto? =
        (if (profileId != null) container.profileRepository.getProfile(profileId) else null)
            ?: container.profileRepository.getDefaultProfile()

    private fun buildServiceDiagnostics(now: Long): ServiceDiagnostics = ServiceDiagnostics(
        state = stateMachine.current().name,
        isForeground = serviceForeground,
        isStarted = true,
        isDestroyed = synchronized(stateLock) { isDestroyed },
        restartCount = serviceRestartCount,
        startedAtElapsedMs = serviceStartedAtElapsed,
        uptimeMs = if (serviceStartedAtElapsed > 0) (now - serviceStartedAtElapsed).coerceAtLeast(0) else 0,
        pid = Process.myPid(),
        notificationState = notificationState.name,
        taskRemovedCount = synchronized(stateLock) { taskRemovedCount },
        invalidTransitionCount = stateMachine.invalidTransitionCount(),
    )

    private fun publishServiceState() {
        val now = now()
        val service = buildServiceDiagnostics(now)
        statusRepository.updateServiceState(stateMachine.current())
        statusRepository.updateService(service)
        val snapshot = statusRepository.snapshot.value
        statusRepository.updateSnapshot(snapshot.copy(service = service, generatedAtElapsedMs = now))
    }

    private fun publishDiagnostics() {
        val now = now()
        val service = buildServiceDiagnostics(now)
        val hb = heartbeatManager.diagnostics.value
        val wl = wakeLockManager.snapshot(now)
        val power = powerStateMonitor.lastSnapshot
        val recovery = recoveryManager.diagnostics.value
        val status = synchronized(stateLock) { lastDaemonStatus } ?: container.connectionManager.status.value
        val daemon = DaemonDiagnostics(
            running = status?.running == true,
            ipcConnected = container.connectionManager.connected.value,
            mappingActive = status?.mappingActive == true,
            mappingState = status?.mappingState ?: "STOPPED",
            exclusiveInputActive = status?.inputIsolation?.isExclusiveActive == true,
            sessionId = status?.sessionId,
            leaseRemainingMs = status?.leaseRemainingMs ?: 0,
            heartbeatAcceptedCount = status?.heartbeatAcceptedCount ?: 0,
            heartbeatRejectedCount = status?.heartbeatRejectedCount ?: 0,
            uinputKeyboard = status?.uinput?.keyboard == true,
            uinputMouse = status?.uinput?.mouse == true,
            activeDeviceName = status?.activeDeviceName,
            profileName = status?.profileName,
            daemonUptimeMs = status?.uptimeMs ?: 0,
            lastStopReason = status?.lastStopReason,
            lastStopCode = status?.lastStopCode,
        )
        val error = statusRepository.error.value
        val snapshot = BackgroundDiagnosticsSnapshot(
            service = service,
            heartbeat = hb,
            daemon = daemon,
            wakeLock = wl,
            power = power,
            recovery = recovery,
            error = error,
            generatedAtElapsedMs = now,
        )
        statusRepository.updateServiceState(stateMachine.current())
        statusRepository.updateService(service)
        statusRepository.updateHeartbeat(hb)
        statusRepository.updateDaemon(daemon)
        statusRepository.updateWakeLock(wl)
        statusRepository.updatePower(power)
        statusRepository.updateRecovery(recovery)
        statusRepository.updateSnapshot(snapshot)
    }

    private fun now(): Long = SystemClock.elapsedRealtime()

    override fun onDestroy() {
        synchronized(stateLock) { isDestroyed = true }
        // 注意：不主动停止映射/不清理持久化会话——系统回收后由 START_STICKY 恢复流程校验会话；
        // 用户主动停止映射/紧急停止/停止服务时已在对应指令中清理会话。
        serviceScope.cancel()
        heartbeatJob = null
        connectionMonitorJob = null
        watchdogMonitorJob = null
        recoveryJob = null
        diagnosticsJob = null
        settingsJob = null
        eventsJob = null
        wakeLockManager.setDesired(false, "Service 销毁清理")
        container.connectionManager.setServiceRunning(false)
        serviceForeground = false
        if (activeInstance === this) {
            activeInstance = null
        }
        val now = now()
        val finalService = ServiceDiagnostics(
            state = ServiceState.STOPPED.name,
            isForeground = false,
            isStarted = false,
            isDestroyed = true,
            restartCount = serviceRestartCount,
            startedAtElapsedMs = serviceStartedAtElapsed,
            uptimeMs = if (serviceStartedAtElapsed > 0) (now - serviceStartedAtElapsed).coerceAtLeast(0) else 0,
            pid = Process.myPid(),
            notificationState = NotificationState.STOPPED.name,
            taskRemovedCount = synchronized(stateLock) { taskRemovedCount },
            invalidTransitionCount = stateMachine.invalidTransitionCount(),
        )
        statusRepository.updateServiceState(ServiceState.STOPPED)
        statusRepository.updateService(finalService)
        statusRepository.updateWakeLock(wakeLockManager.snapshot(now))
        statusRepository.updateSnapshot(
            statusRepository.snapshot.value.copy(service = finalService, generatedAtElapsedMs = now),
        )
        notificationController.cancel()
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private inner class ServiceRecoveryOperations : RecoveryOperations {
        override suspend fun isSocketReachable(): Boolean = container.daemonController.isReachable()

        override suspend fun queryStatus(): Result<DaemonStatus> = container.connectionManager.refreshStatus()

        override suspend fun isRootAvailable(): Boolean = container.rootManager.detect().available

        override suspend fun isDaemonProcessRunning(): Boolean = container.daemonController.isDaemonProcessRunning()

        override suspend fun ensureDaemonRunning(): Result<Unit> = container.connectionManager.ensureConnected()

        override suspend fun loadProfile(profileId: String): Result<Unit> {
            val profile = resolveProfile(profileId)
                ?: return Result.failure(IllegalStateException("没有可用的映射配置"))
            return container.connectionManager.loadProfile(profile, save = false).map { }
        }

        override suspend fun startMapping(sessionId: String, leaseMs: Long): Result<DaemonStatus> =
            container.connectionManager.startMapping(leaseMs = leaseMs, sessionId = sessionId)

        override suspend fun stopMapping(): Result<DaemonStatus> = container.connectionManager.stopMapping()
    }
}
