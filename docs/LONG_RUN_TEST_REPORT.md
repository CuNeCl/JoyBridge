# JoyBridge 长时间运行与后台稳定性测试报告

> 版本：v0.2（作者：CuNeCl）
> 测试日期：2026-12-20
> 设备环境：MuMu 12 模拟器 / Android 12（API 32）/ x86_64 / Root 标准 su（uid=0）/ SELinux Permissive / 内核 5.4.32 / 模拟器机型配置 OPPO / 手柄 `Xiaomi Joystick`（`/dev/input/event5`）/ 未加入电池优化白名单
> 说明：按用户要求，本轮在完成 27.5 分钟后台稳定性采样后停止长时间测试，**30 分钟完整后台长跑、真实熄屏待机、1h/3h/6h 连续映射及真机测试交由用户执行**；本报告如实记录已执行数据，未执行项明确标记为「未验证（交由用户）」。

## 1. 已执行测试与结果

### 1.1 测试 A：普通后台（实际执行 27.5 分钟，非完整 30 分钟）

流程：开始映射 → 确认通知与前台服务 → 切换到系统设置应用（JoyBridge 退到后台）→ 每 30 秒采样一次 Daemon 状态、应用/Daemon PID、前台服务、WakeLock。

采样日志：`build-native/soak_a.log`（时间 16:17:47 – 16:45:16，共 55 次采样）。

| 指标 | 结果 |
| --- | --- |
| 采样次数 | 55 次（每 30 秒） |
| 健康样本 | **55 / 55**：`svc=FG wl=HELD active=True exclusive=True state=RUNNING` |
| 应用进程 PID | 5012（全程不变） |
| Daemon 进程 PID | 5922（全程不变） |
| 映射会话 sessionId | 1 个（全程不变：`099a6f60-4c73-42e2-a984-4f8d2449b452`） |
| 心跳接受计数 | 17 → 347（+330 次 ≈ 27.5 分钟 × 12 次/分钟，与 5 秒间隔一致） |
| 心跳拒绝计数 | 0（全程） |
| Daemon 租约剩余 | 最小 40005 ms / 最大 44954 ms（稳定在 45 秒租约内，未接近超时） |
| WakeLock | 全程 `PARTIAL_WAKE_LOCK 'JoyBridge:MappingCpu'` 持有 |
| 前台服务 | 全程 `isForeground=true foregroundId=1001` |
| 重连次数 / Daemon 重启次数 | 0 / 0 |
| 心跳延迟（平均/最大） | 未采集（采样脚本未记录延迟；诊断页 `Heartbeat 状态` 可实时查看 `lastLatencyMs`） |
| 输入事件计数 / 手柄断开次数 | 未采集 / 0（`stop` 字段全程为空，无停止事件） |
| 虚拟键盘 / 虚拟鼠标 | 就绪（`uinput.keyboard=true, mouse=true`；设备列表中各 1 个，无重复） |

验收对照：映射 Active 持续、心跳 Healthy、独占有效、无心跳超时、无意外停止 —— 在已执行的 27.5 分钟内全部满足；完整 30 分钟及更长时长交由用户复测。

### 1.2 测试 B：Activity 销毁（已执行，通过）

- 开始映射后按返回键结束 `MainActivity`，桌面为前台；
- 12 秒后检查：`MappingService` 仍 `isForeground=true`，Daemon `heartbeatAcceptedCount` 4 → 6，`mappingActive=true`，租约剩余正常；
- 结论：Activity 销毁不影响 Service、心跳与映射。

### 1.3 测试 C：应用切换（已执行，通过）

- 映射中打开系统设置并停留 15 秒；
- 结果：`mappingActive=true, exclusive=true`，心跳 8 → 11，租约剩余 43s+，会话不变；
- 结论：切换其他应用不影响映射。

### 1.4 测试 E：系统 Doze（短时验证通过，长时交由用户）

- `adb shell dumpsys deviceidle enable` → `dumpsys deviceidle force-idle`；
- 结果：`mDeviceIdleMode=true`，`mState=IDLE`；Service 仍前台、`JoyBridge:MappingCpu` WakeLock 保持；20 秒内心跳 10 → 14；映射保持 ACTIVE；
- 设置页真实显示 `Doze（Device Idle）：是` 与 Doze 警告；
- 结论：模拟器短时 Doze force-idle 下服务/心跳/映射保持；更长 Doze 与真实省电策略交由用户验证。
- 测试后已执行 `dumpsys deviceidle unforce / disable` 与 `dumpsys battery reset`。

### 1.5 测试 F：Service 进程恢复（已执行，通过）

方法：`kill -9` 应用进程（模拟系统回收，非 `force-stop`）。

| 检查项 | 结果 |
| --- | --- |
| Android 是否重建 Service | ✅ 新应用进程 PID 26346（原 25604），`MappingService` 重新前台、通知恢复 |
| 是否识别原 Daemon | ✅ Daemon PID 仍为 26009，`sessionId` 保持 `c3e10511-7fc6-4001-a0e3-48dfdbe79078` |
| 是否恢复心跳 | ✅ `heartbeatAcceptedCount` 12 → 14（重建后继续递增），`mappingActive=true` |
| 是否重复启动 Daemon | ✅ 否（同一 Daemon PID） |
| 是否重复创建虚拟设备 | ✅ 否（`JoyBridge Virtual Keyboard` / `JoyBridge Virtual Mouse` 各 1 个） |
| 会话持久化 | ✅ `mapping_session.json`：`wasMappingActive=true`、`serviceRestartCount=1`、同一 sessionId |

补充：Daemon 崩溃恢复（`kill -9 joybridge-daemon`）亦已验证：自动重启新 Daemon（PID 26948）、新建 sessionId、重新独占 ACTIVE、心跳恢复、会话文件更新、无重复虚拟设备。

### 1.6 测试 D：屏幕关闭（未验证，环境限制 + 交由用户）

- 本 MuMu 12 模拟器在 `KEYCODE_POWER(26)`、`KEYCODE_SLEEP(223)`、`screen_off_timeout` 超时后 `mWakefulness` 始终为 `Awake`（`dumpsys power` 从未出现 `mLastSleepTime` 变化）；停止映射并确认 `JoyBridge:MappingCpu` 已释放后仍无法休眠，属于模拟器系统层限制，与 JoyBridge WakeLock 无关；
- 已验证：JoyBridge 仅持有 `PARTIAL_WAKE_LOCK`（不阻止正常熄屏），停止映射立即释放；代码按 `isInteractive` 派生 `SCREEN_OFF_ACTIVE` 通知/状态；
- **真实熄屏 30 分钟待机映射：未验证（交由用户真机执行）**。

### 1.7 测试 G：长时间稳定性（1h / 3h / 6h）（未验证，交由用户）

- 本轮仅执行 27.5 分钟后台采样；1 小时 / 3 小时 / 6 小时连续映射未执行，标记未验证；
- 不宣称无限待机；超过 45 秒无心跳时 Daemon 仍会按设计安全停止映射并释放按键/独占。

### 1.8 其他已验证相关场景

- 错误会话心跳：`MAPPING_SESSION_EXPIRED`，不刷新租约；乱序心跳：`HEARTBEAT_OUT_OF_ORDER`，`heartbeatRejectedCount` 增加；
- 前台服务通知：`channel=joybridge_background`，标题「JoyBridge 正在后台运行」，内容含手柄/配置/映射状态/服务/Daemon/心跳/CPU 唤醒，动作「打开应用」「停止映射」；
- 设置页与诊断页：设置页展示后台映射/屏幕关闭持续运行/自动恢复开关、WakeLock 状态、电源限制、电池优化入口与厂商引导；诊断页展示 Service/Heartbeat/WakeLock/Power/Daemon/Recovery 真实数据。

## 2. 交由用户执行的长跑测试步骤

### 2.1 真实熄屏 30 分钟（真机）

1. 打开 JoyBridge → 确认「后台运行与待机」中「后台映射」「屏幕关闭时保持映射」「系统回收服务后尝试恢复映射」均开启 → 首页开始映射；
2. 按电源键熄屏，确认 `adb shell dumpsys power | grep mWakefulness` 为 `Asleep`（或 `Dozing`），且 `dumpsys power | grep JoyBridge:MappingCpu` 显示持有；
3. 等待至少 30 分钟，期间可每隔 5 分钟检查：Daemon 状态（`joybridge-ctl status` 或诊断页）、心跳计数、映射是否 ACTIVE；
4. 点亮屏幕后检查映射仍 ACTIVE、通知状态正确、无「Daemon 心跳租约超时」错误；
5. 记录：Android 版本 / API Level / 手机型号 / 厂商 / 内核版本 / Root 类型 / SELinux 状态 / 电池优化状态。

### 2.2 1h / 3h / 6h 连续映射

每个阶段记录以下指标（可参考诊断页「后台运行诊断」与 `joybridge-ctl status`）：

```text
Service uptime
Daemon uptime
Heartbeat success count
Heartbeat failure count
Average heartbeat latency / Maximum heartbeat latency（诊断页 lastLatencyMs / 日志采样）
Reconnect count
Daemon restart count
WakeLock held duration
Controller disconnect count
Input event count
Virtual keyboard/mouse status
```

### 2.3 真机电源策略补充

- Android 13+：在设置页/诊断页确认 Low Power Standby 状态；若开启且未豁免，系统可能忽略 WakeLock，需在系统设置中豁免或接受限制；
- 各厂商（Xiaomi/Huawei/Honor/OPPO/OnePlus/vivo/Samsung 等）：按设置页厂商引导配置后台运行、电池无限制、自启动、锁定最近任务；
- 从最近任务划掉 JoyBridge 卡片：确认 Service/心跳/映射继续（`onTaskRemoved` 不停止映射）；
- 系统强行停止应用：JoyBridge 按设计不绕过，需用户手动重新打开并开始映射。

## 3. 结论

- 在模拟器已执行的 27.5 分钟后台采样中：**55/55 样本全部健康**，心跳持续（330 次，0 拒绝）、租约稳定（40–45 秒）、WakeLock 持续持有、独占 ACTIVE、无重连/无 Daemon 重启/无停止事件；
- 进程回收恢复、Daemon 崩溃恢复、Activity 销毁、应用切换、Doze force-idle 短时验证、会话校验均通过；
- 真实熄屏待机、Android 13+ Low Power Standby、1h/3h/6h 连续映射与真机厂商电源策略尚未验证，已按用户要求交接给用户执行，本报告不宣称无限待机。
