#pragma once

#include <string>
#include <functional>
#include <mutex>

namespace cms {

enum class LogLevel { Debug, Info, Warn, Error };

using LogSink = std::function<void(LogLevel, const std::string&)>;

void SetLogFile(const std::string& path);
void SetLogSink(LogSink sink);
void LogWrite(LogLevel level, const char* fmt, ...);

#define CMS_DEBUG(...) ::cms::LogWrite(::cms::LogLevel::Debug, __VA_ARGS__)
#define CMS_INFO(...)  ::cms::LogWrite(::cms::LogLevel::Info, __VA_ARGS__)
#define CMS_WARN(...)  ::cms::LogWrite(::cms::LogLevel::Warn, __VA_ARGS__)
#define CMS_ERROR(...) ::cms::LogWrite(::cms::LogLevel::Error, __VA_ARGS__)

}  // namespace cms
