# 开源许可与合规说明

> 核查对象：JoyBridge v0.2（作者 CuNeCl），核查日期：2026-12-20。本文是工程侧的许可梳理与发布检查清单，不构成正式法律意见。

## 1. 结论摘要

- **项目许可**：JoyBridge 原创代码采用 **GNU General Public License v3.0** 发布（GPLv3，SPDX：`GPL-3.0-only`），全文见仓库根目录 [LICENSE](../LICENSE)。
- **运行时分发合规**：进入 APK/Daemon 的第三方组件仅涉及 Apache-2.0、MIT、Apache-2.0 WITH LLVM-exception 等与 GPLv3 兼容的许可；未发现 GPLv3 不兼容的运行时依赖。
- **仅测试期依赖**：JUnit 4 的 EPL-1.0、Hamcrest 的 BSD-3-Clause 等只用于测试，不链接、不打包进 APK，不构成对 GPLv3 发布的影响。
- **AndroidVirtualGamepad**：只是被本地规划笔记提及的外部参考项目（MIT，作者 anr2me），不是依赖，也未发现其代码被复制进 JoyBridge；该笔记不进入公开仓库。
- **公开仓库的隐私清理**：签名密钥/密码、本机 SDK/JDK 路径、构建缓存、代理日志、截图和规划笔记均不纳入提交；相关凭据已改为从被忽略的本地文件或环境变量读取。
- **发布 APK 前的待办**：若后续对外分发已编译 APK，还需按 GPLv3 和 Apache-2.0 的要求在二进制分发物中附带许可/版权声明、源码获取方式，并在应用界面提供合适的法律声明入口。当前发布物是**源码仓库**，不包含 APK。

## 2. GPLv3 兼容性核查

| 来源 | 组件 | 许可 | 与 GPLv3 的兼容性 / 处理 |
| --- | --- | --- | --- |
| Native 源码内置 | nlohmann/json 3.11.3 单头文件 | MIT（内嵌部分含 Apache-2.0/MIT 声明） | 兼容；头文件声明保留，仓库附 MIT 与 Apache-2.0 全文 |
| Android NDK | libc++ 静态运行时 | Apache-2.0 WITH LLVM-exception | 兼容；附 Apache-2.0 全文并注明 LLVM 例外 |
| Android 运行时 | AndroidX Core/Activity/Lifecycle/Navigation/Room/DataStore/Compose/Material3、Kotlin 标准库、kotlinx Coroutines/Serialization、Okio、Guava ListenableFuture 等 | Apache-2.0 | 与 GPLv3 兼容（Apache-2.0 与 GPLv3 兼容）；保留版权、专利/免责声明，附 Apache-2.0 全文 |
| Gradle Wrapper | `gradle-wrapper.jar`、启动脚本 | Apache-2.0 | 兼容；原样分发，附 Apache-2.0 全文 |
| 构建工具 | Android Gradle Plugin 8.7.3、Kotlin Gradle Plugin 2.1.0、KSP 2.1.0-1.0.29、Gradle 8.14.2、Android NDK 27、CMake 3.22.1 | Apache-2.0 / Apache-2.0 WITH LLVM-exception / BSD-3-Clause | 不并入 JoyBridge 运行时，仅用于构建；不改变项目 GPL-3.0 许可 |
| 测试依赖 | JUnit 4.13.2、Hamcrest Core 1.3 | EPL-1.0 / BSD-3-Clause | 仅测试期，不打包、不链接进 APK；不适用于 GPLv3 源码许可冲突判断 |
| 测试依赖 | kotlinx-coroutines-test 1.9.0、AndroidX Test Ext JUnit 1.2.1、Espresso 3.6.1 | Apache-2.0 | 兼容；仅测试期 |

说明：Apache-2.0 组件本身仍受 Apache-2.0 约束，GPLv3 不要求将其重新许可为 GPL；JoyBridge 原创代码整体按 GPL-3.0 发布，分发时须同时遵守第三方许可的声明保留义务。本仓库中的 GPL-3.0 声明不覆盖 `json.hpp` 等明确带有自身许可声明的第三方文件。

完整组件清单、版本与许可证全文索引见 [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)。

## 3. AndroidVirtualGamepad 来源专项核对

1. 项目仅在本地规划文件 `Android JoyXoff.txt` 第十二节中把它列为“值得参考的现有开源项目”；该文件不是源码、不参与构建，已从公开仓库排除。
2. 在加入本合规说明之前，对源码、Gradle 版本目录、CMake、测试与既有文档检索 `AndroidVirtualGamepad`、`anr2me`、`agp_native` 等标识，没有发现引用、复制代码或目录/依赖声明；当前仓库中仅有 README 与本许可声明文档对该参考项目作合规说明。
3. 通过 GitHub API 核对上游元数据：仓库 `anr2me/AndroidVirtualGamepad`，默认分支 `main`，许可证 **MIT**，`Copyright (c) 2026 Android Virtual Gamepad contributors`。
4. 结论：现有公开内容没有复制其代码；MIT 与 GPLv3 单向兼容（MIT 代码可并入 GPLv3 项目）。如果之后真的复制/改编了其代码，须在对应文件中保留 MIT 版权与许可文本，并在 `THIRD_PARTY_NOTICES.md` 中登记；仅学习其公开架构思路不等同于复制代码。

## 4. 分发时的 GPLv3 / 第三方许可义务

### 4.1 发布源码仓库（当前发布方式）

- 仓库根目录提供完整 GPLv3 文本，README 明确项目采用 GPL-3.0，并附第三方许可声明。
- 分发修改版时，应按 GPLv3 对修改文件作显著标记并保留原有许可/版权声明；不得对 GPLv3 赋予的权利追加限制。
- `app/src/main/cpp/third_party/nlohmann/json.hpp` 自带 SPDX 与内嵌第三方声明，不应删除；Gradle Wrapper 等第三方文件保持原样。
- 仓库中未纳入 APK 产物、签名密钥、密码、本机路径、代理日志、私人笔记或截图。

### 4.2 未来发布 APK / 可执行二进制时（尚未在本次执行）

- **提供对应源码**：GPLv3 要求向接收二进制的人提供完整 Corresponding Source（含构建所需脚本、配置和第三方构建材料）；本 Git 仓库的公开地址可作为源码提供方式，但发行说明中应明确标注对应版本/标签和获取方式。
- **随附许可与声明**：在 APK 的“关于/开源许可”页面或随包文档中提供 GPLv3 文本、版权声明、无担保声明、第三方组件清单及对应许可证；仅在仓库网页中存在许可证不等于接收 APK 的用户已获得通知。当前 `packaging.resources.excludes` 会剔除 APK 中部分 `META-INF/LICENSE*`/`NOTICE*`，所以发布 APK 前应添加应用内许可页面或把声明打包进 assets，不能只依赖 AAR 自带文本。
- **应用内法律声明**：JoyBridge 具有交互界面；分发修改版二进制时应保留并展示适宜的法律声明、无担保提示和源码获取方式（可在设置页增加“关于/开源许可”入口）。
- **不得附加额外限制**：不能再以 EULA/分发条款限制用户依 GPLv3 复制、修改、再分发对应源码的权利。
- **商标与名称**：许可证只授予版权/专利等许可，不自动授予 JoyBridge 名称或作者标识的商标权；可在分发说明中如实说明来源，避免暗示获得作者背书。

## 5. 本次隐私与无用文件处理

### 5.1 不进入公开仓库（仍可能保留在作者本机，已被 `.gitignore` 排除）

| 路径/类别 | 原因 |
| --- | --- |
| `joybridge-release.jks`、`keystore.properties`、`*.jks`、`*.keystore`、`*.p12`、`*.pfx` | 发布签名私钥与口令；只保留在作者本机，公开仓库不包含 |
| `local.properties` | 本机 Android SDK 路径，可能含系统用户名 |
| `gradle.properties` 中的 `org.gradle.java.home` | 已移除；属于本机 JDK 路径，不作为项目内容公开 |
| `build/`、`app/build/`、`app/.cxx/`、`build-native/`、`.gradle/`、`.kotlin/`、`*.apk`、`*.aab` 等 | 可再生的编译输出、缓存、二进制和长跑日志 |
| `.dsh/`、`.kagent/`、`.screenshots/` | 本地代理工具状态/技能、事件日志、截图缓存，不属于项目交付物 |
| `Android JoyXoff.txt` | 本地 AI 规划笔记（约 36 KB），不是构建/运行所需文件，含外部引用来源信息；不公开 |

### 5.2 已修改并纳入公开仓库的文件

- `app/build.gradle.kts`：删除明文 `storePassword`/`keyPassword` 与固定密钥库路径，改为从环境变量或本地 `keystore.properties` 读取；未配置时不签名的 Release 仍可构建。
- `gradle.properties`：移除 `org.gradle.java.home` 本机路径，保留通用构建参数。
- `README.md`、`docs/*.md`：移除本机 JDK 路径、精确真机型号/分辨率和构建指纹等环境标识，保留通用验证结论；将签名说明改为外部注入方式。
- `.gitignore`：补充密钥/凭据、本机配置、IDE/代理缓存、构建产物、截图、规划笔记等忽略规则。
- 全量扫描暂存内容确认未包含真实密钥、密码、令牌、项目作者的私人邮箱或本机路径、精确设备序列标识；第三方许可证/头文件中由原作者公开的版权联系方式除外。测试中出现的 `aa:bb:cc:dd:ee:01` 等为合成 MAC 数据。

## 6. 本次验证记录

- `:app:testDebugUnitTest`：14 个测试类、89 个测试通过（详见提交前本地构建记录）。
- `:app:assembleDebug`、`:app:assembleRelease`：构建成功；使用本地私有签名材料时 Release 仍可正常签名，未配置签名时输出未签名 Release。
- 公开提交不包含本地签名文件；推送后再次以 GitHub API 核对默认分支、LICENSE 与文件树。

## 7. 维护建议

- 升级 AndroidX、Compose、Kotlin、nlohmann/json 等依赖时，复核上游许可证并更新 `THIRD_PARTY_NOTICES.md`/`licenses/`。
- 引入新依赖或复制外部代码前，记录来源、版本、作者、许可证及是否修改。
- 若项目未来更换许可证或双许可，需经全体版权持有人同意；本次未改变任何第三方许可。
