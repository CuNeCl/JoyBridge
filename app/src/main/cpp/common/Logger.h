#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace joybridge {

enum class LogLevel { Debug = 0, Info = 1, Warn = 2, Error = 3 };

const char* logLevelName(LogLevel level);

struct LogEntry {
    int64_t timestampNs = 0;
    LogLevel level = LogLevel::Info;
    std::string module;
    std::string message;
};

// 进程内日志：既输出到 stderr，也保留环形缓冲供 IPC GET_LOGS 查询。
class Logger {
public:
    static Logger& instance();

    void setStderrEnabled(bool enabled);
    void setMinLevel(LogLevel level);
    void log(LogLevel level, const std::string& module, const std::string& message);

    std::vector<LogEntry> recent(size_t limit) const;
    std::string formatEntry(const LogEntry& entry) const;

private:
    Logger() = default;
    mutable std::mutex mutex_;
    std::deque<LogEntry> entries_;
    size_t maxEntries_ = 600;
    bool stderrEnabled_ = true;
    LogLevel minLevel_ = LogLevel::Info;
};

inline void logDebug(const std::string& module, const std::string& message) {
    Logger::instance().log(LogLevel::Debug, module, message);
}
inline void logInfo(const std::string& module, const std::string& message) {
    Logger::instance().log(LogLevel::Info, module, message);
}
inline void logWarn(const std::string& module, const std::string& message) {
    Logger::instance().log(LogLevel::Warn, module, message);
}
inline void logError(const std::string& module, const std::string& message) {
    Logger::instance().log(LogLevel::Error, module, message);
}

}  // namespace joybridge
