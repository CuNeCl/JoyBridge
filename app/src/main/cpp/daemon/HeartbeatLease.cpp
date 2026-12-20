#include "HeartbeatLease.h"

#include <algorithm>
#include <atomic>

namespace joybridge {
namespace {

constexpr int64_t kMsToNs = 1000000LL;

std::string generateLegacySessionId() {
    static std::atomic<uint64_t> counter{0};
    const uint64_t value = ++counter;
    return "legacy-" + std::to_string(static_cast<long long>(value));
}

}  // namespace

std::string HeartbeatLease::beginSession(const std::string& requestedSessionId, int64_t leaseMs, int64_t nowNs) {
    const int64_t clamped = std::clamp(leaseMs, kMinLeaseMs, kMaxLeaseMs);
    leaseMs_ = clamped;
    leaseNs_ = clamped * kMsToNs;
    active_ = true;
    legacySession_ = requestedSessionId.empty();
    sessionId_ = requestedSessionId.empty() ? generateLegacySessionId() : requestedSessionId;
    heartbeatType_ = "SERVICE_OWNER";
    lastHeartbeatNs_ = nowNs;
    lastSequence_ = 0;
    acceptedCount_ = 0;
    rejectedCount_ = 0;
    lastRejectSequence_ = 0;
    return sessionId_;
}

void HeartbeatLease::endSession() {
    active_ = false;
    legacySession_ = false;
    sessionId_.clear();
    heartbeatType_.clear();
    leaseMs_ = 0;
    leaseNs_ = 0;
    lastHeartbeatNs_ = 0;
    lastSequence_ = 0;
    lastRejectSequence_ = 0;
}

HeartbeatLease::Result HeartbeatLease::heartbeat(const std::string& sessionId,
                                                 int64_t sequence,
                                                 bool resetSequence,
                                                 const std::string& heartbeatType,
                                                 int64_t nowNs) {
    if (!active_) {
        return Result::NotActive;
    }
    if (!legacySession_) {
        // 非 legacy 会话必须提供完全匹配的 sessionId；缺失或不同一律拒绝，防止旧服务/其他客户端刷新租约
        if (sessionId.empty() || sessionId != sessionId_) {
            ++rejectedCount_;
            if (sequence > 0) lastRejectSequence_ = sequence;
            return sessionId.empty() ? Result::InvalidSession : Result::StaleSession;
        }
    } else if (!sessionId.empty() && sessionId != sessionId_) {
        ++rejectedCount_;
        if (sequence > 0) lastRejectSequence_ = sequence;
        return Result::StaleSession;
    }

    if (sequence > 0) {
        if (resetSequence) {
            // 新服务实例恢复同一会话：允许重置序号基准，但仍必须是正数
            lastSequence_ = sequence;
        } else if (sequence <= lastSequence_) {
            ++rejectedCount_;
            lastRejectSequence_ = sequence;
            return Result::OutOfOrder;
        } else {
            lastSequence_ = sequence;
        }
    } else if (resetSequence) {
        lastSequence_ = 0;
    }

    lastHeartbeatNs_ = nowNs;
    if (!heartbeatType.empty()) {
        heartbeatType_ = heartbeatType;
    }
    ++acceptedCount_;
    return Result::Accepted;
}

bool HeartbeatLease::expired(int64_t nowNs) const {
    if (!active_ || leaseNs_ <= 0) {
        return false;
    }
    return nowNs - lastHeartbeatNs_ > leaseNs_;
}

int64_t HeartbeatLease::remainingMs(int64_t nowNs) const {
    if (!active_ || leaseNs_ <= 0) {
        return 0;
    }
    const int64_t elapsedNs = nowNs - lastHeartbeatNs_;
    const int64_t remainingNs = leaseNs_ - elapsedNs;
    if (remainingNs <= 0) {
        return 0;
    }
    return remainingNs / kMsToNs;
}

int64_t HeartbeatLease::lastHeartbeatAgeMs(int64_t nowNs) const {
    if (!active_ || lastHeartbeatNs_ <= 0) {
        return -1;
    }
    const int64_t age = nowNs - lastHeartbeatNs_;
    return age < 0 ? 0 : age / kMsToNs;
}

}  // namespace joybridge
