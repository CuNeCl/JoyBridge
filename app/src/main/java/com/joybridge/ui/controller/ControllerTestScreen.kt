package com.joybridge.ui.controller

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Stop
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.domain.model.InputStateDto
import com.joybridge.domain.model.RawEventDto
import com.joybridge.service.MappingService
import com.joybridge.ui.components.EmptyHint
import com.joybridge.ui.components.GamepadVisual
import com.joybridge.ui.components.GamepadVisualState
import com.joybridge.ui.components.SectionCard
import com.joybridge.ui.components.StatusPill
import com.joybridge.ui.theme.MonoStyle
import java.util.Locale

@Composable
fun ControllerTestScreen(
    container: AppContainer,
    viewModel: ControllerTestViewModel = viewModel { ControllerTestViewModel(container) },
) {
    val state by viewModel.uiState.collectAsStateWithLifecycle()
    val context = LocalContext.current
    val status = state.status
    val testing = status?.mappingActive == true

    LaunchedEffect(Unit) { viewModel.onScreenVisible() }
    DisposableEffect(Unit) {
        onDispose { viewModel.onLeaveScreen() }
    }

    val input = state.inputState
    val visualState = GamepadVisualState(
        pressedButtons = input?.buttons?.filterValues { it }?.keys ?: emptySet(),
        leftStick = Offset(input?.axes?.get("LEFT_STICK_X") ?: 0f, input?.axes?.get("LEFT_STICK_Y") ?: 0f),
        rightStick = Offset(input?.axes?.get("RIGHT_STICK_X") ?: 0f, input?.axes?.get("RIGHT_STICK_Y") ?: 0f),
        leftTrigger = input?.leftTrigger ?: 0f,
        rightTrigger = input?.rightTrigger ?: 0f,
    )

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(PaddingValues(horizontal = 16.dp, vertical = 10.dp)),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.weight(1f)) {
                Text("手柄测试", style = MaterialTheme.typography.titleLarge)
                Text(
                    when {
                        !state.connected -> "后台服务未连接"
                        status?.observeOnly == true && testing -> "观察模式运行中（不独占设备，不产生系统输入）"
                        testing -> "映射运行中"
                        else -> "实时显示实体手柄输入"
                    },
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
            if (status?.observeOnly == true && testing) {
                OutlinedButton(onClick = { MappingService.stopMapping(context) }) {
                    Icon(Icons.Default.Stop, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(4.dp))
                    Text("停止测试")
                }
            } else if (!testing) {
                Button(onClick = { MappingService.startTest(context) }) {
                    Icon(Icons.Default.PlayArrow, contentDescription = null, modifier = Modifier.size(20.dp))
                    Spacer(Modifier.width(4.dp))
                    Text("开始测试")
                }
            }
        }

        if (!state.connected) {
            SectionCard(title = "需要启动后台服务") {
                Text(
                    "点击「开始测试」后，JoyBridge 会自动部署并启动 Root Native Daemon，以观察模式读取手柄输入。\n" +
                        "观察模式不会独占设备，也不会向系统发送任何虚拟按键。",
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
        if (!state.lastError.isNullOrBlank()) {
            Text(state.lastError.orEmpty(), color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall)
        }

        SectionCard(
            title = "实时输入",
            subtitle = if (testing) "数据来自 Native Daemon 实时推送" else "等待开始测试",
            trailing = {
                if (testing) StatusPill("LIVE", MaterialTheme.colorScheme.primary)
            },
        ) {
            GamepadVisual(state = visualState)
            Spacer(Modifier.height(8.dp))
            val buttons = input?.buttons ?: emptyMap()
            val pressed = buttons.filterValues { it }.keys
            Text(
                if (pressed.isEmpty()) "当前按下：无" else "当前按下：${pressed.joinToString("  ")}",
                style = MaterialTheme.typography.bodyMedium,
                fontWeight = FontWeight.Medium,
            )
        }

        SectionCard(title = "轴与扳机数值") {
            val axes = input?.axes ?: emptyMap()
            AxisReadout("左摇杆 X", axes["LEFT_STICK_X"] ?: 0f, signed = true)
            AxisReadout("左摇杆 Y", axes["LEFT_STICK_Y"] ?: 0f, signed = true)
            AxisReadout("右摇杆 X", axes["RIGHT_STICK_X"] ?: 0f, signed = true)
            AxisReadout("右摇杆 Y", axes["RIGHT_STICK_Y"] ?: 0f, signed = true)
            AxisReadout("LT 扳机", input?.leftTrigger ?: 0f, signed = false)
            AxisReadout("RT 扳机", input?.rightTrigger ?: 0f, signed = false)
            Spacer(Modifier.height(4.dp))
            Text(
                "十字键 hat: X=${input?.hatX ?: 0}  Y=${input?.hatY ?: 0}",
                style = MonoStyle,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }

        SectionCard(
            title = "原始事件日志",
            subtitle = "evdev 原始事件（最近 30 条）",
        ) {
            if (state.rawEvents.isEmpty()) {
                EmptyHint(if (testing) "等待手柄事件…" else "开始测试后显示原始事件")
            } else {
                state.rawEvents.takeLast(30).reversed().forEach { event ->
                    RawEventLine(event)
                }
            }
        }
        Spacer(Modifier.height(8.dp))
    }
}

@Composable
private fun AxisReadout(label: String, value: Float, signed: Boolean) {
    val formatted = if (signed) String.format(Locale.US, "%+.3f", value) else String.format(Locale.US, "%.3f", value)
    Row(
        modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(label, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.width(76.dp))
        LinearProgressIndicator(
            progress = { value.coerceIn(0f, 1f) },
            modifier = Modifier.weight(1f).height(8.dp),
        )
        Spacer(Modifier.width(10.dp))
        Text(formatted, style = MonoStyle, modifier = Modifier.width(62.dp))
    }
}

@Composable
private fun RawEventLine(event: RawEventDto) {
    Text(
        text = String.format(
            Locale.US,
            "%9.3fs  %-4s %-18s %d",
            event.timestampNs / 1_000_000_000.0,
            event.typeName,
            event.codeName,
            event.value,
        ),
        style = MonoStyle,
        color = when (event.typeName) {
            "KEY" -> MaterialTheme.colorScheme.onSurface
            "ABS" -> MaterialTheme.colorScheme.primary
            else -> MaterialTheme.colorScheme.error
        },
    )
}
