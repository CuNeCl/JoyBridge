package com.joybridge.ui.mouse

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Slider
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.MappingCatalog
import com.joybridge.domain.model.ProfileSettingsDto
import com.joybridge.ui.components.EmptyHint
import com.joybridge.ui.components.SectionCard
import java.util.Locale
import kotlin.math.pow
import kotlin.math.sqrt

@Composable
fun MouseSettingsScreen(
    container: AppContainer,
    viewModel: MouseSettingsViewModel = viewModel { MouseSettingsViewModel(container) },
) {
    val state by viewModel.uiState.collectAsStateWithLifecycle()
    val profile = state.profile
    val settings = profile?.settings
    var showProfileMenu by remember { mutableStateOf(false) }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(PaddingValues(horizontal = 16.dp, vertical = 10.dp)),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Text("鼠标设置", style = MaterialTheme.typography.titleLarge)

        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth()) {
            OutlinedButton(onClick = { showProfileMenu = true }, modifier = Modifier.weight(1f)) {
                Text("当前配置：${profile?.name ?: "加载中…"}")
            }
            DropdownMenu(expanded = showProfileMenu, onDismissRequest = { showProfileMenu = false }) {
                state.profiles.forEach { summary ->
                    DropdownMenuItem(
                        text = { Text(summary.name + if (summary.isDefault) "（默认）" else "") },
                        onClick = {
                            showProfileMenu = false
                            viewModel.selectProfile(summary.profileId)
                        },
                    )
                }
            }
        }

        if (!state.message.isNullOrBlank()) {
            Text(
                state.message.orEmpty(),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.primary,
            )
        }

        if (settings != null) {
            SectionCard(title = "响应曲线预览", subtitle = "死区 → 响应曲线 → 加速度 → 鼠标速度") {
                ResponseCurvePreview(
                    settings = settings,
                    liveRadius = state.inputState?.let { input ->
                        val x = input.axes["LEFT_STICK_X"] ?: 0f
                        val y = input.axes["LEFT_STICK_Y"] ?: 0f
                        sqrt(x * x + y * y)
                    } ?: 0f,
                )
                Spacer(Modifier.height(6.dp))
                Text(
                    String.format(
                        Locale.US,
                        "死区 %.2f · 曲线 γ=%.2f · 加速度 %.2f · 灵敏度 ×%.2f · 基础速度 %.0f px/s",
                        settings.deadzone, settings.curveGamma, settings.acceleration, settings.sensitivity, settings.mouseSpeed,
                    ),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }

            SectionCard(title = "摇杆与鼠标参数", subtitle = "修改后点击底部「应用并保存」生效") {
                SettingSlider("死区（0–0.60）", settings.deadzone, 0f, 0.6f, { viewModel.updateSettings { s -> s.copy(deadzone = it) } }, { viewModel.liveApplyDeadzone(it) }, String.format(Locale.US, "%.2f", settings.deadzone))
                SettingSlider("灵敏度（0.1–5.0）", settings.sensitivity, 0.1f, 5f, { viewModel.updateSettings { s -> s.copy(sensitivity = it) } }, { viewModel.liveApplySensitivity(it) }, String.format(Locale.US, "×%.2f", settings.sensitivity))
                SettingSlider("加速度（0.2–4.0）", settings.acceleration, 0.2f, 4f, { viewModel.updateSettings { s -> s.copy(acceleration = it) } }, {}, String.format(Locale.US, "%.2f", settings.acceleration))
                SettingSlider("响应曲线 γ（0.2–4.0）", settings.curveGamma, 0.2f, 4f, { viewModel.updateSettings { s -> s.copy(curveGamma = it) } }, {}, String.format(Locale.US, "%.2f", settings.curveGamma))
                SettingSlider("基础速度（200–4000 px/s）", settings.mouseSpeed, 200f, 4000f, { viewModel.updateSettings { s -> s.copy(mouseSpeed = it) } }, {}, String.format(Locale.US, "%.0f", settings.mouseSpeed))
                SettingSlider("滚轮速度（1–30 格/s）", settings.scrollSpeed, 1f, 30f, { viewModel.updateSettings { s -> s.copy(scrollSpeed = it) } }, {}, String.format(Locale.US, "%.1f", settings.scrollSpeed))
                SettingSlider("输出频率（30–240 Hz）", settings.outputRate.toFloat(), 30f, 240f, { viewModel.updateSettings { s -> s.copy(outputRate = it.toInt()) } }, {}, "${settings.outputRate} Hz")
                SettingSlider("WASD 进入阈值", settings.wasdEnterThreshold, 0.3f, 0.9f, { viewModel.updateSettings { s -> s.copy(wasdEnterThreshold = it) } }, {}, String.format(Locale.US, "%.2f", settings.wasdEnterThreshold))
                SettingSlider("WASD 退出阈值", settings.wasdExitThreshold, 0.05f, 0.6f, {
                    viewModel.updateSettings { s ->
                        val exit = it.coerceAtMost(s.wasdEnterThreshold - 0.05f).coerceAtLeast(0.0f)
                        s.copy(wasdExitThreshold = exit)
                    }
                }, {}, String.format(Locale.US, "%.2f", settings.wasdExitThreshold))
                SwitchRow("方形死区（默认径向圆形死区）", settings.squareDeadzone) { checked ->
                    viewModel.updateSettings { s -> s.copy(squareDeadzone = checked) }
                }
                SwitchRow("组合扳机轴模式（单轴同时表示 LT/RT）", settings.triggerMode == "combined") { checked ->
                    viewModel.updateSettings { s -> s.copy(triggerMode = if (checked) "combined" else "auto") }
                }
            }

            SectionCard(title = "鼠标移动规则", subtitle = "调整当前配置中摇杆→鼠标移动的灵敏度与方向") {
                val mouseRules = profile.mappings.filter { it.action.type == "mouse_move" }
                if (mouseRules.isEmpty()) {
                    EmptyHint("当前配置没有鼠标移动规则，可在「映射编辑」中添加")
                } else {
                    mouseRules.forEach { rule ->
                        val sensitivity = rule.action.sensitivity ?: 1.0f
                        Text(
                            MappingCatalog.describeSource(rule.source, rule.require),
                            style = MaterialTheme.typography.titleSmall,
                        )
                        SettingSlider(
                            "规则灵敏度",
                            sensitivity, 0.2f, 5f,
                            { value ->
                                viewModel.updateMouseMoveRule(rule.id) { action ->
                                    action.copy(sensitivity = value)
                                }
                            },
                            {},
                            String.format(Locale.US, "×%.2f", sensitivity),
                        )
                        SwitchRow("反转 X 轴", rule.action.invertX == true) { checked ->
                            viewModel.updateMouseMoveRule(rule.id) { action -> action.copy(invertX = checked) }
                        }
                        SwitchRow("反转 Y 轴", rule.action.invertY == true) { checked ->
                            viewModel.updateMouseMoveRule(rule.id) { action -> action.copy(invertY = checked) }
                        }
                        Spacer(Modifier.height(6.dp))
                    }
                }
            }

            SectionCard(title = "摇杆校准", subtitle = "需要先开始映射或手柄测试（观察模式）") {
                Text(
                    state.calibrationText ?: "开始校准后保持摇杆静止约 2 秒，再点击「完成校准」，将记录各轴中心偏移。",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Spacer(Modifier.height(8.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(onClick = { viewModel.toggleCalibration() }) {
                        Text(if (state.calibrating) "完成校准" else "开始校准")
                    }
                    OutlinedButton(onClick = { viewModel.applyProfile() }, modifier = Modifier.weight(1f)) {
                        Text("应用并保存")
                    }
                }
            }
        } else {
            EmptyHint("正在加载配置…")
        }
        Spacer(Modifier.height(8.dp))
    }
}

@Composable
private fun SettingSlider(
    label: String,
    value: Float,
    min: Float,
    max: Float,
    onChange: (Float) -> Unit,
    onFinished: (Float) -> Unit,
    valueText: String,
) {
    var localValue by remember(value) { mutableStateOf(value.coerceIn(min, max)) }
    Column(modifier = Modifier.fillMaxWidth().padding(vertical = 2.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(label, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
            Text(valueText, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.primary)
        }
        Slider(
            value = localValue,
            onValueChange = {
                localValue = it
                onChange(it)
            },
            onValueChangeFinished = { onFinished(localValue) },
            valueRange = min..max,
        )
    }
}

@Composable
private fun SwitchRow(label: String, checked: Boolean, onChange: (Boolean) -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(label, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
        Switch(checked = checked, onCheckedChange = onChange)
    }
}

@Composable
private fun ResponseCurvePreview(settings: ProfileSettingsDto, liveRadius: Float) {
    val primary = MaterialTheme.colorScheme.primary
    val outline = MaterialTheme.colorScheme.outline
    val tertiary = MaterialTheme.colorScheme.tertiary
    Canvas(
        modifier = Modifier
            .fillMaxWidth()
            .height(180.dp),
    ) {
        val w = size.width
        val h = size.height
        val pad = 12f
        val plotW = w - pad * 2
        val plotH = h - pad * 2
        // 坐标轴
        drawLine(outline.copy(alpha = 0.6f), Offset(pad, pad), Offset(pad, pad + plotH), strokeWidth = 2f)
        drawLine(outline.copy(alpha = 0.6f), Offset(pad, pad + plotH), Offset(pad + plotW, pad + plotH), strokeWidth = 2f)
        // 死区分界
        val deadzoneX = pad + plotW * settings.deadzone.coerceIn(0f, 0.9f)
        drawLine(tertiary.copy(alpha = 0.5f), Offset(deadzoneX, pad), Offset(deadzoneX, pad + plotH), strokeWidth = 1.5f)
        // 响应曲线
        val path = Path()
        val steps = 80
        for (i in 0..steps) {
            val r = i.toFloat() / steps
            val processed = if (r <= settings.deadzone) 0f else ((r - settings.deadzone) / (1f - settings.deadzone)).coerceIn(0f, 1f).pow(settings.curveGamma)
            val speed = processed.pow(settings.acceleration.coerceIn(0.1f, 5f))
            val x = pad + plotW * r
            val y = pad + plotH * (1f - speed.coerceIn(0f, 1f))
            if (i == 0) path.moveTo(x, y) else path.lineTo(x, y)
        }
        drawPath(path, primary, style = Stroke(width = 3f))
        // 当前左摇杆位置
        if (liveRadius > 0.001f) {
            val r = liveRadius.coerceIn(0f, 1f)
            val processed = if (r <= settings.deadzone) 0f else ((r - settings.deadzone) / (1f - settings.deadzone)).coerceIn(0f, 1f).pow(settings.curveGamma)
            val speed = processed.pow(settings.acceleration.coerceIn(0.1f, 5f))
            val x = pad + plotW * r
            val y = pad + plotH * (1f - speed.coerceIn(0f, 1f))
            drawCircle(Color(0xFF16A34A), radius = 7f, center = Offset(x, y))
        }
    }
}
