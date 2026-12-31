// Client and server with real connections, for the WiFi and Ethernet classes
#include <WiFi.h>  // provides the WiFi and the Ethernet classes

#include "TestUtils.h"

#include <unistd.h>

#include <atomic>
#include <thread>

static std::string received;

template <class ServerT, class ClientT>
static void testNetwork(int port) {
  ServerT tcpServer(port);
  IPPServer server("Loopback");
  received.clear();
  server.setFormats({"text/plain", "application/pdf"});
  server.setMaxCopies(5);
  server.onJobData([](IPPJob&, const uint8_t* data, size_t len) {
    received.append(reinterpret_cast<const char*>(data), len);
    return true;
  });
  server.begin(tcpServer);
  std::atomic<bool> active{true};
  std::thread thread([&]() {
    while (active) server.loop();
  });

  ClientT tcp;
  IPPClient client(tcp);
  client.setUserName("tester");
  CHECK(client.begin("127.0.0.1", static_cast<uint16_t>(port)));

  IPPPrinterInfo info;
  CHECK(client.getPrinterInfo(info));
  CHECK(info.name == "Loopback");
  CHECK(info.supportsFormat("application/pdf"));
  CHECK(info.acceptingJobs);
  CHECK(info.state == IPPPrinterState::Idle);
  CHECK_EQ(info.media.size(), 2u);

  IPPMessage all;
  CHECK(client.getPrinterAttributes({}, all));
  CHECK(all.group(IPPTag::Printer)->attributes.size() > 50);

  // memory with 1 MB
  std::string big;
  while (big.size() < 1000000) big += "The quick brown fox " + std::to_string(big.size());
  IPPJobOptions options;
  options.jobName = "big";
  options.copies = 5;
  int32_t id = client.print(reinterpret_cast<const uint8_t*>(big.data()),
                            big.size(), "text/plain", options);
  CHECK(id > 0);
  CHECK(received == big);
  CHECK(client.waitForJob(id));
  IPPJobInfo job;
  CHECK(client.getJob(id, job));
  CHECK(job.name == "big" && job.user == "tester");

  // generated document
  received.clear();
  CHECK(client.beginJob("text/plain"));
  client.print("Value ");
  client.println(42);
  CHECK(client.endJob() > id);
  CHECK(received == "Value 42\r\n");

  std::vector<IPPJobInfo> jobs;
  CHECK(client.getJobs(jobs, true));
  CHECK_EQ(jobs.size(), 2u);
  CHECK(client.getJobs(jobs, false));
  CHECK_EQ(jobs.size(), 0u);

  CHECK_EQ(client.print("x", "image/png"), -1);
  CHECK(client.status() == IPPStatus::DocumentFormatNotSupported);
  CHECK(!client.validateJob("image/png"));
  CHECK(client.validateJob("application/pdf", options));
  CHECK(!client.cancelJob(id));
  CHECK(client.status() == IPPStatus::NotPossible);
  CHECK(!client.identify());

  active = false;
  thread.join();
  server.end();
}

int main() {
  int port = 20000 + static_cast<int>(getpid() % 20000);
  testNetwork<WiFiServer, WiFiClient>(port);
  testNetwork<EthernetServer, EthernetClient>(port + 1);
  return testResult();
}
