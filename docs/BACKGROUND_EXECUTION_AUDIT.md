# JoyBridge 后台运行与心跳机制审计报告

> 审计时间：2026-12-20
> 审计对象：JoyBridge 当前工程（Round 3 完成后状态）
> 审计方式：静态代码审查（Kotlin 应用层 + Native Daemon）+ 已有模拟器运行现象核对
> 目标：定位「应用切到后台后出现 `应用心跳超时，映射已安全停止`」的真实根因，为后台运行增强提供依据。

---

## 1. 结论摘要

1. 现有心跳**已经位于 `MappingService`**（前台服务）内，而不是 Activity / ViewModel / `lifecycleScope` / `viewModelScope` / `WhileSubscribed` Flow 中；UI 的 `DashboardViewModel` 仅用 `SharingStarted.WhileSubscribed(5000)` 做界面状态展示，**不负责心跳**。
2. 但现有实现存在 6 个结构性缺陷，导致切后台/熄屏后仍必然或高概率触发 Daemon 租约超时：
   - **租约过短**：映射启动时传入 `leaseMs = 10_000`（10 秒），心跳周期 2 秒，仅允许约 5 次丢失；任何一次后台卡顿/CPU 休眠/系统冻结都会超时。
   - **无 CPU 唤醒锁**：熄屏后 CPU 进入 suspend，Service 的协程与 Socket 线程全部停止，心跳无法发出；10 秒后 Daemon 判定超时并安全停止。
   - **IPC 断开后心跳永久停摆**：心跳循环只在 `connectionManager.connected == true` 时发送；`DaemonClient` 任一读线程 EOF/异常或请求发送失败会把 `connected` 置为 false 且**没有任何自动重连逻辑**，此后心跳循环永远空转，不再发送心跳，Daemon 租约必然到期。`DaemonConnectionManager.heartbeat()` 还用 `runCatching` 吞掉全部失败，没有告警、没有状态机、没有恢复。
   - **Daemon 心跳无会话归属**：`HEARTBEAT` 不校验 `sessionId` / 序号 / 发送者身份，任何已授权客户端在任何时刻都可以刷新 `lastHeartbeatNs_`；无法防止旧服务实例/旧连接污染新会话，也无法区分「映射中」与「空闲」。
   - **时钟基准不一致**：Daemon 使用 `CLOCK_MONOTONIC`（`common/Time.h: nowNs()`）计算租约，该时钟在深度休眠（suspend）期间**不会前进**；应使用 `CLOCK_BOOTTIME` 统计跨休眠时间。同时 Daemon 状态未暴露 `leaseRemainingMs` 等租约指标。
   - **服务重建不恢复会话**：`START_STICKY` 虽已返回，但进程被回收后 `intent == null` 被当作 `ACTION_START_SERVICE` 处理（仅 `ensureReady + loadSelectedProfile`），不恢复映射会话、不校验原 Daemon 会话、不重新获取 WakeLock、无自动恢复上限与失败分类；`onTaskRemoved` 未显式处理；通知没有「重连中 / 恢复中 / 失败 / 熄屏待机」等真实状态。
3. 因此，当前故障**不能简单归因于「Android 杀死了进程」**，也不能通过把租约延长到几分钟来掩盖。直接触发链路是：**后台/熄屏导致心跳停发（CPU 休眠、无 WakeLock、IPC 断开后不重连）→ 10 秒租约到期 → Daemon 安全停止映射并释放虚拟键鼠与 EVIOCGRAB**。

---

## 2. 现有心跳链路逐项审计

### 2.1 心跳由哪个类负责、运行在哪个线程

| 位置 | 现状 | 结论 |
| --- | --- | --- |
| `MappingService.kt` `onCreate()` | `serviceScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)`；启动 `while (isActive) { if (cm.connected.value) { cm.heartbeat(); cm.refreshStatus() }; delay(2000) }` | 心跳在 Service 的独立 Scope 中，每 2 秒一次；但**依赖 `connected` 标志**，断开后不再发送，且无失败处理 |
| `DaemonConnectionManager.kt` `heartbeat()` | `if (client.connected.value) runCatching { client.heartbeat() }` | 吞掉异常；无失败计数、无重连、无状态通知 |
| `DaemonClient.kt` `heartbeat()` | `request("HEARTBEAT", timeoutMs = 1500)` | 1500ms 超时；超时仅移除 pending，不主动断开；`request` 发送失败会 `disconnect()` 置 `connected=false` |
| `DaemonClient.kt` 读线程 | 阻塞 `stream.read`；EOF/异常进入 `handleDisconnected()` → `_connected=false`、失败全部 pending、发一次 `ENGINE_ERROR(IPC_FAILED)` | **没有重连机制**；Service 心跳循环因 `connected=false` 永久跳过 |
| `DaemonApp.cpp` `handleRequest("HEARTBEAT")` | `lock(mutex_); lastHeartbeatNs_ = nowNs();` | 无条件刷新租约；不校验 session/序号/是否映射中 |
| `DaemonApp.cpp` `processTickLocked()` | `if (leaseNs_ > 0 && nowNs - lastHeartbeatNs_ > leaseNs_) stopMappingLocked(..., "应用心跳超时，映射已安全停止")` | 租约检查在映射线程 120Hz timer 中执行；使用 `CLOCK_MONOTONIC` |
| `DaemonApp.cpp` `startMappingLocked()` | `leaseNs_ = clamp(leaseMs, 1000, 60000) * 1e6; lastHeartbeatNs_ = now;` | 服务传入 `leaseMs = 10_000`（`MappingService.kt:103`），租约仅 10 秒 |
| `MappingService.kt:103` / `DaemonConnectionManager.kt:142` | `startMapping(leaseMs = 10_000)` | 10 秒租约 + 2 秒心跳 → 容忍度极低 |
| `DaemonOptions` / `main.cpp` | 默认 `leaseMs = 10000` | 默认值同样过短 |

### 2.2 是否依赖 Activity / ViewModel / UI 生命周期

- **心跳本身不依赖**：`MappingService` 在 `onCreate` 启动循环，Activity 销毁不会直接取消 `serviceScope`。
- **但存在隐性耦合**：
  1. Service 与 UI 运行在同一 Android 进程，共享 `AppContainer` 单例（`DaemonClient`、`DaemonConnectionManager`、Room、DataStore）。
  2. UI 的 `ProfilesViewModel` / `MappingEditorViewModel` 直接调用 `cm.loadProfile()`、`cm.stopMapping()`，绕过了 Service 指令通道；`DaemonController.isReachable()` 在 ping 失败时会 `client.disconnect()`，UI 侧触发的连接探测可能把 Service 正在使用的心跳连接断开，而心跳不会重连。
  3. `DashboardViewModel.uiState` 使用 `stateIn(viewModelScope, SharingStarted.WhileSubscribed(5000), ...)`：只影响 UI 展示，不影响心跳，但说明 UI 状态流与后台服务状态流尚未解耦。
  4. 进程被系统回收后，`AppContainer`、`DaemonConnectionManager`、`DaemonClient` 全部重建，旧心跳自然消失；`START_STICKY` 重建 Service 时没有恢复逻辑。

### 2.3 是否使用 `lifecycleScope` / `viewModelScope` / `WhileSubscribed` 作为心跳

- 代码检索结果：没有任何 `lifecycleScope` 心跳；没有 `viewModelScope` 心跳；没有以 `WhileSubscribed` Flow 驱动心跳。
- `MappingService` 已使用 `serviceScope`，但**没有把心跳抽象成单一 Owner**，也没有失败恢复、指标与状态机；`DaemonConnectionManager` 同时被 UI 和 Service 各自使用，连接生命周期无明确归属。

### 2.4 Foreground Service / 通知 / Manifest 现状

| 项目 | 现状 | 问题 |
| --- | --- | --- |
| `AndroidManifest.xml` | `MappingService` `foregroundServiceType="specialUse"`，声明 `FOREGROUND_SERVICE`、`FOREGROUND_SERVICE_SPECIAL_USE`、`POST_NOTIFICATIONS`、`RECEIVE_BOOT_COMPLETED` | 未使用 `connectedDevice`；未声明 `FOREGROUND_SERVICE_CONNECTED_DEVICE`、`WAKE_LOCK`、`BLUETOOTH_CONNECT` |
| `startForegroundCompat()` | API 34+ 用 `FOREGROUND_SERVICE_TYPE_SPECIAL_USE`，否则两参 `startForeground` | 类型与实际场景（持续连接外接手柄/遥控器）不匹配 |
| `onStartCommand` | 返回 `START_STICKY`；`intent == null` 时按 `ACTION_START_SERVICE` 处理 | 重建时只连接 Daemon 并加载配置，不恢复映射会话/心跳/WakeLock/通知状态，不区分用户主动停止与系统回收 |
| `onTaskRemoved` | 未重写 | 依赖系统默认行为；未明确「划掉最近任务 ≠ 停止映射」，也没有记录 |
| 通知 | `NotificationHelper.build()` 标题固定「JoyBridge 正在运行」，内容为设备/配置/状态/最近错误，操作：停止映射、切换配置、打开应用 | 无 STARTING/RECONNECTING/RECOVERING/DEGRADED/FAILED/SCREEN_OFF_ACTIVE 等真实状态；`停止映射` 使用 `PendingIntent.getService`（可用） |
| `onDestroy` | `setServiceRunning(false)`、`serviceScope.cancel()`、取消通知 | 无 WakeLock 释放逻辑（尚无 WakeLock）；未区分 Service 销毁与用户停止 |

### 2.5 WakeLock / 电源状态

- 代码检索：`PowerManager`、`PARTIAL_WAKE_LOCK`、`WAKE_LOCK` 均**不存在**。
- 屏幕关闭后 CPU 进入 suspend：`MappingService` 协程、`DaemonClient` 读线程、`SocketServer` 均无法运行 → 心跳停发 → 10 秒租约到期。**这是熄屏场景的直接根因。**
- 未检测 `isInteractive / isPowerSaveMode / isDeviceIdleMode / isDeviceLightIdleMode / isIgnoringBatteryOptimizations / isLowPowerStandbyEnabled / isExemptFromLowPowerStandby`，无 Low Power Standby 限制提示，无电池优化白名单入口，无 OEM 后台限制引导。

### 2.6 进程恢复 / 会话状态

- 无 `MappingSessionStore`：不持久化 `wasMappingActive / autoResume / profileId / controllerGroupId / sessionId / screenOffKeepAlive / lastKnownState`。
- 无 `DaemonRecoveryManager`：无 IPC 重连退避、无 Daemon 崩溃重启、无恢复次数限制（5 分钟 3 次）、无 Root 校验失败分类、无独占失败停止策略。
- 无会话校验：Daemon 不记录 `sessionId`、不校验心跳序号；`GET_STATUS` 不返回会话/租约剩余时间/心跳计数。
- 无防双实例的额外进程锁（当前仅依赖抽象 Socket 名称唯一性，若同名 Socket 绑定失败会退出）。

### 2.7 时间基准

- Native `common/Time.h`：`nowNs()` 使用 `CLOCK_MONOTONIC`；`DaemonApp` 的 `daemonStartNs_`、`lastHeartbeatNs_`、`leaseNs_`、`captureDeadlineNs_` 均基于 `nowNs()`。
- Android 侧 `System.currentTimeMillis()` 仅用于探针；无心跳时间统计。
- 问题：`CLOCK_MONOTONIC` 在 suspend 期间暂停，无法统计跨深度休眠的租约时间；Android 侧未用 `SystemClock.elapsedRealtime()` 统计运行时长与心跳延迟。

---

## 3. 根因分析（对应实际故障现象）

用户现象：

```text
最近错误：

操作超时

应用心跳超时，映射已安全停止
```

实际触发链（按优先级）：

1. **息屏/待机场景（必然触发）**：无 `PARTIAL_WAKE_LOCK` → 熄屏后 CPU suspend → Service 心跳协程停止 → `10s` 租约到期 → Daemon 在 `processTickLocked()` 中执行 `stopMappingLocked(false, "应用心跳超时，映射已安全停止", true)` 并推送 `ENGINE_ERROR(TIMEOUT)` → 虚拟键鼠释放、EVIOCGRAB 释放。Android 侧 `ErrorMessages.zh("TIMEOUT")` 显示「操作超时」，与现象吻合。
2. **亮屏后台场景（高概率触发）**：
   - 应用切到其他 App 后，若系统/厂商省电策略冻结或限制后台进程、或进程内 GC/主线程/IO 抖动超过 10 秒，心跳间隔 2 秒但租约仅 10 秒，几次丢失即超时；
   - 若 IPC 出现一次读 EOF/发送失败/超时导致 `DaemonClient` 断开（`connected=false`），心跳循环**永久跳过**，10 秒后必然超时；
   - 旧实现中 UI 触发的 `loadProfile/stopMapping/isReachable` 与 Service 共用同一 `DaemonClient`，存在连接被 UI 侧 `disconnect()` 的风险。
3. **进程被回收场景**：`START_STICKY` 重建 Service 后 `intent == null` 走 `ACTION_START_SERVICE`，此时 Daemon 可能仍在映射（租约剩余 ≤10 秒）或已停止；旧实现不会校验会话/恢复心跳/重建映射，随后 Daemon 超时停止或映射永久丢失。

**结论**：直接原因是「后台/熄屏时心跳停发 + 10 秒过短租约 + IPC 断开不重连」；根因是缺少「Service 单一 HeartbeatOwner + 会话租约校验 + 部分唤醒锁 + 单调时钟 + 自动重连/恢复 + 会话持久化 + 电源策略诊断」这一整套后台可靠性机制。修复不能只延长租约，必须同时落地上述机制并保留安全停止语义。

---

## 4. 架构决策：同进程 ServiceScope 解耦 vs 独立进程 `:mapping`

评估结论：**保留当前单进程结构，先在 `MappingService` 内实现完整的 ServiceScope 生命周期解耦**，不将 Service 迁移到 `android:process=":mapping"`。

理由：

1. `Room`（`joybridge.db`）与 `DataStore`（`joybridge_settings`）当前均按单进程设计；迁移独立进程需要改造数据库访问、DataStore 多进程安全、配置快照传递与状态同步，改动面大且易引入新的可靠性问题。
2. Root 会话唯一性、IPC 连接唯一性、Daemon 多实例保护在当前单进程下由 `AppContainer` 单例天然保证；独立进程反而需要额外跨进程单例与互斥。
3. UI 与 Service 同进程时，Service 通过 Intent 命令（`START_MAPPING / STOP_MAPPING / RESTART_MAPPING / SELECT_PROFILE / QUERY_STATUS / UPDATE_CONFIGURATION / EMERGENCY_STOP`）接收控制，通过 `BackgroundStatusRepository` 的 StateFlow 暴露状态；Activity 销毁不影响 Service 生命周期（Service 由 `startForegroundService` 启动，`START_STICKY` 重建），UI 侧不再直接参与心跳、Daemon 生命周期或 WakeLock。
4. 若未来确需独立进程，本次引入的 `HeartbeatManager` / `DaemonRecoveryManager` / `MappingSessionStore` / `BackgroundStatusRepository` 均为可迁移模块，本次文档记录该限制与后续路径。

---

## 5. 整改方案映射（对应任务要求）

| 要求 | 现状缺陷 | 本次方案 |
| --- | --- | --- |
| 心跳 Owner 迁移到 Service | 心跳在 Service 但无失败处理/无会话/依赖 connected | 新增 `HeartbeatManager`（ServiceScope 单一 Owner，5s 间隔，45s 租约，HEALTHY/DEGRADED/RECONNECTING/RECOVERING/FAILED，完整指标）；UI 禁止心跳 |
| Foreground Service 强化 | `specialUse`，缺权限，重建不恢复 | `connectedDevice`（不可用时回退 `specialUse`），声明 `FOREGROUND_SERVICE_CONNECTED_DEVICE`、`WAKE_LOCK`、`BLUETOOTH_CONNECT`；`START_STICKY` + `intent == null` 恢复流程；`onTaskRemoved` 不停止映射 |
| 屏幕关闭待机 | 无 WakeLock | 新增 `WakeLockManager`（`PARTIAL_WAKE_LOCK`，固定 tag `JoyBridge:MappingCpu`，仅映射 ACTIVE 且用户开启时持有，停止/失败/关闭选项立即释放，幂等） |
| Daemon 连接恢复 | 无重连 | 新增 `DaemonRecoveryManager`（1/2/4/8/10s 指数退避；GET_STATUS 识别原会话；原会话仍映射则仅恢复心跳，不重复 START_MAPPING；Daemon 退出才重启并新建会话；5 分钟最多 3 次完整重启；Root 不可用/独占失败/设备不存在不假装成功） |
| 进程恢复 | 无持久化 | 新增 `MappingSessionStore`（文件原子写入，保存用户意图/配置/会话/状态，真实状态始终以 IPC 查询为准） |
| 会话归属与时钟 | 无 sessionId/序号；MONOTONIC | Daemon 新增 `HeartbeatLease` 会话租约（sessionId + sequence + resetSequence + legacy 兼容），`CLOCK_BOOTTIME` 计时，状态暴露 `sessionId/leaseRemainingMs/heartbeatAcceptedCount/heartbeatRejectedCount`；抽象 Socket + `flock` 防双实例 |
| 电源诊断与设置 | 无 | 新增 `PowerStateMonitor`、`BatteryOptimizationManager`、`BackgroundPolicyManager`、`BackgroundStatusRepository`、设置页「后台运行与待机」、诊断页「后台运行诊断」与复制诊断报告 |
| 通知 | 状态单一 | `NotificationController` + 真实状态（STARTING/RUNNING/BACKGROUND_RUNNING/SCREEN_OFF_ACTIVE/RECONNECTING/RECOVERING/DEGRADED/FAILED/STOPPED） |
| 测试 | 无后台测试 | 新增 Kotlin 单测（心跳/恢复/WakeLock/会话/生命周期/电源策略）、Native `test_heartbeat_lease`，并运行全部原有回归测试；模拟器后台/熄屏/Doze/进程恢复验证，长时间测试按实际结果记录 |

---

## 6. 保留的安全约束

- 保留 Native Watchdog 与心跳租约（默认 45 秒，不改为数小时/无限期）。
- 保留 `ControllerGroupGrabManager` 全有或全无 `EVIOCGRAB` 与输入隔离逻辑，不修改其核心行为。
- 保留安全停止：租约超时、设备断开、独占失败、Daemon 退出都会释放虚拟键鼠、释放独占并明确通知用户。
- 不关闭 SELinux、不修改系统隐藏设置、不使用 WorkManager 代替实时心跳、不通过无限重启或伪造心跳制造假保活。
