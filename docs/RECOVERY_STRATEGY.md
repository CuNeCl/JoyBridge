# JoyBridge 恢复策略与状态机

> 相关文档：[BACKGROUND_EXECUTION.md](BACKGROUND_EXECUTION.md)、[HEARTBEAT_DESIGN.md](HEARTBEAT_DESIGN.md)、[BACKGROUND_EXECUTION_AUDIT.md](BACKGROUND_EXECUTION_AUDIT.md)

## 1. 用户意图、会话与真实状态分离

| 层次 | 存储/来源 | 说明 |
| --- | --- | --- |
| 用户意图 | `MappingSessionStore.wasMappingActive`、`SettingsRepository.autoResumeOnServiceRestart`、`screenOffKeepAlive`、`backgroundMappingEnabled` | 用户明确启动/停止映射、开关设置 |
| 最近使用配置 | `MappingSessionStore.profileId` / `controllerGroupId` | 恢复时用于重新加载配置与校验目标手柄 |
| 当前映射会话 | `MappingSessionStore.sessionId`、Daemon `HeartbeatLease.sessionId` | 会话归属校验与序号基准 |
| 真实运行状态 | **始终以 IPC `GET_STATUS` 查询 Daemon 为准** | 文件里写着 `RUNNING` 不代表映射仍在运行 |

`MappingSessionStore` 文件：`files/mapping_session.json`，原子写入（临时文件 + `Files.move`），损坏/缺失安全回退默认值；单进程使用，不涉及 DataStore 多进程问题。

## 2. 状态机

文件：`app/src/main/java/com/joybridge/service/ServiceLifecycleManager.kt`（`ServiceState` + `MappingServiceStateMachine`）

```text
STOPPED
   │
   ▼
STARTING
   │
   ▼
FOREGROUND_ACTIVE
   │
   ├──▶ ROOT_INITIALIZING ──▶ DAEMON_CONNECTING ──▶ MAPPING_ACTIVE
   │                                                   │
   │                         ┌─────────────────────────┼─────────────────────────┐
   │                         ▼                         ▼                         ▼
   │                  BACKGROUND_RUNNING       SCREEN_OFF_ACTIVE          CONNECTION_ERROR
   │                         │                         │                         │
   │                         └───────────┬─────────────┘                         ▼
   │                                     │                                RECONNECTING
   │                                     │                                 │        │
   │                                     │                         成功 ◀──┘        ▼
   │                                     │                                     RECOVERING
   │                                     │                                      │        │
   │                                     │                             成功 ◀───┘        ▼
   │                                     ▼                                          FAILED
   └──────────────────────────────▶ STOPPED ◀──────────────────────────────────────────┘
```

- 所有切换由内部锁串行化；`transition()` 记录最近 50 次切换历史（状态、前态、原因、`elapsedRealtime` 时间戳）；
- 非法切换仍会落地（避免服务卡死在旧状态），但累加 `invalidTransitionCount` 供测试/诊断发现；合法路径（含恢复、停止、失败、重试）不产生非法计数；
- `BACKGROUND_RUNNING` / `SCREEN_OFF_ACTIVE` 由真实条件派生：`!interactive → SCREEN_OFF_ACTIVE`；`interactive && !uiVisible → BACKGROUND_RUNNING`；`uiVisible → MAPPING_ACTIVE`；
- 状态可观测：`BackgroundStatusRepository.serviceState` 与 `service.state`，通知与设置页/诊断页同步展示。

### 2.1 状态切换约束

- 多次 START：`workMutex` 串行化 + `hasActiveSession()` 检查，已有活动会话/恢复中直接忽略，不产生第二个服务实例或第二个心跳循环；
- 多次 STOP：无活动会话时安全收尾，`stopSelf` 幂等；
- UI 不能直接修改后台核心状态：只能通过 Intent 指令请求，Service 是唯一写入者；
- Daemon 真实状态优先于缓存状态；
- 异常退出必须进入明确 `FAILED` 状态（附错误码、消息、时间戳、恢复结果）并释放 WakeLock、停止心跳、清理会话。

## 3. DaemonRecoveryManager

文件：`app/src/main/java/com/joybridge/service/DaemonRecoveryManager.kt`

### 3.1 触发

- `HeartbeatManager.onFailure`（IPC_FAILED / TIMEOUT / MAPPING_NOT_ACTIVE / MAPPING_SESSION_EXPIRED / HEARTBEAT_OUT_OF_ORDER 等）；
- 连接监控发现 Daemon 映射在非本服务停止的情况下结束（`MAPPING_STOPPED` 事件 / `ENGINE_ERROR` / 设备断开 / 周期 `GET_STATUS`）；
- `START_STICKY` 重建（`ACTION_RESTORE`）。

同一时间只允许一个 `recoveryJob`；用户停止/紧急停止会取消恢复任务。

### 3.2 算法

```text
recover(request) 循环（attempt = 1,2,3...）：
  if isSocketReachable():
      status = queryStatus()
      if status.mappingActive:
          if status.sessionId == request.sessionId:
              reconnectCount++ → ResumedExistingSession(status)   // 只恢复心跳
          else:
              Failed(MAPPING_SESSION_EXPIRED)                     // 不劫持其他会话
      else:
          fullRestart(request, "DAEMON_MAPPING_STOPPED")          // 可达但映射已停止
  else:
      if !isRootAvailable():
          Failed(ROOT_SESSION_FAILED)                             // 不假装成功
      if !isDaemonProcessRunning():
          fullRestart(request, "DAEMON_PROCESS_EXITED")
      else:
          reconnectCount++ → 指数退避后重试（Socket 短暂错误）
  每次重试前 delay(reconnectDelaysMs[min(delayIndex, last)])
```

### 3.3 指数退避

`1s → 2s → 4s → 8s → 10s → 10s ...`（`BackgroundConfig.RECONNECT_DELAYS_MS`）。普通 Socket 短暂错误不限制总次数，但每次都有 `reconnectCount` 指标与通知状态；用户可随时停止映射或服务重建会取消循环。

### 3.4 原会话仍在映射：只恢复心跳

重连后先 `GET_STATUS`：

1. `status.mappingActive == true && status.sessionId == request.sessionId`；
2. 不调用 `START_MAPPING`，不重启 Daemon，不重复创建 uinput，不重新 EVIOCGRAB；
3. 若心跳 Job 仍在运行，下一跳真实心跳成功后自动回到 `HEALTHY`；若心跳已停止（如服务重建路径），以原 sessionId 启动心跳并声明 `resetSequence=true`；
4. 更新会话 `controllerGroupId/profileId`、重新确认 `mappingConfirmed`、重新同步 WakeLock（若丢失）、更新通知为正常状态。

### 3.5 完整恢复（Daemon 退出 / 映射已停止）

前置检查：

- 自动恢复开关（`request.autoResume` 且当前设置开启）：关闭 → `Failed(MAPPING_SESSION_EXPIRED)`，不重启；
- Root 可用：不可用 → `Failed(ROOT_SESSION_FAILED)`；
- 5 分钟窗口限额：`fullRestartTimestamps` 只保留最近 5 分钟记录，达到 3 次 → `Failed(AUTO_RECOVERY_FAILED)`，保留错误、停止自动重启、通知用户手动重试；
- 记录本次尝试（`restartCount++`、窗口计数）。

执行：

1. `ensureDaemonRunning()`：先探测现有 Daemon，仅当不可达时才部署/启动（不会重复启动）；失败记录 `DAEMON_PROCESS_EXITED` 并按退避重试（消耗限额）；
2. 重新加载配置：失败 → `Failed(CONFIG_INVALID)`；
3. 生成新 `sessionId`，调用 `START_MAPPING(lease=45s)`：
   - 成功 → `RestartedMapping(status, newSessionId)`：更新会话存储、停止旧心跳并以新会话启动心跳、确认独占 ACTIVE、重新获取 WakeLock；
   - 失败分类：

| Daemon 错误码 | 恢复结果 | 是否重试 |
| --- | --- | --- |
| `CONTROLLER_GROUP_NOT_FOUND` / `DEVICE_NOT_FOUND` / `DEVICE_OPEN_FAILED` | `Failed(CONTROLLER_DISCONNECTED)` | 否（设备不存在不无限重试） |
| `EXCLUSIVE_INPUT_FAILED` / `INPUT_NODE_GRAB_FAILED` / `PARTIAL_GRAB_ROLLBACK` / `INPUT_NODE_OPEN_FAILED` / `INPUT_GROUP_CHANGED` / `DEVICE_GRAB_FAILED` | `Failed(EXCLUSIVE_INPUT_FAILED)` | 否（独占失败不无限重试，保留失败节点） |
| `CONFIG_INVALID` | `Failed(CONFIG_INVALID)` | 否 |
| 其他 | `Failed(AUTO_RECOVERY_FAILED)` | 否 |

### 3.6 恢复诊断（`RecoveryDiagnostics`）

`reconnectCount`、`restartCount`、`restartsInWindow`、`maxFullRestarts`（3）、`restartWindowMs`（300000）、`reconnectDelaysMs`、`lastOutcome`（`RESUMED_EXISTING_SESSION` / `RESTARTED_MAPPING` / `FAILED` / `CANCELLED`）、`lastErrorCode`、`lastErrorMessage`、`lastAttemptAtElapsedMs`。

## 4. 进程被回收后的恢复流程

```text
系统回收应用进程（非 force-stop）
  → START_STICKY 重建 MappingService（intent == null → ACTION_RESTORE）
  → onCreate 立即 startForeground（RECOVERING/STARTING 通知）
  → 读取 MappingSessionStore；serviceRestartCount++
  → wasMappingActive=false 或 sessionId 为空 → 直接安全退出
  → 自动恢复关闭 → 清理会话、记录 MAPPING_SESSION_EXPIRED、退出
  → ROOT_INITIALIZING 校验 Root（失败 → FAILED(ROOT_SESSION_FAILED)）
  → RECOVERING 启动 DaemonRecoveryManager：
        Daemon 仍在运行且 sessionId 相同 → 只恢复心跳（不重复 START_MAPPING / 不重复 uinput / 不重复独占）
        Daemon 已退出或会话已超时 → 完整重启并新建会话（计入 5 分钟 3 次限额）
  → 更新 WakeLock（旧进程 WakeLock 已被系统释放，必须重新验证条件并获取）
  → 更新通知为真实状态
```

- 旧 Service 进程死亡后其 `PARTIAL_WAKE_LOCK` 会被系统释放；新 Service 必须重新验证并获取；
- 旧进程遗留的 Socket 连接由 Daemon 侧 `poll` 检测 HUP 关闭；新连接使用新 sessionId/序号规则，不会污染状态。

## 5. 用户强制停止与系统限制

- 用户在系统设置「强行停止」应用：JoyBridge 不尝试绕过系统行为，不循环唤醒、不使用隐藏 API、不通过 Root 启动自身；下一次用户打开应用时清理/恢复会话（服务未运行，会话文件在下次开始映射时被新会话覆盖或清理）；
- 从最近任务划掉卡片：不等于停止映射（`onTaskRemoved` 不 `stopSelf`，`stopWithTask=false`）；
- 系统/厂商省电策略仍可能阻止 `START_STICKY` 重建或冻结进程：JoyBridge 不宣称能绕过；设置页提供电池优化白名单与 OEM 引导，诊断页如实显示电源状态与限制。

## 6. 错误码与用户提示

| 错误码 | 含义 | 用户提示 |
| --- | --- | --- |
| `SERVICE_DESTROYED` | 后台映射服务被系统销毁 | 后台映射服务已被系统销毁。 |
| `HEARTBEAT_SEND_FAILED` | 心跳发送失败 | 心跳发送失败。 |
| `DAEMON_HEARTBEAT_TIMEOUT` | Daemon 心跳租约超时，映射已安全停止 | Daemon 心跳租约超时，映射已安全停止。 |
| `IPC_CONNECTION_LOST` | 与后台服务的连接已断开 | 与后台服务的连接已断开。 |
| `ROOT_SESSION_FAILED` | Root 权限不可用，无法恢复 | Root 权限不可用，无法恢复后台服务。 |
| `DAEMON_PROCESS_EXITED` | Native Daemon 进程已退出 | Native Daemon 进程已退出。 |
| `WAKELOCK_NOT_HELD` | CPU 唤醒锁未持有 | CPU 唤醒锁未持有，屏幕关闭后可能暂停映射。 |
| `LOW_POWER_STANDBY_RESTRICTED` | Low Power Standby 可能忽略 WakeLock | 系统低功耗待机可能忽略 WakeLock，屏幕关闭后无法保证映射持续运行。 |
| `DEVICE_IDLE_RESTRICTED` | Doze 深度空闲 | 系统处于 Doze 深度空闲，后台能力可能受限。 |
| `CONTROLLER_DISCONNECTED` | 手柄断开 | 手柄已断开，映射已安全停止。 |
| `MAPPING_SESSION_EXPIRED` | 会话失效/被其他所有者占用/自动恢复关闭 | 映射会话已失效。 |
| `AUTO_RECOVERY_FAILED` | 自动恢复失败或超过 5 分钟 3 次限额 | 自动恢复失败，已停止自动重启，请手动重试。 |
| `HEARTBEAT_OUT_OF_ORDER` | 心跳序号未递增 | 心跳序号异常（旧连接重放或乱序）。 |
| `MAPPING_NOT_ACTIVE` | Daemon 无活动映射 | Daemon 当前没有活动映射会话。 |

每个 `BackgroundError` 包含 `code`、`message`、`timestampElapsedMs`、`recoveryResult`（如「正在尝试恢复连接」「自动恢复失败」「已安全停止」），通知/设置页/诊断页/复制诊断报告均使用同一份真实数据。

## 7. 场景覆盖表

| 场景 | 期望行为 | 测试 |
| --- | --- | --- |
| IPC 短暂断开（Socket 错误/超时） | 指数退避重连；Daemon 仍在映射时只恢复心跳 | `DaemonRecoveryManagerTest.retriesSocketErrorsWithExponentialBackoffThenResumes`；模拟器杀进程后恢复 |
| Daemon 崩溃退出 | 校验 Root/设备/配置 → 重启 Daemon → 新会话 → 重新独占 → 恢复心跳；5 分钟最多 3 次 | `daemonProcessExitedTriggersFullRestartWithNewSession`、`limitsFullRestartsToThreePerFiveMinutes`；模拟器 `kill -9 joybridge-daemon` 验证 |
| 心跳租约超时（Daemon 映射已停止） | 记录 `DAEMON_HEARTBEAT_TIMEOUT`，允许自动恢复时完整重启（新会话），否则安全停止 | `reachableButMappingStoppedTriggersFullRestart`、`autoResumeDisabledDoesNotRestartMapping` |
| Root 被撤销 | 不假装成功，直接 `ROOT_SESSION_FAILED`，释放 WakeLock | `rootUnavailableFailsFastWithoutFakeSuccess` |
| 手柄不存在/断开 | `CONTROLLER_DISCONNECTED`，停止自动重试 | `controllerDisconnectedStopsRecovery` |
| 独占失败 | `EXCLUSIVE_INPUT_FAILED`，保留失败节点，停止自动重试 | `exclusiveFailureStopsRecoveryWithoutInfiniteRetry` |
| 配置失效 | `CONFIG_INVALID`，停止恢复 | `configReloadFailureStopsRecovery` |
| 会话被其他所有者占用 | 拒绝接管 `MAPPING_SESSION_EXPIRED` | `rejectsSessionOwnedByAnotherOwner`、Native 心跳错误会话拒绝 |
| 服务进程被回收 | START_STICKY 重建、识别原 Daemon 会话、恢复心跳、不重复创建虚拟设备 | 模拟器 `kill -9` 应用进程验证（同一 daemon pid/sessionId，`serviceRestartCount=1`，仅一对虚拟键鼠） |
| 重复 START / STOP | 幂等，无第二个心跳/服务实例，无崩溃 | `HeartbeatOwnerTest.singleOwnerStartsOneLoop...`、`MappingServiceLifecycleTest.repeatedStartAndStopAreIdempotent` |
| 状态机并发切换 | 线程安全，历史有界 | `MappingServiceLifecycleTest.concurrentTransitionsAreThreadSafe` |
| 错误码中文提示 | 全部后台错误码有明确中文说明 | `BackgroundModelsTest.errorMessagesCoverBackgroundErrorTaxonomy` |
