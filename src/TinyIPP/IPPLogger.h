/**
 * @file IPPLogger.h
 * @brief Optional logging of the library
 */
#pragma once

#include <Arduino.h>

/**
 * @brief Writes log messages to a Print. Nothing is logged before begin().
 *
 * - Error: something has failed, e.g. a job was aborted or a connection was lost
 * - Warn: the server has rejected the request of a client
 * - Info: progress of the jobs
 * - Debug: connections and requests
 *
 * @code
 * IPPLogger::instance().begin(Serial, IPPLogger::Debug);
 * @endcode
 */
class IPPLogger {
 public:
  enum Level : uint8_t { None, Error, Warn, Info, Debug };

  /// The one logger of the library
  static IPPLogger& instance() {
    static IPPLogger logger;
    return logger;
  }

  void begin(Print& out, Level level = Info) {
    out_ = &out;
    level_ = level;
  }

  void end() { out_ = nullptr; }

  void log(Level level, const char* message, const char* detail = nullptr) {
    if (out_ == nullptr || level == None || level > level_) return;
    static const char codes[] = "-EWID";
    out_->print("IPP ");
    out_->print(codes[level]);
    out_->print(": ");
    out_->print(message);
    if (detail != nullptr) {
      out_->print(' ');
      out_->print(detail);
    }
    out_->println();
  }

 private:
  Print* out_ = nullptr;
  Level level_ = None;
};

inline void ippLogError(const char* msg, const char* detail = nullptr) {
  IPPLogger::instance().log(IPPLogger::Error, msg, detail);
}
inline void ippLogWarn(const char* msg, const char* detail = nullptr) {
  IPPLogger::instance().log(IPPLogger::Warn, msg, detail);
}
inline void ippLogInfo(const char* msg, const char* detail = nullptr) {
  IPPLogger::instance().log(IPPLogger::Info, msg, detail);
}
inline void ippLogDebug(const char* msg, const char* detail = nullptr) {
  IPPLogger::instance().log(IPPLogger::Debug, msg, detail);
}
