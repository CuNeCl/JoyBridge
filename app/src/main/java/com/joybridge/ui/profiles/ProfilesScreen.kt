package com.joybridge.ui.profiles

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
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
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.ProfileSummary
import com.joybridge.ui.components.EmptyHint
import com.joybridge.ui.components.SectionCard
import com.joybridge.ui.components.StatusPill
import com.joybridge.ui.theme.MonoStyle
import kotlinx.coroutines.launch

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun ProfilesScreen(
    container: AppContainer,
    onNavigate: (String) -> Unit,
    viewModel: ProfilesViewModel = viewModel { ProfilesViewModel(container) },
) {
    val state by viewModel.uiState.collectAsStateWithLifecycle()
    val context = LocalContext.current
    val scope = rememberCoroutineScope()

    var showCreate by remember { mutableStateOf(false) }
    var renameTarget by remember { mutableStateOf<ProfileSummary?>(null) }
    var duplicateTarget by remember { mutableStateOf<ProfileSummary?>(null) }
    var deleteTarget by remember { mutableStateOf<ProfileSummary?>(null) }
    var exportText by remember { mutableStateOf<String?>(null) }
    var showImport by remember { mutableStateOf(false) }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(PaddingValues(horizontal = 16.dp, vertical = 10.dp)),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Text("配置管理", style = MaterialTheme.typography.titleLarge)
        Text(
            "配置决定手柄如何映射为键盘与鼠标，可自由新建、复制、导入导出或恢复内置示例",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )

        if (!state.message.isNullOrBlank()) {
            Text(state.message.orEmpty(), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.primary)
        }

        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Button(onClick = { showCreate = true }) { Text("新建配置") }
            OutlinedButton(onClick = { showImport = true }) { Text("导入配置") }
            OutlinedButton(onClick = { viewModel.restoreDefaults() }) { Text("恢复默认示例") }
        }

        if (state.profiles.isEmpty()) {
            EmptyHint("正在加载配置…")
        } else {
            state.profiles.forEach { summary ->
                ProfileCard(
                    summary = summary,
                    isSelected = summary.profileId == state.selectedProfileId,
                    isActiveInDaemon = summary.profileId == state.daemonProfileId && state.connected,
                    onUse = { viewModel.useProfile(summary.profileId) },
                    onEditMapping = { onNavigate("mapping") },
                    onMouseSettings = { onNavigate("mouse") },
                    onSetDefault = { viewModel.setDefaultProfile(summary.profileId) },
                    onDuplicate = { duplicateTarget = summary },
                    onRename = { renameTarget = summary },
                    onExport = {
                        scope.launch {
                            viewModel.exportJson(summary.profileId).onSuccess { exportText = it }
                        }
                    },
                    onDelete = { deleteTarget = summary },
                )
            }
        }
        Spacer(Modifier.height(8.dp))
    }

    if (showCreate) {
        TextInputDialog(
            title = "新建配置",
            initialId = "custom_${System.currentTimeMillis() % 10000}",
            initialName = "自定义配置",
            idEditable = true,
            confirmLabel = "创建",
            onDismiss = { showCreate = false },
            onConfirm = { id, name ->
                viewModel.createProfile(id, name)
                showCreate = false
            },
        )
    }

    renameTarget?.let { target ->
        TextInputDialog(
            title = "重命名配置",
            initialId = target.profileId,
            initialName = target.name,
            idEditable = false,
            confirmLabel = "保存",
            onDismiss = { renameTarget = null },
            onConfirm = { _, name ->
                viewModel.renameProfile(target.profileId, name)
                renameTarget = null
            },
        )
    }

    duplicateTarget?.let { target ->
        TextInputDialog(
            title = "复制配置",
            initialId = target.profileId,
            initialName = "${target.name} 副本",
            idEditable = false,
            confirmLabel = "复制",
            onDismiss = { duplicateTarget = null },
            onConfirm = { _, name ->
                viewModel.duplicateProfile(target.profileId, name)
                duplicateTarget = null
            },
        )
    }

    deleteTarget?.let { target ->
        AlertDialog(
            onDismissRequest = { deleteTarget = null },
            title = { Text("删除配置") },
            text = { Text("确定要删除「${target.name}」吗？此操作不可撤销。") },
            confirmButton = {
                Button(onClick = {
                    viewModel.deleteProfile(target.profileId)
                    deleteTarget = null
                }) { Text("删除") }
            },
            dismissButton = { TextButton(onClick = { deleteTarget = null }) { Text("取消") } },
        )
    }

    if (showImport) {
        ImportDialog(
            onDismiss = { showImport = false },
            onImport = { text ->
                viewModel.importJson(text) { showImport = false }
            },
        )
    }

    exportText?.let { json ->
        AlertDialog(
            onDismissRequest = { exportText = null },
            title = { Text("导出配置") },
            text = {
                SelectionContainer {
                    Text(json, style = MonoStyle, modifier = Modifier.heightIn(max = 380.dp).verticalScroll(rememberScrollState()))
                }
            },
            confirmButton = {
                Button(onClick = {
                    val clipboard = context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
                    clipboard.setPrimaryClip(ClipData.newPlainText("JoyBridge Profile", json))
                    exportText = null
                }) { Text("复制 JSON") }
            },
            dismissButton = {
                Row {
                    TextButton(onClick = {
                        val send = Intent(Intent.ACTION_SEND).apply {
                            type = "text/plain"
                            putExtra(Intent.EXTRA_TEXT, json)
                        }
                        context.startActivity(Intent.createChooser(send, "分享配置"))
                    }) { Text("分享") }
                    TextButton(onClick = { exportText = null }) { Text("关闭") }
                }
            },
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun ProfileCard(
    summary: ProfileSummary,
    isSelected: Boolean,
    isActiveInDaemon: Boolean,
    onUse: () -> Unit,
    onEditMapping: () -> Unit,
    onMouseSettings: () -> Unit,
    onSetDefault: () -> Unit,
    onDuplicate: () -> Unit,
    onRename: () -> Unit,
    onExport: () -> Unit,
    onDelete: () -> Unit,
) {
    SectionCard(
        title = summary.name,
        subtitle = summary.description.ifBlank { "无描述" },
        trailing = {
            Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                if (summary.isDefault) StatusPill("默认", MaterialTheme.colorScheme.secondary)
                if (isSelected) StatusPill("当前", MaterialTheme.colorScheme.primary)
                if (isActiveInDaemon) StatusPill("已加载", MaterialTheme.colorScheme.tertiary)
            }
        },
    ) {
        Text(
            "ID：${summary.profileId} · ${summary.mappingCount} 条映射",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Spacer(Modifier.height(8.dp))
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            if (!isSelected) {
                Button(onClick = onUse) { Text("使用此配置") }
            }
            OutlinedButton(onClick = onEditMapping) { Text("编辑映射") }
            OutlinedButton(onClick = onMouseSettings) { Text("鼠标设置") }
            if (!summary.isDefault) {
                TextButton(onClick = onSetDefault) { Text("设为默认") }
            }
            TextButton(onClick = onRename) { Text("重命名") }
            TextButton(onClick = onDuplicate) { Text("复制") }
            TextButton(onClick = onExport) { Text("导出") }
            TextButton(onClick = onDelete) { Text("删除", color = MaterialTheme.colorScheme.error) }
        }
    }
}

@Composable
private fun TextInputDialog(
    title: String,
    initialId: String,
    initialName: String,
    idEditable: Boolean,
    confirmLabel: String,
    onDismiss: () -> Unit,
    onConfirm: (String, String) -> Unit,
) {
    var id by remember { mutableStateOf(initialId) }
    var name by remember { mutableStateOf(initialName) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = {
            Column {
                if (idEditable) {
                    OutlinedTextField(
                        value = id,
                        onValueChange = { id = it },
                        label = { Text("配置 ID（字母/数字/下划线）") },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth(),
                    )
                    Spacer(Modifier.height(8.dp))
                }
                OutlinedTextField(
                    value = name,
                    onValueChange = { name = it },
                    label = { Text("显示名称") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        },
        confirmButton = {
            Button(
                enabled = name.isNotBlank() && (!idEditable || id.isNotBlank()),
                onClick = { onConfirm(id.trim(), name.trim()) },
            ) { Text(confirmLabel) }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("取消") } },
    )
}

@Composable
private fun ImportDialog(onDismiss: () -> Unit, onImport: (String) -> Unit) {
    val context = LocalContext.current
    var text by remember { mutableStateOf("") }
    val filePicker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) {
            runCatching {
                context.contentResolver.openInputStream(uri)?.bufferedReader()?.use { it.readText() }
            }.onSuccess { content -> if (content != null) text = content }
        }
    }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("导入配置 JSON") },
        text = {
            Column {
                Text(
                    "粘贴配置 JSON，或从文件选择。导入前会完整校验，失败不会覆盖当前有效配置。",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Spacer(Modifier.height(8.dp))
                OutlinedTextField(
                    value = text,
                    onValueChange = { text = it },
                    label = { Text("配置 JSON") },
                    modifier = Modifier.fillMaxWidth().heightIn(min = 140.dp, max = 220.dp),
                    textStyle = MonoStyle,
                )
                Spacer(Modifier.height(6.dp))
                TextButton(onClick = { filePicker.launch(arrayOf("application/json", "text/*", "*/*")) }) {
                    Text("从文件读取…")
                }
            }
        },
        confirmButton = {
            Button(enabled = text.isNotBlank(), onClick = { onImport(text) }) { Text("导入") }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("取消") } },
    )
}
