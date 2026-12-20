# 兼容性与验证状态

> 诚实标注：本项目已在 **Android 12 x86_64 模拟器（OPPO 模拟器机型配置，内核 5.4.32，root su，SELinux Permissive，`/dev/uinput` 可用，手柄设备 `Xiaomi Joystick`）** 完成完整运行验证，并在 **Android 16 平板真机（Android 16 / KernelSU / SELinux Enforcing）真机**上完成安装、Root、Daemon 部署、前台服务、通知、WakeLock、设置/诊断页、后台切换、真实熄屏与安全停止验证；**尚未在真机 + 实体蓝牙/USB 手柄上完成按键映射全流程（当前平板未连接手柄）**，详见第 7 节。

## 1. 已在模拟器验证通过的项目

| 能力 | 验证方式 | 结果 |
| --- | --- | --- |
| `joybridge-daemon --diagnostics` | root 运行，输出系统/设备/uinput/控制器信息 | ✅ 真实数据（Android 12/SDK 32、6 个 evdev 设备、Xiaomi Joystick 识别为手柄、uinput 键盘/鼠标 OK） |
| `--self-test` | 真实创建并销毁虚拟键盘/鼠标 | ✅ 通过 |
| evdev 读取与手柄识别 | 能力查询、扫描、打开、EVIOCGKEY/EVIOCGABS、读取 | ✅ 通过（`test_device_uinput_integration`） |
| uinput 虚拟键盘/鼠标 | 创建后系统枚举到 `JoyBridge Virtual Keyboard/Mouse`，能力正确，虚拟设备被排除出控制器列表 | ✅ 通过 |
| 按键映射 | `sendevent` 注入 X(307) → 虚拟键盘 `KEY_ENTER` DOWN/UP；MODE(316) → `KEY_SPACE` | ✅ 通过 |
| 组合键 | LB+A → `KEY_LEFTCTRL` + `KEY_C`，且抑制普通 A→鼠标左键 | ✅ 通过 |
| 十字键 → 方向键 | 注入 `ABS_HAT0Y=-1` → `KEY_UP` DOWN/UP | ✅ 通过 |
| 摇杆 → 鼠标移动 | 注入 `ABS_X=1000000` → 虚拟鼠标连续 `REL_X`（约 15px/8.3ms ≈ 120Hz） | ✅ 通过 |
| 鼠标按键 | A(304) → `BTN_LEFT` DOWN/UP | ✅ 通过 |
| 引用计数 / 多输入源 | 单元测试覆盖（A/B 同映射 Space 等） | ✅ 通过 |
| 所有模式 | hold/toggle/tap/double_tap/long_press/repeat/analog/threshold 单元测试 | ✅ 通过 |
| 死区/曲线/加速度/迟滞/小数累积 | 单元测试（10 项检查等） | ✅ 通过 |
| EVIOCGRAB 独占 | 对 Xiaomi Joystick 执行 grab/ungrab 成功，映射正常 | ✅ 通过（模拟器） |
| 会话心跳租约 | ctl 指定 leaseMs=1500 无心跳，1.5s 后自动停止映射并释放（App 默认 45s，见第 6 节） | ✅ 通过 |
| 安全关闭 | IPC SHUTDOWN → 销毁虚拟设备、退出码 0 | ✅ 通过 |
| APK 内 Daemon 部署 | 应用通过 su 从 nativeLibraryDir 复制到 `/data/local/tmp/joybridge/bin` 并自检/启动 | ✅ 通过 |
| 前台服务通知 | 常驻通知含真实映射状态/手柄/配置/心跳/CPU 唤醒与「打开应用」「停止映射」操作 | ✅ 通过 |
| UI 全流程 | 首页状态、开始/停止映射、紧急停止、手柄测试（观察模式实时可视化+原始事件）、映射编辑（点击槽位保存并热更新）、配置管理（恢复默认示例）、诊断页、停止服务 | ✅ 通过（模拟器 UI 自动化操作 + 截图确认） |
| 后台运行 | 切到其他应用/Activity 销毁/30 分钟后台长跑（第 6 节与 `LONG_RUN_TEST_REPORT.md`） | ✅ 通过（模拟器） |

## 2. 尚未验证 / 已知限制

### 未验证（需真机）
- 物理手机上的 Magisk / KernelSU / APatch / 标准 su 授权流程与 SELinux **Enforcing** 下的 uinput/evdev 访问策略。
- 实体蓝牙手柄、USB 手柄的按键/轴编码差异（不同厂商 A/B 键位、扳机轴范围、摇杆极性）。
- 不同厂商 Android 系统的鼠标光标显示、右键/滚轮/侧键行为、输入法（物理键盘导致屏幕键盘消失）。
- 部分设备的 uinput 设备节点名或权限不同（如 `/dev/input/uinput`）。

### 已知限制
- **独占模式下原始手柄输入不会透传**：开启 EVIOCGRAB 后其他应用不再收到原始手柄事件；未实现「未映射输入通过虚拟手柄透传」。
- **组合扳机轴**：支持 `triggerMode=combined` 将单个 `ABS_Z` 拆分为 LT/RT，但只针对 `ABS_Z`；需要按设备实测确认。
- **扳机初始值**：兼容 `min>=0` 单极与 `min<0<max` 以 0 为中心两种范围；其他非标准范围按 `(raw-min)/(max-min)` 处理，可能需校准。
- **多手柄同时映射**：Daemon 支持列出多个手柄并选择其一活动，MVP 仅允许一个活动映射手柄（架构已按组抽象，可扩展多活动设备）。
- **未映射输入透传、虚拟手柄重输出**：未实现。
- **自动切换配置（前台应用 → Profile）**：未实现（第二阶段）；设置中未申请使用情况访问权限。
- **宏/序列/双击/长按/连发/层切换**：双击/长按/连发已实现；宏（MACRO/SEQUENCE）与 LAYER_SWITCH 未实现。
- **Magisk Module**：未实现（规划见第二阶段）。
- **性能数据**：未在真机测量延迟数值；仅从结构上保证输入循环单线程 epoll + 120Hz timerfd，不做编造。
- **`specialUse` 前台服务类型**：适用于非 Play 商店/Root 工具场景；若上架 Play 需重新评估前台服务类型。
- **开机启动**：Android 12+ 对后台启动前台服务有限制，可能需用户手动打开应用。
- **Release APK 已签名（v0.2）**：`app-release.apk` 使用发布者本地私有密钥库（不随仓库分发；证书 CN=CuNeCl，alias `joybridge`）签名，APK Signature Scheme v2 校验通过；请妥善备份密钥库，后续升级需使用同一签名。

## 3. 真机验收清单（Phase 0 / MVP）

在目标真机上依次执行：

```sh
# 1. Root 与 SELinux
su -c 'id'                       # 期望 uid=0(root)
su -c 'getenforce'               # 期望 Enforcing
# 2. uinput
su -c 'ls -lZ /dev/uinput'       # 期望存在且可访问
# 3. 连接蓝牙/USB 手柄后查看设备
su -c 'getevent -pl'             # 找到手柄节点与能力
# 4. 安装 Debug APK 并打开，授权 Root
# 5. 首页 → 启动并开始映射；诊断页确认：
#    Root 可用、uinput 键盘/鼠标 Ready、手柄已识别
# 6. 手柄测试页注入/按键确认实时可视化与原始事件
# 7. 映射验证：A → 鼠标左键、左摇杆 → 鼠标移动、X → Enter、LB+A → Ctrl+C
# 8. 断开手柄确认自动停止且无按键遗留
# 9. 杀掉应用进程，确认 ≤10s 自动停止映射并释放按键
# 10. 开启独占模式重复 7，确认其他应用不再收到原始手柄输入
```

如真机某项失败，请收集诊断页「复制诊断报告」与 Daemon 日志（`/data/local/tmp/joybridge/daemon.log`）再定位；不要通过关闭 SELinux 绕过问题。

## 4. 独占输入验证记录（2026-12-20）

### 4.1 模拟器已验证

| 验证项 | 方法 | 结果 |
| --- | --- | --- |
| 普通映射强制独占 | 首页/ctl 启动映射，查看 `inputIsolation` | ✅ `mode=EXCLUSIVE, state=ACTIVE, requiredNodes=1, grabbedNodes=1`，节点 `/dev/input/event5 GRABBED` |
| 原始事件被屏蔽（内核级） | 独占期间第二个独立 evdev client `getevent -lt /dev/input/event5` + 注入 X 键 | ✅ 第二客户端日志为空；虚拟键盘收到 `KEY_ENTER DOWN/UP` |
| 原始事件被屏蔽（Android 应用层） | 诊断页 `NativeInputProbe`（Activity dispatchKeyEvent/dispatchGenericMotionEvent）+ 注入 A/摇杆 | ✅ 独占映射运行时探针计数保持 `0 / 0`，虚拟鼠标输出 `BTN_MOUSE DOWN + REL_X` |
| 停止映射恢复原生输入 | `STOP_MAPPING` 后再次注入 | ✅ 第二客户端收到 `BTN_NORTH DOWN/UP`；探针计数增加（`按键 12 次 / 运动 4 次`） |
| 独占失败全有或全无 | `joybridge-ctl hold-grab /dev/input/event5` 占用后启动映射 | ✅ 返回 `INPUT_NODE_GRAB_FAILED`（errno=16 EBUSY，failedNodes 含 event5），`mappingActive=false`，UI 显示失败节点卡片；释放后重试成功 |
| 多节点独占 + 回滚 | `test_grab_manager` / `test_exclusive_isolation`（uinput 键盘+鼠标多节点） | ✅ 全部节点 GRABBED；第二客户端在两个节点均收不到事件；释放后恢复；`/dev/null` 失败时已抓取节点回滚（ROLLED_BACK）、后续节点 NOT_ATTEMPTED |
| 真实手柄节点双客户端隔离 | `test_exclusive_isolation` 使用 Xiaomi Joystick 节点（1/1） | ✅ grab client 收到注入事件，第二客户端收不到；释放后第二客户端恢复 |
| 同型号手柄不合并 / 多节点归组 / sysfs 关联 | `test_controller_group`（合成能力/物理标识） | ✅ 通过（8 个用例） |
| 绝对鼠标不误判为手柄节点 | `event3 "Xiaomi mouse integration"`（BTN_MOUSE+ABS_X/Y） | ✅ `gamepadCandidate=false`，未被选中独占 |
| 观察模式 | 手柄测试页 `observe=true` | ✅ `mode=OBSERVE, state=ACTIVE, requiredNodes=0`，不调用 EVIOCGRAB，第二客户端仍能收到原始事件 |
| 集成脚本 | `tests/integration/test_exclusive_isolation.sh`、`test_full_mapping.sh` | ✅ 全部 PASS |

### 4.2 仍未验证（真实硬件 PENDING）

- 真实蓝牙手柄（如 Xbox/DS4/DS5 蓝牙）与真实 USB 手柄的多 event 节点归组与全节点独占。
- 真实手柄的蓝牙断开/重连、USB 拔出/重插、event 编号变化后的自动重新独占（`rebuildIsolationForActiveGroupLocked` 已实现但仅在模拟器上验证了 GrabManager 层与分组稳定性）。
- 真机 SELinux Enforcing 下 sysfs 读取与 EVIOCGRAB 策略。
- 复合设备（手柄 + 键盘/触摸板同一 HID）上真实节点的 `relatedNodes` 与独占选择（合成测试已覆盖，真机待确认）。
- 真实手柄按键在独占下的完整系统行为（除 A/X 外的 B/Y/扳机/十字键在真机上的 Android 端阻断）。

注意：EVIOCGRAB 不会让实体手柄从 Android 设备列表中消失，`dumpsys input` 仍可能显示该设备；判断独占是否成功应依据 `inputIsolation` 状态、第二 evdev 客户端是否收到事件、以及 Android 应用层探针计数，而非设备列表。

## 5. Android 原生按键支持验证记录（2026-12-20）

### 5.1 模拟器已验证

| 验证项 | 方法 | 结果 |
| --- | --- | --- |
| 7 个必需 Android 原生按键输出键码 | `android_keys_actions` 配置：A→BACK、B→MENU、X→HOME、Y→SEARCH、LB→VOL_UP、RB→VOL_DOWN、START→POWER；`getevent` 观测虚拟键盘 | ✅ 依次输出 `KEY_BACK(158)`、`KEY_MENU(139)`、`KEY_HOMEPAGE(172)`、`KEY_SEARCH(217)`、`KEY_VOLUMEUP(115)`、`KEY_VOLUMEDOWN(114)`、`KEY_POWER(116)` DOWN/UP（另 SELECT→`KEY_APPSELECT(580)`） |
| BACK 系统行为 | App 在「诊断」页注入 A（ANDROID_BACK） | ✅ 应用返回上一页（首页）；探针记录 `KEYCODE_BACK action=1 repeat=0` |
| HOME 系统行为 | 注入 X（ANDROID_HOME） | ✅ `mCurrentFocus` 变为 `app.lawnchair/.LawnchairLauncher`（回到桌面） |
| MENU / SEARCH 系统投递 | App 在诊断页注入 B/Y，读取探针 | ✅ `虚拟键盘系统按键计数 4 次`，最近系统按键事件 `KEYCODE_SEARCH action=1 repeat=0`；原始手柄计数保持 `0 / 0` |
| VOLUME 短按 | 音量置 30，注入 RB / LB | ✅ 30 → 29 → 30（Android 原生音量键逐档调节） |
| VOLUME 长按 | 按住 LB 1.4s（内核 EV_REP 重复） | ✅ 音量 30 → 64（连续调节，与实体键盘一致） |
| POWER 短按 | 注入 START 120ms，查看 `WindowManager` 日志 | ✅ `powerPress: ... mShortPressOnPowerBehavior=1`（Android 原生电源键处理；模拟器无头环境 mWakefulness 未实际休眠） |
| POWER 长按 | 按住 START 1.1s（POWER 不启用内核重复） | ✅ `WindowManager: powerLongPress: ... mLongPressOnPowerBehavior=5`（Android 原生电源长按处理） |
| 短按/长按自定义配置 | `android_keys_short_long`：MODE `short_press`→ANDROID_BACK、`long_press`(500ms)→ANDROID_HOME | ✅ 短按 MODE → 应用返回上一页（BACK）；长按 850ms MODE → 桌面（HOME） |
| 未映射 Android 按键透传 | `android_keys_passthrough` + 虚拟测试手柄（`joybridge-pad` 提供 KEY_BACK/KEY_VOLUMEUP） | ✅ 独占抓取该手柄期间，`KEY_BACK`/`KEY_VOLUMEUP` 被捕获并透传到虚拟键盘（保持原生行为） |
| android_key 来源自定义映射 + 混合透传 | `android_keys_source_map`：ANDROID_BACK→SPACE、ANDROID_HOME→ENTER；`joybridge-pad` 注入 KEY_BACK/KEY_HOMEPAGE/KEY_MENU | ✅ 虚拟键盘输出 `KEY_SPACE`、`KEY_ENTER`；未映射的 `KEY_MENU` 继续透传；原 `KEY_BACK`/`KEY_HOMEPAGE` 不再透传 |
| UI 配置全流程 | App 映射编辑：MODE 槽位 → 动作对话框「安卓系统键」分类 → 选择「返回键（KEYCODE_BACK）」→ 保存（热更新规则数 12→13）→ 注入 MODE | ✅ 选项/说明可见；保存后热更新成功；注入 MODE 触发 Android 返回（映射编辑页返回首页） |
| 虚拟键盘设备分类 | `getevent -pl` / 原生测试检查能力 | ✅ 仅注册键盘 `KEY_*` 能力（含全部 Android 原生键），不注册 `BTN_MOUSE/BTN_GAMEPAD/BTN_JOYSTICK`，Android 仅识别为键盘 |
| 选择性内核重复 | 原生测试 `virtual_keyboard_repeat_only_for_repeatable_keys` | ✅ 音量/方向/退格长按产生 `value=2` 重复；POWER/HOMEPAGE/BACK/MENU/SEARCH 长按无重复（0/0） |

### 5.2 仍未验证（真实硬件 PENDING）

- 真实蓝牙/USB 手柄或遥控器上物理 Android 系统键（KEY_BACK/HOME/VOLUME/POWER 等）的实际键码与多节点归组（本次以虚拟测试手柄 `JB Test Remote` 提供真实 uinput/evdev 链路验证）。
- 不同厂商 Android 系统对 `KEYCODE_MENU`/`KEYCODE_SEARCH` 的可见响应差异（部分手机系统无菜单/搜索界面，本次通过 Android 应用层探针确认事件已正确分发为 `KEYCODE_MENU/KEYCODE_SEARCH`）。
- 真机息屏/锁屏状态下 POWER/VOLUME 长按行为（模拟器无头环境电源键不实际改变 `mWakefulness`，但 WindowManager 已收到并处理 `powerPress`/`powerLongPress`）。

## 6. 后台运行与待机可靠性验证记录（2026-12-20）

### 6.1 模拟器已验证

| 验证项 | 方法 | 结果 |
| --- | --- | --- |
| 心跳 Owner 与租约参数 | `GET_STATUS` 查看 `leaseMs/sessionId/heartbeatType/heartbeatAcceptedCount/leaseRemainingMs` | ✅ `leaseMs=45000`、`heartbeatType=SERVICE_OWNER`、5s 递增、租约剩余保持 40s+ |
| 前台服务与通知 | `dumpsys activity services com.joybridge`、`dumpsys notification` | ✅ `isForeground=true foregroundId=1001 channel=joybridge_background`，通知含真实映射状态/手柄/配置/心跳/CPU 唤醒，动作「打开应用」「停止映射」 |
| WakeLock | `dumpsys power` | ✅ 映射激活时仅 `PARTIAL_WAKE_LOCK 'JoyBridge:MappingCpu'`；停止映射后消失 |
| Activity 销毁 | 返回键结束 Activity 后观察 12 秒 | ✅ 桌面为前台，Service 仍前台，心跳计数持续增加，映射保持 ACTIVE |
| 切换其他应用 | 打开系统设置并停留 15 秒 | ✅ 映射/独占保持 ACTIVE，心跳持续，租约健康 |
| 应用进程被回收 | `kill -9` 应用进程（非 force-stop） | ✅ 新进程 PID 重建 Service 与通知；同一 Daemon PID/sessionId；心跳从 12 恢复至 14；`mapping_session.json` 中 `serviceRestartCount=1`；虚拟键鼠仍各 1 个无重复 |
| Daemon 崩溃恢复 | `kill -9 joybridge-daemon` | ✅ 自动重启新 Daemon、新建会话、重新独占 ACTIVE、心跳恢复、会话文件更新、虚拟键鼠无重复 |
| 会话归属校验 | `joybridge-ctl heartbeat wrong-session 999` / 旧序号 | ✅ 分别返回 `MAPPING_SESSION_EXPIRED` 与 `HEARTBEAT_OUT_OF_ORDER`，`heartbeatRejectedCount` 增加且租约未被刷新 |
| Doze | `dumpsys deviceidle enable; force-idle`（`mDeviceIdleMode=true`） | ✅ Service 前台、WakeLock 保持、20 秒内心跳 10→14、映射保持 ACTIVE；设置页显示 `Doze 是` |
| 后台长跑采样 | 映射运行中切到系统设置，每 30 秒采样，实际执行 27.5 分钟（用户要求停止以交接长跑测试） | ✅ 55/55 样本 ACTIVE / exclusive / FG / WakeLock HELD，心跳 17→347、0 拒绝、租约 40–45s、无重连/重启（详见 `docs/LONG_RUN_TEST_REPORT.md`） |
| 设置页与诊断页 | UI 自动化读取文本 | ✅ 设置页展示后台映射/屏幕关闭持续运行/自动恢复开关、WakeLock 状态、电源限制、电池优化入口、厂商引导；诊断页展示 Service/Heartbeat/WakeLock/Power/Daemon/Recovery 真实数据 |

### 6.2 未验证 / 环境限制（PENDING，长跑交由用户执行）

- **30 分钟完整后台长跑 / 真实熄屏 30 分钟**：按用户要求本轮在 27.5 分钟后台采样后停止长时间测试，完整 30 分钟与真实熄屏测试交由用户执行；此外 MuMu 12 模拟器在 `KEYCODE_POWER`、`KEYCODE_SLEEP` 与自动息屏超时后 `mWakefulness` 始终为 `Awake`（停止映射、释放 JoyBridge WakeLock 后仍无法休眠，属模拟器系统层限制），因此未执行真实熄屏长跑，标记未验证；已验证 WakeLock 为 `PARTIAL_WAKE_LOCK` 且不阻止正常熄屏设计。
- **Android 13+ Low Power Standby**：模拟器为 Android 12（API 32），不支持该 API；代码已按版本检测并展示限制，真机待验证。
- **1 小时 / 3 小时 / 6 小时连续映射**：未执行，标记未验证。
- **真实手机电源策略**：各厂商省电/自启动/后台冻结策略、电池优化白名单效果、蓝牙/USB 手柄在熄屏待机与断连重连下的表现，需真机验收。
- **应用强制停止（force-stop）**：按设计不绕过系统语义；未将其当作普通进程回收测试。
- **最近任务划掉**：MuMu 启动器/输入映射未能打开最近任务列表进行划卡操作；代码已设置 `stopWithTask=false` 且 `onTaskRemoved` 不调用 `stopSelf`，真机待验证。

### 6.3 真机验收补充步骤

```sh
# 映射中查看后台状态
adb shell dumpsys activity services com.joybridge | grep -E "isForeground|foregroundServiceType"
adb shell dumpsys power | grep -E "PARTIAL_WAKE_LOCK.*JoyBridge:MappingCpu|mWakefulness"
adb shell dumpsys deviceidle | grep -E "mState|mLightState"
# 真实熄屏：按电源键后确认 mWakefulness=Asleep 且心跳继续、映射保持 ACTIVE
# 长跑：至少 30 分钟熄屏 + 1/3/6 小时分阶段记录 docs/LONG_RUN_TEST_REPORT.md 所列指标
```

## 7. 平板真机实测记录（2026-12-20，Android 16 平板真机）

### 7.1 环境

- 设备：Android 16 平板真机（API 36，`arm64-v8a`）；
- Root：KernelSU（应用内 `su -c id` 返回 `uid=0`，adb shell 自身无 su），SELinux `Enforcing`；
- 安装包：正式签名 `app-release.apk` v0.2；当前未连接实体手柄（仅平板自带电容笔 `NVTCapacitivePenP81c`）。

### 7.2 真机验证通过项

| 验证项 | 结果 |
| --- | --- |
| 正式版安装/启动/权限申请 | ✅ `adb install -r app-release.apk` 成功；首次启动弹出附近设备权限并允许后进入首页 |
| Root 检测 | ✅ 显示 `可用 · KernelSU（uid=0）`；SELinux `Enforcing` 未关闭 |
| Daemon 部署与 IPC | ✅ 自动部署 arm64-v8a Daemon v0.2 到 `/data/local/tmp/joybridge/bin/`，`JoyBridge Daemon 0.2 初始化完成`，`客户端已连接 uid=10324` |
| 映射启动（真机） | ✅ 修复手写笔误判前曾用 `NVTCapacitivePenP81c` 启动映射：独占 ACTIVE 1/1、虚拟键鼠就绪、配置 12 条加载；启动后仪表盘/诊断页显示真实状态 |
| 前台服务类型 | ✅ `isForeground=true foregroundId=1001 types=0x00000010`（`connectedDevice`），Android 16 未出现 FGS 启动异常 |
| 常驻通知 | ✅ Channel `joybridge_background`，标题「JoyBridge 正在后台运行」，内容含手柄/配置/映射状态/心跳/CPU 唤醒，2 个动作；熄屏时切换为「JoyBridge 待机映射中」 |
| WakeLock | ✅ 仅 `PARTIAL_WAKE_LOCK 'JoyBridge:MappingCpu'`（uid=10324）；停止/force-stop 后释放 |
| 切换其他应用 | ✅ 打开系统设置停留 15 秒：Service 仍前台、WakeLock 保持、Daemon 映射未中断 |
| 设置页（Android 16 真机） | ✅ 显示 Low Power Standby 支持且「未开启」、省电模式未开启、电池优化「未加入白名单」及警告、识别厂商 `Xiaomi / Redmi` 与 4 步引导、WakeLock 已持有、服务运行时长/心跳 HEALTHY/租约 45000ms |
| 诊断页（Android 16 真机） | ✅ 显示 Daemon 会话、租约剩余、心跳接受 22 / 拒绝 0、自动恢复 0/0、退避序列、Native 日志等真实数据 |
| 真实熄屏（短时） | ✅ 按电源键后 `mWakefulness=Asleep`、Service 仍前台、WakeLock 已申请、通知为「JoyBridge 待机映射中」；约 28 秒后由用户手动指纹解锁，心跳自动恢复、映射未中断（租约 45s > 中断时长） |
| 心跳租约超时安全停止 | ✅ `am force-stop com.joybridge` 后 Daemon 在租约到期时记录 `应用心跳租约超时（45000ms），进入安全停止状态` 并安全停止映射、释放手写笔独占 |
| 残留旧 Daemon 自动清理 | ✅ 旧实例（不同 allow-uid 的 14:25 残留进程）占用抽象 Socket 时，新版本自动校验版本/哈希、清理旧实例并部署 v0.2 成功 |

### 7.3 真机发现并已修复的问题

1. **残留旧 Daemon 导致无法连接/启动失败**：`DaemonInstaller` 仅凭自检复用旧二进制，`DaemonController.ensureRunning` 未清理 PID 文件被覆盖或 allow-uid 不匹配的旧实例，Native 在 IPC bind 前写 PID 文件。已修复：SHA-256 校验内置二进制并强制更新、校验 Daemon 版本、启动前清理残留实例（PID 文件 + `pidof` 兜底）、Native IPC 监听成功后再写 PID。
2. **电容手写笔被误判为手柄**：`NVTCapacitivePenP81c` 带 `BTN_TOOL_PEN/BTN_STYLUS` 与 `ABS_X/Y` 但无手柄按钮，被 `DeviceClassifier::isGamepadInputNode` 兜底逻辑误判，导致开始映射时抢占手写笔。已修复并新增 Native 测试（排除手写笔与单点触摸设备）。
3. **熄屏通知每 5 秒刷新**：`SCREEN_OFF_ACTIVE` 通知原包含实时租约毫秒数，随心跳变化频繁更新。已改为仅显示心跳状态，减少熄屏通知刷新。

### 7.4 真机未验证 / 注意事项（PENDING）

- **真机 + 实体手柄完整按键映射**：当前平板未连接蓝牙/USB 手柄，修复手写笔误判后的最终 APK 尚未在真机执行实体手柄映射、长按/短按、Android 原生按键转发全流程；需连接手柄后复测。
- **HyperOS PowerKeeper 限制**：未加入电池优化白名单时，系统会在熄屏后限制后台应用 Partial WakeLock（日志 `PowerManagerServiceImpl: Partial wakeLock ... disabled: true, reason: PowerKeeper`）；实测约 28 秒休眠期间心跳暂停（租约 45000→15699ms），恢复交互后自动恢复。**熄屏持续映射需按设置页引导将 JoyBridge 加入电池优化白名单/省电策略「无限制」**；加入白名单后的熄屏长跑尚未实测（测试中途由用户结束）。
- **真机 30 分钟/1h/3h/6h 长跑、应用进程被系统回收后的恢复、最近任务划掉、Daemon 崩溃自动恢复**：真机 adb shell 无 root 权限无法执行 `kill -9` 等注入操作，仍以模拟器验证结果为准，真机待用户在 Root 管理器授权或手动操作验证。
- **Android 16 Low Power Standby 开启场景**：真机当前 Low Power Standby 未开启；开启且未豁免时可能忽略 WakeLock，需按设置页提示处理。

## 8. 真机滚轮与安卓系统键排查修复记录（2026-12-20，Android 16 平板真机）

### 8.1 现象与根因

1. **右摇杆→滚轮无效（已修复）**：
   - 根因：`VirtualMouse` 在编译环境支持时注册了 `REL_WHEEL_HI_RES`/`REL_HWHEEL_HI_RES` 能力，而实际发送的是经典 `REL_WHEEL`（1 格 = 1）。Android 16 的 InputReader 在设备声明 HI_RES 能力时只处理 `REL_WHEEL_HI_RES` 而忽略经典 `REL_WHEEL`，导致滚轮事件全部被丢弃。
   - 真机探针验证（`joybridge-wheel-probe`）：同一滚轮事件在「声明 HI_RES 只发 REL_WHEEL」下不滚动；「不声明 HI_RES 只发 REL_WHEEL」与「发 REL_WHEEL_HI_RES」均可滚动；修复前 Daemon 虚拟鼠标 `getevent -lp` 显示 `REL_WHEEL_HI_RES REL_HWHEEL_HI_RES`。
   - 修复：`VirtualMouse::create()` 仅声明 `REL_X/REL_Y/REL_WHEEL/REL_HWHEEL`，不再声明 HI_RES；新增 Native 断言（`test_device_uinput_integration` 检查存在 `REL_HWHEEL` 且不存在 `REL_WHEEL_HI_RES`）。
2. **安卓系统键映射排查**：
   - 全链路确认：Daemon 的 `ANDROID_*` 动作经 `StateManager → UinputOutput → VirtualKeyboard` 输出对应 Linux 键码，Generic.kl 映射正确（158 BACK、139 MENU、172 HOME、115/114 VOLUME_UP/DOWN、116 POWER、217 SEARCH、580 APP_SWITCH、582 VOICE_ASSIST、113 MUTE、163/164/165 媒体键）。真机 logcat `MIUIInput` 验证 Android 收到的 keyCode 依次为 4/82/3/24/25/26/84/187/231/164/87/85/88。
   - 真机实测：RB→`ANDROID_BACK` 成功从「应用管理」返回 JoyBridge；LB→`ANDROID_VOLUME_UP` 长按（内核重复 250/33ms）音量 70→150；`KEY_HOMEPAGE` 短按（40–60ms）回桌面，按住约 300ms 会触发 HyperOS 原生「长按主页键唤起小爱视觉」，属系统行为；`KEY_BACK` 透传正常返回。
   - HyperOS 音量键特性：单次短按仅弹出音量面板不改变音量（`input keyevent 24` 对照同样如此），第二次按键或按住长按才会调音；因此映射音量键建议使用「按住」模式（已在 `KeyCatalog` 描述中补充说明）。
3. **虚拟键盘 event 节点绑定静默失败（已修复）**：
   - 现象：真机新 Daemon 日志缺少「已绑定虚拟键盘事件节点」记录，捕获虚拟键盘事件流无 `EV_REP` 与 `KEY_VOLUMEUP REPEAT`，长按重复仅依赖 Android 软件重复。
   - 根因：`findEventNodeFd` 通过读取 `/sys/class/input/event*/device/name` 查找节点；在真机 Root/SELinux 受限环境下 `opendir`/`open` 失败时会立即返回 -1 且不输出任何日志（`open` 失败也不重试），导致 `EVIOCSREP` 从未执行。
   - 修复：改为直接扫描 `/dev/input/event*` 并用 `EVIOCGNAME` 匹配设备名（不依赖 sysfs），`O_RDWR` 失败时回退 `O_RDONLY`，节点未就绪/暂时无法打开时重试（最多 200×10ms），失败时记录 errno 与打开失败次数。
   - 真机验证：新 Daemon 日志 `已绑定虚拟键盘事件节点（用于长按重复控制）: /dev/input/event18 (rw)`；`getevent` 捕获到 `EV_REP REP_DELAY 0xfa/REP_PERIOD 0x21`、`KEY_VOLUMEUP DOWN/REPEAT(36ms)/UP`；`KEY_BACK` 按住 1.6 秒无内核重复（保持单次按下由 Android 原生识别长按）。

### 8.2 真机验证结果（修复后）

| 验证项 | 方法 | 结果 |
| --- | --- | --- |
| 虚拟鼠标能力 | `getevent -lp` 查看 `JoyBridge Virtual Mouse` | ✅ 仅 `REL_X REL_Y REL_HWHEEL REL_WHEEL`，无 HI_RES |
| 右摇杆滚轮（完整映射链路） | `desktop_control` 右摇杆 ABS_RY ±32767，在「应用管理」列表采样文本与坐标 | ✅ 向下滚动多屏（AI扫描→录音机…通达信），向上回滚到列表顶部附近 |
| RB→`ANDROID_BACK` | 手柄 BTN_TR 按下 300ms，观察焦点窗口 | ✅ `Settings$ManageApplicationsActivity` → `com.joybridge/.MainActivity` |
| LB→`ANDROID_VOLUME_UP` | 手柄 BTN_TL 按住 2.5 秒 | ✅ 音量 70→150（事件流 `KEY_VOLUMEUP REPEAT` 每 36ms） |
| 系统键来源透传（HOME/BACK） | 测试手柄 KEY_HOMEPAGE（60ms）/ KEY_BACK 按下 | ✅ HOME 回 `com.miui.home` 桌面；BACK 从 WifiSettings 返回桌面 |
| 其它 Android 系统键键码 | `joybridge-key-probe` + logcat `MIUIInput` | ✅ MENU/SEARCH/APP_SWITCH/VOICE_ASSIST/MUTE/VOLUME_UP/VOLUME_DOWN/MEDIA_NEXT/PLAY_PAUSE/MEDIA_PREVIOUS 均映射为正确 `KEYCODE_*` |
| 长按重复策略 | `getevent` 捕获虚拟键盘事件流 | ✅ 音量键内核重复 250/33ms；BACK/HOME 等非重复键保持单次按下 |

### 8.3 回归与产物

- Native：15 个测试程序 / 86 用例 / 1061 项检查全部通过（MuMu Android 12 x86_64 root）。
- Kotlin：14 个测试类 / 89 个测试全部通过。
- 最终产物：Debug `app-debug.apk` 20,779,291 字节；正式签名 Release `app-release.apk` 12,917,722 字节（v0.2 / versionCode 2，V2 签名 `CN=CuNeCl`，SHA-256 `EC24763073FE3BD7DD5B7651CA4B2E404279BBD5438A7D97254829A73992D039`），已安装到平板。
