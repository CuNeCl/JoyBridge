# APK 与 Native Daemon IPC 协议

## 1. 传输层

- Unix Domain Socket，**抽象命名空间**：默认 `joybridge-daemon-v1`（不创建文件系统节点，无路径权限问题）。
- 帧格式：4 字节大端无符号长度 + UTF-8 JSON 负载。最大单帧 `65536` 字节（`Protocol::kMaxMessageBytes`），超限或零长度直接判为非法帧。
- 协议版本：所有消息包含 `"v": 1`；版本不一致时服务端/客户端拒绝该帧。
- 消息类型：`request` / `response` / `event`。

## 2. 消息格式

请求：
```json
{ "v": 1, "type": "request", "id": 42, "command": "GET_STATUS", "data": {} }
```
成功响应：
```json
{ "v": 1, "type": "response", "id": 42, "ok": true, "data": { } }
```
失败响应：
```json
{ "v": 1, "type": "response", "id": 42, "ok": false, "data": {},
  "error": { "code": "CONFIG_INVALID", "message": "可读错误信息" } }
```
事件推送：
```json
{ "v": 1, "type": "event", "event": "INPUT_STATE_CHANGED", "data": { } }
```

`id` 由客户端自增生成，响应按 `id` 匹配；单连接多路复用。

## 3. 安全策略

- **客户端身份**：服务端 `accept4` 后通过 `SO_PEERCRED` 获取 UID，仅允许 `--allow-uid` 列表中的 UID（应用启动时传入自身 `applicationInfo.uid`，root `0` 始终允许）。
- **指令白名单**：`Protocol::isAllowedCommand` 仅允许下列命令，未知命令返回 `UNKNOWN_COMMAND`；不存在任意 Shell/文件路径/可执行文件执行接口。
- **参数校验**：所有命令参数在 `DaemonApp::handleRequest` 中校验类型与范围（例如 sensitivity ∈ [0.05,10]、deadzone ∈ [0,0.9]、leaseMs 钳制 [1000,60000]）。
- **资源限制**：最大并发连接 8；单帧 ≤64KB；未完成帧读取超时 10s；空闲连接超时 120s；事件队列上限 256（超限丢弃最旧）避免慢客户端拖垮内存。
- **稳定性**：客户端断开/发送非法帧只关闭该连接，不影响 Daemon；IPC 线程不阻塞输入映射线程（共享互斥锁仅保护内存状态与快速 uinput 写入）。

## 4. 指令列表

| 指令 | data | 说明 |
| --- | --- | --- |
| `PING` | `{}` | 返回 `{pong, version, daemonVersion}` |
| `HEARTBEAT` | `{}` | 刷新会话租约 `lastHeartbeatNs`，返回 `{leaseMs, mappingActive}` |
| `GET_STATUS` | `{}` | 返回 `DaemonStatus`（见下） |
| `LIST_DEVICES` | `{}` | 返回 `{devices:[ControllerDevice], selectedDevice, activeDevice}` |
| `START_MAPPING` | `{observe?:bool, exclusive?:bool, leaseMs?:int}` | 启动映射或观察模式；失败返回明确错误码 |
| `STOP_MAPPING` | `{}` | 停止映射并释放全部输出 |
| `EMERGENCY_STOP` | `{}` | 紧急停止（同上，带紧急标记与事件） |
| `SELECT_DEVICE` | `{groupId:string}` | 选择活动手柄 |
| `LOAD_PROFILE` | `{profile:object}` 或 `{profileJson:string}` | 校验并加载配置（热更新，先校验后 reset） |
| `SAVE_PROFILE` | 同上 | 加载并保存到 `<stateDir>/current_profile.json` |
| `UPDATE_MAPPING` | 同上 | 等价于 `LOAD_PROFILE` |
| `SET_SENSITIVITY` | `{value:number}` | 实时更新灵敏度（需已加载配置） |
| `SET_DEADZONE` | `{value:number}` | 实时更新死区 |
| `START_CALIBRATION` | `{}` | 开始摇杆中心校准（需映射或测试运行中） |
| `STOP_CALIBRATION` | `{}` | 结束校准，返回 `{calibration:{axis:{centerOffset,scale,invert}}}` |
| `GET_DIAGNOSTICS` | `{}` | 返回系统/设备/uinput/Socket/daemon 诊断 JSON |
| `GET_LOGS` | `{limit?:1..500}` | 返回最近日志 `{entries:[{timestampNs,level,module,message,formatted}]}` |
| `GET_INPUT_STATE` | `{}` | 返回实时输入快照 + 最近 30 条原始事件 |
| `GET_RAW_EVENTS` | `{limit?:1..200}` | 返回最近原始 evdev 事件 |
| `SUBSCRIBE_EVENTS` | `{}` | 订阅事件推送（由 SocketServer 处理） |
| `UNSUBSCRIBE_EVENTS` | `{}` | 取消订阅 |
| `SHUTDOWN` | `{}` | 停止映射并安全退出 Daemon |

## 5. 状态推送事件

| 事件 | data |
| --- | --- |
| `DEVICE_CONNECTED` | `ControllerDevice` JSON |
| `DEVICE_DISCONNECTED` | `{groupId}` |
| `MAPPING_STARTED` | `DaemonStatus` |
| `MAPPING_STOPPED` | `{reason, emergency}` |
| `PROFILE_CHANGED` | `{profileId, name}` |
| `INPUT_STATE_CHANGED` | 输入快照（buttons/axes/leftTrigger/rightTrigger/hatX/hatY/timestampNs/mappingActive/observeOnly/calibrating），限频 20Hz |
| `ENGINE_ERROR` | `{code, message}` |
| `DIAGNOSTIC_UPDATED` | 诊断对象（保留事件名） |

## 6. 关键结构

`DaemonStatus`：
```json
{
  "daemonVersion": "0.2", "protocolVersion": 1, "running": true,
  "mappingActive": true, "observeOnly": false, "exclusive": false,
  "profileLoaded": true, "profileId": "desktop_control", "profileName": "桌面控制",
  "selectedDevice": "ctrl-...", "activeDevice": "ctrl-...", "activeDeviceName": "Xiaomi Joystick",
  "deviceCount": 1, "uinput": {"keyboard": true, "mouse": true},
  "socketName": "joybridge-daemon-v1", "connectedClients": 1,
  "leaseMs": 10000, "uptimeMs": 123456, "heldKeys": 0, "heldMouseButtons": 0,
  "lastError": null
}
```

`ControllerDevice`：`groupId, name, busType, transport(usb/bluetooth/virtual/unknown), vendorId, productId, phys, uniq, primaryPath, connected, isActive, isSelected, nodes[{path,name,phys,uniq,busType,vendorId,productId,version,capabilityFingerprint,buttons,absAxes[{code,name,min,max,value,flat}]}], buttons[], absAxes[]`。

`RawEvent`：`{timestampNs, type, typeName, code, codeName, value}`（timestampNs 为 Daemon 单调时钟）。

## 7. 会话租约与 Watchdog

- `START_MAPPING` 时记录 `lastHeartbeatNs` 与 `leaseMs`（默认 10s，可配 1–60s）。
- Android 前台服务每 2 秒发送 `HEARTBEAT`。
- Mapping 线程每次 timer tick 检查 `now - lastHeartbeatNs > leaseMs`：超时则安全停止映射（释放所有输出、取消独占、关闭设备），推送 `MAPPING_STOPPED` 与 `ENGINE_ERROR{code:"TIMEOUT"}`，Daemon 保持运行并允许重连。
- 观察模式（手柄测试）同样受租约保护，避免应用消失后持续占用设备。

## 8. Native 调试客户端

`tests/native/joybridge-ctl.cpp` 提供命令行控制：`ping/status/devices/diagnostics/logs/load-profile/start/stop/emergency-stop/shutdown/select-device/set-sensitivity/set-deadzone/calibrate/listen/raw`，用于无 APK 环境下的集成验证。

## 9. 输入隔离状态与诊断指令（2026-12-20，协议版本仍为 1，向后兼容扩展）

### 9.1 `DaemonStatus` 新增字段

```json
{
  "mappingActive": true,
  "observeOnly": false,
  "exclusive": true,
  "mappingState": "RUNNING",
  "inputIsolation": {
    "mode": "EXCLUSIVE",
    "state": "ACTIVE",
    "controllerGroupId": "ctrl-ab233e5559c3ae3f",
    "requiredNodes": 1,
    "grabbedNodes": 1,
    "failedNodes": [],
    "nodes": [
      { "path": "/dev/input/event5", "name": "Xiaomi Joystick", "required": true,
        "grabbed": true, "state": "GRABBED", "errno": 0, "error": "" }
    ]
  }
}
```

- `mappingState`: `STOPPED` / `STARTING` / `RUNNING` / `STOPPING` / `FAILED`。
- `inputIsolation.state`: `IDLE` / `DISCOVERING` / `OPENING` / `GRABBING` / `ACTIVE` / `FAILED` / `RELEASING`。
- `inputIsolation.mode`: `EXCLUSIVE`（普通映射）/ `OBSERVE`（手柄测试观察模式）。
- `failedNodes[]`: `{path, name, errno, error, state}`；失败启动后即使映射未运行也会保留最近一次失败详情（`mappingState="FAILED"`）。
- 节点 `state`: `NOT_ATTEMPTED` / `OPENED` / `GRABBED` / `FAILED` / `ROLLED_BACK` / `OBSERVE`。

### 9.2 `START_MAPPING` 行为变更

- `observe` 不为 true 时**始终独占**：即使请求携带 `exclusive=false` 也不会降级为非独占模式。
- 独占失败响应（`ok=false`）的 `data` 包含 `errorCode`、`errorMessage`、`mappingState:"FAILED"`、`inputIsolation`（含 `failedNodes`），错误码：

| 错误码 | 含义 |
| --- | --- |
| `EXCLUSIVE_INPUT_FAILED` | 独占整体失败（含数量一致性防御检查） |
| `CONTROLLER_GROUP_NOT_FOUND` | 未找到目标手柄控制器组 / 组内无可独占节点 |
| `INPUT_NODE_OPEN_FAILED` | 某个输入节点打开失败（含路径、errno） |
| `INPUT_NODE_GRAB_FAILED` | 某个输入节点 EVIOCGRAB 失败（如 EBUSY），已回滚 |
| `INPUT_NODE_DISCONNECTED` | 映射运行中手柄/输入节点断开，已安全停止 |
| `INPUT_GROUP_CHANGED` | 活动手柄输入节点集合变化且重建独占失败 |
| `PARTIAL_GRAB_ROLLBACK` | 部分独占失败并已回滚（保留错误码） |

### 9.3 新增指令

| 指令 | data | 返回 |
| --- | --- | --- |
| `GET_INPUT_GROUPS` | `{}` | `{groups:[ControllerGroup(含 nodes/relatedNodes/sysfsParent)], nodes:[InputNodeAudit], isolation, mappingState, mappingActive, observeOnly, activeDevice, selectedDevice}` |
| `START_INPUT_CAPTURE` | `{groupId?:string, durationMs?:100..60000}` | `{groupId, active:true, startedNs, nodeCounts:{path:count}}`；未指定 groupId 时默认活动/已选/首个控制器组；非映射状态下独立打开该组全部节点（含 relatedNodes）且不独占 |
| `STOP_INPUT_CAPTURE` | `{}` | `{groupId, active:false, startedNs, nodeCounts, events:[RawEvent]}` |
| `GET_INPUT_CAPTURE` | `{}` | 当前捕获结果或最近一次捕获结果 |

`InputNodeAudit` 字段：`eventPath, deviceName, busType, busTypeCode, vendorId(hex), productId(hex), phys, uniq, sysfsPath, sysfsParent, eventTypes[], keyCapabilities[], absCapabilities[], gamepadCandidate, controllerGroupId, selectedForGrab, grabState(NOT_ACTIVE/NOT_GRABBED/GRABBED/FAILED/NOT_ATTEMPTED/ROLLED_BACK/OBSERVE/EXCLUDED_VIRTUAL), isVirtual, isJoyBridgeVirtual`。

`GET_DIAGNOSTICS` 额外返回 `inputAudit`（同 `nodes` 审计数组）与 `inputGroups`。`RawEvent` 额外包含 `devicePath / deviceName / groupId`。`GET_RAW_EVENTS`、`GET_INPUT_STATE` 同样返回带来源信息的原始事件。

## 10. Android 原生按键相关数据（2026-12-20，协议版本仍为 1，无新增指令）

- `INPUT_STATE_CHANGED` / `GET_INPUT_STATE` 的 `buttons` 映射包含实体设备发出的 Android 原生按键（键名为 `ANDROID_BACK`、`ANDROID_MENU`、`ANDROID_HOME`、`ANDROID_VOLUME_UP`、`ANDROID_VOLUME_DOWN`、`ANDROID_POWER`、`ANDROID_SEARCH` 等），手柄测试页与映射编辑器捕获功能直接使用该状态。
- `RawEvent` 的 `codeName` 对 `EV_KEY` 返回标准名（手柄按钮 `A/B/...`、Android 原生按键如 `BACK/MENU/HOMEPAGE/VOLUMEUP/VOLUMEDOWN/POWER/SEARCH/APPSELECT/VOICECOMMAND`、普通键名 `SPACE` 等）。
- `GET_STATUS` / `GET_DIAGNOSTICS` 无字段变更；配置热更新（`LOAD_PROFILE` / `SAVE_PROFILE` / `UPDATE_MAPPING`）支持 `android_key` 来源、`short_press` 模式与 `ANDROID_*` / `KEYCODE_*` 动作键名，校验错误通过 `CONFIG_INVALID` 返回中文原因。

## 11. 后台运行、心跳会话与恢复（2026-12-20，协议版本仍为 1，无新增指令）

### 11.1 `START_MAPPING` 新增可选字段

```json
{
  "observe": false,
  "exclusive": true,
  "leaseMs": 45000,
  "sessionId": "uuid",
  "heartbeatType": "SERVICE_OWNER"
}
```

- `leaseMs` 由 Daemon 限制在 `[1000, 120000]`，`DaemonOptions.leaseMs` 默认 `45000`；
- `sessionId` 为空时 Daemon 生成 `legacy-<n>` 会话并进入 legacy 兼容模式（仅用于 `joybridge-ctl` 调试；正式 App 始终传 UUID）；
- 若当前已有活动映射且 `!observe && !observeOnly && sessionId == 当前 sessionId`：**幂等成功**，不重复创建 uinput/不重复 EVIOCGRAB，只刷新该会话租约并返回当前状态；
- 其他已有映射场景返回 `INVALID_STATE`（“映射已在运行中”）。

### 11.2 `HEARTBEAT` 请求/响应

请求：

```json
{ "sessionId": "uuid", "sequence": 12, "heartbeatType": "SERVICE_OWNER", "resetSequence": false }
```

- `sequence`：同一会话内严格递增；`resetSequence=true`（新 Service 实例恢复同一会话的首跳）允许重置序号基准；
- 成功且存在活动会话：

```json
{
  "accepted": true,
  "sessionId": "uuid",
  "leaseMs": 45000,
  "leaseRemainingMs": 44900,
  "mappingActive": true,
  "mappingState": "RUNNING",
  "heartbeatSequence": 12,
  "serverBootTimeMs": 10047575
}
```

- 当前无活动映射：`ok=true`，`accepted=false`、`mappingActive=false`、`leaseMs=0`、`leaseRemainingMs=0`、`sessionId=null`（不刷新任何租约，客户端按失败处理以触发恢复）；
- 会话缺失/不匹配：`ok=false`，`error.code="MAPPING_SESSION_EXPIRED"`；
- 序号未递增且未重置：`ok=false`，`error.code="HEARTBEAT_OUT_OF_ORDER"`；
- 被拒绝的心跳不会刷新 `lastHeartbeatNs_`，只累加 `heartbeatRejectedCount`；
- 租约计时使用 `CLOCK_BOOTTIME`（跨深度休眠）。

### 11.3 `GET_STATUS` / `GET_DIAGNOSTICS.daemon` 新增字段

`leaseRemainingMs`、`sessionId`、`heartbeatType`、`heartbeatAcceptedCount`、`heartbeatRejectedCount`、`lastHeartbeatAgeMs`、`heartbeatSequence`、`lastStopReason`、`lastStopCode`、`serverBootTimeMs`；`leaseMs` 反映当前会话实际租约（未映射为 0）；`uptimeMs` 基于 `CLOCK_BOOTTIME`。

### 11.4 `MAPPING_STOPPED` 事件新增 `code`

```json
{ "reason": "Daemon 心跳租约超时，映射已安全停止", "emergency": false, "code": "DAEMON_HEARTBEAT_TIMEOUT" }
```

`code` 取值：`USER_STOP`、`EMERGENCY_STOP`、`SHUTDOWN`、`DAEMON_HEARTBEAT_TIMEOUT`、`INPUT_NODE_DISCONNECTED`、`INPUT_GROUP_CHANGED`、`EXCLUSIVE_INPUT_FAILED`、`PARTIAL_GRAB_ROLLBACK` 等；心跳租约超时同时推送 `ENGINE_ERROR { "code": "DAEMON_HEARTBEAT_TIMEOUT" }`（旧 `TIMEOUT` 中文映射保留兼容）。

### 11.5 新增错误码

`MAPPING_SESSION_EXPIRED`、`HEARTBEAT_OUT_OF_ORDER`、`DAEMON_HEARTBEAT_TIMEOUT`、`MAPPING_NOT_ACTIVE`（Android 侧）；Daemon 单实例锁冲突返回 `DAEMON_START_FAILED`。

### 11.6 单实例保护

Daemon 启动时在 `<stateDir>/daemon.lock` 获取 `flock(LOCK_EX | LOCK_NB)` 排他锁；已有实例时 `init` 失败并退出，不会重复创建同名虚拟设备或重复映射设备组。
