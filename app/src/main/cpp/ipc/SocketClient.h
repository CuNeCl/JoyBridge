#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>

#include "common/Error.h"
#include "ipc/SocketServer.h"

namespace joybridge {

// 阻塞式 IPC 客户端（用于 Native 测试与工具）。
class SocketClient {
public:
    SocketClient() = default;
    ~SocketClient();

    bool connectTo(const std::string& socketName, Error* error = nullptr);
    void close();
    bool isConnected() const { return fd_ >= 0; }

    bool sendRequest(const std::string& command, const nlohmann::json& data, SocketResponse& response,
                     Error* error = nullptr, int timeoutMs = 3000);
    bool readEvent(std::string& eventName, nlohmann::json& data, int timeoutMs = 1000);

private:
    bool sendAll(const std::string& data, int timeoutMs, Error* error);
    bool readFrame(IpcMessage& msg, int timeoutMs, Error* error);

    int fd_ = -1;
    int64_t nextId_ = 1;
    std::string buffer_;
};

}  // namespace joybridge
