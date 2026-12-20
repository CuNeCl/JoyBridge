package com.joybridge.root

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.util.concurrent.TimeUnit

data class RootResult(
    val exitCode: Int,
    val output: String,
    val timedOut: Boolean = false,
) {
    val ok: Boolean get() = exitCode == 0 && !timedOut
}

interface CommandExecutor {
    fun execute(command: String, timeoutMs: Long): RootResult
}

/** 通过 su 执行 Root 命令。命令全部由应用内部构造（常量 + 已校验路径），不接受用户任意输入。 */
class ProcessCommandExecutor : CommandExecutor {
    override fun execute(command: String, timeoutMs: Long): RootResult {
        val process = try {
            ProcessBuilder("su", "-c", command).redirectErrorStream(true).start()
        } catch (e: Exception) {
            return RootResult(-1, "无法启动 su: ${e.message}")
        }
        val output = StringBuilder()
        val reader = Thread {
            try {
                process.inputStream.bufferedReader().use { reader ->
                    var line = reader.readLine()
                    while (line != null) {
                        output.append(line).append('\n')
                        line = reader.readLine()
                    }
                }
            } catch (_: Exception) {
            }
        }
        reader.isDaemon = true
        reader.start()
        val finished = try {
            process.waitFor(timeoutMs, TimeUnit.MILLISECONDS)
        } catch (e: InterruptedException) {
            process.destroyForcibly()
            return RootResult(-1, output.toString(), timedOut = true)
        }
        if (!finished) {
            process.destroyForcibly()
            reader.join(300)
            return RootResult(-1, output.toString(), timedOut = true)
        }
        reader.join(300)
        return RootResult(process.exitValue(), output.toString().trimEnd('\n'))
    }
}

data class RootState(
    val available: Boolean,
    val backend: String,
    val uid: Int?,
    val error: String?,
    val selinux: String?,
) {
    val backendDisplayName: String
        get() = when (backend) {
            "magisk" -> "Magisk"
            "kernelsu" -> "KernelSU"
            "apatch" -> "APatch"
            "su" -> "标准 su"
            else -> "未检测到"
        }
}

class RootManager(private val executor: CommandExecutor = ProcessCommandExecutor()) {
    suspend fun detect(): RootState = withContext(Dispatchers.IO) {
        val idResult = executor.execute("id", 5000)
        if (idResult.timedOut) {
            return@withContext RootState(false, "none", null, "Root 授权超时，请在 Root 管理器中允许 JoyBridge", null)
        }
        if (idResult.exitCode != 0) {
            return@withContext RootState(false, "none", null, "未检测到可用的 su 或未授予 Root 权限", null)
        }
        val idLine = idResult.output.trim()
        val uid = Regex("uid=(\\d+)").find(idLine)?.groupValues?.get(1)?.toIntOrNull()
        val versionResult = executor.execute("su -v 2>/dev/null || true", 3000)
        val backend = detectBackend(versionResult.output, idLine)
        val selinux = executor.execute("getenforce 2>/dev/null || true", 3000).output.trim().ifBlank { "Unknown" }
        if (uid == 0) {
            RootState(true, backend, 0, null, selinux)
        } else {
            RootState(false, backend, uid, "未获得 root 身份（uid=$uid）", selinux)
        }
    }

    fun detectBackend(versionOutput: String, idOutput: String): String {
        val version = versionOutput.uppercase()
        val id = idOutput.lowercase()
        return when {
            version.contains("MAGISK") || id.contains("u:r:magisk") -> "magisk"
            version.contains("KERNELSU") || version.contains("KERNEL SU") || id.contains("u:r:su:s0") && version.contains("KSU") -> "kernelsu"
            version.contains("APATCH") || id.contains("apatch") -> "apatch"
            else -> "su"
        }
    }

    suspend fun runAsRoot(command: String, timeoutMs: Long = 10000): RootResult =
        withContext(Dispatchers.IO) { executor.execute(command, timeoutMs) }

    /** 读取输入设备与 uinput 的 SELinux 上下文，用于权限问题诊断。 */
    suspend fun readSelinuxContexts(): String = withContext(Dispatchers.IO) {
        val result = executor.execute(
            "getenforce; ls -Z /dev/uinput /dev/input/event* 2>/dev/null | head -n 20",
            5000,
        )
        result.output.trim()
    }

    /** 读取最近的 SELinux AVC 拒绝记录（仅保留最近 5 条并截断超长行，避免诊断页被日志淹没）。 */
    suspend fun readRecentAvc(): String = withContext(Dispatchers.IO) {
        val result = executor.execute(
            "dmesg 2>/dev/null | grep -i 'avc: denied' | tail -n 5 | cut -c1-200",
            5000,
        )
        result.output.trim()
    }
}
