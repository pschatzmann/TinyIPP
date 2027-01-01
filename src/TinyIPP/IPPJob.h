/**
 * @file IPPJob.h
 * @brief Print job of the server
 */
#pragma once

#include <stdlib.h>

#include "IPPMessage.h"

/// Paper size in 1/100 mm
struct IPPMediaSize {
  int32_t x = 0;
  int32_t y = 0;

  /// false if the size is not known
  explicit operator bool() const { return x > 0 && y > 0; }

  /// Determines the size from PWG names like iso_a4_210x297mm
  static IPPMediaSize parse(const String& name) {
    IPPMediaSize result;
    int start = name.lastIndexOf('_') + 1;
    int separator = name.indexOf('x', start);
    if (separator < 0) return result;
    double factor = name.endsWith("in") ? 2540.0 : 100.0;
    // atof() stops at the first character which is not part of the number
    result.x = static_cast<int32_t>(atof(name.c_str() + start) * factor + 0.5);
    result.y =
        static_cast<int32_t>(atof(name.c_str() + separator + 1) * factor + 0.5);
    return result;
  }
};

/// A print job which was received by the IPPServer
template <class Allocator = IPPAllocatorPSRAM<>>
struct IPPJobT {
  int32_t id = 0;
  String name;
  String user;
  /// mime type, e.g. "application/pdf"
  String format;
  String documentName;
  IPPJobState state = IPPJobState::Pending;
  /// keyword for job-state-reasons
  String reason = "none";
  /// number of bytes received
  uint32_t size = 0;
  /// optional: set this to report the number of the printed pages
  int32_t impressions = 0;
  /// times in seconds since the start of the printer: 0 if not reached yet
  uint32_t createdAt = 0;
  uint32_t processingAt = 0;
  uint32_t completedAt = 0;
  /// Requested options, e.g. copies, media, sides. Removed when the job is final.
  IPPGroupT<Allocator> options{IPPTag::Job};

  /// Number of requested copies
  int32_t copies() const { return options.getInt("copies", 1); }
  /// Requested option as text or an empty string, e.g. option("sides")
  String option(const char* optionName) const {
    return options.getString(optionName);
  }
  bool isFinal() const { return ippIsFinal(state); }

 private:
  template <class>
  friend class IPPServerT;
  bool open = false;     // waits for (more) documents
  bool started = false;  // onJobStart was called
  bool ended = false;    // onJobEnd was called
  int documents = 0;
  uint32_t lastActivity = 0;  // in seconds
};
using IPPJob = IPPJobT<>;
