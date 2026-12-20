# 输入隔离审计报告（INPUT_ISOLATION_AUDIT）

日期：2026-12-20
范围：现有 JoyBridge MVP 的 EVIOCGRAB 独占实现、设备分组、启动/停止生命周期、IPC 与 UI 状态。

## 1. 结论摘要

用户反馈「启动映射后实体手柄原始输入仍传递给 Android，与映射操作同时发生」的**直接根因**是：

1. **普通映射启动默认没有执行 EVIOCGRAB**：App 的 `DaemonConnectionManager.startMapping()` 使用 `settings.exclusiveMode`（DataStore 默认 `false`），点击「启动并开始映射」时向 Daemon 发送 `exclusive=false`；Daemon 只有 `exclusive==true` 才调用 `EvdevDevice::grab()`。因此原始手柄事件继续被 Android InputReader 接收，同时 JoyBridge 输出虚拟键盘/鼠标，造成双重操作。
2. **设备分组只覆盖完整手柄节点，缺少 sysfs 物理关联**：旧 `DeviceManager::groupControllers()` 仅把 `isGameController==true` 的节点按 `uniq/phys/name+vendor+product` 归组；只暴露摇杆轴或手柄按钮的子节点（如独立轴节点）不会被归入 `nodes`，也就不会被独占；未读取 `/sys/class/input/eventX/device` 的 sysfs 物理父级，无法可靠关联同一实体控制器的多个 event 节点，也无法区分同型号的两个手柄。
3. **没有「映射运行 == 独占 ACTIVE」的强约束**：旧实现把观察模式与普通映射混在同一启动路径，`exclusive=false` 可静默启动；没有隔离状态机（IDLE/DISCOVERING/OPENING/GRABBING/ACTIVE/FAILED/RELEASING）、没有 required/grabbed/failedNodes 状态上报；UI 只显示「已启用」，无法体现真实独占情况。
4. **热插拔不会重建独占**：旧 `onDevicesChanged()` 只在活动组完全消失时停止映射；同一手柄新增/重建输入节点（event 编号变化）时不会重新 grab，新节点事件直接透传给 Android，而 UI 仍显示映射中。
5. **缺少输入来源追踪与审计手段**：旧 `RawEventRecord` 只有 type/code/value，无 devicePath/deviceName/groupId；没有 `input-audit` / `input-capture` 命令，无法确认每个按键/摇杆到底来自哪个 event 节点。

**FD 检查结论**：旧 `EvdevDevice` 已经使用单个持久 `fd_` 完成 open/ioctl(EVIOCGRAB)/read，**不存在**「read FD 与 grab FD 为两个不同 evdev client」的问题。此项不是根因；本次仍新增了 `lastGrabFd() == fd()` 断言和真实双客户端内核级测试来持续保证。

## 2. 检查过程与证据

### 2.1 旧代码位置（修复前）

- `app/src/main/java/com/joybridge/service/DaemonConnectionManager.kt`：`startMapping(exclusive: Boolean? = null)` → `val useExclusive = exclusive ?: settingsRepository.current().exclusiveMode`。
- `app/src/main/java/com/joybridge/ui/diagnostics/DiagnosticsScreen.kt`：全局设置中「默认使用独占模式（EVIOCGRAB）」开关，默认关闭（`SettingsRepository` 中 `exclusiveMode ?: false`）。
- `app/src/main/cpp/daemon/DaemonApp.cpp`：`startMappingLocked(bool exclusive, ...)`，仅当 `exclusive` 为 true 时循环调用 `device->grab()`；失败返回 `DEVICE_GRAB_FAILED`，无节点级状态。
- `app/src/main/cpp/device/DeviceManager.cpp`：`groupControllers()` 仅遍历 `info.isGameController` 节点，归组键为 `uniq → phys → name:vendor:product`。
- `app/src/main/cpp/device/EvdevDevice.cpp`：`open()` 单 FD；`grab()` 使用 `ioctl(fd_, EVIOCGRAB, 1)`；`readEvents()` 使用同一 `fd_`（正确）。

### 2.2 模拟器实测证据（修复前）

- 模拟器：Android 12 x86_64，root su，SELinux Permissive，手柄节点 `/dev/input/event5`（Xiaomi Joystick）。
- MVP 阶段日志：`开始映射: Xiaomi Joystick [非独占]`。
- 观察模式下向 `event5` 注入 A 键（`sendevent 1 304 1`）时，Android 界面直接响应该按键（焦点点击导航），证明原始事件确实到达 Android。
- 旧 `--diagnostics` 显示 `event3 "Xiaomi mouse integration"`（绝对鼠标，BTN_MOUSE + ABS_X/Y）与 `event5` 独立分组；无 sysfs 关联信息。

### 2.3 修复后实测证据（模拟器）

- 普通启动（默认）：`inputIsolation = {mode:"EXCLUSIVE", state:"ACTIVE", requiredNodes:1, grabbedNodes:1, nodes:[{path:"/dev/input/event5", grabbed:true, state:"GRABBED"}]}`，日志 `独占输入已激活: ctrl-ab233e5559c3ae3f 节点 1/1`。
- 独占期间第二客户端 `getevent -lt /dev/input/event5` 日志为空（Android InputReader 同为 evdev 客户端，因此也收不到原始事件）。
- 独占期间注入 X 键 → 虚拟键盘输出 `KEY_ENTER DOWN/UP`（映射正常）。
- 停止映射后第二客户端重新收到 `BTN_NORTH DOWN/UP`（原生输入恢复）。
- Android 应用层探针（`NativeInputProbe`）：独占映射运行时注入 A + 摇杆后，Activity 收到的原生手柄事件计数保持 `0 / 0`；停止映射后注入，计数增加为 `按键 12 次 / 运动 4 次`。
- 外部客户端占用 `event5` 时启动映射：返回 `INPUT_NODE_GRAB_FAILED`（errno=16 EBUSY，failedNodes 包含 `/dev/input/event5`），`mappingActive=false`、`mappingState=FAILED`，UI 显示「无法启用独占输入 / 独占失败：/dev/input/event5（errno=16）」；外部占用释放后重试成功。
- 原生双客户端测试（`test_exclusive_isolation`）在真实内核上验证：uinput 键盘/鼠标节点 + 真实手柄节点，grab client 收到事件、第二客户端收不到；release 后第二客户端恢复收到。

## 3. 修复方案概览

| 问题 | 修复 |
| --- | --- |
| 普通映射未独占 | 普通映射**强制 EXCLUSIVE**（`observe=false` 时无论请求参数如何都执行 EVIOCGRAB）；观察模式仅由手柄测试页 `observe=true` 手动使用 |
| 多节点/物理关联 | 新增 `ControllerGroupScanner` + `PhysicalDeviceMatcher`：读取 sysfs `/sys/class/input/eventX/device` 的 realpath 与物理父级（HID 实例/USB 接口/uhid 实例），并查集合并 sysfsParent/uniq/phys；同物理父设备的手柄输入节点进入 `nodes`（需独占），其他兄弟节点仅进入 `relatedNodes`（审计/捕获，不误抓键盘/触摸板）；禁止仅按名称/VID/PID 合并；同型号两个手柄因 uniq/phys/sysfsParent 不同而独立 |
| 全有或全无 | 新增 `ControllerGroupGrabManager`：IDLE→DISCOVERING→OPENING→GRABBING→ACTIVE / FAILED→RELEASING→IDLE；打开全部节点后逐一 EVIOCGRAB；任一失败回滚已抓取节点并关闭全部 FD；只有全部必要节点成功才 `ACTIVE` 并允许启动映射 |
| FD 一致性 | `EvdevDevice` 单 FD RAII；`lastGrabFd()` 记录实际执行 EVIOCGRAB 的 fd，测试断言与 `fd()` 相同 |
| 启动顺序 | `DaemonApp::startMappingLocked`：识别 ControllerGroup → GrabManager.acquire(全部节点) → 注册 epoll → 绑定 translator → 独占后同步当前按键/轴状态（不喂引擎，避免遗留按键误触发）→ 启动 timer → `mappingState=RUNNING` → 推送 `MAPPING_STARTED` |
| 停止/异常 | 停止：停止引擎 → 释放虚拟键/鼠标键 → 取消全部 EVIOCGRAB → 关闭 FD → 更新状态；覆盖用户停止/紧急停止/服务停止/SHUTDOWN/心跳超时/设备断开/读取错误/节点变化重建失败 |
| 热插拔 | `DeviceManager::refresh` 比较节点集合（含 event 编号变化）；活动组节点集合变化时 `rebuildIsolationForActiveGroupLocked` 释放旧独占并对新节点集合重新全有或全无独占，失败则安全停止并保留 FAILED 诊断；活动组消失则安全停止并报 `INPUT_NODE_DISCONNECTED` |
| IPC/UI 状态 | `DaemonStatus` 增加 `mappingState` 与 `inputIsolation`；新增错误码 `EXCLUSIVE_INPUT_FAILED / CONTROLLER_GROUP_NOT_FOUND / INPUT_NODE_OPEN_FAILED / INPUT_NODE_GRAB_FAILED / INPUT_NODE_DISCONNECTED / INPUT_GROUP_CHANGED / PARTIAL_GRAB_ROLLBACK`；新增 `GET_INPUT_GROUPS`、`START_INPUT_CAPTURE`、`STOP_INPUT_CAPTURE`、`GET_INPUT_CAPTURE`；首页显示真实独占状态与失败节点；诊断页增加「输入隔离诊断」与「Android 原生手柄事件探针」 |
| 输入来源追踪 | `RawEventRecord` 增加 `devicePath/deviceName/groupId`；`--verbose` 时逐事件记录 timestamp/groupId/devicePath/deviceName/kind/code/rawValue/normalizedValue/pressed；`joybridge-ctl` 新增 `input-audit / input-groups / input-capture / isolation` |

## 4. 未覆盖/遗留风险

- **真机蓝牙/USB 多节点手柄**：模拟器仅验证单节点 Xiaomi Joystick + 虚拟多节点；实体蓝牙/USB 手柄的多 event 节点分组、HID 父级关系与真实断开重连需真机验收（标记 PENDING）。
- **真机 SELinux Enforcing** 下 root 域访问 `/sys/class/input/*/device` 与 EVIOCGRAB 的策略差异未验证。
- **热插拔重建独占**在模拟器上难以构造「同一实体手柄新增节点」场景，逻辑已实现并有单元测试覆盖 GrabManager 层与分组稳定性，但 DaemonApp 运行时热插拔重建需真机验证。
- **独占模式下原始输入的未映射透传**未实现（按需求屏蔽全部原始输入）。
