# JoyBridge 电源管理与待机适配

> 相关文档：[BACKGROUND_EXECUTION.md](BACKGROUND_EXECUTION.md)、[HEARTBEAT_DESIGN.md](HEARTBEAT_DESIGN.md)、[COMPATIBILITY.md](COMPATIBILITY.md)

## 1. WakeLockManager

文件：`app/src/main/java/com/joybridge/power/WakeLockManager.kt`

### 1.1 类型与标签

- 仅使用 `PowerManager.PARTIAL_WAKE_LOCK`：保持 CPU 工作，允许屏幕与键盘背光正常关闭，**不阻止正常熄屏**；
- 固定标签：`JoyBridge:MappingCpu`（`BackgroundConfig.WAKE_LOCK_TAG`），不随启动生成新标签；
- 不使用 `SCREEN_DIM_WAKE_LOCK`、`SCREEN_BRIGHT_WAKE_LOCK`、`FULL_WAKE_LOCK`、`FLAG_KEEP_SCREEN_ON` 或保持屏幕常亮方案；
- `AndroidWakeLockBackend` 使用 `setReferenceCounted(false)`，由 `WakeLockManager` 统一幂等管理，避免重复 `acquire` 造成引用泄漏。

### 1.2 持有时机

```text
用户启动映射
  → Foreground Service 进入前台
  → 连接 Daemon
  → START_MAPPING 成功且 Daemon 确认 mappingActive（独占 ACTIVE）
  → 用户启用「屏幕关闭时保持映射」（默认开启）
  → 获取 PARTIAL_WAKE_LOCK（tag = JoyBridge:MappingCpu）
```

- `MappingService.syncWakeLock()` 计算唯一条件：`activeSession != null && mappingConfirmed && screenOffKeepAlive && !observeActive`；
- 初始化阶段不提前长期持有；仅在映射确认 ACTIVE 后获取；
- 观察模式（手柄测试）不持有 WakeLock；
- 若获取失败（`lastError` 非空），记录 `WAKELOCK_NOT_HELD` 后台错误并在诊断页显示，不伪造已持有。

### 1.3 释放时机

- 用户停止映射（`STOP_MAPPING`）；
- 紧急停止（`EMERGENCY_STOP`，即使 IPC 不可达也释放并尝试终止 Daemon）；
- Daemon 映射确认停止（连接监控发现 `mappingActive=false`）；
- 映射失败 / 不可恢复错误（`failSession`）；
- 用户关闭「屏幕关闭时保持映射」设置（`settingsJob` 立即调用 `setDesired(false)`）；
- Service 销毁清理（`onDestroy`）。

`setDesired` / `acquire` / `release` 全部幂等：重复获取不产生第二个 WakeLock，重复释放不调用底层，`isHeld` 与诊断状态实时同步。

### 1.4 诊断字段（`WakeLockDiagnostics`）

`requested`、`held`、`tag`、`acquiredAtElapsedMs`、`releasedAtElapsedMs`、`totalHeldMs`（累计持有时长，含当前持续持有）、`holdCount`、`releaseCount`、`lastError`。

## 2. 屏幕关闭持续运行设置

设置页「后台运行与待机 → 屏幕关闭持续运行」：

- 开关「屏幕关闭时保持映射」，**默认开启**；
- 说明文案明确提示：启用后屏幕关闭时仍保持 CPU 工作，确保手柄映射与后台输入服务不中断；**会增加待机耗电**；
- 关闭后不持有任何 `PARTIAL_WAKE_LOCK`（`syncWakeLock` 立即释放并更新通知/诊断）；
- 不通过保持屏幕常亮实现后台保活。

## 3. PowerStateMonitor 与电源状态诊断

文件：`app/src/main/java/com/joybridge/power/PowerStateMonitor.kt`

`AndroidPowerStateMonitor` 读取真实 `PowerManager` / `KeyguardManager` 状态，由 Service 看门狗每 10 秒刷新并写入 `BackgroundStatusRepository.power`；设置页与诊断页刷新时也会主动读取。

| 字段 | 来源 | 说明 |
| --- | --- | --- |
| `interactive` | `PowerManager.isInteractive` | 屏幕交互状态；映射中熄屏时状态机进入 `SCREEN_OFF_ACTIVE` |
| `powerSaveMode` | `isPowerSaveMode` | 省电模式 |
| `deviceIdleMode` | `isDeviceIdleMode` | Doze 深度空闲 |
| `lightIdleMode` | 反射调用 `isLightDeviceIdleMode` / `isDeviceLightIdleMode` | Light Doze（无稳定公开 API 时安全回退 false） |
| `lowPowerStandbySupported` | `SDK_INT >= 33` | Android 13+ 才提供 |
| `lowPowerStandbyEnabled` | API 33+ `isLowPowerStandbyEnabled` | Low Power Standby 是否开启 |
| `lowPowerStandbyExemptSupported` | `SDK_INT >= 34` | 是否支持豁免查询 |
| `exemptFromLowPowerStandby` | API 34+ `isExemptFromLowPowerStandby` | 本应用是否豁免 |
| `batteryOptimizationIgnored` | `isIgnoringBatteryOptimizations(packageName)` | 电池优化白名单 |
| `keyguardLocked` | `KeyguardManager.isKeyguardLocked` | 锁屏状态 |
| `manufacturer/brand/model/sdkInt` | `Build` | 厂商识别与诊断 |
| `warnings` / `restrictionCodes` | `PowerPolicyEvaluator.evaluate` | 见下表 |

### 3.1 策略判定

| 条件 | 错误/限制码 | 警告 |
| --- | --- | --- |
| `lowPowerStandbyEnabled && !exemptFromLowPowerStandby` | `LOW_POWER_STANDBY_RESTRICTED` | Android 13+ 低功耗待机已开启：系统可能忽略应用持有的 WakeLock，屏幕关闭后无法保证映射持续运行 |
| `deviceIdleMode` | `DEVICE_IDLE_RESTRICTED` | 系统处于 Doze 深度空闲，部分后台能力可能受限，心跳可能延迟 |
| `lightIdleMode` | `LIGHT_IDLE` | 系统处于轻量空闲（Light Doze） |
| `powerSaveMode` | `POWER_SAVE_MODE` | 系统处于省电模式，后台限制可能加强 |
| `!batteryOptimizationIgnored` | `BATTERY_OPTIMIZATION_NOT_IGNORED` | 尚未加入电池优化白名单；即使加入也不代表一定不会被系统终止 |

## 4. Low Power Standby 特别处理

Android 13+ 在 Low Power Standby 状态下可能忽略 Foreground Service 持有的 WakeLock。此时即使 Root 正常、Service 正常、WakeLock 显示已申请，也不保证 CPU 持续运行。JoyBridge 的处理：

1. 检测 `isLowPowerStandbySupported / isLowPowerStandbyEnabled / isExemptFromLowPowerStandby`；
2. 映射中由看门狗周期性刷新电源状态并写入诊断；
3. 设置页与诊断页明确显示当前状态与警告（`wakeLockMayBeIgnored = lowPowerStandbyEnabled && !exemptFromLowPowerStandby`）；
4. 通知在熄屏状态只显示真实字段（CPU 唤醒：已持有/未持有、心跳状态、租约剩余），**绝不显示「待机保护已完全生效」**；
5. 不修改隐藏系统接口、不关闭 SELinux、不通过 Root 篡改系统待机策略；
6. 用户可通过系统设置将 JoyBridge 加入豁免/白名单（应用只提供公开 Intent 入口与引导）。

## 5. Doze 与后台限制

- 检测 Device Idle、Light Doze、Power Save Mode、Low Power Standby；检测到可能影响映射时：显示警告、写入诊断、更新通知/设置页提示，并在系统恢复后由看门狗重新检查 Daemon；
- 不使用 WorkManager / JobScheduler 代替 5 秒级实时心跳（它们适合延迟任务，不适合持续控制输入会话）；
- 所有系统状态读取频率受限：Service 看门狗每 10 秒读取一次电源状态、每 2 秒仅做内存判断，不循环高频拉取系统服务。

## 6. BatteryOptimizationManager

文件：`app/src/main/java/com/joybridge/power/BatteryOptimizationManager.kt`

- `isIgnoringBatteryOptimizations()`：真实查询当前白名单状态；
- `requestIgnoreIntent()`：优先 `Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS`（带 `package:` URI，清单声明 `REQUEST_IGNORE_BATTERY_OPTIMIZATIONS`），不可解析时回退 `Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS`；
- `settingsListIntent()` / `appDetailsIntent()`：设置列表页与应用详情页；
- 仅由用户点击按钮触发，不自动反复弹窗；不声称加入白名单后一定不会被系统终止。

## 7. BackgroundPolicyManager（厂商后台限制）

文件：`app/src/main/java/com/joybridge/power/BackgroundPolicyManager.kt`

- 按 `Build.MANUFACTURER` / `Build.BRAND` 做可扩展识别：`xiaomi`（含 Redmi/POCO）、`huawei`、`honor`、`oppo`（含 realme）、`oneplus`、`vivo`（含 iQOO）、`samsung`、`meizu`、`other`；
- 每个厂商返回 `OemGuidance(displayName, steps, notes)`，步骤覆盖：后台运行权限、电池使用策略（无限制）、自启动权限、后台活动限制、锁定最近任务；
- `notes` 固定提示：不同厂商、系统版本与机型菜单路径可能不同，以实际系统设置为准；
- `autoStartIntent()` 仅在已知组件可解析（`resolveActivity` 非空）时返回 Intent，否则返回 `null`，设置页提示按步骤手动配置并回退「应用详情」；
- 不做机型硬编码假设，不伪造不存在的设置入口。

## 8. 功耗约束落实

1. 心跳默认 5 秒一次；
2. IPC 全部在 `Dispatchers.IO` / 专用读线程，不在主线程处理；
3. 输入事件线程（Native Mapping 线程）不执行 Root Shell；
4. 不频繁扫描 `/dev/input`（沿用 inotify + 2 秒兜底扫描的既有实现）；
5. 会话文件仅状态变化时写入，心跳序号不逐次写盘；
6. 通知仅在内容变化时更新；
7. WakeLock 仅在「映射 ACTIVE + 用户开启」时持有，停止立即释放，不持续创建/销毁；
8. 不会重复启动 Daemon（单实例 `flock` + 抽象 Socket 唯一 + 恢复前先 `GET_STATUS`）；
9. 电源状态每 10 秒读取一次，不高频轮询；
10. 不使用 WorkManager 执行实时心跳。

## 9. 模拟器验证与真机待验证

已在 MuMu 12 / Android 12（API 32）/ x86_64 / Root 模拟器验证：

- 映射激活后 `dumpsys power` 显示 `PARTIAL_WAKE_LOCK 'JoyBridge:MappingCpu'`（仅此一个 JoyBridge 唤醒锁，无 SCREEN_BRIGHT/FULL）；
- 停止映射/关闭选项后 WakeLock 立即释放（`dumpsys power` 中 `JoyBridge:MappingCpu` 消失）；
- `dumpsys deviceidle enable + force-idle` 进入 Doze（`mDeviceIdleMode=true`）后，Service 仍前台、WakeLock 保持、心跳计数持续增加、映射保持 ACTIVE；
- 设置页与诊断页真实显示 `Doze 是`、`Low Power Standby 不支持（Android 13+）`、`未加入白名单` 警告与厂商引导；
- 该 MuMu 模拟器在 `KEYCODE_POWER` / `KEYCODE_SLEEP` 与自动息屏超时后 `mWakefulness` 始终为 `Awake`（系统层限制，停止映射释放 WakeLock 后同样无法休眠），因此**真实熄屏 30 分钟**未能在模拟器完成，标记为未验证。

**真机待验证（PENDING）**：真实手机熄屏待机 30 分钟、Android 13+ Low Power Standby 实际行为与豁免、各厂商省电策略/自启动/后台冻结、蓝牙/USB 手柄在真实电源策略下的长时间运行。
