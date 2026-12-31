/**
 * @file IPPMessage.h
 * @brief Values, attributes and messages of IPP
 */
#pragma once

#include <Arduino.h>
#include <string.h>

#include <initializer_list>

#include "IPPAllocator.h"
#include "IPPTypes.h"

template <class Allocator = IPPAllocatorPSRAM<>>
class IPPAttributeT;

/**
 * @brief A single IPP value: the tag and the encoded bytes. Collections have
 * members instead of bytes.
 */
template <class Allocator = IPPAllocatorPSRAM<>>
class IPPValueT {
 public:
  using Attribute = IPPAttributeT<Allocator>;

  IPPTag tag = IPPTag::NoValue;
  IPPVector<uint8_t, Allocator> data;
  IPPVector<Attribute, Allocator> members;

  IPPValueT() = default;
  explicit IPPValueT(IPPTag valueTag) : tag(valueTag) {}
  IPPValueT(IPPTag valueTag, const char* text) : tag(valueTag) {
    if (text != nullptr) data.assign(text, text + strlen(text));
  }
  /// Converts a value which uses another allocator
  template <class Other>
  IPPValueT(const IPPValueT<Other>& other)
      : tag(other.tag), data(other.data.begin(), other.data.end()) {
    for (const auto& attribute : other.members) members.push_back(attribute);
  }

  static IPPValueT integer(int32_t value, IPPTag tag = IPPTag::Integer) {
    IPPValueT result(tag);
    result.addInt(value);
    return result;
  }
  static IPPValueT boolean(bool value) {
    IPPValueT result(IPPTag::Bool);
    result.data.push_back(value ? 1 : 0);
    return result;
  }
  static IPPValueT range(int32_t from, int32_t to) {
    IPPValueT result(IPPTag::Range);
    result.addInt(from);
    result.addInt(to);
    return result;
  }
  /// Resolution in dots per inch
  static IPPValueT resolution(int32_t x, int32_t y) {
    IPPValueT result(IPPTag::Resolution);
    result.addInt(x);
    result.addInt(y);
    result.data.push_back(3);
    return result;
  }
  static IPPValueT collection(std::initializer_list<Attribute> list) {
    IPPValueT result(IPPTag::BeginCollection);
    result.members.assign(list.begin(), list.end());
    return result;
  }
  static IPPValueT collection(const IPPVector<Attribute, Allocator>& list) {
    IPPValueT result(IPPTag::BeginCollection);
    result.members = list;
    return result;
  }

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
  bool operator==(const IPPValueT& other) const {
    return data == other.data && sameKind(other);
  }
  bool operator!=(const IPPValueT& other) const { return !(*this == other); }

  /// Member of a collection or nullptr
  const Attribute* member(const char* name) const {
    for (const Attribute& attribute : members)
      if (attribute.name == name) return &attribute;
    return nullptr;
  }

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

  bool sameKind(const IPPValueT& other) const {
    if (tag == other.tag) return true;
    // e.g. media can be sent as keyword or as name
    return (tag == IPPTag::Keyword && other.tag == IPPTag::Name) ||
           (tag == IPPTag::Name && other.tag == IPPTag::Keyword);
  }
};
using IPPValue = IPPValueT<>;

/**
 * @brief A named attribute with one or many values.
 *
 * @code
 * IPPAttribute::keyword("sides-supported", {"one-sided", "two-sided-long-edge"});
 * IPPAttribute::integer("copies", 2);
 * @endcode
 */
template <class Allocator>
class IPPAttributeT {
 public:
  using Value = IPPValueT<Allocator>;

  String name;
  IPPVector<Value, Allocator> values;

  IPPAttributeT() = default;
  explicit IPPAttributeT(const char* attributeName) : name(attributeName) {}
  IPPAttributeT(const char* attributeName, const Value& value)
      : name(attributeName) {
    values.push_back(value);
  }
  IPPAttributeT(const char* attributeName, IPPTag tag, const char* value)
      : IPPAttributeT(attributeName, Value(tag, value)) {}
  IPPAttributeT(const char* attributeName, IPPTag tag,
               std::initializer_list<const char*> list)
      : name(attributeName) {
    for (const char* value : list) values.push_back(Value(tag, value));
  }
  template <class Other>
  IPPAttributeT(const char* attributeName, IPPTag tag,
               const std::vector<String, Other>& list)
      : name(attributeName) {
    for (const String& value : list)
      values.push_back(Value(tag, value.c_str()));
  }
  /// Converts an attribute which uses another allocator
  template <class Other>
  IPPAttributeT(const IPPAttributeT<Other>& other)
      : name(other.name), values(other.values.begin(), other.values.end()) {}

  static IPPAttributeT integer(const char* name, int32_t value) {
    return IPPAttributeT(name, Value::integer(value));
  }
  static IPPAttributeT enumeration(const char* name, int32_t value) {
    return IPPAttributeT(name, Value::integer(value, IPPTag::Enum));
  }
  static IPPAttributeT enumeration(const char* name,
                                  std::initializer_list<int32_t> list) {
    IPPAttributeT result(name);
    for (int32_t value : list)
      result.values.push_back(Value::integer(value, IPPTag::Enum));
    return result;
  }
  static IPPAttributeT boolean(const char* name, bool value) {
    return IPPAttributeT(name, Value::boolean(value));
  }
  static IPPAttributeT range(const char* name, int32_t from, int32_t to) {
    return IPPAttributeT(name, Value::range(from, to));
  }
  static IPPAttributeT resolution(const char* name, int32_t x, int32_t y) {
    return IPPAttributeT(name, Value::resolution(x, y));
  }
  static IPPAttributeT keyword(const char* name, const char* value) {
    return IPPAttributeT(name, IPPTag::Keyword, value);
  }
  static IPPAttributeT keyword(const char* name,
                              std::initializer_list<const char*> list) {
    return IPPAttributeT(name, IPPTag::Keyword, list);
  }
  static IPPAttributeT text(const char* name, const char* value) {
    return IPPAttributeT(name, IPPTag::Text, value);
  }
  static IPPAttributeT nameValue(const char* name, const char* value) {
    return IPPAttributeT(name, IPPTag::Name, value);
  }
  static IPPAttributeT uri(const char* name, const char* value) {
    return IPPAttributeT(name, IPPTag::Uri, value);
  }
  static IPPAttributeT mimeType(const char* name, const char* value) {
    return IPPAttributeT(name, IPPTag::MimeType, value);
  }

  IPPAttributeT& add(const Value& value) {
    values.push_back(value);
    return *this;
  }

  /// Provides the indicated value; an empty value if it does not exist
  const Value& value(size_t index = 0) const {
    static const Value empty;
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
    for (const Value& v : values)
      if (v.asString() == text) return true;
    return false;
  }
};
using IPPAttribute = IPPAttributeT<>;

/// A group of attributes, e.g. the operation attributes or one job
template <class Allocator = IPPAllocatorPSRAM<>>
struct IPPGroupT {
  using Attribute = IPPAttributeT<Allocator>;

  IPPTag tag = IPPTag::Operation;
  IPPVector<Attribute, Allocator> attributes;

  IPPGroupT() = default;
  explicit IPPGroupT(IPPTag groupTag) : tag(groupTag) {}

  /// Finds an attribute by name: nullptr if it does not exist
  const Attribute* find(const char* name) const {
    for (const Attribute& attribute : attributes)
      if (attribute.name == name) return &attribute;
    return nullptr;
  }
  String getString(const char* name) const {
    const Attribute* attribute = find(name);
    return attribute != nullptr ? attribute->asString() : String();
  }
  int32_t getInt(const char* name, int32_t defaultValue = 0) const {
    const Attribute* attribute = find(name);
    return attribute != nullptr ? attribute->asInt(defaultValue) : defaultValue;
  }
  bool getBool(const char* name, bool defaultValue = false) const {
    const Attribute* attribute = find(name);
    return attribute != nullptr ? attribute->asBool(defaultValue) : defaultValue;
  }
  IPPGroupT& add(const Attribute& attribute) {
    attributes.push_back(attribute);
    return *this;
  }
};
using IPPGroup = IPPGroupT<>;

/// An IPP request or response (without the document data)
template <class Allocator = IPPAllocatorPSRAM<>>
struct IPPMessageT {
  using Group = IPPGroupT<Allocator>;
  using Attribute = IPPAttributeT<Allocator>;

  uint8_t versionMajor = 2;
  uint8_t versionMinor = 0;
  /// operation for requests, status for responses
  uint16_t code = 0;
  int32_t requestId = 0;
  IPPVector<Group, Allocator> groups;

  void clear() { *this = IPPMessageT(); }

  IPPStatus status() const { return static_cast<IPPStatus>(code); }
  IPPOperation operation() const { return static_cast<IPPOperation>(code); }

  /// Provides the first group with the tag: nullptr if there is none
  const Group* group(IPPTag tag) const {
    for (const Group& g : groups)
      if (g.tag == tag) return &g;
    return nullptr;
  }

  /// Adds a new group. The reference is valid until the next call.
  Group& addGroup(IPPTag tag) {
    groups.push_back(Group(tag));
    return groups.back();
  }

  /// Finds an attribute in the first group which has the indicated tag
  const Attribute* find(IPPTag tag, const char* name) const {
    const Group* g = group(tag);
    return g != nullptr ? g->find(name) : nullptr;
  }
};
using IPPMessage = IPPMessageT<>;
