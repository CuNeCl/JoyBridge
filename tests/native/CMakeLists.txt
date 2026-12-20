cmake_minimum_required(VERSION 3.22.1)
project(joybridge-native-tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(JB_CPP_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../app/src/main/cpp)

set(JB_CORE_SOURCES
    ${JB_CPP_ROOT}/common/Error.cpp
    ${JB_CPP_ROOT}/common/Logger.cpp
    ${JB_CPP_ROOT}/common/InputCodes.cpp
    ${JB_CPP_ROOT}/device/DeviceInfo.cpp
    ${JB_CPP_ROOT}/device/DeviceClassifier.cpp
    ${JB_CPP_ROOT}/device/EvdevDevice.cpp
    ${JB_CPP_ROOT}/device/ControllerGroupScanner.cpp
    ${JB_CPP_ROOT}/device/ControllerGroupGrabManager.cpp
    ${JB_CPP_ROOT}/device/DeviceManager.cpp
    ${JB_CPP_ROOT}/input/InputNormalizer.cpp
    ${JB_CPP_ROOT}/input/DeadzoneProcessor.cpp
    ${JB_CPP_ROOT}/input/InputState.cpp
    ${JB_CPP_ROOT}/input/InputTranslator.cpp
    ${JB_CPP_ROOT}/output/UinputDevice.cpp
    ${JB_CPP_ROOT}/output/VirtualKeyboard.cpp
    ${JB_CPP_ROOT}/output/VirtualMouse.cpp
    ${JB_CPP_ROOT}/output/UinputManager.cpp
    ${JB_CPP_ROOT}/engine/MappingConfig.cpp
    ${JB_CPP_ROOT}/engine/StateManager.cpp
    ${JB_CPP_ROOT}/engine/StickToKeyboardController.cpp
    ${JB_CPP_ROOT}/engine/MouseVelocityController.cpp
    ${JB_CPP_ROOT}/engine/MappingEngine.cpp
    ${JB_CPP_ROOT}/ipc/Protocol.cpp
    ${JB_CPP_ROOT}/ipc/SocketServer.cpp
    ${JB_CPP_ROOT}/ipc/SocketClient.cpp
    ${JB_CPP_ROOT}/daemon/Diagnostics.cpp
    ${JB_CPP_ROOT}/daemon/HeartbeatLease.cpp
    ${JB_CPP_ROOT}/daemon/DaemonApp.cpp
)

add_library(jb_core STATIC ${JB_CORE_SOURCES})
target_include_directories(jb_core PUBLIC
    ${JB_CPP_ROOT}
    ${JB_CPP_ROOT}/third_party
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_compile_options(jb_core PRIVATE -Wall -Wextra -Wno-unused-parameter)

set(JB_TESTS
    test_axis_normalizer
    test_state_manager
    test_mapping_engine
    test_config
    test_input_translator
    test_protocol
    test_ipc_integration
    test_device_uinput_integration
    test_controller_group
    test_grab_manager
    test_exclusive_state
    test_grab_rollback
    test_exclusive_isolation
    test_android_keys
    test_heartbeat_lease
)

foreach(test_name IN LISTS JB_TESTS)
    add_executable(${test_name} ${test_name}.cpp)
    target_link_libraries(${test_name} PRIVATE jb_core)
    target_compile_options(${test_name} PRIVATE -Wall -Wextra -Wno-unused-parameter)
endforeach()

# 调试与集成测试用 IPC 客户端
add_executable(joybridge-ctl joybridge-ctl.cpp)
target_link_libraries(joybridge-ctl PRIVATE jb_core)
target_compile_options(joybridge-ctl PRIVATE -Wall -Wextra -Wno-unused-parameter)

# 集成测试辅助：带 Android 原生按键能力的虚拟测试手柄
add_executable(joybridge-pad joybridge-pad.cpp)
target_link_libraries(joybridge-pad PRIVATE jb_core)
target_compile_options(joybridge-pad PRIVATE -Wall -Wextra -Wno-unused-parameter)

# 真机滚轮探针：验证不同 REL_WHEEL 能力/事件组合在目标 Android 版本上的滚动效果
add_executable(joybridge-wheel-probe joybridge-wheel-probe.cpp)
target_link_libraries(joybridge-wheel-probe PRIVATE jb_core)
target_compile_options(joybridge-wheel-probe PRIVATE -Wall -Wextra -Wno-unused-parameter)

# 真机按键探针：使用与 Daemon 相同的 VirtualKeyboard 发送单个系统按键
add_executable(joybridge-key-probe joybridge-key-probe.cpp)
target_link_libraries(joybridge-key-probe PRIVATE jb_core)
target_compile_options(joybridge-key-probe PRIVATE -Wall -Wextra -Wno-unused-parameter)
