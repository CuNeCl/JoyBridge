package com.joybridge.power

import android.content.Context
import android.os.PowerManager
import android.os.SystemClock
import com.joybridge.diagnostics.WakeLockDiagnostics
import com.joybridge.service.BackgroundConfig
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/** WakeLock 底层抽象：便于在 JVM 单元测试中注入假实现。 */
interface WakeLockBackend {
    fun acquire(tag: String): Boolean
    fun release()
    fun isHeld(): Boolean
}

class AndroidWakeLockBackend(context: Context) : WakeLockBackend {
    private val wakeLock: PowerManager.WakeLock? = runCatching {
        val powerManager = context.applicationContext.getSystemService(Context.POWER_SERVICE) as? PowerManager
        powerManager?.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, BackgroundConfig.WAKE_LOCK_TAG)?.apply {
            // 关闭引用计数，由 WakeLockManager 统一做幂等管理，避免重复 acquire 导致引用泄漏
            setReferenceCounted(false)
        }
    }.getOrNull()

    override fun acquire(tag: String): Boolean {
        val lock = wakeLock ?: return false
        return try {
            lock.acquire()
            lock.isHeld
        } catch (e: Exception) {
            false
        }
    }

    override fun release() {
        val lock = wakeLock ?: return
        try {
            if (lock.isHeld) lock.release()
        } catch (_: Exception) {
        }
    }

    override fun isHeld(): Boolean = runCatching { wakeLock?.isHeld == true }.getOrDefault(false)
}

/**
 * 统一管理 Android CPU 唤醒锁（仅使用 PARTIAL_WAKE_LOCK，允许正常熄屏）。
 * 约束：
 * - 固定 tag `JoyBridge:MappingCpu`，不重复创建/持有多个 WakeLock；
 * - 幂等获取/释放，持有/释放状态可观测；
 * - 仅在「映射已确认 ACTIVE 且用户启用屏幕关闭持续运行」时持有，停止/失败/销毁立即释放。
 */
class WakeLockManager(
    private val backend: WakeLockBackend,
    private val clock: () -> Long = { SystemClock.elapsedRealtime() },
    val tag: String = BackgroundConfig.WAKE_LOCK_TAG,
) {
    private val lock = Any()
    private val _diagnostics = MutableStateFlow(WakeLockDiagnostics(tag = tag))
    val diagnostics: StateFlow<WakeLockDiagnostics> = _diagnostics

    private var held = false
    private var requested = false
    private var acquiredAt: Long? = null
    private var releasedAt: Long? = null
    private var accumulatedHeldMs = 0L
    private var holdCount = 0
    private var releaseCount = 0
    private var lastError: String? = null

    fun isHeld(): Boolean = synchronized(lock) { held }

    /** 根据外部条件同步期望状态：shouldHold=true 时获取，false 时释放；重复调用幂等。返回当前是否持有。 */
    fun setDesired(shouldHold: Boolean, reason: String = ""): Boolean {
        synchronized(lock) {
            requested = shouldHold
            if (shouldHold) {
                if (held) {
                    publishLocked()
                    return true
                }
                acquireLocked(reason)
                return held
            }
            if (!held) {
                publishLocked()
                return false
            }
            releaseLocked(reason)
            return false
        }
    }

    fun acquire(reason: String = ""): Boolean {
        synchronized(lock) {
            requested = true
            if (held) {
                publishLocked()
                return true
            }
            acquireLocked(reason)
            return held
        }
    }

    fun release(reason: String = ""): Boolean {
        synchronized(lock) {
            requested = false
            if (!held) {
                publishLocked()
                return false
            }
            releaseLocked(reason)
            return false
        }
    }

    fun snapshot(nowMs: Long = clock()): WakeLockDiagnostics = synchronized(lock) {
        val heldNow = held
        val total = accumulatedHeldMs + if (heldNow && acquiredAt != null) (nowMs - acquiredAt!!).coerceAtLeast(0) else 0L
        WakeLockDiagnostics(
            requested = requested,
            held = heldNow,
            tag = tag,
            acquiredAtElapsedMs = acquiredAt,
            releasedAtElapsedMs = releasedAt,
            totalHeldMs = total,
            holdCount = holdCount,
            releaseCount = releaseCount,
            lastError = lastError,
        )
    }

    private fun acquireLocked(reason: String) {
        val ok = try {
            backend.acquire(tag) && backend.isHeld()
        } catch (e: Exception) {
            lastError = e.message ?: "WakeLock 获取异常"
            false
        }
        if (!ok) {
            if (lastError == null) lastError = "WakeLock 获取失败（PARTIAL_WAKE_LOCK 未生效）"
            held = false
            publishLocked()
            return
        }
        held = true
        acquiredAt = clock()
        releasedAt = null
        holdCount++
        lastError = null
        publishLocked()
    }

    private fun releaseLocked(reason: String) {
        val now = clock()
        try {
            backend.release()
        } catch (e: Exception) {
            lastError = e.message ?: "WakeLock 释放异常"
        }
        if (held && acquiredAt != null) {
            accumulatedHeldMs += (now - acquiredAt!!).coerceAtLeast(0)
        }
        held = false
        releasedAt = now
        releaseCount++
        publishLocked()
    }

    private fun publishLocked() {
        val now = clock()
        val heldNow = held
        val total = accumulatedHeldMs + if (heldNow && acquiredAt != null) (now - acquiredAt!!).coerceAtLeast(0) else 0L
        _diagnostics.value = WakeLockDiagnostics(
            requested = requested,
            held = heldNow,
            tag = tag,
            acquiredAtElapsedMs = acquiredAt,
            releasedAtElapsedMs = releasedAt,
            totalHeldMs = total,
            holdCount = holdCount,
            releaseCount = releaseCount,
            lastError = lastError,
        )
    }
}
