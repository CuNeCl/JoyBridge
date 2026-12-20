# 第三方组件与许可声明

JoyBridge 自身原创代码按 **GNU General Public License v3.0（GPL-3.0）** 发布，详见 [LICENSE](LICENSE)。本文件汇总项目使用的第三方组件及其许可；第三方组件仍归其各自版权持有人所有，并继续适用各自许可证。单独的第三方许可证全文位于 [licenses](licenses) 目录。

## 1. 随源码直接分发的组件

### 1.1 nlohmann/json 3.11.3 — MIT License

- **位置**：[app/src/main/cpp/third_party/nlohmann/json.hpp](app/src/main/cpp/third_party/nlohmann/json.hpp)
- **用途**：Native Daemon 的 JSON 解析、序列化和 IPC 编解码。
- **版权声明**：`Copyright (c) 2013-2022 Niels Lohmann`（上游 `LICENSE.MIT`）；头文件内 SPDX 标注为 `2013-2023 Niels Lohmann`。
- **许可证全文**：[licenses/MIT-nlohmann-json.txt](licenses/MIT-nlohmann-json.txt)
- 该单头文件保留了 nlohmann/json 及其内嵌组件的原始版权/SPDX 声明，包括 Hedley（Evan Nemerson，MIT）、dtoa（Florian Loitsch，MIT）、UTF-8 解码器（Bjoern Hoehrmann，MIT）以及源自 Google Abseil 的代码（Apache-2.0）。请勿删除头文件中的版权与许可声明；Apache-2.0 全文见 [licenses/Apache-2.0.txt](licenses/Apache-2.0.txt)。

### 1.2 Gradle Wrapper 8.14.2 — Apache License 2.0

- **位置**：`gradlew`、`gradlew.bat`、`gradle/wrapper/gradle-wrapper.jar`、`gradle/wrapper/gradle-wrapper.properties`
- **用途**：以固定版本下载并启动 Gradle 构建工具。
- Gradle 及 Gradle Wrapper 的版权归 Gradle, Inc. 及其贡献者所有，按 Apache License 2.0 授权。分发的 Wrapper JAR 未做修改。许可证全文见 [licenses/Apache-2.0.txt](licenses/Apache-2.0.txt)。

### 1.3 Android NDK C++ 运行时（libc++）— Apache-2.0 WITH LLVM-exception

- **位置**：构建时由 Android NDK 静态链接进 `libjoybridge-daemon.so` 可执行文件。
- **用途**：为 Native Daemon 提供 C++17 标准库运行时。
- Android NDK 的 libc++ 采用 Apache License 2.0 with LLVM Exceptions；该例外与 GPLv3 兼容。Apache-2.0 全文见 [licenses/Apache-2.0.txt](licenses/Apache-2.0.txt)。

## 2. Android 应用运行时第三方库（随 APK 分发）

以下直接依赖及其声明的传递依赖通过 Maven/Gradle 引入，不复制源码进本仓库；它们均采用 **Apache License 2.0**：

| 组件 | 版本 / 管理 | 用途 |
| --- | --- | --- |
| AndroidX Core KTX | 1.15.0 | Android 基础能力与 KTX 扩展 |
| AndroidX Activity Compose | 1.9.3 | ComponentActivity 与 Compose 集成 |
| AndroidX Lifecycle | 2.8.7 | 生命周期、ViewModel、Compose 生命周期与服务集成 |
| AndroidX Navigation Compose | 2.8.5 | 页面导航 |
| AndroidX Room | 2.6.1 | 配置数据库（运行时、KTX；Room Compiler 仅构建期使用） |
| AndroidX DataStore Preferences | 1.1.1 | 持久化设置 |
| Jetpack Compose BOM / Compose Runtime、UI、Foundation | BOM 2024.12.01；解析后的 Compose 运行时/UI 为 1.7.6 | 声明式界面与绘制 |
| AndroidX Compose Material 3 | 1.3.1 | Material 3 界面组件 |
| AndroidX Compose Material Icons Extended | 1.7.6 | 界面图标 |
| Kotlin 标准库与注解 | Kotlin 2.1.0；JetBrains Annotations 23.0.0 | Kotlin 运行时支持 |
| kotlinx.coroutines Android/Core | 1.9.0 | 协程与异步调度 |
| kotlinx.serialization JSON/Core | 1.7.3 | 设置模型、IPC 消息与配置序列化 |
| AndroidX 传递依赖（Annotation、Collection、Arch、SavedState、Startup、ProfileInstaller、Tracing、SQLite、Graphics 等） | 随上述 BOM/版本对齐 | Android 运行时支撑 |
| Okio | 3.4.0 | DataStore 底层 I/O 依赖 |
| Guava ListenableFuture | 1.0 | AndroidX 并发接口依赖 |

以上版本的完整解析结果可运行 `gradlew.bat :app:dependencies --configuration releaseRuntimeClasspath` 查看。升级依赖时应重新核对各组件的 `POM`/`LICENSE` 声明并更新本文件。Apache-2.0 全文见 [licenses/Apache-2.0.txt](licenses/Apache-2.0.txt)。

## 3. 仅构建期使用的工具（不随应用运行时一起分发）

| 工具 | 版本 | 许可 |
| --- | --- | --- |
| Android Gradle Plugin | 8.7.3 | Apache-2.0 |
| Kotlin Gradle Plugin | 2.1.0 | Apache-2.0 |
| Kotlin Symbol Processing（KSP） | 2.1.0-1.0.29 | Apache-2.0 |
| Gradle | 8.14.2（由 Wrapper 下载） | Apache-2.0 |
| Android NDK | 27.0.12077973 | Apache-2.0 WITH LLVM-exception 等 NDK 自带许可 |
| CMake | 3.22.1（由 Android SDK 提供） | BSD-3-Clause |

构建工具只用于生成产物，不改变 JoyBridge 自身源码的 GPL-3.0 许可。

## 4. 仅测试期使用的依赖（不打包进 APK）

| 组件 | 版本 | 许可 | 说明 |
| --- | --- | --- | --- |
| JUnit | 4.13.2 | Eclipse Public License 1.0（EPL-1.0） | JVM 单元测试运行器 |
| Hamcrest Core | 1.3 | BSD-3-Clause | JUnit 断言匹配（传递依赖） |
| kotlinx-coroutines-test | 1.9.0 | Apache-2.0 | 协程测试 |
| AndroidX Test Ext JUnit | 1.2.1 | Apache-2.0 | Android instrumentation 测试入口（当前未纳入默认构建） |
| AndroidX Test Espresso Core | 3.6.1 | Apache-2.0 | UI instrumentation 测试（当前未纳入默认构建） |

上述测试组件只作为独立开发依赖使用，不并入 JoyBridge 的 APK，也不改变 JoyBridge 原创代码的 GPL-3.0 许可。EPL-1.0 全文由 JUnit 上游提供：<https://www.eclipse.org/legal/epl-v10.html>。

## 5. AndroidVirtualGamepad（仅参考资料，不是本项目依赖）

开发规划笔记中曾研究 [anr2me/AndroidVirtualGamepad](https://github.com/anr2me/AndroidVirtualGamepad)（MIT License，`Copyright (c) 2026 Android Virtual Gamepad contributors`）。经核对：

- 本项目没有通过 Gradle、CMake、子模块、源码引用或复制代码的方式引入该项目；
- 该笔记本身已从公开仓库排除，公开代码与文档中不包含该项目代码；
- 因此当前发布不触发其 MIT 版权声明随附义务。MIT 与 GPLv3 兼容；如果未来复用了它的代码或实质部分，应在相应文件中保留其版权和 MIT 许可声明，并在本文件补充说明。

## 6. 许可全文索引

- GPL-3.0：[LICENSE](LICENSE)
- Apache-2.0：[licenses/Apache-2.0.txt](licenses/Apache-2.0.txt)
- MIT（nlohmann/json）：[licenses/MIT-nlohmann-json.txt](licenses/MIT-nlohmann-json.txt)
- JUnit EPL-1.0：<https://www.eclipse.org/legal/epl-v10.html>

合规分析、GPL 义务与发布检查项见 [docs/OPEN_SOURCE_COMPLIANCE.md](docs/OPEN_SOURCE_COMPLIANCE.md)。
