/**
 * @file IPPCodec.h
 * @brief Binary encoding and decoding of IPP messages (RFC 8010)
 */
#pragma once

#include "IPPMessage.h"

/// Counts the bytes, so that we know the length before we send
class IPPCountingPrint : public Print {
 public:
  size_t write(uint8_t) override {
    count_++;
    return 1;
  }
  size_t write(const uint8_t*, size_t size) override {
    count_ += size;
    return size;
  }
  size_t count() const { return count_; }

 private:
  size_t count_ = 0;
};

/**
 * @brief Encodes a message to a Print, one attribute at a time: the message
 * does not need to be in memory.
 */
class IPPWriter {
 public:
  explicit IPPWriter(Print& out) : out_(out) {}

  void header(uint8_t major, uint8_t minor, uint16_t code, int32_t requestId) {
    out_.write(major);
    out_.write(minor);
    number16(code);
    number16(static_cast<uint16_t>(static_cast<uint32_t>(requestId) >> 16));
    number16(static_cast<uint16_t>(requestId));
  }

  void group(IPPTag tag) { out_.write(static_cast<uint8_t>(tag)); }

  template <class Allocator>
  void attribute(const IPPAttributeT<Allocator>& attribute) {
    bool first = true;
    for (const IPPValueT<Allocator>& v : attribute.values) {
      value(first ? attribute.name.c_str() : "", v);
      first = false;
    }
  }

  void end() { group(IPPTag::End); }

  template <class Allocator>
  void message(const IPPMessageT<Allocator>& msg) {
    header(msg.versionMajor, msg.versionMinor, msg.code, msg.requestId);
    for (const IPPGroupT<Allocator>& g : msg.groups) {
      group(g.tag);
      for (const IPPAttributeT<Allocator>& a : g.attributes) attribute(a);
    }
    end();
  }

 private:
  Print& out_;

  void number16(uint16_t value) {
    out_.write(static_cast<uint8_t>(value >> 8));
    out_.write(static_cast<uint8_t>(value & 0xFF));
  }

  void bytes(const uint8_t* data, size_t len) {
    number16(static_cast<uint16_t>(len));
    if (len > 0) out_.write(data, len);
  }

  void field(IPPTag tag, const char* name, const uint8_t* data, size_t len) {
    out_.write(static_cast<uint8_t>(tag));
    bytes(reinterpret_cast<const uint8_t*>(name), limit(strlen(name)));
    bytes(data, limit(len));
  }

  static size_t limit(size_t len) { return len > 0x7FFF ? 0x7FFF : len; }

  template <class Allocator>
  void value(const char* name, const IPPValueT<Allocator>& v) {
    if (v.tag != IPPTag::BeginCollection) {
      field(v.tag, name, v.data.data(), v.data.size());
      return;
    }
    field(IPPTag::BeginCollection, name, nullptr, 0);
    for (const IPPAttributeT<Allocator>& member : v.members) {
      field(IPPTag::MemberName, "",
            reinterpret_cast<const uint8_t*>(member.name.c_str()),
            member.name.length());
      for (const IPPValueT<Allocator>& mv : member.values) value("", mv);
    }
    field(IPPTag::EndCollection, "", nullptr, 0);
  }
};

/// Source of the bytes which are decoded by the IPPReader
class IPPSource {
 public:
  virtual ~IPPSource() = default;
  /// Reads up to len bytes: returns 0 at the end and -1 on error
  virtual int readData(uint8_t* data, size_t len) = 0;
};

/// Decodes from memory
class IPPMemorySource : public IPPSource {
 public:
  IPPMemorySource(const uint8_t* data, size_t len) : data_(data), len_(len) {}
  int readData(uint8_t* data, size_t len) override {
    size_t n = len_ - pos_ < len ? len_ - pos_ : len;
    if (n > 0) memcpy(data, data_ + pos_, n);
    pos_ += n;
    return static_cast<int>(n);
  }

 private:
  const uint8_t* data_;
  size_t len_;
  size_t pos_ = 0;
};

/**
 * @brief Decodes a message. It stops after the end tag, so that the document
 * data can be read from the same source.
 */
class IPPReader {
 public:
  enum class Result : uint8_t {
    Ok,
    Truncated,  ///< the data ended or the connection was lost
    Malformed,  ///< this is not valid IPP
    TooLarge,   ///< more than the allowed number of bytes
  };

  /**
   * @param source where the bytes are read from
   * @param maxBytes limit for the memory which is used by the attributes
   */
  explicit IPPReader(IPPSource& source, size_t maxBytes = 16384)
      : source_(source), budget_(maxBytes) {}

  template <class Allocator>
  Result read(IPPMessageT<Allocator>& msg) {
    msg.clear();
    uint8_t head[8];
    if (!bytes(head, sizeof(head))) return result_;
    msg.versionMajor = head[0];
    msg.versionMinor = head[1];
    msg.code = static_cast<uint16_t>((head[2] << 8) | head[3]);
    msg.requestId = static_cast<int32_t>(
        (static_cast<uint32_t>(head[4]) << 24) |
        (static_cast<uint32_t>(head[5]) << 16) |
        (static_cast<uint32_t>(head[6]) << 8) | static_cast<uint32_t>(head[7]));

    while (true) {
      uint8_t tag = 0;
      if (!bytes(&tag, 1)) return result_;
      if (tag == static_cast<uint8_t>(IPPTag::End)) return Result::Ok;
      if (tag < 0x10) {
        if (tag == 0) return Result::Malformed;
        if (!spend(sizeof(IPPGroupT<Allocator>))) return result_;
        msg.addGroup(static_cast<IPPTag>(tag));
        continue;
      }
      if (msg.groups.empty()) return Result::Malformed;
      auto& attributes = msg.groups.back().attributes;
      String name;
      if (!text(name)) return result_;
      if (name.length() > 0) {
        if (!spend(sizeof(IPPAttributeT<Allocator>))) return result_;
        attributes.push_back(IPPAttributeT<Allocator>(name.c_str()));
      } else if (attributes.empty()) {
        return Result::Malformed;
      }
      if (!value(static_cast<IPPTag>(tag), attributes.back(), 0)) return result_;
    }
  }

 private:
  static constexpr int maxDepth = 6;
  IPPSource& source_;
  size_t budget_;
  Result result_ = Result::Ok;

  bool fail(Result result) {
    result_ = result;
    return false;
  }

  bool spend(size_t count) {
    if (count > budget_) return fail(Result::TooLarge);
    budget_ -= count;
    return true;
  }

  bool bytes(uint8_t* data, size_t len) {
    while (len > 0) {
      int n = source_.readData(data, len);
      if (n <= 0) return fail(Result::Truncated);
      data += n;
      len -= static_cast<size_t>(n);
    }
    return true;
  }

  bool length(size_t& len) {
    uint8_t raw[2];
    if (!bytes(raw, 2)) return false;
    len = (static_cast<size_t>(raw[0]) << 8) | raw[1];
    // the lengths are signed 16 bit numbers
    if (len > 0x7FFF) return fail(Result::Malformed);
    return spend(len);
  }

  bool text(String& result) {
    size_t len = 0;
    if (!length(len)) return false;
    result.reserve(len);
    while (len > 0) {
      uint8_t buffer[32];
      size_t n = len < sizeof(buffer) ? len : sizeof(buffer);
      if (!bytes(buffer, n)) return false;
      for (size_t j = 0; j < n; j++) {
        if (buffer[j] == 0) return fail(Result::Malformed);
        result += static_cast<char>(buffer[j]);
      }
      len -= n;
    }
    return true;
  }

  static bool isValidLength(IPPTag tag, size_t len) {
    switch (tag) {
      case IPPTag::Integer:
      case IPPTag::Enum:
        return len == 4;
      case IPPTag::Bool:
        return len == 1;
      case IPPTag::Range:
        return len == 8;
      case IPPTag::Resolution:
        return len == 9;
      case IPPTag::DateTime:
        return len == 11;
      default:
        return true;
    }
  }

  /// Reads the value of an attribute: the tag and the name have been processed
  template <class Allocator>
  bool value(IPPTag tag, IPPAttributeT<Allocator>& attribute, int depth) {
    if (tag == IPPTag::MemberName || tag == IPPTag::EndCollection)
      return fail(Result::Malformed);
    size_t len = 0;
    if (!length(len) || !spend(sizeof(IPPValueT<Allocator>))) return false;
    if (!isValidLength(tag, len)) return fail(Result::Malformed);
    attribute.values.push_back(IPPValueT<Allocator>(tag));
    IPPValueT<Allocator>& v = attribute.values.back();
    if (len > 0) {
      v.data.resize(len);
      if (!bytes(v.data.data(), len)) return false;
    }
    if (tag != IPPTag::BeginCollection) return true;
    v.data.clear();
    return collection(v, depth + 1);
  }

  template <class Allocator>
  bool collection(IPPValueT<Allocator>& parent, int depth) {
    if (depth > maxDepth) return fail(Result::TooLarge);
    while (true) {
      uint8_t raw = 0;
      if (!bytes(&raw, 1)) return false;
      IPPTag tag = static_cast<IPPTag>(raw);
      if (raw < 0x10) return fail(Result::Malformed);
      String name;
      if (!text(name)) return false;
      if (name.length() > 0) return fail(Result::Malformed);
      if (tag == IPPTag::EndCollection) {
        size_t len = 0;
        if (!length(len)) return false;
        return len == 0 ? true : fail(Result::Malformed);
      }
      if (tag == IPPTag::MemberName) {
        String member;
        if (!text(member) || !spend(sizeof(IPPAttributeT<Allocator>)))
          return false;
        parent.members.push_back(IPPAttributeT<Allocator>(member.c_str()));
        continue;
      }
      if (parent.members.empty()) return fail(Result::Malformed);
      if (!value(tag, parent.members.back(), depth)) return false;
    }
  }
};
