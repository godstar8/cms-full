#include "cms/Log.h"

#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <chrono>
#include <ctime>

namespace cms {
namespace {

std::mutex g_mu;
std::string g_path;
LogSink g_sink;

const char* LevelName(LogLevel l) {
    switch (l) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info: return "INFO";
        case LogLevel::Warn: return "WARN";
        default: return "ERROR";
    }
}

}  // namespace

void SetLogFile(const std::string& path) {
    std::lock_guard<std::mutex> lock(g_mu);
    g_path = path;
}

void SetLogSink(LogSink sink) {
    std::lock_guard<std::mutex> lock(g_mu);
    g_sink = std::move(sink);
}

void LogWrite(LogLevel level, const char* fmt, ...) {
    char body[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);

    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    localtime_s(&tm, &t);
    char line[2300];
    snprintf(line, sizeof(line), "%04d-%02d-%02d %02d:%02d:%02d [%s] %s",
             tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec,
             LevelName(level), body);

    LogSink sink;
    std::string path;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        sink = g_sink;
        path = g_path;
        if (!path.empty()) {
            std::ofstream f(path, std::ios::app);
            if (f) f << line << "\n";
        }
    }
    if (sink) sink(level, line);
    OutputDebugStringA(line);
    OutputDebugStringA("\n");
}

}  // namespace cms
