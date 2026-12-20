#include "Error.h"

#include <cerrno>
#include <cstring>
#include <sstream>

#include "Time.h"

namespace joybridge {

const char* errorCodeName(ErrorCode code) {
    switch (code) {
        case ErrorCode::OK: return "OK";
        case ErrorCode::ROOT_NOT_AVAILABLE: return "ROOT_NOT_AVAILABLE";
        case ErrorCode::DEVICE_NOT_FOUND: return "DEVICE_NOT_FOUND";
        case ErrorCode::DEVICE_OPEN_FAILED: return "DEVICE_OPEN_FAILED";
        case ErrorCode::DEVICE_READ_FAILED: return "DEVICE_READ_FAILED";
        case ErrorCode::DEVICE_GRAB_FAILED: return "DEVICE_GRAB_FAILED";
        case ErrorCode::UINPUT_NOT_AVAILABLE: return "UINPUT_NOT_AVAILABLE";
        case ErrorCode::UINPUT_CREATE_FAILED: return "UINPUT_CREATE_FAILED";
        case ErrorCode::UINPUT_WRITE_FAILED: return "UINPUT_WRITE_FAILED";
        case ErrorCode::IPC_FAILED: return "IPC_FAILED";
        case ErrorCode::CONFIG_INVALID: return "CONFIG_INVALID";
        case ErrorCode::DAEMON_START_FAILED: return "DAEMON_START_FAILED";
        case ErrorCode::DAEMON_STOP_FAILED: return "DAEMON_STOP_FAILED";
        case ErrorCode::INVALID_ARGUMENT: return "INVALID_ARGUMENT";
        case ErrorCode::PERMISSION_DENIED: return "PERMISSION_DENIED";
        case ErrorCode::SELINUX_DENIED: return "SELINUX_DENIED";
        case ErrorCode::IO_ERROR: return "IO_ERROR";
        case ErrorCode::TIMEOUT: return "TIMEOUT";
        case ErrorCode::NOT_SUPPORTED: return "NOT_SUPPORTED";
        case ErrorCode::INTERNAL_ERROR: return "INTERNAL_ERROR";
        case ErrorCode::EXCLUSIVE_INPUT_FAILED: return "EXCLUSIVE_INPUT_FAILED";
        case ErrorCode::CONTROLLER_GROUP_NOT_FOUND: return "CONTROLLER_GROUP_NOT_FOUND";
        case ErrorCode::INPUT_NODE_OPEN_FAILED: return "INPUT_NODE_OPEN_FAILED";
        case ErrorCode::INPUT_NODE_GRAB_FAILED: return "INPUT_NODE_GRAB_FAILED";
        case ErrorCode::INPUT_NODE_DISCONNECTED: return "INPUT_NODE_DISCONNECTED";
        case ErrorCode::INPUT_GROUP_CHANGED: return "INPUT_GROUP_CHANGED";
        case ErrorCode::PARTIAL_GRAB_ROLLBACK: return "PARTIAL_GRAB_ROLLBACK";
    }
    return "INTERNAL_ERROR";
}

const char* errorCodeMessageZh(ErrorCode code) {
    switch (code) {
        case ErrorCode::OK: return "成功";
        case ErrorCode::ROOT_NOT_AVAILABLE: return "未检测到 Root 权限";
        case ErrorCode::DEVICE_NOT_FOUND: return "未找到目标手柄设备";
        case ErrorCode::DEVICE_OPEN_FAILED: return "无法打开输入设备";
        case ErrorCode::DEVICE_READ_FAILED: return "读取输入设备失败";
        case ErrorCode::DEVICE_GRAB_FAILED: return "设备被其他程序独占或无法独占";
        case ErrorCode::UINPUT_NOT_AVAILABLE: return "当前内核没有提供可用的 uinput 接口";
        case ErrorCode::UINPUT_CREATE_FAILED: return "无法创建虚拟输入设备";
        case ErrorCode::UINPUT_WRITE_FAILED: return "写入虚拟输入设备失败";
        case ErrorCode::IPC_FAILED: return "应用与后台服务通信失败";
        case ErrorCode::CONFIG_INVALID: return "映射配置无效";
        case ErrorCode::DAEMON_START_FAILED: return "后台映射服务启动失败";
        case ErrorCode::DAEMON_STOP_FAILED: return "后台映射服务停止失败";
        case ErrorCode::INVALID_ARGUMENT: return "参数无效";
        case ErrorCode::PERMISSION_DENIED: return "权限被拒绝";
        case ErrorCode::SELINUX_DENIED: return "SELinux 阻止访问目标输入设备";
        case ErrorCode::IO_ERROR: return "输入输出错误";
        case ErrorCode::TIMEOUT: return "操作超时";
        case ErrorCode::NOT_SUPPORTED: return "当前设备或内核不支持该功能";
        case ErrorCode::INTERNAL_ERROR: return "内部错误";
        case ErrorCode::EXCLUSIVE_INPUT_FAILED: return "无法启用独占输入";
        case ErrorCode::CONTROLLER_GROUP_NOT_FOUND: return "未找到目标手柄设备";
        case ErrorCode::INPUT_NODE_OPEN_FAILED: return "无法打开手柄输入节点";
        case ErrorCode::INPUT_NODE_GRAB_FAILED: return "手柄输入节点无法被独占";
        case ErrorCode::INPUT_NODE_DISCONNECTED: return "手柄输入节点已断开";
        case ErrorCode::INPUT_GROUP_CHANGED: return "手柄输入节点发生变化，独占已失效";
        case ErrorCode::PARTIAL_GRAB_ROLLBACK: return "部分输入节点独占失败，已回滚全部独占";
    }
    return "内部错误";
}

Error Error::make(ErrorCode code,
                  const std::string& module,
                  const std::string& operation,
                  int err,
                  const std::string& message,
                  int deviceId) {
    Error e;
    e.code = code;
    e.err = err;
    e.module = module;
    e.operation = operation;
    e.deviceId = deviceId;
    e.message = message;
    e.timestampNs = nowNs();
    return e;
}

std::string Error::toString() const {
    std::ostringstream oss;
    oss << "[" << errorCodeName(code) << "]";
    if (!module.empty()) oss << " module=" << module;
    if (!operation.empty()) oss << " op=" << operation;
    if (deviceId >= 0) oss << " device=" << deviceId;
    if (err != 0) oss << " errno=" << err << "(" << std::strerror(err) << ")";
    if (!message.empty()) oss << " message=" << message;
    return oss.str();
}

}  // namespace joybridge
