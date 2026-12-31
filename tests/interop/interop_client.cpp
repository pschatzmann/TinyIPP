// Prints a file on another IPP server. The parameters are environment
// variables, because the emulator declares main() without arguments:
// PRINTER, DOCUMENT and FORMAT
#include <WiFi.h>
#include <TinyIPP.h>

#include <fstream>
#include <iterator>
#include <string>

static int fail(IPPClient& client, const char* step) {
  printf("%s: %s\n", step, client.errorMessage());
  return 1;
}

int main() {
  const char* uri = getenv("PRINTER");
  const char* document = getenv("DOCUMENT");
  const char* format = getenv("FORMAT");
  if (uri == nullptr || document == nullptr || format == nullptr) return 2;
  std::ifstream in(document, std::ios::binary);
  std::string data((std::istreambuf_iterator<char>(in)),
                   std::istreambuf_iterator<char>());
  if (data.empty()) return 2;
  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(data.data());

  WiFiClient tcp;
  IPPClient client(tcp);
  if (!client.begin(uri)) return fail(client, "begin");
  IPPPrinterInfo info;
  if (!client.getPrinterInfo(info)) return fail(client, "getPrinterInfo");
  printf("printer: %s, %s\n", info.name.c_str(), info.makeAndModel.c_str());
  IPPMessage all;
  if (!client.getPrinterAttributes({}, all)) return fail(client, "attributes");
  if (!info.supportsFormat(format)) return fail(client, "format");
  if (!client.validateJob(format)) return fail(client, "validateJob");

  // known length and chunked
  int32_t id = client.print(bytes, data.size(), format);
  if (id < 0) return fail(client, "print");
  if (!client.waitForJob(id, 30000, 200)) return fail(client, "waitForJob");
  if (!client.beginJob(format)) return fail(client, "beginJob");
  client.write(bytes, data.size());
  int32_t second = client.endJob();
  if (second <= id) return fail(client, "endJob");
  if (!client.waitForJob(second, 30000, 200)) return fail(client, "waitForJob 2");
  std::vector<IPPJobInfo> jobs;
  if (!client.getJobs(jobs, true) || jobs.empty()) return fail(client, "getJobs");
  printf("jobs %d and %d were printed\n", static_cast<int>(id), static_cast<int>(second));
  return 0;
}
