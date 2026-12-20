#include "SocketServer.h"

#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <cstddef>

#include "common/Logger.h"
#include "common/Time.h"

namespace joybridge {
namespace {

bool fillAbstractAddress(const std::string& name, struct sockaddr_un& addr, socklen_t& length) {
    if (name.empty() || name.size() > sizeof(addr.sun_path) - 2) {
        return false;
    }
    std::memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    addr.sun_path[0] = '\0';
    std::memcpy(addr.sun_path + 1, name.data(), name.size());
    length = static_cast<socklen_t>(offsetof(struct sockaddr_un, sun_path) + 1 + name.size());
    return true;
}

}  // namespace

SocketServer::~SocketServer() {
    stop();
    if (listenFd_ >= 0) {
        ::close(listenFd_);
        listenFd_ = -1;
    }
    if (wakeFd_ >= 0) {
        ::close(wakeFd_);
        wakeFd_ = -1;
    }
}

bool SocketServer::init(const std::string& socketName, const std::vector<uid_t>& allowedUids, Error* error) {
    stop();
    socketName_ = socketName;
    allowedUids_ = allowedUids;
    // 默认仅允许 root 客户端
    if (allowedUids_.empty()) {
        allowedUids_.push_back(0);
    }
    listenFd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (listenFd_ < 0) {
        if (error) {
            *error = Error::make(ErrorCode::IPC_FAILED, "ipc", "socket", errno, "创建 Unix Domain Socket 失败");
        }
        return false;
    }
    struct sockaddr_un addr {};
    socklen_t addrLen = 0;
    if (!fillAbstractAddress(socketName_, addr, addrLen)) {
        if (error) {
            *error = Error::make(ErrorCode::INVALID_ARGUMENT, "ipc", "bind", EINVAL, "Socket 名称非法");
        }
        return false;
    }
    if (::bind(listenFd_, reinterpret_cast<struct sockaddr*>(&addr), addrLen) != 0) {
        const int err = errno;
        if (error) {
            *error = Error::make(ErrorCode::IPC_FAILED, "ipc", "bind", err,
                                 "绑定抽象 Socket 失败: " + socketName_);
        }
        return false;
    }
    if (::listen(listenFd_, 8) != 0) {
        const int err = errno;
        if (error) {
            *error = Error::make(ErrorCode::IPC_FAILED, "ipc", "listen", err, "监听 Socket 失败");
        }
        return false;
    }
    wakeFd_ = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (wakeFd_ < 0) {
        if (error) {
            *error = Error::make(ErrorCode::IPC_FAILED, "ipc", "eventfd", errno, "创建 eventfd 失败");
        }
        return false;
    }
    logInfo("ipc", "IPC 服务初始化完成: @" + socketName_);
    return true;
}

bool SocketServer::start(Error* error) {
    if (running_.load()) {
        return true;
    }
    if (listenFd_ < 0) {
        if (error) {
            *error = Error::make(ErrorCode::IPC_FAILED, "ipc", "start", EBADF, "IPC 服务未初始化");
        }
        return false;
    }
    running_.store(true);
    thread_ = std::thread([this]() { runLoop(); });
    return true;
}

void SocketServer::stop() {
    if (!running_.exchange(false)) {
        return;
    }
    if (wakeFd_ >= 0) {
        const uint64_t value = 1;
        const ssize_t ignored = ::write(wakeFd_, &value, sizeof(value));
        (void)ignored;
    }
    if (thread_.joinable()) {
        thread_.join();
    }
    for (auto& client : clients_) {
        if (client.fd >= 0) {
            ::close(client.fd);
        }
    }
    clients_.clear();
    connectionCount_.store(0);
    subscribedCount_.store(0);
}

void SocketServer::pushEvent(const std::string& eventName, const nlohmann::json& data) {
    if (!running_.load()) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(pendingMutex_);
        // 防止慢客户端导致内存无限增长
        if (pendingEvents_.size() > 256) {
            pendingEvents_.pop_front();
        }
        pendingEvents_.emplace_back(eventName, data);
    }
    if (wakeFd_ >= 0) {
        const uint64_t value = 1;
        const ssize_t ignored = ::write(wakeFd_, &value, sizeof(value));
        (void)ignored;
    }
}

void SocketServer::runLoop() {
    while (running_.load()) {
        std::vector<struct pollfd> pfds;
        std::vector<int> clientIndex;  // pollfd index -> clients_ index (-1 for listen/wake)
        pfds.push_back({listenFd_, POLLIN, 0});
        clientIndex.push_back(-1);
        pfds.push_back({wakeFd_, POLLIN, 0});
        clientIndex.push_back(-2);
        for (size_t i = 0; i < clients_.size(); ++i) {
            short events = POLLIN;
            if (!clients_[i].writeBuffer.empty()) {
                events |= POLLOUT;
            }
            pfds.push_back({clients_[i].fd, events, 0});
            clientIndex.push_back(static_cast<int>(i));
        }

        const int ret = ::poll(pfds.data(), pfds.size(), 500);
        if (ret < 0) {
            if (errno == EINTR) {
                continue;
            }
            logError("ipc", "poll 失败 errno=" + std::to_string(errno));
            break;
        }
        if (ret == 0) {
            // 超时：检查客户端读写/空闲超时
        }

        const int64_t now = nowNs();
        if (pfds[0].revents & POLLIN) {
            acceptClients();
        }
        if (pfds[1].revents & POLLIN) {
            uint64_t value = 0;
            while (::read(wakeFd_, &value, sizeof(value)) > 0) {
            }
            flushPendingEvents();
        }
        // 处理客户端事件（从后往前遍历以便安全删除）
        for (int i = static_cast<int>(pfds.size()) - 1; i >= 2; --i) {
            const int idx = clientIndex[i];
            if (idx < 0 || static_cast<size_t>(idx) >= clients_.size()) {
                continue;
            }
            const short revents = pfds[i].revents;
            if (revents & (POLLERR | POLLHUP | POLLNVAL)) {
                closeClient(static_cast<size_t>(idx));
                continue;
            }
            if (revents & POLLIN) {
                handleClientReadable(clients_[static_cast<size_t>(idx)]);
            }
            if (static_cast<size_t>(idx) < clients_.size() && (revents & POLLOUT)) {
                handleClientWritable(clients_[static_cast<size_t>(idx)]);
            }
        }
        // 超时清理
        for (int i = static_cast<int>(clients_.size()) - 1; i >= 0; --i) {
            Client& client = clients_[static_cast<size_t>(i)];
            const int64_t idleMs = (now - client.lastActivityNs) / 1000000LL;
            if (!client.readBuffer.empty() && idleMs > Protocol::kReadTimeoutMs) {
                logWarn("ipc", "客户端读取超时，断开连接 uid=" + std::to_string(client.uid));
                closeClient(static_cast<size_t>(i));
            } else if (client.readBuffer.empty() && idleMs > Protocol::kIdleTimeoutMs) {
                closeClient(static_cast<size_t>(i));
            }
        }
        updateCounters();
    }
}

void SocketServer::acceptClients() {
    for (;;) {
        struct sockaddr_un addr {};
        socklen_t len = sizeof(addr);
        const int fd = ::accept4(listenFd_, reinterpret_cast<struct sockaddr*>(&addr), &len,
                                 SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            if (errno == EINTR) {
                continue;
            }
            logWarn("ipc", "accept 失败 errno=" + std::to_string(errno));
            break;
        }
        struct ucred cred {};
        socklen_t credLen = sizeof(cred);
        uid_t peerUid = static_cast<uid_t>(-1);
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &credLen) == 0) {
            peerUid = cred.uid;
        }
        bool allowed = false;
        for (uid_t uid : allowedUids_) {
            if (uid == peerUid) {
                allowed = true;
                break;
            }
        }
        if (!allowed) {
            logWarn("ipc", "拒绝未授权客户端 uid=" + std::to_string(peerUid));
            ::close(fd);
            continue;
        }
        if (clients_.size() >= static_cast<size_t>(Protocol::kMaxConnections)) {
            logWarn("ipc", "并发连接数超过上限，拒绝新连接");
            ::close(fd);
            continue;
        }
        Client client;
        client.fd = fd;
        client.uid = peerUid;
        client.lastActivityNs = nowNs();
        clients_.push_back(std::move(client));
        logInfo("ipc", "客户端已连接 uid=" + std::to_string(peerUid));
        updateCounters();
    }
}

void SocketServer::handleClientReadable(Client& client) {
    char buffer[4096];
    for (;;) {
        const ssize_t n = ::recv(client.fd, buffer, sizeof(buffer), 0);
        if (n > 0) {
            client.readBuffer.append(buffer, static_cast<size_t>(n));
            client.lastActivityNs = nowNs();
            if (client.readBuffer.size() > Protocol::kMaxMessageBytes + 4) {
                logWarn("ipc", "客户端消息超出长度限制，断开连接");
                client.readBuffer.clear();
                client.closeAfterWrite = true;
                // 直接标记关闭
                for (size_t i = 0; i < clients_.size(); ++i) {
                    if (&clients_[i] == &client) {
                        closeClient(i);
                        return;
                    }
                }
                return;
            }
            // 解析所有完整帧
            for (;;) {
                IpcMessage msg;
                size_t consumed = 0;
                std::string error;
                const Protocol::DecodeStatus status = Protocol::decode(client.readBuffer, msg, consumed, error);
                if (status == Protocol::DecodeStatus::NeedMore) {
                    break;
                }
                if (status == Protocol::DecodeStatus::Invalid) {
                    logWarn("ipc", "收到非法消息: " + error);
                    client.readBuffer.clear();
                    for (size_t i = 0; i < clients_.size(); ++i) {
                        if (&clients_[i] == &client) {
                            closeClient(i);
                            return;
                        }
                    }
                    return;
                }
                client.readBuffer.erase(0, consumed);
                if (msg.type != "request") {
                    continue;
                }
                SocketResponse response;
                if (!Protocol::isAllowedCommand(msg.command)) {
                    response = SocketResponse::failure("UNKNOWN_COMMAND", "不支持的指令: " + msg.command);
                } else if (msg.command == "SUBSCRIBE_EVENTS") {
                    client.subscribed = true;
                    response = SocketResponse::success({{"subscribed", true}});
                } else if (msg.command == "UNSUBSCRIBE_EVENTS") {
                    client.subscribed = false;
                    response = SocketResponse::success({{"subscribed", false}});
                } else if (handler_) {
                    SocketRequest request;
                    request.peerUid = client.uid;
                    request.id = msg.id;
                    request.command = msg.command;
                    request.data = msg.data;
                    response = handler_(request);
                } else {
                    response = SocketResponse::failure("INTERNAL_ERROR", "服务端未注册请求处理器");
                }
                std::string frame;
                if (response.ok) {
                    frame = Protocol::encodeResponse(msg.id, true, response.data);
                } else {
                    frame = Protocol::encodeResponse(msg.id, false, response.data, response.errorCode, response.errorMessage);
                }
                client.writeBuffer += frame;
            }
            if (!client.writeBuffer.empty()) {
                // 立即尝试写出一部分，减少延迟
                ssize_t sent = ::send(client.fd, client.writeBuffer.data(), client.writeBuffer.size(), MSG_NOSIGNAL);
                if (sent > 0) {
                    client.writeBuffer.erase(0, static_cast<size_t>(sent));
                    client.lastActivityNs = nowNs();
                }
            }
            if (n < static_cast<ssize_t>(sizeof(buffer))) {
                break;
            }
        } else if (n == 0) {
            for (size_t i = 0; i < clients_.size(); ++i) {
                if (&clients_[i] == &client) {
                    closeClient(i);
                    return;
                }
            }
            return;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            if (errno == EINTR) {
                continue;
            }
            for (size_t i = 0; i < clients_.size(); ++i) {
                if (&clients_[i] == &client) {
                    closeClient(i);
                    return;
                }
            }
            return;
        }
    }
}

void SocketServer::handleClientWritable(Client& client) {
    if (client.writeBuffer.empty()) {
        return;
    }
    const ssize_t sent = ::send(client.fd, client.writeBuffer.data(), client.writeBuffer.size(), MSG_NOSIGNAL);
    if (sent > 0) {
        client.writeBuffer.erase(0, static_cast<size_t>(sent));
        client.lastActivityNs = nowNs();
    } else if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        for (size_t i = 0; i < clients_.size(); ++i) {
            if (&clients_[i] == &client) {
                closeClient(i);
                return;
            }
        }
    }
}

void SocketServer::closeClient(size_t index) {
    if (index >= clients_.size()) {
        return;
    }
    Client& client = clients_[index];
    if (client.fd >= 0) {
        ::close(client.fd);
        logInfo("ipc", "客户端连接已关闭 uid=" + std::to_string(client.uid));
    }
    clients_.erase(clients_.begin() + static_cast<std::ptrdiff_t>(index));
    updateCounters();
}

bool SocketServer::sendToClient(Client& client, const std::string& data) {
    client.writeBuffer += data;
    const ssize_t sent = ::send(client.fd, client.writeBuffer.data(), client.writeBuffer.size(), MSG_NOSIGNAL);
    if (sent > 0) {
        client.writeBuffer.erase(0, static_cast<size_t>(sent));
        client.lastActivityNs = nowNs();
        return true;
    }
    if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
        return true;  // 稍后通过 POLLOUT 写出
    }
    return false;
}

void SocketServer::flushPendingEvents() {
    std::deque<std::pair<std::string, nlohmann::json>> events;
    {
        std::lock_guard<std::mutex> lock(pendingMutex_);
        events.swap(pendingEvents_);
    }
    if (events.empty()) {
        return;
    }
    for (size_t i = 0; i < clients_.size();) {
        Client& client = clients_[i];
        if (!client.subscribed) {
            ++i;
            continue;
        }
        bool ok = true;
        for (const auto& entry : events) {
            const std::string frame = Protocol::encodeEvent(entry.first, entry.second);
            if (!sendToClient(client, frame)) {
                ok = false;
                break;
            }
        }
        if (!ok) {
            closeClient(i);
        } else {
            ++i;
        }
    }
    updateCounters();
}

void SocketServer::updateCounters() {
    connectionCount_.store(static_cast<int>(clients_.size()));
    int subscribed = 0;
    for (const auto& client : clients_) {
        if (client.subscribed) ++subscribed;
    }
    subscribedCount_.store(subscribed);
}

}  // namespace joybridge
