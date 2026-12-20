package com.joybridge.ui.navigation

import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.BugReport
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.Gamepad
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.Mouse
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.SportsEsports
import androidx.compose.material.icons.filled.Tune
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationRail
import androidx.compose.material3.NavigationRailItem
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.navigation.NavHostController
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.currentBackStackEntryAsState
import androidx.navigation.compose.rememberNavController
import com.joybridge.di.AppContainer
import com.joybridge.ui.controller.ControllerTestScreen
import com.joybridge.ui.dashboard.DashboardScreen
import com.joybridge.ui.devices.DevicesScreen
import com.joybridge.ui.diagnostics.DiagnosticsScreen
import com.joybridge.ui.mapping.MappingEditorScreen
import com.joybridge.ui.mouse.MouseSettingsScreen
import com.joybridge.ui.profiles.ProfilesScreen
import com.joybridge.ui.settings.SettingsScreen

private data class NavItem(val route: String, val label: String, val icon: ImageVector)

private val navItems = listOf(
    NavItem("dashboard", "首页", Icons.Default.Home),
    NavItem("devices", "设备", Icons.Default.Gamepad),
    NavItem("controller", "测试", Icons.Default.SportsEsports),
    NavItem("mapping", "映射", Icons.Default.Tune),
    NavItem("profiles", "配置", Icons.Default.Folder),
)

private fun titleFor(route: String): String = when (route) {
    "dashboard" -> "JoyBridge"
    "devices" -> "手柄设备"
    "controller" -> "手柄测试"
    "mapping" -> "映射编辑"
    "profiles" -> "配置管理"
    "mouse" -> "鼠标设置"
    "diagnostics" -> "诊断"
    "settings" -> "后台运行与待机"
    else -> "JoyBridge"
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun JoyBridgeRoot(
    container: AppContainer,
    pendingRoute: String?,
    onRouteConsumed: () -> Unit,
) {
    val navController = rememberNavController()
    val backStackEntry by navController.currentBackStackEntryAsState()
    val currentRoute = backStackEntry?.destination?.route ?: "dashboard"

    LaunchedEffect(pendingRoute) {
        if (!pendingRoute.isNullOrBlank()) {
            navController.navigate(pendingRoute) { launchSingleTop = true }
            onRouteConsumed()
        }
    }

    BoxWithConstraints(modifier = Modifier.fillMaxSize()) {
        val wide = maxWidth >= 600.dp
        Scaffold(
            topBar = {
                TopAppBar(
                    title = { Text(titleFor(currentRoute)) },
                    colors = TopAppBarDefaults.topAppBarColors(
                        containerColor = MaterialTheme.colorScheme.background,
                    ),
                    actions = {
                        IconButton(onClick = { navController.navigate("mouse") { launchSingleTop = true } }) {
                            Icon(Icons.Default.Mouse, contentDescription = "鼠标设置")
                        }
                        IconButton(onClick = { navController.navigate("settings") { launchSingleTop = true } }) {
                            Icon(Icons.Default.Settings, contentDescription = "后台运行与待机")
                        }
                        IconButton(onClick = { navController.navigate("diagnostics") { launchSingleTop = true } }) {
                            Icon(Icons.Default.BugReport, contentDescription = "诊断")
                        }
                    },
                )
            },
            bottomBar = {
                if (!wide) {
                    NavigationBar {
                        navItems.forEach { item ->
                            NavigationBarItem(
                                selected = currentRoute == item.route,
                                onClick = {
                                    navController.navigate(item.route) {
                                        popUpTo("dashboard")
                                        launchSingleTop = true
                                    }
                                },
                                icon = { Icon(item.icon, contentDescription = item.label) },
                                label = { Text(item.label) },
                            )
                        }
                    }
                }
            },
        ) { padding ->
            Row(modifier = Modifier.fillMaxSize().padding(padding)) {
                if (wide) {
                    NavigationRail {
                        navItems.forEach { item ->
                            NavigationRailItem(
                                selected = currentRoute == item.route,
                                onClick = {
                                    navController.navigate(item.route) {
                                        popUpTo("dashboard")
                                        launchSingleTop = true
                                    }
                                },
                                icon = { Icon(item.icon, contentDescription = item.label) },
                                label = { Text(item.label) },
                            )
                        }
                    }
                }
                AppNavHost(navController = navController, container = container, modifier = Modifier.weight(1f))
            }
        }
    }
}

@Composable
private fun AppNavHost(
    navController: NavHostController,
    container: AppContainer,
    modifier: Modifier = Modifier,
) {
    val navigate: (String) -> Unit = { route ->
        navController.navigate(route) { launchSingleTop = true }
    }
    NavHost(navController = navController, startDestination = "dashboard", modifier = modifier) {
        composable("dashboard") { DashboardScreen(container = container, onNavigate = navigate) }
        composable("devices") { DevicesScreen(container = container) }
        composable("controller") { ControllerTestScreen(container = container) }
        composable("mapping") { MappingEditorScreen(container = container) }
        composable("profiles") { ProfilesScreen(container = container, onNavigate = navigate) }
        composable("mouse") { MouseSettingsScreen(container = container) }
        composable("settings") { SettingsScreen(container = container, onNavigate = navigate) }
        composable("diagnostics") { DiagnosticsScreen(container = container, onNavigate = navigate) }
    }
}
