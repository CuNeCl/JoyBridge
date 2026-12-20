# JoyBridge 架构说明

## 1. 总体架构

```text
蓝牙/USB 手柄
   │  HID → Linux Input Subsystem
   ▼
/dev/input/event*  (evdev)
   │
   ▼  ┌────────────────────────────── joybridge-daemon（Root 独立进程，C++17）──────────────────────────────┐
      │ DeviceManager(inotify 热插拔) → EvdevDevice(非阻塞 read/epoll/EVIOCGRAB)                             │
      │        → InputTranslator(标准化/校准/组合扳机/SYN_DROPPED 重同步) → MappingEngine(配置驱动)         │
      │        → StateManager(输出引用计数) → UinputOutput → VirtualKeyboard / VirtualMouse (uinput)         │
      │ SocketServer(@joybridge-daemon-v1, SO_PEERCRED, 白名单) ←→ DaemonApp(会话租约/安全关闭/日志/诊断)   │
      └──────────────────────────────────────────────────────────────────────────────────────────────────────┘
   ▲  IPC（长度前缀 JSON）
   │
Android 应用进程（Kotlin + Compose）
   MappingService(前台服务/心跳/通知) ←→ DaemonConnectionManager ←→ ViewModel ←→ Compose UI
   RootManager(su) → DaemonInstaller(部署+自检) → DaemonController(启动/停止)
   ProfileRepository(Room) / SettingsRepository(DataStore)
   │
   ▼
Android Input System（EventHub → InputReader → InputDispatcher）→ 其他应用
```

设计原则：**底层引擎优先于 UI**。Native Daemon 不依赖 Compose/Activity，可脱离 APK 独立运行与测试；APK 只负责配置、管理、状态展示和生命周期。

## 2. Native Daemon 模块

| 模块 | 文件 | 职责 |
| --- | --- | --- |
| common | `Error`, `Logger`, `Time`, `InputCodes`, `Version` | 统一错误码/中文描述、环形日志缓冲、单调时钟、Linux 键码与手柄标准名映射 |
| device | `DeviceInfo`, `DeviceClassifier`, `EvdevDevice`, `DeviceManager` | 能力查询、手柄识别（EV_KEY+EV_ABS+特征按钮）、虚拟设备排除、身份指纹、inotify 热插拔与归组 |
| input | `InputNormalizer`, `DeadzoneProcessor`, `InputState`, `InputTranslator`, `ControllerInput` | 轴归一化/校准、死区与曲线、原始事件→标准输入、状态快照、SYN_DROPPED 重同步 |
| output | `UinputDevice`, `VirtualKeyboard`, `VirtualMouse`, `UinputManager`, `OutputSink` | UI_DEV_SETUP（回退 legacy）、虚拟键盘/鼠标创建与写入、能力注册 |
| engine | `MappingConfig`, `StateManager`, `StickToKeyboardController`, `MouseVelocityController`, `MappingEngine` | 配置解析校验、输出引用计数、WASD/方向键迟滞、鼠标速度模型、规则求值 |
| ipc | `Protocol`, `SocketServer`, `SocketClient` | 帧编解码、白名单/鉴权/限流/超时、事件推送 |
| daemon | `DaemonApp`, `Diagnostics`, `main` | 生命周期编排、epoll 输入循环 + 120Hz timerfd、会话租约、安全关闭、诊断/自检 CLI |

### 线程模型

- **主线程**：等待退出信号（`SIGTERM`/`SIGINT`/IPC `SHUTDOWN`），执行安全关闭。
- **Mapping 线程**：单线程 `epoll_wait` 同时监听 `eventfd`（控制唤醒）、`timerfd`（输出周期 tick）与活动输入设备 fd；输入读取、标准化、映射、输出在同一线程内完成，低延迟且无跨线程队列。
- **DeviceMonitor 线程**：inotify + 2 秒周期兜底扫描，设备增删/节点变化时回调 `DaemonApp::onDevicesChanged`。
- **IPC 线程**：poll 监听监听 fd、eventfd（事件队列唤醒）与客户端连接；解析请求并回调 `DaemonApp::handleRequest`。

全局状态由 `DaemonApp::mutex_` 保护，临界区只做内存操作与 uinput 写入，不做阻塞 IO。

## 3. Android 应用层

- **AppContainer**：手动依赖容器（Room 数据库、ProfileRepository、SettingsRepository、RootManager、DaemonClient、DaemonInstaller、DaemonController、DaemonConnectionManager）。
- **DaemonConnectionManager**：进程内状态中心，维护 `status / devices / inputState / lastError / serviceRunning / busy` StateFlow，并转发 IPC 事件到 UI。
- **MappingService**：前台服务（`specialUse` 类型，仅承载状态通知与 Daemon 生命周期管理，输入处理不在应用进程）。职责：
  - 处理 `START_SERVICE / START_MAPPING / START_TEST / STOP_MAPPING / EMERGENCY_STOP / STOP_SERVICE` 指令；
  - 启动时 `ensureConnected()`（部署+启动+连接 Daemon）并加载所选配置；
  - 每 2 秒发送 `HEARTBEAT` 并刷新状态（维持会话租约）；
  - 常驻通知显示当前手柄/配置/运行状态，提供「停止映射」「切换配置」「打开应用」操作。
- **Root 管理**：`RootManager` 通过可注入的 `CommandExecutor` 执行 `su -c`，识别 Magisk/KernelSU/APatch/标准 su；`DaemonInstaller` 从 `nativeLibraryDir/libjoybridge-daemon.so` 复制到候选目录并 `chmod 755` + `--self-test`；`DaemonController` 负责启动（nohup 后台）、IPC 探测、失败日志回传、停止（IPC SHUTDOWN + PID 文件兜底）。
- **数据层**：Room `profiles` 表存储配置 JSON 索引与元数据；DataStore 存 `selectedProfileId / exclusiveMode / autoStartOnBoot`；`ProfileJson` 严格编解码 + `ProfileValidator` 与 Native 同规则的校验；首次启动写入两个内置示例配置，可自由编辑/删除/恢复。
- **UI**：Compose + Material 3，中文优先，深浅色主题，手机底部导航 / 平板（≥600dp）NavigationRail。页面：首页、设备、手柄测试、映射编辑、配置管理、鼠标设置、诊断（含全局设置）。

## 4. 关键数据流

### 开始映射
`Dashboard → MappingService(ACTION_START_MAPPING)` → `ensureConnected()`（若未运行：部署 Daemon → 自检 → 启动 → IPC PING → SUBSCRIBE_EVENTS）→ 读取所选/默认配置 → `LOAD_PROFILE` → `START_MAPPING {exclusive, leaseMs}` → Daemon 打开手柄节点（可选 EVIOCGRAB）→ 注册 epoll + 启动 timerfd → 推送 `MAPPING_STARTED` → 服务通知更新。

### 停止 / 断开 / 异常
- 停止映射：`STOP_MAPPING` → Daemon 从 epoll 注销 → `engine.reset()` + `StateManager::releaseAll()` + `uinput.releaseAll()` → 取消 EVIOCGRAB → 关闭输入 fd → 推送 `MAPPING_STOPPED`。
- 手柄断开：Mapping 线程 read 返回 ENODEV/0 或 DeviceMonitor 报告移除 → 自动执行上述安全停止 → 推送 `DEVICE_DISCONNECTED` + `ENGINE_ERROR`。
- 应用进程消失：心跳停止 → 租约超时（默认 10 秒，`leaseMs` 可配）→ Daemon 自动安全停止映射并释放按键，保留日志并允许重连。

## 5. 构建与打包

- `app/src/main/cpp/CMakeLists.txt` 使用 `add_executable(joybridge-daemon ...)` 并通过 `OUTPUT_NAME "libjoybridge-daemon.so"` 让 AGP 将其打包到 APK 的 `lib/<abi>/`；`useLegacyPackaging = true` 使安装时解压到 `nativeLibraryDir`，供 Root 复制到可执行目录。
- `ANDROID_STL=c++_static` 静态链接 libc++，Daemon 独立运行不依赖额外 `.so`。
- 依赖：`nlohmann/json` 单头文件已 vendored 到 `app/src/main/cpp/third_party/nlohmann/json.hpp`（MIT）。

## 6. 输入隔离与独占架构（2026-12-20 更新）

```text
实体手柄多个 event 节点（同一物理 HID/USB/蓝牙设备）
        │  DeviceManager::scanAllDevices() 读取 EVIOCGNAME/EVIOCGID/EVIOCGPHYS/EVIOCGUNIQ/EVIOCGBIT/EVIOCGABS + sysfs realpath
        ▼
ControllerGroupScanner + PhysicalDeviceMatcher
        │  按 sysfsParent(HID/USB/uhid 实例) 优先，其次 uniq / phys 用并查集归组；
        │  同物理父设备下：手柄输入节点 → group.nodes（需要独占）
        │                  其他兄弟节点（键盘/媒体等）→ group.relatedNodes（仅审计/捕获）
        ▼
ControllerGroupGrabManager（全有或全无）
        │  IDLE → DISCOVERING → OPENING(全部节点同一 FD) → GRABBING(逐一 EVIOCGRAB) → ACTIVE
        │  任一节点打开/独占失败 → 回滚已抓取节点、关闭全部 FD、状态 FAILED（保留 failedNodes 诊断）
        ▼
DaemonApp::startMappingLocked（普通映射强制 observe=false → exclusive=true）
        │  仅在 grabManager 状态 ACTIVE 且 grabbedNodes == requiredNodes 后：
        │  注册 epoll → translator 绑定主节点 → EVIOCGKEY/EVIOCGABS 初始状态同步（不喂引擎）→ 启动 timer → RUNNING
        ▼
MappingEngine → StateManager → uinput 虚拟键盘/鼠标 → Android
```

- **强约束**：`mappingActive_ == true` 仅可能在独占全部成功后出现；普通映射不存在非独占降级路径。观察模式（`observe=true`）只允许手柄测试页使用，`inputIsolation.mode="OBSERVE"`、不调用 EVIOCGRAB。
- **热插拔**：`DeviceManager::refresh()` 比较每个 ControllerGroup 的节点路径集合（含 event 编号变化）。活动手柄节点集合变化时 `rebuildIsolationForActiveGroupLocked()` 释放旧独占并对新集合重新全有或全无独占；重建失败则安全停止并保留 `mappingState="FAILED"` 与失败节点诊断。活动手柄消失则安全停止并报 `INPUT_NODE_DISCONNECTED`。
- **输入来源追踪**：`RawEventRecord` 记录 devicePath/deviceName/groupId；`--verbose` 时输出 `InputTrace` 调试日志（timestamp/group/device/name/kind/code/raw/normalized/pressed）；IPC 提供 `GET_INPUT_GROUPS`（分组、逐节点审计、独占状态）与输入捕获指令。
- **Android 侧**：`DaemonStatus` 增加 `mappingState` 与 `inputIsolation`；首页展示「映射运行中 · 独占输入已启用 / 已屏蔽实体手柄原生输入 · 已接管 X/Y 个输入节点」或失败节点卡片；诊断页新增「输入隔离诊断」与「Android 原生手柄事件探针」（`NativeInputProbe` 统计到达 Activity 的 SOURCE_GAMEPAD/SOURCE_JOYSTICK 事件，独占生效时应保持为 0）。
- 详细根因证据见 `docs/INPUT_ISOLATION_AUDIT.md`。

## 7. Android 原生系统按键支持（2026-12-20 更新）

- **按键目录**：`common/InputCodes` 新增 Android Generic.kl 标准映射的 Android 原生按键（标准名 `ANDROID_*`，兼容 `KEYCODE_*` 别名）：
  `ANDROID_BACK(KEY_BACK=158)`、`ANDROID_MENU(KEY_MENU=139)`、`ANDROID_HOME(KEY_HOMEPAGE=172)`、`ANDROID_VOLUME_UP(KEY_VOLUMEUP=115)`、`ANDROID_VOLUME_DOWN(KEY_VOLUMEDOWN=114)`、`ANDROID_POWER(KEY_POWER=116)`、`ANDROID_SEARCH(KEY_SEARCH=217)`，以及 `ANDROID_APP_SWITCH(KEY_APPSELECT=580)`、`ANDROID_VOICE_ASSIST(KEY_VOICECOMMAND=582)`、`ANDROID_CAMERA`、`ANDROID_MUTE`、`ANDROID_MEDIA_PLAY_PAUSE/NEXT/PREVIOUS`、`ANDROID_SLEEP/WAKEUP`。
- **作为映射动作（输出）**：`action.type="key"` 的 `code` 使用 `ANDROID_*` 或 `KEYCODE_*` 即可通过虚拟键盘输出对应 Linux 键码，由 Android 系统原生处理；`hold` 模式保持按住时长（Android 原生识别 POWER/HOME 长按），`tap`/`short_press` 对应短按。
- **作为映射来源（输入捕获）**：`InputTranslator` 识别手柄/遥控器等实体设备发出的上述 Android 原生按键并标准化为 `ANDROID_*` 按钮事件；`MappingEngine` 新增 `android_key` 来源类型（与按钮同构）。未配置任何映射规则时自动**原生透传**到虚拟键盘（保持系统原生行为，按住即长按）；配置规则后由规则接管，不再透传原按键。
- **短按/长按区分**：新增 `short_press` 模式（松开时触发脉冲；若同一来源的 `long_press` 规则本次已触发则抑制短按）；`long_press` 保持按住期间的原生长按语义（`hold` 模式同样保持按键时长）。
- **虚拟键盘能力与重复**：`VirtualKeyboard` 仅注册键盘按键（`KEY_*` 0x01–0xFF + `KEY_APPSELECT`/`KEY_VOICECOMMAND`），不注册 `BTN_MOUSE/BTN_GAMEPAD/BTN_JOYSTICK`，避免被 Android 识别为手柄/鼠标设备（KeyEvent source 不再含 `SOURCE_GAMEPAD`）。通过 `EVIOCSREP` 动态控制内核长按重复：音量/方向/退格/翻页等可重复键启用 250ms/33ms 重复；`POWER/HOME/BACK/MENU/SEARCH/媒体键` 等保持单次按下（0/0），由 Android 原生识别长按（避免内核重复被误判为多次电源键触发相机手势）。
- **Android UI**：映射编辑器的动作选择新增「安卓系统键」分类（每项含中文名称、`KEYCODE_*` 标注与短按/长按说明，选中后显示详细说明与模式建议）；来源选择新增「安卓系统键」分类与实时捕获支持；模式列表新增「短按」；诊断页探针新增「虚拟键盘系统按键计数 / 最近系统按键事件」用于确认 Android 收到 `KEYCODE_BACK/MENU/SEARCH/...`。

## 8. 后台运行、心跳与待机可靠性架构（2026-12-20 更新）

详细设计见 `docs/BACKGROUND_EXECUTION.md`、`docs/HEARTBEAT_DESIGN.md`、`docs/POWER_MANAGEMENT.md`、`docs/RECOVERY_STRATEGY.md`，审计见 `docs/BACKGROUND_EXECUTION_AUDIT.md`。

```text
UI（Activity/Compose，只发指令 + 只读订阅）
   │ Intent：START/STOP/RESTART/SELECT_PROFILE/QUERY_STATUS/UPDATE_CONFIGURATION/EMERGENCY_STOP
   │ StateFlow：BackgroundStatusRepository（Service/Heartbeat/Daemon/WakeLock/Power/Recovery/Error）
   ▼
MappingService（connectedDevice 前台服务，前置权限不足回退 specialUse；ServiceScope = SupervisorJob + IO）
   ├── HeartbeatManager（唯一 HeartbeatOwner；5s 心跳 / 45s 租约；HEALTHY/DEGRADED/RECONNECTING/RECOVERING/FAILED；真实成功才更新指标）
   ├── DaemonRecoveryManager（1/2/4/8/10s 退避；GET_STATUS 识别原会话→只恢复心跳；Daemon 退出才完整重启并新建会话；5 分钟最多 3 次；Root/设备/独占失败不重试）
   ├── MappingSessionStore（files/mapping_session.json，原子写入；用户意图/配置/会话，真实状态以 IPC 为准）
   ├── WakeLockManager（仅 PARTIAL_WAKE_LOCK，tag JoyBridge:MappingCpu；映射 ACTIVE 且用户开启时持有；停止/失败/关闭/销毁立即释放）
   ├── NotificationController（专用 Channel joybridge_background；STARTING/RUNNING/BACKGROUND_RUNNING/SCREEN_OFF_ACTIVE/RECONNECTING/RECOVERING/DEGRADED/FAILED/STOPPED 真实状态）
   ├── PowerStateMonitor / BatteryOptimizationManager / BackgroundPolicyManager（Doze/Light Doze/省电/Low Power Standby/白名单/OEM 引导）
   └── 监控任务：connectionMonitor(5s) / watchdog(2s，10s 刷新电源) / diagnostics(2s) / settings / events
   ▼
Daemon（HeartbeatLease：sessionId + sequence + resetSequence + CLOCK_BOOTTIME；flock 单实例；START_MAPPING 同会话幂等）
```

- **心跳责任主体**：`MappingService` 独立 `serviceScope`；UI 不创建/启动心跳，Activity 销毁/ViewModel 销毁/Compose 重组不影响心跳；
- **时钟**：Native 租约/运行时长用 `CLOCK_BOOTTIME`；映射引擎短周期用 `CLOCK_MONOTONIC`；Android 用 `SystemClock.elapsedRealtime()`；两侧时间戳不直接比较；
- **会话归属**：每次映射生成 UUID sessionId；Daemon 只接受当前会话且序号递增的心跳（`resetSequence` 仅用于新 Service 实例恢复同一会话），拒绝旧会话/乱序且不刷新租约；`MAPPING_STOPPED` 带 `code`；
- **服务重建**：`START_STICKY` + `intent == null → ACTION_RESTORE`；校验 Root 与原 Daemon 会话；原会话仍在映射则只恢复心跳（不重复 uinput/独占）；Daemon 退出才重启并新建会话；自动恢复关闭则清理会话并明确退出；`onTaskRemoved` 不 `stopSelf`，`stopWithTask=false`；
- **安全约束保留**：45s 租约（非数小时）、Watchdog 超时仍安全停止、独占全有或全无不变、不关闭 SELinux、不绕过系统强制停止、不使用 WorkManager 代替实时心跳；
- **UI**：新增设置页「后台运行与待机」（后台映射/屏幕关闭持续运行/自动恢复/开机自启、WakeLock 与电源状态、电池优化入口、厂商后台限制引导、诊断摘要）；诊断页新增「后台运行诊断」（Service/Heartbeat/WakeLock/电源/Daemon/自动恢复）与包含后台 JSON 的「复制诊断报告」；配置/鼠标/设备变更与手柄测试启停改为经 Service 指令。
