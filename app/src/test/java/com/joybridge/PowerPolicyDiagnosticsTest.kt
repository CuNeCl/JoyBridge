package com.joybridge

import com.joybridge.power.BackgroundPolicyManager
import com.joybridge.power.PowerPolicyEvaluator
import com.joybridge.power.PowerStateSource
import com.joybridge.power.buildPowerDiagnostics
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PowerPolicyDiagnosticsTest {
    private class FakePowerSource : PowerStateSource {
        var interactive = true
        var powerSave = false
        var deviceIdle = false
        var lightIdle = false
        var batteryIgnored = true
        var lpsSupported = false
        var lpsEnabled = false
        var lpsExemptSupported = false
        var lpsExempt = false
        var keyguardLocked = false
        var manufacturer = "Google"
        var brand = "google"
        var model = "Pixel"
        var sdk = 31

        override fun isInteractive(): Boolean = interactive
        override fun isPowerSaveMode(): Boolean = powerSave
        override fun isDeviceIdleMode(): Boolean = deviceIdle
        override fun isDeviceLightIdleMode(): Boolean = lightIdle
        override fun isIgnoringBatteryOptimizations(): Boolean = batteryIgnored
        override fun isLowPowerStandbySupported(): Boolean = lpsSupported
        override fun isLowPowerStandbyEnabled(): Boolean = lpsEnabled
        override fun isLowPowerStandbyExemptSupported(): Boolean = lpsExemptSupported
        override fun isExemptFromLowPowerStandby(): Boolean = lpsExempt
        override fun isKeyguardLocked(): Boolean = keyguardLocked
        override fun manufacturer(): String = manufacturer
        override fun brand(): String = brand
        override fun model(): String = model
        override fun sdkInt(): Int = sdk
    }

    @Test
    fun healthyAwakeStateHasNoRestrictions() {
        val source = FakePowerSource()
        val snapshot = buildPowerDiagnostics(source, 1000L)
        assertTrue(snapshot.interactive)
        assertTrue(snapshot.batteryOptimizationIgnored)
        assertTrue(snapshot.restrictionCodes.isEmpty())
        assertTrue(snapshot.warnings.isEmpty())
        assertFalse(snapshot.wakeLockMayBeIgnored)
        assertEquals(1000L, snapshot.updatedAtElapsedMs)
        assertEquals("Google", snapshot.manufacturer)
        assertEquals("Pixel", snapshot.model)
    }

    @Test
    fun lowPowerStandbyRestrictionIsReportedWhenNotExempt() {
        val source = FakePowerSource().apply {
            sdk = 33
            lpsSupported = true
            lpsEnabled = true
            lpsExemptSupported = false
            lpsExempt = false
            interactive = false
        }
        val snapshot = buildPowerDiagnostics(source, 2000L)
        assertTrue(snapshot.lowPowerStandbySupported)
        assertTrue(snapshot.lowPowerStandbyEnabled)
        assertTrue(snapshot.wakeLockMayBeIgnored)
        assertTrue(snapshot.restrictionCodes.contains(PowerPolicyEvaluator.CODE_LOW_POWER_STANDBY_RESTRICTED))
        assertTrue(snapshot.warnings.any { it.contains("低功耗待机") && it.contains("WakeLock") })
    }

    @Test
    fun lowPowerStandbyExemptHasNoRestriction() {
        val source = FakePowerSource().apply {
            sdk = 34
            lpsSupported = true
            lpsEnabled = true
            lpsExemptSupported = true
            lpsExempt = true
            interactive = false
        }
        val snapshot = buildPowerDiagnostics(source, 3000L)
        assertTrue(snapshot.lowPowerStandbyEnabled)
        assertTrue(snapshot.exemptFromLowPowerStandby)
        assertFalse(snapshot.wakeLockMayBeIgnored)
        assertFalse(snapshot.restrictionCodes.contains(PowerPolicyEvaluator.CODE_LOW_POWER_STANDBY_RESTRICTED))
    }

    @Test
    fun unsupportedLowPowerStandbyIsIgnored() {
        val source = FakePowerSource().apply {
            sdk = 31
            lpsSupported = false
            lpsEnabled = true
        }
        val snapshot = buildPowerDiagnostics(source, 4000L)
        assertFalse(snapshot.lowPowerStandbySupported)
        assertFalse(snapshot.lowPowerStandbyEnabled)
        assertFalse(snapshot.wakeLockMayBeIgnored)
        assertFalse(snapshot.restrictionCodes.contains(PowerPolicyEvaluator.CODE_LOW_POWER_STANDBY_RESTRICTED))
    }

    @Test
    fun dozeLightIdlePowerSaveAndBatteryWhitelistProduceCodes() {
        val source = FakePowerSource().apply {
            interactive = false
            deviceIdle = true
            lightIdle = true
            powerSave = true
            batteryIgnored = false
        }
        val snapshot = buildPowerDiagnostics(source, 5000L)
        assertTrue(snapshot.deviceIdleMode)
        assertTrue(snapshot.lightIdleMode)
        assertTrue(snapshot.powerSaveMode)
        assertTrue(snapshot.restrictionCodes.contains(PowerPolicyEvaluator.CODE_DEVICE_IDLE_RESTRICTED))
        assertTrue(snapshot.restrictionCodes.contains(PowerPolicyEvaluator.CODE_LIGHT_IDLE))
        assertTrue(snapshot.restrictionCodes.contains(PowerPolicyEvaluator.CODE_POWER_SAVE_MODE))
        assertTrue(snapshot.restrictionCodes.contains(PowerPolicyEvaluator.CODE_BATTERY_OPTIMIZATION_NOT_IGNORED))
        assertTrue(snapshot.warnings.any { it.contains("白名单") && it.contains("不代表") })
    }

    @Test
    fun oemDetectionCoversMajorVendors() {
        assertEquals("xiaomi", BackgroundPolicyManager.detectOemKey("Xiaomi", "Redmi"))
        assertEquals("xiaomi", BackgroundPolicyManager.detectOemKey("Xiaomi", "POCO"))
        assertEquals("huawei", BackgroundPolicyManager.detectOemKey("HUAWEI", "HUAWEI"))
        assertEquals("honor", BackgroundPolicyManager.detectOemKey("HONOR", "HONOR"))
        assertEquals("oppo", BackgroundPolicyManager.detectOemKey("OPPO", "OPPO"))
        assertEquals("oppo", BackgroundPolicyManager.detectOemKey("realme", "realme"))
        assertEquals("oneplus", BackgroundPolicyManager.detectOemKey("OnePlus", "OnePlus"))
        assertEquals("vivo", BackgroundPolicyManager.detectOemKey("vivo", "iQOO"))
        assertEquals("samsung", BackgroundPolicyManager.detectOemKey("samsung", "samsung"))
        assertEquals("meizu", BackgroundPolicyManager.detectOemKey("Meizu", "Meizu"))
        assertEquals("other", BackgroundPolicyManager.detectOemKey("Unknown", "Generic"))
        assertEquals("other", BackgroundPolicyManager.detectOemKey(null, null))
    }

    @Test
    fun oemGuidanceContainsActionableStepsAndCaveat() {
        val vendors = listOf(
            Triple("Xiaomi", "Redmi", "xiaomi"),
            Triple("HUAWEI", "HUAWEI", "huawei"),
            Triple("HONOR", "HONOR", "honor"),
            Triple("OPPO", "OPPO", "oppo"),
            Triple("vivo", "vivo", "vivo"),
            Triple("samsung", "samsung", "samsung"),
            Triple("SomeBrand", "SomeBrand", "other"),
        )
        for ((manufacturer, brand, expectedKey) in vendors) {
            val guidance = BackgroundPolicyManager.guidanceFor(manufacturer, brand, "Model-X", 34)
            assertEquals(expectedKey, guidance.oemKey)
            assertTrue(guidance.steps.isNotEmpty())
            assertTrue(guidance.steps.any { it.contains("后台") || it.contains("自启动") || it.contains("电池") })
            assertTrue(guidance.notes.contains("可能不同"))
        }
    }
}
