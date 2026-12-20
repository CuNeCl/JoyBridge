#pragma once

#include <nlohmann/json.hpp>

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <sys/types.h>
#include <thread>
#include <vector>

#include "common/Error.h"
#include "ipc/Protocol.h"

namespace joybridge {

struct SocketRequest {
    uid_t peerUid = 0;
    int64_t id = 0;
    std::string command;
    nlohmann::json data = nlohmann::json::object();
};

struct SocketResponse {
    bool ok = true;
    nlohmann::json data = nlohmann::json::object();
    std::string errorCode;
    std::string errorMessage;

    static SocketResponse success(nlohmann::json payload = nlohmann::json::object()) {
        SocketResponse r;
        r.ok = true;
        r.data = std::move(payload);
        return r;
    }
    static SocketResponse failure(const std::string& code, const std::string& message) {
        SocketResponse r;
        r.ok = false;
        r.errorCode = code;
        r.errorMessage = message;
        return r;
    }
};

// Unix Domain Socket（抽象命名空间）服务端：
// - SO_PEERCRED 校验客户端 UID
// - 指令白名单与参数校验由上层 handler 完成
// - 限制消息长度、连接数，带读取/空闲超时
// - 支持向已订阅客户端推送事件
class SocketServer {
public:
    using Handler = std::function<SocketResponse(const SocketRequest&)>;

    SocketServer() = default;
    ~SocketServer();

    bool init(const std::string& socketName, const std::vector<uid_t>& allowedUids, Error* error = nullptr);
    void setHandler(Handler handler) { handler_ = std::move(handler); }
    bool start(Error* error = nullptr);
    void stop();
    bool isRunning() const { return running_.load(); }

    void pushEvent(const std::string& eventName, const nlohmann::json& data);

    int connectionCount() const { return connectionCount_.load(); }
    int subscribedCount() const { return subscribedCount_.load(); }
    const std::string& socketName() const { return socketName_; }

private:
    struct Client {
        int fd = -1;
        uid_t uid = 0;
        bool subscribed = false;
        std::string readBuffer;
        std::string writeBuffer;
        int64_t lastActivityNs = 0;
        bool closeAfterWrite = false;
    };

    void runLoop();
    void acceptClients();
    void handleClientReadable(Client& client);
    void handleClientWritable(Client& client);
    void closeClient(size_t index);
    void flushPendingEvents();
    bool sendToClient(Client& client, const std::string& data);
    void updateCounters();

    int listenFd_ = -1;
    int wakeFd_ = -1;
    std::string socketName_;
    std::vector<uid_t> allowedUids_;
    Handler handler_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<int> connectionCount_{0};
    std::atomic<int> subscribedCount_{0};

    std::vector<Client> clients_;

    std::mutex pendingMutex_;
    std::deque<std::pair<std::string, nlohmann::json>> pendingEvents_;
};

}  // namespace joybridge
