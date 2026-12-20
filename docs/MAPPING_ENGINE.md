# 映射引擎

所有映射由配置文件驱动，Native 代码不硬编码任何按键规则。

## 1. 配置模型

见 `engine/MappingConfig.h` 与 [CONFIG_SCHEMA.md](CONFIG_SCHEMA.md)。核心结构：

- `Profile`：schemaVersion、profileId、name、description、enabled、deviceMatcher、settings、mappings
- `ProfileSettings`：deadzone、squareDeadzone、sensitivity、acceleration、curveGamma、outputRate、triggerThreshold、triggerReleaseThreshold、mouseSpeed、scrollSpeed、wasdEnterThreshold、wasdExitThreshold、triggerMode
- `MappingRule`：id、source{type,code}、require[]、mode、action{type, code/codes, sensitivity, amount, invertX/Y, threshold, releaseThreshold}、repeatIntervalMs、longPressMs、tapDurationMs

`ConfigLoader::parseJson` 严格解析（类型/范围/未知键码/非法来源/非法动作/重复 id/重复冲突/组合条件与来源相同/迟滞阈值关系），失败返回中文错误列表且不修改引擎现有配置。`validate` 在加载前完整执行，加载过程先编译全部规则再一次性替换运行时状态。

## 2. 来源与动作

| 来源 type | code | 说明 |
| --- | --- | --- |
| button | A/B/X/Y/LB/RB/LT/RT/SELECT/START/MODE/L3/R3/DPAD_*/C/Z | 离散按钮；LT/RT 也接受数字扳机按键（BTN_TL2/BTN_TR2） |
| stick | LEFT_STICK / RIGHT_STICK | 双轴模拟 |
| hat | DPAD / HAT0（聚合四方向），或 DPAD_*（同按钮） | 十字键 |
| trigger | LT / RT / LEFT_TRIGGER / RIGHT_TRIGGER | 模拟扳机（0..1） |
| axis | LEFT_STICK_X/Y、RIGHT_STICK_X/Y 等 | 单轴 |

| 动作 type | 参数 | 模式限制 |
| --- | --- | --- |
| key | code=键名（如 SPACE） | hold/toggle/tap/double_tap/long_press/repeat/threshold |
| key_combination | codes=[键名...] 最多 8 个，按顺序按下、逆序释放 | 同上 |
| mouse_button | code=LEFT/RIGHT/MIDDLE/BACK/FORWARD | 同上 |
| mouse_move | sensitivity（×0.05–10）、invertX/Y | 必须 analog，来源 stick/axis |
| mouse_scroll | amount（×0.1–100） | analog，来源 stick/trigger/axis |
| wasd | invertX/Y | analog，来源 stick（或 hat） |
| arrow_keys | invertX/Y | 来源 stick(analog) 或 hat(hold) |

`require` 为组合修饰按钮列表（仅 button 来源），如 `LB + A → Ctrl+C`。

## 3. 模式语义

- **hold**：条件满足时激活，条件失效时释放（电平驱动）。
- **toggle**：条件由不满足变为满足的边沿切换激活/释放状态。
- **tap**：上升沿激活，经过 `tapDurationMs`（默认 40ms）后由 tick 释放。
- **double_tap**：300ms 窗口内两次上升沿触发一次脉冲。
- **long_press**：按住持续 `longPressMs`（默认 500ms）后激活一次，松开释放。
- **repeat**：按住期间每 `repeatIntervalMs`（默认 50ms）先释放再按下，实现连发。
- **threshold**：扳机来源按迟滞阈值触发（同 hold 输出）。
- **analog**：不通过离散激活，由 `tick()` 周期计算（鼠标移动/滚轮/WASD/方向键）。

## 4. 组合键与冲突

- 对同一来源按钮，如果存在 `require` 非空且当前所有修饰键按下的组合规则，则普通规则（require 为空）被抑制，不重复触发。
- 组合条件采用电平判断（`来源按下 && 所有 require 按下`），因此按下顺序无关（先 LB 后 A 或先 A 后 LB 都能正确触发/释放）。
- 组合键输出按 `codes` 顺序依次 `acquireKey`（修饰键在前），释放时逆序 `releaseKey`。
- 校验阶段：相同 `来源类型|来源编码|模式|排序后的 require|动作签名` 视为重复冲突；同一按键映射到不同动作（例如同时输出键盘键与鼠标键）是允许的。

## 5. 摇杆算法

### 5.1 死区与响应曲线（`DeadzoneProcessor`）

默认径向死区：
```text
r = sqrt(x² + y²)
r <= deadzone  → 输出 (0,0)
否则 adjusted = clamp((r - deadzone) / (1 - deadzone), 0, 1)
output = (x/r, y/r) * adjusted^gamma
```
输入先钳制到 [-1,1]；r > 1（斜向满偏）时归一化到单位圆方向，不产生超速。方形死区为逐轴版本。

### 5.2 鼠标速度模型（`MouseVelocityController`）

```text
归一化输入 → 死区/曲线 → 幅度 m、方向 (dx,dy)
速度 = baseSpeed(mouseSpeed) × sensitivity(全局×规则) × m^acceleration
Δ = 速度 × dt（dt 钳制在 0~0.05s，防止过载时跳变与延迟累积）
```
所有鼠标移动规则的浮点位移在引擎内统一累加，小数部分保留，绝对值达到 1 像素才写 `REL_X/REL_Y`，低灵敏度下不丢微小位移。输出周期由 `timerfd` 驱动，默认 120Hz（`settings.outputRate`，范围 20–500Hz）。

### 5.3 摇杆 → WASD / 方向键（`StickToKeyboardController`）

每个方向独立评估，支持斜向同时按下（左上 = W+A）。使用进入阈值（`wasdEnterThreshold`，默认 0.5）与退出阈值（`wasdExitThreshold`，默认 0.35）形成迟滞，防止临界位置抖动。`tick()` 比较方向位掩码变化，只对变化方向 acquire/release 对应按键。

### 5.4 扳机阈值迟滞

按下阈值 `threshold`（默认 0.5），释放阈值 `releaseThreshold`（默认 0.35）。`value >= threshold` 触发，保持到 `value <= releaseThreshold` 释放；规则可覆盖阈值（action.threshold / action.releaseThreshold），且要求释放阈值严格小于按下阈值。

## 6. 输出状态管理（`StateManager`）

- 每个输出键码 / 鼠标按键维护 `owners` 集合（owner = 规则 id）。
- `acquire`：owner 已存在则幂等；首个 owner 加入时向 uinput 发送按下。
- `release`：移除 owner；集合为空时发送释放。
- 因此 A→Space、B→Space 同时存在时：A 按下 Space 按下；B 按下不重复；A 松开 Space 保持；B 松开 Space 才释放。
- `releaseAll()`：幂等；释放全部键与鼠标按键并调用底层 `releaseAll()`。

## 7. 重置与安全释放

`MappingEngine::reset()` 遍历规则释放离散输出与方向键、调用 `StateManager::releaseAll()` 与 `OutputSink::releaseAll()`、清空累积与输入快照。调用时机：停止映射、配置切换（`loadProfile` 内部先校验再 reset）、手柄断开、Daemon 关闭、紧急停止。

## 8. 映射启动与独占的强绑定（2026-12-20 更新）

普通映射（`START_MAPPING` 且 `observe` 不为 true）启动顺序：

1. 校验 Root/Daemon 运行状态（App 侧 `MappingService`）。
2. 选择目标 ControllerGroup（已选手柄或匹配 `deviceMatcher`）。
3. `ControllerGroupGrabManager::acquire(group, exclusive=true)`：打开全部手柄输入节点并对每个节点同一 FD 执行 `EVIOCGRAB`（全有或全无）。
4. 若任一节点失败：**不启动 MappingEngine**、回滚已抓取节点、关闭全部 FD、`mappingState="FAILED"`、返回明确错误码与 `failedNodes`（节点路径 + errno + 原因），UI 不显示运行中。
5. 全部成功后：节点 FD 注册 epoll → 绑定 InputTranslator 主节点 → `resync(initialSync=true)` 读取 `EVIOCGKEY/EVIOCGABS` 同步当前按键/轴快照（**不喂给引擎**，避免切换瞬间遗留按键误触发）→ 启动 timerfd → `mappingState="RUNNING"`、`mappingActive=true` → 推送 `MAPPING_STARTED`。

`mappingActive=true` 与 `inputIsolation.mode="EXCLUSIVE" && state="ACTIVE" && grabbedNodes==requiredNodes` 严格等价。映射规则、模式语义、组合键优先级（如 LB+A → Ctrl+C 抑制 A → 鼠标左键）与引擎单元测试保持不变。

观察模式（`observe=true`）仅供「手柄测试」页手动启动：不调用 EVIOCGRAB、不喂引擎、不产生任何虚拟输出；其 `inputIsolation.mode="OBSERVE"`，UI 明确提示不屏蔽原始输入。

热插拔期间：活动手柄节点集合变化 → 释放旧独占 → 对新节点集合重新全有或全无独占 → 成功则继续映射（重新同步状态），失败则 `stopMappingLocked(..., preserveFailureState=true)` 安全停止并保留 FAILED 诊断与错误事件。

## 9. Android 原生按键映射与短按/长按（2026-12-20 更新）

### 9.1 `android_key` 来源

```json
{ "id": "back_to_space", "source": { "type": "android_key", "code": "ANDROID_BACK" },
  "mode": "hold", "action": { "type": "key", "code": "SPACE" } }
```

- `source.code` 接受 `ANDROID_*` 与 `KEYCODE_*` 别名，解析时规范化为 `ANDROID_*`。
- 引擎中 `android_key` 与 `button` 同构（`SourceKind::Button`），可使用 hold/toggle/tap/short_press/long_press/double_tap/repeat 等全部离散模式；`analog` 不允许用于该来源。
- **原生透传**：若配置中没有任何规则以某个 Android 原生按键为来源，则该按键按下/释放时引擎直接通过 `StateManager` 向虚拟键盘输出同名 Linux 按键（owner=`passthrough:<ANDROID_*>`），保持 Android 原生行为；一旦配置了规则即由规则接管，不再透传（同一配置中不同按键可分别处于映射/透传状态）。`reset()` 会释放全部透传按键。

### 9.2 `short_press`（短按）模式

- 语义：按下时不触发；松开时触发一次短按脉冲（`tapDurationMs`，默认 40ms）。
- 与 `long_press` 搭配：若同一来源存在 `long_press` 规则且本次按住已达到其阈值并触发，则松开时抑制 `short_press`，只执行长按动作；未达到阈值即松开则只执行短按动作。规则顺序无关（先短按后长按或反之均可）。
- 仅有 `short_press` 规则时，任意时长的按压在松开时都会触发短按。
- `tap` 模式保持原有语义（按下立即触发脉冲）不变，兼容既有配置。

### 9.3 Android 原生按键作为动作

`action.type="key"` / `key_combination` 的键名使用 `ANDROID_*` 或 `KEYCODE_*`（如 `ANDROID_POWER`、`KEYCODE_VOLUME_UP`），解析为对应 Linux 键码（`KEY_POWER`、`KEY_VOLUMEUP` 等）。`hold` 模式按住期间持续保持 key down，Android 原生按持续时间识别短按/长按；`tap`/`short_press` 输出短按脉冲；`repeat` 可模拟连续按键。`toJson` 导出时 Android 原生键码优先输出 `ANDROID_*` 标准名。
