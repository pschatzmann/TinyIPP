/**
 * @file IPPJob.h
 * @brief Print job of the server
 */
#pragma once

#include "IPPMessage.h"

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
