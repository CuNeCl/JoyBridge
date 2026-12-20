# Root 部署与故障排查说明

## 1. Root 要求

- 设备需已 Root，并支持标准 `su`（Magisk、KernelSU、APatch 或厂商/模拟器自带 su 均可）。
- JoyBridge 不假设特定 Root 方案：`RootManager` 通过 `su -c id` 获取 uid，通过 `su -v` 与 SELinux context 识别 `magisk / kernelsu / apatch / su` 后端并显示在首页与诊断页。
- 所有 Root 命令由应用内部构造（固定命令模板 + 应用自身 nativeLibraryDir 路径 / 固定候选目录 / 数字 PID），不接受用户输入拼接，不提供任意 Shell 执行接口。

## 2. Daemon 部署流程

`DaemonInstaller.deployIfNeeded()`：

1. 定位 APK 解压出的可执行文件：`<applicationInfo.nativeLibraryDir>/libjoybridge-daemon.so`（APK 内为 `lib/<abi>/libjoybridge-daemon.so`，实为独立 ELF 可执行文件 `joybridge-daemon`，静态链接 libc++）。
2. 若已存在已部署二进制（候选目录中可执行）且 `--self-test` 通过，直接复用。
3. 否则依次尝试候选目录：`/data/local/tmp/joybridge` → `/data/adb/joybridge` → `/data/local/joybridge`：
   ```sh
   mkdir -p <dir>/bin && chmod 755 <dir> <dir>/bin && rm -f <dir>/bin/joybridge-daemon &&
   cp <nativeLibraryDir>/libjoybridge-daemon.so <dir>/bin/joybridge-daemon &&
   chmod 755 <dir>/bin/joybridge-daemon && <dir>/bin/joybridge-daemon --self-test
   ```
   复制后立即执行 `--self-test`：检查 evdev 可扫描、`/dev/uinput` 可打开、真实创建并销毁虚拟键盘与虚拟鼠标。若目录为 `noexec` 或 SELinux 拒绝执行，自检失败并自动尝试下一个目录。
4. 全部目录失败时返回最后错误详情，UI 显示可读中文提示。

`--self-test` 输出示例（模拟器实测）：
```text
13:43:12.362 INFO  [uinput] 已创建虚拟设备: JoyBridge Virtual Keyboard
13:43:12.410 INFO  [uinput] 已销毁虚拟设备: JoyBridge Virtual Keyboard
13:43:12.414 INFO  [uinput] 已创建虚拟设备: JoyBridge Virtual Mouse
self-test OK: evdev_devices=6, uinput keyboard/mouse created and destroyed
```

## 3. Daemon 启动与停止

启动（`DaemonController.ensureRunning`）：
```sh
cd <stateDir> && nohup <binPath> --daemon --socket joybridge-daemon-v1 \
  --allow-uid 0,<appUid> --state-dir <stateDir> > <stateDir>/daemon.log 2>&1 < /dev/null &
```
随后最多等待 4 秒轮询连接抽象 Socket 并发送 `PING`；失败时读取 `<stateDir>/daemon.log` 末尾 20 行回传 UI。

Daemon 启动后写入 `<stateDir>/daemon.pid`，退出时删除。

停止：
1. 优先通过 IPC 发送 `SHUTDOWN`（安全关闭顺序：停止映射 → 释放所有虚拟键/鼠标键 → 取消 EVIOCGRAB → 销毁虚拟设备 → 关闭 fd → 退出）。
2. IPC 不可达时读取各候选目录的 `daemon.pid`（仅接受纯数字）并 `kill <pid>` 兜底。

## 4. SELinux 说明

- JoyBridge **不会** 执行 `setenforce 0`，要求设备保持 SELinux Enforcing。
- 诊断页显示：`getenforce`、`ls -Z /dev/uinput /dev/input/event*` 上下文、`dmesg | grep 'avc: denied'` 最近记录（无权限时显示为空）。
- 遇到权限错误时的排查顺序：
  1. 查看 Daemon 日志中的 errno（`UINPUT_NOT_AVAILABLE` / `PERMISSION_DENIED` / `SELINUX_DENIED` 等）。
  2. 检查 `/dev/uinput` 与 `/dev/input/event*` 的 DAC 权限（`crw-rw---- uhid uhid`、`root input`）。
  3. 查看 AVC 拒绝日志，确认是 Linux DAC 还是 SELinux 拒绝。
  4. 真机 Enforcing 下若 su 域（如 `u:r:magisk:s0` / `u:r:su:s0`）无法访问 uinput 或 input_device，需要最小化策略（后续可选 Magisk Module 的 `sepolicy.rule`，仅添加实际拒绝的最小 allow 规则）。
- 模拟器实测为 SELinux Permissive，因此真机 Enforcing 的策略差异属于**未验证项**（见 COMPATIBILITY.md）。

## 5. 前台服务与后台运行

- `MappingService` 为前台服务，Manifest 声明 `foregroundServiceType="connectedDevice|specialUse"`、`stopWithTask="false"` 并附带 `PROPERTY_SPECIAL_USE_FGS_SUBTYPE=gamepad_input_mapping_daemon_bridge`。运行时优先使用 `connectedDevice`（持续连接外接手柄/遥控器场景）；Android 14+ 若未授予 `BLUETOOTH_CONNECT` 运行时权限，则回退到清单同时声明的 `specialUse`（不冒充 connectedDevice）。
- 权限：`FOREGROUND_SERVICE`、`FOREGROUND_SERVICE_CONNECTED_DEVICE`、`FOREGROUND_SERVICE_SPECIAL_USE`、`WAKE_LOCK`、`BLUETOOTH_CONNECT`（Android 12+ 运行时申请）、`POST_NOTIFICATIONS`（Android 13+ 运行时申请，未授权时前台服务仍运行，仅通知更新被忽略）、`RECEIVE_BOOT_COMPLETED`（仅当用户开启「开机自动启动」时使用）、`REQUEST_IGNORE_BATTERY_OPTIMIZATIONS`（仅用于打开系统电池优化设置页）。
- 心跳与租约：`MappingService` 作为唯一 HeartbeatOwner 每 5 秒发送带 `sessionId` 的 `HEARTBEAT`；Daemon 租约默认 45 秒（`CLOCK_BOOTTIME` 跨休眠计时），只接受当前会话且序号递增的心跳；超时后安全停止映射并释放按键/独占。应用进程被杀后 Daemon 最长 45 秒内安全停止。
- WakeLock：仅当「映射已确认 ACTIVE 且用户开启屏幕关闭持续运行」时持有 `PARTIAL_WAKE_LOCK`（tag `JoyBridge:MappingCpu`），停止/失败/关闭选项/Service 销毁立即释放；不使用保持屏幕常亮。
- 自动恢复：`START_STICKY` 重建时校验 Root 与原 Daemon 会话；原会话仍在映射则只恢复心跳（不重复创建虚拟设备/不重复 EVIOCGRAB），Daemon 退出则重启并新建会话（5 分钟最多 3 次完整重启）；Root 不可用/独占失败/设备不存在时安全停止并报告。会话意图保存在 `/data/data/com.joybridge/files/mapping_session.json`（原子写入）。
- 开机启动：设置页「后台运行与待机」开关，默认关闭；`BootReceiver` 仅在设置开启时尝试启动服务（Android 12+ 后台启动前台服务可能受系统限制，失败不影响开机）。
- Daemon 单实例：抽象 Socket 名称唯一 + `<stateDir>/daemon.lock` 的 `flock(LOCK_EX|LOCK_NB)`；重复启动会被拒绝并返回 `DAEMON_START_FAILED`。恢复流程在重启 Daemon 前先 `GET_STATUS`/探测现有 Daemon，不会重复启动。
- 诊断：诊断页「后台运行诊断」展示 Service/Heartbeat/WakeLock/电源策略/Daemon/自动恢复真实数据；设置页展示电源限制、电池优化入口与厂商后台限制引导（详见 `docs/BACKGROUND_EXECUTION.md`、`docs/HEARTBEAT_DESIGN.md`、`docs/POWER_MANAGEMENT.md`、`docs/RECOVERY_STRATEGY.md`）。

## 6. 常见故障

| 现象 | 可能原因 | 处理 |
| --- | --- | --- |
| 首页显示「未检测到 Root 权限」 | 未安装 su / 未授权 / 授权弹窗超时 | 在 Root 管理器中允许 JoyBridge（建议「永久记住」），返回首页点刷新 |
| 「后台映射服务启动失败」 | 目录 noexec / SELinux 拒绝执行 / ABI 不匹配 | 查看诊断页 Daemon 输出；确认 APK 含设备 ABI（arm64-v8a 或 x86_64） |
| 「当前内核没有提供可用的 uinput 接口」 | 内核未启用 `CONFIG_INPUT_UINPUT` | Root 无法凭空创建 uinput；检查内核配置/模块，更换内核或设备 |
| 「无法创建虚拟输入设备」 | `/dev/uinput` 权限或 SELinux 拒绝 | 检查 `ls -lZ /dev/uinput` 与 AVC 日志 |
| 「设备被其他程序独占，无法进入独占模式」 | 其他应用已 EVIOCGRAB 该设备 | 关闭其他手柄工具，或改用非独占模式 |
| 按键重复触发 | 未开启独占模式，原始手柄事件仍进入系统 | 在全局设置或开始映射时开启独占模式（需确认应用能接受原始手柄输入被屏蔽） |
| 映射中按键卡住 | 应用进程异常退出 | 等待心跳租约超时（默认 45s，`CLOCK_BOOTTIME` 计时）自动释放，或使用首页「紧急停止」/终止 Daemon 进程 |
| 后台运行一段时间后提示「Daemon 心跳租约超时」 | 进程被系统冻结/省电策略限制/未开启屏幕关闭持续运行 | 查看设置页「后台运行与待机」电源状态、电池优化白名单与厂商后台限制引导；查看诊断页 Heartbeat/WakeLock/Recovery 字段 |
| 服务被回收后未自动恢复 | 自动恢复开关关闭 / Root 被撤销 / 手柄不存在 / 独占失败 / 5 分钟内恢复超过 3 次 | 查看诊断页「自动恢复」最近错误；重新点击「开始映射」手动重试 |
| 屏幕关闭后很快停止映射 | 未持有 WakeLock（选项关闭或获取失败）或系统 Low Power Standby 忽略 WakeLock | 设置页确认「屏幕关闭时保持映射」开启、WakeLock 显示已持有；Android 13+ 检查 Low Power Standby 状态与豁免 |
| 手柄未出现在设备页 | 手柄未被 Android 识别为 HID 游戏控制器，或 Daemon 未运行 | 先开始映射/测试启动 Daemon；用 `getevent -pl` 确认真实设备节点 |
| 开机自动启动无效 | Android 12+ 后台启动前台服务限制 | 需手动打开应用启动服务，或后续使用 Magisk Module 方案 |
