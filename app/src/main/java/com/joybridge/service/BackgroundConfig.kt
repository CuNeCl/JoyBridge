package com.joybridge.service

/** 后台运行与心跳参数集中定义（与 Native Daemon 的租约范围协调）。 */
object BackgroundConfig {
    const val HEARTBEAT_INTERVAL_MS = 5000L
    const val HEARTBEAT_TIMEOUT_MS = 45000L
    const val DAEMON_LEASE_MS = 45000L
    const val HEARTBEAT_OWNER = "MappingService"
    const val HEARTBEAT_TYPE = "SERVICE_OWNER"

    val RECONNECT_DELAYS_MS = longArrayOf(1000, 2000, 4000, 8000, 10000)
    const val MAX_FULL_RESTARTS = 3
    const val RESTART_WINDOW_MS = 5 * 60 * 1000L

    const val WAKE_LOCK_TAG = "JoyBridge:MappingCpu"

    const val SESSION_FILE_NAME = "mapping_session.json"
}
