# 开发日志（DEVELOPMENT_LOG）

## 2026-12-20：Phase 0 → Phase 3 MVP 闭环实现与验证

### 完成的功能

**Phase 0：工程与环境诊断**
- 检查环境：JDK 17、Android SDK（platforms android-36/36.1，build-tools 35/36/37）、NDK 25/27/28（使用 27.0.12077973）、CMake 3.22.1、Gradle 8.14.2（wrapper 缓存）、adb 连接模拟器（Android 12 / SDK 32 / x86_64 系统镜像但内核报告 aarch64 / root su / SELinux Permissive / `/dev/uinput` 存在）。
- 初始化 Android Studio 工程（Kotlin 2.1.0 + AGP 8.7.3 + KSP 2.1.0-1.0.29 + Compose BOM 2024.12.01 + Room 2.6.1 + DataStore 1.1.1 + kotlinx.serialization 1.7.3），版本目录 `gradle/libs.versions.toml`，`local.properties` 指向本机 SDK，构建时通过 `JAVA_HOME` 指定 JDK 17。
- 创建文档骨架与配置示例（`configs/default/desktop_control.json`、`fps_wasd.json`）。

**Phase 1：Native 输入核心（C++17，独立可执行文件）**
- 公共层：统一错误码与中文描述（`common/Error`）、环形日志（`Logger`）、单调时钟（`Time`）、Linux 键码/标准手柄名目录（`InputCodes`）。
- 设备层：`DeviceInfo`（能力/身份指纹/传输类型）、`DeviceClassifier`（能力识别手柄、排除触摸屏/鼠标/JoyBridge 虚拟设备）、`EvdevDevice`（RAII open/ioctl/非阻塞 read/EVIOCGRAB/EVIOCGKEY/EVIOCGABS）、`DeviceManager`（扫描、按 phys/uniq 归组、inotify + 2s 兜底热插拔）。
- 输入层：`InputNormalizer`（双极/单极/组合扳机/十字键/校准）、`DeadzoneProcessor`（径向/方形死区 + gamma）、`InputState`、`InputTranslator`（事件标准化、虚拟 DPAD 合并、SYN_DROPPED 重同步、校准累积）。
- 输出层：`UinputDevice`（UI_DEV_SETUP + legacy 回退，errno 诊断）、`VirtualKeyboard`（全 KEY_* 能力、去重、releaseAll）、`VirtualMouse`（REL_X/Y/WHEEL/HWHEEL + 5 键）、`UinputManager`/`UinputOutput`。
- 引擎层：`MappingConfig`（JSON 严格解析 + 校验 + toJson）、`StateManager`（输出引用计数、releaseAll 幂等）、`StickToKeyboardController`（方向化迟滞、斜向）、`MouseVelocityController`（死区→曲线→灵敏度/加速度→dt→位移）、`MappingEngine`（全部模式、组合键与抑制、摇杆鼠标/滚轮/WASD/方向键、扳机迟滞、小数累积、reset 释放）。
- IPC：`Protocol`（4 字节大端长度 + JSON，版本/长度校验）、`SocketServer`（抽象 Socket、SO_PEERCRED UID 校验、白名单、连接/长度/超时限制、事件推送）、`SocketClient`。
- Daemon：`DaemonApp`（epoll + timerfd 输入循环、设备热插拔、映射生命周期、会话租约 Watchdog、紧急停止、安全关闭、PID 文件、日志/诊断/校准/配置热更新指令）、`Diagnostics`（真实系统信息、uinput 真实创建测试、自检）、`main`（`--version/--help/--diagnostics [--json]/--self-test/--daemon`）。

**Phase 2：映射引擎**
- 配置驱动全部映射；支持 BUTTON/STICK/HAT/TRIGGER/AXIS 来源与 KEY/KEY_COMBINATION/MOUSE_BUTTON/MOUSE_MOVE/MOUSE_SCROLL/WASD/ARROW_KEYS 动作；模式 hold/toggle/tap/double_tap/long_press/repeat/analog/threshold；组合键 require 与顺序无关求值、普通规则抑制；多输入源引用计数；配置校验（版本/字段/范围/非法键码/冲突/迟滞关系）。

**Phase 3：Android 应用**
- 数据层：Room `profiles` 表、`ProfileDao`、`ProfileRepositoryImpl`（首次种子、校验保存、复制、重命名、设默认、删除自动迁移默认、导入失败不覆盖/重名自动后缀、导出、恢复默认保留自定义）、`ProfileJson` 严格序列化、`ProfileValidator`、`SettingsRepository`（DataStore：selectedProfileId/exclusiveMode/autoStartOnBoot）、`DefaultProfiles`、`MappingEditorRules`。
- IPC 客户端：`IpcCodec`、`DaemonClient`（LocalSocket 抽象命名空间、按 id 多路复用、事件 SharedFlow、自动断线失败处理、全部指令封装）、`DaemonEvents`/`DaemonJson`。
- Root 与 Daemon 管理：`RootManager`（可注入 CommandExecutor，检测标准 su/Magisk/KernelSU/APatch、SELinux、上下文、AVC）、`DaemonInstaller`（候选目录部署 + chmod + `--self-test` + 复用已验证二进制）、`DaemonController`（nohup 启动 + IPC 探测 + 日志回传 + SHUTDOWN/PID 兜底停止）、`DaemonConnectionManager`（状态中心）。
- 前台服务：`MappingService`（START_SERVICE/START_MAPPING/START_TEST/STOP_MAPPING/EMERGENCY_STOP/STOP_SERVICE、心跳与状态刷新、通知更新与取消）、`NotificationHelper`（常驻通知含手柄/配置/状态与 3 个操作）、`BootReceiver`（默认关闭）。
- Compose UI：主题（深浅色 Material3）、`GamepadVisual`（可点击/实时高亮手柄布局）、首页 Dashboard、设备页（能力/原始节点/选择设备）、手柄测试页（实时布局/轴数值/原始事件/观察模式）、映射编辑（槽位点击/实时捕获/手动选择/组合修饰/动作与模式选择/高级参数/热更新）、鼠标设置（参数滑块/响应曲线预览/规则灵敏度与反转/校准）、配置管理（增删改复制默认导入导出恢复）、诊断页（系统/Root/SELinux 上下文与 AVC/uinput/evdev/Socket/Daemon/日志/复制报告/全局设置/停止服务）、自适应导航（底部栏/侧边 Rail）。

### 新增文件（主要）

- Native：`app/src/main/cpp/common/{Error,Logger,Time,InputCodes,Version}.{h,cpp}`、`device/{DeviceInfo,DeviceClassifier,EvdevDevice,DeviceManager}.{h,cpp}`、`input/{ControllerInput,InputNormalizer,DeadzoneProcessor,InputState,InputTranslator}.{h,cpp}`、`output/{OutputSink,UinputDevice,VirtualKeyboard,VirtualMouse,UinputManager}.{h,cpp}`、`engine/{MappingConfig,StateManager,StickToKeyboardController,MouseVelocityController,MappingEngine}.{h,cpp}`、`ipc/{Protocol,SocketServer,SocketClient}.{h,cpp}`、`daemon/{DaemonApp,Diagnostics,main}.{h,cpp}`、`CMakeLists.txt`、`third_party/nlohmann/json.hpp`。
- Android：`MainActivity.kt`、`JoyBridgeApp.kt`、`di/AppContainer.kt`、`domain/model/{ProfileModels,BridgeModels,KeyCatalog,MappingEditorRules}.kt`、`domain/repository/ProfileRepository.kt`、`data/{DefaultProfiles.kt,serializer/ProfileJson.kt,serializer/ProfileValidator.kt,database/ProfileEntity.kt,database/JoyBridgeDatabase.kt,datastore/SettingsRepository.kt,repository/ProfileRepositoryImpl.kt}`、`ipc/{Protocol,DaemonEvents,DaemonClient}.kt`、`root/{RootManager,DaemonInstaller,DaemonController}.kt`、`service/{DaemonConnectionManager,NotificationHelper,MappingService,BootReceiver}.kt`、`ui/theme/Theme.kt`、`ui/components/{Common,GamepadVisual}.kt`、`ui/{dashboard,devices,controller,mapping,mouse,profiles,diagnostics,navigation}/*.kt`、`AndroidManifest.xml`、`res/`。
- 测试：`tests/native/{CMakeLists.txt,TestHarness.h,MockOutputSink.h,test_axis_normalizer.cpp,test_state_manager.cpp,test_mapping_engine.cpp,test_config.cpp,test_input_translator.cpp,test_protocol.cpp,test_ipc_integration.cpp,test_device_uinput_integration.cpp,joybridge-ctl.cpp,run_tests.ps1}`、`tests/integration/{test_evdev.sh,test_uinput.sh,test_full_mapping.sh}`、`tests/fixtures/{sample_controller.json,sample_events.json}`、`app/src/test/java/com/joybridge/{ProfileValidatorTest,IpcProtocolTest,RootManagerTest,ProfileRepositoryTest,MappingEditorRulesTest}.kt`。
- 文档与配置：`README.md`、`docs/{ARCHITECTURE,INPUT_SUBSYSTEM,MAPPING_ENGINE,IPC_PROTOCOL,CONFIG_SCHEMA,ROOT_SETUP,COMPATIBILITY,DEVELOPMENT_LOG}.md`、`configs/default/{desktop_control.json,fps_wasd.json}`、`gradle.properties`、`local.properties`、`.gitignore`。

### 修改文件（迭代中修复）

- `DeviceClassifier.cpp`：补充 `<cctype>`。
- `InputTranslator.cpp`：补充 `Time.h`。
- `DeadzoneProcessor`：测试暴露斜向超界方向问题，改为分量钳制 + 单位圆归一化并更新测试预期。
- `StickToKeyboardController.cpp`：修复 `fabs` 导致同一轴同时触发相反方向（W 与 S 同时按下）的缺陷，改为方向化幅度判断。
- `StateManager.cpp`：`releaseAll()` 无持有输出时提前返回（幂等）。
- `EvdevDevice.cpp`：修复 `EVIOCGKEY` 返回值判断（成功返回字节数 > 0，原判断 `!= 0` 误判失败）。
- `MappingConfig.cpp`：解析时填充 `key` 动作键码与 `mouse_button` 动作代码；冲突判定加入动作签名（允许同一按键映射多个不同动作）；补充冲突键生成。
- `DaemonApp.cpp`：新增 PID 文件写入/清理；修正映射启动日志措辞（独占/非独占）。
- `MappingEngine.cpp`：方向键规则（WASD/方向键）在 hold/analog 模式下均由 tick 更新。
- `MappingConfig`/`ProfileValidator`/`MappingEditorRules`：编辑器纯逻辑抽取以便单元测试。
- `JoyBridgeRoot.kt`：修复底部导航 `popUpTo + saveState + restoreState` 导致点「首页」被恢复到其他页面的问题，改为 `popUpTo("dashboard") + launchSingleTop`。
- `GamepadVisual.kt`：加宽 SELECT/START 槽位避免文字截断；修复 KDoc 中 `*/` 提前结束注释的语法错误。
- `ProfilesViewModel.kt`：恢复默认示例后若 Daemon 已连接则热加载默认配置。
- `MappingService.kt`：`onDestroy` 显式取消通知。
- `DefaultProfiles.kt`：`const val` 改为 `val`（`trimIndent()` 非常量）。
- `ProfileRepositoryImpl.kt`：构造注入 DAO + 事务执行器以支持 JVM 单元测试。
- 测试预期修正：`test_axis_normalizer` 超界方向用例、`test_config` 冲突用例改为完全重复动作、`test_mapping_engine`/`test_input_translator` 等；`ProfileValidatorTest` 内置配置解构修正；`MappingEditorRulesTest` 扳机动作类型断言修正；`ProfileRepositoryTest` 至少保留一个配置断言修正。

### 实际测试命令与结果

1. **Native 构建（NDK 交叉编译）**
   - 命令：`cmake -S app/src/main/cpp -B build-native/x86_64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=<ndk>/build/cmake/android.toolchain.cmake -DANDROID_ABI=x86_64 -DANDROID_PLATFORM=android-26 -DANDROID_STL=c++_static && cmake --build build-native/x86_64`
   - 结果：✅ 成功生成 `libjoybridge-daemon.so`（独立可执行文件，x86_64 2,133,992 字节；arm64-v8a 由 Gradle 构建 2,160,480 字节）。
2. **Native 单元/模拟测试（模拟器 root 运行）**
   - 命令：`pwsh -File tests/native/run_tests.ps1`
   - 结果：✅ 全部通过：8 个程序 / 45 个用例 / 401 项检查：
     - test_axis_normalizer 10 tests / 54 checks
     - test_state_manager 3 / 25
     - test_mapping_engine 11 / 93
     - test_config 6 / 42
     - test_input_translator 4 / 39
     - test_protocol 5 / 55
     - test_ipc_integration 2 / 27
     - test_device_uinput_integration 4 / 66
3. **Phase 0 诊断（模拟器 root）**
   - 命令：`su -c '/data/local/tmp/joybridge/bin/joybridge-daemon --diagnostics'`
   - 结果：✅ Android 12 (SDK 32)、Root Available (euid=0)、SELinux Permissive、6 个 evdev 设备、Xiaomi Joystick 识别为手柄（A/B/C/X/Y/Z/LB/RB/LT/RT/SELECT/START/MODE/DPAD + 双摇杆/扳机/十字键轴）、Uinput Keyboard OK / Mouse OK、Socket not running、Environment inspection completed.
4. **Phase 1 自检**
   - 命令：`su -c '.../joybridge-daemon --self-test'`
   - 结果：✅ `self-test OK: evdev_devices=6, uinput keyboard/mouse created and destroyed`
5. **集成脚本（模拟器 root）**
   - `sh /data/local/tmp/test_evdev.sh` → ✅ PASS 扫描到 6 个 evdev 输入设备，Controller 0: Xiaomi Joystick
   - `sh /data/local/tmp/test_uinput.sh` → ✅ PASS uinput 虚拟键盘与虚拟鼠标可创建并销毁
   - `sh /data/local/tmp/test_full_mapping.sh` → ✅ PASS 手柄 X 键 -> 虚拟键盘 KEY_ENTER 端到端映射成功
6. **手动端到端验证（`sendevent` 向模拟器手柄节点 event5 注入事件 + `getevent` 观察虚拟设备 event6/event7）**
   - A(304) → 虚拟鼠标 `BTN_MOUSE`(BTN_LEFT) DOWN/UP ✅
   - 左摇杆 `ABS_X=1000000` → 虚拟鼠标 `REL_X` 连续输出（0x0e/0x0f/0x10… ≈ 120Hz）✅
   - X(307) → 虚拟键盘 `KEY_ENTER` DOWN/UP ✅
   - LB(310)+A(304) → `KEY_LEFTCTRL` DOWN + `KEY_C` DOWN/UP，随后 LB 释放 `KEY_LEFTCTRL` UP；期间未触发 A 的鼠标左键（组合抑制）✅
   - 十字键 `ABS_HAT0Y=-1` → `KEY_UP` DOWN/UP ✅
   - `--exclusive` 启动 → `exclusive=true`、映射正常；停止后释放 ✅
   - 心跳超时（leaseMs=1500）→ 1.5s 后日志「应用心跳超时，进入安全停止状态」，状态 mappingActive=false、heldKeys=0 ✅
   - IPC `SHUTDOWN` → 销毁虚拟键盘/鼠标并退出 ✅
7. **Android 构建与单元测试**
   - 命令：`.\gradlew.bat :app:testDebugUnitTest :app:assembleDebug :app:assembleRelease --console=plain`
   - 结果：✅ BUILD SUCCESSFUL；Kotlin 单元测试 33 个全部通过；Debug APK 19,648,308 字节（含 `lib/arm64-v8a/libjoybridge-daemon.so` 与 `lib/x86_64/libjoybridge-daemon.so`）；Release 未签名 APK 12,652,670 字节。
8. **APK 安装后 UI 全流程（模拟器，adb + uiautomator 文本定位 + 截图）**
   - 安装 `app-debug.apk`，首次启动弹出 Root 授权，选择「永久记住选择 + 允许」。
   - 首页：Root 状态「可用 · 标准 su（uid=0）」；点击「启动并开始映射」→ 应用经 su 部署 Daemon 到 `/data/local/tmp/joybridge/bin/joybridge-daemon`（自检通过）并启动 → 首页显示 Daemon 运行中 v0.1.0-mvp、当前手柄 Xiaomi Joystick、当前配置 桌面控制 12 条映射、映射状态 已启用、引擎状态 虚拟键盘/虚拟鼠标就绪、最近错误 无；按钮变为「停止映射」。
   - 通知：`dumpsys notification` 确认 `com.joybridge` 前台通知（channel=joybridge_mapping，3 个 actions）。
   - 应用退到后台（HOME）等待 12 秒后注入事件：X → KEY_ENTER、A → BTN_LEFT、左摇杆 → REL_X 正常（心跳维持租约）。
   - 手柄测试页：实时布局高亮 A 键、左摇杆圆点偏移，显示「当前按下：A」、左摇杆 X +0.600；原始事件日志显示事件。
   - 映射编辑页：手柄布局中已有映射槽位高亮；点击 MODE 槽位 → 动作选择对话框（键盘按键/组合键/鼠标按键、分类键码网格、触发模式）→ 选择「空格 Space」→ 保存映射 → 提示「已保存映射」；Daemon 日志「已加载配置 desktop_control，规则数 13」；注入 MODE(316) → 虚拟键盘 `KEY_SPACE` DOWN/UP（热更新生效）。
   - 配置管理页：显示内置配置卡片与操作按钮；「恢复默认示例」→ 提示「已恢复默认示例配置」，桌面控制恢复 12 条映射。
   - 诊断页：显示 Android 12（SDK 32）、OPPO 模拟器机型配置、ABI、架构 aarch64、内核 5.4.32、Root 可用、SELinux Permissive、设备上下文（event0–7 input_device、/dev/uinput uhid_device）、AVC 记录（Permissive 下可见）、全局设置开关、复制诊断报告、停止服务。
   - 首页紧急停止：Daemon 日志「紧急停止: 用户触发紧急停止」，首页映射状态回到「待机」、按钮回到「开始映射」。
   - 诊断页「停止服务」：Daemon 日志「收到退出信号 → 销毁虚拟键盘/鼠标 → 安全退出」，进程退出。
   - 手柄测试页「开始测试」（观察模式）：状态「观察模式运行中（不独占设备，不产生系统输入）」，注入 A/摇杆后 UI 实时显示；离开测试页自动停止观察模式（日志「停止映射: 用户停止映射」）。

### 尚未解决的问题 / 未验证项

1. **真机未验证**：所有实测均在 Android 12 x86_64 模拟器（SELinux Permissive）完成；物理手机（尤其 Enforcing SELinux、Magisk/KernelSU/APatch 不同 su 域）与实体蓝牙/USB 手柄需按 `docs/COMPATIBILITY.md` 清单验收。
2. 观察模式下原始手柄事件会继续进入 Android 系统（例如注入 A 可能被系统当作确认键触发焦点操作），这是观察模式的预期行为；正式映射建议开启独占模式避免重复触发。
3. 独占模式未实现未映射输入透传（需虚拟手柄重输出）。
4. 组合扳机轴、非标准扳机初值、不同厂商轴极性需真机校准与验证。
5. 多手柄同时映射、自动切换配置（前台应用）、宏/序列/层切换、Magisk Module 未实现。
6. 性能延迟未在真机量化测量（未编造数值）。
7. Release APK 未签名；上架 Play 需评估 `specialUse` 前台服务类型。
8. 配置切换（如删除当前选中配置）后 `selectedProfileId` 可能指向已删除项，服务加载时会回退到默认配置；未做额外持久化清理。

### 下一阶段任务

- **真机验证与兼容性修复**：按 COMPATIBILITY 清单在 2–3 台不同厂商 Root 真机（Magisk/KernelSU）上测试蓝牙/USB 手柄；完善 Enforcing SELinux 最小策略与诊断；记录真机延迟测量数据。
- **Phase 4 高级功能**：
  - 自动配置切换（UsageStatsManager / 可选 AccessibilityService，手动模式优先，切换先释放旧输出）；
  - 宏 / 动作序列 / 层切换（LAYER_SWITCH）与按键录制；
  - 多手柄同时映射与独立配置；
  - 高级鼠标（动态加速度档位、精细控制、肩键临时改灵敏度）；
  - 未映射输入通过虚拟手柄透传；
  - 可选 Magisk Module（开机启动、守护、卸载清理，不成为 APK 必需依赖）。
- **稳定性与发布**：压力测试（长时间运行、快速断连、IPC 断线、进程回收）、崩溃恢复、配置迁移、Release 签名与安装/故障排查文档完善。

## 2026-12-20（第二轮）：物理手柄全局输入独占与原始事件屏蔽修复

### 问题与根因

用户实测发现普通启动映射后实体手柄原始输入仍传递给 Android，与映射动作同时发生。审计结论（完整证据见 `docs/INPUT_ISOLATION_AUDIT.md`）：

1. 普通映射默认未执行 EVIOCGRAB：`DaemonConnectionManager.startMapping` 使用 `settings.exclusiveMode`（默认 false），Daemon 仅在 `exclusive=true` 时 grab；观察模式与普通映射共用启动路径，可静默降级为非独占。
2. `DeviceManager` 仅按完整手柄节点与 `uniq/phys/name+vid+pid` 归组，未读取 sysfs 物理父级；仅轴/仅按钮子节点被遗漏，多节点实体手柄无法完整独占，同型号手柄存在误合并风险。
3. 缺少隔离状态机与全有或全无约束：无 required/grabbed/failedNodes 状态，失败无节点级诊断，UI 无法反映真实独占情况。
4. 热插拔时活动手柄节点集合变化不会重建独占。
5. 缺少输入来源追踪与审计/捕获命令。
6. 检查确认旧 `EvdevDevice` 已是单 FD（grab/read 同一 evdev client），此项不是根因，但已补充断言与双客户端内核测试固化。

### 完成的功能与修改

- **物理关联与分组**：新增 `device/ControllerGroupScanner.{h,cpp}`（`PhysicalDeviceMatcher` + `ControllerGroupScanner`）；`EvdevDevice` 解析 `/sys/class/input/eventX/device` realpath 与 `sysfsParent`；`DeviceInfo` 增加 `sysfsPath/sysfsParent` 并用于身份锚点；`DeviceClassifier::isGamepadInputNode()` 识别手柄输入节点（含仅轴/仅按钮子节点，排除触摸屏/键盘/鼠标/绝对鼠标/JoyBridge 虚拟设备）；`ControllerGroup` 增加 `relatedNodes`（同物理父设备非手柄节点，仅审计/捕获）；`DeviceManager` 委托 scanner，refresh 比较节点路径集合（含 event 编号变化）。
- **独占管理器**：新增 `device/ControllerGroupGrabManager.{h,cpp}`：状态机 IDLE/DISCOVERING/OPENING/GRABBING/ACTIVE/FAILED/RELEASING；全有或全无；失败回滚（ROLLED_BACK/FAILED/NOT_ATTEMPTED 节点状态）；FD 统一 RAII；`lastGrabFd()` 断言；观察模式不 grab。
- **错误码**：`common/Error.{h,cpp}` 新增 `EXCLUSIVE_INPUT_FAILED / CONTROLLER_GROUP_NOT_FOUND / INPUT_NODE_OPEN_FAILED / INPUT_NODE_GRAB_FAILED / INPUT_NODE_DISCONNECTED / INPUT_GROUP_CHANGED / PARTIAL_GRAB_ROLLBACK`。
- **Daemon 生命周期重构**（`daemon/DaemonApp.{h,cpp}`）：普通映射强制独占；启动顺序 = 选组 → GrabManager.acquire(全节点) → epoll 注册 → translator 绑定 → 独占后初始状态同步（`InputTranslator::resync(..., initialSync=true)` 只更新快照不喂引擎）→ timer → `mappingState=RUNNING`；停止顺序 = 停引擎/释放虚拟键 → 取消全部 EVIOCGRAB → 关闭 FD；热插拔节点集合变化时 `rebuildIsolationForActiveGroupLocked` 重新全有或全无独占，失败安全停止并保留 FAILED 诊断；新增 `mappingState`、`inputIsolation` 状态；新增输入来源字段（devicePath/deviceName/groupId）与 `--verbose` InputTrace 日志；新增 `GET_INPUT_GROUPS / START_INPUT_CAPTURE / STOP_INPUT_CAPTURE / GET_INPUT_CAPTURE` 指令与输入捕获实现；`GET_DIAGNOSTICS` 增加 `inputAudit/inputGroups`。
- **IPC**：`Protocol.cpp` 白名单加入新指令；`DaemonStatus` 扩展 `mappingState/inputIsolation`；失败响应 data 带 `inputIsolation/failedNodes`。
- **joybridge-ctl**：新增 `input-groups / input-audit / input-capture / isolation / hold-grab`（测试辅助）；`start` 默认独占。
- **Android**：
  - `BridgeModels.kt`：新增 `IsolationNodeDto/InputIsolationDto/InputNodeAuditDto`、`DaemonStatus.mappingState/inputIsolation`、`DiagnosticsReportDto.inputAudit/inputGroups`、`RawEventDto` 来源字段、新错误码中文映射。
  - `DaemonConnectionManager.startMapping` 始终 `exclusive=true`，失败拉取 FAILED 状态；`MappingService` 普通映射不再读取 `exclusiveMode` 设置，失败刷新状态；`MappingService` 仅 `ACTION_START_TEST` 使用观察模式。
  - `NativeInputProbe` + `MainActivity.dispatchKeyEvent/dispatchGenericMotionEvent`：Android 应用层原生手柄事件探针。
  - `DashboardScreen/ViewModel`：显示「正在建立手柄独占… / 映射运行中 · 独占输入已启用 / 无法启用独占输入 / 映射已停止 · 实体手柄原生输入正常」与「已屏蔽实体手柄原生输入 · 已接管 X/Y 个输入节点」；失败时显示红色卡片与失败节点路径/errno；按钮 busy 态；说明普通映射始终独占。
  - `DiagnosticsScreen`：新增「输入隔离诊断」（控制器、ControllerGroupId、模式、状态、需要/已独占节点、失败节点、逐节点 EVIOCGRAB 状态、输入节点审计）与「Android 原生手柄事件探针」（按键/运动事件计数、最近事件、重置）；移除「默认使用独占模式」开关。
- **测试**：新增 Native 测试 `test_controller_group.cpp`（8 用例）、`test_grab_manager.cpp`（7 用例）、`test_exclusive_state.cpp`（4 用例）、`test_grab_rollback.cpp`（2 用例）、`test_exclusive_isolation.cpp`（3 用例，含真实双 evdev 客户端内核级隔离验证与真实手柄节点验证）、`DeviceTestUtils.h`；更新 `test_protocol`、`run_tests.ps1`、`tests/native/CMakeLists.txt`；新增集成脚本 `tests/integration/test_exclusive_isolation.sh` 并增强 `test_full_mapping.sh` 校验 EXCLUSIVE/ACTIVE；新增 Kotlin `IsolationModelsTest.kt`（6 用例）并更新 `IpcProtocolTest`。
- **文档**：新增 `docs/INPUT_ISOLATION_AUDIT.md`；更新 `ARCHITECTURE.md / INPUT_SUBSYSTEM.md / MAPPING_ENGINE.md / IPC_PROTOCOL.md / COMPATIBILITY.md / DEVELOPMENT_LOG.md / README.md`。

### 测试命令与结果

1. Native 全量回归：`pwsh -NoProfile -File tests/native/run_tests.ps1`
   - 结果：✅ 13 个测试程序全部通过（原 8 个 + 新增 5 个）：69 个用例，680 项检查（原 8 个程序 44 用例 / 360 检查全部回归通过；新增 5 个程序 25 用例 / 320 检查）。
2. Kotlin 单元测试：`.\gradlew.bat :app:testDebugUnitTest`
   - 结果：✅ 39 个测试全部通过（原 33 + 新增 IsolationModelsTest 6）。
3. 模拟器 daemon/ctl 端到端（Android 12 x86_64，root，SELinux Permissive，Xiaomi Joystick `/dev/input/event5`）：
   - 普通启动：`inputIsolation.mode=EXCLUSIVE, state=ACTIVE, requiredNodes=1, grabbedNodes=1, nodes[0]={path:/dev/input/event5, grabbed:true, state:GRABBED}`。
   - 独占期间第二客户端 `getevent /dev/input/event5` 无任何事件；注入 X → 虚拟键盘 `KEY_ENTER DOWN/UP`。
   - 停止映射后第二客户端收到 `BTN_NORTH DOWN/UP`（原始输入恢复）。
   - 观察模式：`mode=OBSERVE, state=ACTIVE, requiredNodes=0, grabbedNodes=0`，第二客户端收到 `BTN_GAMEPAD` 原始事件。
   - `input-capture`：nodeCounts 记录 event5 事件数，事件含 devicePath/deviceName/groupId。
   - 失败路径：`joybridge-ctl hold-grab /dev/input/event5` 占用时 `START_MAPPING` 返回 `INPUT_NODE_GRAB_FAILED`（errno=16 EBUSY，failedNodes 含 event5），`mappingActive=false`、`mappingState=FAILED`；释放后重试成功。
4. 集成脚本：`sh /data/local/tmp/test_full_mapping.sh` → PASS；`sh /data/local/tmp/test_exclusive_isolation.sh` → PASS（独占期间原始事件屏蔽 + 虚拟输出正常；停止后原生输入恢复）。
5. Android 模拟器 UI 验证（Debug APK）：
   - 首页点击「启动并开始映射」→ 显示「映射运行中 · 独占输入已启用」「已屏蔽实体手柄原生输入 · 已接管 1 / 1 个输入节点」；Daemon 日志 `独占输入已激活: ctrl-ab233e5559c3ae3f 节点 1/1`、`开始映射: Xiaomi Joystick [独占输入 ACTIVE 1/1 节点: /dev/input/event5]`。
   - 诊断页「输入隔离诊断」显示 `EXCLUSIVE / ACTIVE / required 1 / grabbed 1 / event5 GRABBED`，审计中 `event5 Xiaomi Joystick selectedForGrab=true`，`event3 Xiaomi mouse integration` 不被选中。
   - 「Android 原生手柄事件探针」：独占映射运行时注入 A + 摇杆 → 虚拟鼠标输出 `BTN_MOUSE DOWN + REL_X`，探针保持 `按键 0 次 / 运动 0 次 / 最近事件 无`；停止映射后注入 → 探针变为 `按键 12 次 / 运动 4 次`。
   - 失败路径 UI：外部占用 event5 时点击开始映射 → 首页显示红色「无法启用独占输入 / 部分手柄输入节点无法被接管。映射已取消，实体手柄原始输入未被屏蔽。 / • /dev/input/event5：errno=16 EVIOCGRAB 独占失败」，映射状态「无法启用独占输入」，独占状态「独占失败：/dev/input/event5（errno=16）」，按钮仍为「开始映射」；释放后重试成功。
   - 手柄测试页观察模式保持正常（不独占、不屏蔽原始输入）。

### 未解决 / 真机 PENDING

- 真实蓝牙手柄与真实 USB 手柄的多节点归组/全节点独占、真实断开重连与 event 编号变化后的自动重建独占、真机 SELinux Enforcing 策略：模拟器无法替代，标记 PENDING（见 COMPATIBILITY.md 第 4 节）。
- 复合设备（手柄+键盘/触摸板）真实节点选择策略需真机确认。
- 独占模式下未映射原始输入透传仍未实现（按本次目标全部屏蔽）。

## 2026-12-20（第三轮）：扩展支持 Android 原生系统按键

### 完成的功能

- **Android 原生按键目录与别名**（`common/InputCodes.{h,cpp}`）：新增 16 个 Android Generic.kl 标准按键（`ANDROID_BACK/MENU/HOME/VOLUME_UP/VOLUME_DOWN/POWER/SEARCH/APP_SWITCH/VOICE_ASSIST/CAMERA/MUTE/MEDIA_PLAY_PAUSE/MEDIA_NEXT/MEDIA_PREVIOUS/SLEEP/WAKEUP`），支持 `KEYCODE_*` 别名，新增 `androidKeyNameFromLinux / canonicalAndroidKeyName / androidKeyCodeFromName / preferredKeyName / allAndroidKeyNames`；保持旧键名 `MENU→KEY_COMPOSE`、`HOME→KEY_HOME(102)` 兼容，新增 `KEY_MENU/KEY_SEARCH/...` 精确解析。
- **输入捕获**（`input/InputTranslator`）：EV_KEY 非手柄按钮命中 Android 原生按键时生成 `ControllerInput{kind=Button, sourceName="ANDROID_*"}` 并更新快照；初始快照包含全部 Android 键；`resync` 支持 Android 键状态恢复。
- **映射引擎**（`engine/MappingConfig`、`engine/MappingEngine`）：
  - 新增来源类型 `android_key`（与 button 同构，别名规范化）；`short_press` 模式（松开触发；同来源长按已触发时抑制短按，规则顺序无关）；`long_press` 松开时保留 `longPressFired` 供短按判定。
  - 未映射的 Android 原生按键自动透传为同名虚拟按键（`passthrough:ANDROID_*` owner），保持系统原生行为；被规则接管后不再透传；`reset()` 释放全部透传按键。
  - `action.type=key/key_combination` 支持 `ANDROID_*`/`KEYCODE_*` 键名；配置校验/冲突签名/JSON 导出使用 `preferredKeyName` 保持 Android 标准名。
- **虚拟键盘**（`output/VirtualKeyboard.{h,cpp}`）：
  - 仅注册键盘能力（`KEY_*` < 0x100 + `KEY_APPSELECT`/`KEY_VOICECOMMAND`），不注册 `BTN_MOUSE/BTN_GAMEPAD/BTN_JOYSTICK`，避免 Android 将虚拟键盘识别为手柄/鼠标设备（KeyEvent source 不再含 `SOURCE_GAMEPAD`）。
  - 绑定自身 event 节点 fd，按按键类别通过 `EVIOCSREP` 动态控制内核重复：音量/方向/退格/删除/翻页等 250ms/33ms；`POWER/HOME/BACK/MENU/SEARCH/APP_SWITCH/媒体键` 等 0/0 单次按下，由 Android 原生识别长按。
- **Android UI**：
  - `KeyCatalog` 新增「安卓系统键」分类与 16 个选项（中文名称 + `KEYCODE_*` 标注 + 短按/长按行为说明），`validNames` 支持 `KEYCODE_*` 别名；`ButtonCatalog` 支持 `ANDROID_*`；`MappingCatalog` 新增 `short_press` 模式与 `android_key` 来源描述。
  - `MappingEditorScreen`：动作选择「安卓系统键」分类、选中键说明与模式建议；来源选择新增「安卓系统键」分类、说明与实时捕获（捕获到 `ANDROID_*` 自动识别为 android_key 来源）；`MappingEditorRules` 支持 android_key 来源与 `short_press`。
  - `ProfileValidator` 支持 `android_key` 来源与 `short_press` 模式及非法校验。
  - `NativeInputProbe` 扩展：记录虚拟键盘送达应用层的系统按键事件（`systemKeyEvents / lastSystemKeyEvent`，含 `KEYCODE_*`、action、repeatCount）；诊断页探针显示。
  - `RootManager.readRecentAvc` 仅保留最近 5 条并截断超长行，避免诊断页被 AVC 日志淹没。
- **测试/工具**：新增 Native `test_android_keys.cpp`（9 用例 / 301 检查：目录别名、捕获、配置往返、7 键输出、hold 保持时长、android_key 映射/透传、短按长按配对（两种规则顺序）、单独短按、虚拟键盘仅键盘能力与选择性内核重复）；新增 `joybridge-pad` 虚拟测试手柄（带 Android 原生键能力，可按时间表注入事件）；新增集成脚本 `tests/integration/test_android_keys.sh`；新增 fixtures `tests/fixtures/android_keys_{actions,short_long,passthrough,source_map}.json`；新增 Kotlin `AndroidKeysTest.kt`（6 用例）。

### 实际测试命令与结果

1. Native 全量：`pwsh -NoProfile -File tests/native/run_tests.ps1`
   - 结果：✅ 14 个测试程序全部通过：78 个用例 / 981 项检查（原 13 个程序 69 用例 / 680 检查全部回归通过；新增 `test_android_keys` 9 用例 / 301 检查）。
2. Kotlin 单元测试：`.\gradlew.bat :app:testDebugUnitTest`
   - 结果：✅ 45 个测试全部通过（原 39 + 新增 `AndroidKeysTest` 6）。
3. 集成脚本（模拟器 Android 12 x86_64 root）：
   - `sh /data/local/tmp/test_android_keys.sh` → ✅ PASS：未映射的 KEY_BACK/KEY_VOLUMEUP 透传到虚拟键盘；`android_key` 来源映射 ANDROID_BACK→KEY_SPACE、ANDROID_HOME→KEY_ENTER，未映射的 ANDROID_MENU 继续透传，原键不再透传。
4. 模拟器系统级实测（`sendevent` 注入 Xiaomi Joystick event5；`getevent` 观察虚拟键盘 event6；App 诊断页探针/WindowManager 日志/AudioService 验证）：
   - 7 个必需按键输出：`KEY_BACK(158)`、`KEY_MENU(139)`、`KEY_HOMEPAGE(172)`、`KEY_SEARCH(217)`、`KEY_VOLUMEUP(115)`、`KEY_VOLUMEDOWN(114)`、`KEY_POWER(116)` 全部正确 DOWN/UP（另 SELECT→`KEY_APPSELECT(580)`）。
   - BACK：App 诊断页注入 A → 返回首页；探针 `KEYCODE_BACK action=1 repeat=0`。
   - HOME：注入 X → `mCurrentFocus` 变为 LawnchairLauncher。
   - MENU/SEARCH：App 诊断页注入 B/Y → 原始手柄计数 `0/0`，虚拟键盘系统按键计数 `4 次`，最近系统按键事件 `KEYCODE_SEARCH action=1 repeat=0`。
   - VOLUME：短按 30→29→30；长按 1.4s 30→64（连续调节）。
   - POWER：短按 `WindowManager: powerPress ... mShortPressOnPowerBehavior=1`；长按 1.1s `WindowManager: powerLongPress ... mLongPressOnPowerBehavior=5`（模拟器无头环境 mWakefulness 不实际变化）。
   - 短按/长按自定义：MODE 短按 → BACK（应用返回）；MODE 长按 850ms → HOME（回到桌面）。
   - UI 配置全流程：映射编辑 MODE 槽位 → 动作对话框「安卓系统键」→ 选项「返回键（KEYCODE_BACK）」及说明可见 → 保存（提示已保存映射，Daemon 热更新规则数 12→13）→ 注入 MODE 触发 Android 返回。
   - 清理：恢复默认示例（desktop_control 12 条映射），停止服务与 Daemon。
5. APK 构建：`.\gradlew.bat :app:assembleDebug :app:assembleRelease`
   - Debug `app-debug.apk` 21,242,319 字节；Release 未签名 `app-release-unsigned.apk` 12,779,730 字节。

### 尚未验证 / 说明

- 真实蓝牙/USB 手柄或遥控器上的物理 Android 系统键（键码差异、多节点归组、息屏锁屏下的电源/音量长按）需真机验证；本轮以 `joybridge-pad`（真实 uinput/evdev 链路）与模拟器 Xiaomi Joystick 完成验证。
- 部分厂商系统可能没有可见的 MENU/SEARCH 界面，事件已确认以 `KEYCODE_MENU/KEYCODE_SEARCH` 送达应用层。
- 旧键名 `MENU` 仍兼容解析为 `KEY_COMPOSE`；Android 菜单键请使用 `ANDROID_MENU`/`KEYCODE_MENU`/`KEY_MENU`。

## 2026-12-20（第四轮）：长期后台运行、心跳保活与待机可靠性专项增强

### 审计与根因

完整审计见 `docs/BACKGROUND_EXECUTION_AUDIT.md`。结论：

1. 心跳已位于 `MappingService`（ServiceScope，每 2 秒一次），不依赖 Activity/ViewModel/lifecycleScope/viewModelScope/WhileSubscribed；
2. 但存在 6 个结构性缺陷：租约仅 10 秒；无 `PARTIAL_WAKE_LOCK`（熄屏 CPU suspend → 心跳停发 → 10 秒租约到期）；心跳循环只在 `connected==true` 时发送且 `DaemonClient` 断开后永不重连（`DaemonConnectionManager.heartbeat()` 用 `runCatching` 吞掉失败）；Daemon `HEARTBEAT` 无 sessionId/序号校验；租约使用 `CLOCK_MONOTONIC`（不跨 suspend）且无租约剩余指标；`START_STICKY` 重建不恢复会话、无自动恢复/限额/电源诊断；
3. 实际故障链：后台/熄屏 → 心跳停发（CPU 休眠、无 WakeLock、IPC 断开不重连）→ 10 秒租约到期 → Daemon 安全停止并提示「应用心跳超时，映射已安全停止」；不能仅靠延长租约掩盖；
4. 架构决策：保留单进程结构，先在 `MappingService` 内完成 ServiceScope 生命周期解耦（Room/DataStore 单进程、Root/IPC 单例约束），不迁移 `:mapping` 独立进程。

### 完成的功能与修改

- **Native Daemon**：
  - `common/Time.h` 新增 `boottimeNs()`（`CLOCK_BOOTTIME`），Daemon 租约、心跳年龄、运行时长改用跨深度休眠时钟；
  - 新增 `daemon/HeartbeatLease.{h,cpp}`：会话租约状态机（beginSession/endSession/heartbeat/expired/remainingMs/age，`leaseMs` clamp `[1000,120000]`，默认 45000；校验 sessionId/序号/`resetSequence`/legacy 兼容，拒绝 StaleSession/InvalidSession/OutOfOrder 且不刷新租约）；
  - `DaemonApp`：`START_MAPPING` 接收 `sessionId`/`heartbeatType`，同会话重复 `START_MAPPING` 幂等（不重复 uinput/独占）；`HEARTBEAT` 走 `HeartbeatLease`，未映射返回 `accepted=false`，错误会话返回 `MAPPING_SESSION_EXPIRED`，乱序返回 `HEARTBEAT_OUT_OF_ORDER`；`GET_STATUS` 新增 `sessionId/heartbeatType/leaseMs/leaseRemainingMs/heartbeatAcceptedCount/heartbeatRejectedCount/lastHeartbeatAgeMs/heartbeatSequence/lastStopReason/lastStopCode/serverBootTimeMs`；`MAPPING_STOPPED` 带 `code`；租约超时错误码细化为 `DAEMON_HEARTBEAT_TIMEOUT`；`flock(stateDir/daemon.lock)` 单实例保护；`DaemonOptions.leaseMs` 默认 45000；
  - `joybridge-ctl` 新增 `start --session`、`heartbeat [sessionId] [sequence] [--reset-sequence] [--type]`；`main.cpp` 帮助更新默认租约。
- **Kotlin 后台服务架构**：
  - 重写 `service/MappingService.kt`：`serviceScope = SupervisorJob + Dispatchers.IO` 内管理 `heartbeatJob/connectionMonitorJob/watchdogMonitorJob/recoveryJob/diagnosticsJob/settingsJob/eventsJob`；`workMutex` 串行指令；`onCreate` 立即 `startForeground`（`connectedDevice`，Android 14+ 无 `BLUETOOTH_CONNECT` 时回退 `specialUse`）；`onStartCommand` 返回 `START_STICKY`，`intent==null → ACTION_RESTORE`；`onTaskRemoved` 不 `stopSelf`；`onDestroy` 取消 Scope/释放 WakeLock/保留会话供重建恢复；支持指令 `START_SERVICE/START_MAPPING/RESTART_MAPPING/START_TEST/STOP_MAPPING/EMERGENCY_STOP/STOP_SERVICE/SELECT_PROFILE/UPDATE_CONFIGURATION/SELECT_DEVICE/QUERY_STATUS`；`onUiVisibilityChanged` + `uiVisibleHint` 处理后台映射开关与派生状态；
  - 新增 `service/HeartbeatManager.kt`：单一 HeartbeatOwner，5s 间隔 / 45s 超时，重复启动保护，`IDLE/HEALTHY/DEGRADED/RECONNECTING/RECOVERING/FAILED`，完整指标（sequence/success/failure/consecutive/latency/lastSuccessAge/leaseRemaining），真实成功才更新指标，`accepted=false` 计失败，租约到期判定；
  - 新增 `service/DaemonRecoveryManager.kt`：指数退避 1/2/4/8/10s；`GET_STATUS` 识别原会话→`ResumedExistingSession`（只恢复心跳，不重复 START_MAPPING/不重复 uinput/不重复 EVIOCGRAB）；Daemon 退出/映射已停止→完整恢复（`ensureDaemonRunning` → `loadProfile` → 新 sessionId → `START_MAPPING`）；5 分钟最多 3 次完整重启；Root 不可用 `ROOT_SESSION_FAILED`；设备不存在 `CONTROLLER_DISCONNECTED`；独占失败 `EXCLUSIVE_INPUT_FAILED`（不无限重试）；自动恢复关闭不重启；配置失败 `CONFIG_INVALID`；诊断 `RecoveryDiagnostics`；
  - 新增 `service/MappingSessionStore.kt`：`files/mapping_session.json` 原子写入（临时文件 + `Files.move`），损坏回退默认值，`clear()` 保留 `serviceRestartCount`；
  - 新增 `service/ServiceLifecycleManager.kt`：`ServiceState` 12 状态 + 线程安全 `MappingServiceStateMachine`（50 条历史、`invalidTransitionCount`）；
  - 新增 `service/NotificationController.kt`：专用 Channel `joybridge_background`、`NotificationState` 9 状态、纯函数 `NotificationContentBuilder` 真实文案（STARTING/RUNNING/BACKGROUND_RUNNING/SCREEN_OFF_ACTIVE/RECONNECTING/RECOVERING/DEGRADED/FAILED/STOPPED）、动作「打开应用」「停止映射」；删除旧 `NotificationHelper.kt`；
  - 新增 `service/BackgroundStatusRepository.kt` + `service/BackgroundConfig.kt`：Service 唯一写入、UI 只读订阅（service/heartbeat/daemon/wakeLock/power/recovery/error/snapshot）；
  - 新增 `power/WakeLockManager.kt`（`PARTIAL_WAKE_LOCK`，固定 tag `JoyBridge:MappingCpu`，幂等获取/释放、仅映射 ACTIVE 且用户开启时持有、失败记录 `WAKELOCK_NOT_HELD`、统计持有时长/次数）、`power/PowerStateMonitor.kt`（PowerStateSource 抽象 + `PowerPolicyEvaluator` + `AndroidPowerStateMonitor`，含 API 33 `isLowPowerStandbyEnabled`、API 34 `isExemptFromLowPowerStandby`、反射 Light Doze 安全回退）、`power/BatteryOptimizationManager.kt`（公开 Intent 入口）、`power/BackgroundPolicyManager.kt`（Xiaomi/Huawei/Honor/OPPO/OnePlus/vivo/Samsung/Meizu/通用引导与可解析自启动入口）；
  - 新增 `diagnostics/BackgroundDiagnostics.kt`：Service/Heartbeat/Daemon/WakeLock/Power/Recovery/Error/Snapshot 可序列化数据类与 `toJson()`；
  - `DaemonClient`：心跳/启动携带 sessionId/sequence/heartbeatType/resetSequence；连接管理线程安全、旧读线程不会误清理新连接；心跳超时主动断开以触发恢复；`DaemonConnectionManager` 新增 `sendHeartbeat`/`startMapping(sessionId)`；`DaemonController` 新增 `isDaemonProcessRunning()`，`isReachable()` 重连后重新订阅事件；
  - `SettingsRepository` 新增 `backgroundMappingEnabled`（默认 true）、`screenOffKeepAlive`（默认 true）、`autoResumeOnServiceRestart`（默认 true）；`AppContainer` 装配新模块；`BridgeModels` 扩展 `DaemonStatus`/`HeartbeatAck`/新错误码中文提示；`DaemonEvents.MappingStopped` 解析 `code`；`AndroidManifest.xml` 权限与 `connectedDevice|specialUse`、`stopWithTask=false`。
- **UI**：
  - 新增设置页 `ui/settings/SettingsScreen.kt` + `SettingsViewModel.kt`（「后台运行与待机」：后台映射、屏幕关闭时保持映射（含耗电说明）、系统回收后自动恢复、开机自启、WakeLock 实时状态、电源状态与限制、电池优化设置入口、厂商后台限制引导、诊断摘要）；
  - 诊断页新增「后台运行诊断」大卡片（Service/Heartbeat/WakeLock/电源/Daemon/自动恢复全部字段）与包含后台 JSON 的「复制诊断报告」；顶部栏新增设置入口；首页新增「后台运行与待机设置」按钮；
  - `MainActivity` 按版本申请 `POST_NOTIFICATIONS` / `BLUETOOTH_CONNECT`，`onStart/onStop` 通知 Service UI 可见性；
  - `ProfilesViewModel / MappingEditorViewModel / MouseSettingsViewModel / ControllerTestViewModel / DevicesViewModel` 的配置切换、配置热更新、观察模式启停、设备选择改为经 `MappingService` 指令；Dashboard 不再参与后台生命周期。
- **测试/工具**：新增 Native `tests/native/test_heartbeat_lease.cpp`（8 用例 / 72 检查）；新增 Kotlin 测试 7 个文件（`HeartbeatOwnerTest` 6、`WakeLockManagerTest` 5、`MappingSessionStoreTest` 4、`DaemonRecoveryManagerTest` 11、`MappingServiceLifecycleTest` 6、`PowerPolicyDiagnosticsTest` 7、`BackgroundModelsTest` 5，共 44 个新测试）；`tests/native/CMakeLists.txt`、`run_tests.ps1` 加入 `test_heartbeat_lease`。
- **文档**：新增 `docs/BACKGROUND_EXECUTION_AUDIT.md`、`docs/BACKGROUND_EXECUTION.md`、`docs/HEARTBEAT_DESIGN.md`、`docs/POWER_MANAGEMENT.md`、`docs/RECOVERY_STRATEGY.md`、`docs/LONG_RUN_TEST_REPORT.md`；更新 `README.md`、`docs/ARCHITECTURE.md`、`docs/ROOT_SETUP.md`、`docs/COMPATIBILITY.md`、`docs/IPC_PROTOCOL.md`、`docs/DEVELOPMENT_LOG.md`。

### 实际测试命令与结果

1. Native 全量回归：`pwsh -NoProfile -File tests/native/run_tests.ps1`
   - 结果：✅ 15 个测试程序全部通过：86 个用例 / 1053 项检查（原 14 个程序 78 用例 / 981 检查全部回归通过；新增 `test_heartbeat_lease` 8 用例 / 72 检查）。
   - 说明：测试期间需先停止应用内映射（Daemon 运行时会创建同名虚拟键盘，干扰 `test_android_keys` 等虚拟设备测试）。
2. Kotlin 单元测试：`.\gradlew.bat :app:testDebugUnitTest`
   - 结果：✅ 14 个测试类 / 89 个测试全部通过（原 45 + 新增 44 个新用例；0 失败）。
3. 模拟器端到端（MuMu 12 / Android 12 / API 32 / x86_64 / Root / SELinux Permissive / Xiaomi Joystick `/dev/input/event5`）：
   - 启动映射：`GET_STATUS` 显示 `leaseMs=45000, leaseRemainingMs≈41s, heartbeatType=SERVICE_OWNER, sessionId=<uuid>, heartbeatAcceptedCount` 每 5 秒递增，`mappingActive=true, exclusive=true`，独占 1/1 ACTIVE；
   - 前台服务：`dumpsys activity services com.joybridge` → `isForeground=true foregroundId=1001`；`dumpsys power` → `PARTIAL_WAKE_LOCK 'JoyBridge:MappingCpu'`；通知 `channel=joybridge_background` 标题「JoyBridge 正在后台运行」、内容「Xiaomi Joystick · 桌面控制 · 独占映射中」、动作「打开应用」「停止映射」；
   - Activity 销毁：返回键结束 Activity 后 12 秒，桌面为前台，Service 仍前台，心跳 4→6 递增，映射 ACTIVE；
   - 应用切换：打开系统设置停留 15 秒，映射/独占保持 ACTIVE，心跳持续（8→11）；
   - 进程回收恢复：`kill -9` 应用进程（非 force-stop）→ 新 PID 26346 重建 Service 与通知；Daemon 仍为 PID 26009、sessionId 不变、心跳 12→14；`mapping_session.json` 中 `serviceRestartCount=1`；虚拟键鼠仍各 1 个；
   - Daemon 崩溃恢复：`kill -9 joybridge-daemon` → 新 Daemon PID 26948、新 sessionId、重新独占 ACTIVE、心跳恢复（`heartbeatAcceptedCount=2`）、会话文件更新、虚拟键鼠无重复；
   - 会话校验：`heartbeat wrong-session 999` → `MAPPING_SESSION_EXPIRED`；旧序号 → `HEARTBEAT_OUT_OF_ORDER`；`heartbeatRejectedCount=2`，租约未被错误刷新；
   - Doze：`dumpsys deviceidle enable; force-idle` → `mDeviceIdleMode=true`，Service 前台、WakeLock 保持、20 秒心跳 10→14、映射 ACTIVE；设置页显示 `Doze 是`；
   - 设置页/诊断页 UI：设置页展示后台映射/屏幕关闭持续运行/自动恢复开关、WakeLock `已持有（JoyBridge:MappingCpu）`、电源状态与警告、厂商引导（模拟器识别为 OPPO/OnePlus/realme）；诊断页展示后台运行诊断各分区；
   - 后台长跑采样：实际执行 27.5 分钟（每 30 秒采样，共 55 次）全部健康：`svc=FG wl=HELD active=True exclusive=True state=RUNNING`，应用 PID 5012 / Daemon PID 5922 / 单一 sessionId 全程不变，心跳接受 17→347（+330，0 拒绝），租约剩余 40005–44954ms，无重连/无 Daemon 重启/无停止事件；按用户要求停止长时间测试，完整 30 分钟、真实熄屏与 1h/3h/6h 交由用户执行（详见 `docs/LONG_RUN_TEST_REPORT.md`）。
4. APK 构建：`.\gradlew.bat :app:assembleDebug :app:assembleRelease`
   - Debug `app-debug.apk` 21,176,208 字节；Release 未签名 `app-release-unsigned.apk` 12,907,030 字节。

### 尚未验证 / 说明

- 真实熄屏 30 分钟：MuMu 12 模拟器在 `KEYCODE_POWER`/`KEYCODE_SLEEP`/自动息屏超时后 `mWakefulness` 始终为 `Awake`（停止映射释放 JoyBridge WakeLock 后仍无法休眠，属模拟器系统层限制），未执行真实熄屏长跑，标记未验证；已验证 WakeLock 仅为 `PARTIAL_WAKE_LOCK` 且停止映射立即释放。
- Android 13+ Low Power Standby：模拟器为 Android 12（API 32），不支持该 API；代码按版本检测并展示限制，真机待验证。
- 1 小时 / 3 小时 / 6 小时连续映射：未执行，标记未验证；不宣称无限待机。
- 真实手机厂商省电/自启动/后台冻结策略、电池优化白名单效果、蓝牙/USB 手柄在熄屏待机与断连重连下的行为：需真机验证（见 COMPATIBILITY.md 第 6 节）。
- 最近任务划掉：MuMu 启动器未能打开最近任务列表执行划卡；代码设置 `stopWithTask=false` 且 `onTaskRemoved` 不 `stopSelf`，真机待验证。
- 强制停止（force-stop）：按设计不绕过系统语义，不将其作为普通进程回收测试。

## 2026-12-20（第五轮）：版本 0.2、作者信息与正式签名 APK

### 完成内容

- **版本号升级到 0.2**：`app/build.gradle.kts` 设置 `versionCode = 2`、`versionName = "0.2"`；Native `common/Version.h` 设置 `kJoyBridgeVersion = "0.2"`（Daemon/`--version`/`GET_STATUS.daemonVersion`/`--diagnostics` 同步为 0.2）。
- **作者信息**：`README.md` 顶部与末尾标注「作者：CuNeCl」及当前版本 v0.2；`docs/BACKGROUND_EXECUTION.md` 标注适用版本 v0.2（作者 CuNeCl）。
- **正式版签名 APK**：生成发布者本地私有密钥库（不随仓库分发；alias `joybridge`，CN=CuNeCl，RSA 2048，有效期 10000 天）；`app/build.gradle.kts` 新增 `signingConfigs.release` 并绑定到 `buildTypes.release`；`assembleRelease` 产出已签名正式版 `app/build/outputs/apk/release/app-release.apk`（`apksigner verify` 通过）。
- **长跑测试交接**：按用户要求停止长时间测试，已完成的后台采样（27.5 分钟 / 55 次样本全部健康）记录到新增 `docs/LONG_RUN_TEST_REPORT.md`；30 分钟完整后台长跑、真实熄屏 30 分钟、Android 13+ Low Power Standby、1h/3h/6h 连续映射及真机电源策略测试交由用户执行，报告与 README/COMPATIBILITY 均明确标记为「未验证（交由用户）」。
- **文档同步**：更新 `README.md`（作者/版本/构建与签名说明/验证状态）、`docs/BACKGROUND_EXECUTION.md`、`docs/COMPATIBILITY.md`、`docs/DEVELOPMENT_LOG.md`；新增 `docs/LONG_RUN_TEST_REPORT.md`。

### 验证与产物

- Native 全量回归：15 个测试程序 / 86 用例 / 1053 项检查全部通过（版本号变更后重跑）。
- Kotlin 单元测试：14 个测试类 / 89 个测试全部通过。
- Debug APK：`app/build/outputs/apk/debug/app-debug.apk`（versionName 0.2，versionCode 2，19,907,390 字节）。
- 正式版 Release APK：`app/build/outputs/apk/release/app-release.apk`（已签名，versionName 0.2，versionCode 2，12,915,030 字节；APK Signature Scheme v2 验证通过；签名证书 `CN=CuNeCl, OU=JoyBridge, O=JoyBridge`，SHA-256 `1ec533f893d840652c50d6b467fde714610ee1c54d966b290aa6a19a18d1841d`）。

## 2026-12-20（第六轮）：平板真机实测与真机问题修复

### 真机环境

- 设备：Android 16 平板真机（arm64-v8a）
- 系统：Android 16（API 36，`arm64-v8a`）
- Root：KernelSU（应用内 `su -c id` 返回 `uid=0(root)`，SELinux `Enforcing`）；adb shell 本身无 su，仅应用进程获得授权
- 安装包：正式签名 `app-release.apk`（v0.2）

### 真机发现的问题与修复

1. **残留旧 Daemon 导致新版本无法启动（已修复）**：
   - 现象：平板 `/data/local/tmp/joybridge/bin/joybridge-daemon` 存在 14:25 的旧实例（PID 1147，allow-uid 与当前安装 UID 10324 不匹配），新 Daemon 启动时报 `bind errno=98(Address already in use)`，旧 Daemon 持续拒绝 `uid=10324`，界面显示「后台映射服务启动失败：0324…」。
   - 根因：`DaemonInstaller.deployIfNeeded` 仅凭 `--self-test` 复用旧二进制，不校验版本/哈希；`DaemonController.ensureRunning` 仅在 PID 文件可读且进程存活时才清理旧实例，而旧实例 PID 文件被失败的新启动覆盖；Native `DaemonApp::init` 在 IPC bind 成功前就写入 PID 文件。
   - 修复：`DaemonInstaller` 增加内置二进制 SHA-256 对比，不一致强制重新部署；`DaemonController.ensureRunning` 校验 `daemonVersion` 与 APK 版本一致，不一致先停止旧 Daemon，部署后无条件清理残留进程（PID 文件 + `pidof joybridge-daemon` 兜底）再启动；Native `DaemonApp::init` 改为 IPC 监听成功后才写 `daemon.pid`。
   - 真机验证：修复后自动清理旧实例并部署 v0.2，日志显示 `JoyBridge Daemon 0.2 初始化完成`、`客户端已连接 uid=10324`。
2. **手写笔被误判为手柄并抢占独占（已修复）**：
   - 现象：无实体手柄时，Daemon 将平板电容笔 `NVTCapacitivePenP81c`（`/dev/input/event12`）识别为手柄，`开始映射` 后 `EVIOCGRAB` 接管手写笔，影响正常手写。
   - 根因：`DeviceClassifier::isGamepadInputNode` 对「带 ABS_X/ABS_Y 且无手柄按钮」的设备仅排除了 `ABS_MT_POSITION_X` 或 `BTN_TOOL_FINGER`，带 `BTN_TOOL_PEN/BTN_STYLUS` 的电容笔（无 ABS_MT 轴）落入兜底分支被判定为手柄输入节点。
   - 修复：`DeviceClassifier` 在 `isGameController` / `isGamepadInputNode` 中排除无手柄按键的手写笔（`BTN_TOOL_PEN`/`BTN_STYLUS`/`BTN_STYLUS2`）与单点触摸设备（`BTN_TOUCH` + `ABS_X/Y`）；新增 Native 测试用例（`test_controller_group` 8 用例 / 43 检查）。
3. **熄屏通知每 5 秒更新一次（已修复）**：
   - 现象：`SCREEN_OFF_ACTIVE` 通知文案包含实时 `leaseRemainingMs`，每次心跳（5 秒）内容变化导致通知频繁更新。
   - 修复：通知不再显示动态租约毫秒数，仅显示真实心跳状态（`HEARTBEAT 状态`），减少熄屏期间无意义通知刷新；同步更新 Kotlin 测试断言。
4. **真机电源策略观察（HyperOS PowerKeeper）**：
   - 熄屏后 `mWakefulness=Asleep`、JoyBridge 前台服务保持 `connectedDevice`（`types=0x10`）、`PARTIAL_WAKE_LOCK 'JoyBridge:MappingCpu'` 已申请；但设备未加入电池优化白名单时，系统 `PowerKeeper` 会限制后台应用的 Partial WakeLock，约 28 秒休眠期间心跳暂停（租约剩余 45000→15699ms）。
   - 由于租约 45 秒 + 心跳 5 秒的设计，恢复交互后心跳自动继续、映射未中断；`am force-stop` 应用后 Daemon 在租约到期时准确记录 `应用心跳租约超时（45000ms），进入安全停止状态` 并安全释放独占。
   - 结论：Xiaomi 等厂商系统上熄屏持续映射需要按设置页引导将 JoyBridge 加入电池优化白名单/省电策略「无限制」；应用设置页已如实显示「未加入白名单」与厂商引导，不伪造待机保护结论。

### 真机已验证项

- 正式签名 APK 安装/启动/权限申请（附近设备/通知）正常；Root 检测显示 `可用 · KernelSU（uid=0）`；
- Daemon 自动部署（arm64-v8a）、v0.2 启动、IPC 连接、配置加载、独占 ACTIVE 1/1、虚拟键鼠就绪；
- 前台服务类型 `connectedDevice`（`types=0x00000010`）、常驻通知 Channel `joybridge_background`（标题/正文/动作正确）、`PARTIAL_WAKE_LOCK 'JoyBridge:MappingCpu'` 仅在映射激活时持有、停止后释放；
- 设置页在 Android 16 真机正确展示：Low Power Standby 支持/未开启、省电模式未开启、电池优化未加入白名单警告、识别厂商 `Xiaomi / Redmi` 与对应引导步骤、服务状态、WakeLock 已持有、心跳 HEALTHY、租约 45000ms；
- 诊断页正确展示 Daemon 会话/租约/心跳接受 22、拒绝 0、自动恢复 0/0、Native 日志等真实数据；
- 切换系统设置应用 15 秒：Service 仍前台、WakeLock 保持、Daemon 映射未中断；
- 真实熄屏：`mWakefulness=Asleep`，通知切换为「JoyBridge 待机映射中」；约 28 秒休眠后（用户手动解锁）心跳自动恢复、映射未中断；`am force-stop` 后 45 秒租约超时安全停止并释放手写笔独占（`20:07:33 WARN [Daemon] 应用心跳租约超时（45000ms），进入安全停止状态`）。

### 修复后回归

- Native：15 个测试程序 / 86 用例 / 1057 项检查全部通过（`test_controller_group` 增加手写笔与单点触摸排除断言）。
- Kotlin：14 个测试类 / 89 个测试全部通过。
- 最终产物（含上述修复）：Debug `app-debug.apk` 20,778,989 字节；正式签名 Release `app-release.apk` 12,917,030 字节（v0.2 / versionCode 2，已安装到平板）。
- 说明：平板当前未连接实体手柄，手写笔分类修复后的最终 APK 尚未在真机上执行「连接手柄后的完整按键映射」与「加入白名单后的熄屏长跑」；需用户连接手柄/授权白名单后复测（详见 COMPATIBILITY.md 第 7 节）。

## 2026-12-20（第七轮）：真机滚轮与安卓系统键排查修复

### 问题与修复

1. **模拟滚轮在 Android 16 真机无效（已修复）**：
   - 根因：`VirtualMouse` 声明了 `REL_WHEEL_HI_RES`/`REL_HWHEEL_HI_RES` 能力，但 `scroll()` 发送经典 `REL_WHEEL`；Android 16 InputReader 在声明 HI_RES 时忽略经典 `REL_WHEEL`。`joybridge-wheel-probe` 真机对照确认：`hires-event`（声明 HI_RES 仅发经典）不滚动，`classic`（不声明 HI_RES）与 `hires` 均可滚动。
   - 修复：`app/src/main/cpp/output/VirtualMouse.cpp` 移除 HI_RES 声明，仅保留 `REL_X/REL_Y/REL_WHEEL/REL_HWHEEL`；`test_device_uinput_integration` 增加断言；新增 `tests/native/joybridge-wheel-probe.cpp` 与 `joybridge-key-probe.cpp` 测试工具。
   - 真机验证：新 Daemon 虚拟鼠标 `getevent -lp` 无 HI_RES；`desktop_control` 右摇杆向下/向上在「应用管理」长列表实际滚动多屏并回滚。
2. **安卓系统键映射复核与说明**：
   - 全链路确认 `ANDROID_*` 动作输出正确 Linux 键码，真机 logcat `MIUIInput` 验证 Android 收到正确 `KEYCODE_*`；RB→`ANDROID_BACK` 从应用管理返回 JoyBridge；LB→`ANDROID_VOLUME_UP` 长按音量 70→150；`KEY_HOMEPAGE` 短按回桌面、按住约 300ms 触发 HyperOS 原生小爱视觉（系统行为）；`KEY_BACK` 透传正常。
   - HyperOS 单次音量键仅弹面板不调音量（与 `input keyevent 24` 系统行为一致），需再次按键或长按；`KeyCatalog` 中 `ANDROID_VOLUME_UP/DOWN` 说明补充该提示并建议使用「按住」模式。
3. **虚拟键盘 event 节点绑定静默失败（已修复）**：
   - 根因：`VirtualKeyboard` 的 `findEventNodeFd` 依赖读取 `/sys/class/input/event*/device/name`，在真机 Root/SELinux 环境下 `opendir`/`open` 失败时静默返回 -1 且不重试，导致 `EVIOCSREP` 未执行、内核长按重复不可用。
   - 修复：改为扫描 `/dev/input/event*` + `EVIOCGNAME` 匹配设备名，不依赖 sysfs；`O_RDWR` 失败回退 `O_RDONLY`；节点未就绪或打开失败时重试（200×10ms）并记录 errno。
   - 真机验证：Daemon 日志 `已绑定虚拟键盘事件节点（用于长按重复控制）: /dev/input/event18 (rw)`；`getevent` 捕获 `EV_REP REP_DELAY=250/REP_PERIOD=33` + `KEY_VOLUMEUP DOWN/REPEAT/UP`；`KEY_BACK` 按住 1.6s 无内核重复。

### 回归与产物

- Native 全量回归（MuMu Android 12 x86_64 root）：15 个测试程序 / 86 用例 / 1061 项检查全部通过（含 `test_device_uinput_integration` 新增 HI_RES 断言、`test_android_keys` 9 用例 / 301 检查）。
- Kotlin 单元测试：14 个测试类 / 89 个测试全部通过。
- 最终产物：Debug `app-debug.apk` 20,779,291 字节；正式签名 Release `app-release.apk` 12,917,722 字节（v0.2 / versionCode 2，V2 签名 `CN=CuNeCl`，SHA-256 `EC24763073FE3BD7DD5B7651CA4B2E404279BBD5438A7D97254829A73992D039`），已安装到平板。
- 真机验证详情见 `docs/COMPATIBILITY.md` 第 8 节。
