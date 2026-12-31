/**
 * @file IPPHttp.h
 * @brief The part of HTTP/1.1 which is needed to transport IPP
 */
#pragma once

#include <Arduino.h>
#include <Client.h>
#include <string.h>

#include "IPPCodec.h"
#include "IPPLogger.h"

/// Size of the receive buffer and of the send buffer of a connection
#ifndef TINYIPP_BUFFER_SIZE
#define TINYIPP_BUFFER_SIZE 512
#endif

/// Information from the header of a request or response
struct IPPHttpHeader {
  String method;        ///< requests only
  String path;          ///< requests only
  int status = 0;       ///< responses only
  bool http10 = false;  ///< HTTP/1.0
  bool chunked = false;
  bool hasLength = false;
  uint32_t length = 0;
  bool close = false;
  bool keepAlive = false;
  bool expectContinue = false;
  String host;
  String contentType;
  String contentEncoding;

  bool isKeepAlive() const { return http10 ? keepAlive && !close : !close; }
};

/// Buffered input of a connection: reads the header and then the body
class IPPHttpInput : public IPPSource {
 public:
  enum class Body : uint8_t { None, Length, Chunked, UntilClose, Failed };

  explicit IPPHttpInput(Client& client) : client_(client) {}

  /// Maximum time to wait for the next bytes
  void setTimeout(uint32_t ms) { timeout_ = ms; }

  /// Forgets all buffered data: used for a new connection
  void reset() {
    pos_ = len_ = 0;
    body_ = Body::None;
  }

  /// true if there is something to read
  bool hasData() { return pos_ < len_ || client_.available() > 0; }

  bool readRequest(IPPHttpHeader& header) {
    header = IPPHttpHeader();
    String line;
    startHeader();
    // empty lines before a request are to be ignored
    for (int j = 0; j < 3 && line.length() == 0; j++)
      if (!readLine(line)) return false;
    int first = line.indexOf(' ');
    int second = first < 0 ? -1 : line.indexOf(' ', first + 1);
    if (first <= 0 || second < 0 || line.indexOf("HTTP/1.", second) < 0)
      return false;
    header.method = line.substring(0, first);
    header.path = line.substring(first + 1, second);
    header.http10 = line.endsWith("HTTP/1.0");
    return readFields(header);
  }

  bool readResponse(IPPHttpHeader& header) {
    header = IPPHttpHeader();
    String line;
    startHeader();
    if (!readLine(line) || !line.startsWith("HTTP/1.")) return false;
    header.http10 = line.startsWith("HTTP/1.0");
    int space = line.indexOf(' ');
    if (space < 0) return false;
    header.status = static_cast<int>(line.substring(space + 1).toInt());
    return header.status >= 100 && readFields(header);
  }

  /// Defines how the end of the body is determined
  void beginBody(Body body, uint32_t length = 0) {
    body_ = body;
    remaining_ = body == Body::Length ? length : 0;
    firstChunk_ = true;
    if (body == Body::Length && length == 0) body_ = Body::None;
  }

  /// Reads the body: returns 0 at the end and -1 on error
  int readData(uint8_t* data, size_t len) override {
    if (len == 0 || body_ == Body::None) return 0;
    if (body_ == Body::Failed) return -1;
    if (body_ == Body::Chunked && remaining_ == 0) {
      int rc = nextChunk();
      if (rc <= 0) return rc;
    }
    if (pos_ >= len_ && !fill()) {
      if (body_ == Body::UntilClose && closed_) {
        body_ = Body::None;
        return 0;
      }
      return failBody();
    }
    size_t n = len_ - pos_;
    if (n > len) n = len;
    if (body_ != Body::UntilClose) {
      if (n > remaining_) n = remaining_;
      remaining_ -= static_cast<uint32_t>(n);
      if (remaining_ == 0 && body_ == Body::Length) body_ = Body::None;
    }
    memcpy(data, buffer_ + pos_, n);
    pos_ += n;
    return static_cast<int>(n);
  }

  /// Skips the rest of the body: false if the connection was lost
  bool drain() {
    uint8_t skipped[64];
    int n;
    do {
      n = readData(skipped, sizeof(skipped));
    } while (n > 0);
    return n == 0;
  }

  /// true if reading the body has failed
  bool isFailed() const { return body_ == Body::Failed; }

 private:
  static constexpr size_t maxLine = 512;
  static constexpr int maxFields = 64;

  Client& client_;
  uint32_t timeout_ = 5000;
  uint8_t buffer_[TINYIPP_BUFFER_SIZE];
  size_t pos_ = 0;
  size_t len_ = 0;
  Body body_ = Body::None;
  uint32_t remaining_ = 0;
  bool firstChunk_ = true;
  bool closed_ = false;
  bool limitHeader_ = false;
  uint32_t headerStart_ = 0;

  int failBody() {
    body_ = Body::Failed;
    ippLogError("receiving has failed:",
                closed_ ? "connection closed" : "timeout or invalid data");
    return -1;
  }

  /// The complete header must arrive in time, not only the next byte
  void startHeader() {
    headerStart_ = millis();
    limitHeader_ = true;
  }

  bool isHeaderExpired() const {
    return limitHeader_ && millis() - headerStart_ > 2 * timeout_;
  }

  /// Waits for data and fills the empty buffer
  bool fill() {
    pos_ = len_ = 0;
    closed_ = false;
    uint32_t start = millis();
    while (true) {
      int available = client_.available();
      if (available > 0) {
        size_t max = static_cast<size_t>(available);
        if (max > sizeof(buffer_)) max = sizeof(buffer_);
        int n = client_.read(buffer_, max);
        if (n > 0) {
          len_ = static_cast<size_t>(n);
          return true;
        }
      }
      if (!client_.connected()) {
        closed_ = true;
        return false;
      }
      if (millis() - start >= timeout_ || isHeaderExpired()) return false;
      delay(1);
    }
  }

  /// Reads a line. The end of a line that is too long is ignored.
  bool readLine(String& line) {
    line = "";
    size_t skipped = 0;
    while (true) {
      if (isHeaderExpired()) return false;
      if (pos_ >= len_ && !fill()) return false;
      char c = static_cast<char>(buffer_[pos_++]);
      if (c == '\n') return true;
      if (c == '\r' || c == 0) continue;
      if (line.length() < maxLine) {
        line += c;
      } else if (++skipped > 8192) {
        return false;
      }
    }
  }

  static bool containsToken(String value, const char* token) {
    value.toLowerCase();
    return value.indexOf(token) >= 0;
  }

  bool readFields(IPPHttpHeader& header) {
    String line;
    for (int count = 0; count < maxFields; count++) {
      if (!readLine(line)) return false;
      if (line.length() == 0) {
        limitHeader_ = false;
        return true;
      }
      int colon = line.indexOf(':');
      if (colon <= 0) return false;
      String name = line.substring(0, colon);
      String value = line.substring(colon + 1);
      value.trim();
      if (name.equalsIgnoreCase("Content-Length")) {
        if (!parseNumber(value, 10, header.length)) return false;
        header.hasLength = true;
      } else if (name.equalsIgnoreCase("Transfer-Encoding")) {
        header.chunked = containsToken(value, "chunked");
      } else if (name.equalsIgnoreCase("Connection")) {
        if (containsToken(value, "close")) header.close = true;
        if (containsToken(value, "keep-alive")) header.keepAlive = true;
      } else if (name.equalsIgnoreCase("Expect")) {
        header.expectContinue = containsToken(value, "100-continue");
      } else if (name.equalsIgnoreCase("Host")) {
        header.host = value;
      } else if (name.equalsIgnoreCase("Content-Type")) {
        header.contentType = value;
      } else if (name.equalsIgnoreCase("Content-Encoding")) {
        header.contentEncoding = value;
      }
    }
    return false;
  }

  /// Strict conversion: the complete text must be a number below 2^32
  static bool parseNumber(const String& text, uint32_t base, uint32_t& result) {
    result = 0;
    if (text.length() == 0) return false;
    for (size_t j = 0; j < text.length(); j++) {
      char c = text[j];
      uint32_t digit;
      if (c >= '0' && c <= '9') {
        digit = static_cast<uint32_t>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        digit = static_cast<uint32_t>(c - 'a') + 10;
      } else if (c >= 'A' && c <= 'F') {
        digit = static_cast<uint32_t>(c - 'A') + 10;
      } else {
        return false;
      }
      if (digit >= base || result > (0xFFFFFFFFUL - digit) / base) return false;
      result = result * base + digit;
    }
    return true;
  }

  /// Reads the size of the next chunk: returns 1 if there is one, 0 at the end
  int nextChunk() {
    String line;
    if (!firstChunk_ && (!readLine(line) || line.length() != 0))
      return failBody();
    firstChunk_ = false;
    if (!readLine(line)) return failBody();
    int extension = line.indexOf(';');
    if (extension >= 0) line = line.substring(0, extension);
    line.trim();
    if (!parseNumber(line, 16, remaining_)) return failBody();
    if (remaining_ > 0) return 1;
    // trailer
    for (int count = 0; count < maxFields; count++) {
      if (!readLine(line)) return failBody();
      if (line.length() == 0) {
        body_ = Body::None;
        return 0;
      }
    }
    return failBody();
  }
};

/// Buffered output of a connection, optionally with chunked encoding
class IPPHttpOutput : public Print {
 public:
  explicit IPPHttpOutput(Client& client) : client_(client) {}

  void setTimeout(uint32_t ms) { timeout_ = ms; }

  /// Starts a new message
  void reset() {
    len_ = 0;
    chunked_ = false;
    ok_ = true;
  }

  size_t write(uint8_t value) override { return write(&value, 1); }

  size_t write(const uint8_t* data, size_t size) override {
    size_t open = size;
    while (open > 0 && ok_) {
      size_t n = TINYIPP_BUFFER_SIZE - len_;
      if (n > open) n = open;
      memcpy(buffer_ + headroom + len_, data, n);
      len_ += n;
      data += n;
      open -= n;
      if (len_ == TINYIPP_BUFFER_SIZE) send();
    }
    return ok_ ? size : 0;
  }
  using Print::write;

  /// Everything that follows is sent with chunked encoding
  void beginChunked() {
    send();
    chunked_ = true;
  }

  /// Sends the open data. Returns false if the message was not sent completely.
  bool finish() {
    send();
    if (chunked_) {
      sendAll(reinterpret_cast<const uint8_t*>("0\r\n\r\n"), 5);
      chunked_ = false;
    }
    return ok_;
  }

  bool isOk() const { return ok_; }

 private:
  // space for the chunk size: 4 digits and the end of line
  static constexpr size_t headroom = 6;
  static_assert(TINYIPP_BUFFER_SIZE >= 64 && TINYIPP_BUFFER_SIZE <= 0xFFFF,
                "TINYIPP_BUFFER_SIZE must be between 64 and 65535");

  Client& client_;
  uint32_t timeout_ = 5000;
  uint8_t buffer_[headroom + TINYIPP_BUFFER_SIZE + 2];
  size_t len_ = 0;
  bool chunked_ = false;
  bool ok_ = true;

  void send() {
    if (len_ == 0) return;
    if (chunked_) {
      // in one piece: small packets would be slow
      static const char digits[] = "0123456789ABCDEF";
      for (int j = 0; j < 4; j++)
        buffer_[j] = static_cast<uint8_t>(digits[(len_ >> (12 - 4 * j)) & 0xF]);
      buffer_[4] = '\r';
      buffer_[5] = '\n';
      buffer_[headroom + len_] = '\r';
      buffer_[headroom + len_ + 1] = '\n';
      sendAll(buffer_, headroom + len_ + 2);
    } else {
      sendAll(buffer_ + headroom, len_);
    }
    len_ = 0;
  }

  /// The clients may write only a part of the data
  void sendAll(const uint8_t* data, size_t len) {
    uint32_t start = millis();
    while (ok_ && len > 0) {
      size_t n = client_.write(data, len);
      // some implementations return -1 as size_t
      if (n > 0 && n <= len) {
        data += n;
        len -= n;
        start = millis();
      } else if (!client_.connected() || millis() - start >= timeout_) {
        ok_ = false;
        ippLogError("sending has failed");
      } else {
        delay(1);
      }
    }
  }
};
