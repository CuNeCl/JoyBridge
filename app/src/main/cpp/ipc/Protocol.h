#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace joybridge {

struct IpcMessage {
    int version = 1;
    std::string type;  // request | response | event
    int64_t id = 0;
    std::string command;
    std::string event;
    bool ok = false;
    nlohmann::json data = nlohmann::json::object();
    std::string errorCode;
    std::string errorMessage;
};

// 带长度前缀（4 字节大端）的 JSON 消息帧协议，带协议版本号。
class Protocol {
public:
    static constexpr int kVersion = 1;
    static constexpr size_t kMaxMessageBytes = 64 * 1024;
    static constexpr int kMaxConnections = 8;
    static constexpr int kReadTimeoutMs = 10000;
    static constexpr int kIdleTimeoutMs = 120000;

    enum class DecodeStatus { NeedMore, Ready, Invalid };

    static std::string encode(const IpcMessage& msg);
    static std::string encodeRequest(const std::string& command, int64_t id, const nlohmann::json& data);
    static std::string encodeResponse(int64_t id, bool ok, const nlohmann::json& data,
                                      const std::string& errorCode = "", const std::string& errorMessage = "");
    static std::string encodeEvent(const std::string& event, const nlohmann::json& data);

    // 从缓冲区尝试解码一帧；Ready 时 consumed 为已消费字节数。
    static DecodeStatus decode(const std::string& buffer, IpcMessage& msg, size_t& consumed, std::string& error);

    static bool isAllowedCommand(const std::string& command);
    static const std::vector<std::string>& allowedCommands();
};

}  // namespace joybridge
