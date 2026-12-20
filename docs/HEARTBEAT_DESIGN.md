# JoyBridge 心跳与会话租约设计

> 相关文档：[BACKGROUND_EXECUTION_AUDIT.md](BACKGROUND_EXECUTION_AUDIT.md)、[BACKGROUND_EXECUTION.md](BACKGROUND_EXECUTION.md)、[RECOVERY_STRATEGY.md](RECOVERY_STRATEGY.md)、[IPC_PROTOCOL.md](IPC_PROTOCOL.md)

## 1. HeartbeatOwner

```text
Heartbeat Owner = MappingService（独立 ServiceScope）
```

- 只有 `MappingService` 创建并启动 `HeartbeatManager`；UI（Activity / ViewModel / Compose）没有任何心跳入口；
- `HeartbeatManager` 使用 Service 的 `serviceScope`（`SupervisorJob + Dispatchers.IO`），不受 Activity 销毁、ViewModel 销毁、Compose 重组、`WhileSubscribed` 订阅者数量影响；
- 重复启动保护：`start()` 在已有活动 Job 时返回 `null`，同一时间只存在一个心跳循环；
- 心跳失败不会杀死其他后台任务；不会伪造成功心跳。

## 2. 参数

| 参数 | 值 | 说明 |
| --- | --- | --- |
| 心跳间隔 `HEARTBEAT_INTERVAL_MS` | 5000 ms | Service 每 5 秒发送一次带 sessionId 的 `HEARTBEAT` |
| Daemon 租约 `DAEMON_LEASE_MS` | 45000 ms | 3 个心跳周期内允许短暂卡顿/重连；不改为数分钟或无限期 |
| 心跳超时 `HEARTBEAT_TIMEOUT_MS` | 45000 ms | 距最近一次成功心跳超过 45 秒判定租约过期（`DAEMON_HEARTBEAT_TIMEOUT`） |
| 重连退避 `RECONNECT_DELAYS_MS` | 1000 / 2000 / 4000 / 8000 / 10000 ms | 普通 Socket 错误持续按指数退避重连 |
| 完整重启限额 | 5 分钟内最多 3 次 | 仅对 Daemon 退出/映射已停止的完整重启计数；超限 `AUTO_RECOVERY_FAILED` |
| 心跳类型 `HEARTBEAT_TYPE` | `SERVICE_OWNER` | 记录在 Daemon 状态中，表明归属 Service |

Native 侧 `HeartbeatLease` 对 `leaseMs` 做 `[1000, 120000]` 限制，`DaemonOptions.leaseMs` 默认 45000。

## 3. 心跳循环

```text
serviceScope.launch {
  while (isActive) {
    seq = ++sequence
    reset = firstHeartbeatAfterStart（新 Service 实例首跳为 true）
    sentAt = elapsedRealtime()
    发送 HEARTBEAT { sessionId, sequence, heartbeatType, resetSequence }
    ├─ 成功且 accepted=true：
    │    successCount++；consecutiveFailures=0；
    │    lastSuccessAt=now；lastLatency=now-sentAt；
    │    更新 daemonLeaseRemainingMs / daemonMappingActive；
    │    state=HEALTHY
    ├─ 成功但 accepted=false（Daemon 无活动映射）：
    │    记为失败 MAPPING_NOT_ACTIVE（不更新 lastSuccessAt）
    └─ 失败（IPC_FAILED / TIMEOUT / MAPPING_SESSION_EXPIRED / HEARTBEAT_OUT_OF_ORDER …）：
         failureCount++；consecutiveFailures++；
         第 1 次失败 → DEGRADED；连续 ≥2 次 → RECONNECTING；
         onFailure → Service 触发 DaemonRecoveryManager
    delay(intervalMs)
  }
}
```

- 只有真实收到 `accepted=true` 的 IPC 响应才更新 `lastSuccessAt` / `successCount` / 租约信息；
- 心跳超时（`DaemonClient` 1.5s 超时）时主动 `disconnect()`，避免半开连接继续堆积请求，由恢复流程干净重连；
- 当前无活动映射时 Daemon 对 `HEARTBEAT` 返回 `accepted=false` 且不刷新任何租约；
- 心跳失败不会直接停止心跳循环（除不可恢复失败时 `markFailed`），恢复成功后下一跳自动回到 `HEALTHY`。

## 4. 会话 ID、序号与归属校验

### 4.1 会话标识

- 每次用户开始映射（或完整恢复重启映射）生成独立 `sessionId = UUID`；
- 开始映射前写入 `MappingSessionStore`；Daemon 在 `START_MAPPING` 中记录为当前活动会话；
- 观察模式（手柄测试）也使用独立 sessionId 与心跳，但不写入会话存储、不获取 WakeLock。

### 4.2 Daemon 侧 `HeartbeatLease` 状态机

`app/src/main/cpp/daemon/HeartbeatLease.{h,cpp}` 为纯逻辑状态机（可单元测试），规则：

| 请求 | 条件 | 结果 | 是否刷新租约 |
| --- | --- | --- | --- |
| `beginSession(requestedId, leaseMs, now)` | 新映射会话 | 记录 sessionId、leaseMs（clamp）、lastHeartbeat=now、序号清零 | — |
| `heartbeat(sessionId, sequence, resetSequence, type, now)` | 无活动会话 | `NotActive` → 响应 `accepted=false` | 否 |
| 同上 | 非 legacy 会话且 `sessionId` 缺失 | `InvalidSession` → `MAPPING_SESSION_EXPIRED` | 否 |
| 同上 | `sessionId` 与当前会话不匹配（旧会话/其他客户端） | `StaleSession` → `MAPPING_SESSION_EXPIRED` | 否 |
| 同上 | legacy 会话（`START_MAPPING` 未带 sessionId）且提供了其他 sessionId | `StaleSession` → `MAPPING_SESSION_EXPIRED` | 否 |
| 同上 | `sequence > 0` 且 `sequence <= lastSequence` 且未 `resetSequence` | `OutOfOrder` → `HEARTBEAT_OUT_OF_ORDER` | 否 |
| 同上 | 新 Service 实例恢复同一会话，`resetSequence=true` 且 `sequence>0` | 接受并重置序号基准 | 是 |
| 同上 | 其余合法请求 | `Accepted` | 是 |

- 被拒绝的心跳只累加 `rejectedCount`，**绝不刷新** `lastHeartbeatNs_`；
- legacy 模式仅用于兼容 `joybridge-ctl` 等未传 sessionId 的调试客户端；正式 App 始终携带 sessionId；
- `resetSequence` 解决「Service 进程被回收后以同一会话恢复，但本地序号从 1 重新开始」的问题；旧连接重放（无 resetSequence 的旧序号）仍被拒绝；
- 同一会话重复 `START_MAPPING`（Service 重连后幂等调用）不会重复创建 uinput 或重复 EVIOCGRAB，只刷新该会话租约并返回当前状态；不同会话/其他模式返回 `INVALID_STATE`；
- 单实例保护：抽象 Socket 名称唯一 + `stateDir/daemon.lock` 上 `flock(LOCK_EX|LOCK_NB)`，防止不同 Socket 名称下出现双 Daemon 重复创建虚拟设备或重复映射同一设备组。

### 4.3 防双 Owner

- 只有 Service 知道并持久化 `sessionId`；UI 不发送心跳；
- 旧服务实例/旧 Socket 若发送不同 sessionId 或旧序号，会被 Daemon 拒绝；
- 服务重建时先 `GET_STATUS` 校验 `sessionId` 与 `mappingActive`，匹配才接管心跳；不匹配则报 `MAPPING_SESSION_EXPIRED` 并拒绝劫持。

## 5. 统一时间基准

| 位置 | 时钟 | 用途 |
| --- | --- | --- |
| Native `common/Time.h: nowNs()` | `CLOCK_MONOTONIC` | 输入节流、长按/短按、鼠标速度、映射引擎 tick 等不跨休眠短周期计时 |
| Native `common/Time.h: boottimeNs()` | `CLOCK_BOOTTIME` | Daemon 心跳租约 `lastHeartbeatNs_`/超时、Daemon 运行时长 `uptimeMs`、`serverBootTimeMs` |
| Android `SystemClock.elapsedRealtime()` | 开机单调时间 | Service 运行时长、心跳延迟、最后成功年龄、恢复退避窗口、WakeLock 持有时长 |

- 不使用可能被用户/网络修改的墙上时钟（`System.currentTimeMillis()` / `CLOCK_REALTIME`）计算超时；
- Android 与 Native 时间戳**不直接互相比较**：Android 只看心跳响应中的相对剩余时间（`leaseRemainingMs`）与本地 `elapsedRealtime` 差值；Native 只使用自己的 `CLOCK_BOOTTIME`；
- `CLOCK_BOOTTIME` 包含深度休眠时间：即使设备在无 WakeLock 情况下休眠，租约仍会按真实经过时间到期并安全停止，不会出现「休眠后租约永不过期」。

## 6. 心跳健康状态与指标

### 6.1 状态

```text
IDLE ──start──▶ HEALTHY ──1 次失败──▶ DEGRADED ──连续失败──▶ RECONNECTING
                    ▲                                            │
                    │              恢复成功（真实心跳 accepted）   │
                    └────────────────────────────────────────────┘
RECONNECTING/RECOVERING ──不可恢复失败──▶ FAILED（markFailed）
```

- `HEALTHY`：最近一次心跳真实成功；
- `DEGRADED`：单次失败（不更新成功时间）；
- `RECONNECTING`：连续失败 ≥2；
- `RECOVERING`：恢复流程进行中（`HeartbeatManager.markRecovering()` 或服务状态机 `RECOVERING`）；
- `FAILED`：不可恢复失败或租约实际超时（`markFailed` / 看门狗）；
- `IDLE`：未启动或已停止。

### 6.2 指标（`HeartbeatDiagnostics`）

`owner`、`state`、`sessionId`、`intervalMs`、`timeoutMs`、`sequence`、`successCount`、`failureCount`、`consecutiveFailureCount`、`lastSentAtElapsedMs`、`lastSuccessAtElapsedMs`、`lastSuccessAgeMs`、`lastLatencyMs`、`lastErrorCode`、`lastErrorMessage`、`daemonLeaseRemainingMs`（按本地时间衰减估算）、`daemonMappingActive`、`lastAckSequence`。

Daemon 侧同时暴露：`sessionId`、`heartbeatType`、`leaseMs`、`leaseRemainingMs`、`heartbeatAcceptedCount`、`heartbeatRejectedCount`、`lastHeartbeatAgeMs`、`heartbeatSequence`、`lastStopReason`、`lastStopCode`、`serverBootTimeMs`。

## 7. IPC 协议增量（协议版本仍为 1，向后兼容）

### `START_MAPPING` 请求

```json
{ "observe": false, "exclusive": true, "leaseMs": 45000,
  "sessionId": "uuid", "heartbeatType": "SERVICE_OWNER" }
```

### `HEARTBEAT` 请求

```json
{ "sessionId": "uuid", "sequence": 12, "heartbeatType": "SERVICE_OWNER", "resetSequence": false }
```

### `HEARTBEAT` 成功响应

```json
{ "accepted": true, "sessionId": "uuid", "leaseMs": 45000, "leaseRemainingMs": 44900,
  "mappingActive": true, "mappingState": "RUNNING", "heartbeatSequence": 12,
  "serverBootTimeMs": 10047575 }
```

未映射时返回 `accepted=false`、`mappingActive=false`、`leaseRemainingMs=0`。会话/序号错误返回失败：

- `MAPPING_SESSION_EXPIRED`：缺少/不匹配 sessionId；
- `HEARTBEAT_OUT_OF_ORDER`：序号未递增且未声明重置。

### `GET_STATUS` 新增字段

`leaseRemainingMs`、`sessionId`、`heartbeatType`、`heartbeatAcceptedCount`、`heartbeatRejectedCount`、`lastHeartbeatAgeMs`、`heartbeatSequence`、`lastStopReason`、`lastStopCode`、`serverBootTimeMs`。

### `MAPPING_STOPPED` 事件

新增 `code` 字段：`USER_STOP`、`EMERGENCY_STOP`、`SHUTDOWN`、`DAEMON_HEARTBEAT_TIMEOUT`、`INPUT_NODE_DISCONNECTED`、`INPUT_GROUP_CHANGED` 等；`ENGINE_ERROR` 心跳超时错误码由 `TIMEOUT` 细化为 `DAEMON_HEARTBEAT_TIMEOUT`（Android `ErrorMessages` 同时保留 `TIMEOUT` 映射）。

## 8. 为什么不是「把租约延长到几分钟」

- 租约是安全机制：应用进程死亡后必须在一段有限时间内释放虚拟键鼠与 EVIOCGRAB，否则按键可能卡住、手柄无法恢复原生输入；
- 原故障根因是心跳在后台/熄屏/断开后**停发**且不重连，单纯延长租约只会延迟故障并放大安全风险；
- 本次通过「Service 单一 Owner + 5s 心跳 + 45s 租约 + BOOTTIME + 会话校验 + WakeLock + 自动重连/恢复」解决根因，租约仍保持 45 秒量级。

## 9. 测试覆盖

- Native `test_heartbeat_lease`（8 测试 / 72 断言）：会话开始/刷新、错误/缺失 sessionId 拒绝、序号递增/重置/乱序拒绝、legacy 兼容、lease clamp、结束清理、边界超时、BOOTTIME 可用性；
- Kotlin `HeartbeatOwnerTest`（6 测试）：单 Owner 重复启动保护、SERVICE_OWNER 心跳、失败降级/重连/恢复且不伪造成功、accepted=false 计失败、租约到期与剩余时间估算、markFailed/新会话重置序号、RECOVERING 可观测；
- Kotlin `DaemonRecoveryManagerTest`、`BackgroundModelsTest` 覆盖协议字段解析与错误码中文提示。
