# 输入子系统（evdev / uinput）

## 1. 设备扫描与识别

`DeviceManager::scanAllDevices()` 遍历 `/dev/input/event*`，对每个节点用 `EvdevDevice::probe()` 查询：

- `EVIOCGNAME` / `EVIOCGPHYS` / `EVIOCGUNIQ` / `EVIOCGID`（bus/vendor/product/version）
- `EVIOCGBIT(0)` 事件类型、`EVIOCGBIT(EV_KEY)` 按键、`EVIOCGBIT(EV_ABS)` 绝对轴、`EVIOCGBIT(EV_REL)` 相对轴
- 每个轴 `EVIOCGABS` 获取 value/min/max/flat/fuzz/resolution

`DeviceClassifier::isGameController()` 综合判断（不依赖名称）：

1. 必须同时具备 `EV_KEY` 与 `EV_ABS`；
2. 排除触摸屏（`BTN_TOUCH` + `ABS_MT_POSITION_X`）与纯鼠标；
3. 统计标准手柄按钮（A/B/X/Y/LB/RB/LT/RT/SELECT/START/MODE/L3/R3/DPAD_*）；
4. 至少 2 个手柄特征按钮，并且具备摇杆（ABS_X/Y 或 ABS_RX/RY）、十字键或 ≥4 个手柄按钮；或具备完整摇杆+扳机轴。

虚拟设备排除：名称包含 `JoyBridge Virtual`，或 `BUS_VIRTUAL(0x06)` + Vendor `0x4A42`。虚拟键盘/鼠标的设备 ID：Vendor `0x4A42`、Product `0x0001/0x0002`、Version 1、Bus `0x06`。

### 设备身份与多节点归组

- `identityKey()`：`bus:vendor:product:name:uniq(or phys):capabilityFingerprint`，其中指纹是对事件类型/按键/轴集合的 FNV-1a 哈希。
- `groupId = "ctrl-" + fnv1a(identityKey)`，与 `/dev/input/eventX` 节点号无关，重启或重连后保持稳定。
- 同一实体控制器暴露的多个 event 节点按 `uniq` 或 `phys` 归为一组；主节点按能力评分选取（双摇杆 > 十字键 > 扳机 > 按钮数量）。

### 热插拔

`DeviceManager` 启动独立线程：`inotify_add_watch("/dev/input", IN_CREATE|IN_DELETE|IN_ATTRIB|IN_MOVED_TO|IN_MOVED_FROM)`，事件到达后等待 60ms 让内核完成节点初始化再全量重扫；另有 2 秒周期兜底扫描。变化时计算 added/removed groupId 回调 DaemonApp，推送 `DEVICE_CONNECTED` / `DEVICE_DISCONNECTED`。

## 2. 读取与恢复

- 打开方式：`O_RDWR|O_NONBLOCK|O_CLOEXEC`，无写权限时回退 `O_RDONLY`（观察模式仍可用）。
- Mapping 线程用 `epoll` 管理所有活动节点 fd；`read()` 每次最多 64 个 `input_event`，`EAGAIN` 视为无数据，`ENODEV`/0 视为断开。
- `EV_KEY`、`EV_ABS`、`EV_SYN` 由 `InputTranslator` 转换；`SYN_DROPPED` 触发 `resync()`：用 `EVIOCGKEY` 重读按键位图、`EVIOCGABS` 重读所有轴当前值，对比快照并补发差异输入，避免事件队列溢出后按键/轴状态不一致。
- `EVIOCGRAB`：仅在用户显式开启独占模式时，对目标手柄组内节点执行；失败返回 `DEVICE_GRAB_FAILED`/`PERMISSION_DENIED`（含 errno）并中止启动，不留下半独占状态。关闭 fd 时内核自动释放独占，代码仍显式 `ungrab()`。

## 3. 标准化模型

`ControllerInput{ kind(Button/Axis/Hat/Trigger), sourceName, eventType, eventCode, rawValue, normalizedValue, timestampNs, pressed }`。

标准名称：
- 按钮：`A B X Y LB RB LT RT SELECT START MODE L3 R3 DPAD_UP/DPAD_DOWN/DPAD_LEFT/DPAD_RIGHT C Z`
- 轴：`LEFT_STICK_X/Y`、`RIGHT_STICK_X/Y`
- 扳机：`LEFT_TRIGGER`、`RIGHT_TRIGGER`
- 十字键轴：`HAT0_X`、`HAT0_Y`

映射：`BTN_SOUTH→A`、`BTN_EAST→B`、`BTN_NORTH→X`、`BTN_WEST→Y`、`BTN_TL→LB`、`BTN_TR→RB`、`BTN_TL2→LT`、`BTN_TR2→RT`、`BTN_THUMBL/R→L3/R3`、`ABS_Z→LEFT_TRIGGER`、`ABS_RZ→RIGHT_TRIGGER`、`ABS_GAS→RIGHT_TRIGGER`、`ABS_BRAKE→LEFT_TRIGGER` 等。

### 归一化

- 双极轴：以 `(min+max)/2` 为中心分段线性映射到 `[-1,1]`，钳制非法值，应用校准（中心偏移、缩放、反转）。
- 单极扳机：`min<0<max` 的以 0 为中心轴按 `raw>0 ? raw/max : 0` 归一化到 `[0,1]`；其余按 `(raw-min)/(max-min)`。
- 组合扳机轴（`settings.triggerMode="combined"`）：`ABS_Z` 先转双极，负半轴为 LT、正半轴为 RT。
- 十字键：`ABS_HAT0X/Y` 的 -1/0/1 同时生成虚拟按钮 `DPAD_*`，并与 `BTN_DPAD_*` 合并（OR）。
- 校准：`START_CALIBRATION` 期间累积摇杆各轴平均值，`STOP_CALIBRATION` 计算中心偏移并写回 translator；结果通过 IPC 返回给「鼠标设置」页显示。

## 4. uinput 虚拟设备

- 打开 `/dev/uinput`：`O_WRONLY|O_NONBLOCK|O_CLOEXEC`；错误区分 `ENOENT/ENODEV/ENXIO/ENOSYS`（`UINPUT_NOT_AVAILABLE`）与 `EACCES/EPERM`（`PERMISSION_DENIED`），错误结构包含 errno 与中文说明。
- 创建流程：`UI_SET_EVBIT` → `UI_SET_KEYBIT/RELBIT` → `UI_DEV_SETUP`（`uinput_setup` + `input_id`）→ `UI_DEV_CREATE`；若内核不支持 `UI_DEV_SETUP` 则回退写入 legacy `uinput_user_dev`。
- 虚拟键盘：注册 `EV_KEY` 全部 `KEY_*`（跳过 `BTN_TOUCH`），维护 `keyState_` 去重，`releaseAll()` 释放所有已按下键并发送 `SYN_REPORT`。
- 虚拟鼠标：注册 `EV_KEY`（`BTN_LEFT/RIGHT/MIDDLE/BACK/FORWARD/SIDE/EXTRA`）与 `EV_REL`（`REL_X/Y/WHEEL/HWHEEL` 及 HI_RES 若存在）；`move/scroll/buttonDown/buttonUp/releaseAll`，每次变更后 `SYN_REPORT`。
- 销毁：`UI_DEV_DESTROY` → close；`UinputManager::shutdown()` 先 `releaseAll()` 再销毁，避免虚拟按键遗留。

## 5. 物理手柄输入节点扫描与独占（2026-12-20 更新）

### 5.1 sysfs 物理关联

`EvdevDevice::queryInfo()` 额外解析 `/sys/class/input/eventX/device` 的 `realpath`：

- `sysfsPath`：如 `/sys/devices/.../input/input5`
- `sysfsParent`：其父目录（HID 设备实例，如 `.../0005:045E:02FD.0003`、USB 接口 `.../0003:045E:028E.0001`、uhid 实例）。
- 对 `/sys/devices/virtual/input` 这一所有虚拟设备共享的父目录，改用各自 `inputN` 路径作为 `sysfsParent`，避免无关虚拟设备被合并。

`PhysicalDeviceMatcher::physicalKey()` 优先级：`sysfsParent → uniq → phys(去掉 /inputN 后缀) → node:<eventPath>`；**绝不**仅凭名称/VID/PID 合并。

`ControllerGroupScanner::scan()` 用并查集合并共享任意物理标识（sysfsParent / uniq / phys）的节点：

- 同物理父设备下至少有一个手柄输入节点才形成 ControllerGroup；
- `nodes` = `DeviceClassifier::isGamepadInputNode()` 为真的节点（完整手柄节点、仅轴子节点、仅手柄按钮子节点）；这些节点全部需要独占；
- `relatedNodes` = 同物理父设备下的全部输入节点（可能含键盘/媒体节点），仅用于审计与输入捕获，不参与独占；
- 排除：触摸屏（BTN_TOUCH+ABS_MT_POSITION_X）、纯键盘、纯鼠标/绝对鼠标（BTN_MOUSE + ABS_X/Y）、JoyBridge 虚拟键盘/鼠标；
- `groupId` 身份锚点：uniq → phys → sysfsParent → path，加上 bus/vendor/product/name/能力指纹；重连后 event 编号变化 groupId 保持稳定；两个同型号手柄锚点不同不会合并。

### 5.2 ControllerGroupGrabManager

| 状态 | 含义 |
| --- | --- |
| IDLE | 未持有任何节点 |
| DISCOVERING | 校验目标组节点列表 |
| OPENING | 依次打开全部 `nodes`，保持长期 FD |
| GRABBING | 对每个 FD 执行 `EVIOCGRAB`（与 read 同一 FD/evdev client） |
| ACTIVE | 全部必要节点独占成功（`grabbedNodes == requiredNodes`） |
| FAILED | 任一节点打开/独占失败，已回滚全部已抓取节点并关闭 FD，保留节点诊断 |
| RELEASING | 释放独占与关闭 FD |

- **全有或全无**：`requiredNodes` 必须全部 `GRABBED` 才 `ACTIVE`；否则 `rollbackLocked()` 对已 grab 节点 `EVIOCGRAB(0)` 后关闭，节点状态标记 `ROLLED_BACK`/`FAILED`/`NOT_ATTEMPTED`，返回错误码 `INPUT_NODE_OPEN_FAILED` 或 `INPUT_NODE_GRAB_FAILED`（含 failedPath、errno、已回滚数量）。
- **FD 一致性**：`EvdevDevice` 单 FD RAII；`grab()` 成功后记录 `lastGrabFd_ = fd_`；测试断言 `lastGrabFd() == fd()`。不存在二次 open 作为 grab fd 的情况。
- **释放**：`release()` 幂等；对每个 grabbed FD 执行 `ungrab()` 再 `close()`；节点状态清空，状态回 `IDLE`。
- **观察模式**：`acquire(group, exclusive=false)` 仅打开 `nodes` 并保持 FD 供读取，不调用 EVIOCGRAB；`mode="OBSERVE"`、`requiredNodes=0`、`grabbedNodes=0`、节点状态 `OBSERVE`。

### 5.3 诊断命令

- `joybridge-ctl input-groups` / `GET_INPUT_GROUPS`：返回 `groups`（含 nodes/relatedNodes/sysfsParent）、`nodes` 审计数组、`isolation`、`mappingState`。
- `joybridge-ctl input-audit`：逐节点打印 `eventPath/deviceName/group/gamepadCandidate/selectedForGrab/grabState/sysfsParent`。
- `joybridge-ctl input-capture --device <groupId> --seconds N` / `START_INPUT_CAPTURE` + `STOP_INPUT_CAPTURE`：打开该组全部输入节点（含 relatedNodes，非独占、诊断用途）或复用映射活动设备，统计各节点事件计数并返回带 `devicePath/deviceName/groupId` 的原始事件列表。
- `joybridge-ctl isolation`：输出当前 `inputIsolation` 状态。

## 6. Android 原生按键捕获与虚拟键盘输出（2026-12-20 更新）

### 6.1 输入捕获

`InputTranslator::translate()` 对 `EV_KEY`：先按手柄按钮解析（`canonicalButtonName`），若为空则调用 `androidKeyNameFromLinux(ev.code)`；命中 Android 原生按键时生成 `ControllerInput{kind=Button, sourceName="ANDROID_*"}` 并更新状态快照（`InputState`），可被手柄测试页与映射编辑器实时捕获显示。`resync()` 同样支持 `ANDROID_*` 键的当前按下状态恢复。

### 6.2 虚拟键盘能力（仅键盘设备）

`VirtualKeyboard::create()` 仅注册 `key < 0x100` 的经典 `KEY_*` 与 `KEY_APPSELECT(580)`、`KEY_VOICECOMMAND(582)`，不再注册 `BTN_MOUSE/BTN_GAMEPAD/BTN_JOYSTICK` 等按钮。这样 Android 只将该设备识别为键盘（`SOURCE_KEYBOARD`），不会误分类为手柄/鼠标设备；同时所有 Android 原生按键（BACK/MENU/HOME/VOLUME_UP/VOLUME_DOWN/POWER/SEARCH/APP_SWITCH/VOICE_ASSIST/CAMERA/MUTE/媒体键/SLEEP/WAKEUP）均已注册。

### 6.3 选择性内核长按重复

uinput 设备 `EV_REP` 的重复延迟/周期默认 0，内核不会自动重复。`VirtualKeyboard` 创建后通过 sysfs 定位自身 `/dev/input/eventX` 并保持 fd，按键按下/释放时调用 `EVIOCSREP`：

| 按键 | 内核重复 | 原因 |
| --- | --- | --- |
| `KEY_VOLUMEUP/DOWN`、方向键、`BACKSPACE`、`DELETE`、`PAGEUP/DOWN`、`KEY_HOME/END` | 250ms / 33ms | 与实体键盘一致：长按连续调节音量、文本光标移动、退格删除 |
| `KEY_POWER`、`KEY_HOMEPAGE`、`KEY_BACK`、`KEY_MENU`、`KEY_SEARCH`、`KEY_APPSELECT`、媒体键等 | 0 / 0（单次按下） | 由 Android 原生识别长按（电源菜单、助手等）；若内核重复，Android 会将其视为多次按键（例如电源键重复触发相机手势） |

实测：按住 `KEY_VOLUMEUP` 1.4s 使系统音量从 30 连续升至 64；按住 `KEY_POWER` 1.1s 触发 `WindowManager: powerLongPress`（原生电源长按）。
