#pragma once

#include <cstdint>
#include <string>

namespace joybridge {

// 心跳租约状态机（纯逻辑，不依赖 uinput/设备，可在单元测试中独立验证）。
// 职责：
// - 维护当前映射会话的 sessionId 与心跳归属；
// - 校验 HEARTBEAT 的会话、序号与归属类型，拒绝旧会话/乱序/无会话心跳；
// - 使用调用方传入的单调时间（Daemon 使用 CLOCK_BOOTTIME）计算租约剩余与超时；
// - 暴露可观测指标（接受/拒绝次数、最近心跳年龄、租约剩余）。
class HeartbeatLease {
public:
    enum class Result {
        Accepted,           // 心跳被接受，租约已刷新
        NotActive,          // 当前没有活动映射会话，不刷新租约
        StaleSession,       // sessionId 与当前会话不匹配（旧会话/其他客户端）
        OutOfOrder,         // 序号未递增且未声明重置（旧连接重放/乱序）
        InvalidSession,     // 当前会话要求 sessionId，但请求缺失
    };

    // 开始新会话：leaseMs 会被限制在 [1000, 120000] 之间；sessionId 为空时生成 legacy 会话。
    // 返回实际生效的 sessionId。
    std::string beginSession(const std::string& requestedSessionId, int64_t leaseMs, int64_t nowNs);

    // 结束会话（安全停止/用户停止/超时后调用），清空租约与序号。
    void endSession();

    // 处理一次心跳。
    // - sessionId: 客户端声明的心跳会话（legacy 会话允许为空）
    // - sequence: 客户端递增序号（<=0 表示未提供）
    // - resetSequence: 新服务实例恢复同一会话时允许重置序号基准
    // - heartbeatType: 归属类型（如 SERVICE_OWNER），仅记录供诊断
    Result heartbeat(const std::string& sessionId,
                     int64_t sequence,
                     bool resetSequence,
                     const std::string& heartbeatType,
                     int64_t nowNs);

    bool active() const { return active_; }
    const std::string& sessionId() const { return sessionId_; }
    const std::string& heartbeatType() const { return heartbeatType_; }
    bool legacySession() const { return legacySession_; }
    int64_t leaseMs() const { return leaseMs_; }
    int64_t leaseNs() const { return leaseNs_; }
    int64_t lastHeartbeatNs() const { return lastHeartbeatNs_; }
    int64_t lastSequence() const { return lastSequence_; }
    int64_t acceptedCount() const { return acceptedCount_; }
    int64_t rejectedCount() const { return rejectedCount_; }
    int64_t lastRejectSequence() const { return lastRejectSequence_; }

    // 租约是否已超时（仅活动会话可能超时；nowNs 与 begin/heartbeat 使用同一时钟）。
    bool expired(int64_t nowNs) const;

    // 距租约到期剩余毫秒（活动会话为 0..leaseMs；非活动会话返回 0）。
    int64_t remainingMs(int64_t nowNs) const;

    // 距最近一次成功心跳的毫秒数（无心跳返回 -1）。
    int64_t lastHeartbeatAgeMs(int64_t nowNs) const;

    static constexpr int64_t kMinLeaseMs = 1000;
    static constexpr int64_t kMaxLeaseMs = 120000;
    static constexpr int64_t kDefaultLeaseMs = 45000;

private:
    bool active_ = false;
    bool legacySession_ = false;
    std::string sessionId_;
    std::string heartbeatType_;
    int64_t leaseMs_ = 0;
    int64_t leaseNs_ = 0;
    int64_t lastHeartbeatNs_ = 0;
    int64_t lastSequence_ = 0;
    int64_t acceptedCount_ = 0;
    int64_t rejectedCount_ = 0;
    int64_t lastRejectSequence_ = 0;
};

}  // namespace joybridge
