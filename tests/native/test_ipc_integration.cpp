#include <unistd.h>

#include <string>

#include "TestHarness.h"
#include "ipc/Protocol.h"
#include "ipc/SocketClient.h"
#include "ipc/SocketServer.h"

using namespace joybridge;
using json = nlohmann::json;

TEST_CASE(ipc_server_client_round_trip) {
    const std::string socketName = "joybridge-test-" + std::to_string(getpid());
    SocketServer server;
    Error error;
    CHECK_TRUE(server.init(socketName, {getuid()}, &error));
    server.setHandler([](const SocketRequest& request) -> SocketResponse {
        if (request.command == "PING") {
            return SocketResponse::success({{"pong", true}, {"echo", request.data}});
        }
        if (request.command == "LOAD_PROFILE") {
            return SocketResponse::failure("CONFIG_INVALID", "缺少参数 profile");
        }
        if (request.command == "GET_STATUS") {
            return SocketResponse::success({{"mappingActive", false}, {"uid", static_cast<int>(request.peerUid)}});
        }
        return SocketResponse::success(json::object());
    });
    CHECK_TRUE(server.start(&error));
    CHECK_TRUE(server.isRunning());

    SocketClient client;
    CHECK_TRUE(client.connectTo(socketName, &error));

    SocketResponse response;
    CHECK_TRUE(client.sendRequest("PING", {{"n", 1}}, response, &error));
    CHECK_TRUE(response.ok);
    CHECK_TRUE(response.data["pong"].get<bool>());
    CHECK_EQ(response.data["echo"]["n"].get<int>(), 1);

    CHECK_TRUE(client.sendRequest("GET_STATUS", json::object(), response, &error));
    CHECK_TRUE(response.ok);
    CHECK_FALSE(response.data["mappingActive"].get<bool>());
    CHECK_EQ(response.data["uid"].get<int>(), static_cast<int>(getuid()));

    // 业务失败响应
    CHECK_TRUE(client.sendRequest("LOAD_PROFILE", json::object(), response, &error));
    CHECK_FALSE(response.ok);
    CHECK_EQ(response.errorCode, std::string("CONFIG_INVALID"));

    // 白名单之外的指令被服务端拒绝
    CHECK_TRUE(client.sendRequest("SHELL", {{"cmd", "id"}}, response, &error));
    CHECK_FALSE(response.ok);
    CHECK_EQ(response.errorCode, std::string("UNKNOWN_COMMAND"));

    // 订阅并接收服务端事件推送
    CHECK_TRUE(client.sendRequest("SUBSCRIBE_EVENTS", json::object(), response, &error));
    CHECK_TRUE(response.ok);
    server.pushEvent("DEVICE_CONNECTED", {{"name", "Test Pad"}, {"groupId", "ctrl-1"}});
    std::string eventName;
    json eventData;
    CHECK_TRUE(client.readEvent(eventName, eventData, 2000));
    CHECK_EQ(eventName, std::string("DEVICE_CONNECTED"));
    CHECK_EQ(eventData["name"].get<std::string>(), std::string("Test Pad"));

    client.close();
    server.stop();
    CHECK_FALSE(server.isRunning());
    CHECK_EQ(server.connectionCount(), 0);
}

TEST_CASE(ipc_connect_fails_without_server) {
    SocketClient client;
    Error error;
    CHECK_FALSE(client.connectTo("joybridge-test-not-running-" + std::to_string(getpid()), &error));
    CHECK_FALSE(error.ok());
}

int main() {
    return jbtest::runAll();
}
