#include "TestHarness.h"
#include "ipc/Protocol.h"

using namespace joybridge;
using json = nlohmann::json;

namespace {

uint32_t readLength(const std::string& frame) {
    return (static_cast<uint32_t>(static_cast<unsigned char>(frame[0])) << 24) |
           (static_cast<uint32_t>(static_cast<unsigned char>(frame[1])) << 16) |
           (static_cast<uint32_t>(static_cast<unsigned char>(frame[2])) << 8) |
           static_cast<uint32_t>(static_cast<unsigned char>(frame[3]));
}

std::string makeRawFrame(const std::string& payload) {
    std::string frame;
    const uint32_t len = static_cast<uint32_t>(payload.size());
    frame.push_back(static_cast<char>((len >> 24) & 0xFF));
    frame.push_back(static_cast<char>((len >> 16) & 0xFF));
    frame.push_back(static_cast<char>((len >> 8) & 0xFF));
    frame.push_back(static_cast<char>(len & 0xFF));
    frame += payload;
    return frame;
}

}  // namespace

TEST_CASE(protocol_request_round_trip) {
    const std::string frame = Protocol::encodeRequest("GET_STATUS", 42, {{"foo", "bar"}});
    CHECK_TRUE(frame.size() > 4);
    CHECK_EQ(readLength(frame), static_cast<uint32_t>(frame.size() - 4));

    IpcMessage msg;
    size_t consumed = 0;
    std::string error;
    CHECK_EQ(Protocol::decode(frame, msg, consumed, error), Protocol::DecodeStatus::Ready);
    CHECK_EQ(consumed, frame.size());
    CHECK_EQ(msg.version, 1);
    CHECK_EQ(msg.type, std::string("request"));
    CHECK_EQ(msg.id, static_cast<int64_t>(42));
    CHECK_EQ(msg.command, std::string("GET_STATUS"));
    CHECK_EQ(msg.data["foo"].get<std::string>(), std::string("bar"));
}

TEST_CASE(protocol_response_and_event_round_trip) {
    const std::string okFrame = Protocol::encodeResponse(7, true, {{"value", 3}});
    IpcMessage msg;
    size_t consumed = 0;
    std::string error;
    CHECK_EQ(Protocol::decode(okFrame, msg, consumed, error), Protocol::DecodeStatus::Ready);
    CHECK_TRUE(msg.ok);
    CHECK_EQ(msg.id, static_cast<int64_t>(7));
    CHECK_EQ(msg.data["value"].get<int>(), 3);

    const std::string errFrame = Protocol::encodeResponse(8, false, json::object(), "CONFIG_INVALID", "bad config");
    CHECK_EQ(Protocol::decode(errFrame, msg, consumed, error), Protocol::DecodeStatus::Ready);
    CHECK_FALSE(msg.ok);
    CHECK_EQ(msg.errorCode, std::string("CONFIG_INVALID"));
    CHECK_EQ(msg.errorMessage, std::string("bad config"));

    const std::string eventFrame = Protocol::encodeEvent("DEVICE_CONNECTED", {{"name", "pad"}});
    CHECK_EQ(Protocol::decode(eventFrame, msg, consumed, error), Protocol::DecodeStatus::Ready);
    CHECK_EQ(msg.type, std::string("event"));
    CHECK_EQ(msg.event, std::string("DEVICE_CONNECTED"));
    CHECK_EQ(msg.data["name"].get<std::string>(), std::string("pad"));
}

TEST_CASE(protocol_partial_and_multiple_frames) {
    const std::string frame = Protocol::encodeRequest("PING", 1, json::object());
    IpcMessage msg;
    size_t consumed = 0;
    std::string error;
    CHECK_EQ(Protocol::decode(frame.substr(0, 2), msg, consumed, error), Protocol::DecodeStatus::NeedMore);
    CHECK_EQ(Protocol::decode(frame.substr(0, frame.size() - 1), msg, consumed, error), Protocol::DecodeStatus::NeedMore);

    const std::string combined = frame + Protocol::encodeRequest("GET_LOGS", 2, {{"limit", 10}});
    CHECK_EQ(Protocol::decode(combined, msg, consumed, error), Protocol::DecodeStatus::Ready);
    CHECK_EQ(msg.command, std::string("PING"));
    CHECK_EQ(Protocol::decode(combined.substr(consumed), msg, consumed, error), Protocol::DecodeStatus::Ready);
    CHECK_EQ(msg.command, std::string("GET_LOGS"));
    CHECK_EQ(msg.id, static_cast<int64_t>(2));
}

TEST_CASE(protocol_rejects_invalid_messages) {
    IpcMessage msg;
    size_t consumed = 0;
    std::string error;

    // 长度超限
    std::string huge(4, '\0');
    huge[0] = 0x00;
    huge[1] = 0x10;
    huge[2] = 0x00;
    huge[3] = 0x01;  // 1MB > 64KB
    CHECK_EQ(Protocol::decode(huge, msg, consumed, error), Protocol::DecodeStatus::Invalid);

    // 零长度
    std::string zero(4, '\0');
    CHECK_EQ(Protocol::decode(zero, msg, consumed, error), Protocol::DecodeStatus::Invalid);

    // 非法 JSON
    CHECK_EQ(Protocol::decode(makeRawFrame("{not json"), msg, consumed, error), Protocol::DecodeStatus::Invalid);

    // 版本不匹配
    CHECK_EQ(Protocol::decode(makeRawFrame(R"({"v":99,"type":"request","id":1,"command":"PING"})"), msg, consumed, error),
             Protocol::DecodeStatus::Invalid);

    // 缺少 command
    CHECK_EQ(Protocol::decode(makeRawFrame(R"({"v":1,"type":"request","id":1})"), msg, consumed, error),
             Protocol::DecodeStatus::Invalid);

    // 未知类型
    CHECK_EQ(Protocol::decode(makeRawFrame(R"({"v":1,"type":"hack","id":1})"), msg, consumed, error),
             Protocol::DecodeStatus::Invalid);
}

TEST_CASE(protocol_command_whitelist) {
    for (const char* command : {"PING", "GET_STATUS", "LIST_DEVICES", "START_MAPPING", "STOP_MAPPING",
                                "SELECT_DEVICE", "LOAD_PROFILE", "SAVE_PROFILE", "UPDATE_MAPPING",
                                "SET_SENSITIVITY", "SET_DEADZONE", "START_CALIBRATION", "STOP_CALIBRATION",
                                "GET_DIAGNOSTICS", "GET_LOGS", "EMERGENCY_STOP", "SHUTDOWN", "HEARTBEAT",
                                "GET_INPUT_GROUPS", "START_INPUT_CAPTURE", "STOP_INPUT_CAPTURE", "GET_INPUT_CAPTURE"}) {
        CHECK_TRUE(Protocol::isAllowedCommand(command));
    }
    CHECK_FALSE(Protocol::isAllowedCommand("SHELL"));
    CHECK_FALSE(Protocol::isAllowedCommand("EXEC"));
    CHECK_FALSE(Protocol::isAllowedCommand(""));
}

int main() {
    return jbtest::runAll();
}
