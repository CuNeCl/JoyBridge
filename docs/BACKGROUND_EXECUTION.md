# JoyBridge 后台运行架构

> 适用版本：v0.2（作者：CuNeCl，2026-12-20 后台运行增强后）
> 相关文档：[BACKGROUND_EXECUTION_AUDIT.md](BACKGROUND_EXECUTION_AUDIT.md)、[HEARTBEAT_DESIGN.md](HEARTBEAT_DESIGN.md)、[POWER_MANAGEMENT.md](POWER_MANAGEMENT.md)、[RECOVERY_STRATEGY.md](RECOVERY_STRATEGY.md)

## 1. 目标与原则

**Android UI 是控制端，不是后台运行的责任主体。**

- 映射启动后，离开 JoyBridge、打开其他应用、Activity 销毁、Compose 重组均不影响映射；
- 心跳、Daemon 生命周期、Root 校验、WakeLock、故障恢复、会话状态全部由 `MappingService` 负责；
- UI 只发送控制指令并订阅状态，不参与心跳、不持有 WakeLock、不直接启停 Daemon；
- 保留 Native Watchdog、心跳租约、安全停止、`EVIOCGRAB` 独占、虚拟键鼠状态清理与 Daemon 安全退出。

## 2. 架构图

```text
Android Activity / Compose UI（控制端）
        │  Intent 指令：START_MAPPING / STOP_MAPPING / RESTART_MAPPING /
        │  SELECT_PROFILE / QUERY_STATUS / UPDATE_CONFIGURATION / EMERGENCY_STOP / START_TEST ...
        │  只读订阅：BackgroundStatusRepository（StateFlow）
        ▼
MappingService（前台服务，connectedDevice；前置权限不足时回退 specialUse）
        │  private val serviceScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        │
        ├── heartbeatJob         HeartbeatManager（单一 HeartbeatOwner，5s / 45s）
        ├── connectionMonitorJob 每 5s 校验 Daemon 真实状态（GET_STATUS）
        ├── watchdogMonitorJob   每 2s 检查租约/派生状态；每 10s 刷新 PowerStateMonitor
        ├── recoveryJob          DaemonRecoveryManager（指数退避 / 会话恢复 / 重启限额）
        ├── diagnosticsJob       每 2s 汇总真实诊断快照到 BackgroundStatusRepository
        ├── settingsJob          监听后台映射 / 屏幕关闭持续运行 / 自动恢复开关
        └── eventsJob            监听 Daemon 事件（MAPPING_STOPPED / ENGINE_ERROR / 设备断开）
        │
        ├── DaemonConnectionManager ── DaemonClient（Unix Domain Socket IPC）
        ├── WakeLockManager（PARTIAL_WAKE_LOCK，tag = JoyBridge:MappingCpu）
        ├── MappingSessionStore（files/mapping_session.json，原子写入）
        ├── NotificationController（真实状态常驻通知）
        └── PowerStateMonitor / BatteryOptimizationManager / BackgroundPolicyManager
        ▼
Native Daemon（Root 独立进程）
        ├── HeartbeatLease（sessionId + sequence + resetSequence，CLOCK_BOOTTIME）
        ├── ControllerGroupGrabManager（EVIOCGRAB 全有或全无独占）
        └── MappingEngine → uinput 虚拟键盘/鼠标
```

## 3. 同进程 ServiceScope 解耦（不引入 `:mapping` 独立进程）

**决策：保留当前单进程结构，先在 `MappingService` 内实现完整 ServiceScope 生命周期解耦，不迁移到独立进程。**

理由：

1. Room（`joybridge.db`）与 DataStore（`joybridge_settings`）当前按单进程设计；迁移独立进程需要改造数据库访问、DataStore 多进程安全、配置快照传递与跨进程状态同步，引入新的可靠性风险。
2. Root 会话唯一性、IPC 连接唯一性、Daemon 单实例保护在单进程下由 `AppContainer` 单例天然保证。
3. 同进程下 Service 通过 Intent 指令控制，通过 `BackgroundStatusRepository` 的 StateFlow 暴露状态；Activity 销毁不影响 Service 生命周期（Service 由 `startForegroundService` 启动，`START_STICKY` 重建），UI 已不再拥有心跳、Daemon 生命周期或 WakeLock。
4. `HeartbeatManager` / `DaemonRecoveryManager` / `MappingSessionStore` / `BackgroundStatusRepository` 均为可迁移模块；若未来需要独立进程，可在此基础上增加 Binder/AIDL 与配置快照同步，并单独解决 Room/DataStore 多进程问题。

## 4. 指令与状态通道

### 4.1 UI → Service 指令（Intent action）

| 指令 | 作用 |
| --- | --- |
| `ACTION_START_SERVICE` | 确保 Root/Daemon 就绪并加载所选配置（开机自启/手动启动服务） |
| `ACTION_START_MAPPING` | 校验 Root → 连接 Daemon → 加载配置 → 生成 sessionId 并持久化 → `START_MAPPING(lease=45s)` → 启动心跳 → 按需获取 WakeLock |
| `ACTION_RESTART_MAPPING` | 安全停止当前映射后重新开始 |
| `ACTION_STOP_MAPPING` | 取消恢复/心跳 → `STOP_MAPPING` → 释放 WakeLock → 清理会话 → 移除通知并退出服务（Daemon 保持空闲运行） |
| `ACTION_EMERGENCY_STOP` | 立即 `EMERGENCY_STOP`；IPC 不可达时直接终止 Daemon 进程（内核回收 uinput 与 EVIOCGRAB）→ 释放 WakeLock → 清理会话 |
| `ACTION_STOP_SERVICE` | 停止映射 + `SHUTDOWN` Daemon + 清理会话 + 退出服务 |
| `ACTION_SELECT_PROFILE` | 选择配置并在 Daemon 已连接时热更新；同步更新会话 profileId |
| `ACTION_UPDATE_CONFIGURATION` | 重新读取当前配置并热更新到 Daemon（映射编辑器/鼠标设置/恢复默认后调用） |
| `ACTION_SELECT_DEVICE` | 选择目标手柄 |
| `ACTION_QUERY_STATUS` | 刷新 Daemon 状态与设备列表 |
| `ACTION_START_TEST` | 手柄测试观察模式（不持久化会话、不获取 WakeLock，但仍有独立会话心跳） |

> 说明：诊断页的设备/日志/输入状态/输入捕获等**只读查询**与实时灵敏度/死区滑块仍通过共享 `DaemonConnectionManager` 直接读取/调参；所有映射生命周期、配置变更与心跳均归 Service 所有。`DaemonClient` 已修复旧读线程误清理新连接的问题，读线程异常不会破坏 Service 连接。

### 4.2 Service → UI 状态（只读）

`BackgroundStatusRepository` 提供 StateFlow：

- `serviceState` / `service`：状态机状态、前台状态、运行时长、重启次数、PID、通知状态、最近任务移除次数；
- `heartbeat`：Owner、健康状态、序列号、成功/失败/连续失败次数、最近延迟、最后成功年龄、Daemon 剩余租约；
- `daemon`：进程存在、IPC 连接、映射/独占状态、会话、心跳接受/拒绝计数、uinput 状态；
- `wakeLock`：是否请求/持有、获取/释放时间、累计持有时长、次数、错误；
- `power`：交互/Doze/Light Doze/省电模式/Low Power Standby/电池优化白名单/警告；
- `recovery`：重连/完整重启次数、窗口内重启次数、退避序列、最近结果与错误；
- `snapshot`：以上全部合并的 `BackgroundDiagnosticsSnapshot`（可序列化 JSON，用于「复制诊断报告」）。

## 5. Foreground Service 强化

### 5.1 类型与权限

- 清单声明 `android:foregroundServiceType="connectedDevice|specialUse"`，`android:stopWithTask="false"`；
- 权限：`FOREGROUND_SERVICE`、`FOREGROUND_SERVICE_CONNECTED_DEVICE`、`FOREGROUND_SERVICE_SPECIAL_USE`、`WAKE_LOCK`、`BLUETOOTH_CONNECT`、`POST_NOTIFICATIONS`、`RECEIVE_BOOT_COMPLETED`、`REQUEST_IGNORE_BATTERY_OPTIMIZATIONS`；
- `MappingService.resolveForegroundServiceType()`：API 29+ 优先 `FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE`；Android 14+ 若运行时 `BLUETOOTH_CONNECT` 未授予则使用清单同时声明的 `FOREGROUND_SERVICE_TYPE_SPECIAL_USE`（`startForeground` 捕获 `SecurityException` 时同样回退），不冒充 connectedDevice；
- `MainActivity` 启动时按版本申请 `POST_NOTIFICATIONS`（Android 13+）与 `BLUETOOTH_CONNECT`（Android 12+）。

### 5.2 启动顺序

```text
用户点击开始映射（Activity 在前台）
  → startForegroundService(ACTION_START_MAPPING)
  → onCreate()：立即构建 STARTING 通知并 startForeground()（<=5s，不做 Root/设备/Socket 等待）
  → serviceScope + 各管理器初始化 + 恢复会话意图
  → onStartCommand() 返回 START_STICKY，在 workMutex 串行处理指令
  → ROOT_INITIALIZING（检测 Root）→ DAEMON_CONNECTING（部署/启动/连接 Daemon）
  → 加载配置 → 保存会话意图 → START_MAPPING(sessionId, lease=45000)
  → 确认独占 ACTIVE → MAPPING_ACTIVE → 启动心跳 → 获取 WakeLock → 更新通知
```

### 5.3 START_STICKY 与 `intent == null`

- `onStartCommand` 返回 `START_STICKY`；系统重建时 `intent == null` 被视为 `ACTION_RESTORE`；
- `ACTION_RESTORE` 读取 `MappingSessionStore`：
  - 无 `wasMappingActive` 会话 → 直接退出服务；
  - 有会话但自动恢复关闭（设置或会话意图）→ 清理会话、记录 `MAPPING_SESSION_EXPIRED`、更新/移除通知并退出，不伪造恢复；
  - 允许自动恢复 → `ROOT_INITIALIZING` 校验 Root → `RECOVERING` 启动 `DaemonRecoveryManager`：原 Daemon 仍在按同一 sessionId 映射则只恢复心跳（不重复 `START_MAPPING`、不重复创建 uinput、不重复 EVIOCGRAB）；Daemon 已退出/映射已停止则重启并建立新会话（受 5 分钟 3 次限制）。

### 5.4 `onTaskRemoved`

- 重写 `onTaskRemoved`：仅累加 `taskRemovedCount` 并记录日志，**不调用 `stopSelf`**，不取消心跳、不释放 WakeLock；
- 清单 `android:stopWithTask="false"` 明确划掉最近任务不等于停止映射；
- 用户停止映射只能通过：通知「停止映射」按钮、应用内「停止映射」、紧急停止或「停止服务」。

### 5.5 常驻通知

`NotificationController` 创建专用 Channel `joybridge_background`（「JoyBridge 后台运行」，IMPORTANCE_LOW），通知 ID 1001，动作「打开应用」「停止映射」（`PendingIntent.FLAG_IMMUTABLE`）。通知文案由 `NotificationContentBuilder` 按真实状态构建，不伪装：

| 状态 | 标题 | 关键内容 |
| --- | --- | --- |
| `STARTING` | JoyBridge 正在启动映射 | 映射状态：启动中 |
| `RUNNING` / `BACKGROUND_RUNNING` | JoyBridge 正在后台运行 | 映射状态、手柄、配置、服务、Daemon、心跳、CPU 唤醒 |
| `SCREEN_OFF_ACTIVE` | JoyBridge 待机映射中 | CPU 唤醒、Daemon、实体输入隔离、心跳、租约剩余 |
| `RECONNECTING` | JoyBridge 正在恢复连接 | Daemon 通信短暂异常，正在重新连接（不显示「独占映射中」） |
| `RECOVERING` | JoyBridge 正在恢复映射 | 正在校验 Root、Daemon 与原映射会话 |
| `DEGRADED` | JoyBridge 后台连接异常 | 心跳降级（连续失败 N 次） |
| `FAILED` | JoyBridge 映射已安全停止 | 原因、错误码、恢复结果、提示查看诊断 |
| `STOPPED` | JoyBridge 已停止映射 | 映射已停止，实体手柄原生输入正常 |

通知仅在内容/状态变化时更新（`lastNotificationContent` 去重），不作为保活手段。

## 6. 设置页「后台运行与待机」

入口：顶部栏设置图标，或首页「后台运行与待机设置」按钮；路由 `settings`。

| 设置 | 默认 | 行为 |
| --- | --- | --- |
| 后台映射 | 开启 | 开启时离开应用继续映射；关闭后 `MainActivity.onStop` 通知 Service，若映射运行中则自动停止映射并释放虚拟键鼠/独占 |
| 屏幕关闭时保持映射 | 开启 | 仅在「映射已确认 ACTIVE 且开启本选项」时持有 `PARTIAL_WAKE_LOCK`；关闭后立即释放，不持有任何唤醒锁 |
| 系统回收服务后尝试恢复映射 | 开启 | 决定 `START_STICKY` 重建时是否校验并恢复会话；关闭则不恢复并明确提示 |
| 开机自动启动服务 | 关闭 | 沿用 `BootReceiver`（`BOOT_COMPLETED` / `MY_PACKAGE_REPLACED`），受系统后台启动限制 |

页面同时展示：当前服务状态、WakeLock 实时状态、电源状态（屏幕交互/Doze/Light Doze/省电模式/Low Power Standby/电池优化白名单与警告）、电池优化设置入口、按厂商识别的后台限制引导（后台运行权限/电池使用策略/自启动/后台活动限制/锁定最近任务）与后台诊断摘要。

## 7. 会话与状态持久化

`MappingSessionStore` 将用户意图与会话标识写入 `files/mapping_session.json`（临时文件 + 原子替换；损坏安全回退默认值）：

```json
{
  "wasMappingActive": true,
  "autoResume": true,
  "profileId": "desktop_control",
  "controllerGroupId": "ctrl-...",
  "sessionId": "uuid",
  "screenOffKeepAlive": true,
  "lastKnownState": "RUNNING",
  "lastHeartbeatSequence": 0,
  "serviceRestartCount": 0,
  "updatedAtElapsedMs": 123456
}
```

- 仅在用户明确开始映射时写入 `wasMappingActive=true`；用户停止/紧急停止/失败清理时 `clear()`（保留 `serviceRestartCount`）；
- 真实 Daemon 状态**始终以 IPC 查询为准**，不因文件里写着 `RUNNING` 就认为映射仍在运行；
- 不频繁写盘：仅状态变更/会话切换/设置变化时写入，心跳序号不逐次落盘（恢复时通过 `resetSequence` 重新声明序号基准）。

## 8. 生命周期与资源清理

- `onDestroy`：取消 `serviceScope` 与全部 Job、释放 WakeLock（幂等）、`setServiceRunning(false)`、发布 `isDestroyed=true` 诊断、取消通知；**不主动停止映射、不清理持久化会话**（用户显式停止时已在指令中清理），以便系统回收后由 `START_STICKY` 恢复；
- 重复 START 由 `workMutex` + 活动会话检查保证幂等（不会产生第二个心跳循环、不会重复 `START_MAPPING`）；
- 重复 STOP 安全（无活动会话时直接收尾）；
- UI 可见性通过同进程 `MappingService.notifyUiVisibility` 回调（`uiVisibleHint` 让 Service 在 Activity 已可见时创建也能继承可见状态），不通过 Intent 启停服务。

## 9. 验证记录与限制

- 模拟器（MuMu 12 / Android 12 / x86_64 / Root / SELinux Permissive）已验证：Activity 销毁、切换应用、进程被 `kill -9` 后 `START_STICKY` 重建并接管原会话、Daemon 崩溃自动重启新会话、错误/乱序心跳拒绝、Doze force-idle、后台连续采样 27.5 分钟 55/55 样本健康（详见 [LONG_RUN_TEST_REPORT.md](LONG_RUN_TEST_REPORT.md)）。
- 本模拟器（MuMu 12）`KEYCODE_POWER` / `KEYCODE_SLEEP` 与自动息屏超时后 `mWakefulness` 始终保持 `Awake`（系统层限制，与 JoyBridge WakeLock 无关：停止映射释放 WakeLock 后仍无法休眠），因此**真实熄屏 30 分钟**未能在模拟器完成，已标记未验证；真实手机待验证项见 [COMPATIBILITY.md](COMPATIBILITY.md) 与长跑报告。
- 按用户要求，本轮在 27.5 分钟后台采样后停止长时间测试；30 分钟完整后台长跑、真实熄屏待机、1h/3h/6h 连续映射交由用户执行，报告中明确标记未验证，不宣称无限待机。
