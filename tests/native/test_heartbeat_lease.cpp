#include <cstdint>
#include <string>

#include "TestHarness.h"
#include "common/Time.h"
#include "daemon/HeartbeatLease.h"

using namespace joybridge;

namespace {

constexpr int64_t kMs = 1000000LL;

int64_t msToNs(int64_t ms) {
    return ms * kMs;
}

}  // namespace

TEST_CASE(lease_begin_and_heartbeat_accepts_matching_session) {
    HeartbeatLease lease;
    const int64_t t0 = msToNs(1000000);
    const std::string sid = lease.beginSession("session-aaa", 45000, t0);
    CHECK_EQ(sid, std::string("session-aaa"));
    CHECK_TRUE(lease.active());
    CHECK_FALSE(lease.legacySession());
    CHECK_EQ(lease.sessionId(), std::string("session-aaa"));
    CHECK_EQ(lease.leaseMs(), 45000LL);
    CHECK_EQ(lease.remainingMs(t0), 45000LL);
    CHECK_EQ(lease.remainingMs(t0 + msToNs(5000)), 40000LL);
    CHECK_FALSE(lease.expired(t0 + msToNs(45000)));
    CHECK_TRUE(lease.expired(t0 + msToNs(45000) + 1));

    const HeartbeatLease::Result r1 = lease.heartbeat("session-aaa", 1, false, "SERVICE_OWNER", t0 + msToNs(5000));
    CHECK_TRUE(r1 == HeartbeatLease::Result::Accepted);
    CHECK_EQ(lease.acceptedCount(), 1LL);
    CHECK_EQ(lease.rejectedCount(), 0LL);
    CHECK_EQ(lease.lastSequence(), 1LL);
    CHECK_EQ(lease.remainingMs(t0 + msToNs(5000)), 45000LL);
    CHECK_EQ(lease.lastHeartbeatAgeMs(t0 + msToNs(17000)), 12000LL);
    CHECK_EQ(lease.heartbeatType(), std::string("SERVICE_OWNER"));

    const HeartbeatLease::Result r2 = lease.heartbeat("session-aaa", 2, false, "SERVICE_OWNER", t0 + msToNs(10000));
    CHECK_TRUE(r2 == HeartbeatLease::Result::Accepted);
    CHECK_EQ(lease.acceptedCount(), 2LL);
    CHECK_EQ(lease.lastSequence(), 2LL);
}

TEST_CASE(lease_rejects_stale_or_missing_session) {
    HeartbeatLease lease;
    const int64_t t0 = msToNs(2000000);
    lease.beginSession("session-current", 45000, t0);

    const HeartbeatLease::Result stale = lease.heartbeat("session-old", 1, false, "SERVICE_OWNER", t0 + msToNs(5000));
    CHECK_TRUE(stale == HeartbeatLease::Result::StaleSession);
    CHECK_EQ(lease.rejectedCount(), 1LL);
    CHECK_EQ(lease.acceptedCount(), 0LL);
    // 被拒绝的心跳不得刷新租约
    CHECK_EQ(lease.remainingMs(t0 + msToNs(5000)), 40000LL);
    CHECK_EQ(lease.lastSequence(), 0LL);

    const HeartbeatLease::Result missing = lease.heartbeat("", 1, false, "SERVICE_OWNER", t0 + msToNs(6000));
    CHECK_TRUE(missing == HeartbeatLease::Result::InvalidSession);
    CHECK_EQ(lease.rejectedCount(), 2LL);
    CHECK_EQ(lease.remainingMs(t0 + msToNs(6000)), 39000LL);
    CHECK_TRUE(lease.expired(t0 + msToNs(45001)));
}

TEST_CASE(lease_sequence_must_increase_unless_reset) {
    HeartbeatLease lease;
    const int64_t t0 = msToNs(3000000);
    lease.beginSession("session-seq", 45000, t0);
    CHECK_TRUE(lease.heartbeat("session-seq", 5, false, "SERVICE_OWNER", t0 + msToNs(1000)) == HeartbeatLease::Result::Accepted);
    CHECK_EQ(lease.lastSequence(), 5LL);

    // 重复/回退序号被拒绝且不刷新租约
    CHECK_TRUE(lease.heartbeat("session-seq", 5, false, "SERVICE_OWNER", t0 + msToNs(2000)) == HeartbeatLease::Result::OutOfOrder);
    CHECK_TRUE(lease.heartbeat("session-seq", 4, false, "SERVICE_OWNER", t0 + msToNs(3000)) == HeartbeatLease::Result::OutOfOrder);
    CHECK_EQ(lease.rejectedCount(), 2LL);
    CHECK_EQ(lease.remainingMs(t0 + msToNs(3000)), 43000LL);

    // 新 Service 实例恢复同一会话：允许 resetSequence 重置基准
    CHECK_TRUE(lease.heartbeat("session-seq", 1, true, "SERVICE_OWNER", t0 + msToNs(4000)) == HeartbeatLease::Result::Accepted);
    CHECK_EQ(lease.lastSequence(), 1LL);
    CHECK_TRUE(lease.heartbeat("session-seq", 2, false, "SERVICE_OWNER", t0 + msToNs(5000)) == HeartbeatLease::Result::Accepted);
    CHECK_EQ(lease.lastSequence(), 2LL);
    CHECK_TRUE(lease.heartbeat("session-seq", 1, false, "SERVICE_OWNER", t0 + msToNs(6000)) == HeartbeatLease::Result::OutOfOrder);
    CHECK_EQ(lease.acceptedCount(), 3LL);
}

TEST_CASE(lease_legacy_session_allows_missing_session_id) {
    HeartbeatLease lease;
    const int64_t t0 = msToNs(4000000);
    const std::string generated = lease.beginSession("", 45000, t0);
    CHECK_TRUE(generated.rfind("legacy-", 0) == 0);
    CHECK_TRUE(lease.legacySession());
    CHECK_TRUE(lease.heartbeat("", 1, false, "SERVICE_OWNER", t0 + msToNs(1000)) == HeartbeatLease::Result::Accepted);
    CHECK_TRUE(lease.heartbeat(generated, 2, false, "SERVICE_OWNER", t0 + msToNs(2000)) == HeartbeatLease::Result::Accepted);
    // legacy 会话仍然拒绝其他 sessionId
    CHECK_TRUE(lease.heartbeat("another-session", 3, false, "SERVICE_OWNER", t0 + msToNs(3000)) == HeartbeatLease::Result::StaleSession);
    CHECK_EQ(lease.acceptedCount(), 2LL);
    CHECK_EQ(lease.rejectedCount(), 1LL);
}

TEST_CASE(lease_clamps_lease_range_and_default) {
    HeartbeatLease lease;
    lease.beginSession("s1", 10, 0);
    CHECK_EQ(lease.leaseMs(), HeartbeatLease::kMinLeaseMs);
    lease.beginSession("s2", 9999999, 0);
    CHECK_EQ(lease.leaseMs(), HeartbeatLease::kMaxLeaseMs);
    lease.beginSession("s3", HeartbeatLease::kDefaultLeaseMs, 0);
    CHECK_EQ(lease.leaseMs(), 45000LL);
    CHECK_EQ(HeartbeatLease::kDefaultLeaseMs, 45000LL);
}

TEST_CASE(lease_end_session_clears_state_and_heartbeat_not_active) {
    HeartbeatLease lease;
    const int64_t t0 = msToNs(5000000);
    lease.beginSession("session-end", 45000, t0);
    CHECK_TRUE(lease.heartbeat("session-end", 1, false, "SERVICE_OWNER", t0 + msToNs(1000)) == HeartbeatLease::Result::Accepted);
    lease.endSession();
    CHECK_FALSE(lease.active());
    CHECK_TRUE(lease.sessionId().empty());
    CHECK_EQ(lease.leaseMs(), 0LL);
    CHECK_EQ(lease.remainingMs(t0 + msToNs(2000)), 0LL);
    CHECK_FALSE(lease.expired(t0 + msToNs(999999)));
    CHECK_EQ(lease.lastHeartbeatAgeMs(t0 + msToNs(2000)), -1LL);
    CHECK_TRUE(lease.heartbeat("session-end", 2, false, "SERVICE_OWNER", t0 + msToNs(3000)) == HeartbeatLease::Result::NotActive);
    CHECK_EQ(lease.acceptedCount(), 1LL);
    CHECK_EQ(lease.rejectedCount(), 0LL);
}

TEST_CASE(lease_timeout_is_exact_at_boundary) {
    HeartbeatLease lease;
    const int64_t t0 = msToNs(6000000);
    lease.beginSession("session-timeout", 45000, t0);
    CHECK_FALSE(lease.expired(t0));
    CHECK_FALSE(lease.expired(t0 + msToNs(44999)));
    CHECK_FALSE(lease.expired(t0 + msToNs(45000)));
    CHECK_TRUE(lease.expired(t0 + msToNs(45001)));
    CHECK_EQ(lease.remainingMs(t0 + msToNs(45001)), 0LL);
    // 心跳刷新后重新计时
    CHECK_TRUE(lease.heartbeat("session-timeout", 1, false, "SERVICE_OWNER", t0 + msToNs(30000)) == HeartbeatLease::Result::Accepted);
    CHECK_FALSE(lease.expired(t0 + msToNs(70000)));
    CHECK_TRUE(lease.expired(t0 + msToNs(75001)));
}

TEST_CASE(boottime_clock_is_available_and_monotonic) {
    const int64_t a = boottimeNs();
    const int64_t b = boottimeNs();
    CHECK_TRUE(a > 0);
    CHECK_TRUE(b >= a);
    // 跨休眠计时使用的 BOOTTIME 与 MONOTONIC 均为有效时钟
    CHECK_TRUE(nowNs() > 0);
}

int main() {
    return jbtest::runAll();
}
