/**
 * @file IPPServer.h
 * @brief IPP print server
 */
#pragma once

#include <Arduino.h>
#include <Client.h>
#include <stdlib.h>

#include <functional>
#include <initializer_list>
#include <list>
#include <memory>
#include <vector>

#include "IPPCodec.h"
#include "IPPHttp.h"
#include "IPPJob.h"
#include "IPPLogger.h"
#include "IPPNetwork.h"

/**
 * @brief A network printer: receives print jobs and passes the documents to a
 * Print or to callbacks.
 *
 * @code
 * WiFiServer tcp(631);
 * IPPServer printer("My Printer");
 *
 * void setup() {
 *   // ... connect to the network
 *   printer.setFormats({IPPFormat::Text});
 *   printer.setOutput(Serial);
 *   printer.begin(tcp);
 * }
 * void loop() { printer.loop(); }
 * @endcode
 *
 * Everything is executed in loop(): a document is processed completely before
 * loop() returns. The class is not thread safe.
 *
 * @tparam Allocator for the attributes, jobs, connections and buffers: the
 * default uses the PSRAM if possible
 */
template <class Allocator = IPPAllocatorPSRAM<>>
class IPPServerT {
 public:
  /// The data types use the same allocator
  using Message = IPPMessageT<Allocator>;
  using Group = IPPGroupT<Allocator>;
  using Attribute = IPPAttributeT<Allocator>;
  using Value = IPPValueT<Allocator>;
  using Job = IPPJobT<Allocator>;
  using JobList = std::list<Job, typename std::allocator_traits<
                                     Allocator>::template rebind_alloc<Job>>;

  using JobCallback = std::function<void(Job& job)>;
  using JobStartCallback = std::function<bool(Job& job)>;
  using JobDataCallback =
      std::function<bool(Job& job, const uint8_t* data, size_t len)>;

  explicit IPPServerT(const char* name = "TinyIPP") : name_(name), info_(name) {}
  ~IPPServerT() { end(); }
  IPPServerT(const IPPServerT&) = delete;
  IPPServerT& operator=(const IPPServerT&) = delete;

  // ---- Description of the printer: to be defined before begin()

  void setName(const char* name) { name_ = name; }
  void setInfo(const char* info) { info_ = info; }
  void setLocation(const char* location) { location_ = location; }
  void setMakeAndModel(const char* model) { model_ = model; }
  /// Path of the printer uri: the default is "/ipp/print"
  void setPath(const char* path) { path_ = path; }
  /// Host (and port) in the uris. The default is the name used by the client.
  void setHost(const char* host) { host_ = host; }
  /// Unique id, e.g. "urn:uuid:01234567-89ab-cdef-0123-456789abcdef"
  void setUuid(const char* uuid) { uuid_ = uuid; }
  /// Announce ipps uris: to be used if the network provides TLS connections
  void setSecure(bool secure) { secure_ = secure; }
  /// Supported mime types: the first one is the default
  void setFormats(std::initializer_list<const char*> formats) {
    formats_.assign(formats.begin(), formats.end());
  }
  /// Supported media with PWG names: the first one is the default
  void setMedia(std::initializer_list<const char*> media) {
    media_.assign(media.begin(), media.end());
  }
  /// Margins that can not be printed, in 1/100 mm
  void setMargins(int top, int bottom, int left, int right) {
    margins_[0] = top;
    margins_[1] = bottom;
    margins_[2] = left;
    margins_[3] = right;
  }
  /// Resolution in dpi
  void setResolution(int dpi) { dpi_ = dpi; }
  void setColor(bool color) { color_ = color; }
  void setDuplex(bool duplex) { duplex_ = duplex; }
  /// The sketch must print the copies: see IPPJob::copies()
  void setMaxCopies(int copies) { maxCopies_ = copies < 1 ? 1 : copies; }
  void setPagesPerMinute(int pages) { pagesPerMinute_ = pages; }
  /// Adds a printer attribute or replaces the one which is generated
  void setAttribute(const Attribute& attribute) {
    for (Attribute& existing : custom_) {
      if (existing.name == attribute.name) {
        existing = attribute;
        return;
      }
    }
    custom_.push_back(attribute);
  }

  // ---- Limits

  /// Number of jobs which are remembered
  void setMaxJobs(size_t count) { maxJobs_ = count < 1 ? 1 : count; }
  /// Number of concurrent connections. Network chips support only a few.
  void setMaxConnections(size_t count) {
    maxConnections_ = count < 1 ? 1 : count;
  }
  /// Maximum time to wait for data in ms
  void setTimeout(uint32_t ms) { timeout_ = ms; }
  /// Time in ms after which an unused connection is closed
  void setKeepAlive(uint32_t ms) { keepAlive_ = ms; }
  /// Time in seconds to wait for the document after Create-Job
  void setJobTimeout(uint32_t seconds) { jobTimeout_ = seconds; }
  /// Maximum size of the attributes of a request
  void setMaxRequestBytes(size_t bytes) { maxRequestBytes_ = bytes; }

  // ---- Processing of the documents

  /// Writes the content of all documents to the output, e.g. a serial printer
  void setOutput(Print& out) { output_ = &out; }
  /// Called before the first data: return false to reject the job
  void onJobStart(JobStartCallback callback) { onStart_ = callback; }
  /// Called for each part of the document: return false to abort the job
  void onJobData(JobDataCallback callback) { onData_ = callback; }
  /// Called once per started job: after the last data or when it has failed
  void onJobEnd(JobCallback callback) { onEnd_ = callback; }
  /// Called for each change of the job state
  void onJobState(JobCallback callback) { onState_ = callback; }
  /// Called when a user wants to find the printer, e.g. blink a LED
  void onIdentify(std::function<void()> callback) { onIdentify_ = callback; }

  /**
   * @brief Defines when a job is completed: true (default) as soon as the
   * document was received; false if the sketch calls completeJob(), because the
   * printing takes longer. The printer is busy until then.
   */
  void setAutoComplete(bool active) { autoComplete_ = active; }

  // ---- Start and stop

  /**
   * @brief Starts the server on any network which provides a server class with
   * accept() or available(): e.g. WiFiServer, EthernetServer. Call it for each
   * network if you have more than one. The object must stay valid.
   */
  template <class ServerT>
  void begin(ServerT& tcpServer) {
    addNetwork(new IPPNetworkT<ServerT>(tcpServer));
  }

  /// Starts the server on a user defined network. The object must stay valid.
  void begin(IPPNetwork& network) { addNetwork(new NetworkReference(network)); }

  /// Closes all connections
  void end() {
    for (Connection& connection : connections_) connection.close();
    connections_.clear();
    for (auto& network : networks_) network->end();
    networks_.clear();
  }

  /// To be called in the Arduino loop
  void loop() {
    expireJobs();
    for (auto& network : networks_) acceptFrom(*network);
    for (auto it = connections_.begin(); it != connections_.end();) {
      if (serve(*it)) {
        ++it;
      } else {
        it->close();
        it = connections_.erase(it);
      }
    }
  }

  /**
   * @brief Alternative to begin() and loop(): processes the requests of a
   * connection which was accepted by the sketch, until it is closed.
   */
  void handleClient(Client& client) {
    std::shared_ptr<Exchange> exchange =
        std::allocate_shared<Exchange>(Allocator(), client);
    exchange->setTimeout(timeout_);
    client.setTimeout(timeout_);
    uint32_t start = millis();
    while (client.connected() || exchange->input.hasData()) {
      if (exchange->input.hasData()) {
        if (!processRequest(*exchange, true)) break;
        start = millis();
      } else if (millis() - start >= keepAlive_) {
        break;
      } else {
        delay(1);
      }
    }
    client.stop();
  }

  // ---- Control of the printer and the jobs

  /// false: new jobs are rejected
  void setAcceptingJobs(bool accepting) { accepting_ = accepting; }

  /**
   * @brief Reports a problem or that it was solved.
   * @param ready false: the printer is stopped and clients need to retry
   * @param reason keyword for printer-state-reasons, e.g. "media-empty",
   * "media-jam", "cover-open", "paused"
   */
  void setReady(bool ready, const char* reason = nullptr) {
    ready_ = ready;
    printerReason_ = reason != nullptr ? reason : (ready ? "none" : "paused");
  }

  IPPPrinterState state() const {
    if (!ready_) return IPPPrinterState::Stopped;
    return processingJob(0) != nullptr ? IPPPrinterState::Processing
                                       : IPPPrinterState::Idle;
  }

  /// The jobs, oldest first
  const JobList& jobs() const { return jobs_; }

  /// Finds a job by id: nullptr if it does not exist (any more)
  Job* job(int32_t id) {
    for (Job& j : jobs_)
      if (j.id == id) return &j;
    return nullptr;
  }

  /// Reports that the job was printed: see setAutoComplete()
  bool completeJob(int32_t id) {
    return finalizeJob(job(id), IPPJobState::Completed,
                       "job-completed-successfully");
  }
  /// Reports that the job has failed
  bool abortJob(int32_t id, const char* reason = "aborted-by-system") {
    return finalizeJob(job(id), IPPJobState::Aborted, reason);
  }
  /// Cancels the job
  bool cancelJob(int32_t id) {
    return finalizeJob(job(id), IPPJobState::Canceled,
                       "job-canceled-at-device");
  }

  /// Paper size of the job in 1/100 mm: the requested one or the default. Only
  /// available until the job is final.
  IPPMediaSize mediaSize(const Job& job) const {
    IPPMediaSize result;
    const Attribute* column = job.options.find("media-col");
    const Attribute* size =
        column != nullptr ? column->value().member("media-size") : nullptr;
    if (size != nullptr) {
      const Attribute* x = size->value().member("x-dimension");
      const Attribute* y = size->value().member("y-dimension");
      if (x != nullptr) result.x = x->asInt();
      if (y != nullptr) result.y = y->asInt();
    }
    if (!result) result = IPPMediaSize::parse(job.option("media"));
    if (!result && !media_.empty()) result = IPPMediaSize::parse(media_[0]);
    return result;
  }

  const char* path() const { return path_.c_str(); }

  /**
   * @brief Announces the printer with mDNS, so that clients can find it.
   * @param mdns the MDNS object of the ESP32, ESP8266 or RP2040 after begin()
   * @param port the port of the server
   */
  template <class MdnsT>
  void advertise(MdnsT& mdns, uint16_t port = IPP_DEFAULT_PORT) {
    const char* service = secure_ ? "ipps" : "ipp";
    mdns.addService(service, "tcp", port);
    String formats;
    for (const String& format : formats_) {
      if (formats.length() > 0) formats += ",";
      formats += format;
    }
    addText(mdns, service, "txtvers", "1");
    addText(mdns, service, "qtotal", "1");
    addText(mdns, service, "rp", path_.startsWith("/") ? path_.substring(1) : path_);
    addText(mdns, service, "ty", model_);
    addText(mdns, service, "note", location_);
    addText(mdns, service, "pdl", formats);
    addText(mdns, service, "Color", color_ ? "T" : "F");
    addText(mdns, service, "Duplex", duplex_ ? "T" : "F");
    if (uuid_.startsWith("urn:uuid:"))
      addText(mdns, service, "UUID", uuid_.substring(9));
  }

 private:
  template <class T>
  using Vector = IPPVector<T, Allocator>;

  /// Input and output for a client
  struct Exchange {
    Client& client;
    IPPHttpInput input;
    IPPHttpOutput output;
    explicit Exchange(Client& c) : client(c), input(c), output(c) {}
    void setTimeout(uint32_t ms) {
      input.setTimeout(ms);
      output.setTimeout(ms);
    }
  };

  struct Connection {
    std::unique_ptr<IPPConnection> connection;
    Exchange exchange;
    const IPPNetwork* network;
    uint32_t lastActivity;
    Connection(IPPConnection* c, const IPPNetwork* n)
        : connection(c), exchange(c->client()), network(n),
          lastActivity(millis()) {}
    void close() { connection->client().stop(); }
  };

  /// Makes a user defined network available without owning it
  class NetworkReference : public IPPNetwork {
   public:
    explicit NetworkReference(IPPNetwork& network) : network_(network) {}
    void begin() override { network_.begin(); }
    void end() override { network_.end(); }
    IPPConnection* accept() override { return network_.accept(); }
    bool isNewConnections() const override {
      return network_.isNewConnections();
    }

   private:
    IPPNetwork& network_;
  };

  /// Attributes which were requested by the client
  struct Filter {
    bool all = false;
    Vector<String> names;

    bool contains(const char* name) const {
      for (const String& n : names)
        if (n == name) return true;
      return false;
    }
    bool matches(const char* section, const String& name) const {
      return all || contains(name.c_str()) || contains(section);
    }
  };

  enum class Payload : uint8_t { None, Jobs, Printer };

  /// The IPP request which is processed and the information for the response
  struct Context {
    Message request;
    IPPHttpInput& body;
    const Group* operation = nullptr;
    String uri;      // of the printer
    String moreInfo;  // http url
    IPPStatus status = IPPStatus::Ok;
    String message;
    Vector<Attribute> unsupported;
    Payload payload = Payload::None;
    Vector<int32_t> jobIds;
    Filter filter;
    bool lost = false;  // the connection has failed: no response

    explicit Context(IPPHttpInput& input) : body(input) {}

    void fail(IPPStatus newStatus, const char* text = "") {
      status = newStatus;
      message = text;
      payload = Payload::None;
      jobIds.clear();
      ippLogWarn(ippStatusText(newStatus), text);
    }
  };

  static constexpr const char* sectionPrinter = "printer-description";
  static constexpr const char* sectionJob = "job-description";
  static constexpr const char* sectionTemplate = "job-template";

  String name_;
  String info_;
  String location_;
  String model_ = "TinyIPP Printer";
  String path_ = "/ipp/print";
  String host_;
  String uuid_;
  bool secure_ = false;
  Vector<String> formats_{IPPFormat::OctetStream, IPPFormat::Text};
  Vector<String> media_{"iso_a4_210x297mm", "na_letter_8.5x11in"};
  int margins_[4] = {423, 423, 423, 423};
  int dpi_ = 300;
  bool color_ = false;
  bool duplex_ = false;
  int maxCopies_ = 1;
  int pagesPerMinute_ = 1;
  Vector<Attribute> custom_;

  size_t maxJobs_ = 10;
  size_t maxConnections_ = 3;
  uint32_t timeout_ = 5000;
  uint32_t keepAlive_ = 10000;
  uint32_t jobTimeout_ = 120;
  size_t maxRequestBytes_ = 8192;

  Print* output_ = nullptr;
  JobStartCallback onStart_;
  JobDataCallback onData_;
  JobCallback onEnd_;
  JobCallback onState_;
  std::function<void()> onIdentify_;

  bool autoComplete_ = true;
  bool accepting_ = true;
  bool ready_ = true;
  String printerReason_ = "none";
  Vector<std::unique_ptr<IPPNetwork>> networks_;
  std::list<Connection, typename std::allocator_traits<
                            Allocator>::template rebind_alloc<Connection>>
      connections_;
  JobList jobs_;
  int32_t nextJobId_ = 1;
  uint32_t lastMillis_ = 0;
  uint64_t uptimeMillis_ = 0;

  // ---- connections

  template <class MdnsT>
  static void addText(MdnsT& mdns, const char* service, const char* key,
                      const String& value) {
    if (value.length() > 0)
      mdns.addServiceTxt(service, "tcp", key, value.c_str());
  }

  void addNetwork(IPPNetwork* network) {
    networks_.emplace_back(network);
    network->begin();
    ippLogInfo("server started", path_.c_str());
  }

  void acceptFrom(IPPNetwork& network) {
    if (connections_.size() >= maxConnections_) return;
    if (!network.isNewConnections()) {
      for (const Connection& connection : connections_)
        if (connection.network == &network) return;
    }
    IPPConnection* accepted = network.accept();
    if (accepted == nullptr) return;
    connections_.emplace_back(accepted, &network);
    connections_.back().exchange.setTimeout(timeout_);
    ippLogDebug("new connection");
  }

  /// Processes the next request: returns false if the connection is finished
  bool serve(Connection& connection) {
    Client& client = connection.connection->client();
    // some implementations of available() wait for data
    client.setTimeout(1);
    bool hasData = connection.exchange.input.hasData();
    client.setTimeout(timeout_);
    if (!hasData) {
      return client.connected() &&
             millis() - connection.lastActivity < keepAlive_;
    }
    // no idle connections if a new client could not connect any more
    bool canKeep = connections_.size() < maxConnections_;
    bool keep = processRequest(connection.exchange, canKeep);
    connection.lastActivity = millis();
    return keep;
  }

  // ---- HTTP

  bool processRequest(Exchange& exchange, bool canKeep) {
    IPPHttpHeader header;
    exchange.output.reset();
    if (!exchange.input.readRequest(header)) {
      ippLogWarn("invalid HTTP request");
      sendStatus(exchange, "400 Bad Request", false);
      return false;
    }
    ippLogDebug(header.method.c_str(), header.path.c_str());
    bool keep = canKeep && header.isKeepAlive();

    if (header.chunked) {
      exchange.input.beginBody(IPPHttpInput::Body::Chunked);
    } else {
      exchange.input.beginBody(IPPHttpInput::Body::Length, header.length);
    }

    const char* error = nullptr;
    bool isPost = header.method == "POST";
    if (header.method == "GET" || header.method == "HEAD") {
      if (!exchange.input.drain()) return false;
      if (isPath(header.path)) return sendPage(exchange, header, keep) && keep;
      error = "404 Not Found";
    } else if (header.method == "OPTIONS") {
      error = "200 OK";
    } else if (!isPost) {
      error = "405 Method Not Allowed";
    } else if (!isPath(header.path)) {
      error = "404 Not Found";
    } else if (!isType(header.contentType, "application/ipp")) {
      error = "415 Unsupported Media Type";
    } else if (header.contentEncoding.length() > 0 &&
               !header.contentEncoding.equalsIgnoreCase("identity")) {
      error = "415 Unsupported Media Type";
    } else if (!header.chunked && !header.hasLength) {
      error = "411 Length Required";
    }
    if (error != nullptr) {
      if (error[0] != '2') ippLogWarn(error, header.path.c_str());
      // the client does not send the body if we do not confirm it
      if (header.expectContinue) keep = false;
      if (!header.expectContinue && !exchange.input.drain()) return false;
      return sendStatus(exchange, error, keep) && keep;
    }

    if (header.expectContinue) {
      exchange.output.print("HTTP/1.1 100 Continue\r\n\r\n");
      if (!exchange.output.finish()) return false;
    }
    bool result = processIPP(exchange, header, keep) && keep;
    releaseJobs();
    return result;
  }

  /// The printer, one of its jobs or the root
  bool isPath(const String& path) const {
    if (path == "/" || path == path_) return true;
    return path.startsWith(path_) && path[path_.length()] == '/';
  }

  /// Compares mime types without the parameters
  static bool isType(const String& actual, const char* expected) {
    int end = actual.indexOf(';');
    String type = end < 0 ? actual : actual.substring(0, end);
    type.trim();
    return type.equalsIgnoreCase(expected);
  }

  static void beginResponse(Print& out, const char* status, bool keep) {
    out.print("HTTP/1.1 ");
    out.print(status);
    out.print("\r\nServer: TinyIPP/" TINYIPP_VERSION " IPP/2.0\r\n");
    out.print(keep ? "Connection: Keep-Alive\r\n" : "Connection: close\r\n");
    out.print("Cache-Control: no-cache\r\n");
  }

  static void endResponse(Print& out, const char* type, size_t len) {
    out.print("Content-Type: ");
    out.print(type);
    out.print("\r\nContent-Length: ");
    out.print(static_cast<unsigned long>(len));
    out.print("\r\n\r\n");
  }

  bool sendStatus(Exchange& exchange, const char* status, bool keep) {
    beginResponse(exchange.output, status, keep);
    exchange.output.print("Allow: GET, HEAD, OPTIONS, POST\r\n");
    endResponse(exchange.output, IPPFormat::Text, strlen(status));
    exchange.output.print(status);
    return exchange.output.finish();
  }

  bool sendPage(Exchange& exchange, const IPPHttpHeader& header, bool keep) {
    IPPCountingPrint counter;
    writePage(counter);
    beginResponse(exchange.output, "200 OK", keep);
    endResponse(exchange.output, "text/html; charset=utf-8", counter.count());
    if (header.method != "HEAD") writePage(exchange.output);
    return exchange.output.finish();
  }

  static void printHtml(Print& out, const String& text) {
    for (size_t j = 0; j < text.length(); j++) {
      char c = text[j];
      switch (c) {
        case '<': out.print("&lt;"); break;
        case '>': out.print("&gt;"); break;
        case '&': out.print("&amp;"); break;
        case '"': out.print("&quot;"); break;
        default: out.write(static_cast<uint8_t>(c));
      }
    }
  }

  void writePage(Print& out) const {
    out.print("<!DOCTYPE html><html><head><title>");
    printHtml(out, name_);
    out.print("</title></head><body><h1>");
    printHtml(out, name_);
    out.print("</h1><p>");
    printHtml(out, model_);
    out.print("</p><p>State: ");
    out.print(stateText());
    if (printerReason_ != "none") {
      out.print(" (");
      printHtml(out, printerReason_);
      out.print(")");
    }
    out.print("</p><table><tr><th>Job</th><th>Name</th><th>User</th><th>State</th></tr>");
    for (const Job& job : jobs_) {
      out.print("<tr><td>");
      out.print(static_cast<long>(job.id));
      out.print("</td><td>");
      printHtml(out, job.name);
      out.print("</td><td>");
      printHtml(out, job.user);
      out.print("</td><td>");
      out.print(ippJobStateText(job.state));
      out.print("</td></tr>");
    }
    out.print("</table></body></html>");
  }

  const char* stateText() const {
    switch (state()) {
      case IPPPrinterState::Idle: return "idle";
      case IPPPrinterState::Processing: return "processing";
      default: return "stopped";
    }
  }

  /// Host and port as seen by the client
  String authority(const IPPHttpHeader& header) const {
    if (host_.length() > 0) return host_;
    // this is part of our responses, so we accept only valid characters
    for (size_t j = 0; j < header.host.length(); j++) {
      char c = header.host[j];
      bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                (c >= 'A' && c <= 'Z') || c == '.' || c == '-' || c == '_' ||
                c == ':' || c == '[' || c == ']';
      if (!ok) return String("localhost");
    }
    return header.host.length() > 0 ? header.host : String("localhost");
  }

  // ---- IPP

  bool processIPP(Exchange& exchange, const IPPHttpHeader& header, bool keep) {
    std::shared_ptr<Context> owner =
        std::allocate_shared<Context>(Allocator(), exchange.input);
    Context& ctx = *owner;
    String host = authority(header);
    ctx.uri = secure_ ? "ipps://" : "ipp://";
    ctx.uri += host;
    ctx.uri += path_;
    ctx.moreInfo = secure_ ? "https://" : "http://";
    ctx.moreInfo += host;
    ctx.moreInfo += "/";

    IPPReader reader(exchange.input, maxRequestBytes_);
    switch (reader.read(ctx.request)) {
      case IPPReader::Result::Ok:
        if (validateRequest(ctx)) dispatch(ctx);
        break;
      case IPPReader::Result::TooLarge:
        ctx.fail(IPPStatus::RequestEntityTooLarge, "Too many attributes");
        break;
      default:
        ctx.fail(IPPStatus::BadRequest, "Invalid message");
        break;
    }
    // clients expect the response only after they have sent everything
    if (ctx.lost || !exchange.input.drain()) {
      ippLogError("connection lost");
      return false;
    }
    ippLogInfo("response:", ippStatusText(ctx.status));

    // The first pass determines the length, so we do not need any memory
    IPPCountingPrint counter;
    uint32_t now = uptime();
    writeResponse(counter, ctx, now);
    beginResponse(exchange.output, "200 OK", keep);
    endResponse(exchange.output, "application/ipp", counter.count());
    writeResponse(exchange.output, ctx, now);
    return exchange.output.finish();
  }

  bool validateRequest(Context& ctx) {
    const Message& request = ctx.request;
    if (request.versionMajor != 1 && request.versionMajor != 2) {
      ctx.fail(IPPStatus::VersionNotSupported);
      return false;
    }
    if (request.requestId <= 0) {
      ctx.fail(IPPStatus::BadRequest, "Invalid request-id");
      return false;
    }
    if (request.groups.empty() || request.groups[0].tag != IPPTag::Operation) {
      ctx.fail(IPPStatus::BadRequest, "Missing operation attributes");
      return false;
    }
    ctx.operation = &request.groups[0];
    const Vector<Attribute>& attributes = ctx.operation->attributes;
    if (attributes.size() < 2 || attributes[0].name != "attributes-charset" ||
        attributes[1].name != "attributes-natural-language") {
      ctx.fail(IPPStatus::BadRequest, "Missing charset or language");
      return false;
    }
    String charset = attributes[0].asString();
    if (!charset.equalsIgnoreCase("utf-8") &&
        !charset.equalsIgnoreCase("us-ascii")) {
      ctx.fail(IPPStatus::CharsetNotSupported);
      return false;
    }
    if (ctx.operation->find("printer-uri") == nullptr &&
        ctx.operation->find("job-uri") == nullptr) {
      ctx.fail(IPPStatus::BadRequest, "Missing printer-uri");
      return false;
    }
    return true;
  }

  void dispatch(Context& ctx) {
    switch (ctx.request.operation()) {
      case IPPOperation::PrintJob: return printJob(ctx);
      case IPPOperation::ValidateJob:
        checkJobRequest(ctx);
        return;
      case IPPOperation::CreateJob: return createJob(ctx);
      case IPPOperation::SendDocument: return sendDocument(ctx);
      case IPPOperation::CloseJob: return closeJob(ctx);
      case IPPOperation::CancelJob: return cancelJob(ctx);
      case IPPOperation::CancelMyJobs: return cancelMyJobs(ctx);
      case IPPOperation::GetJobAttributes: return getJobAttributes(ctx);
      case IPPOperation::GetJobs: return getJobs(ctx);
      case IPPOperation::GetPrinterAttributes:
        ctx.payload = Payload::Printer;
        requestedAttributes(ctx, "all");
        return;
      case IPPOperation::IdentifyPrinter:
        if (onIdentify_) {
          onIdentify_();
          return;
        }
        break;
      default:
        break;
    }
    ctx.fail(IPPStatus::OperationNotSupported);
  }

  static void requestedAttributes(Context& ctx, const char* defaultName) {
    const Attribute* requested = ctx.operation->find("requested-attributes");
    if (requested != nullptr) {
      for (const Value& v : requested->values)
        ctx.filter.names.push_back(v.asString());
    } else {
      ctx.filter.names.push_back(defaultName);
    }
    ctx.filter.all = ctx.filter.contains("all");
  }

  void writeResponse(Print& out, const Context& ctx, uint32_t now) const {
    IPPWriter writer(out);
    bool is2 = ctx.request.versionMajor == 2;
    writer.header(is2 ? 2 : 1, is2 ? 0 : 1, static_cast<uint16_t>(ctx.status),
                  ctx.request.requestId);
    writer.group(IPPTag::Operation);
    writer.attribute(
        Attribute("attributes-charset", IPPTag::Charset, "utf-8"));
    writer.attribute(
        Attribute("attributes-natural-language", IPPTag::Language, "en"));
    if (ctx.message.length() > 0)
      writer.attribute(Attribute::text("status-message", ctx.message.c_str()));
    if (!ctx.unsupported.empty()) {
      writer.group(IPPTag::UnsupportedGroup);
      for (const Attribute& a : ctx.unsupported) writer.attribute(a);
    }
    if (ctx.payload == Payload::Printer) {
      writer.group(IPPTag::Printer);
      printerAttributes(ctx, now,
                        [&](const char* section, const Attribute& a) {
                          if (ctx.filter.matches(section, a.name))
                            writer.attribute(a);
                        });
      if (ctx.filter.contains("media-col-database"))
        writer.attribute(mediaColumns("media-col-database"));
    } else if (ctx.payload == Payload::Jobs) {
      for (int32_t id : ctx.jobIds) {
        for (const Job& job : jobs_) {
          if (job.id == id) {
            writer.group(IPPTag::Job);
            writeJob(writer, job, ctx, now);
          }
        }
      }
    }
    writer.end();
  }

  // ---- printer attributes

  bool isCustom(const String& name) const {
    for (const Attribute& a : custom_)
      if (a.name == name) return true;
    return false;
  }

  bool hasFormat(const char* format) const {
    for (const String& f : formats_)
      if (f == format) return true;
    return false;
  }

  /// Provides all attributes of the printer to emit(section, attribute)
  template <class Emit>
  void printerAttributes(const Context& ctx, uint32_t now, Emit emit) const {
    const char* section = sectionPrinter;
    auto add = [&](const Attribute& a) {
      if (!isCustom(a.name)) emit(section, a);
    };
    using A = Attribute;

    add(A::uri("printer-uri-supported", ctx.uri.c_str()));
    add(A::keyword("uri-security-supported", secure_ ? "tls" : "none"));
    add(A::keyword("uri-authentication-supported", "requesting-user-name"));
    add(A::nameValue("printer-name", name_.c_str()));
    add(A::text("printer-info", info_.c_str()));
    add(A::text("printer-location", location_.c_str()));
    add(A::text("printer-make-and-model", model_.c_str()));
    add(A::uri("printer-more-info", ctx.moreInfo.c_str()));
    if (uuid_.length() > 0) add(A::uri("printer-uuid", uuid_.c_str()));
    add(A::text("printer-device-id", deviceId().c_str()));
    add(A::enumeration("printer-state", static_cast<int32_t>(state())));
    add(A::keyword("printer-state-reasons", printerReason_.c_str()));
    add(A::text("printer-state-message", stateText()));
    add(A::boolean("printer-is-accepting-jobs", accepting_));
    add(A::integer("printer-up-time", static_cast<int32_t>(now)));
    add(A::integer("queued-job-count", queuedJobs()));
    add(A::keyword("ipp-versions-supported", {"1.1", "2.0"}));
    add(operationsSupported());
    add(A("charset-configured", IPPTag::Charset, "utf-8"));
    add(A("charset-supported", IPPTag::Charset, {"utf-8", "us-ascii"}));
    add(A("natural-language-configured", IPPTag::Language, "en"));
    add(A("generated-natural-language-supported", IPPTag::Language, "en"));
    if (!formats_.empty())
      add(A::mimeType("document-format-default", formats_[0].c_str()));
    add(A("document-format-supported", IPPTag::MimeType, formats_));
    add(A::keyword("compression-supported", "none"));
    add(A::keyword("pdl-override-supported", "attempted"));
    add(A::boolean("color-supported", color_));
    add(A::integer("pages-per-minute", pagesPerMinute_));
    if (color_) add(A::integer("pages-per-minute-color", pagesPerMinute_));
    add(A::boolean("multiple-document-jobs-supported", false));
    add(A::integer("multiple-operation-time-out",
                   static_cast<int32_t>(jobTimeout_)));
    add(A::keyword("multiple-operation-time-out-action", "abort-job"));
    add(A::keyword("which-jobs-supported", {"completed", "not-completed"}));
    add(A::keyword("job-creation-attributes-supported",
                   {"copies", "finishings", "ipp-attribute-fidelity",
                    "job-name", "media", "media-col", "orientation-requested",
                    "output-bin", "print-color-mode", "print-quality",
                    "printer-resolution", "sides"}));
    if (onIdentify_) {
      add(A::keyword("identify-actions-default", "display"));
      add(A::keyword("identify-actions-supported", "display"));
    }
    if (hasFormat(IPPFormat::PwgRaster)) {
      add(A::resolution("pwg-raster-document-resolution-supported", dpi_, dpi_));
      add(A::keyword("pwg-raster-document-sheet-back", "normal"));
      A types = A::keyword("pwg-raster-document-type-supported",
                           {"black_1", "sgray_8"});
      if (color_) types.add(Value(IPPTag::Keyword, "srgb_8"));
      add(types);
    }

    section = sectionTemplate;
    add(A::integer("copies-default", 1));
    add(A::range("copies-supported", 1, maxCopies_));
    add(A::enumeration("finishings-default", 3));
    add(A::enumeration("finishings-supported", 3));
    add(A::enumeration("orientation-requested-default", 3));
    add(A::enumeration("orientation-requested-supported", {3, 4, 5, 6}));
    add(A::keyword("output-bin-default", "face-up"));
    add(A::keyword("output-bin-supported", "face-up"));
    add(A::keyword("print-color-mode-default", color_ ? "auto" : "monochrome"));
    A modes = A::keyword("print-color-mode-supported", {"auto", "monochrome"});
    if (color_) modes.add(Value(IPPTag::Keyword, "color"));
    add(modes);
    add(A::enumeration("print-quality-default", 4));
    add(A::enumeration("print-quality-supported", {3, 4, 5}));
    add(A::resolution("printer-resolution-default", dpi_, dpi_));
    add(A::resolution("printer-resolution-supported", dpi_, dpi_));
    add(A::keyword("sides-default", "one-sided"));
    A sides = A::keyword("sides-supported", "one-sided");
    if (duplex_) {
      sides.add(Value(IPPTag::Keyword, "two-sided-long-edge"));
      sides.add(Value(IPPTag::Keyword, "two-sided-short-edge"));
    }
    add(sides);
    if (!media_.empty()) {
      add(A::keyword("media-default", media_[0].c_str()));
      add(A("media-supported", IPPTag::Keyword, media_));
      add(A("media-ready", IPPTag::Keyword, media_));
      add(A::keyword("media-source-supported", "main"));
      add(A::keyword("media-type-supported", "stationery"));
      add(A::keyword("media-col-supported",
                     {"media-size", "media-top-margin", "media-bottom-margin",
                      "media-left-margin", "media-right-margin", "media-source",
                      "media-type"}));
      add(A::integer("media-top-margin-supported", margins_[0]));
      add(A::integer("media-bottom-margin-supported", margins_[1]));
      add(A::integer("media-left-margin-supported", margins_[2]));
      add(A::integer("media-right-margin-supported", margins_[3]));
      A sizes("media-size-supported");
      for (const String& m : media_) sizes.add(sizeValue(m));
      add(sizes);
      add(A("media-col-default", mediaColumn(media_[0])));
      add(mediaColumns("media-col-ready"));
    }

    for (const Attribute& a : custom_) {
      bool isTemplate = a.name.endsWith("-supported") ||
                        a.name.endsWith("-default") || a.name.endsWith("-ready");
      emit(isTemplate ? sectionTemplate : sectionPrinter, a);
    }
  }

  /// Description of the printer in the IEEE 1284 format
  String deviceId() const {
    String model = model_;
    model.replace(";", " ");
    String commands;
    if (hasFormat(IPPFormat::Pdf)) commands += "PDF,";
    if (hasFormat(IPPFormat::PostScript)) commands += "PS,";
    if (hasFormat(IPPFormat::PwgRaster)) commands += "PWGRaster,";
    commands += "TXT";
    String result = "MFG:TinyIPP;MDL:";
    result += model;
    result += ";CMD:";
    result += commands;
    result += ";";
    return result;
  }

  Attribute operationsSupported() const {
    Attribute result = Attribute::enumeration(
        "operations-supported",
        {static_cast<int32_t>(IPPOperation::PrintJob),
         static_cast<int32_t>(IPPOperation::ValidateJob),
         static_cast<int32_t>(IPPOperation::CreateJob),
         static_cast<int32_t>(IPPOperation::SendDocument),
         static_cast<int32_t>(IPPOperation::CancelJob),
         static_cast<int32_t>(IPPOperation::GetJobAttributes),
         static_cast<int32_t>(IPPOperation::GetJobs),
         static_cast<int32_t>(IPPOperation::GetPrinterAttributes),
         static_cast<int32_t>(IPPOperation::CancelMyJobs),
         static_cast<int32_t>(IPPOperation::CloseJob)});
    if (onIdentify_)
      result.add(Value::integer(
          static_cast<int32_t>(IPPOperation::IdentifyPrinter), IPPTag::Enum));
    return result;
  }

  static Value sizeValue(const String& media) {
    IPPMediaSize size = IPPMediaSize::parse(media);
    return Value::collection({Attribute::integer("x-dimension", size.x),
                              Attribute::integer("y-dimension", size.y)});
  }

  Value mediaColumn(const String& media) const {
    return Value::collection(
        {Attribute("media-size", sizeValue(media)),
         Attribute::integer("media-top-margin", margins_[0]),
         Attribute::integer("media-bottom-margin", margins_[1]),
         Attribute::integer("media-left-margin", margins_[2]),
         Attribute::integer("media-right-margin", margins_[3]),
         Attribute::keyword("media-source", "main"),
         Attribute::keyword("media-type", "stationery")});
  }

  Attribute mediaColumns(const char* attributeName) const {
    Attribute result(attributeName);
    for (const String& m : media_) result.add(mediaColumn(m));
    return result;
  }

  // ---- job attributes

  static String jobUri(const Context& ctx, int32_t id) {
    String result = ctx.uri;
    result += "/";
    result += String(static_cast<long>(id));
    return result;
  }

  static Attribute timeAttribute(const char* name, uint32_t time) {
    if (time == 0) return Attribute(name, Value(IPPTag::NoValue));
    return Attribute::integer(name, static_cast<int32_t>(time));
  }

  void writeJob(IPPWriter& writer, const Job& job, const Context& ctx,
                uint32_t now) const {
    using A = Attribute;
    auto add = [&](const Attribute& a) {
      if (ctx.filter.matches(sectionJob, a.name)) writer.attribute(a);
    };
    add(A::integer("job-id", job.id));
    add(A::uri("job-uri", jobUri(ctx, job.id).c_str()));
    add(A::uri("job-printer-uri", ctx.uri.c_str()));
    add(A::nameValue("job-name", job.name.c_str()));
    add(A::nameValue("job-originating-user-name", job.user.c_str()));
    add(A::enumeration("job-state", static_cast<int32_t>(job.state)));
    add(A::keyword("job-state-reasons", job.reason.c_str()));
    add(A::text("job-state-message", ippJobStateText(job.state)));
    add(timeAttribute("time-at-creation", job.createdAt));
    add(timeAttribute("time-at-processing", job.processingAt));
    add(timeAttribute("time-at-completed", job.completedAt));
    add(A::integer("job-printer-up-time", static_cast<int32_t>(now)));
    add(A::integer("number-of-documents", job.documents));
    add(A::integer("job-k-octets", static_cast<int32_t>(
                                       job.size / 1024 +
                                       (job.size % 1024 != 0 ? 1 : 0))));
    add(A::integer("job-impressions-completed", job.impressions));
    for (const Attribute& a : job.options.attributes)
      if (ctx.filter.matches(sectionTemplate, a.name)) writer.attribute(a);
  }

  // ---- operations

  /// Limits the length of texts from the client
  static String shortText(const String& text, const char* defaultText) {
    if (text.length() == 0) return String(defaultText);
    if (text.length() <= 255) return text;
    // do not cut utf-8 characters
    size_t end = 255;
    while (end > 0 && (static_cast<uint8_t>(text[end]) & 0xC0) == 0x80) end--;
    return text.substring(0, end);
  }

  bool checkFormat(Context& ctx) {
    String compression = ctx.operation->getString("compression");
    if (compression.length() > 0 && compression != "none") {
      ctx.fail(IPPStatus::CompressionNotSupported);
      return false;
    }
    String format = ctx.operation->getString("document-format");
    if (format.length() == 0) return true;
    for (const String& f : formats_)
      if (isType(format, f.c_str())) return true;
    ctx.fail(IPPStatus::DocumentFormatNotSupported);
    ctx.unsupported.push_back(*ctx.operation->find("document-format"));
    return false;
  }

  static bool isSupportedValue(const Value& v, const Attribute& supported) {
    for (const Value& s : supported.values) {
      if (s.tag == IPPTag::Range && v.tag == IPPTag::Integer) {
        if (v.asInt() >= s.asInt() && v.asInt() <= s.asUpper()) return true;
      } else if (v == s) {
        return true;
      }
    }
    return false;
  }

  /// media-col is supported if we have the size
  bool isSupportedMedia(const Value& column) const {
    const Attribute* size = column.member("media-size");
    if (size == nullptr) return true;
    const Attribute* x = size->value().member("x-dimension");
    const Attribute* y = size->value().member("y-dimension");
    if (x == nullptr || y == nullptr) return false;
    for (const String& m : media_) {
      IPPMediaSize s = IPPMediaSize::parse(m);
      if (s.x == x->asInt() && s.y == y->asInt()) return true;
    }
    return false;
  }

  /// Checks the values with the corresponding xxx-supported attributes
  bool isSupportedOption(const Context& ctx, const Attribute& option) const {
    if (option.name == "media-col") return isSupportedMedia(option.value());
    String name = option.name + "-supported";
    bool result = false;
    printerAttributes(ctx, 0, [&](const char*, const Attribute& a) {
      if (a.name != name) return;
      result = !option.values.empty();
      for (const Value& v : option.values)
        if (!isSupportedValue(v, a)) result = false;
    });
    return result;
  }

  /// Common checks of all operations which create a job
  bool checkJobRequest(Context& ctx) {
    if (!accepting_) {
      ctx.fail(IPPStatus::NotAcceptingJobs);
      return false;
    }
    if (!checkFormat(ctx)) return false;
    const Group* options = ctx.request.group(IPPTag::Job);
    if (options == nullptr) return true;
    for (const Attribute& option : options->attributes)
      if (!isSupportedOption(ctx, option)) ctx.unsupported.push_back(option);
    if (ctx.unsupported.empty()) return true;
    if (ctx.operation->getBool("ipp-attribute-fidelity")) {
      ctx.fail(IPPStatus::AttributesOrValuesNotSupported);
      return false;
    }
    ctx.status = IPPStatus::OkIgnoredOrSubstituted;
    return true;
  }

  Job* newJob(Context& ctx) {
    if (jobs_.size() >= maxJobs_) {
      // replace the oldest job which is not active any more
      auto it = jobs_.begin();
      while (it != jobs_.end() && !it->isFinal()) ++it;
      if (it == jobs_.end()) {
        ctx.fail(IPPStatus::TooManyJobs);
        return nullptr;
      }
      jobs_.erase(it);
    }
    jobs_.emplace_back();
    Job& job = jobs_.back();
    job.id = nextJobId_;
    nextJobId_ = nextJobId_ == 0x7FFFFFFF ? 1 : nextJobId_ + 1;
    job.name = shortText(ctx.operation->getString("job-name"), "Untitled");
    job.user =
        shortText(ctx.operation->getString("requesting-user-name"), "anonymous");
    job.createdAt = job.lastActivity = uptime();
    const Group* options = ctx.request.group(IPPTag::Job);
    if (options != nullptr) {
      for (const Attribute& option : options->attributes) {
        bool supported = true;
        for (const Attribute& a : ctx.unsupported)
          if (a.name == option.name) supported = false;
        if (supported) job.options.add(option);
      }
    }
    setDocument(ctx, job);
    return &job;
  }

  void setDocument(const Context& ctx, Job& job) {
    job.documentName =
        shortText(ctx.operation->getString("document-name"), "");
    job.format = shortText(ctx.operation->getString("document-format"),
                           formats_.empty() ? "" : formats_[0].c_str());
  }

  static void showJob(Context& ctx, const Job& job) {
    ctx.payload = Payload::Jobs;
    ctx.jobIds.assign(1, job.id);
    ctx.filter = Filter();
    for (const char* name : {"job-id", "job-uri", "job-state",
                             "job-state-reasons", "job-state-message"})
      ctx.filter.names.push_back(name);
  }

  /// Can the printer print now?
  bool checkIdle(Context& ctx, int32_t jobId) {
    if (ready_ && processingJob(jobId) == nullptr) return true;
    ctx.fail(IPPStatus::Busy);
    return false;
  }

  void printJob(Context& ctx) {
    if (!checkJobRequest(ctx) || !checkIdle(ctx, 0)) return;
    Vector<uint8_t> buffer(TINYIPP_BUFFER_SIZE);
    int len = ctx.body.readData(buffer.data(), buffer.size());
    if (len < 0) {
      ctx.lost = true;
      return;
    }
    if (len == 0) {
      ctx.fail(IPPStatus::BadRequest, "No document");
      return;
    }
    Job* job = newJob(ctx);
    if (job == nullptr) return;
    if (receive(ctx, *job, buffer, len)) {
      finishJob(*job);
      showJob(ctx, *job);
    }
  }

  void createJob(Context& ctx) {
    if (!checkJobRequest(ctx)) return;
    Job* job = newJob(ctx);
    if (job == nullptr) return;
    job->open = true;
    job->reason = "job-incoming";
    if (onState_) onState_(*job);
    showJob(ctx, *job);
  }

  void sendDocument(Context& ctx) {
    Job* job = requestedJob(ctx);
    if (job == nullptr) return;
    const Attribute* last = ctx.operation->find("last-document");
    if (last == nullptr || last->value().tag != IPPTag::Bool) {
      ctx.fail(IPPStatus::BadRequest, "Missing last-document");
      return;
    }
    if (!job->open) {
      ctx.fail(IPPStatus::NotPossible, "The job is closed");
      return;
    }
    if (!checkFormat(ctx) || !checkIdle(ctx, job->id)) return;
    job->lastActivity = uptime();

    Vector<uint8_t> buffer(TINYIPP_BUFFER_SIZE);
    int len = ctx.body.readData(buffer.data(), buffer.size());
    if (len < 0) {
      ctx.lost = true;
      return;
    }
    if (len > 0) {
      if (job->documents > 0) {
        ctx.fail(IPPStatus::MultipleDocumentsNotSupported);
        return;
      }
      setDocument(ctx, *job);
      if (!receive(ctx, *job, buffer, len)) return;
      job->lastActivity = uptime();
    } else if (!last->asBool()) {
      ctx.fail(IPPStatus::BadRequest, "No document");
      return;
    }
    if (last->asBool()) finishJob(*job);
    showJob(ctx, *job);
  }

  void closeJob(Context& ctx) {
    Job* job = requestedJob(ctx);
    if (job == nullptr) return;
    if (job->isFinal()) {
      ctx.fail(IPPStatus::NotPossible);
      return;
    }
    if (job->open) finishJob(*job);
    showJob(ctx, *job);
  }

  void cancelJob(Context& ctx) {
    Job* job = requestedJob(ctx);
    if (job == nullptr) return;
    if (!finalizeJob(job, IPPJobState::Canceled, "job-canceled-by-user"))
      ctx.fail(IPPStatus::NotPossible);
  }

  void cancelMyJobs(Context& ctx) {
    String user = ctx.operation->getString("requesting-user-name");
    const Attribute* ids = ctx.operation->find("job-ids");
    for (Job& job : jobs_) {
      bool selected = ids == nullptr;
      if (ids != nullptr) {
        for (const Value& id : ids->values)
          if (id.asInt() == job.id) selected = true;
      }
      if (selected && job.user == user)
        finalizeJob(&job, IPPJobState::Canceled, "job-canceled-by-user");
    }
  }

  void getJobAttributes(Context& ctx) {
    Job* job = requestedJob(ctx);
    if (job == nullptr) return;
    requestedAttributes(ctx, "all");
    ctx.payload = Payload::Jobs;
    ctx.jobIds.push_back(job->id);
  }

  void getJobs(Context& ctx) {
    String which = ctx.operation->getString("which-jobs");
    if (which.length() > 0 && which != "completed" && which != "not-completed") {
      ctx.fail(IPPStatus::AttributesOrValuesNotSupported);
      ctx.unsupported.push_back(*ctx.operation->find("which-jobs"));
      return;
    }
    bool completed = which == "completed";
    bool onlyMine = ctx.operation->getBool("my-jobs");
    String user = ctx.operation->getString("requesting-user-name");
    int32_t limit = ctx.operation->getInt("limit", 0x7FFFFFFF);
    requestedAttributes(ctx, "job-id");
    if (ctx.operation->find("requested-attributes") == nullptr)
      ctx.filter.names.push_back("job-uri");
    ctx.payload = Payload::Jobs;

    auto check = [&](const Job& job) {
      if (job.isFinal() == completed && (!onlyMine || job.user == user) &&
          static_cast<int32_t>(ctx.jobIds.size()) < limit)
        ctx.jobIds.push_back(job.id);
    };
    if (completed) {
      // newest first
      for (auto it = jobs_.rbegin(); it != jobs_.rend(); ++it) check(*it);
    } else {
      for (const Job& job : jobs_) check(job);
    }
  }

  /// Finds the job by job-id or job-uri
  Job* requestedJob(Context& ctx) {
    int32_t id = ctx.operation->getInt("job-id", 0);
    String uri = ctx.operation->getString("job-uri");
    if (uri.length() > 0) {
      id = static_cast<int32_t>(uri.substring(uri.lastIndexOf('/') + 1).toInt());
    }
    if (id <= 0) {
      ctx.fail(IPPStatus::BadRequest, "Missing job-id");
      return nullptr;
    }
    Job* result = job(id);
    if (result == nullptr) ctx.fail(IPPStatus::NotFound);
    return result;
  }

  // ---- processing of jobs

  /// Processes the document: the first bytes have already been read
  bool receive(Context& ctx, Job& job, Vector<uint8_t>& buffer, int len) {
    ippLogInfo("receiving job", job.name.c_str());
    setState(job, IPPJobState::Processing, "job-printing");
    if (job.isFinal()) {
      // canceled by the sketch in the state callback
      ctx.fail(IPPStatus::JobCanceled);
      return false;
    }
    if (onStart_ && !onStart_(job)) {
      // rejected before it was started, so there is no onJobEnd()
      setFinal(job, IPPJobState::Aborted, "aborted-by-system");
      ctx.fail(IPPStatus::JobCanceled, "The job was rejected");
      return false;
    }
    job.started = true;
    while (len > 0 && !job.isFinal()) {
      if (!deliver(job, buffer.data(), static_cast<size_t>(len))) {
        finalizeJob(&job, IPPJobState::Aborted, "aborted-by-system");
        ctx.fail(IPPStatus::DeviceError, "Printing has failed");
        return false;
      }
      job.size += static_cast<uint32_t>(len);
      len = ctx.body.readData(buffer.data(), buffer.size());
    }
    if (len < 0) {
      finalizeJob(&job, IPPJobState::Aborted, "aborted-by-system");
      ctx.lost = true;
      return false;
    }
    if (job.isFinal()) {
      // canceled by the sketch
      endJob(job);
      ctx.fail(IPPStatus::JobCanceled);
      return false;
    }
    job.documents++;
    return true;
  }

  bool deliver(Job& job, const uint8_t* data, size_t len) {
    if (onData_ && !onData_(job, data, len)) return false;
    if (output_ == nullptr) return true;
    uint32_t start = millis();
    while (len > 0) {
      size_t n = output_->write(data, len);
      if (n > 0 && n <= len) {
        data += n;
        len -= n;
        start = millis();
      } else if (millis() - start >= timeout_) {
        ippLogError("the output does not accept the data");
        return false;
      } else {
        delay(1);
      }
    }
    return true;
  }

  /// All documents were received
  void finishJob(Job& job) {
    job.open = false;
    if (autoComplete_ || !job.started) {
      finalizeJob(&job, IPPJobState::Completed, "job-completed-successfully");
    } else {
      endJob(job);
    }
  }

  void endJob(Job& job) {
    if (!job.started || job.ended) return;
    job.ended = true;
    if (onEnd_) onEnd_(job);
  }

  bool finalizeJob(Job* job, IPPJobState state, const char* reason) {
    if (job == nullptr || job->isFinal()) return false;
    setFinal(*job, state, reason);
    endJob(*job);
    return true;
  }

  void setFinal(Job& job, IPPJobState state, const char* reason) {
    job.open = false;
    job.completedAt = uptime();
    setState(job, state, reason);
  }

  void setState(Job& job, IPPJobState state, const char* reason) {
    job.state = state;
    job.reason = reason;
    if (state == IPPJobState::Processing && job.processingAt == 0)
      job.processingAt = uptime();
    if (state == IPPJobState::Aborted) {
      ippLogError("job aborted:", job.name.c_str());
    } else {
      ippLogInfo("job", ippJobStateText(state));
    }
    if (onState_) onState_(job);
  }

  const Job* processingJob(int32_t exceptId) const {
    for (const Job& job : jobs_)
      if (job.state == IPPJobState::Processing && job.id != exceptId)
        return &job;
    return nullptr;
  }

  int32_t queuedJobs() const {
    int32_t count = 0;
    for (const Job& job : jobs_)
      if (!job.isFinal()) count++;
    return count;
  }

  /// Finishes the jobs for which the client did not send (all) the documents
  void expireJobs() {
    uint32_t now = uptime();
    for (Job& job : jobs_) {
      if (!job.open || now - job.lastActivity < jobTimeout_) continue;
      if (job.documents > 0) {
        finishJob(job);
      } else {
        finalizeJob(&job, IPPJobState::Aborted, "aborted-by-system");
      }
    }
    releaseJobs();
  }

  /// The options are not needed any more: this limits the used memory
  void releaseJobs() {
    for (Job& job : jobs_)
      if (job.isFinal() && !job.options.attributes.empty())
        Vector<Attribute>().swap(job.options.attributes);
  }

  /// Seconds since the start, at least 1. Not affected by the millis() overflow.
  uint32_t uptime() {
    uint32_t now = millis();
    uptimeMillis_ += now - lastMillis_;
    lastMillis_ = now;
    return static_cast<uint32_t>(uptimeMillis_ / 1000) + 1;
  }
};

using IPPServer = IPPServerT<>;
