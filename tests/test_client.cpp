// Client with simulated responses
#include "TestUtils.h"

using A = IPPAttribute;

static std::string response(IPPStatus status, const IPPGroup* group = nullptr) {
  IPPMessage msg;
  msg.code = static_cast<uint16_t>(status);
  msg.requestId = 1;
  msg.addGroup(IPPTag::Operation)
      .add(A("attributes-charset", IPPTag::Charset, "utf-8"))
      .add(A("attributes-natural-language", IPPTag::Language, "en"));
  if (group != nullptr) msg.groups.push_back(*group);
  return encode(msg);
}

static std::string http(const std::string& body) {
  return "HTTP/1.1 200 OK\r\nContent-Type: application/ipp\r\nContent-Length: " +
         std::to_string(body.size()) + "\r\n\r\n" + body;
}

static IPPGroup job(int id, IPPJobState state) {
  IPPGroup group(IPPTag::Job);
  group.add(A::integer("job-id", id))
      .add(A::enumeration("job-state", static_cast<int>(state)))
      .add(A::keyword("job-state-reasons", {"a", "b"}));
  return group;
}

static void testUri() {
  IPPUri uri;
  CHECK(uri.parse("ipp://host/ipp/print"));
  CHECK(uri.host == "host" && uri.port == 631 && uri.path == "/ipp/print");
  CHECK(uri.parse("192.168.1.2"));
  CHECK(uri.host == "192.168.1.2" && uri.path == "/ipp/print");
  CHECK(uri.printerUri() == "ipp://192.168.1.2:631/ipp/print");
  CHECK(uri.parse("http://user:pw@host:8080/printers/a"));
  CHECK(uri.host == "host" && uri.port == 8080 && uri.path == "/printers/a");
  CHECK(uri.parse("IPPS://host/x") && uri.isSecure());
  CHECK(uri.printerUri() == "ipps://host:631/x");
  CHECK(uri.parse("ipp://[::1]:99/x") && uri.port == 99 && uri.host == "[::1]");
  CHECK(!uri.parse("") && !uri.parse(nullptr) && !uri.parse("ftp://host"));
  CHECK(!uri.parse("ipp://host:0/") && !uri.parse("ipp://host:70000/"));
  CHECK(!uri.parse("ipp://host/a\r\nX: y"));
}

static void testPrint() {
  MockPeer peer;
  MockClient tcp(peer);
  IPPClient client(tcp);
  CHECK_EQ(client.print("x", "text/plain"), -1);  // no begin()
  CHECK(client.begin("ipp://printer/ipp/print"));
  IPPGroup group = job(42, IPPJobState::Pending);
  peer.incoming = "HTTP/1.1 100 Continue\r\n\r\n" + http(response(IPPStatus::Ok, &group));

  // known length
  IPPJobOptions options;
  options.copies = 2;
  options.sides = "one-sided";
  CHECK_EQ(client.print("Hello", "text/plain", options), 42);
  CHECK(peer.host == "printer" && peer.port == 631);
  size_t end = peer.outgoing.find("\r\n\r\n");
  std::string body = peer.outgoing.substr(end + 4);
  size_t len = peer.outgoing.find("Content-Length: ");
  CHECK_EQ(strtoul(peer.outgoing.c_str() + len + 16, nullptr, 10), body.size());
  CHECK(body.substr(body.size() - 6) == "\x03Hello");
  IPPMessage request;
  CHECK(decode(body, request) == IPPReader::Result::Ok);
  CHECK(request.operation() == IPPOperation::PrintJob);
  CHECK_EQ(request.group(IPPTag::Job)->getInt("copies"), 2);

  // chunked: compare the decoded data
  peer.outgoing.clear();
  peer.maxWrite = 10;
  CHECK(client.beginJob("text/plain"));
  std::string expected;
  for (int j = 0; j < 500; j++) {
    client.println(j);
    expected += std::to_string(j) + "\r\n";
  }
  CHECK_EQ(client.endJob(), 42);
  CHECK(peer.outgoing.find("Transfer-Encoding: chunked") != std::string::npos);
  MockPeer echo;
  echo.incoming = peer.outgoing;
  MockClient echoTcp(echo);
  IPPHttpInput input(echoTcp);
  IPPHttpHeader header;
  CHECK(input.readRequest(header) && header.chunked);
  input.beginBody(IPPHttpInput::Body::Chunked);
  CHECK(IPPReader(input).read(request) == IPPReader::Result::Ok);
  std::string document;
  uint8_t buffer[100];
  int n;
  while ((n = input.readData(buffer, sizeof(buffer))) > 0)
    document.append(reinterpret_cast<char*>(buffer), static_cast<size_t>(n));
  CHECK_EQ(n, 0);
  CHECK(document == expected);

  // more or less data than announced
  peer.maxWrite = 10000;
  peer.outgoing.clear();
  CHECK(client.beginJob("text/plain", IPPJobOptions(), 3));
  CHECK_EQ(client.write(reinterpret_cast<const uint8_t*>("abcdef"), 6), 3u);
  CHECK_EQ(client.endJob(), 42);
  CHECK(client.beginJob("text/plain", IPPJobOptions(), 3));
  client.print("a");
  CHECK_EQ(client.endJob(), -1);
  CHECK_EQ(client.endJob(), -1);
  CHECK_EQ(client.write('x'), 0u);
}

static void testErrors() {
  MockPeer peer;
  MockClient tcp(peer);
  IPPClient client(tcp);
  client.setTimeout(50);
  client.begin("printer", 631);
  peer.canConnect = false;
  CHECK_EQ(client.print("x", "text/plain"), -1);
  CHECK(String(client.errorMessage()) == "Could not connect to the printer");
  peer.canConnect = true;
  IPPPrinterInfo info;
  peer.incoming = "";
  CHECK(!client.getPrinterInfo(info));
  peer.incoming = "HTTP/1.1 404 Not Found\r\n\r\n";
  CHECK(!client.getPrinterInfo(info));
  CHECK_EQ(client.httpStatus(), 404);
  peer.incoming = "HTTP/1.1 200 OK\r\n\r\nnonsense";
  CHECK(!client.getPrinterInfo(info));
  peer.incoming = http(response(IPPStatus::Busy));
  CHECK_EQ(client.print("x", "text/plain"), -1);
  CHECK(client.status() == IPPStatus::Busy);
  CHECK(String(client.errorMessage()) == "server-error-busy");
  peer.incoming = http(response(IPPStatus::Ok));
  CHECK(!client.getPrinterInfo(info));
  CHECK(client.validateJob("text/plain"));
  CHECK(String(client.errorMessage()) == "");
  // timeout: the printer does not answer
  peer.incoming = "";
  peer.closeAtEnd = false;
  CHECK(!client.cancelJob(1));
}

static void testJobs() {
  MockPeer peer;
  MockClient tcp(peer);
  IPPClient client(tcp);
  client.begin("printer");
  IPPMessage msg;
  msg.requestId = 1;
  msg.addGroup(IPPTag::Operation);
  msg.groups.push_back(job(1, IPPJobState::Processing));
  msg.groups.push_back(job(2, IPPJobState::Aborted));
  std::string body = encode(msg);
  // the end of the body is defined by the end of the connection
  peer.incoming = "HTTP/1.0 200 OK\r\n\r\n" + body;
  std::vector<IPPJobInfo> jobs;
  CHECK(client.getJobs(jobs));
  CHECK_EQ(jobs.size(), 2u);
  CHECK_EQ(jobs[1].id, 2);
  CHECK(jobs[1].isFinal() && !jobs[0].isFinal());
  CHECK_EQ(jobs[0].stateReasons.size(), 2u);
  CHECK(!client.waitForJob(1, 20, 5));
  IPPGroup done = job(1, IPPJobState::Completed);
  peer.incoming = http(response(IPPStatus::Ok, &done));
  CHECK(client.waitForJob(1));
}

int main() {
  testUri();
  testPrint();
  testErrors();
  testJobs();
  return testResult();
}
