package com.joybridge.power

import android.app.KeyguardManager
import android.content.Context
import android.os.Build
import android.os.PowerManager
import android.os.SystemClock
import com.joybridge.diagnostics.PowerDiagnostics

/**
 * 电源状态数据源抽象：Android 实现读取 PowerManager，单元测试可注入假数据源验证策略判定。
 */
interface PowerStateSource {
    fun isInteractive(): Boolean
    fun isPowerSaveMode(): Boolean
    fun isDeviceIdleMode(): Boolean
    fun isDeviceLightIdleMode(): Boolean
    fun isIgnoringBatteryOptimizations(): Boolean
    fun isLowPowerStandbySupported(): Boolean
    fun isLowPowerStandbyEnabled(): Boolean
    fun isLowPowerStandbyExemptSupported(): Boolean
    fun isExemptFromLowPowerStandby(): Boolean
    fun isKeyguardLocked(): Boolean
    fun manufacturer(): String
    fun brand(): String
    fun model(): String
    fun sdkInt(): Int
}

object PowerPolicyEvaluator {
    const val CODE_LOW_POWER_STANDBY_RESTRICTED = "LOW_POWER_STANDBY_RESTRICTED"
    const val CODE_DEVICE_IDLE_RESTRICTED = "DEVICE_IDLE_RESTRICTED"
    const val CODE_POWER_SAVE_MODE = "POWER_SAVE_MODE"
    const val CODE_BATTERY_OPTIMIZATION_NOT_IGNORED = "BATTERY_OPTIMIZATION_NOT_IGNORED"
    const val CODE_LIGHT_IDLE = "LIGHT_IDLE"

    fun evaluate(
        interactive: Boolean,
        powerSaveMode: Boolean,
        deviceIdleMode: Boolean,
        lightIdleMode: Boolean,
        lowPowerStandbySupported: Boolean,
        lowPowerStandbyEnabled: Boolean,
        lowPowerStandbyExemptSupported: Boolean,
        exemptFromLowPowerStandby: Boolean,
        batteryOptimizationIgnored: Boolean,
    ): Pair<List<String>, List<String>> {
        val warnings = mutableListOf<String>()
        val codes = mutableListOf<String>()
        if (lowPowerStandbyEnabled && !exemptFromLowPowerStandby) {
            codes += CODE_LOW_POWER_STANDBY_RESTRICTED
            warnings += "Android 13+ 低功耗待机（Low Power Standby）已开启：系统可能忽略应用持有的 WakeLock，" +
                "屏幕关闭后无法保证映射持续运行。"
        }
        if (deviceIdleMode) {
            codes += CODE_DEVICE_IDLE_RESTRICTED
            warnings += "系统处于 Doze 深度空闲（Device Idle）：部分后台能力可能受限，心跳可能延迟。"
        }
        if (lightIdleMode) {
            codes += CODE_LIGHT_IDLE
            warnings += "系统处于轻量空闲（Light Doze）。"
        }
        if (powerSaveMode) {
            codes += CODE_POWER_SAVE_MODE
            warnings += "系统处于省电模式（Battery Saver）：后台限制可能加强。"
        }
        if (!batteryOptimizationIgnored) {
            codes += CODE_BATTERY_OPTIMIZATION_NOT_IGNORED
            warnings += "JoyBridge 尚未加入电池优化白名单：系统可能限制后台运行；即使加入白名单也不代表一定不会被系统终止。"
        }
        return warnings to codes
    }
}

fun buildPowerDiagnostics(source: PowerStateSource, nowMs: Long): PowerDiagnostics {
    val interactive = source.isInteractive()
    val powerSave = source.isPowerSaveMode()
    val deviceIdle = source.isDeviceIdleMode()
    val lightIdle = source.isDeviceLightIdleMode()
    val batteryIgnored = source.isIgnoringBatteryOptimizations()
    val lpsSupported = source.isLowPowerStandbySupported()
    val lpsEnabled = if (lpsSupported) source.isLowPowerStandbyEnabled() else false
    val lpsExemptSupported = source.isLowPowerStandbyExemptSupported()
    val lpsExempt = if (lpsExemptSupported) source.isExemptFromLowPowerStandby() else false
    val (warnings, codes) = PowerPolicyEvaluator.evaluate(
        interactive = interactive,
        powerSaveMode = powerSave,
        deviceIdleMode = deviceIdle,
        lightIdleMode = lightIdle,
        lowPowerStandbySupported = lpsSupported,
        lowPowerStandbyEnabled = lpsEnabled,
        lowPowerStandbyExemptSupported = lpsExemptSupported,
        exemptFromLowPowerStandby = lpsExempt,
        batteryOptimizationIgnored = batteryIgnored,
    )
    return PowerDiagnostics(
        interactive = interactive,
        powerSaveMode = powerSave,
        deviceIdleMode = deviceIdle,
        lightIdleMode = lightIdle,
        lowPowerStandbySupported = lpsSupported,
        lowPowerStandbyEnabled = lpsEnabled,
        lowPowerStandbyExemptSupported = lpsExemptSupported,
        exemptFromLowPowerStandby = lpsExempt,
        batteryOptimizationIgnored = batteryIgnored,
        keyguardLocked = source.isKeyguardLocked(),
        manufacturer = source.manufacturer(),
        brand = source.brand(),
        model = source.model(),
        sdkInt = source.sdkInt(),
        warnings = warnings,
        restrictionCodes = codes,
        updatedAtElapsedMs = nowMs,
    )
}

class AndroidPowerStateMonitor(context: Context) : PowerStateSource {
    private val appContext = context.applicationContext
    private val powerManager = appContext.getSystemService(Context.POWER_SERVICE) as? PowerManager
    private val keyguardManager = appContext.getSystemService(Context.KEYGUARD_SERVICE) as? KeyguardManager

    @Volatile
    var lastSnapshot: PowerDiagnostics = PowerDiagnostics(updatedAtElapsedMs = SystemClock.elapsedRealtime())
        private set

    fun snapshot(nowMs: Long = SystemClock.elapsedRealtime()): PowerDiagnostics {
        val snapshot = buildPowerDiagnostics(this, nowMs)
        lastSnapshot = snapshot
        return snapshot
    }

    override fun isInteractive(): Boolean = runCatching { powerManager?.isInteractive ?: true }.getOrDefault(true)

    override fun isPowerSaveMode(): Boolean = runCatching { powerManager?.isPowerSaveMode ?: false }.getOrDefault(false)

    override fun isDeviceIdleMode(): Boolean = runCatching { powerManager?.isDeviceIdleMode ?: false }.getOrDefault(false)

    override fun isDeviceLightIdleMode(): Boolean {
        // Light Doze 状态没有稳定的公开 API：尝试反射调用系统方法，受限/不存在时安全回退 false
        val pm = powerManager ?: return false
        for (methodName in listOf("isLightDeviceIdleMode", "isDeviceLightIdleMode")) {
            val result = runCatching {
                val method = pm.javaClass.getMethod(methodName)
                method.invoke(pm) as? Boolean ?: false
            }.getOrDefault(false)
            if (result) return true
        }
        return false
    }

    override fun isIgnoringBatteryOptimizations(): Boolean = runCatching {
        powerManager?.isIgnoringBatteryOptimizations(appContext.packageName) ?: false
    }.getOrDefault(false)

    override fun isLowPowerStandbySupported(): Boolean = Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU

    override fun isLowPowerStandbyEnabled(): Boolean {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) return false
        return runCatching { powerManager?.isLowPowerStandbyEnabled ?: false }.getOrDefault(false)
    }

    override fun isLowPowerStandbyExemptSupported(): Boolean = Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE

    override fun isExemptFromLowPowerStandby(): Boolean {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE) return false
        return runCatching { powerManager?.isExemptFromLowPowerStandby ?: false }.getOrDefault(false)
    }

    override fun isKeyguardLocked(): Boolean = runCatching { keyguardManager?.isKeyguardLocked ?: false }.getOrDefault(false)

    override fun manufacturer(): String = Build.MANUFACTURER ?: ""

    override fun brand(): String = Build.BRAND ?: ""

    override fun model(): String = Build.MODEL ?: ""

    override fun sdkInt(): Int = Build.VERSION.SDK_INT
}
