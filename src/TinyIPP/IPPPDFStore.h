/**
 * @file IPPPDFStore.h
 * @brief Stores the print jobs of a server as PDF files
 */
#pragma once

#include <string.h>

#include <functional>
#include <memory>
#include <utility>

#include "IPPRasterToPDF.h"
#include "IPPServer.h"

/// Maximum length of the generated names, without the extension: the SD library
/// of many boards supports only 8 characters, and LittleFS of the ESP8266 is
/// limited to 31 including the extension
#ifndef TINYIPP_MAX_FILE_NAME
#if defined(ESP32) || defined(ARDUINO_ARCH_RP2040) || defined(HOST)
#define TINYIPP_MAX_FILE_NAME 40
#elif defined(ESP8266)
#define TINYIPP_MAX_FILE_NAME 27
#else
#define TINYIPP_MAX_FILE_NAME 8
#endif
#endif

/**
 * @brief Virtual PDF printer: stores each job of an IPPServer as PDF file, with
 * the name of the job. PDF documents are stored as they are; finished pages
 * (PWG raster, URF) and plain text are converted.
 *
 * It works with SD, LittleFS and all other file systems which have the methods
 * open(name, mode), exists(name) and remove(name). The type of the document is
 * detected from its content, because clients do not always declare it.
 *
 * @code
 * IPPServer printer("PDF Printer");
 * IPPPDFStore store;
 *
 * store.onStored([](IPPJob& job, const char* file) { Serial.println(file); });
 * store.begin(printer, SD, FILE_WRITE);
 * printer.begin(tcp);
 * @endcode
 *
 * @tparam Allocator must be the same as for the server
 */
template <class Allocator = IPPAllocatorPSRAM<>>
class IPPPDFStoreT {
 public:
  using Server = IPPServerT<Allocator>;
  using Job = typename Server::Job;
  using StoredCallback = std::function<void(Job& job, const char* fileName)>;

  IPPPDFStoreT() = default;
  // the callbacks of the server refer to this object
  IPPPDFStoreT(const IPPPDFStoreT&) = delete;
  IPPPDFStoreT& operator=(const IPPPDFStoreT&) = delete;

  /**
   * @brief Defines the formats and the job callbacks of the server. Both the
   * server and the file system must stay valid.
   * @param server the printer
   * @param fileSystem e.g. SD or LittleFS: it must have been started
   * @param mode to open a new file: FILE_WRITE, or "w" for LittleFS
   * @param folder existing directory, which ends with a /
   */
  template <class FS, class Mode>
  void begin(Server& server, FS& fileSystem, Mode mode,
             const char* folder = "/") {
    server_ = &server;
    files_.reset(new FilesT<FS, Mode>(fileSystem, mode));
    folder_ = folder;
    // the first one is used if the client does not declare the format
    server.setFormats({IPPFormat::Text, IPPFormat::Pdf, IPPFormat::PwgRaster});
    server.setAutoComplete(false);  // a job is completed when the file is
    server.onJobStart([this](Job& job) { return start(job); });
    server.onJobData([this](Job& job, const uint8_t* data, size_t len) {
      return write(job, data, len);
    });
    server.onJobEnd([this](Job& job) { end(job); });
  }

  /// Called after a file was stored: the name includes the folder
  void onStored(StoredCallback callback) { onStored_ = callback; }

  /// Font for the plain text documents
  void setTextFont(PDFFont font, float size) {
    font_ = font;
    fontSize_ = size;
  }

  /// File name without folder and extension. It comes from the network, so we
  /// use only characters which are safe: in particular no '/' and no '.'
  static String baseName(const Job& job) {
    String text = job.name;
    if (text == "Untitled" && job.documentName.length() > 0)
      text = job.documentName;
    text = text.substring(text.lastIndexOf('/') + 1);
    int dot = text.lastIndexOf('.');
    // remove the extension, e.g. .docx
    if (dot > 0 && static_cast<int>(text.length()) - dot <= 5)
      text = text.substring(0, dot);
    String result;
    for (size_t j = 0; j < text.length(); j++) {
      if (result.length() >= TINYIPP_MAX_FILE_NAME) break;
      char c = text[j];
      if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '-') {
        result += c;
      } else if (result.length() > 0 && !result.endsWith("_")) {
        result += '_';
      }
    }
    return result.length() > 0 ? result : String("document");
  }

 private:
  /// The output file: hides the types of the file system
  class Files : public Print {
   public:
    virtual ~Files() = default;
    virtual bool open(const char* name) = 0;
    /// Returns false if the file does not contain everything
    virtual bool close() = 0;
    virtual bool exists(const char* name) = 0;
    virtual void remove(const char* name) = 0;
    using Print::write;
  };

  template <class FS, class Mode>
  class FilesT : public Files {
   public:
    FilesT(FS& fs, Mode mode) : fs_(fs), mode_(mode) {}
    bool open(const char* name) override {
      name_ = name;
      size_ = 0;
      file_ = fs_.open(name, mode_);
      return file_ ? true : false;
    }
    size_t write(uint8_t value) override { return write(&value, 1); }
    size_t write(const uint8_t* data, size_t len) override {
      size_t result = file_.write(data, len);
      if (result <= len) size_ += result;
      return result;
    }
    bool close() override {
      file_.close();
      // The last data is often written by close(), which does not report errors:
      // so we check the size of the file
      file_ = openToRead(fs_, 0);
      if (!file_) return false;
      bool result = static_cast<uint64_t>(file_.size()) == size_;
      file_.close();
      return result;
    }
    bool exists(const char* name) override { return fs_.exists(name); }
    void remove(const char* name) override { fs_.remove(name); }

   private:
    using FileT = decltype(std::declval<FS&>().open("", std::declval<Mode>()));
    FS& fs_;
    Mode mode_;
    String name_;
    uint64_t size_ = 0;  // written bytes
    FileT file_;

    /// SD: reading is the default (GCC 7 does not support a literal in decltype)
    template <class F>
    auto openToRead(F& fs, int)
        -> decltype(fs.open(std::declval<const char*>())) {
      return fs.open(name_.c_str());
    }
    /// LittleFS of some platforms: the mode is mandatory
    template <class F>
    FileT openToRead(F& fs, long) {
      return fs.open(name_.c_str(), "r");
    }
  };

  enum class Kind : uint8_t { Unknown, Pdf, Raster, Text };
  static constexpr int maxFiles = 9999;  // with the same name

  Server* server_ = nullptr;
  std::unique_ptr<Files> files_;
  String folder_;
  String fileName_;
  Kind kind_ = Kind::Unknown;
  uint8_t head_[8];  // start of the document, to detect the kind
  size_t headSize_ = 0;
  uint32_t feeds_ = 0;  // form feeds and new lines which are held back
  uint32_t lines_ = 0;
  IPPRasterToPDFT<Allocator> converter_;
  PDFFont font_ = PDFFont::Courier;
  float fontSize_ = 10;
  StoredCallback onStored_;

  /// Existing files are not replaced: report.pdf, report-2.pdf, report-3.pdf...
  bool findFileName(const Job& job) {
    String name = baseName(job);
    String suffix;
    for (int number = 2; number <= maxFiles; number++) {
      fileName_ = folder_;
      fileName_ += name.substring(0, TINYIPP_MAX_FILE_NAME - suffix.length());
      fileName_ += suffix;
      fileName_ += ".pdf";
      if (!files_->exists(fileName_.c_str())) return true;
      suffix = "-";
      suffix += String(number);
    }
    ippLogError("no free file name for", job.name.c_str());
    return false;
  }

  bool start(const Job& job) {
    if (!findFileName(job)) return false;
    if (!files_->open(fileName_.c_str())) {
      ippLogError("could not create the file", fileName_.c_str());
      return false;
    }
    kind_ = Kind::Unknown;
    headSize_ = 0;
    return true;
  }

  bool write(const Job& job, const uint8_t* data, size_t len) {
    if (kind_ == Kind::Unknown) {
      // the first part can be very short
      while (len > 0 && headSize_ < sizeof(head_)) {
        head_[headSize_++] = *data++;
        len--;
      }
      if (headSize_ == sizeof(head_) && !beginDocument(job)) return false;
    }
    return len == 0 || writeData(data, len);
  }

  bool startsWith(const char* text) const {
    size_t len = strlen(text);
    return headSize_ >= len && memcmp(head_, text, len) == 0;
  }

  /// The content is more reliable than the format provided by the client
  Kind findKind(const Job& job) const {
    if (startsWith("%PDF-")) return Kind::Pdf;
    if (startsWith("RaS2") || startsWith("UNIRAST")) return Kind::Raster;
    // the format can have parameters
    int end = job.format.indexOf(';');
    String format = end < 0 ? job.format : job.format.substring(0, end);
    format.trim();
    if (format.equalsIgnoreCase(IPPFormat::Pdf)) {
      ippLogWarn("no PDF header:", job.name.c_str());
      return Kind::Pdf;
    }
    bool isRaster = format.equalsIgnoreCase(IPPFormat::PwgRaster) ||
                    format.equalsIgnoreCase(IPPFormat::Urf);
    return isRaster ? Kind::Raster : Kind::Text;
  }

  /// Selects the processing and writes the start of the document
  bool beginDocument(const Job& job) {
    kind_ = findKind(job);
    if (kind_ != Kind::Pdf) {
      IPPMediaSize media = server_->mediaSize(job);
      PDFPageSize size = PDFPageSize::a4();
      if (media)
        size = PDFPageSize::mm(static_cast<float>(media.x) / 100.0f,
                               static_cast<float>(media.y) / 100.0f);
      // the title must stay valid until the end: the job does
      converter_.pdf().setTitle(job.name.c_str());
      // errors are reported by the next write
      converter_.begin(*files_, size);
    }
    if (kind_ == Kind::Text) {
      converter_.pdf().setFont(font_, fontSize_);
      feeds_ = lines_ = 0;
    }
    return writeData(head_, headSize_);
  }

  bool writeData(const uint8_t* data, size_t len) {
    bool ok = kind_ == Kind::Pdf      ? files_->write(data, len) == len
              : kind_ == Kind::Raster ? converter_.write(data, len)
                                      : writeText(data, len);
    if (!ok) ippLogError("could not write to the file", fileName_.c_str());
    return ok;
  }

  /// Many documents end with a form feed to eject the paper: it must not add an
  /// empty page, so we hold it back until there is more text.
  bool writeText(const uint8_t* data, size_t len) {
    PDFCreator& pdf = converter_.pdf();
    for (size_t j = 0; j < len; j++) {
      uint8_t c = data[j];
      if (c == '\f') {
        feeds_++;
        lines_ = 0;
      } else if (feeds_ > 0 && c == '\r') {
        // not needed by the PDF
      } else if (feeds_ > 0 && c == '\n') {
        lines_++;
      } else {
        for (; feeds_ > 0; feeds_--) pdf.write(static_cast<uint8_t>('\f'));
        for (; lines_ > 0; lines_--) pdf.write(static_cast<uint8_t>('\n'));
        if (pdf.write(c) != 1) return false;
      }
    }
    return pdf.isOk();
  }

  void end(Job& job) {
    // it is already final if it was canceled or if the connection was lost
    bool ok = !job.isFinal();
    // very short documents
    if (ok && kind_ == Kind::Unknown) ok = beginDocument(job);
    if (kind_ == Kind::Raster) {
      if (!converter_.end()) ok = false;
    } else if (kind_ == Kind::Text) {
      if (!converter_.pdf().end()) ok = false;
    }
    if (!files_->close() && ok) {
      ippLogError("could not write to the file", fileName_.c_str());
      ok = false;
    }
    if (!ok) {
      files_->remove(fileName_.c_str());
      ippLogError("removed the incomplete file", fileName_.c_str());
      server_->abortJob(job.id);
      return;
    }
    server_->completeJob(job.id);
    if (onStored_) onStored_(job, fileName_.c_str());
  }
};

using IPPPDFStore = IPPPDFStoreT<>;
