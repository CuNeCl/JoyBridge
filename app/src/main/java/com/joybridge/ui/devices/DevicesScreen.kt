package com.joybridge.ui.devices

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
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.joybridge.di.AppContainer
import com.joybridge.domain.model.AbsAxisDto
import com.joybridge.domain.model.ControllerDeviceDto
import com.joybridge.domain.model.ErrorMessages
import com.joybridge.service.MappingService
import com.joybridge.ui.components.EmptyHint
import com.joybridge.ui.components.LabeledValueRow
import com.joybridge.ui.components.SectionCard
import com.joybridge.ui.components.StatusPill

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun DevicesScreen(
    container: AppContainer,
    viewModel: DevicesViewModel = viewModel { DevicesViewModel(container) },
) {
    val state by viewModel.uiState.collectAsStateWithLifecycle()
    val context = LocalContext.current

    LaunchedEffect(Unit) { viewModel.refresh() }

    Column(modifier = Modifier.fillMaxSize()) {
        Row(
            modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text("手柄设备", style = MaterialTheme.typography.titleLarge)
                Text(
                    if (state.connected) "共 ${state.devices.size} 个游戏控制器" else "后台服务未连接",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
            if (!state.connected) {
                Button(onClick = { MappingService.startService(context) }) { Text("启动服务") }
                Spacer(Modifier.width(6.dp))
            }
            IconButton(onClick = { viewModel.refresh() }) {
                Icon(Icons.Default.Refresh, contentDescription = "刷新设备列表")
            }
        }

        if (!state.message.isNullOrBlank()) {
            Text(
                state.message.orEmpty(),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.primary,
                modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp),
            )
        }

        if (state.devices.isEmpty()) {
            EmptyHint(
                "未检测到手柄设备\n请通过蓝牙或 USB 连接手柄后点击右上角刷新",
                modifier = Modifier.padding(top = 48.dp),
            )
        } else {
            LazyColumn(
                contentPadding = PaddingValues(horizontal = 16.dp, vertical = 8.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                items(state.devices, key = { it.groupId }) { device ->
                    DeviceCard(
                        device = device,
                        isActive = device.groupId == state.activeDevice && state.mappingActive,
                        isSelected = device.groupId == state.selectedDevice,
                        onSelect = { viewModel.selectDevice(device.groupId) },
                    )
                }
            }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun DeviceCard(
    device: ControllerDeviceDto,
    isActive: Boolean,
    isSelected: Boolean,
    onSelect: () -> Unit,
) {
    var expanded by remember { mutableStateOf(false) }
    SectionCard(
        title = device.name.ifBlank { "未命名手柄" },
        subtitle = "${ErrorMessages.transportName(device.transport)} · ${device.primaryPath}",
        trailing = {
            when {
                isActive -> StatusPill("映射中", MaterialTheme.colorScheme.primary)
                isSelected -> StatusPill("已选择", MaterialTheme.colorScheme.secondary)
                else -> StatusPill("已连接", MaterialTheme.colorScheme.onSurfaceVariant)
            }
        },
    ) {
        LabeledValueRow("Vendor ID", "0x%04X".format(device.vendorId))
        LabeledValueRow("Product ID", "0x%04X".format(device.productId))
        LabeledValueRow("Bus Type", "0x%02X（${ErrorMessages.transportName(device.transport)}）".format(device.busType))
        LabeledValueRow("设备标识", device.groupId)
        LabeledValueRow("支持按键", "${device.buttons.size} 个")
        LabeledValueRow("支持轴", "${device.absAxes.size} 个")

        if (device.buttons.isNotEmpty()) {
            Spacer(Modifier.height(6.dp))
            FlowRow(
                horizontalArrangement = Arrangement.spacedBy(6.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                device.buttons.forEach { button ->
                    StatusPill(button, MaterialTheme.colorScheme.secondary)
                }
            }
        }
        Spacer(Modifier.height(8.dp))
        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            device.absAxes.forEach { axis ->
                StatusPill(
                    "${axis.name} ${axis.min}..${axis.max}",
                    MaterialTheme.colorScheme.tertiary,
                )
            }
        }

        if (expanded) {
            Spacer(Modifier.height(10.dp))
            Text("原始节点信息", style = MaterialTheme.typography.titleSmall)
            Spacer(Modifier.height(4.dp))
            device.nodes.forEach { node ->
                Column(modifier = Modifier.padding(vertical = 4.dp)) {
                    Text(node.path, style = MaterialTheme.typography.labelMedium)
                    Text(
                        "name=${node.name}  phys=${node.phys.ifBlank { "—" }}  uniq=${node.uniq.ifBlank { "—" }}",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    Text(
                        "bus=0x%02X vendor=0x%04X product=0x%04X version=0x%04X".format(
                            node.busType, node.vendorId, node.productId, node.version,
                        ),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    Text(
                        "capability=${node.capabilityFingerprint}",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    node.absAxes.forEach { axis: AbsAxisDto ->
                        Text(
                            "  ${axis.name}: min=${axis.min} max=${axis.max} flat=${axis.flat} value=${axis.value}",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                }
            }
        }

        Spacer(Modifier.height(10.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            if (!isSelected) {
                Button(onClick = onSelect, modifier = Modifier.weight(1f)) { Text("选择此手柄") }
            } else {
                OutlinedButton(onClick = {}, enabled = false, modifier = Modifier.weight(1f)) { Text("当前已选择") }
            }
            TextButton(onClick = { expanded = !expanded }) {
                Text(if (expanded) "收起原始信息" else "查看原始信息")
            }
        }
    }
}
