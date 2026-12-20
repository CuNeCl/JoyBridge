#pragma once

#include <cstdint>
#include <string>

namespace joybridge {

// 统一错误类型，覆盖 Root/设备/uinput/IPC/配置等全部关键路径。
enum class ErrorCode {
    OK = 0,
    ROOT_NOT_AVAILABLE,
    DEVICE_NOT_FOUND,
    DEVICE_OPEN_FAILED,
    DEVICE_READ_FAILED,
    DEVICE_GRAB_FAILED,
    UINPUT_NOT_AVAILABLE,
    UINPUT_CREATE_FAILED,
    UINPUT_WRITE_FAILED,
    IPC_FAILED,
    CONFIG_INVALID,
    DAEMON_START_FAILED,
    DAEMON_STOP_FAILED,
    INVALID_ARGUMENT,
    PERMISSION_DENIED,
    SELINUX_DENIED,
    IO_ERROR,
    TIMEOUT,
    NOT_SUPPORTED,
    INTERNAL_ERROR,
    // 输入隔离 / EVIOCGRAB 独占相关错误码
    EXCLUSIVE_INPUT_FAILED,
    CONTROLLER_GROUP_NOT_FOUND,
    INPUT_NODE_OPEN_FAILED,
    INPUT_NODE_GRAB_FAILED,
    INPUT_NODE_DISCONNECTED,
    INPUT_GROUP_CHANGED,
    PARTIAL_GRAB_ROLLBACK,
};

const char* errorCodeName(ErrorCode code);
const char* errorCodeMessageZh(ErrorCode code);

struct Error {
    ErrorCode code = ErrorCode::OK;
    int err = 0;
    std::string module;
    std::string operation;
    int deviceId = -1;
    std::string message;
    int64_t timestampNs = 0;

    bool ok() const { return code == ErrorCode::OK; }

    static Error success() { return Error{}; }

    static Error make(ErrorCode code,
                      const std::string& module,
                      const std::string& operation,
                      int err,
                      const std::string& message,
                      int deviceId = -1);

    std::string toString() const;
};

}  // namespace joybridge
