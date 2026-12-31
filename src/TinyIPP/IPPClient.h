/**
 * @file IPPClient.h
 * @brief IPP print client
 */
#pragma once

#include <Arduino.h>
#include <Client.h>

#include <initializer_list>
#include <vector>

#include "IPPCodec.h"
#include "IPPHttp.h"
#include "IPPLogger.h"

/// The parts of a printer uri, e.g. ipp://192.168.1.20:631/ipp/print
struct IPPUri {
  String scheme = "ipp";
  String host;
  uint16_t port = IPP_DEFAULT_PORT;
  String path = "/ipp/print";

  /// Supports ipp, ipps, http, https. Only the host is mandatory.
  bool parse(const char* text) {
    *this = IPPUri();
    String rest = text != nullptr ? text : "";
    rest.trim();
    int pos = rest.indexOf("://");
    if (pos >= 0) {
      scheme = rest.substring(0, pos);
      scheme.toLowerCase();
      rest = rest.substring(pos + 3);
      if (scheme == "http") {
        port = 80;
      } else if (scheme == "https") {
        port = 443;
      } else if (scheme != "ipp" && scheme != "ipps") {
        return false;
      }
    }
    pos = rest.indexOf('/');
    if (pos >= 0) {
      path = rest.substring(pos);
      rest = rest.substring(0, pos);
    }
    for (size_t j = 0; j < path.length(); j++) {
      // would break the http header
      if (static_cast<uint8_t>(path[j]) <= ' ') return false;
    }
    pos = rest.lastIndexOf('@');
    if (pos >= 0) rest = rest.substring(pos + 1);
    int bracket = rest.lastIndexOf(']');
    int colon = rest.lastIndexOf(':');
    if (colon > bracket) {
      long number = rest.substring(colon + 1).toInt();
      if (number <= 0 || number > 65535) return false;
      port = static_cast<uint16_t>(number);
      rest = rest.substring(0, colon);
    }
    host = rest;
    for (size_t j = 0; j < host.length(); j++)
      if (static_cast<uint8_t>(host[j]) <= ' ') return false;
    return host.length() > 0;
  }

  /// Host with port, as needed for the http header
  String authority() const {
    String result = host;
    result += ":";
    result += String(static_cast<unsigned int>(port));
    return result;
  }

  bool isSecure() const { return scheme == "ipps" || scheme == "https"; }

  /// The uri which identifies the printer in the requests
  String printerUri() const {
    String result = isSecure() ? "ipps://" : "ipp://";
    result += authority();
    result += path;
    return result;
  }
};

/// Options of a print job. Only the options that are set are sent.
struct IPPJobOptions {
  String jobName = "Arduino";
  int copies = 0;
  String media;             ///< e.g. "iso_a4_210x297mm"
  String sides;             ///< "one-sided", "two-sided-long-edge", ...
  String colorMode;         ///< "auto", "monochrome", "color"
  int quality = 0;          ///< 3 = draft, 4 = normal, 5 = high
  int orientation = 0;      ///< 3 = portrait, 4 = landscape
  bool fidelity = false;    ///< reject the job if an option is not supported
  std::vector<IPPAttribute> other;  ///< any other job attributes
};

/// Description and state of a printer
struct IPPPrinterInfo {
  String name;
  String info;
  String location;
  String makeAndModel;
  IPPPrinterState state = IPPPrinterState::Idle;
  std::vector<String> stateReasons;
  bool acceptingJobs = false;
  bool color = false;
  int32_t queuedJobs = 0;
  std::vector<String> formats;
  std::vector<String> media;

  bool supportsFormat(const char* mime) const {
    for (const String& format : formats)
      if (format.equalsIgnoreCase(mime)) return true;
    return false;
  }
};

/// State of a job
struct IPPJobInfo {
  int32_t id = 0;
  String name;
  String user;
  IPPJobState state = IPPJobState::Pending;
  std::vector<String> stateReasons;
  bool isFinal() const { return ippIsFinal(state); }
};

/**
 * @brief Prints on network printers and on CUPS queues.
 *
 * It works with any Arduino Client: WiFiClient, EthernetClient or with TLS
 * e.g. WiFiClientSecure for ipps. Each request uses its own connection.
 *
 * @code
 * WiFiClient tcp;
 * IPPClient printer(tcp);
 *
 * printer.begin("ipp://192.168.1.20/ipp/print");
 * int32_t id = printer.print("Hello World\f", IPPFormat::Text);
 * if (id < 0) Serial.println(printer.errorMessage());
 * @endcode
 *
 * A document can also be generated on the fly, because the class is a Print:
 * @code
 * printer.beginJob(IPPFormat::Text);
 * printer.println("Temperature: 21.5");
 * int32_t id = printer.endJob();
 * @endcode
 *
 * @tparam Allocator for the attributes: the default uses the PSRAM if possible
 */
template <class Allocator = IPPAllocatorPSRAM<>>
class IPPClientT : public Print {
 public:
  /// The data types use the same allocator
  using Message = IPPMessageT<Allocator>;
  using Group = IPPGroupT<Allocator>;
  using Attribute = IPPAttributeT<Allocator>;
  using Value = IPPValueT<Allocator>;

  explicit IPPClientT(Client& client)
      : client_(client), input_(client), output_(client) {}

  /// Defines the printer: nothing is sent yet. False if the uri is invalid.
  bool begin(const char* uri) {
    isValid_ = uri_.parse(uri);
    if (!isValid_) setError("Invalid printer uri");
    return isValid_;
  }

  /// Defines the printer with the individual parts
  bool begin(const char* host, uint16_t port, const char* path = "/ipp/print") {
    String uri = "ipp://";
    uri += host;
    uri += ":";
    uri += String(static_cast<unsigned int>(port));
    uri += path;
    return begin(uri.c_str());
  }

  const IPPUri& uri() const { return uri_; }

  /// Name which is reported as owner of the jobs
  void setUserName(const char* user) { user_ = user; }
  /// Maximum time to wait for the printer in ms
  void setTimeout(uint32_t ms) { timeout_ = ms; }
  /// Maximum size of the attributes in a response
  void setMaxResponseBytes(size_t bytes) { maxResponseBytes_ = bytes; }
  /// IPP version of the requests: 1.1 is supported by all printers
  void setVersion(uint8_t major, uint8_t minor) {
    major_ = major;
    minor_ = minor;
  }

  // ---- Printing

  using Print::print;

  /// Prints a text. Returns the job id or -1 on error.
  int32_t print(const char* text, const char* format,
                const IPPJobOptions& options = IPPJobOptions()) {
    return print(reinterpret_cast<const uint8_t*>(text), strlen(text), format,
                 options);
  }

  /// Prints data in memory. Returns the job id or -1 on error.
  int32_t print(const uint8_t* data, size_t len, const char* format,
                const IPPJobOptions& options = IPPJobOptions()) {
    if (!beginJob(format, options, static_cast<int32_t>(len))) return -1;
    write(data, len);
    return endJob();
  }

  /**
   * @brief Prints from a stream, e.g. a file. Returns the job id or -1.
   * @param stream source of the document
   * @param size number of bytes; if it is negative we print until the stream
   * does not provide any data for the time defined with setTimeout()
   * @param format mime type of the document
   * @param options options of the job
   */
  int32_t print(Stream& stream, int32_t size, const char* format,
                const IPPJobOptions& options = IPPJobOptions()) {
    if (!beginJob(format, options, size)) return -1;
    uint8_t buffer[64];
    int32_t open = size;
    uint32_t start = millis();
    while (output_.isOk() && (size < 0 || open > 0)) {
      int available = stream.available();
      if (available <= 0) {
        if (millis() - start >= timeout_) break;
        delay(1);
        continue;
      }
      size_t n = sizeof(buffer);
      if (static_cast<size_t>(available) < n) n = static_cast<size_t>(available);
      if (size >= 0 && static_cast<size_t>(open) < n) n = static_cast<size_t>(open);
      n = stream.readBytes(buffer, n);
      write(buffer, n);
      open -= static_cast<int32_t>(n);
      if (n > 0) start = millis();
    }
    return endJob();
  }

  /**
   * @brief Starts a print job: the document is written with the Print methods.
   * @param format mime type of the document
   * @param options options of the job
   * @param size length of the document if it is known: otherwise the data is
   * sent with chunked encoding
   */
  bool beginJob(const char* format,
                const IPPJobOptions& options = IPPJobOptions(),
                int32_t size = -1) {
    Message request = createRequest(IPPOperation::PrintJob);
    addJob(request, format, options);
    isJob_ = send(request, true, size);
    jobSize_ = size;
    written_ = 0;
    return isJob_;
  }

  size_t write(uint8_t value) override { return write(&value, 1); }

  size_t write(const uint8_t* data, size_t len) override {
    if (!isJob_) return 0;
    if (jobSize_ >= 0 &&
        len > static_cast<size_t>(jobSize_) - written_) {
      // must not be more than announced
      len = static_cast<size_t>(jobSize_) - written_;
    }
    size_t result = output_.write(data, len);
    written_ += result;
    return result;
  }
  using Print::write;

  /// Ends the document. Returns the job id or -1 on error.
  int32_t endJob() {
    if (!isJob_) return -1;
    isJob_ = false;
    if (jobSize_ >= 0 && written_ < static_cast<size_t>(jobSize_) &&
        output_.isOk()) {
      client_.stop();
      setError("The document is shorter than announced");
      return -1;
    }
    Message response;
    if (!receive(response)) return -1;
    const Attribute* id = response.find(IPPTag::Job, "job-id");
    if (id == nullptr) {
      setError("No job-id in the response");
      return -1;
    }
    return id->asInt(-1);
  }

  /// Closes the connection instead of endJob(), so that the printer gets an
  /// incomplete request: e.g. if the document could not be created
  void abortJob() {
    if (!isJob_) return;
    isJob_ = false;
    client_.stop();
    setError("The job was aborted");
  }

  /// Checks if the printer would accept the job, without printing
  bool validateJob(const char* format,
                   const IPPJobOptions& options = IPPJobOptions()) {
    Message request = createRequest(IPPOperation::ValidateJob);
    addJob(request, format, options);
    Message response;
    return execute(request, response);
  }

  // ---- Information

  bool getPrinterInfo(IPPPrinterInfo& info) {
    info = IPPPrinterInfo();
    Message response;
    if (!getPrinterAttributes(
            {"printer-name", "printer-info", "printer-location",
             "printer-make-and-model", "printer-state", "printer-state-reasons",
             "printer-is-accepting-jobs", "color-supported", "queued-job-count",
             "document-format-supported", "media-supported"},
            response))
      return false;
    const Group* printer = response.group(IPPTag::Printer);
    if (printer == nullptr) return setError("No printer in the response");
    info.name = printer->getString("printer-name");
    info.info = printer->getString("printer-info");
    info.location = printer->getString("printer-location");
    info.makeAndModel = printer->getString("printer-make-and-model");
    info.state = static_cast<IPPPrinterState>(printer->getInt("printer-state", 3));
    copyValues(*printer, "printer-state-reasons", info.stateReasons);
    info.acceptingJobs = printer->getBool("printer-is-accepting-jobs");
    info.color = printer->getBool("color-supported");
    info.queuedJobs = printer->getInt("queued-job-count");
    copyValues(*printer, "document-format-supported", info.formats);
    copyValues(*printer, "media-supported", info.media);
    return true;
  }

  /// Requests any attributes: see group(IPPTag::Printer) of the response
  bool getPrinterAttributes(std::initializer_list<const char*> names,
                            Message& response) {
    Message request = createRequest(IPPOperation::GetPrinterAttributes);
    if (names.size() > 0)
      request.groups[0].add(Attribute::keyword("requested-attributes", names));
    return execute(request, response);
  }

  // ---- Jobs

  bool getJob(int32_t id, IPPJobInfo& info) {
    Message request = createJobRequest(IPPOperation::GetJobAttributes, id);
    addJobAttributes(request);
    Message response;
    if (!execute(request, response)) return false;
    const Group* job = response.group(IPPTag::Job);
    if (job == nullptr) return setError("No job in the response");
    copyJob(*job, info);
    return true;
  }

  /// Provides the active or the completed jobs
  bool getJobs(std::vector<IPPJobInfo>& jobs, bool completed = false,
               int32_t limit = 0) {
    jobs.clear();
    Message request = createRequest(IPPOperation::GetJobs);
    Group& operation = request.groups[0];
    if (limit > 0) operation.add(Attribute::integer("limit", limit));
    operation.add(Attribute::keyword(
        "which-jobs", completed ? "completed" : "not-completed"));
    addJobAttributes(request);
    Message response;
    if (!execute(request, response)) return false;
    for (const Group& group : response.groups) {
      if (group.tag != IPPTag::Job) continue;
      jobs.push_back(IPPJobInfo());
      copyJob(group, jobs.back());
    }
    return true;
  }

  bool cancelJob(int32_t id) {
    Message response;
    return execute(createJobRequest(IPPOperation::CancelJob, id), response);
  }

  /// Waits until the job is final. Returns true if it was completed.
  bool waitForJob(int32_t id, uint32_t timeoutMs = 60000,
                  uint32_t intervalMs = 1000) {
    uint32_t start = millis();
    while (true) {
      IPPJobInfo info;
      if (!getJob(id, info)) return false;
      if (info.state == IPPJobState::Completed) return true;
      if (info.isFinal()) return setError(ippJobStateText(info.state));
      if (millis() - start >= timeoutMs)
        return setError("Timeout: the job is not completed");
      delay(intervalMs);
    }
  }

  /// Asks the printer to make itself noticeable
  bool identify() {
    Message response;
    return execute(createRequest(IPPOperation::IdentifyPrinter), response);
  }

  // ---- Any other operation

  /// Creates a request which has the mandatory attributes
  Message createRequest(IPPOperation operation) {
    Message request;
    request.versionMajor = major_;
    request.versionMinor = minor_;
    request.code = static_cast<uint16_t>(operation);
    request.requestId = requestId_;
    requestId_ = requestId_ == 0x7FFFFFFF ? 1 : requestId_ + 1;
    request.addGroup(IPPTag::Operation)
        .add(Attribute("attributes-charset", IPPTag::Charset, "utf-8"))
        .add(Attribute("attributes-natural-language", IPPTag::Language, "en"))
        .add(Attribute::uri("printer-uri", uri_.printerUri().c_str()));
    return request;
  }

  /// Sends a request without document and waits for the response
  bool execute(const Message& request, Message& response) {
    if (isJob_) return setError("A job is active: call endJob()");
    return send(request, false, 0) && receive(response);
  }

  // ---- Errors

  /// Status of the last response
  IPPStatus status() const { return status_; }
  /// HTTP status of the last response: 0 if there was none
  int httpStatus() const { return httpStatus_; }
  /// Explains why the last call has failed: empty if it was successful
  const char* errorMessage() const { return error_.c_str(); }

 private:
  Client& client_;
  IPPHttpInput input_;
  IPPHttpOutput output_;
  IPPUri uri_;
  bool isValid_ = false;
  String user_ = "arduino";
  uint32_t timeout_ = 10000;
  size_t maxResponseBytes_ = 32768;
  uint8_t major_ = 1;
  uint8_t minor_ = 1;
  int32_t requestId_ = 1;
  bool isJob_ = false;
  int32_t jobSize_ = -1;
  size_t written_ = 0;
  IPPStatus status_ = IPPStatus::Ok;
  int httpStatus_ = 0;
  String error_;

  bool setError(const char* message) {
    error_ = message;
    ippLogError(message);
    return false;
  }

  void addUser(Message& request) {
    request.groups[0].add(
        Attribute::nameValue("requesting-user-name", user_.c_str()));
  }

  void addJob(Message& request, const char* format,
              const IPPJobOptions& options) {
    addUser(request);
    using A = Attribute;
    Group& operation = request.groups[0];
    operation.add(A::nameValue("job-name", options.jobName.c_str()));
    if (options.fidelity)
      operation.add(A::boolean("ipp-attribute-fidelity", true));
    if (format != nullptr && *format != 0)
      operation.add(A::mimeType("document-format", format));

    Group job(IPPTag::Job);
    if (options.copies > 0) job.add(A::integer("copies", options.copies));
    if (options.media.length() > 0)
      job.add(A::keyword("media", options.media.c_str()));
    if (options.sides.length() > 0)
      job.add(A::keyword("sides", options.sides.c_str()));
    if (options.colorMode.length() > 0)
      job.add(A::keyword("print-color-mode", options.colorMode.c_str()));
    if (options.quality > 0)
      job.add(A::enumeration("print-quality", options.quality));
    if (options.orientation > 0)
      job.add(A::enumeration("orientation-requested", options.orientation));
    for (const IPPAttribute& attribute : options.other) job.add(attribute);
    if (!job.attributes.empty()) request.groups.push_back(job);
  }

  Message createJobRequest(IPPOperation operation, int32_t id) {
    Message request = createRequest(operation);
    request.groups[0].add(Attribute::integer("job-id", id));
    addUser(request);
    return request;
  }

  static void addJobAttributes(Message& request) {
    request.groups[0].add(Attribute::keyword(
        "requested-attributes",
        {"job-id", "job-name", "job-originating-user-name", "job-state",
         "job-state-reasons"}));
  }

  static void copyValues(const Group& group, const char* name,
                         std::vector<String>& result) {
    result.clear();
    const Attribute* attribute = group.find(name);
    if (attribute == nullptr) return;
    for (const Value& value : attribute->values)
      result.push_back(value.asString());
  }

  static void copyJob(const Group& group, IPPJobInfo& info) {
    info.id = group.getInt("job-id");
    info.name = group.getString("job-name");
    info.user = group.getString("job-originating-user-name");
    info.state = static_cast<IPPJobState>(group.getInt("job-state", 3));
    copyValues(group, "job-state-reasons", info.stateReasons);
  }

  /// Sends the request: for documents the data can be written afterwards
  bool send(const Message& request, bool hasDocument, int32_t size) {
    error_ = "";
    httpStatus_ = 0;
    status_ = IPPStatus::Ok;
    isJob_ = false;
    if (!isValid_) return setError("No valid printer uri: call begin()");
    client_.stop();
    if (!client_.connect(uri_.host.c_str(), uri_.port))
      return setError("Could not connect to the printer");
    client_.setTimeout(timeout_);
    input_.reset();
    input_.setTimeout(timeout_);
    output_.reset();
    output_.setTimeout(timeout_);

    IPPWriter(writeHeader(request, hasDocument, size)).message(request);
    // on errors we still try to get the response, which contains the reason
    return true;
  }

  Print& writeHeader(const Message& request, bool hasDocument,
                       int32_t size) {
    output_.print("POST ");
    output_.print(uri_.path);
    output_.print(" HTTP/1.1\r\nHost: ");
    output_.print(uri_.authority());
    output_.print("\r\nUser-Agent: TinyIPP/" TINYIPP_VERSION
                  " IPP/2.0\r\nContent-Type: application/ipp\r\n"
                  "Connection: close\r\n");
    if (hasDocument && size < 0) {
      output_.print("Transfer-Encoding: chunked\r\n\r\n");
      output_.beginChunked();
    } else {
      IPPCountingPrint counter;
      IPPWriter(counter).message(request);
      output_.print("Content-Length: ");
      output_.print(static_cast<unsigned long>(
          counter.count() + static_cast<size_t>(size > 0 ? size : 0)));
      output_.print("\r\n\r\n");
    }
    return output_;
  }

  bool receive(Message& response) {
    bool result = readResponse(response);
    client_.stop();
    return result;
  }

  bool readResponse(Message& response) {
    bool isSent = output_.finish();
    IPPHttpHeader header;
    do {
      if (!input_.readResponse(header))
        return setError(isSent ? "No valid response from the printer"
                               : "Sending has failed");
    } while (header.status < 200);  // e.g. 100 Continue
    httpStatus_ = header.status;
    if (header.status != 200) {
      String text = "HTTP status ";
      text += String(header.status);
      return setError(text.c_str());
    }
    if (header.chunked) {
      input_.beginBody(IPPHttpInput::Body::Chunked);
    } else if (header.hasLength) {
      input_.beginBody(IPPHttpInput::Body::Length, header.length);
    } else {
      input_.beginBody(IPPHttpInput::Body::UntilClose);
    }
    IPPReader reader(input_, maxResponseBytes_);
    switch (reader.read(response)) {
      case IPPReader::Result::Ok: break;
      case IPPReader::Result::TooLarge:
        return setError("The response is too large");
      default:
        return setError("Invalid response");
    }
    status_ = response.status();
    if (ippIsSuccess(status_)) return true;
    String text = ippStatusText(status_);
    const Attribute* message =
        response.find(IPPTag::Operation, "status-message");
    if (message != nullptr) {
      text += ": ";
      text += message->asString();
    }
    return setError(text.c_str());
  }
};

using IPPClient = IPPClientT<>;
