// PDF documents: created by the client, and converted from raster pages
#include "TestUtils.h"

#include <TinyIPPPDF.h>

#include <map>

static size_t count(const std::string& text, const char* part) {
  size_t result = 0;
  for (size_t pos = text.find(part); pos != std::string::npos; pos = text.find(part, pos + 1)) result++;
  return result;
}

static std::string jobResponse() {
  IPPMessage msg;
  msg.requestId = 1;
  msg.addGroup(IPPTag::Operation)
      .add(IPPAttribute("attributes-charset", IPPTag::Charset, "utf-8"))
      .add(IPPAttribute("attributes-natural-language", IPPTag::Language, "en"));
  msg.addGroup(IPPTag::Job).add(IPPAttribute::integer("job-id", 7));
  std::string body = encode(msg);
  return "HTTP/1.1 200 OK\r\nContent-Type: application/ipp\r\nContent-Length: " +
         std::to_string(body.size()) + "\r\n\r\n" + body;
}

/// The document of the print request: without the chunked encoding
static std::string document(const MockPeer& peer) {
  MockPeer copy;
  copy.incoming = peer.outgoing;
  MockClient client(copy);
  IPPHttpInput input(client);
  IPPHttpHeader header;
  CHECK(input.readRequest(header) && header.chunked);
  input.beginBody(IPPHttpInput::Body::Chunked);
  IPPMessage request;
  CHECK(IPPReader(input).read(request) == IPPReader::Result::Ok);
  CHECK(request.find(IPPTag::Operation, "document-format")->asString() == "application/pdf");
  std::string result;
  uint8_t data[100];
  int n;
  while ((n = input.readData(data, sizeof(data))) > 0) result.append(reinterpret_cast<char*>(data), static_cast<size_t>(n));
  return result;
}

static void testClient() {
  MockPeer peer;
  peer.incoming = jobResponse();
  MockClient tcp(peer);
  IPPClient printer(tcp);
  PDFCreator pdf(printer);
  CHECK(printer.begin("ipp://printer/ipp/print"));
  CHECK(printer.beginJob(IPPFormat::Pdf));
  CHECK(pdf.begin());
  for (int j = 0; j < 200; j++) pdf.println("Hello World");
  CHECK(pdf.end());
  CHECK_EQ(printer.endJob(), 7);
  std::string sent = document(peer);
  CHECK(sent.compare(0, 5, "%PDF-") == 0);
  CHECK_EQ(sent.size(), static_cast<size_t>(pdf.size()));
  CHECK(sent.find("%%EOF") + 6 == sent.size());
  CHECK_EQ(count(sent, "(Hello World)"), 200u);

  // an aborted job must not have the end of the document
  peer.outgoing.clear();
  peer.incoming = jobResponse();
  CHECK(printer.beginJob(IPPFormat::Pdf));
  CHECK(pdf.begin());
  pdf.println("Hello");
  peer.stopped = false;
  printer.abortJob();
  CHECK(peer.stopped);
  CHECK(strlen(printer.errorMessage()) > 0);
  CHECK(peer.outgoing.find("\r\n0\r\n\r\n") == std::string::npos);
  CHECK_EQ(printer.endJob(), -1);
  // the document notices it as well
  for (int j = 0; j < 100; j++) pdf.println("Hello");
  CHECK(!pdf.end());
  // the client can be used again
  CHECK(printer.beginJob(IPPFormat::Pdf));
  CHECK_EQ(printer.endJob(), 7);
  std::string output = peer.outgoing;
  printer.abortJob();  // no job: no effect
  CHECK(peer.outgoing == output);
}

/// 9 x 2 pixels with 150 x 300 dpi, uncompressed
static std::string page(uint32_t bits, uint32_t space, const std::string& line) {
  std::string head(1796, 0);
  auto set = [&](size_t pos, uint32_t v) {
    for (size_t j = 0; j < 4; j++) head[pos + j] = static_cast<char>(v >> (24 - 8 * j));
  };
  set(276, 150);
  set(280, 300);
  set(372, 9);
  set(376, 2);
  set(388, bits);
  set(392, static_cast<uint32_t>(line.size()));
  set(400, space);
  size_t unit = bits < 8 ? 1 : bits / 8;
  std::string data(1, 1);  // the line is used 2 times
  data += static_cast<char>(257 - line.size() / unit);
  return head + data + line;
}

static std::string convert(const std::string& raster, bool expected = true) {
  StringPrint out;
  IPPRasterToPDF converter;
  converter.pdf().setImageCompression(false);
  CHECK(converter.begin(out));
  const uint8_t* data = reinterpret_cast<const uint8_t*>(raster.data());
  bool ok = true;
  for (size_t j = 0; j < raster.size() && ok; j += 100)
    ok = converter.write(data + j, raster.size() - j < 100 ? raster.size() - j : 100);
  CHECK_EQ(converter.end() && ok, expected);
  return out.text;
}

static bool hasData(const std::string& pdf, const std::string& line) {
  return pdf.find("stream\n" + line + line + "\nendstream") != std::string::npos;
}

static void testRaster() {
  std::string gray = "abcdefghi";
  std::string color = "abcdefghijklmnopqrstuvwxyz.";
  std::string pdf = convert("RaS2" + page(8, 18, gray) + page(24, 19, color));
  CHECK(hasData(pdf, gray));
  CHECK(hasData(pdf, color));
  CHECK_EQ(count(pdf, "/Type/Page/"), 2u);
  CHECK_EQ(count(pdf, "/Subtype/Image"), 2u);
  // 9 pixels with 150 dpi and 2 pixels with 300 dpi
  CHECK_EQ(count(pdf, "/MediaBox[0 0 4.32 0.48 ]"), 2u);

  // black: the values are inverted
  CHECK(hasData(convert("RaS2" + page(8, 3, std::string("\0\1\2\3\4\5\6\7\xFF", 9))),
                "\xFF\xFE\xFD\xFC\xFB\xFA\xF9\xF8" + std::string(1, 0)));
  CHECK(hasData(convert("RaS2" + page(1, 3, "\x0F\x80")), "\xF0\x7F"));
  // cyan, black, white, magenta with some black...
  std::string cmyk("\xFF\0\0\0" "\0\0\0\xFF" "\0\0\0\0" "\0\x80\0\x40", 16);
  std::string rgb("\0\xFF\xFF" "\0\0\0" "\xFF\xFF\xFF" "\xBF\x3F\xBF", 12);
  CHECK(hasData(convert("RaS2" + page(32, 6, cmyk + cmyk + cmyk.substr(0, 4))),
                rgb + rgb + rgb.substr(0, 3)));

  // errors
  std::string raster = "RaS2" + page(8, 18, gray);
  convert(raster.substr(0, raster.size() - 1), false);
  convert("something else", false);
  convert("", false);

  // the output is full
  class Full : public Print {
   public:
    size_t left = 200;
    size_t write(uint8_t) override { return left > 0 ? left--, 1 : 0; }
    size_t write(const uint8_t*, size_t len) override {
      size_t n = len < left ? len : left;
      left -= n;
      return n;
    }
  } full;
  IPPRasterToPDF converter;
  CHECK(converter.begin(full));
  std::string pages = "RaS2";
  for (int j = 0; j < 5; j++) pages += page(8, 18, gray);
  CHECK(!converter.write(reinterpret_cast<const uint8_t*>(pages.data()), pages.size()));
  CHECK(!converter.end());

  // the same object can be used again
  StringPrint out;
  CHECK(converter.begin(out));
  CHECK(converter.write(reinterpret_cast<const uint8_t*>(raster.data()), raster.size()));
  CHECK(converter.end());
}

/// File system in memory
struct MemoryFS {
  std::map<std::string, std::string> files;
  size_t capacity = 1000000;
  bool isMissing = false;
  bool isCloseFailing = false;
  int open_ = 0;

  class File : public Print {
   public:
    File(MemoryFS* fs = nullptr, const char* name = "") : fs_(fs), name_(name) {}
    explicit operator bool() const { return fs_ != nullptr; }
    size_t write(uint8_t c) override { return write(&c, 1); }
    size_t write(const uint8_t* data, size_t len) override {
      std::string& content = fs_->files[name_];
      if (content.size() + len > fs_->capacity) return 0;
      content.append(reinterpret_cast<const char*>(data), len);
      return len;
    }
    size_t size() const { return fs_->files[name_].size(); }
    // the last block is lost if there is no space: this is not reported
    void close() {
      if (fs_->isCloseFailing) fs_->files[name_].resize(size() / 2);
      fs_->open_--;
    }

   private:
    MemoryFS* fs_;
    std::string name_;
  };

  File open(const char* name, const char* mode) {
    if (strcmp(mode, "r") == 0) {
      if (!exists(name)) return File();
      open_++;
      return File(this, name);
    }
    CHECK(strcmp(mode, "w") == 0);
    CHECK(!exists(name));
    if (isMissing) return File();
    open_++;
    files[name] = "";
    return File(this, name);
  }
  bool exists(const char* name) { return files.count(name) > 0; }
  bool remove(const char* name) { return files.erase(name) > 0; }
};

/// Sends a job: provides the status of the response, or -1 without response
static int sendJob(IPPServer& server, const char* name, const char* format,
                   const std::string& data, size_t missing = 0,
                   const IPPAttribute* option = nullptr, size_t maxRead = 100000) {
  IPPMessage msg;
  msg.versionMajor = 1;
  msg.versionMinor = 1;
  msg.requestId = 1;
  msg.code = static_cast<uint16_t>(IPPOperation::PrintJob);
  msg.addGroup(IPPTag::Operation)
      .add(IPPAttribute("attributes-charset", IPPTag::Charset, "utf-8"))
      .add(IPPAttribute("attributes-natural-language", IPPTag::Language, "en"))
      .add(IPPAttribute::uri("printer-uri", "ipp://printer/ipp/print"))
      .add(IPPAttribute::nameValue("job-name", name));
  if (format != nullptr) msg.groups[0].add(IPPAttribute::mimeType("document-format", format));
  if (option != nullptr) msg.addGroup(IPPTag::Job).add(*option);
  std::string body = encode(msg) + data;
  MockPeer peer;
  peer.maxRead = maxRead;
  peer.incoming = "POST /ipp/print HTTP/1.1\r\nHost: printer\r\nContent-Type: application/ipp\r\nContent-Length: " +
                  std::to_string(body.size() + missing) + "\r\n\r\n" + body;
  MockClient client(peer);
  server.handleClient(client);
  size_t pos = peer.outgoing.find("\r\n\r\n");
  if (pos == std::string::npos) return -1;
  IPPMessage reply;
  CHECK(decode(peer.outgoing.substr(pos + 4), reply) == IPPReader::Result::Ok);
  return reply.code;
}

static void testStore() {
  MemoryFS fs;
  IPPServer server;
  server.setTimeout(50);
  IPPPDFStore store;
  std::string stored;
  store.onStored([&](IPPJob& job, const char* name) {
    CHECK(job.state == IPPJobState::Completed);
    stored = name;
  });
  store.begin(server, fs, "w", "/jobs/");

  // PDF is not changed
  CHECK_EQ(sendJob(server, "Quarterly report.docx", IPPFormat::Pdf, "%PDF test"), 0);
  CHECK(stored == "/jobs/Quarterly_report.pdf");
  CHECK(fs.files[stored] == "%PDF test");
  // existing files are not replaced
  CHECK_EQ(sendJob(server, "Quarterly report.docx", IPPFormat::Text, "Hello"), 0);
  CHECK(stored == "/jobs/Quarterly_report-2.pdf");
  CHECK_EQ(count(fs.files[stored], "(Hello)"), 1u);
  CHECK(fs.files["/jobs/Quarterly_report.pdf"] == "%PDF test");
  std::string raster = "RaS2" + page(8, 18, "abcdefghi");
  CHECK_EQ(sendJob(server, "photo", IPPFormat::PwgRaster, raster), 0);
  CHECK(stored == "/jobs/photo.pdf");
  CHECK_EQ(count(fs.files[stored], "/Subtype/Image"), 1u);

  // names
  const char* const names[][2] = {{"../../etc/passwd", "passwd"}, {"...", "document"},
      {"/", "document"}, {"..", "document"}, {"v1.2 notes", "v1_2_notes"},
      {"M\xC3\xA4rz", "M_rz"}, {"a\\b:c*d", "a_b_c_d"}};
  for (auto& name : names) {
    IPPJob job;
    job.name = name[0];
    CHECK(IPPPDFStore::baseName(job) == name[1]);
  }
  IPPJob job;
  job.name = std::string(200, 'x').c_str();
  CHECK_EQ(IPPPDFStore::baseName(job).length(), static_cast<size_t>(TINYIPP_MAX_FILE_NAME));
  for (int j = 0; j < 2; j++) sendJob(server, job.name.c_str(), IPPFormat::Pdf, "x");
  CHECK(stored == "/jobs/" + std::string(TINYIPP_MAX_FILE_NAME - 2, 'x') + "-2.pdf");

  // no incomplete files after errors, and all errors are logged
  StringPrint log;
  IPPLogger::instance().begin(log, IPPLogger::Warn);
  auto isLogged = [&](const char* text) {
    bool result = log.text.find(text) != std::string::npos;
    if (!result) printf("log: %s\n", log.text.c_str());
    log.text.clear();
    return result;
  };
  size_t existing = fs.files.size();
  stored.clear();
  sendJob(server, "broken", IPPFormat::PwgRaster, raster.substr(0, raster.size() - 1));
  CHECK(server.jobs().back().state == IPPJobState::Aborted);
  CHECK(log.text.find("E: job aborted: broken") != std::string::npos);
  CHECK(isLogged("E: raster: the document is incomplete"));
  CHECK(sendJob(server, "invalid", IPPFormat::PwgRaster, "no raster") != 0);
  CHECK(isLogged("E: raster: unknown format"));
  CHECK_EQ(sendJob(server, "lost", IPPFormat::Pdf, "%PDF", 100), -1);
  CHECK(server.jobs().back().state == IPPJobState::Aborted);
  CHECK(log.text.find("E: connection lost") != std::string::npos);
  CHECK(isLogged("E: receiving has failed: connection closed"));
  fs.capacity = 500;
  CHECK(sendJob(server, "full", IPPFormat::Pdf, std::string(1000, 'x')) != 0);
  CHECK(isLogged("E: could not write to the file /jobs/full.pdf"));
  sendJob(server, "full", IPPFormat::Text, "Hello");  // fails at the end
  CHECK(server.jobs().back().state == IPPJobState::Aborted);
  fs.isMissing = true;
  log.text.clear();
  CHECK(sendJob(server, "no card", IPPFormat::Pdf, "x") != 0);
  CHECK(isLogged("E: could not create the file /jobs/no_card.pdf"));
  CHECK_EQ(fs.files.size(), existing);
  CHECK(stored.empty());

  // rejected requests are warnings; there are no messages without errors
  CHECK(sendJob(server, "zip", "application/zip", "x") != 0);
  CHECK(isLogged("W: "));
  // errors which are only noticed at the end
  fs.isMissing = false;
  fs.capacity = 1000000;
  fs.isCloseFailing = true;
  log.text.clear();
  sendJob(server, "buffered", IPPFormat::Pdf, "%PDF-1.4 data");
  CHECK(server.jobs().back().state == IPPJobState::Aborted);
  CHECK(isLogged("E: could not write to the file /jobs/buffered.pdf"));
  CHECK_EQ(fs.files.size(), existing);
  CHECK(stored.empty());
  fs.isCloseFailing = false;

  // and it still works
  fs.isMissing = false;
  fs.capacity = 1000000;
  CHECK_EQ(sendJob(server, "last", IPPFormat::PwgRaster, raster), 0);
  CHECK(stored == "/jobs/last.pdf");
  CHECK(log.text.empty());
  IPPLogger::instance().end();
  CHECK_EQ(fs.open_, 0);
  CHECK(server.state() == IPPPrinterState::Idle);
}

/// The kind of the document, the pages and the paper size
static void testStoredContent() {
  MemoryFS fs;
  IPPServer server;
  IPPPDFStore store;
  std::string stored;
  store.onStored([&](IPPJob&, const char* name) { stored = name; });
  store.begin(server, fs, "w");
  auto print = [&](const char* format, const std::string& data,
                   const IPPAttribute* option = nullptr, size_t maxRead = 100000) {
    stored.clear();
    CHECK_EQ(sendJob(server, "test", format, data, 0, option, maxRead), 0);
    return stored.empty() ? std::string() : fs.files[stored];
  };
  auto pages = [](const std::string& pdf) { return count(pdf, "/Type/Page/"); };
  std::string raster = "RaS2" + page(8, 18, "abcdefghi");
  std::string pdf = "%PDF-1.4 content";

  // parameters of the mime type
  CHECK(print("application/pdf; version=1.7", pdf) == pdf);
  CHECK(print("Application/PDF ;version=1.7", "\n" + pdf) == "\n" + pdf);
  CHECK_EQ(count(print("image/pwg-raster;x=1", raster), "/Subtype/Image"), 1u);
  CHECK_EQ(count(print("text/plain; charset=utf-8", "Hello"), "(Hello)"), 1u);
  // without format, also if we receive only single bytes
  for (size_t maxRead : {1, 3, 1000}) {
    CHECK(print(nullptr, pdf, nullptr, maxRead) == pdf);
    CHECK_EQ(count(print(nullptr, raster, nullptr, maxRead), "/Subtype/Image"), 1u);
    CHECK_EQ(count(print(nullptr, "Hello World", nullptr, maxRead), "(Hello World)"), 1u);
    CHECK_EQ(count(print(nullptr, "Hi", nullptr, maxRead), "(Hi)"), 1u);
  }

  // form feeds
  CHECK_EQ(pages(print(IPPFormat::Text, "Hello\r\n\f")), 1u);
  CHECK_EQ(pages(print(IPPFormat::Text, "Hello\f\r\n")), 1u);
  CHECK_EQ(pages(print(IPPFormat::Text, "One\fTwo\f")), 2u);
  CHECK_EQ(pages(print(IPPFormat::Text, "One\f\n\fThree")), 3u);
  CHECK_EQ(pages(print(IPPFormat::Text, "One\f\n\nTwo")), 2u);

  // paper size
  auto hasSize = [](const std::string& text, const char* size) {
    bool result = text.find(std::string("/MediaBox[0 0 ") + size + " ]") != std::string::npos;
    if (!result) printf("%s\n", text.c_str());
    return result;
  };
  CHECK(hasSize(print(IPPFormat::Text, "Hello"), "595.276 841.89"));
  IPPAttribute letter = IPPAttribute::keyword("media", "na_letter_8.5x11in");
  CHECK(hasSize(print(IPPFormat::Text, "Hello", &letter), "612 792"));
  IPPAttribute column("media-col", IPPValue::collection({IPPAttribute("media-size",
      IPPValue::collection({IPPAttribute::integer("x-dimension", 21590),
                            IPPAttribute::integer("y-dimension", 27940)}))}));
  CHECK(hasSize(print(IPPFormat::Text, "Hello", &column), "612 792"));
  server.setMedia({"na_letter_8.5x11in"});
  CHECK(hasSize(print(IPPFormat::Text, "Hello"), "612 792"));
  // raster pages have their own size
  CHECK(hasSize(print(IPPFormat::PwgRaster, raster), "4.32 0.48"));
}

int main() {
  testClient();
  testRaster();
  testStore();
  testStoredContent();
  return testResult();
}
