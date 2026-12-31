// Server with simulated connections
#include "TestUtils.h"

#include <vector>

using A = IPPAttribute;

static IPPMessage request(IPPOperation operation, uint8_t major = 1,
                          uint8_t minor = 1) {
  IPPMessage msg;
  msg.versionMajor = major;
  msg.versionMinor = minor;
  msg.code = static_cast<uint16_t>(operation);
  msg.requestId = 77;
  msg.addGroup(IPPTag::Operation)
      .add(A("attributes-charset", IPPTag::Charset, "utf-8"))
      .add(A("attributes-natural-language", IPPTag::Language, "en"))
      .add(A::uri("printer-uri", "ipp://printer:631/ipp/print"))
      .add(A::nameValue("requesting-user-name", "peter"));
  return msg;
}

static std::string post(const std::string& body,
                        const std::string& fields = "",
                        const std::string& path = "/ipp/print") {
  return "POST " + path +
         " HTTP/1.1\r\nHost: printer:631\r\nContent-Type: application/ipp\r\n" +
         fields + "Content-Length: " + std::to_string(body.size()) +
         "\r\n\r\n" + body;
}

static std::string chunked(const std::string& body, size_t size) {
  std::string out =
      "POST /ipp/print HTTP/1.1\r\nHost: printer:631\r\n"
      "content-type: application/ipp\r\ntransfer-encoding: chunked\r\n\r\n";
  for (size_t pos = 0; pos < body.size(); pos += size) {
    std::string part = body.substr(pos, size);
    char head[20];
    snprintf(head, sizeof(head), "%zx;x=y\r\n", part.size());
    out += head + part + "\r\n";
  }
  return out + "0\r\nTrailer: 1\r\n\r\n";
}

struct Reply {
  int status = 0;
  std::string head;
  std::string body;
  IPPMessage msg;
};

/// Splits the output into the individual responses
static std::vector<Reply> replies(const std::string& data) {
  std::vector<Reply> result;
  size_t pos = 0;
  while (pos < data.size()) {
    Reply reply;
    size_t end = data.find("\r\n\r\n", pos);
    if (end == std::string::npos) break;
    reply.head = data.substr(pos, end - pos);
    reply.status = atoi(reply.head.c_str() + 9);
    pos = end + 4;
    size_t len = reply.head.find("Content-Length: ");
    if (len != std::string::npos) {
      size_t size = strtoul(reply.head.c_str() + len + 16, nullptr, 10);
      CHECK(pos + size <= data.size());
      reply.body = data.substr(pos, size);
      pos += size;
    }
    if (reply.head.find("application/ipp") != std::string::npos)
      CHECK(decode(reply.body, reply.msg) == IPPReader::Result::Ok);
    result.push_back(reply);
  }
  return result;
}

static std::vector<Reply> call(IPPServer& server, const std::string& data,
                               size_t packet = 100000) {
  MockPeer peer;
  peer.incoming = data;
  peer.maxRead = packet;
  peer.maxWrite = packet;
  MockClient client(peer);
  server.handleClient(client);
  CHECK(peer.stopped);
  return replies(peer.outgoing);
}

static Reply callOne(IPPServer& server, const std::string& data) {
  std::vector<Reply> result = call(server, data);
  CHECK_EQ(result.size(), 1u);
  return result.empty() ? Reply() : result[0];
}

static IPPMessage ipp(IPPServer& server, const IPPMessage& msg,
                      const std::string& document = "") {
  return callOne(server, post(encode(msg) + document)).msg;
}

static IPPMessage jobRequest(IPPOperation operation, int id) {
  IPPMessage msg = request(operation);
  msg.groups[0].add(A::integer("job-id", id));
  return msg;
}

static void testPrint() {
  std::string document;
  for (int j = 0; j < 3000; j++) document += static_cast<char>(j * 7);
  IPPMessage msg = request(IPPOperation::PrintJob);
  msg.groups[0].add(A::nameValue("job-name", "test"));
  std::string body = encode(msg) + document;

  // content length and chunked, with different packet sizes
  for (size_t packet : {1, 7, 100000}) {
    for (size_t chunk : {0, 1, 13, 5000}) {
      IPPServer server;
      StringPrint out;
      server.setOutput(out);
      std::vector<Reply> result = call(
          server, chunk == 0 ? post(body) : chunked(body, chunk), packet);
      CHECK_EQ(result.size(), 1u);
      CHECK(result[0].msg.status() == IPPStatus::Ok);
      CHECK_EQ(result[0].msg.requestId, 77);
      CHECK(out.text == document);
      const IPPGroup* job = result[0].msg.group(IPPTag::Job);
      CHECK(job != nullptr && job->getInt("job-id") == 1);
      CHECK(job != nullptr && job->getInt("job-state") == 9);
      CHECK(job != nullptr &&
            job->getString("job-uri") == "ipp://printer:631/ipp/print/1");
      CHECK_EQ(server.jobs().front().size, 3000u);
      CHECK(server.jobs().front().user == "peter");
    }
  }
}

static void testKeepAlive() {
  IPPServer server;
  std::string one = post(encode(request(IPPOperation::GetPrinterAttributes)));
  CHECK_EQ(call(server, one + one + one).size(), 3u);
  // the client wants to close
  std::string last = post(encode(request(IPPOperation::GetPrinterAttributes)),
                          "Connection: close\r\n");
  std::vector<Reply> result = call(server, one + last + one);
  CHECK_EQ(result.size(), 2u);
  CHECK(result[1].head.find("Connection: close") != std::string::npos);
  // a rejected document must not be interpreted as next request
  IPPMessage msg = request(IPPOperation::PrintJob);
  msg.groups[0].add(A::mimeType("document-format", "image/unknown"));
  result = call(server, post(encode(msg) + std::string(5000, 'x')) + one);
  CHECK_EQ(result.size(), 2u);
  CHECK(result[0].msg.status() == IPPStatus::DocumentFormatNotSupported);
  CHECK(result[1].msg.status() == IPPStatus::Ok);
}

static void testHttp() {
  IPPServer server("A <Printer>");
  std::string body = encode(request(IPPOperation::GetPrinterAttributes));
  CHECK_EQ(callOne(server, post(body, "", "/other")).status, 404);
  CHECK_EQ(callOne(server, post(body, "", "/ipp/printer")).status, 404);
  CHECK_EQ(callOne(server, post(body, "", "/ipp/print/12")).status, 200);
  CHECK_EQ(callOne(server, post(body, "Content-Encoding: gzip\r\n")).status, 415);
  CHECK_EQ(callOne(server, "PUT / HTTP/1.1\r\n\r\n").status, 405);
  CHECK_EQ(callOne(server, "OPTIONS * HTTP/1.1\r\n\r\n").status, 200);
  CHECK_EQ(callOne(server, "nonsense\r\n\r\n").status, 400);
  CHECK_EQ(callOne(server, "POST / HTTP/1.1\r\nContent-Length: 5x\r\n\r\n").status, 400);
  CHECK_EQ(callOne(server, "POST / HTTP/1.1\r\nContent-Length: 99999999999\r\n\r\n").status, 400);
  CHECK_EQ(callOne(server, "POST / HTTP/1.1\r\n\r\n").status, 415);
  CHECK_EQ(callOne(server, "POST / HTTP/1.1\r\nContent-Type: application/ipp\r\n\r\n").status, 411);

  Reply page = callOne(server, "GET / HTTP/1.1\r\n\r\n");
  CHECK_EQ(page.status, 200);
  CHECK(page.body.find("A &lt;Printer&gt;") != std::string::npos);
  CHECK(page.body.find("</html>") != std::string::npos);
  CHECK_EQ(callOne(server, "GET /x HTTP/1.1\r\n\r\n").status, 404);

  // 100-continue
  std::vector<Reply> result = call(server, post(body, "Expect: 100-continue\r\n"));
  CHECK_EQ(result.size(), 2u);
  CHECK_EQ(result[0].status, 100);
  CHECK(result[1].msg.status() == IPPStatus::Ok);

  // The host must not be able to inject anything
  std::string evil = post(body);
  evil.replace(evil.find("printer:631"), 11, "a/<b>\"");
  Reply reply = callOne(server, evil);
  CHECK(reply.msg.group(IPPTag::Printer)->getString("printer-uri-supported") ==
        "ipp://localhost/ipp/print");
}

static void testValidation() {
  IPPServer server;
  IPPMessage msg = request(IPPOperation::GetPrinterAttributes);
  msg.requestId = 0;
  CHECK(ipp(server, msg).status() == IPPStatus::BadRequest);

  msg = request(IPPOperation::GetPrinterAttributes, 3, 0);
  CHECK(ipp(server, msg).status() == IPPStatus::VersionNotSupported);
  msg = request(IPPOperation::GetPrinterAttributes, 2, 0);
  CHECK_EQ(ipp(server, msg).versionMajor, 2);

  msg = request(static_cast<IPPOperation>(0x4001));
  CHECK(ipp(server, msg).status() == IPPStatus::OperationNotSupported);

  msg = request(IPPOperation::GetPrinterAttributes);
  msg.groups[0].attributes[0] = A("attributes-charset", IPPTag::Charset, "utf-16");
  CHECK(ipp(server, msg).status() == IPPStatus::CharsetNotSupported);

  // incomplete and too large messages
  CHECK(callOne(server, post(std::string("\x01\x01\x00", 3))).msg.status() ==
        IPPStatus::BadRequest);
  msg = request(IPPOperation::GetPrinterAttributes);
  for (int j = 0; j < 2000; j++) msg.groups[0].add(A::integer("x", j));
  CHECK(ipp(server, msg).status() == IPPStatus::RequestEntityTooLarge);

  // print without document
  CHECK(ipp(server, request(IPPOperation::PrintJob)).status() ==
        IPPStatus::BadRequest);
  CHECK(server.jobs().empty());
  msg = request(IPPOperation::PrintJob);
  msg.groups[0].add(A::keyword("compression", "gzip"));
  CHECK(ipp(server, msg, "x").status() == IPPStatus::CompressionNotSupported);
  server.setAcceptingJobs(false);
  CHECK(ipp(server, request(IPPOperation::PrintJob), "x").status() ==
        IPPStatus::NotAcceptingJobs);
}

static void testOptions() {
  IPPServer server;
  server.setMaxCopies(3);
  int32_t copies = 0;
  String sides;
  server.onJobStart([&](IPPJob& job) {
    copies = job.copies();
    sides = job.option("sides");
    return true;
  });
  IPPMessage msg = request(IPPOperation::PrintJob);
  msg.addGroup(IPPTag::Job)
      .add(A::integer("copies", 3))
      .add(A::nameValue("media", "iso_a4_210x297mm"))
      .add(A("media-col", IPPValue::collection({A("media-size",
             IPPValue::collection({A::integer("x-dimension", 21590),
                                   A::integer("y-dimension", 27940)}))})))
      .add(A::enumeration("print-quality", 5));
  CHECK(ipp(server, msg, "x").status() == IPPStatus::Ok);
  CHECK_EQ(copies, 3);

  // duplex is not supported
  msg.groups[1].add(A::keyword("sides", "two-sided-long-edge"));
  IPPMessage response = ipp(server, msg, "x");
  CHECK(response.status() == IPPStatus::OkIgnoredOrSubstituted);
  CHECK(response.find(IPPTag::UnsupportedGroup, "sides") != nullptr);
  CHECK(response.find(IPPTag::UnsupportedGroup, "copies") == nullptr);
  CHECK(sides == "");

  msg.groups[0].add(A::boolean("ipp-attribute-fidelity", true));
  CHECK(ipp(server, msg, "x").status() ==
        IPPStatus::AttributesOrValuesNotSupported);
  CHECK_EQ(server.jobs().size(), 2u);

  // user defined attributes
  server.setAttribute(A::keyword("sides-supported", "two-sided-long-edge"));
  CHECK(ipp(server, msg, "x").status() == IPPStatus::Ok);
  CHECK(sides == "two-sided-long-edge");
}

static void testAttributes() {
  IPPServer server;
  server.setAttribute(A::text("printer-info", "custom"));
  server.setAttribute(A::keyword("urf-supported", "V1.4"));
  IPPMessage response = ipp(server, request(IPPOperation::GetPrinterAttributes));
  const IPPGroup* printer = response.group(IPPTag::Printer);
  CHECK(printer->getString("printer-info") == "custom");
  int count = 0;
  for (const A& a : printer->attributes) {
    if (a.name == "printer-info") count++;
    CHECK(a.size() > 0);
  }
  CHECK_EQ(count, 1);
  CHECK(printer->find("urf-supported") != nullptr);
  CHECK(printer->find("media-col-database") == nullptr);
  const IPPAttribute* sizes = printer->find("media-size-supported");
  CHECK_EQ(sizes->value(0).member("x-dimension")->asInt(), 21000);
  CHECK_EQ(sizes->value(1).member("x-dimension")->asInt(), 21590);

  IPPMessage msg = request(IPPOperation::GetPrinterAttributes);
  msg.groups[0].add(A::keyword("requested-attributes",
                               {"printer-name", "media-col-database"}));
  response = ipp(server, msg);
  CHECK_EQ(response.group(IPPTag::Printer)->attributes.size(), 2u);

  msg = request(IPPOperation::GetPrinterAttributes);
  msg.groups[0].add(A::keyword("requested-attributes", "job-template"));
  response = ipp(server, msg);
  CHECK(response.find(IPPTag::Printer, "copies-supported") != nullptr);
  CHECK(response.find(IPPTag::Printer, "printer-name") == nullptr);
}

static void testCreateJob() {
  IPPServer server;
  StringPrint out;
  server.setOutput(out);
  int ended = 0;
  server.onJobEnd([&](IPPJob&) { ended++; });

  CHECK_EQ(ipp(server, request(IPPOperation::CreateJob)).group(IPPTag::Job)->getInt("job-id"), 1);
  IPPMessage send = jobRequest(IPPOperation::SendDocument, 1);
  CHECK(ipp(server, send, "abc").status() == IPPStatus::BadRequest);
  send.groups[0].add(A::boolean("last-document", false));
  IPPMessage response = ipp(server, send, "abc");
  CHECK_EQ(response.group(IPPTag::Job)->getInt("job-state"), 5);
  CHECK_EQ(ended, 0);
  CHECK(ipp(server, send, "def").status() == IPPStatus::MultipleDocumentsNotSupported);
  // the other jobs have to wait
  CHECK(ipp(server, request(IPPOperation::PrintJob), "x").status() == IPPStatus::Busy);
  IPPMessage last = jobRequest(IPPOperation::SendDocument, 1);
  last.groups[0].add(A::boolean("last-document", true));
  response = ipp(server, last);
  CHECK_EQ(response.group(IPPTag::Job)->getInt("job-state"), 9);
  CHECK(out.text == "abc");
  CHECK_EQ(ended, 1);
  CHECK(ipp(server, last, "x").status() == IPPStatus::NotPossible);
  CHECK(ipp(server, jobRequest(IPPOperation::CancelJob, 1)).status() == IPPStatus::NotPossible);
  CHECK(ipp(server, jobRequest(IPPOperation::CancelJob, 9)).status() == IPPStatus::NotFound);

  // cancel by uri
  ipp(server, request(IPPOperation::CreateJob));
  IPPMessage cancel = request(IPPOperation::CancelJob);
  cancel.groups[0].attributes[2] = A::uri("job-uri", "ipp://printer:631/ipp/print/2");
  CHECK(ipp(server, cancel).status() == IPPStatus::Ok);
  CHECK(server.job(2)->state == IPPJobState::Canceled);

  // cancel my jobs
  ipp(server, request(IPPOperation::CreateJob));
  IPPMessage mine = request(IPPOperation::CancelMyJobs);
  mine.groups[0].attributes[3] = A::nameValue("requesting-user-name", "eve");
  ipp(server, mine);
  CHECK(server.job(3)->state == IPPJobState::Pending);
  ipp(server, request(IPPOperation::CancelMyJobs));
  CHECK(server.job(3)->state == IPPJobState::Canceled);

  // the client does not send the document
  server.setJobTimeout(0);
  ipp(server, request(IPPOperation::CreateJob));
  server.loop();
  CHECK(server.job(4)->state == IPPJobState::Aborted);
  CHECK_EQ(ended, 1);
}

static void testLimits() {
  IPPServer server;
  server.setMaxJobs(3);
  for (int j = 0; j < 5; j++) ipp(server, request(IPPOperation::PrintJob), "x");
  CHECK_EQ(server.jobs().size(), 3u);
  CHECK_EQ(server.jobs().front().id, 3);
  for (int j = 0; j < 3; j++) ipp(server, request(IPPOperation::CreateJob));
  CHECK(ipp(server, request(IPPOperation::CreateJob)).status() == IPPStatus::TooManyJobs);

  IPPMessage list = request(IPPOperation::GetJobs);
  list.groups[0].add(A::integer("limit", 2));
  CHECK_EQ(ipp(server, list).groups.size(), 3u);
  list = request(IPPOperation::GetJobs);
  list.groups[0].add(A::keyword("which-jobs", "strange"));
  CHECK(ipp(server, list).status() == IPPStatus::AttributesOrValuesNotSupported);
}

static void testCallbacks() {
  // the device is slower than the network
  IPPServer server;
  server.setAutoComplete(false);
  int ended = 0;
  server.onJobEnd([&](IPPJob&) { ended++; });
  IPPMessage response = ipp(server, request(IPPOperation::PrintJob), "x");
  CHECK_EQ(response.group(IPPTag::Job)->getInt("job-state"), 5);
  CHECK(server.state() == IPPPrinterState::Processing);
  CHECK(ipp(server, request(IPPOperation::PrintJob), "x").status() == IPPStatus::Busy);
  CHECK(server.completeJob(1));
  CHECK(!server.completeJob(1));
  CHECK(!server.abortJob(99));
  CHECK_EQ(ended, 1);
  CHECK(server.state() == IPPPrinterState::Idle);
  server.setReady(false, "media-empty");
  CHECK(ipp(server, request(IPPOperation::PrintJob), "x").status() == IPPStatus::Busy);
  server.setReady(true);

  // reject, abort and cancel in the callbacks
  IPPServer other;
  ended = 0;
  other.onJobEnd([&](IPPJob&) { ended++; });
  other.onJobStart([](IPPJob&) { return false; });
  CHECK(ipp(other, request(IPPOperation::PrintJob), "x").status() == IPPStatus::JobCanceled);
  CHECK_EQ(ended, 0);
  other.onJobStart(nullptr);
  other.onJobData([](IPPJob&, const uint8_t*, size_t) { return false; });
  CHECK(ipp(other, request(IPPOperation::PrintJob), "x").status() == IPPStatus::DeviceError);
  CHECK_EQ(ended, 1);
  other.onJobData([&](IPPJob& job, const uint8_t*, size_t) {
    other.cancelJob(job.id);
    return true;
  });
  CHECK(ipp(other, request(IPPOperation::PrintJob), std::string(9999, 'x')).status() ==
        IPPStatus::JobCanceled);
  CHECK_EQ(ended, 2);
  CHECK(other.job(3)->state == IPPJobState::Canceled);

  // the connection is lost while we receive the document
  other.onJobData(nullptr);
  std::string data = post(encode(request(IPPOperation::PrintJob)) + std::string(5000, 'x'));
  CHECK_EQ(call(other, data.substr(0, data.size() - 1000)).size(), 0u);
  CHECK(other.job(4)->state == IPPJobState::Aborted);
  CHECK_EQ(ended, 3);

  // identify
  CHECK(ipp(other, request(IPPOperation::IdentifyPrinter)).status() ==
        IPPStatus::OperationNotSupported);
  bool identified = false;
  other.onIdentify([&]() { identified = true; });
  CHECK(ipp(other, request(IPPOperation::IdentifyPrinter)).status() == IPPStatus::Ok);
  CHECK(identified);
}

/// Server classes of the different network libraries
struct AcceptServer {
  std::vector<MockPeer*> pending;
  bool started = false;
  bool ended = false;
  void begin() { started = true; }
  void end() { ended = true; }
  MockClient accept() {
    static MockPeer closed;
    closed.open = false;
    if (pending.empty()) return MockClient(closed);
    MockPeer* next = pending.front();
    pending.erase(pending.begin());
    return MockClient(*next);
  }
};

/// Provides the same client until it is closed. No end()
struct AvailableServer {
  MockPeer* peer = nullptr;
  int begun = 0;
  void begin() { begun++; }
  MockClient available() {
    static MockPeer closed;
    closed.open = false;
    return MockClient(peer != nullptr ? *peer : closed);
  }
};

static void testNetworks() {
  std::string data = post(encode(request(IPPOperation::GetPrinterAttributes)));
  AcceptServer wifi;
  AvailableServer ethernet;
  MockPeer peers[4];
  for (MockPeer& peer : peers) peer.closeAtEnd = false;
  for (int j = 0; j < 3; j++) wifi.pending.push_back(&peers[j]);
  ethernet.peer = &peers[3];
  {
    IPPServer server;
    server.setMaxConnections(4);
    server.setKeepAlive(100);
    server.begin(wifi);
    server.begin(ethernet);
    CHECK(wifi.started);
    CHECK_EQ(ethernet.begun, 1);
    for (int j = 0; j < 5; j++) server.loop();
    // an idle connection does not block the others
    for (int j = 1; j < 4; j++) peers[j].incoming = data;
    server.loop();
    CHECK(peers[0].outgoing.empty());
    for (int j = 1; j < 4; j++) CHECK_EQ(replies(peers[j].outgoing).size(), 1u);
    // keep alive
    peers[1].incoming += data;
    server.loop();
    CHECK_EQ(replies(peers[1].outgoing).size(), 2u);
    delay(150);
    server.loop();
    for (MockPeer& peer : peers) CHECK(peer.stopped);
  }
  CHECK(wifi.ended);
}

int main() {
  testPrint();
  testKeepAlive();
  testHttp();
  testValidation();
  testOptions();
  testAttributes();
  testCreateJob();
  testLimits();
  testCallbacks();
  testNetworks();
  return testResult();
}
