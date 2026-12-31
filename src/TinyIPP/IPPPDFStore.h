/**
 * @file IPPPDFStore.h
 * @brief Stores the print jobs of a server as PDF files
 */
#pragma once

#include <functional>
#include <memory>
#include <utility>

#include "IPPRasterToPDF.h"
#include "IPPServer.h"

/// Maximum length of the generated names, without the extension: the SD library
/// of many boards supports only 8 characters
#ifndef TINYIPP_MAX_FILE_NAME
#if defined(ESP32) || defined(ESP8266) || defined(ARDUINO_ARCH_RP2040) || \
    defined(HOST)
#define TINYIPP_MAX_FILE_NAME 40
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
 * open(name, mode), exists(name) and remove(name).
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
    server.setFormats({IPPFormat::Pdf, IPPFormat::PwgRaster, IPPFormat::Text});
    server.setAutoComplete(false);  // a job is completed when the file is
    server.onJobStart([this](Job& job) { return start(job); });
    server.onJobData([this](Job&, const uint8_t* data, size_t len) {
      return write(data, len);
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
  /// Hides the types of the file system
  class Files {
   public:
    virtual ~Files() = default;
    virtual Print* open(const char* name) = 0;
    virtual void close() = 0;
    virtual bool exists(const char* name) = 0;
    virtual void remove(const char* name) = 0;
  };

  template <class FS, class Mode>
  class FilesT : public Files {
   public:
    FilesT(FS& fs, Mode mode) : fs_(fs), mode_(mode) {}
    Print* open(const char* name) override {
      file_ = fs_.open(name, mode_);
      return file_ ? &file_ : nullptr;
    }
    void close() override { file_.close(); }
    bool exists(const char* name) override { return fs_.exists(name); }
    void remove(const char* name) override { fs_.remove(name); }

   private:
    FS& fs_;
    Mode mode_;
    decltype(std::declval<FS&>().open("", std::declval<Mode>())) file_;
  };

  enum class Kind : uint8_t { Pdf, Raster, Text };
  static constexpr int maxFiles = 9999;  // with the same name

  Server* server_ = nullptr;
  std::unique_ptr<Files> files_;
  Print* file_ = nullptr;
  String folder_;
  String fileName_;
  Kind kind_ = Kind::Pdf;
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
    file_ = files_->open(fileName_.c_str());
    if (file_ == nullptr) {
      ippLogError("could not create the file", fileName_.c_str());
      return false;
    }
    kind_ = job.format.equalsIgnoreCase(IPPFormat::Pdf) ? Kind::Pdf
            : job.format.equalsIgnoreCase(IPPFormat::PwgRaster) ||
                    job.format.equalsIgnoreCase(IPPFormat::Urf)
                ? Kind::Raster
                : Kind::Text;
    if (kind_ == Kind::Pdf) return true;
    // the title must stay valid until the end: the job does
    converter_.pdf().setTitle(job.name.c_str());
    // errors are reported by the next write()
    converter_.begin(*file_);
    if (kind_ == Kind::Text) converter_.pdf().setFont(font_, fontSize_);
    return true;
  }

  bool write(const uint8_t* data, size_t len) {
    if (writeData(data, len)) return true;
    ippLogError("could not write to the file", fileName_.c_str());
    return false;
  }

  bool writeData(const uint8_t* data, size_t len) {
    switch (kind_) {
      case Kind::Pdf:
        return file_->write(data, len) == len;
      case Kind::Raster:
        return converter_.write(data, len);
      default:
        return converter_.pdf().write(data, len) == len;
    }
  }

  void end(Job& job) {
    bool ok = kind_ == Kind::Pdf      ? true
              : kind_ == Kind::Raster ? converter_.end()
                                      : converter_.pdf().end();
    files_->close();
    file_ = nullptr;
    // it is already final if it was canceled or if the connection was lost
    if (job.isFinal() || !ok) {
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
