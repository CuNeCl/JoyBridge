#pragma once

#include <cstdint>
#include <ctime>

namespace joybridge {

// 单调时钟（纳秒），用于输入节流、长按/速度计算等不跨深度休眠的短周期计时。
inline int64_t nowNs() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

// 启动时间时钟（纳秒，包含深度休眠/suspend 时间），用于心跳租约、Daemon 运行时长等
// 需要跨待机统计的后台可靠性计时。Android/Linux 均支持 CLOCK_BOOTTIME（API 21+）。
inline int64_t boottimeNs() {
    struct timespec ts {};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

inline int64_t realtimeNs() {
    struct timespec ts {};
    clock_gettime(CLOCK_REALTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

}  // namespace joybridge
