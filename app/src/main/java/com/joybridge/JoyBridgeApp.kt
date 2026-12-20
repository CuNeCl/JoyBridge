package com.joybridge

import android.app.Application
import com.joybridge.di.AppContainer
import com.joybridge.service.NotificationController

class JoyBridgeApp : Application() {
    lateinit var container: AppContainer
        private set

    override fun onCreate() {
        super.onCreate()
        container = AppContainer(this)
        NotificationController(this).ensureChannel()
    }
}
