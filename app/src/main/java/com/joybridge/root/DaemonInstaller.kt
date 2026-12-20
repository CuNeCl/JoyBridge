package com.joybridge.root

import android.content.Context
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.File
import java.security.MessageDigest

/** 将 APK 内的 Native Daemon 部署到可执行目录并完成 --self-test 验证。 */
class DaemonInstaller(
    private val context: Context,
    private val rootManager: RootManager,
) {
    data class DeployResult(
        val binaryPath: String,
        val stateDir: String,
        val message: String,
    )

    companion object {
        const val BINARY_NAME = "joybridge-daemon"
        const val NATIVE_LIB_NAME = "libjoybridge-daemon.so"
        val CANDIDATE_DIRS = listOf("/data/local/tmp/joybridge", "/data/adb/joybridge", "/data/local/joybridge")
    }

    suspend fun deployIfNeeded(force: Boolean = false): Result<DeployResult> = withContext(Dispatchers.IO) {
        val source = File(context.applicationInfo.nativeLibraryDir, NATIVE_LIB_NAME)
        if (!source.exists()) {
            return@withContext Result.failure(
                IllegalStateException("安装包中未找到 Native Daemon（${source.absolutePath}），请确认 APK 包含对应 ABI"),
            )
        }
        if (!force) {
            val existing = findExistingBinary()
            if (existing != null && verifyBinary(existing.first) && matchesBundledBinary(source, existing.first)) {
                return@withContext Result.success(
                    DeployResult(existing.first, existing.second, "已复用现有 Daemon（自检通过且与安装包一致）"),
                )
            }
        }
        var lastError = "没有可用的可执行运行目录"
        for (dir in CANDIDATE_DIRS) {
            val binPath = "$dir/bin/$BINARY_NAME"
            val result = installTo(dir, binPath, source)
            if (result.isSuccess) {
                return@withContext result
            }
            lastError = result.exceptionOrNull()?.message ?: "部署失败"
        }
        Result.failure(IllegalStateException("Daemon 部署失败：$lastError"))
    }

    private suspend fun findExistingBinary(): Pair<String, String>? {
        for (dir in CANDIDATE_DIRS) {
            val bin = "$dir/bin/$BINARY_NAME"
            val check = rootManager.runAsRoot("[ -x \"$bin\" ] && echo ok || echo missing", 3000)
            if (check.output.contains("ok")) {
                return bin to dir
            }
        }
        return null
    }

    suspend fun verifyBinary(binaryPath: String): Boolean {
        val result = rootManager.runAsRoot("\"$binaryPath\" --self-test", 8000)
        return result.ok && result.output.contains("self-test OK")
    }

    /** 设备上已部署的 Daemon 二进制是否与当前 APK 内置版本完全一致（用于升级后自动更新）。 */
    suspend fun isBundledBinaryCurrent(): Boolean {
        val source = File(context.applicationInfo.nativeLibraryDir, NATIVE_LIB_NAME)
        if (!source.exists()) return true  // 无内置二进制时不在此处触发更新
        val existing = findExistingBinary() ?: return false
        return matchesBundledBinary(source, existing.first)
    }

    /**
     * 校验设备上已有 Daemon 二进制与当前 APK 内置版本一致（SHA-256）。
     * 避免升级/重装后复用旧版本 Daemon 导致心跳会话、协议字段或 arm64 修复未生效。
     */
    private suspend fun matchesBundledBinary(source: File, binaryPath: String): Boolean {
        val localHash = sha256Of(source) ?: return false
        val result = rootManager.runAsRoot("sha256sum \"$binaryPath\" 2>/dev/null || true", 3000)
        val remoteHash = result.output.trim().substringBefore(' ').lowercase()
        return remoteHash.isNotEmpty() && remoteHash == localHash
    }

    private fun sha256Of(file: File): String? = runCatching {
        val digest = MessageDigest.getInstance("SHA-256")
        file.inputStream().use { input ->
            val buffer = ByteArray(8192)
            while (true) {
                val read = input.read(buffer)
                if (read <= 0) break
                digest.update(buffer, 0, read)
            }
        }
        digest.digest().joinToString("") { "%02x".format(it) }
    }.getOrNull()

    private suspend fun installTo(dir: String, binPath: String, source: File): Result<DeployResult> {
        val src = source.absolutePath
        // 先清理旧文件，复制后执行 --self-test 验证可执行性与内核 uinput 能力
        val command = "mkdir -p \"$dir/bin\" && chmod 755 \"$dir\" \"$dir/bin\" && " +
            "rm -f \"$binPath\" && cp \"$src\" \"$binPath\" && chmod 755 \"$binPath\" && " +
            "\"$binPath\" --self-test"
        val result = rootManager.runAsRoot(command, 12000)
        if (result.timedOut) {
            return Result.failure(IllegalStateException("部署自检超时（目录 $dir）"))
        }
        if (!result.ok || !result.output.contains("self-test OK")) {
            val detail = result.output.takeLast(300).ifBlank { "exitCode=${result.exitCode}" }
            return Result.failure(IllegalStateException("目录 $dir 部署/自检失败：$detail"))
        }
        return Result.success(DeployResult(binPath, dir, result.output.lines().lastOrNull { it.contains("self-test OK") } ?: "自检通过"))
    }
}
