#include "Protocol.h"

#include <algorithm>

namespace joybridge {
namespace {

using json = nlohmann::json;

void appendUint32(std::string& out, uint32_t value) {
    out.push_back(static_cast<char>((value >> 24) & 0xFF));
    out.push_back(static_cast<char>((value >> 16) & 0xFF));
    out.push_back(static_cast<char>((value >> 8) & 0xFF));
    out.push_back(static_cast<char>(value & 0xFF));
}

uint32_t readUint32(const std::string& buffer, size_t offset) {
    return (static_cast<uint32_t>(static_cast<unsigned char>(buffer[offset])) << 24) |
           (static_cast<uint32_t>(static_cast<unsigned char>(buffer[offset + 1])) << 16) |
           (static_cast<uint32_t>(static_cast<unsigned char>(buffer[offset + 2])) << 8) |
           static_cast<uint32_t>(static_cast<unsigned char>(buffer[offset + 3]));
}

std::string frameJson(const json& body) {
    const std::string payload = body.dump();
    std::string frame;
    frame.reserve(4 + payload.size());
    appendUint32(frame, static_cast<uint32_t>(payload.size()));
    frame += payload;
    return frame;
}

}  // namespace

const std::vector<std::string>& Protocol::allowedCommands() {
    static const std::vector<std::string> commands = {
        "PING", "HEARTBEAT", "GET_STATUS", "LIST_DEVICES", "START_MAPPING", "STOP_MAPPING",
        "SELECT_DEVICE", "LOAD_PROFILE", "SAVE_PROFILE", "UPDATE_MAPPING", "SET_SENSITIVITY",
        "SET_DEADZONE", "START_CALIBRATION", "STOP_CALIBRATION", "GET_DIAGNOSTICS", "GET_LOGS",
        "GET_INPUT_STATE", "GET_RAW_EVENTS", "SUBSCRIBE_EVENTS", "UNSUBSCRIBE_EVENTS",
        "GET_INPUT_GROUPS", "START_INPUT_CAPTURE", "STOP_INPUT_CAPTURE", "GET_INPUT_CAPTURE",
        "EMERGENCY_STOP", "SHUTDOWN",
    };
    return commands;
}

bool Protocol::isAllowedCommand(const std::string& command) {
    const auto& commands = allowedCommands();
    return std::find(commands.begin(), commands.end(), command) != commands.end();
}

std::string Protocol::encode(const IpcMessage& msg) {
    json body;
    body["v"] = kVersion;
    body["type"] = msg.type;
    if (msg.type == "request") {
        body["id"] = msg.id;
        body["command"] = msg.command;
        body["data"] = msg.data.is_null() ? json::object() : msg.data;
    } else if (msg.type == "response") {
        body["id"] = msg.id;
        body["ok"] = msg.ok;
        body["data"] = msg.data.is_null() ? json::object() : msg.data;
        if (!msg.ok) {
            body["error"] = {{"code", msg.errorCode.empty() ? "INTERNAL_ERROR" : msg.errorCode},
                             {"message", msg.errorMessage}};
        }
    } else if (msg.type == "event") {
        body["event"] = msg.event;
        body["data"] = msg.data.is_null() ? json::object() : msg.data;
    }
    return frameJson(body);
}

std::string Protocol::encodeRequest(const std::string& command, int64_t id, const nlohmann::json& data) {
    IpcMessage msg;
    msg.type = "request";
    msg.id = id;
    msg.command = command;
    msg.data = data;
    return encode(msg);
}

std::string Protocol::encodeResponse(int64_t id, bool ok, const nlohmann::json& data,
                                     const std::string& errorCode, const std::string& errorMessage) {
    IpcMessage msg;
    msg.type = "response";
    msg.id = id;
    msg.ok = ok;
    msg.data = data;
    msg.errorCode = errorCode;
    msg.errorMessage = errorMessage;
    return encode(msg);
}

std::string Protocol::encodeEvent(const std::string& event, const nlohmann::json& data) {
    IpcMessage msg;
    msg.type = "event";
    msg.event = event;
    msg.data = data;
    return encode(msg);
}

Protocol::DecodeStatus Protocol::decode(const std::string& buffer, IpcMessage& msg, size_t& consumed, std::string& error) {
    consumed = 0;
    if (buffer.size() < 4) {
        return DecodeStatus::NeedMore;
    }
    const uint32_t length = readUint32(buffer, 0);
    if (length == 0 || length > kMaxMessageBytes) {
        error = "消息长度非法: " + std::to_string(length);
        return DecodeStatus::Invalid;
    }
    if (buffer.size() < 4 + length) {
        return DecodeStatus::NeedMore;
    }
    const std::string payload = buffer.substr(4, length);
    json body;
    try {
        body = json::parse(payload);
    } catch (const json::parse_error& e) {
        error = std::string("JSON 解析失败: ") + e.what();
        return DecodeStatus::Invalid;
    }
    if (!body.is_object()) {
        error = "消息必须是 JSON 对象";
        return DecodeStatus::Invalid;
    }
    const int version = body.value("v", 0);
    if (version != kVersion) {
        error = "协议版本不匹配: 客户端=" + std::to_string(version) + " 服务端=" + std::to_string(kVersion);
        return DecodeStatus::Invalid;
    }
    msg = IpcMessage{};
    msg.version = version;
    msg.type = body.value("type", "");
    if (msg.type == "request") {
        msg.id = body.value("id", static_cast<int64_t>(0));
        msg.command = body.value("command", "");
        if (msg.command.empty()) {
            error = "请求缺少 command";
            return DecodeStatus::Invalid;
        }
        msg.data = body.contains("data") ? body["data"] : json::object();
    } else if (msg.type == "response") {
        msg.id = body.value("id", static_cast<int64_t>(0));
        msg.ok = body.value("ok", false);
        msg.data = body.contains("data") ? body["data"] : json::object();
        if (body.contains("error") && body["error"].is_object()) {
            msg.errorCode = body["error"].value("code", "");
            msg.errorMessage = body["error"].value("message", "");
        }
    } else if (msg.type == "event") {
        msg.event = body.value("event", "");
        if (msg.event.empty()) {
            error = "事件缺少 event 名称";
            return DecodeStatus::Invalid;
        }
        msg.data = body.contains("data") ? body["data"] : json::object();
    } else {
        error = "未知消息类型: " + msg.type;
        return DecodeStatus::Invalid;
    }
    consumed = 4 + length;
    return DecodeStatus::Ready;
}

}  // namespace joybridge
