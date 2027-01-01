/**
 * @file IPPRasterToPDF.h
 * @brief Converts PWG raster and URF documents to PDF
 */
#pragma once

#include <TinyPDF.h>

#include "IPPRasterReader.h"

/**
 * @brief Converts received raster pages to a PDF document, e.g. to store the
 * print jobs in files. Each page is an image with the original size and
 * resolution; it is compressed with run length encoding.
 *
 * Only one line is kept in memory.
 *
 * @code
 * IPPRasterToPDF converter;
 *
 * converter.begin(file);         // any Print
 * converter.write(data, len);    // for all parts of the document
 * bool ok = converter.end();
 * @endcode
 *
 * @tparam Allocator for the lines: the default uses the PSRAM if possible
 */
template <class Allocator = IPPAllocatorPSRAM<>>
class IPPRasterToPDFT {
 public:
  IPPRasterToPDFT() {
    reader_.onPageStart(
        [this](const IPPRasterPage& page) { return startPage(page); });
    reader_.onLine([this](const IPPRasterPage& page, uint32_t,
                          const uint8_t* line) { return addLine(page, line); });
    reader_.onPageEnd([this](const IPPRasterPage&) { return endPage(); });
  }
  // the callbacks refer to this object
  IPPRasterToPDFT(const IPPRasterToPDFT&) = delete;
  IPPRasterToPDFT& operator=(const IPPRasterToPDFT&) = delete;

  /// Starts a new PDF document. The pages get the size of the raster pages: the
  /// indicated size is only used for other content which is added with pdf().
  bool begin(Print& out, PDFPageSize size = PDFPageSize::a4()) {
    reader_.begin();
    pdf_.setOutput(out);
    return pdf_.begin(size);
  }

  /// Converts the next part of the raster document. Returns false on error.
  bool write(const uint8_t* data, size_t len) {
    return reader_.write(data, len) && pdf_.isOk();
  }

  /// Completes the PDF document and releases the memory. Returns true if the
  /// raster document was complete and if everything was written.
  bool end() {
    bool isComplete = reader_.end();
    bool isWritten = pdf_.end();
    if (!isWritten) ippLogError("the PDF could not be written");
    return isWritten && isComplete;
  }

  /// To define e.g. the title: before end()
  PDFCreator& pdf() { return pdf_; }
  /// To define the limits and to get the error
  IPPRasterReaderT<Allocator>& reader() { return reader_; }

 private:
  static constexpr uint32_t defaultDpi = 300;  // if there is no information
  IPPRasterReaderT<Allocator> reader_;
  PDFCreator pdf_;

  static float points(uint32_t pixels, uint32_t dpi) {
    return static_cast<float>(pixels) * 72.0f /
           static_cast<float>(dpi > 0 ? dpi : defaultDpi);
  }

  bool startPage(const IPPRasterPage& page) {
    if (page.width > 0xFFFF || page.height > 0xFFFF) return false;
    pdf_.addPage(PDFPageSize(points(page.width, page.xDpi),
                             points(page.height, page.yDpi)));
    PDFPixelFormat format = page.bitsPerPixel == 1  ? PDFPixelFormat::Gray1
                       : page.bitsPerPixel == 8 ? PDFPixelFormat::Gray8
                                                : PDFPixelFormat::RGB888;
    return pdf_.beginImage(static_cast<uint16_t>(page.width),
                           static_cast<uint16_t>(page.height), format);
  }

  bool addLine(const IPPRasterPage& page, const uint8_t* line) {
    switch (page.colorSpace) {
      case IPPColorSpace::Black:
        for (uint32_t j = 0; j < page.bytesPerLine; j++) {
          uint8_t value = static_cast<uint8_t>(~line[j]);
          pdf_.writeImage(&value, 1);
        }
        break;
      case IPPColorSpace::CMYK:
        for (uint32_t x = 0; x < page.width; x++) {
          const uint8_t* pixel = line + 4 * x;
          uint8_t rgb[3];
          for (int j = 0; j < 3; j++) {
            uint32_t ink = static_cast<uint32_t>(pixel[j]) + pixel[3];
            rgb[j] = static_cast<uint8_t>(ink >= 255 ? 0 : 255 - ink);
          }
          pdf_.writeImage(rgb, 3);
        }
        break;
      default:
        pdf_.writeImage(line, page.bytesPerLine);
        break;
    }
    return pdf_.isOk();
  }

  bool endPage() {
    PDFImage image = pdf_.endImage();
    pdf_.drawImage(image, 0, 0, pdf_.pageWidth(), pdf_.pageHeight());
    return static_cast<bool>(image) && pdf_.isOk();
  }
};

using IPPRasterToPDF = IPPRasterToPDFT<>;
