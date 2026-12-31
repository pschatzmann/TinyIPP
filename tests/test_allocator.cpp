// Checks that the memory is requested from the allocator and released again
#include "TestUtils.h"

#include <type_traits>

static size_t used = 0;
static size_t peak = 0;
static size_t largest = 0;

template <class T>
struct CountingAllocator {
  using value_type = T;
  CountingAllocator() = default;
  template <class U>
  CountingAllocator(const CountingAllocator<U>&) {}
  T* allocate(size_t n) {
    size_t bytes = n * sizeof(T);
    used += bytes;
    if (used > peak) peak = used;
    if (bytes > largest) largest = bytes;
    return static_cast<T*>(malloc(bytes));
  }
  void deallocate(T* data, size_t n) {
    used -= n * sizeof(T);
    free(data);
  }
};
template <class T, class U>
bool operator==(const CountingAllocator<T>&, const CountingAllocator<U>&) { return true; }
template <class T, class U>
bool operator!=(const CountingAllocator<T>&, const CountingAllocator<U>&) { return false; }

using Counting = CountingAllocator<uint8_t>;
using CountingServer = IPPServerT<Counting>;
using CountingClient = IPPClientT<Counting>;

static void resetPeak() { peak = largest = used; }

/// Network which provides a single connection
struct MockServer {
  MockPeer* peer;
  bool accepted = false;
  void begin() {}
  MockClient accept() {
    static MockPeer closed;
    closed.open = false;
    bool isNew = !accepted;
    accepted = true;
    return MockClient(isNew ? *peer : closed);
  }
};

static std::string post(const std::string& body) {
  return "POST /ipp/print HTTP/1.1\r\nHost: printer\r\nContent-Type: application/ipp\r\n"
         "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}

static void testDefaults() {
  // the names without T use the PSRAM
  CHECK((std::is_same<IPPServer, IPPServerT<IPPAllocatorPSRAM<>>>::value));
  CHECK((std::is_same<IPPClient::Message, IPPMessage>::value));
  CHECK((std::is_same<IPPServer::Job, IPPJob>::value));
  CHECK((std::is_same<decltype(IPPValue::data)::allocator_type,
                      IPPAllocatorPSRAM<uint8_t>>::value));
}

static void testConversion() {
  {
    IPPAttribute source("media-col", IPPValue::collection({IPPAttribute::integer("x", 5)}));
    source.add(IPPValue(IPPTag::Keyword, "auto"));
    IPPAttributeT<Counting> copy = source;
    CHECK(used > 0);
    CHECK(copy.name == "media-col");
    CHECK_EQ(copy.size(), 2u);
    CHECK_EQ(copy.value(0).member("x")->asInt(), 5);
    CHECK(copy.value(1).asString() == "auto");
    IPPAttribute back = copy;
    CHECK(back.value(1) == source.value(1));
  }
  CHECK_EQ(used, 0u);
}

static void testServer() {
  std::string answer;
  {
    MockPeer peer;
    MockServer tcp{&peer};
    CountingServer server("Test");
    server.setAttribute(IPPAttribute::text("printer-organization", "Home"));
    size_t document = 0;
    server.onJobData([&](CountingServer::Job&, const uint8_t*, size_t len) {
      document += len;
      return true;
    });
    server.begin(tcp);
    IPPMessage msg;
    msg.versionMajor = 1;
    msg.versionMinor = 1;
    msg.requestId = 1;
    msg.code = static_cast<uint16_t>(IPPOperation::PrintJob);
    msg.addGroup(IPPTag::Operation)
        .add(IPPAttribute("attributes-charset", IPPTag::Charset, "utf-8"))
        .add(IPPAttribute("attributes-natural-language", IPPTag::Language, "en"))
        .add(IPPAttribute::uri("printer-uri", "ipp://printer/ipp/print"));
    peer.incoming = post(encode(msg) + std::string(5000, 'x'));
    peer.closeAtEnd = false;
    resetPeak();
    size_t before = used;
    server.loop();
    CHECK_EQ(document, 5000u);
    CHECK_EQ(server.jobs().size(), 1u);
    CHECK(server.jobs().front().isFinal());
    // the connection with its buffers, the request and the document buffer
    CHECK(largest >= 2 * TINYIPP_BUFFER_SIZE);
    CHECK(peak - before > 3 * TINYIPP_BUFFER_SIZE);

    // the user defined attribute is part of the answer
    msg.code = static_cast<uint16_t>(IPPOperation::GetPrinterAttributes);
    peer.incoming += post(encode(msg));
    peer.outgoing.clear();
    server.loop();
    CHECK(peer.outgoing.find("printer-organization") != std::string::npos);
    answer = peer.outgoing;

    // handleClient() uses the allocator as well
    MockPeer direct;
    direct.incoming = post(encode(msg));
    MockClient client(direct);
    resetPeak();
    before = used;
    server.handleClient(client);
    CHECK(direct.outgoing.find("printer-organization") != std::string::npos);
    CHECK(peak - before >= 2 * TINYIPP_BUFFER_SIZE);
    CHECK_EQ(used, before);
  }
  CHECK_EQ(used, 0u);

  // the client reads the answer of the server
  {
    MockPeer peer;
    peer.incoming = answer;
    MockClient tcp(peer);
    CountingClient client(tcp);
    CHECK(client.begin("ipp://printer/ipp/print"));
    CountingClient::Message response;
    resetPeak();
    CHECK(client.getPrinterAttributes({}, response));
    CHECK(response.group(IPPTag::Printer)->attributes.size() > 50);
    CHECK(used > 4000);

    IPPJobOptions options;
    options.other.push_back(IPPAttribute::integer("number-up", 2));
    peer.outgoing.clear();
    peer.incoming = answer;
    client.validateJob(IPPFormat::Text, options);
    CHECK(peer.outgoing.find("number-up") != std::string::npos);
  }
  CHECK_EQ(used, 0u);
}

static void testRaster() {
  {
    IPPRasterReaderT<Counting> reader;
    reader.begin();
    CHECK(reader.write(reinterpret_cast<const uint8_t*>("RaS2"), 4));
    CHECK(used >= 1796);
    reader.end();
    CHECK_EQ(used, 0u);

    IPPRasterPage page;
    page.width = page.height = 1000;
    page.bitsPerPixel = 8;
    IPPMonochromeT<Counting> mono;
    CHECK(mono.begin(page));
    CHECK_EQ(used, 4000u + 2 * 2004u + 125u);
    mono.end();
  }
  CHECK_EQ(used, 0u);
}

static void testPsram() {
  IPPAllocatorPSRAM<uint32_t> allocator;
  uint32_t* data = allocator.allocate(100);
  CHECK(data != nullptr);
  data[99] = 1;
  allocator.deallocate(data, 100);
  bool failed = false;
  // volatile: the compiler would report the size
  volatile size_t tooMuch = SIZE_MAX / 2;
  try {
    allocator.allocate(tooMuch);
  } catch (const std::bad_alloc&) {
    failed = true;
  }
  CHECK(failed);
  CHECK(allocator == IPPAllocatorPSRAM<uint8_t>());
}

int main() {
  testDefaults();
  testConversion();
  testServer();
  testRaster();
  testPsram();
  return testResult();
}
