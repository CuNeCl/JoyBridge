package com.joybridge.ui.components

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp

data class GamepadVisualState(
    val pressedButtons: Set<String> = emptySet(),
    val leftStick: Offset = Offset.Zero,
    val rightStick: Offset = Offset.Zero,
    val leftTrigger: Float = 0f,
    val rightTrigger: Float = 0f,
)

/**
 * 手柄可视化布局：用于手柄测试（实时状态）与映射编辑器（点击选择来源）。
 * 所有槽位与 native 标准输入名一致（A/B/X/Y/LB/RB/LT/RT/SELECT/START/MODE/L3/R3/DPAD 方向键/LEFT_STICK/RIGHT_STICK）。
 */
@Composable
fun GamepadVisual(
    state: GamepadVisualState,
    modifier: Modifier = Modifier,
    onSlotClick: ((String) -> Unit)? = null,
    selectedSlots: Set<String> = emptySet(),
) {
    val outline = MaterialTheme.colorScheme.outline
    BoxWithConstraints(
        modifier = modifier
            .fillMaxWidth()
            .aspectRatio(1.28f),
    ) {
        val w: Dp = maxWidth
        val h: Dp = maxHeight

        // 顶部扳机与肩键
        SlotBox(
            label = triggerLabel("LT", state.leftTrigger),
            active = state.leftTrigger > 0.25f,
            selected = "LT" in selectedSlots,
            onClick = onSlotClick?.let { { it("LT") } },
            modifier = Modifier.offset(w * 0.21f, h * 0.02f).size(w * 0.17f, h * 0.085f),
        )
        SlotBox(
            label = triggerLabel("RT", state.rightTrigger),
            active = state.rightTrigger > 0.25f,
            selected = "RT" in selectedSlots,
            onClick = onSlotClick?.let { { it("RT") } },
            modifier = Modifier.offset(w * 0.62f, h * 0.02f).size(w * 0.17f, h * 0.085f),
        )
        SlotBox(
            label = "LB",
            active = "LB" in state.pressedButtons,
            selected = "LB" in selectedSlots,
            onClick = onSlotClick?.let { { it("LB") } },
            modifier = Modifier.offset(w * 0.04f, h * 0.13f).size(w * 0.19f, h * 0.095f),
        )
        SlotBox(
            label = "RB",
            active = "RB" in state.pressedButtons,
            selected = "RB" in selectedSlots,
            onClick = onSlotClick?.let { { it("RB") } },
            modifier = Modifier.offset(w * 0.77f, h * 0.13f).size(w * 0.19f, h * 0.095f),
        )

        // 摇杆
        StickSlot(
            value = state.leftStick,
            active = state.leftStick.getDistance() > 0.2f,
            selected = "LEFT_STICK" in selectedSlots,
            onClick = onSlotClick?.let { { it("LEFT_STICK") } },
            modifier = Modifier.offset(w * 0.09f, h * 0.32f).size(w * 0.25f, h * 0.25f),
        )
        StickSlot(
            value = state.rightStick,
            active = state.rightStick.getDistance() > 0.2f,
            selected = "RIGHT_STICK" in selectedSlots,
            onClick = onSlotClick?.let { { it("RIGHT_STICK") } },
            modifier = Modifier.offset(w * 0.66f, h * 0.32f).size(w * 0.25f, h * 0.25f),
        )
        // 摇杆按下 L3 / R3
        SlotBox(
            label = "L3",
            active = "L3" in state.pressedButtons,
            selected = "L3" in selectedSlots,
            onClick = onSlotClick?.let { { it("L3") } },
            modifier = Modifier.offset(w * 0.14f, h * 0.585f).size(w * 0.15f, h * 0.075f),
        )
        SlotBox(
            label = "R3",
            active = "R3" in state.pressedButtons,
            selected = "R3" in selectedSlots,
            onClick = onSlotClick?.let { { it("R3") } },
            modifier = Modifier.offset(w * 0.71f, h * 0.585f).size(w * 0.15f, h * 0.075f),
        )

        // 中央功能键
        SlotBox(
            label = "MODE",
            active = "MODE" in state.pressedButtons,
            selected = "MODE" in selectedSlots,
            onClick = onSlotClick?.let { { it("MODE") } },
            modifier = Modifier.offset(w * 0.445f, h * 0.20f).size(w * 0.11f, h * 0.075f),
            compact = true,
        )
        SlotBox(
            label = "SELECT",
            active = "SELECT" in state.pressedButtons,
            selected = "SELECT" in selectedSlots,
            onClick = onSlotClick?.let { { it("SELECT") } },
            modifier = Modifier.offset(w * 0.36f, h * 0.42f).size(w * 0.135f, h * 0.075f),
            compact = true,
        )
        SlotBox(
            label = "START",
            active = "START" in state.pressedButtons,
            selected = "START" in selectedSlots,
            onClick = onSlotClick?.let { { it("START") } },
            modifier = Modifier.offset(w * 0.505f, h * 0.42f).size(w * 0.135f, h * 0.075f),
            compact = true,
        )

        // 十字键
        val dpadCx = w * 0.32f
        val dpadCy = h * 0.79f
        val dpadSize = w * 0.11f
        SlotBox(
            label = "▲",
            active = "DPAD_UP" in state.pressedButtons,
            selected = "DPAD_UP" in selectedSlots,
            onClick = onSlotClick?.let { { it("DPAD_UP") } },
            modifier = Modifier.offset(dpadCx - dpadSize / 2, dpadCy - dpadSize * 1.5f).size(dpadSize, dpadSize),
        )
        SlotBox(
            label = "▼",
            active = "DPAD_DOWN" in state.pressedButtons,
            selected = "DPAD_DOWN" in selectedSlots,
            onClick = onSlotClick?.let { { it("DPAD_DOWN") } },
            modifier = Modifier.offset(dpadCx - dpadSize / 2, dpadCy + dpadSize * 0.5f).size(dpadSize, dpadSize),
        )
        SlotBox(
            label = "◀",
            active = "DPAD_LEFT" in state.pressedButtons,
            selected = "DPAD_LEFT" in selectedSlots,
            onClick = onSlotClick?.let { { it("DPAD_LEFT") } },
            modifier = Modifier.offset(dpadCx - dpadSize * 1.5f, dpadCy - dpadSize / 2).size(dpadSize, dpadSize),
        )
        SlotBox(
            label = "▶",
            active = "DPAD_RIGHT" in state.pressedButtons,
            selected = "DPAD_RIGHT" in selectedSlots,
            onClick = onSlotClick?.let { { it("DPAD_RIGHT") } },
            modifier = Modifier.offset(dpadCx + dpadSize * 0.5f, dpadCy - dpadSize / 2).size(dpadSize, dpadSize),
        )

        // ABXY
        val abxyCx = w * 0.68f
        val abxyCy = h * 0.79f
        val abxySize = w * 0.11f
        SlotBox(
            label = "Y",
            active = "Y" in state.pressedButtons,
            selected = "Y" in selectedSlots,
            onClick = onSlotClick?.let { { it("Y") } },
            modifier = Modifier.offset(abxyCx - abxySize / 2, abxyCy - abxySize * 1.5f).size(abxySize, abxySize),
        )
        SlotBox(
            label = "A",
            active = "A" in state.pressedButtons,
            selected = "A" in selectedSlots,
            onClick = onSlotClick?.let { { it("A") } },
            modifier = Modifier.offset(abxyCx - abxySize / 2, abxyCy + abxySize * 0.5f).size(abxySize, abxySize),
        )
        SlotBox(
            label = "X",
            active = "X" in state.pressedButtons,
            selected = "X" in selectedSlots,
            onClick = onSlotClick?.let { { it("X") } },
            modifier = Modifier.offset(abxyCx - abxySize * 1.5f, abxyCy - abxySize / 2).size(abxySize, abxySize),
        )
        SlotBox(
            label = "B",
            active = "B" in state.pressedButtons,
            selected = "B" in selectedSlots,
            onClick = onSlotClick?.let { { it("B") } },
            modifier = Modifier.offset(abxyCx + abxySize * 0.5f, abxyCy - abxySize / 2).size(abxySize, abxySize),
        )
        // 装饰性十字/菱形底板
        Canvas(Modifier.fillMaxSize()) {
            val stroke = 1.5f
            val center = Offset(size.width * 0.68f, size.height * 0.79f)
            val r = size.width * 0.085f
            drawCircle(outline.copy(alpha = 0.25f), radius = r, center = center, style = Stroke(stroke))
            val dpadCenter = Offset(size.width * 0.32f, size.height * 0.79f)
            drawCircle(outline.copy(alpha = 0.25f), radius = r, center = dpadCenter, style = Stroke(stroke))
        }
    }
}

private fun triggerLabel(name: String, value: Float): String {
    val percent = (value.coerceIn(0f, 1f) * 100).toInt()
    return if (percent > 2) "$name $percent%" else name
}

@Composable
private fun SlotBox(
    label: String,
    active: Boolean,
    selected: Boolean,
    onClick: (() -> Unit)?,
    modifier: Modifier,
    compact: Boolean = false,
    textStyle: TextStyle? = null,
) {
    val background = when {
        active -> MaterialTheme.colorScheme.primary
        selected -> MaterialTheme.colorScheme.secondaryContainer
        else -> MaterialTheme.colorScheme.surfaceVariant
    }
    val foreground = when {
        active -> MaterialTheme.colorScheme.onPrimary
        selected -> MaterialTheme.colorScheme.onSecondaryContainer
        else -> MaterialTheme.colorScheme.onSurfaceVariant
    }
    val shape = RoundedCornerShape(10.dp)
    Box(
        modifier = modifier
            .clip(shape)
            .background(background)
            .border(1.dp, MaterialTheme.colorScheme.outline.copy(alpha = 0.45f), shape)
            .then(if (onClick != null) Modifier.clickable { onClick() } else Modifier),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            text = label,
            style = textStyle ?: if (compact) MaterialTheme.typography.labelSmall else MaterialTheme.typography.labelMedium,
            color = foreground,
            fontWeight = if (active || selected) FontWeight.Bold else FontWeight.Medium,
            maxLines = 1,
        )
    }
}

@Composable
private fun StickSlot(
    value: Offset,
    active: Boolean,
    selected: Boolean,
    onClick: (() -> Unit)?,
    modifier: Modifier,
) {
    val outline = MaterialTheme.colorScheme.outline
    val primary = MaterialTheme.colorScheme.primary
    val onSurfaceVariant = MaterialTheme.colorScheme.onSurfaceVariant
    val background = when {
        active -> MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.7f)
        selected -> MaterialTheme.colorScheme.secondaryContainer
        else -> MaterialTheme.colorScheme.surfaceVariant
    }
    Box(
        modifier = modifier
            .clip(CircleShape)
            .background(background)
            .border(1.dp, outline.copy(alpha = 0.45f), CircleShape)
            .then(if (onClick != null) Modifier.clickable { onClick() } else Modifier),
        contentAlignment = Alignment.Center,
    ) {
        Canvas(Modifier.fillMaxSize()) {
            val radius = size.minDimension / 2f
            val center = Offset(size.width / 2f, size.height / 2f)
            drawCircle(outline.copy(alpha = 0.6f), radius = radius - 3f, center = center, style = Stroke(width = 2f))
            drawLine(outline.copy(alpha = 0.35f), Offset(center.x - radius * 0.65f, center.y), Offset(center.x + radius * 0.65f, center.y), strokeWidth = 1.5f)
            drawLine(outline.copy(alpha = 0.35f), Offset(center.x, center.y - radius * 0.65f), Offset(center.x, center.y + radius * 0.65f), strokeWidth = 1.5f)
            val dot = Offset(
                center.x + value.x.coerceIn(-1f, 1f) * radius * 0.5f,
                center.y + value.y.coerceIn(-1f, 1f) * radius * 0.5f,
            )
            drawCircle(if (active) primary else onSurfaceVariant, radius = radius * 0.27f, center = dot)
        }
    }
}
