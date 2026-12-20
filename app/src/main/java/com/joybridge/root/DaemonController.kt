package com.joybridge.root

import com.joybridge.ipc.DaemonClient
import com.joybridge.ipc.ProtocolConstants
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext

/** 负责通过 Root 部署、启动、停止 joybridge-daemon，并验证 IPC 可达。 */
class DaemonController(
    private val rootManager: RootManager,
    private val installer: DaemonInstaller,
    private val client: DaemonClient,
    private val appUid: Int,
    private val expectedDaemonVersion: String = "",
) {
    @Volatile
    var lastStateDir: String = DaemonInstaller.CANDIDATE_DIRS.first()

    suspend fun isReachable(): Boolean = withContext(Dispatchers.IO) {
        if (client.connected.value) {
            if (client.ping().isSuccess) {
                // 重连/恢复后确保事件订阅仍然有效
                client.subscribeEvents()
                return@withContext true
            }
            client.disconnect()
        }
        if (!client.connect()) return@withContext false
        if (client.ping().isSuccess) {
            client.subscribeEvents()
            return@withContext true
        }
        client.disconnect()
        false
    }

    /** 检查 Native Daemon 进程是否仍在运行（用于区分「IPC 短暂断开」与「Daemon 已退出」）。 */
    suspend fun isDaemonProcessRunning(): Boolean = withContext(Dispatchers.IO) {
        for (dir in DaemonInstaller.CANDIDATE_DIRS) {
            val command = "if [ -f \"$dir/daemon.pid\" ]; then " +
                "pid=\$(cat \"$dir/daemon.pid\" 2>/dev/null); " +
                "case \"\$pid\" in ''|*[!0-9]*) exit 1 ;; *) kill -0 \"\$pid\" 2>/dev/null ;; esac; " +
                "else exit 1; fi"
            val result = rootManager.runAsRoot(command, 2000)
            if (result.ok) return@withContext true
        }
        false
    }

    suspend fun ensureRunning(): Result<Unit> = withContext(Dispatchers.IO) {
        if (isReachable()) {
            val status = client.getStatus().getOrNull()
            val versionOk = expectedDaemonVersion.isBlank() ||
                status?.daemonVersion == expectedDaemonVersion
            if (versionOk && installer.isBundledBinaryCurrent()) {
                client.subscribeEvents()
                return@withContext Result.success(Unit)
            }
            // 已有 Daemon 可连接但版本/二进制与当前 APK 不一致（例如升级后旧进程仍在运行）：
            // 停止旧实例，继续部署当前 APK 内置的新二进制。
            stopDaemon()
            delay(300)
        }
        val deploy = installer.deployIfNeeded().getOrElse { return@withContext Result.failure(it) }
        lastStateDir = deploy.stateDir
        // 能走到这里说明当前没有「可连接且版本匹配」的 Daemon；此时可能仍有残留旧实例占用抽象 Socket
        // （例如旧安装 UID 不同导致 allow-uid 不匹配、PID 文件被失败启动覆盖或缺失）。
        // 统一先清理残留进程（PID 文件 + pidof 兜底），再启动当前版本 Daemon，避免 Address already in use。
        stopDaemon()
        delay(300)
        val logPath = "${deploy.stateDir}/daemon.log"
        val startCommand = "cd \"${deploy.stateDir}\" && nohup \"${deploy.binaryPath}\" --daemon " +
            "--socket ${ProtocolConstants.DEFAULT_SOCKET_NAME} " +
            "--allow-uid 0,$appUid " +
            "--state-dir \"${deploy.stateDir}\" " +
            "> \"$logPath\" 2>&1 < /dev/null &"
        rootManager.runAsRoot(startCommand, 5000)

        val deadline = System.currentTimeMillis() + 4000
        while (System.currentTimeMillis() < deadline) {
            delay(150)
            if (client.connect()) {
                if (client.ping().isSuccess) {
                    client.subscribeEvents()
                    return@withContext Result.success(Unit)
                }
                client.disconnect()
            }
        }
        val logTail = rootManager.runAsRoot("tail -n 20 \"$logPath\" 2>/dev/null || true", 3000).output
        val detail = logTail.takeLast(400).ifBlank { "无法连接到 @${ProtocolConstants.DEFAULT_SOCKET_NAME}" }
        Result.failure(IllegalStateException("后台映射服务启动失败：$detail"))
    }

    suspend fun stopDaemon(): Result<Unit> = withContext(Dispatchers.IO) {
        if (client.connected.value) {
            client.shutdown()
            delay(400)
        }
        client.disconnect()
        // IPC 不可达时按 PID 文件兜底停止（PID 文件由 Daemon 写入运行目录）
        for (dir in DaemonInstaller.CANDIDATE_DIRS) {
            val command = "if [ -f \"$dir/daemon.pid\" ]; then " +
                "pid=\$(cat \"$dir/daemon.pid\" 2>/dev/null); " +
                "case \"\$pid\" in ''|*[!0-9]*) ;; *) kill \"\$pid\" 2>/dev/null || true ;; esac; " +
                "rm -f \"$dir/daemon.pid\"; fi"
            rootManager.runAsRoot(command, 3000)
        }
        // 兜底：清理没有 PID 文件残留的同名 Daemon 进程，避免占用抽象 Socket 或持有 uinput/EVIOCGRAB
        rootManager.runAsRoot(
            "for p in \$(pidof joybridge-daemon 2>/dev/null); do kill \"\$p\" 2>/dev/null || true; done",
            2000,
        )
        Result.success(Unit)
    }

    suspend fun readDaemonLogTail(lines: Int = 60): String = withContext(Dispatchers.IO) {
        val logPath = "$lastStateDir/daemon.log"
        rootManager.runAsRoot("tail -n $lines \"$logPath\" 2>/dev/null || true", 3000).output
    }
}
