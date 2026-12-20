# JoyBridge — Android 全局手柄键鼠映射器

> **作者：CuNeCl** · 当前版本：**v0.2**

JoyBridge 是一个面向 Root Android 设备的系统级手柄输入映射工具：将蓝牙/USB 手柄的按键、摇杆、扳机、十字键实时映射为 Android 系统能够识别的键盘与鼠标输入，用于操作桌面、浏览器、普通应用和支持键鼠的游戏。

核心路线：**Linux evdev 读取实体手柄 → 独立 Native Daemon（Root）映射 → Linux uinput 创建虚拟键盘/鼠标 → Android Input System**。不使用 AccessibilityService 作为输入注入引擎，不使用悬浮窗模拟按键，也不依赖逐个游戏适配。

## 功能概览（v0.2）

- **Native Daemon（C++17，独立可执行文件）**
  - evdev 设备扫描、能力查询（EVIOCGNAME/EVIOCGID/EVIOCGBIT/EVIOCGABS）+ sysfs 物理父级关联、热插拔监控（inotify + 周期兜底）
  - 综合能力识别游戏手柄（不依赖设备名）；按 sysfsParent/uniq/phys 归组同一实体控制器的多个 event 节点，同型号多手柄不合并，排除 JoyBridge 虚拟设备与触摸屏/键盘/鼠标
  - **普通映射强制 EVIOCGRAB 独占输入（全有或全无）**：独占成功（`inputIsolation.state=ACTIVE`）才启动映射；失败回滚全部已抓取节点、不启动映射并返回节点级错误；观察模式仅手柄测试页手动使用
  - 输入标准化：双极轴/单极扳机/组合扳机轴/十字键；中心偏移校准
  - 映射引擎：配置驱动（不硬编码），支持 hold / toggle / tap / double_tap / long_press / short_press / repeat / analog / threshold
  - **Android 原生系统按键**：`ANDROID_BACK / MENU / HOME / VOLUME_UP / VOLUME_DOWN / POWER / SEARCH`（及 APP_SWITCH、VOICE_ASSIST、CAMERA、MUTE、媒体键、SLEEP/WAKEUP）可作为映射动作（`ANDROID_*` / `KEYCODE_*`）或映射来源（`android_key`）；未映射的原生按键自动透传保持系统原生行为；`short_press` + `long_press` 可区分同一按键短按/长按；虚拟键盘按按键类别选择性启用内核长按重复（音量/方向连发，电源/主页等保持单次按下由 Android 原生识别长按）
  - 输出：按键、组合键、鼠标按键、摇杆→鼠标移动（速度模型 + 120Hz + 小数累积）、摇杆→滚轮、摇杆→WASD、十字键→方向键、扳机阈值（迟滞）
  - 组合键规则（如 LB+A → Ctrl+C）与普通规则抑制
  - 输出状态引用计数（多输入源映射同一按键时不会互相覆盖），断开/停止/切换/异常时统一释放
  - 输入隔离状态机与诊断：`mappingState`、`inputIsolation`（mode/state/required/grabbed/failedNodes/逐节点 GRAB 状态）、`GET_INPUT_GROUPS`、输入捕获、`--verbose` 输入来源追踪
  - 安全关闭流程、会话心跳租约（Service 心跳 5 秒 / Daemon 租约 45 秒，`CLOCK_BOOTTIME` 跨休眠计时，`sessionId + sequence + resetSequence` 会话归属校验，拒绝旧会话/乱序心跳；应用消失后自动停止映射并释放按键）、Watchdog 租约超时；停止映射/断开/异常均释放 EVIOCGRAB 恢复实体手柄原生输入
  - 单实例保护：抽象 Socket 唯一 + 运行目录 `flock`，防止双 Daemon 重复创建虚拟设备/重复独占
  - 诊断（`--diagnostics` / `--diagnostics --json`）与自检（`--self-test`）
- **IPC**：抽象命名空间 Unix Domain Socket（`@joybridge-daemon-v1`），4 字节大端长度前缀 + JSON，协议版本校验、SO_PEERCRED UID 校验、指令白名单、消息长度上限、并发连接上限、读取/空闲超时、事件推送限频
- **Android 应用（Kotlin + Jetpack Compose + Material 3）**
  - 首页 Dashboard（Root/Daemon/手柄/配置/映射/引擎状态、开始/停止映射、紧急停止）
  - 手柄设备页（设备信息、按键/轴能力、原始节点信息、选择设备）
  - 手柄测试页（实时手柄可视化、轴/扳机数值、原始事件日志；观察模式）
  - 映射编辑（点击手柄布局或实时捕获实体按键、组合修饰键、动作/模式选择、热更新到 Daemon）
  - 鼠标设置（死区/灵敏度/加速度/曲线/速度/滚轮/阈值、响应曲线预览、摇杆校准）
  - 配置管理（新建/编辑/复制/删除/重命名/设为默认/使用/导入/导出/恢复默认示例）
  - 诊断页（系统/Root/SELinux/evdev/uinput/Socket/Daemon/日志/后台运行诊断（Service/Heartbeat/WakeLock/电源策略/Daemon/自动恢复）/复制诊断报告/全局设置）
  - **后台运行与待机**（`docs/BACKGROUND_EXECUTION.md`）：`MappingService` 前台服务（`connectedDevice`，前置权限不足时回退 `specialUse`）独立拥有映射生命周期、ServiceScope 心跳（单一 HeartbeatOwner）、`PARTIAL_WAKE_LOCK`（tag `JoyBridge:MappingCpu`）、自动重连与 Daemon 恢复（1/2/4/8/10s 退避，5 分钟最多 3 次完整重启）、会话持久化（`MappingSessionStore`）、`START_STICKY` 进程重建恢复、`onTaskRemoved` 不停止映射、真实状态常驻通知；设置页提供后台映射/屏幕关闭持续运行/自动恢复开关、电源状态（Doze/Light Doze/省电模式/Low Power Standby/电池优化白名单）诊断、电池优化入口与厂商后台限制引导
  - Root 管理（标准 su / Magisk / KernelSU / APatch 检测）、Daemon 部署（复制 + chmod + `--self-test` + noexec 回退候选目录）、前台服务常驻通知与心跳、可选开机启动
  - Room 配置数据库 + DataStore 设置 + JSON Schema 级校验
- **测试**
  - Native：15 个测试程序（86 个用例、1057 项检查）通过 NDK 交叉编译后在模拟器运行
  - Android：89 个 Kotlin 单元测试（JVM）
  - 集成脚本：`tests/integration/`（evdev 扫描、uinput 创建、端到端映射、独占隔离、Android 原生按键）

## 工程结构

```text
JoyBridge/
├── app/
│   ├── build.gradle.kts
│   └── src/
│       ├── main/
│       │   ├── AndroidManifest.xml
│       │   ├── java/com/joybridge/
│       │   │   ├── MainActivity.kt
│       │   │   ├── JoyBridgeApp.kt
│       │   │   ├── di/AppContainer.kt
│       │   │   ├── domain/model/        # 配置模型、运行状态模型、键码目录、编辑器规则
│       │   │   ├── domain/repository/   # ProfileRepository 接口
│       │   │   ├── data/                # Room、DataStore、JSON 序列化/校验、内置配置
│       │   │   ├── ipc/                 # 协议编解码、DaemonClient、事件模型
│       │   │   ├── root/                # RootManager、DaemonInstaller、DaemonController
│       │   │   ├── service/             # MappingService、HeartbeatManager、DaemonRecoveryManager、MappingSessionStore、通知、后台状态
│       │   │   ├── power/               # WakeLockManager、PowerStateMonitor、BatteryOptimizationManager、BackgroundPolicyManager
│       │   │   ├── diagnostics/         # 后台运行诊断数据结构与快照
│       │   │   └── ui/                  # Compose 页面（dashboard/devices/controller/mapping/mouse/profiles/diagnostics/settings）
│       │   ├── cpp/                     # Native Daemon 源码（C++17）+ third_party/nlohmann/json.hpp
│       │   └── res/
│       └── test/java/com/joybridge/     # Kotlin 单元测试
├── configs/default/                     # 内置示例配置（desktop_control.json、fps_wasd.json）
├── tests/
│   ├── native/                          # Native 单元/集成测试 + joybridge-ctl + run_tests.ps1
│   ├── fixtures/                        # 示例设备能力与事件
│   └── integration/                     # adb/sh 集成测试脚本
├── docs/                                # 架构、输入子系统、映射引擎、IPC、配置、Root、兼容性、开发日志
├── gradle/libs.versions.toml
├── build.gradle.kts
├── settings.gradle.kts
└── gradle.properties
```

## 构建

环境要求：JDK 17、Android SDK（compileSdk 36）、NDK 27.0.12077973、CMake 3.22.1、Gradle 8.14.2（wrapper 已包含）。

```powershell
# 先将 JAVA_HOME 设置为 JDK 17，并在 local.properties 或 ANDROID_HOME 中提供 Android SDK 路径
.\gradlew.bat :app:assembleDebug        # Debug APK: app/build/outputs/apk/debug/app-debug.apk
.\gradlew.bat :app:assembleRelease      # Release APK（已配置发布签名时为 app-release.apk，否则为 app-release-unsigned.apk）
.\gradlew.bat :app:testDebugUnitTest    # Kotlin 单元测试
```

仓库**不包含**正式版签名密钥或密码。Debug 与未签名 Release 无需任何签名配置即可构建。如需构建正式签名的 Release APK，请通过环境变量 `JOYBRIDGE_KEYSTORE_FILE`、`JOYBRIDGE_KEYSTORE_PASSWORD`、`JOYBRIDGE_KEY_ALIAS`、`JOYBRIDGE_KEY_PASSWORD` 提供自己的签名材料，或在项目根目录放置被 `.gitignore` 忽略的 `keystore.properties`（字段为 `storeFile`、`storePassword`、`keyAlias`、`keyPassword`）；未配置时 `assembleRelease` 产出未签名的 `app-release-unsigned.apk`。请妥善备份自己的密钥库，后续升级需使用同一签名。Debug 版与 Release 版版本号均为 `0.2`（versionCode 2）。

APK 内的 `lib/<abi>/libjoybridge-daemon.so` 实际是独立可执行文件 `joybridge-daemon`（静态链接 C++ 运行库），安装后由应用复制到 Root 运行目录执行。支持 ABI：`arm64-v8a`、`x86_64`。

## 运行与首次使用

1. 设备已 Root，安装并打开 JoyBridge，在 Root 管理器中授权（Magisk / KernelSU / APatch / 标准 su 均可）。
2. 通过蓝牙或 USB 连接手柄（Android 能识别的 HID 游戏控制器）。
3. 首页点击「启动并开始映射」：应用会自动部署 Daemon 到 `/data/local/tmp/joybridge/bin/joybridge-daemon`（不可执行时回退 `/data/adb/joybridge`、`/data/local/joybridge`）、执行 `--self-test`、启动 Root 进程、加载配置并开始映射。
4. 可在「映射编辑」「鼠标设置」「配置管理」中调整并实时热更新到 Daemon；映射运行不需要 JoyBridge 页面在前台。
5. 紧急情况下点击首页红色「紧急停止」按钮，立即释放全部虚拟按键并停止映射。

详细文档见 [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)、[docs/ROOT_SETUP.md](docs/ROOT_SETUP.md)、[docs/COMPATIBILITY.md](docs/COMPATIBILITY.md)、[docs/BACKGROUND_EXECUTION.md](docs/BACKGROUND_EXECUTION.md)、[docs/HEARTBEAT_DESIGN.md](docs/HEARTBEAT_DESIGN.md)、[docs/POWER_MANAGEMENT.md](docs/POWER_MANAGEMENT.md)、[docs/RECOVERY_STRATEGY.md](docs/RECOVERY_STRATEGY.md)。

## 测试与验证状态

| 项目 | 状态 | 说明 |
| --- | --- | --- |
| Native 单元/模拟测试（15 程序 / 86 用例 / 1061 检查） | ✅ 已通过 | 在 Android 12 x86_64 模拟器上以 root 运行 |
| Kotlin 单元测试（89 个） | ✅ 已通过 | `:app:testDebugUnitTest` |
| `joybridge-daemon --diagnostics` / `--self-test` | ✅ 已实测 | 模拟器（Android 12 / root / SELinux Permissive / `/dev/uinput` 可用） |
| uinput 虚拟键盘/鼠标创建与输出 | ✅ 已实测 | 模拟器真实创建设备、输出 KEY_ENTER / KEY_SPACE / KEY_LEFTCTRL+C / KEY_UP / REL_X / BTN_LEFT |
| evdev 读取 + 端到端映射 | ✅ 已实测（模拟器注入事件） | 通过 `sendevent` 向模拟器手柄节点注入事件，验证整条链路 |
| 普通映射强制独占 + 原始输入屏蔽 | ✅ 已实测（模拟器） | 独占 ACTIVE 1/1；第二 evdev 客户端（getevent）收不到原始事件；Android 探针计数保持 0；虚拟键鼠输出正常；停止后原生输入恢复 |
| 独占失败全有或全无 + UI 失败展示 | ✅ 已实测（模拟器） | 外部占用 event5 时返回 INPUT_NODE_GRAB_FAILED(EBUSY)，回滚、mappingActive=false、首页显示失败节点卡片 |
| Android 原生按键（BACK/MENU/HOME/VOLUME/POWER/SEARCH） | ✅ 已实测（模拟器） | 7 键输出正确 Linux 键码；BACK 返回、HOME 回桌面、MENU/SEARCH 以 KEYCODE_* 送达应用层、VOLUME 短按逐档/长按连续、POWER 短按/长按触发原生 powerPress/powerLongPress；短按/长按自定义配置与 UI 配置全流程通过 |
| Android 原生按键来源捕获/透传/自定义映射 | ✅ 已实测（模拟器 + 虚拟测试手柄） | 未映射 KEY_BACK/KEY_VOLUMEUP 透传；android_key 映射 ANDROID_BACK→SPACE、ANDROID_HOME→ENTER 且原键不再透传；未映射 ANDROID_MENU 继续透传 |
| 心跳超时安全停止 | ✅ 已实测 | 租约超时后自动停止映射并释放按键；错误/乱序心跳被拒绝且不刷新租约 |
| APK 内 Daemon 部署 + 前台服务 + 通知 | ✅ 已实测 | 模拟器安装 Debug APK 走通 UI 全流程；`connectedDevice` 前台服务、`PARTIAL_WAKE_LOCK 'JoyBridge:MappingCpu'`、常驻通知真实状态 |
| 后台运行与待机（Activity 销毁/切换应用/进程回收/Daemon 崩溃/Doze） | ✅ 已实测（模拟器） | Activity 销毁后心跳持续；切换应用映射不变；`kill -9` 应用进程后 START_STICKY 重建并接管原会话（同 daemon/sessionId、不重复虚拟设备）；`kill -9` Daemon 后自动重启并新建会话；Doze force-idle 下心跳持续；后台连续采样 27.5 分钟 55/55 正常（详见 `docs/LONG_RUN_TEST_REPORT.md`） |
| 真实熄屏 30 分钟 / Android 13+ Low Power Standby / 真机电源策略 | ⚠️ 部分验证（长跑待复测） | MuMu 12 模拟器无法进入 Asleep；**Android 16 平板真机（KernelSU / SELinux Enforcing）**已验证安装、Root、Daemon v0.2 部署、`connectedDevice` 前台服务、通知、WakeLock、设置/诊断页、后台切换、真实熄屏与租约超时安全停止；真机未加入电池优化白名单时 HyperOS PowerKeeper 会限制 Partial WakeLock（详见 `docs/COMPATIBILITY.md` 第 7 节） |
| 真机（Android 16）+ 测试手柄完整按键映射 | ✅ 已实测 | 真机（Android 16 平板 / KernelSU / SELinux Enforcing）通过真实 uinput/evdev 链路验证：右摇杆滚轮（虚拟鼠标不再声明 `REL_WHEEL_HI_RES`）、RB→`ANDROID_BACK`、LB→`ANDROID_VOLUME_UP`（长按内核重复 250/33ms）、`KEY_HOMEPAGE`/`KEY_BACK` 来源透传；修复虚拟键盘 event 节点在受限环境下静默绑定失败的问题（详见 `docs/COMPATIBILITY.md` 第 8 节） |
| 1 小时 / 3 小时 / 6 小时连续映射 | ⚠️ 未验证（交由用户） | 本轮仅完成 27.5 分钟后台采样（用户要求提前停止以交接长跑测试）；不宣称无限待机 |
| 真实物理蓝牙/USB 实体手柄 | ⚠️ 未验证 | 真机以虚拟测试手柄 `JB Test Remote` 走真实 uinput/evdev 链路验证；实体手柄需用户连接后复测 |
| Magisk/APatch 真机差异 | ⚠️ 未验证 | 已在 KernelSU + SELinux Enforcing 真机验证；Magisk/APatch 待实机确认 |
| Magisk Module、自动切换配置、宏、多手柄同时映射等第二阶段功能 | ⏳ 未实现 | 见 `docs/DEVELOPMENT_LOG.md` 下一阶段任务 |

## 许可证

本项目原创代码采用 **GNU General Public License v3.0（GPL-3.0）** 发布，详见 [LICENSE](LICENSE)。你可以按该许可证复制、修改和再分发本项目；再分发修改版或二进制时须履行 GPLv3 的相应义务（包括提供对应源码和保留许可声明）。

第三方组件仍适用其各自许可证，详见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)；许可核查、`AndroidVirtualGamepad` 来源核对及发布注意事项见 [docs/OPEN_SOURCE_COMPLIANCE.md](docs/OPEN_SOURCE_COMPLIANCE.md)。

---

作者：**CuNeCl** · JoyBridge v0.2
