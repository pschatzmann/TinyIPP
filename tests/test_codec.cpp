// Encoding and decoding of messages
#include "TestUtils.h"

using A = IPPAttribute;

static IPPMessage example() {
  IPPMessage msg;
  msg.versionMajor = 1;
  msg.versionMinor = 1;
  msg.code = 0x000B;
  msg.requestId = 0x01020304;
  msg.addGroup(IPPTag::Operation)
      .add(A("attributes-charset", IPPTag::Charset, "utf-8"))
      .add(A::keyword("requested-attributes", {"a", "b", "c"}));
  msg.addGroup(IPPTag::Printer)
      .add(A::integer("negative", -5))
      .add(A::boolean("yes", true))
      .add(A::range("range", 1, 99))
      .add(A::resolution("resolution", 300, 600))
      .add(A("none", IPPValue(IPPTag::NoValue)))
      .add(A("media-col",
             IPPValue::collection(
                 {A("media-size",
                    IPPValue::collection({A::integer("x-dimension", 21000),
                                          A::integer("y-dimension", 29700)})),
                  A::keyword("types", {"one", "two"})})))
      .add(A::text("empty", ""));
  return msg;
}

static void testBytes() {
  // example with known bytes (RFC 8010)
  IPPMessage msg;
  msg.versionMajor = 1;
  msg.versionMinor = 1;
  msg.code = 0x0002;
  msg.requestId = 1;
  msg.addGroup(IPPTag::Operation).add(A::integer("copies", 20));
  const char expected[] =
      "\x01\x01\x00\x02\x00\x00\x00\x01"
      "\x01"
      "\x21\x00\x06"
      "copies"
      "\x00\x04\x00\x00\x00\x14"
      "\x03";
  CHECK(encode(msg) == std::string(expected, sizeof(expected) - 1));
}

static void testRoundTrip() {
  std::string data = encode(example());
  IPPMessage msg;
  CHECK(decode(data, msg) == IPPReader::Result::Ok);
  CHECK(encode(msg) == data);
  CHECK_EQ(msg.requestId, 0x01020304);
  CHECK_EQ(msg.groups.size(), 2u);
  const IPPGroup& printer = msg.groups[1];
  CHECK_EQ(printer.getInt("negative"), -5);
  CHECK(printer.getBool("yes"));
  CHECK_EQ(printer.find("range")->value().asUpper(), 99);
  CHECK(printer.getString("range") == "1-99");
  CHECK(printer.getString("resolution") == "300x600dpi");
  CHECK_EQ(msg.groups[0].find("requested-attributes")->size(), 3u);
  CHECK(msg.groups[0].find("requested-attributes")->contains("c"));
  const IPPAttribute* size =
      printer.find("media-col")->value().member("media-size");
  CHECK(size != nullptr);
  CHECK_EQ(size->value().member("y-dimension")->asInt(), 29700);
  CHECK_EQ(printer.find("media-col")->value().member("types")->size(), 2u);
  CHECK(printer.find("missing") == nullptr);
  CHECK_EQ(printer.getInt("missing", 7), 7);

  IPPCountingPrint counter;
  IPPWriter(counter).message(msg);
  CHECK_EQ(counter.count(), data.size());
}

static void testInvalid() {
  std::string data = encode(example());
  IPPMessage msg;
  // every shorter message must be detected
  for (size_t len = 0; len < data.size(); len++)
    CHECK(decode(data.substr(0, len), msg) == IPPReader::Result::Truncated);
  CHECK(decode(data, msg, 200) == IPPReader::Result::TooLarge);

  std::string head("\x01\x01\x00\x02\x00\x00\x00\x01", 8);
  using std::string;
  auto isMalformed = [&](const string& rest) {
    return decode(head + rest, msg) == IPPReader::Result::Malformed;
  };
  // attribute without group
  CHECK(isMalformed(string("\x21\x00\x01" "a" "\x00\x04\0\0\0\1\x03", 11)));
  // additional value without attribute
  CHECK(isMalformed(string("\x01\x21\x00\x00\x00\x04\0\0\0\1\x03", 11)));
  // integer with 2 bytes
  CHECK(isMalformed(string("\x01\x21\x00\x01" "a" "\x00\x02\0\0\x03", 10)));
  // negative length
  CHECK(isMalformed(string("\x01\x44\xFF\xFF", 4)));
  // end of a collection that was not started
  CHECK(isMalformed(string("\x01\x37\x00\x01" "a" "\x00\x00\x03", 8)));

  // deep nesting is limited
  string deep("\x01\x34\x00\x01" "a" "\x00\x00", 7);
  for (int j = 0; j < 1000; j++)
    deep += string("\x4a\x00\x00\x00\x01" "m" "\x34\x00\x00\x00\x00", 11);
  CHECK(decode(head + deep, msg) == IPPReader::Result::TooLarge);

  // text with language
  string lang("\x01\x35\x00\x01" "a" "\x00\x09\x00\x02" "en" "\x00\x03" "abc" "\x03", 17);
  CHECK(decode(head + lang, msg) == IPPReader::Result::Ok);
  CHECK(msg.groups[0].getString("a") == "abc");
  // the inner length is wrong
  string bad("\x01\x35\x00\x01" "a" "\x00\x04\xFF\xFF" "en" "\x03", 12);
  CHECK(decode(head + bad, msg) == IPPReader::Result::Ok);
  CHECK(msg.groups[0].getString("a") == "");
}

// Random changes must never crash: to be used with TINYIPP_SANITIZE
static void testRandom(uint32_t seed) {
  std::string data = encode(example());
  auto random = [&]() {
    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) & 0xFFFFu;
  };
  int ok = 0;
  for (int j = 0; j < 12500; j++) {
    std::string changed = data;
    unsigned count = 1 + random() % 4;
    for (unsigned k = 0; k < count; k++)
      changed[random() % changed.size()] = static_cast<char>(random());
    IPPMessage msg;
    if (decode(changed, msg, 16384) == IPPReader::Result::Ok) {
      ok++;
      for (const IPPGroup& g : msg.groups)
        for (const IPPAttribute& a : g.attributes) (void)a.asString();
      IPPMessage again;
      CHECK(decode(encode(msg), again) == IPPReader::Result::Ok);
    }
  }
  CHECK(ok > 0);
}

int main() {
  // with SEED we run only the random test: ctest executes them in parallel
  const char* seed = getenv("SEED");
  if (seed != nullptr) {
    testRandom(static_cast<uint32_t>(atol(seed)));
    return testResult();
  }
  testBytes();
  testRoundTrip();
  testInvalid();
  return testResult();
}
