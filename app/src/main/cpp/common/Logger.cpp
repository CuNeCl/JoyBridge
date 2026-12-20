#include "Logger.h"

#include <cstdio>
#include <ctime>

#include "Time.h"

namespace joybridge {

const char* logLevelName(LogLevel level) {
    switch (level) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info: return "INFO";
        case LogLevel::Warn: return "WARN";
        case LogLevel::Error: return "ERROR";
    }
    return "INFO";
}

Logger& Logger::instance() {
    static Logger logger;
    return logger;
}

void Logger::setStderrEnabled(bool enabled) {
    std::lock_guard<std::mutex> lock(mutex_);
    stderrEnabled_ = enabled;
}

void Logger::setMinLevel(LogLevel level) {
    std::lock_guard<std::mutex> lock(mutex_);
    minLevel_ = level;
}

void Logger::log(LogLevel level, const std::string& module, const std::string& message) {
    LogEntry entry;
    entry.timestampNs = realtimeNs();
    entry.level = level;
    entry.module = module;
    entry.message = message;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (static_cast<int>(level) < static_cast<int>(minLevel_)) {
            return;
        }
        entries_.push_back(entry);
        while (entries_.size() > maxEntries_) {
            entries_.pop_front();
        }
        if (stderrEnabled_) {
            const std::string line = formatEntry(entry);
            std::fprintf(stderr, "%s\n", line.c_str());
        }
    }
}

std::string Logger::formatEntry(const LogEntry& entry) const {
    const time_t seconds = static_cast<time_t>(entry.timestampNs / 1000000000LL);
    const long millis = static_cast<long>((entry.timestampNs % 1000000000LL) / 1000000LL);
    struct tm tmBuf {};
    localtime_r(&seconds, &tmBuf);
    char timeBuf[32];
    strftime(timeBuf, sizeof(timeBuf), "%H:%M:%S", &tmBuf);
    char line[1024];
    std::snprintf(line, sizeof(line), "%s.%03ld %-5s [%s] %s",
                  timeBuf, millis, logLevelName(entry.level), entry.module.c_str(), entry.message.c_str());
    return std::string(line);
}

std::vector<LogEntry> Logger::recent(size_t limit) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<LogEntry> out;
    if (limit == 0 || limit > entries_.size()) {
        limit = entries_.size();
    }
    out.reserve(limit);
    auto it = entries_.end() - static_cast<std::ptrdiff_t>(limit);
    for (; it != entries_.end(); ++it) {
        out.push_back(*it);
    }
    return out;
}

}  // namespace joybridge
