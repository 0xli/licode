#pragma once

namespace rtc {

enum LoggingSeverity { LS_ERROR };

class LogMessage {
 public:
  static void ConfigureLogging(const char* /*params*/) {}
  static void LogToDebug(LoggingSeverity /*min_sev*/) {}
  static void SetLogToStderr(bool /*log_to_stderr*/) {}
};

}  // namespace rtc
