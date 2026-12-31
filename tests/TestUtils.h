// Minimal test support: CHECK macros and an in-memory client
#pragma once

#include <Arduino.h>
#include <TinyIPP.h>
#include <TinyIPPRaster.h>

#include <cstdio>
#include <string>

#ifdef TINYIPP_TEST_STD
// executes the same tests with the other allocator
using TestAllocator = std::allocator<uint8_t>;
#define IPPValue IPPValueT<TestAllocator>
#define IPPAttribute IPPAttributeT<TestAllocator>
#define IPPGroup IPPGroupT<TestAllocator>
#define IPPMessage IPPMessageT<TestAllocator>
#define IPPJob IPPJobT<TestAllocator>
#define IPPServer IPPServerT<TestAllocator>
#define IPPClient IPPClientT<TestAllocator>
#define IPPRasterReader IPPRasterReaderT<TestAllocator>
#define IPPMonochrome IPPMonochromeT<TestAllocator>
#endif

static int failures = 0;
static int checks = 0;

#define CHECK(condition)                                               \
  do {                                                                 \
    ++checks;                                                          \
    if (!(condition)) {                                                \
      ++failures;                                                      \
      printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);   \
    }                                                                  \
  } while (0)

#define CHECK_EQ(actual, expected)                                          \
  do {                                                                      \
    ++checks;                                                               \
    auto a_ = (actual);                                                     \
    decltype(a_) e_ = (expected);                                           \
    if (!(a_ == e_)) {                                                      \
      ++failures;                                                           \
      printf("%s:%d: failed: %s == %s\n", __FILE__, __LINE__, #actual,      \
             #expected);                                                    \
    }                                                                       \
  } while (0)

inline int testResult() {
  printf("%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}

/// Collects the output
class StringPrint : public Print {
 public:
  std::string text;
  size_t write(uint8_t c) override {
    text.push_back(static_cast<char>(c));
    return 1;
  }
  size_t write(const uint8_t* data, size_t len) override {
    text.append(reinterpret_cast<const char*>(data), len);
    return len;
  }
};

/// The content of the connection: shared by the copies of a client
struct MockPeer {
  std::string incoming;  // what the library reads
  std::string outgoing;  // what the library writes
  size_t pos = 0;
  bool open = true;
  bool closeAtEnd = true;   // the peer closes after the last byte
  size_t maxRead = 100000;  // simulates small packets
  size_t maxWrite = 100000;
  bool stopped = false;
  bool canConnect = true;
  std::string host;
  int port = 0;
};

class MockClient : public Client {
 public:
  explicit MockClient(MockPeer& peer) : peer_(&peer) {}
  int connect(IPAddress, uint16_t) override { return 0; }
  int connect(const char* host, uint16_t port) override {
    peer_->host = host;
    peer_->port = port;
    peer_->open = peer_->canConnect;
    peer_->pos = 0;
    return peer_->canConnect ? 1 : 0;
  }
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* data, size_t len) override {
    if (!peer_->open) return static_cast<size_t>(-1);
    if (len > peer_->maxWrite) len = peer_->maxWrite;
    peer_->outgoing.append(reinterpret_cast<const char*>(data), len);
    return len;
  }
  int available() override {
    size_t n = peer_->incoming.size() - peer_->pos;
    return static_cast<int>(n < peer_->maxRead ? n : peer_->maxRead);
  }
  int read() override {
    uint8_t c;
    return read(&c, 1) == 1 ? c : -1;
  }
  int read(uint8_t* data, size_t len) override {
    size_t n = static_cast<size_t>(available());
    if (n > len) n = len;
    if (n == 0) return -1;
    memcpy(data, peer_->incoming.data() + peer_->pos, n);
    peer_->pos += n;
    return static_cast<int>(n);
  }
  int peek() override {
    return available() > 0 ? static_cast<uint8_t>(peer_->incoming[peer_->pos])
                           : -1;
  }
  void flush() override {}
  void stop() override {
    peer_->open = false;
    peer_->stopped = true;
  }
  uint8_t connected() override {
    return peer_->open && (available() > 0 || !peer_->closeAtEnd);
  }
  operator bool() override { return peer_->open; }

 private:
  MockPeer* peer_;
};

inline std::string encode(const IPPMessage& msg) {
  StringPrint out;
  IPPWriter(out).message(msg);
  return out.text;
}

inline IPPReader::Result decode(const std::string& data, IPPMessage& msg,
                                size_t maxBytes = 100000) {
  IPPMemorySource source(reinterpret_cast<const uint8_t*>(data.data()),
                         data.size());
  return IPPReader(source, maxBytes).read(msg);
}
