package com.joybridge

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.view.KeyEvent
import android.view.MotionEvent
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.getValue
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.joybridge.service.MappingService
import com.joybridge.service.NativeInputProbe
import com.joybridge.ui.navigation.JoyBridgeRoot
import com.joybridge.ui.theme.JoyBridgeTheme
import kotlinx.coroutines.flow.MutableStateFlow

class MainActivity : ComponentActivity() {
    companion object {
        const val EXTRA_OPEN_ROUTE = "open_route"
    }

    private val pendingRoute = MutableStateFlow<String?>(null)
    private val permissionLauncher = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions(),
    ) { /* 结果由系统记录；未授予时服务会按可用类型回退，不影响正常使用 */ }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        pendingRoute.value = intent?.getStringExtra(EXTRA_OPEN_ROUTE)
        requestRuntimePermissions()
        val container = (application as JoyBridgeApp).container
        setContent {
            JoyBridgeTheme {
                val route by pendingRoute.collectAsStateWithLifecycle()
                JoyBridgeRoot(
                    container = container,
                    pendingRoute = route,
                    onRouteConsumed = { pendingRoute.value = null },
                )
            }
        }
    }

    /** 按 Android 版本申请通知权限（13+）与蓝牙连接权限（12+，connectedDevice 前台服务前置条件）。 */
    private fun requestRuntimePermissions() {
        val needed = mutableListOf<String>()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            needed += Manifest.permission.POST_NOTIFICATIONS
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.BLUETOOTH_CONNECT) != PackageManager.PERMISSION_GRANTED
        ) {
            needed += Manifest.permission.BLUETOOTH_CONNECT
        }
        if (needed.isNotEmpty()) {
            permissionLauncher.launch(needed.toTypedArray())
        }
    }

    override fun onStart() {
        super.onStart()
        MappingService.notifyUiVisibility(this, true)
    }

    override fun onStop() {
        MappingService.notifyUiVisibility(this, false)
        super.onStop()
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        intent.getStringExtra(EXTRA_OPEN_ROUTE)?.let { pendingRoute.value = it }
    }

    // 系统级输入隔离探针：记录到达 Android 应用层的原生手柄事件
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        NativeInputProbe.onKeyEvent(event)
        return super.dispatchKeyEvent(event)
    }

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        NativeInputProbe.onMotionEvent(event)
        return super.dispatchGenericMotionEvent(event)
    }
}
