cmake_minimum_required(VERSION 3.22.1)
project(joybridge-daemon LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(JB_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

set(JB_CORE_SOURCES
    ${JB_ROOT}/common/Error.cpp
    ${JB_ROOT}/common/Logger.cpp
    ${JB_ROOT}/common/InputCodes.cpp
    ${JB_ROOT}/device/DeviceInfo.cpp
    ${JB_ROOT}/device/DeviceClassifier.cpp
    ${JB_ROOT}/device/EvdevDevice.cpp
    ${JB_ROOT}/device/ControllerGroupScanner.cpp
    ${JB_ROOT}/device/ControllerGroupGrabManager.cpp
    ${JB_ROOT}/device/DeviceManager.cpp
    ${JB_ROOT}/input/InputNormalizer.cpp
    ${JB_ROOT}/input/DeadzoneProcessor.cpp
    ${JB_ROOT}/input/InputState.cpp
    ${JB_ROOT}/input/InputTranslator.cpp
    ${JB_ROOT}/output/UinputDevice.cpp
    ${JB_ROOT}/output/VirtualKeyboard.cpp
    ${JB_ROOT}/output/VirtualMouse.cpp
    ${JB_ROOT}/output/UinputManager.cpp
    ${JB_ROOT}/engine/MappingConfig.cpp
    ${JB_ROOT}/engine/StateManager.cpp
    ${JB_ROOT}/engine/StickToKeyboardController.cpp
    ${JB_ROOT}/engine/MouseVelocityController.cpp
    ${JB_ROOT}/engine/MappingEngine.cpp
    ${JB_ROOT}/ipc/Protocol.cpp
    ${JB_ROOT}/ipc/SocketServer.cpp
    ${JB_ROOT}/ipc/SocketClient.cpp
    ${JB_ROOT}/daemon/Diagnostics.cpp
    ${JB_ROOT}/daemon/HeartbeatLease.cpp
    ${JB_ROOT}/daemon/DaemonApp.cpp
)

# 独立 Native Daemon 可执行文件。
# 使用 lib 前缀 + .so 后缀是为了让 AGP 将其作为原生库打包进 APK 的 lib/<abi>/，
# 安装后解压到 nativeLibraryDir，Root 可将其复制到可执行目录运行。
add_executable(joybridge-daemon
    ${JB_CORE_SOURCES}
    ${JB_ROOT}/daemon/main.cpp
)

target_include_directories(joybridge-daemon PRIVATE
    ${JB_ROOT}
    ${JB_ROOT}/third_party
)

target_compile_options(joybridge-daemon PRIVATE
    -Wall -Wextra -Wno-unused-parameter
)

set_target_properties(joybridge-daemon PROPERTIES
    OUTPUT_NAME "libjoybridge-daemon.so"
)
