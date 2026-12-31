/**
 * @file IPPMessage.h
 * @brief Values, attributes and messages of IPP
 */
#pragma once

#include <Arduino.h>
#include <string.h>

#include <initializer_list>
#include <vector>

#include "IPPTypes.h"

class IPPAttribute;

/**
 * @brief A single IPP value: the tag and the encoded bytes. Collections have
 * members instead of bytes.
 */
class IPPValue {
 public:
  IPPTag tag = IPPTag::NoValue;
  std::vector<uint8_t> data;
  std::vector<IPPAttribute> members;

  IPPValue() = default;
  explicit IPPValue(IPPTag valueTag) : tag(valueTag) {}
  IPPValue(IPPTag valueTag, const char* text) : tag(valueTag) {
    if (text != nullptr) data.assign(text, text + strlen(text));
  }

  static IPPValue integer(int32_t value, IPPTag tag = IPPTag::Integer) {
    IPPValue result(tag);
    result.addInt(value);
    return result;
  }
  static IPPValue boolean(bool value) {
    IPPValue result(IPPTag::Bool);
    result.data.push_back(value ? 1 : 0);
    return result;
  }
  static IPPValue range(int32_t from, int32_t to) {
    IPPValue result(IPPTag::Range);
    result.addInt(from);
    result.addInt(to);
    return result;
  }
  /// Resolution in dots per inch
  static IPPValue resolution(int32_t x, int32_t y) {
    IPPValue result(IPPTag::Resolution);
    result.addInt(x);
    result.addInt(y);
    result.data.push_back(3);
    return result;
  }
  static IPPValue collection(std::initializer_list<IPPAttribute> list);
  static IPPValue collection(const std::vector<IPPAttribute>& list);

  /// Number for integer and enum; the lower limit for ranges; x for resolutions
  int32_t asInt(int32_t defaultValue = 0) const {
    if (tag == IPPTag::Bool && data.size() == 1) return data[0];
    return hasNumber() ? intAt(0) : defaultValue;
  }

  /// Upper limit for ranges; y for resolutions; otherwise the same as asInt()
  int32_t asUpper(int32_t defaultValue = 0) const {
    if ((tag == IPPTag::Range || tag == IPPTag::Resolution) && data.size() >= 8)
      return intAt(4);
    return asInt(defaultValue);
  }

  bool asBool(bool defaultValue = false) const {
    return tag == IPPTag::Bool && data.size() == 1 ? data[0] != 0 : defaultValue;
  }

  /// Text of the string types. Numbers are converted to a readable text.
  String asString() const {
    String result;
    size_t start = 0;
    size_t end = data.size();
    switch (tag) {
      case IPPTag::Integer:
      case IPPTag::Enum:
        return String(static_cast<long>(asInt()));
      case IPPTag::Bool:
        return String(asBool() ? "true" : "false");
      case IPPTag::Range:
        result = String(static_cast<long>(asInt()));
        result += "-";
        result += String(static_cast<long>(asUpper()));
        return result;
      case IPPTag::Resolution:
        result = String(static_cast<long>(asInt()));
        result += "x";
        result += String(static_cast<long>(asUpper()));
        result += data.size() == 9 && data[8] == 4 ? "dpcm" : "dpi";
        return result;
      case IPPTag::TextWithLanguage:
      case IPPTag::NameWithLanguage: {
        // 2 bytes length, language, 2 bytes length, text
        if (end < 4) return result;
        size_t pos = 2 + lengthAt(0);
        if (pos + 2 > end) return result;
        start = pos + 2;
        size_t len = lengthAt(pos);
        if (start + len < end) end = start + len;
        break;
      }
      case IPPTag::BeginCollection:
        return String("{...}");
      case IPPTag::Unsupported:
      case IPPTag::Unknown:
      case IPPTag::NoValue:
        return result;
      default:
        break;
    }
    result.reserve(end - start);
    for (size_t j = start; j < end; j++) result += static_cast<char>(data[j]);
    return result;
  }

  /// Compares the type independent content
  bool operator==(const IPPValue& other) const {
    return data == other.data && sameKind(other);
  }
  bool operator!=(const IPPValue& other) const { return !(*this == other); }

  /// Member of a collection or nullptr
  const IPPAttribute* member(const char* name) const;

 protected:
  void addInt(int32_t value) {
    uint32_t v = static_cast<uint32_t>(value);
    for (int shift = 24; shift >= 0; shift -= 8)
      data.push_back(static_cast<uint8_t>(v >> shift));
  }

  int32_t intAt(size_t pos) const {
    uint32_t v = 0;
    for (size_t j = 0; j < 4; j++) v = (v << 8) | data[pos + j];
    return static_cast<int32_t>(v);
  }

  size_t lengthAt(size_t pos) const {
    return (static_cast<size_t>(data[pos]) << 8) | data[pos + 1];
  }

  bool hasNumber() const {
    return (tag == IPPTag::Integer || tag == IPPTag::Enum ||
            tag == IPPTag::Range || tag == IPPTag::Resolution) &&
           data.size() >= 4;
  }

  bool sameKind(const IPPValue& other) const {
    if (tag == other.tag) return true;
    // e.g. media can be sent as keyword or as name
    return (tag == IPPTag::Keyword && other.tag == IPPTag::Name) ||
           (tag == IPPTag::Name && other.tag == IPPTag::Keyword);
  }
};

/**
 * @brief A named attribute with one or many values.
 *
 * @code
 * IPPAttribute::keyword("sides-supported", {"one-sided", "two-sided-long-edge"});
 * IPPAttribute::integer("copies", 2);
 * @endcode
 */
class IPPAttribute {
 public:
  String name;
  std::vector<IPPValue> values;

  IPPAttribute() = default;
  explicit IPPAttribute(const char* attributeName) : name(attributeName) {}
  IPPAttribute(const char* attributeName, const IPPValue& value)
      : name(attributeName) {
    values.push_back(value);
  }
  IPPAttribute(const char* attributeName, IPPTag tag, const char* value)
      : IPPAttribute(attributeName, IPPValue(tag, value)) {}
  IPPAttribute(const char* attributeName, IPPTag tag,
               std::initializer_list<const char*> list)
      : name(attributeName) {
    for (const char* value : list) values.push_back(IPPValue(tag, value));
  }
  IPPAttribute(const char* attributeName, IPPTag tag,
               const std::vector<String>& list)
      : name(attributeName) {
    for (const String& value : list)
      values.push_back(IPPValue(tag, value.c_str()));
  }

  static IPPAttribute integer(const char* name, int32_t value) {
    return IPPAttribute(name, IPPValue::integer(value));
  }
  static IPPAttribute enumeration(const char* name, int32_t value) {
    return IPPAttribute(name, IPPValue::integer(value, IPPTag::Enum));
  }
  static IPPAttribute enumeration(const char* name,
                                  std::initializer_list<int32_t> list) {
    IPPAttribute result(name);
    for (int32_t value : list)
      result.values.push_back(IPPValue::integer(value, IPPTag::Enum));
    return result;
  }
  static IPPAttribute boolean(const char* name, bool value) {
    return IPPAttribute(name, IPPValue::boolean(value));
  }
  static IPPAttribute range(const char* name, int32_t from, int32_t to) {
    return IPPAttribute(name, IPPValue::range(from, to));
  }
  static IPPAttribute resolution(const char* name, int32_t x, int32_t y) {
    return IPPAttribute(name, IPPValue::resolution(x, y));
  }
  static IPPAttribute keyword(const char* name, const char* value) {
    return IPPAttribute(name, IPPTag::Keyword, value);
  }
  static IPPAttribute keyword(const char* name,
                              std::initializer_list<const char*> list) {
    return IPPAttribute(name, IPPTag::Keyword, list);
  }
  static IPPAttribute text(const char* name, const char* value) {
    return IPPAttribute(name, IPPTag::Text, value);
  }
  static IPPAttribute nameValue(const char* name, const char* value) {
    return IPPAttribute(name, IPPTag::Name, value);
  }
  static IPPAttribute uri(const char* name, const char* value) {
    return IPPAttribute(name, IPPTag::Uri, value);
  }
  static IPPAttribute mimeType(const char* name, const char* value) {
    return IPPAttribute(name, IPPTag::MimeType, value);
  }

  IPPAttribute& add(const IPPValue& value) {
    values.push_back(value);
    return *this;
  }

  /// Provides the indicated value; an empty value if it does not exist
  const IPPValue& value(size_t index = 0) const {
    static const IPPValue empty;
    return index < values.size() ? values[index] : empty;
  }

  size_t size() const { return values.size(); }
  int32_t asInt(int32_t defaultValue = 0) const {
    return value().asInt(defaultValue);
  }
  bool asBool(bool defaultValue = false) const {
    return value().asBool(defaultValue);
  }
  String asString() const { return value().asString(); }

  /// true if one of the values has the indicated text
  bool contains(const char* text) const {
    for (const IPPValue& v : values)
      if (v.asString() == text) return true;
    return false;
  }
};

inline IPPValue IPPValue::collection(std::initializer_list<IPPAttribute> list) {
  IPPValue result(IPPTag::BeginCollection);
  result.members.assign(list.begin(), list.end());
  return result;
}

inline IPPValue IPPValue::collection(const std::vector<IPPAttribute>& list) {
  IPPValue result(IPPTag::BeginCollection);
  result.members = list;
  return result;
}

inline const IPPAttribute* IPPValue::member(const char* name) const {
  for (const IPPAttribute& attribute : members)
    if (attribute.name == name) return &attribute;
  return nullptr;
}

/// A group of attributes, e.g. the operation attributes or one job
struct IPPGroup {
  IPPTag tag = IPPTag::Operation;
  std::vector<IPPAttribute> attributes;

  IPPGroup() = default;
  explicit IPPGroup(IPPTag groupTag) : tag(groupTag) {}

  /// Finds an attribute by name: nullptr if it does not exist
  const IPPAttribute* find(const char* name) const {
    for (const IPPAttribute& attribute : attributes)
      if (attribute.name == name) return &attribute;
    return nullptr;
  }
  String getString(const char* name) const {
    const IPPAttribute* attribute = find(name);
    return attribute != nullptr ? attribute->asString() : String();
  }
  int32_t getInt(const char* name, int32_t defaultValue = 0) const {
    const IPPAttribute* attribute = find(name);
    return attribute != nullptr ? attribute->asInt(defaultValue) : defaultValue;
  }
  bool getBool(const char* name, bool defaultValue = false) const {
    const IPPAttribute* attribute = find(name);
    return attribute != nullptr ? attribute->asBool(defaultValue) : defaultValue;
  }
  IPPGroup& add(const IPPAttribute& attribute) {
    attributes.push_back(attribute);
    return *this;
  }
};

/// An IPP request or response (without the document data)
struct IPPMessage {
  uint8_t versionMajor = 2;
  uint8_t versionMinor = 0;
  /// operation for requests, status for responses
  uint16_t code = 0;
  int32_t requestId = 0;
  std::vector<IPPGroup> groups;

  void clear() { *this = IPPMessage(); }

  IPPStatus status() const { return static_cast<IPPStatus>(code); }
  IPPOperation operation() const { return static_cast<IPPOperation>(code); }

  /// Provides the first group with the tag: nullptr if there is none
  const IPPGroup* group(IPPTag tag) const {
    for (const IPPGroup& g : groups)
      if (g.tag == tag) return &g;
    return nullptr;
  }

  /// Adds a new group. The reference is valid until the next call.
  IPPGroup& addGroup(IPPTag tag) {
    groups.push_back(IPPGroup(tag));
    return groups.back();
  }

  /// Finds an attribute in the first group which has the indicated tag
  const IPPAttribute* find(IPPTag tag, const char* name) const {
    const IPPGroup* g = group(tag);
    return g != nullptr ? g->find(name) : nullptr;
  }
};
