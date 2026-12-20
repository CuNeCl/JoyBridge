package com.joybridge.ui.mapping

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Slider
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.ButtonCatalog
import com.joybridge.domain.model.KeyCatalog
import com.joybridge.domain.model.MappingActionDto
import com.joybridge.domain.model.MappingCatalog
import com.joybridge.domain.model.MappingDto
import com.joybridge.domain.model.MappingEditorRules
import com.joybridge.domain.model.MappingSourceDto
import com.joybridge.service.MappingService
import com.joybridge.ui.components.EmptyHint
import com.joybridge.ui.components.GamepadVisual
import com.joybridge.ui.components.GamepadVisualState
import com.joybridge.ui.components.SectionCard
import com.joybridge.ui.components.StatusPill
import kotlinx.coroutines.delay
import java.util.Locale

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun MappingEditorScreen(
    container: AppContainer,
    viewModel: MappingEditorViewModel = viewModel { MappingEditorViewModel(container) },
) {
    val state by viewModel.uiState.collectAsStateWithLifecycle()
    val profile = state.profile
    var showProfileMenu by remember { mutableStateOf(false) }
    var showSourceDialog by remember { mutableStateOf(false) }
    var editingOriginal by remember { mutableStateOf<MappingDto?>(null) }
    var actionDialogSource by remember { mutableStateOf<MappingSourceDto?>(null) }
    var actionDialogRequire by remember { mutableStateOf<List<String>>(emptyList()) }

    val input = state.inputState
    val visualState = GamepadVisualState(
        pressedButtons = input?.buttons?.filterValues { it }?.keys ?: emptySet(),
        leftStick = Offset(input?.axes?.get("LEFT_STICK_X") ?: 0f, input?.axes?.get("LEFT_STICK_Y") ?: 0f),
        rightStick = Offset(input?.axes?.get("RIGHT_STICK_X") ?: 0f, input?.axes?.get("RIGHT_STICK_Y") ?: 0f),
        leftTrigger = input?.leftTrigger ?: 0f,
        rightTrigger = input?.rightTrigger ?: 0f,
    )
    val selectedSlots = remember(profile) {
        val set = mutableSetOf<String>()
        profile?.mappings?.forEach { rule ->
            if (rule.source.type == "hat" && (rule.source.code == "DPAD" || rule.source.code == "HAT0")) {
                set += listOf("DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT")
            } else {
                set += rule.source.code
            }
        }
        set
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(PaddingValues(horizontal = 16.dp, vertical = 10.dp)),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.weight(1f)) {
                Text("映射编辑", style = MaterialTheme.typography.titleLarge)
                Text(
                    "点击手柄布局中的按键快速添加映射，或从下方列表编辑",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }

        // 配置选择器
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
            Spacer(Modifier.width(8.dp))
            StatusPill(
                if (state.connected) "实时生效" else "未连接服务",
                if (state.connected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }

        if (!state.message.isNullOrBlank()) {
            Text(
                state.message.orEmpty(),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.primary,
                modifier = Modifier.fillMaxWidth(),
            )
        }

        SectionCard(
            title = "手柄布局",
            subtitle = "点击任意按键 / 摇杆 / 扳机添加映射；绿色高亮表示该输入已有映射",
        ) {
            GamepadVisual(
                state = visualState,
                onSlotClick = { code ->
                    editingOriginal = null
                    actionDialogRequire = emptyList()
                    actionDialogSource = MappingEditorRules.sourceForSlot(code)
                },
                selectedSlots = selectedSlots,
            )
            Spacer(Modifier.height(8.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Button(onClick = { showSourceDialog = true }, modifier = Modifier.weight(1f)) {
                    Text("添加映射（选择来源 / 实时捕获）")
                }
            }
        }

        SectionCard(
            title = "映射列表",
            subtitle = "${profile?.name ?: ""} · ${profile?.mappings?.size ?: 0} 条规则",
        ) {
            val mappings = profile?.mappings ?: emptyList()
            if (mappings.isEmpty()) {
                EmptyHint("暂无映射规则，点击上方按钮添加")
            } else {
                mappings.forEach { rule ->
                    MappingRuleRow(
                        rule = rule,
                        settings = profile?.settings,
                        onEdit = {
                            editingOriginal = rule
                            actionDialogRequire = rule.require.orEmpty()
                            actionDialogSource = rule.source
                        },
                        onDelete = { viewModel.deleteMapping(rule.id) },
                    )
                }
            }
        }
        Spacer(Modifier.height(8.dp))
    }

    if (showSourceDialog) {
        SourcePickerDialog(
            state = state,
            viewModel = viewModel,
            onDismiss = { showSourceDialog = false },
            onConfirm = { source, require ->
                showSourceDialog = false
                editingOriginal = null
                actionDialogRequire = require
                actionDialogSource = source
            },
        )
    }

    val currentSource = actionDialogSource
    if (currentSource != null) {
        ActionPickerDialog(
            source = currentSource,
            require = actionDialogRequire,
            original = editingOriginal,
            viewModel = viewModel,
            onDismiss = {
                actionDialogSource = null
                editingOriginal = null
            },
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun MappingRuleRow(
    rule: MappingDto,
    settings: com.joybridge.domain.model.ProfileSettingsDto?,
    onEdit: () -> Unit,
    onDelete: () -> Unit,
) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 6.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    MappingCatalog.describeSource(rule.source, rule.require),
                    style = MaterialTheme.typography.bodyMedium,
                    fontWeight = FontWeight.SemiBold,
                )
                Text(
                    "→ " + MappingCatalog.describeAction(rule.action, settings ?: com.joybridge.domain.model.ProfileSettingsDto()),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.primary,
                )
                Text(
                    "模式：${MappingCatalog.modeLabel(rule.mode)} · id=${rule.id}",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
            TextButton(onClick = onEdit) { Text("编辑") }
            TextButton(onClick = onDelete) { Text("删除", color = MaterialTheme.colorScheme.error) }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun SourcePickerDialog(
    state: MappingEditorUiState,
    viewModel: MappingEditorViewModel,
    onDismiss: () -> Unit,
    onConfirm: (MappingSourceDto, List<String>) -> Unit,
) {
    val context = LocalContext.current
    var sourceType by remember { mutableStateOf("button") }
    var sourceCode by remember { mutableStateOf<String?>(null) }
    var require by remember { mutableStateOf<List<String>>(emptyList()) }

    var capturing by remember { mutableStateOf(false) }
    var captureBaseline by remember { mutableStateOf<Map<String, Boolean>>(emptyMap()) }
    var captureStatus by remember { mutableStateOf<String?>(null) }
    var captureError by remember { mutableStateOf<String?>(null) }

    DisposableEffect(Unit) {
        onDispose { viewModel.endCaptureObservation() }
    }

    // 捕获期间监听真实输入状态
    LaunchedEffect(capturing, state.inputState) {
        if (!capturing) return@LaunchedEffect
        val input = state.inputState ?: return@LaunchedEffect
        // 1) 新按下的按钮
        val newlyPressed = input.buttons.entries.firstOrNull { it.value && captureBaseline[it.key] != true }
        if (newlyPressed != null) {
            val name = newlyPressed.key
            if (name.startsWith("ANDROID_")) {
                // 实体设备（带系统键的手柄/遥控器等）发出的 Android 原生按键
                sourceType = "android_key"
                sourceCode = name
                captureStatus = "已捕获：${KeyCatalog.labelFor(name)}"
            } else if (name == "LT" || name == "RT") {
                sourceType = "trigger"
                sourceCode = name
                captureStatus = "已捕获：${ButtonCatalog.labelFor(name)}"
            } else {
                sourceType = "button"
                sourceCode = name
                captureStatus = "已捕获：${ButtonCatalog.labelFor(name)}"
            }
            capturing = false
            return@LaunchedEffect
        }
        // 2) 摇杆
        val leftX = input.axes["LEFT_STICK_X"] ?: 0f
        val leftY = input.axes["LEFT_STICK_Y"] ?: 0f
        val rightX = input.axes["RIGHT_STICK_X"] ?: 0f
        val rightY = input.axes["RIGHT_STICK_Y"] ?: 0f
        when {
            kotlin.math.abs(leftX) >= 0.6f || kotlin.math.abs(leftY) >= 0.6f -> {
                sourceType = "stick"
                sourceCode = "LEFT_STICK"
                capturing = false
                captureStatus = "已捕获：左摇杆"
            }
            kotlin.math.abs(rightX) >= 0.6f || kotlin.math.abs(rightY) >= 0.6f -> {
                sourceType = "stick"
                sourceCode = "RIGHT_STICK"
                capturing = false
                captureStatus = "已捕获：右摇杆"
            }
            input.leftTrigger >= 0.5f -> {
                sourceType = "trigger"
                sourceCode = "LT"
                capturing = false
                captureStatus = "已捕获：LT 扳机"
            }
            input.rightTrigger >= 0.5f -> {
                sourceType = "trigger"
                sourceCode = "RT"
                capturing = false
                captureStatus = "已捕获：RT 扳机"
            }
        }
    }

    LaunchedEffect(capturing) {
        if (capturing) {
            delay(8000)
            if (capturing) {
                capturing = false
                captureStatus = "捕获超时，请重试或手动选择"
            }
        }
    }

    AlertDialog(
        onDismissRequest = {
            viewModel.endCaptureObservation()
            onDismiss()
        },
        title = { Text("选择输入来源") },
        text = {
            Column(modifier = Modifier.verticalScroll(rememberScrollState())) {
                // 实时捕获
                Text("实时捕获（推荐）", style = MaterialTheme.typography.titleSmall)
                Spacer(Modifier.height(4.dp))
                Text(
                    if (!state.connected) "后台服务未连接：点击下方按钮会先启动服务（观察模式，不产生系统输入）。"
                    else "点击开始监听后，按下实体手柄按键或推动摇杆即可自动识别来源。",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Spacer(Modifier.height(6.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (capturing) {
                        OutlinedButton(onClick = {
                            capturing = false
                            captureStatus = "已取消捕获"
                        }) { Text("取消捕获") }
                    } else {
                        Button(onClick = {
                            captureError = null
                            captureStatus = null
                            if (!state.connected) {
                                MappingService.startTest(context)
                                captureError = "正在启动后台服务，请稍候片刻再点击开始监听"
                            } else {
                                viewModel.beginCaptureObservation { err ->
                                    if (err != null) {
                                        captureError = err
                                    } else {
                                        captureBaseline = state.inputState?.buttons ?: emptyMap()
                                        capturing = true
                                        captureStatus = "请按下手柄按键或推动摇杆…"
                                    }
                                }
                            }
                        }) { Text("开始监听手柄") }
                    }
                }
                if (captureStatus != null) {
                    Text(captureStatus.orEmpty(), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.primary)
                }
                if (captureError != null) {
                    Text(captureError.orEmpty(), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error)
                }

                Spacer(Modifier.height(12.dp))
                Text("手动选择", style = MaterialTheme.typography.titleSmall)
                Spacer(Modifier.height(4.dp))
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    listOf(
                        "button" to "手柄按键",
                        "android_key" to "安卓系统键",
                        "stick" to "摇杆",
                        "hat" to "十字键",
                        "trigger" to "扳机",
                    ).forEach { (type, label) ->
                        FilterChip(
                            selected = sourceType == type,
                            onClick = {
                                sourceType = type
                                sourceCode = null
                                require = emptyList()
                            },
                            label = { Text(label) },
                        )
                    }
                }
                Spacer(Modifier.height(4.dp))
                when (sourceType) {
                    "button" -> FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        ButtonCatalog.buttons.forEach { name ->
                            FilterChip(
                                selected = sourceCode == name,
                                onClick = { sourceCode = name },
                                label = { Text(ButtonCatalog.labelFor(name), style = MaterialTheme.typography.labelSmall) },
                            )
                        }
                    }
                    "android_key" -> {
                        Text(
                            "实体设备（带系统键的手柄/遥控器等）发出的 Android 原生按键；未为该按键配置映射时会自动透传，保持系统原生行为。",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                        Spacer(Modifier.height(4.dp))
                        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                            KeyCatalog.androidKeys.forEach { option ->
                                FilterChip(
                                    selected = sourceCode == option.name,
                                    onClick = { sourceCode = option.name },
                                    label = { Text(option.label, style = MaterialTheme.typography.labelSmall) },
                                )
                            }
                        }
                    }
                    "stick" -> FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        listOf("LEFT_STICK" to "左摇杆", "RIGHT_STICK" to "右摇杆").forEach { (code, label) ->
                            FilterChip(selected = sourceCode == code, onClick = { sourceCode = code }, label = { Text(label) })
                        }
                    }
                    "hat" -> FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        FilterChip(selected = sourceCode == "DPAD", onClick = { sourceCode = "DPAD" }, label = { Text("十字键（四方向整体）") })
                    }
                    "trigger" -> FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        listOf("LT" to "LT 左扳机", "RT" to "RT 右扳机").forEach { (code, label) ->
                            FilterChip(selected = sourceCode == code, onClick = { sourceCode = code }, label = { Text(label) })
                        }
                    }
                }

                val selectedAndroidDescription = if (sourceType == "android_key" && sourceCode != null) {
                    KeyCatalog.descriptionFor(sourceCode!!)
                } else {
                    ""
                }
                if (selectedAndroidDescription.isNotBlank()) {
                    Spacer(Modifier.height(6.dp))
                    Text(
                        "按键说明：$selectedAndroidDescription",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.primary,
                    )
                }

                if (sourceType == "button" && sourceCode != null) {
                    Spacer(Modifier.height(12.dp))
                    Text("组合键修饰（可选，按住这些键时触发组合映射）", style = MaterialTheme.typography.titleSmall)
                    Spacer(Modifier.height(4.dp))
                    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        ButtonCatalog.buttons.filter { it != sourceCode && !ButtonCatalog.isDpadDirection(it) }.forEach { name ->
                            FilterChip(
                                selected = name in require,
                                onClick = {
                                    require = if (name in require) require - name else require + name
                                },
                                label = { Text(ButtonCatalog.labelFor(name), style = MaterialTheme.typography.labelSmall) },
                            )
                        }
                    }
                }
            }
        },
        confirmButton = {
            Button(
                enabled = sourceCode != null,
                onClick = {
                    viewModel.endCaptureObservation()
                    val code = sourceCode ?: return@Button
                    val normalized = MappingSourceDto(sourceType, code.uppercase())
                    onConfirm(normalized, if (sourceType == "button") require else emptyList())
                },
            ) { Text("下一步：选择动作") }
        },
        dismissButton = { TextButton(onClick = { viewModel.endCaptureObservation(); onDismiss() }) { Text("取消") } },
    )
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun ActionPickerDialog(
    source: MappingSourceDto,
    require: List<String>,
    original: MappingDto?,
    viewModel: MappingEditorViewModel,
    onDismiss: () -> Unit,
) {
    val allowedActions = remember(source.type, source.code) { MappingEditorRules.allowedActionTypes(source) }
    var actionType by remember {
        mutableStateOf(original?.action?.type?.takeIf { it in allowedActions } ?: allowedActions.first())
    }
    val allowedModesList = remember(source.type, actionType) { MappingEditorRules.allowedModes(source, actionType) }
    var mode by remember {
        mutableStateOf(original?.mode?.takeIf { it in allowedModesList } ?: MappingEditorRules.defaultModeFor(source, actionType))
    }

    var keyCode by remember { mutableStateOf(original?.action?.code?.takeIf { original.action.type == "key" }) }
    var comboKeys by remember { mutableStateOf(original?.action?.codes?.takeIf { original.action.type == "key_combination" } ?: emptyList()) }
    var mouseButton by remember { mutableStateOf(original?.action?.code?.takeIf { original.action.type == "mouse_button" } ?: "LEFT") }
    var sensitivity by remember { mutableStateOf(original?.action?.sensitivity ?: 1.0f) }
    var amount by remember { mutableStateOf(original?.action?.amount ?: 1.0f) }
    var invertX by remember { mutableStateOf(original?.action?.invertX ?: false) }
    var invertY by remember { mutableStateOf(original?.action?.invertY ?: false) }
    var threshold by remember { mutableStateOf(original?.action?.threshold ?: 0.5f) }
    var releaseThreshold by remember { mutableStateOf(original?.action?.releaseThreshold ?: 0.35f) }
    var repeatInterval by remember { mutableStateOf(original?.repeatIntervalMs ?: 50) }
    var longPressMs by remember { mutableStateOf(original?.longPressMs ?: 500) }
    var tapDuration by remember { mutableStateOf(original?.tapDurationMs ?: 40) }
    var keyCategory by remember { mutableStateOf(KeyCatalog.categories.first()) }
    var errors by remember { mutableStateOf<List<String>>(emptyList()) }

    LaunchedEffect(actionType) {
        if (mode !in allowedModesList) {
            mode = MappingEditorRules.defaultModeFor(source, actionType)
        }
        errors = emptyList()
    }

    AlertDialog(
        onDismissRequest = onDismiss,
        title = {
            Column {
                Text(if (original == null) "选择输出动作" else "编辑映射")
                Text(
                    MappingCatalog.describeSource(source, require),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.primary,
                )
            }
        },
        text = {
            Column(modifier = Modifier.verticalScroll(rememberScrollState())) {
                // 动作类型
                Text("动作类型", style = MaterialTheme.typography.titleSmall)
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    allowedActions.forEach { type ->
                        FilterChip(
                            selected = actionType == type,
                            onClick = { actionType = type },
                            label = { Text(MappingEditorRules.actionTypeLabel(type)) },
                        )
                    }
                }

                Spacer(Modifier.height(8.dp))
                when (actionType) {
                    "key" -> {
                        KeyGrid(
                            category = keyCategory,
                            onCategoryChange = { keyCategory = it },
                            isSelected = { keyCode == it },
                            onKeyClick = { keyCode = it },
                        )
                        val selectedOption = keyCode?.let { name -> KeyCatalog.keys.firstOrNull { it.name == name } }
                        if (selectedOption != null && selectedOption.description.isNotBlank()) {
                            Spacer(Modifier.height(4.dp))
                            Text(
                                "${selectedOption.label}：${selectedOption.description}",
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.primary,
                            )
                            Text(
                                "模式建议：短按用「点击」或「短按」；长按用「按住」（按住期间 Android 原生识别长按）。",
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                            )
                        }
                    }
                    "key_combination" -> {
                        Text(
                            "按顺序点击按键：先选修饰键（如左 Ctrl），再选主键（如 C），最多 4 个",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                        if (comboKeys.isNotEmpty()) {
                            FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                                comboKeys.forEachIndexed { index, key ->
                                    FilterChip(
                                        selected = true,
                                        onClick = { comboKeys = comboKeys.filterIndexed { i, _ -> i != index } },
                                        label = { Text("${index + 1}. ${KeyCatalog.labelFor(key)} ×") },
                                    )
                                }
                            }
                        }
                        KeyGrid(
                            category = keyCategory,
                            onCategoryChange = { keyCategory = it },
                            isSelected = { it in comboKeys },
                            onKeyClick = { key ->
                                comboKeys = if (key in comboKeys) comboKeys - key else if (comboKeys.size < 4) comboKeys + key else comboKeys
                            },
                        )
                    }
                    "mouse_button" -> {
                        Text("鼠标按键", style = MaterialTheme.typography.titleSmall)
                        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                            MappingCatalog.mouseButtons.forEach { button ->
                                FilterChip(
                                    selected = mouseButton == button,
                                    onClick = { mouseButton = button },
                                    label = { Text(MappingCatalog.mouseButtonLabel(button)) },
                                )
                            }
                        }
                    }
                    "mouse_move" -> {
                        Text("鼠标移动参数", style = MaterialTheme.typography.titleSmall)
                        SliderRow("灵敏度", sensitivity, 0.2f, 5.0f, { sensitivity = it }, String.format(Locale.US, "×%.2f", sensitivity))
                        SwitchRow("反转 X 轴", invertX) { invertX = it }
                        SwitchRow("反转 Y 轴", invertY) { invertY = it }
                        Text(
                            "实际速度还受「鼠标设置」中的死区、曲线、加速度与基础速度影响。",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                    "mouse_scroll" -> {
                        SliderRow("滚轮速度倍率", amount, 0.2f, 5.0f, { amount = it }, String.format(Locale.US, "×%.2f", amount))
                    }
                    "wasd" -> {
                        Text("摇杆方向将映射为 W / A / S / D，支持斜向同时按下与迟滞阈值。", style = MaterialTheme.typography.bodySmall)
                        SwitchRow("反转 X 轴", invertX) { invertX = it }
                        SwitchRow("反转 Y 轴", invertY) { invertY = it }
                    }
                    "arrow_keys" -> {
                        Text("十字键/摇杆方向将映射为 ↑ ↓ ← → 方向键。", style = MaterialTheme.typography.bodySmall)
                    }
                }

                Spacer(Modifier.height(12.dp))
                Text("触发模式", style = MaterialTheme.typography.titleSmall)
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    allowedModesList.forEach { item ->
                        FilterChip(
                            selected = mode == item,
                            onClick = { mode = item },
                            label = { Text(MappingCatalog.modeLabel(item)) },
                        )
                    }
                }
                Text(
                    MappingCatalog.modes.firstOrNull { it.name == mode }?.description.orEmpty(),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )

                when (mode) {
                    "repeat" -> SliderRow("连发间隔", repeatInterval.toFloat(), 10f, 500f, { repeatInterval = it.toInt() }, "${repeatInterval}ms")
                    "long_press" -> SliderRow("长按时间", longPressMs.toFloat(), 100f, 2000f, { longPressMs = it.toInt() }, "${longPressMs}ms")
                    "tap", "double_tap" -> SliderRow("脉冲时长", tapDuration.toFloat(), 10f, 300f, { tapDuration = it.toInt() }, "${tapDuration}ms")
                }

                if (source.type == "trigger") {
                    Spacer(Modifier.height(8.dp))
                    Text("扳机阈值（迟滞）", style = MaterialTheme.typography.titleSmall)
                    SliderRow("按下阈值", threshold, 0.1f, 0.95f, {
                        threshold = it
                        if (releaseThreshold >= threshold) releaseThreshold = (threshold - 0.05f).coerceAtLeast(0.0f)
                    }, String.format(Locale.US, "%.2f", threshold))
                    SliderRow("释放阈值", releaseThreshold, 0.0f, 0.9f, {
                        releaseThreshold = it.coerceAtMost(threshold - 0.05f)
                    }, String.format(Locale.US, "%.2f", releaseThreshold))
                }

                if (errors.isNotEmpty()) {
                    Spacer(Modifier.height(8.dp))
                    errors.forEach { error ->
                        Text(error, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall)
                    }
                }
            }
        },
        confirmButton = {
            Button(onClick = {
                val action = when (actionType) {
                    "key" -> MappingActionDto(type = "key", code = keyCode)
                    "key_combination" -> MappingActionDto(type = "key_combination", codes = comboKeys)
                    "mouse_button" -> MappingActionDto(type = "mouse_button", code = mouseButton)
                    "mouse_move" -> MappingActionDto(type = "mouse_move", sensitivity = sensitivity, invertX = invertX, invertY = invertY)
                    "mouse_scroll" -> MappingActionDto(type = "mouse_scroll", amount = amount)
                    "wasd" -> MappingActionDto(type = "wasd", invertX = invertX, invertY = invertY)
                    "arrow_keys" -> MappingActionDto(type = "arrow_keys", invertX = invertX, invertY = invertY)
                    else -> MappingActionDto(type = actionType)
                }.let { base ->
                    if (source.type == "trigger") base.copy(threshold = threshold, releaseThreshold = releaseThreshold) else base
                }
                val normalizedSource = MappingSourceDto(source.type, source.code.uppercase())
                val mapping = MappingDto(
                    id = original?.id ?: viewModel.generateMappingId(normalizedSource.code, actionType),
                    source = normalizedSource,
                    require = require.takeIf { it.isNotEmpty() && normalizedSource.type == "button" },
                    mode = mode,
                    action = action,
                    repeatIntervalMs = repeatInterval.takeIf { mode == "repeat" },
                    longPressMs = longPressMs.takeIf { mode == "long_press" },
                    tapDurationMs = tapDuration.takeIf { mode == "tap" || mode == "double_tap" },
                )
                val validationErrors = viewModel.addOrUpdateMapping(mapping)
                if (validationErrors.isEmpty()) {
                    onDismiss()
                } else {
                    errors = validationErrors
                }
            }) { Text(if (original == null) "保存映射" else "保存修改") }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("取消") } },
    )
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun KeyGrid(
    category: String,
    onCategoryChange: (String) -> Unit,
    isSelected: (String) -> Boolean,
    onKeyClick: (String) -> Unit,
) {
    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        KeyCatalog.categories.forEach { cat ->
            FilterChip(
                selected = category == cat,
                onClick = { onCategoryChange(cat) },
                label = { Text(cat, style = MaterialTheme.typography.labelSmall) },
            )
        }
    }
    if (category == "安卓系统键") {
        Text(
            "安卓原生按键由 Android 系统原生处理（返回/主页/音量/电源/搜索等）；按住即长按。",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }
    Spacer(Modifier.height(4.dp))
    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
        KeyCatalog.keysInCategory(category).forEach { option ->
            FilterChip(
                selected = isSelected(option.name),
                onClick = { onKeyClick(option.name) },
                label = { Text(option.label, style = MaterialTheme.typography.labelSmall) },
            )
        }
    }
}

@Composable
private fun SliderRow(
    label: String,
    value: Float,
    min: Float,
    max: Float,
    onChange: (Float) -> Unit,
    valueText: String,
) {
    Column(modifier = Modifier.fillMaxWidth().padding(vertical = 2.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(label, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
            Text(valueText, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.primary)
        }
        Slider(value = value.coerceIn(min, max), onValueChange = onChange, valueRange = min..max)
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
