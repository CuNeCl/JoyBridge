#include "SocketClient.h"

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstring>

#include "common/Time.h"

namespace joybridge {

SocketClient::~SocketClient() {
    close();
}

bool SocketClient::connectTo(const std::string& socketName, Error* error) {
    close();
    if (socketName.empty() || socketName.size() > sizeof(sockaddr_un::sun_path) - 2) {
        if (error) {
            *error = Error::make(ErrorCode::INVALID_ARGUMENT, "ipc-client", "connect", EINVAL, "Socket 名称非法");
        }
        return false;
    }
    fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd_ < 0) {
        if (error) {
            *error = Error::make(ErrorCode::IPC_FAILED, "ipc-client", "socket", errno, "创建客户端 Socket 失败");
        }
        return false;
    }
    struct sockaddr_un addr {};
    std::memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    addr.sun_path[0] = '\0';
    std::memcpy(addr.sun_path + 1, socketName.data(), socketName.size());
    const socklen_t addrLen = static_cast<socklen_t>(offsetof(struct sockaddr_un, sun_path) + 1 + socketName.size());
    if (::connect(fd_, reinterpret_cast<struct sockaddr*>(&addr), addrLen) != 0) {
        const int err = errno;
        ::close(fd_);
        fd_ = -1;
        if (error) {
            *error = Error::make(ErrorCode::IPC_FAILED, "ipc-client", "connect", err, "无法连接到服务端 Socket");
        }
        return false;
    }
    buffer_.clear();
    return true;
}

void SocketClient::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    buffer_.clear();
}

bool SocketClient::sendAll(const std::string& data, int timeoutMs, Error* error) {
    size_t offset = 0;
    const int64_t deadline = nowNs() + static_cast<int64_t>(timeoutMs) * 1000000LL;
    while (offset < data.size()) {
        const ssize_t n = ::send(fd_, data.data() + offset, data.size() - offset, MSG_NOSIGNAL);
        if (n > 0) {
            offset += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            const int64_t remainingMs = (deadline - nowNs()) / 1000000LL;
            if (remainingMs <= 0) {
                if (error) {
                    *error = Error::make(ErrorCode::TIMEOUT, "ipc-client", "send", ETIMEDOUT, "发送超时");
                }
                return false;
            }
            struct pollfd pfd {fd_, POLLOUT, 0};
            ::poll(&pfd, 1, static_cast<int>(remainingMs));
            continue;
        }
        if (error) {
            *error = Error::make(ErrorCode::IPC_FAILED, "ipc-client", "send", errno, "发送 IPC 消息失败");
        }
        return false;
    }
    return true;
}

bool SocketClient::readFrame(IpcMessage& msg, int timeoutMs, Error* error) {
    const int64_t deadline = nowNs() + static_cast<int64_t>(timeoutMs) * 1000000LL;
    for (;;) {
        size_t consumed = 0;
        std::string decodeError;
        const Protocol::DecodeStatus status = Protocol::decode(buffer_, msg, consumed, decodeError);
        if (status == Protocol::DecodeStatus::Ready) {
            buffer_.erase(0, consumed);
            return true;
        }
        if (status == Protocol::DecodeStatus::Invalid) {
            if (error) {
                *error = Error::make(ErrorCode::IPC_FAILED, "ipc-client", "decode", EPROTO, decodeError);
            }
            return false;
        }
        const int64_t remainingMs = (deadline - nowNs()) / 1000000LL;
        if (remainingMs <= 0) {
            if (error) {
                *error = Error::make(ErrorCode::TIMEOUT, "ipc-client", "recv", ETIMEDOUT, "等待响应超时");
            }
            return false;
        }
        struct pollfd pfd {fd_, POLLIN, 0};
        const int ret = ::poll(&pfd, 1, static_cast<int>(remainingMs));
        if (ret <= 0) {
            if (ret < 0 && errno == EINTR) {
                continue;
            }
            if (error) {
                *error = Error::make(ErrorCode::TIMEOUT, "ipc-client", "recv", ETIMEDOUT, "等待响应超时");
            }
            return false;
        }
        char chunk[4096];
        const ssize_t n = ::recv(fd_, chunk, sizeof(chunk), 0);
        if (n > 0) {
            buffer_.append(chunk, static_cast<size_t>(n));
            continue;
        }
        if (n == 0) {
            if (error) {
                *error = Error::make(ErrorCode::IPC_FAILED, "ipc-client", "recv", ECONNRESET, "服务端已关闭连接");
            }
            return false;
        }
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
            continue;
        }
        if (error) {
            *error = Error::make(ErrorCode::IPC_FAILED, "ipc-client", "recv", errno, "接收 IPC 消息失败");
        }
        return false;
    }
}

bool SocketClient::sendRequest(const std::string& command, const nlohmann::json& data, SocketResponse& response,
                               Error* error, int timeoutMs) {
    if (fd_ < 0) {
        if (error) {
            *error = Error::make(ErrorCode::IPC_FAILED, "ipc-client", "sendRequest", ENOTCONN, "未连接");
        }
        return false;
    }
    const int64_t id = nextId_++;
    const std::string frame = Protocol::encodeRequest(command, id, data);
    if (!sendAll(frame, timeoutMs, error)) {
        return false;
    }
    const int64_t deadline = nowNs() + static_cast<int64_t>(timeoutMs) * 1000000LL;
    for (;;) {
        const int64_t remainingMs = (deadline - nowNs()) / 1000000LL;
        if (remainingMs <= 0) {
            if (error) {
                *error = Error::make(ErrorCode::TIMEOUT, "ipc-client", "sendRequest", ETIMEDOUT, "等待响应超时");
            }
            return false;
        }
        IpcMessage msg;
        if (!readFrame(msg, static_cast<int>(remainingMs), error)) {
            return false;
        }
        if (msg.type == "response" && msg.id == id) {
            response.ok = msg.ok;
            response.data = msg.data;
            response.errorCode = msg.errorCode;
            response.errorMessage = msg.errorMessage;
            return true;
        }
        // 忽略其它响应/事件
    }
}

bool SocketClient::readEvent(std::string& eventName, nlohmann::json& data, int timeoutMs) {
    if (fd_ < 0) {
        return false;
    }
    const int64_t deadline = nowNs() + static_cast<int64_t>(timeoutMs) * 1000000LL;
    for (;;) {
        const int64_t remainingMs = (deadline - nowNs()) / 1000000LL;
        if (remainingMs <= 0) {
            return false;
        }
        IpcMessage msg;
        Error error;
        if (!readFrame(msg, static_cast<int>(remainingMs), &error)) {
            return false;
        }
        if (msg.type == "event") {
            eventName = msg.event;
            data = msg.data;
            return true;
        }
    }
}

}  // namespace joybridge
