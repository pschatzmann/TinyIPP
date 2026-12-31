/**
 * @file IPPTypes.h
 * @brief Constants of the Internet Printing Protocol (RFC 8010, RFC 8011, PWG 5100.x)
 */
#pragma once

#include <stdint.h>

/// Version of the library
#define TINYIPP_VERSION "0.1.0"

/// Default TCP port of IPP
constexpr uint16_t IPP_DEFAULT_PORT = 631;

/**
 * @brief Names of the usual document formats: see
 * https://github.com/pschatzmann/TinyIPP/wiki/Document-formats
 *
 * These are just texts, so any other mime type can be used as well.
 */
namespace IPPFormat {
constexpr const char* Text = "text/plain";
constexpr const char* PwgRaster = "image/pwg-raster";
constexpr const char* Urf = "image/urf";
constexpr const char* Jpeg = "image/jpeg";
constexpr const char* Png = "image/png";
constexpr const char* Pdf = "application/pdf";
constexpr const char* PostScript = "application/postscript";
constexpr const char* Pcl = "application/vnd.hp-PCL";
constexpr const char* PclXl = "application/vnd.hp-PCLXL";
constexpr const char* Pclm = "application/PCLm";
constexpr const char* OpenXps = "application/oxps";
/// Any data, e.g. the native commands of a printer
constexpr const char* OctetStream = "application/octet-stream";
}  // namespace IPPFormat

/// Delimiter and value tags of the IPP encoding
enum class IPPTag : uint8_t {
  // groups
  Operation = 0x01,
  Job = 0x02,
  End = 0x03,
  Printer = 0x04,
  UnsupportedGroup = 0x05,
  // out of band values
  Unsupported = 0x10,
  Unknown = 0x12,
  NoValue = 0x13,
  // values
  Integer = 0x21,
  Bool = 0x22,
  Enum = 0x23,
  OctetString = 0x30,
  DateTime = 0x31,
  Resolution = 0x32,
  Range = 0x33,
  BeginCollection = 0x34,
  TextWithLanguage = 0x35,
  NameWithLanguage = 0x36,
  EndCollection = 0x37,
  Text = 0x41,
  Name = 0x42,
  Keyword = 0x44,
  Uri = 0x45,
  UriScheme = 0x46,
  Charset = 0x47,
  Language = 0x48,
  MimeType = 0x49,
  MemberName = 0x4A,
};

/// Operation codes
enum class IPPOperation : uint16_t {
  PrintJob = 0x0002,
  PrintUri = 0x0003,
  ValidateJob = 0x0004,
  CreateJob = 0x0005,
  SendDocument = 0x0006,
  SendUri = 0x0007,
  CancelJob = 0x0008,
  GetJobAttributes = 0x0009,
  GetJobs = 0x000A,
  GetPrinterAttributes = 0x000B,
  CancelMyJobs = 0x0039,
  CloseJob = 0x003B,
  IdentifyPrinter = 0x003C,
};

/// Status codes
enum class IPPStatus : uint16_t {
  Ok = 0x0000,
  OkIgnoredOrSubstituted = 0x0001,
  OkConflicting = 0x0002,
  BadRequest = 0x0400,
  Forbidden = 0x0401,
  NotAuthenticated = 0x0402,
  NotAuthorized = 0x0403,
  NotPossible = 0x0404,
  Timeout = 0x0405,
  NotFound = 0x0406,
  Gone = 0x0407,
  RequestEntityTooLarge = 0x0408,
  RequestValueTooLong = 0x0409,
  DocumentFormatNotSupported = 0x040A,
  AttributesOrValuesNotSupported = 0x040B,
  UriSchemeNotSupported = 0x040C,
  CharsetNotSupported = 0x040D,
  ConflictingAttributes = 0x040E,
  CompressionNotSupported = 0x040F,
  DocumentFormatError = 0x0411,
  InternalError = 0x0500,
  OperationNotSupported = 0x0501,
  ServiceUnavailable = 0x0502,
  VersionNotSupported = 0x0503,
  DeviceError = 0x0504,
  TemporaryError = 0x0505,
  NotAcceptingJobs = 0x0506,
  Busy = 0x0507,
  JobCanceled = 0x0508,
  MultipleDocumentsNotSupported = 0x0509,
  TooManyJobs = 0x050B,
};

/// true for the successful-xxx status codes
inline bool ippIsSuccess(IPPStatus status) {
  return static_cast<uint16_t>(status) < 0x0100;
}

/// Standard keyword for the status code
inline const char* ippStatusText(IPPStatus status) {
  switch (status) {
    case IPPStatus::Ok: return "successful-ok";
    case IPPStatus::OkIgnoredOrSubstituted:
      return "successful-ok-ignored-or-substituted-attributes";
    case IPPStatus::OkConflicting: return "successful-ok-conflicting-attributes";
    case IPPStatus::BadRequest: return "client-error-bad-request";
    case IPPStatus::Forbidden: return "client-error-forbidden";
    case IPPStatus::NotAuthenticated: return "client-error-not-authenticated";
    case IPPStatus::NotAuthorized: return "client-error-not-authorized";
    case IPPStatus::NotPossible: return "client-error-not-possible";
    case IPPStatus::Timeout: return "client-error-timeout";
    case IPPStatus::NotFound: return "client-error-not-found";
    case IPPStatus::Gone: return "client-error-gone";
    case IPPStatus::RequestEntityTooLarge:
      return "client-error-request-entity-too-large";
    case IPPStatus::RequestValueTooLong:
      return "client-error-request-value-too-long";
    case IPPStatus::DocumentFormatNotSupported:
      return "client-error-document-format-not-supported";
    case IPPStatus::AttributesOrValuesNotSupported:
      return "client-error-attributes-or-values-not-supported";
    case IPPStatus::UriSchemeNotSupported:
      return "client-error-uri-scheme-not-supported";
    case IPPStatus::CharsetNotSupported:
      return "client-error-charset-not-supported";
    case IPPStatus::ConflictingAttributes:
      return "client-error-conflicting-attributes";
    case IPPStatus::CompressionNotSupported:
      return "client-error-compression-not-supported";
    case IPPStatus::DocumentFormatError:
      return "client-error-document-format-error";
    case IPPStatus::InternalError: return "server-error-internal-error";
    case IPPStatus::OperationNotSupported:
      return "server-error-operation-not-supported";
    case IPPStatus::ServiceUnavailable:
      return "server-error-service-unavailable";
    case IPPStatus::VersionNotSupported:
      return "server-error-version-not-supported";
    case IPPStatus::DeviceError: return "server-error-device-error";
    case IPPStatus::TemporaryError: return "server-error-temporary-error";
    case IPPStatus::NotAcceptingJobs: return "server-error-not-accepting-jobs";
    case IPPStatus::Busy: return "server-error-busy";
    case IPPStatus::JobCanceled: return "server-error-job-canceled";
    case IPPStatus::MultipleDocumentsNotSupported:
      return "server-error-multiple-document-jobs-not-supported";
    case IPPStatus::TooManyJobs: return "server-error-too-many-jobs";
  }
  return "unknown-status";
}

/// Values of job-state
enum class IPPJobState : uint8_t {
  Pending = 3,
  Held = 4,
  Processing = 5,
  Stopped = 6,
  Canceled = 7,
  Aborted = 8,
  Completed = 9,
};

/// true if the job has reached a final state
inline bool ippIsFinal(IPPJobState state) {
  return static_cast<uint8_t>(state) >= static_cast<uint8_t>(IPPJobState::Canceled);
}

/// Readable text for the job state
inline const char* ippJobStateText(IPPJobState state) {
  switch (state) {
    case IPPJobState::Pending: return "pending";
    case IPPJobState::Held: return "held";
    case IPPJobState::Processing: return "processing";
    case IPPJobState::Stopped: return "stopped";
    case IPPJobState::Canceled: return "canceled";
    case IPPJobState::Aborted: return "aborted";
    case IPPJobState::Completed: return "completed";
  }
  return "unknown";
}

/// Values of printer-state
enum class IPPPrinterState : uint8_t {
  Idle = 3,
  Processing = 4,
  Stopped = 5,
};
