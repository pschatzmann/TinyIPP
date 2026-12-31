/**
 * @file IPPRasterReader.h
 * @brief Streaming decoder for PWG raster (image/pwg-raster) and URF (image/urf)
 */
#pragma once

#include <Arduino.h>
#include <string.h>

#include <functional>

#include "IPPAllocator.h"
#include "IPPLogger.h"

/// Meaning of the pixel values
enum class IPPColorSpace : uint8_t {
  Gray,   ///< 0 = black
  RGB,    ///< red, green, blue
  Black,  ///< amount of black: 0 = white
  CMYK,   ///< amount of cyan, magenta, yellow, black
};

/// Description of a page
struct IPPRasterPage {
  uint32_t number = 0;      ///< starts with 1
  uint32_t totalPages = 0;  ///< 0 if it is not known
  uint32_t width = 0;       ///< in pixels
  uint32_t height = 0;      ///< in pixels
  uint32_t xDpi = 0;
  uint32_t yDpi = 0;
  uint8_t bitsPerPixel = 0;  ///< 1, 8, 24 or 32
  IPPColorSpace colorSpace = IPPColorSpace::Gray;
  uint32_t bytesPerLine = 0;

  /// Brightness of a pixel: 0 = black, 255 = white
  uint8_t gray(const uint8_t* line, uint32_t x) const {
    if (bitsPerPixel == 1) {
      bool isSet = (line[x / 8] & (0x80 >> (x % 8))) != 0;
      return isSet == (colorSpace == IPPColorSpace::Black) ? 0 : 255;
    }
    switch (colorSpace) {
      case IPPColorSpace::Gray:
        return line[x];
      case IPPColorSpace::Black:
        return static_cast<uint8_t>(255 - line[x]);
      case IPPColorSpace::RGB:
        return luminance(line + 3 * x);
      case IPPColorSpace::CMYK: {
        const uint8_t* p = line + 4 * x;
        uint32_t ink = static_cast<uint32_t>(p[3]) + luminance(p);
        return static_cast<uint8_t>(ink >= 255 ? 0 : 255 - ink);
      }
    }
    return 255;
  }

 private:
  static uint8_t luminance(const uint8_t* p) {
    return static_cast<uint8_t>((77u * p[0] + 150u * p[1] + 29u * p[2]) >> 8);
  }
};

/**
 * @brief Decodes pages line by line. The format is detected automatically, and
 * only one line is kept in memory.
 *
 * @code
 * IPPRasterReader raster;
 * raster.onLine([](const IPPRasterPage& page, uint32_t y, const uint8_t* line) {
 *   // process the pixels
 *   return true;
 * });
 * printer.setFormats({IPPFormat::PwgRaster});
 * printer.onJobStart([](IPPJob&) { raster.begin(); return true; });
 * printer.onJobData([](IPPJob&, const uint8_t* data, size_t len) {
 *   return raster.write(data, len);
 * });
 * @endcode
 *
 * @tparam Allocator for the lines: the default uses the PSRAM if possible
 */
template <class Allocator = IPPAllocatorPSRAM<>>
class IPPRasterReaderT {
 public:
  using PageCallback = std::function<bool(const IPPRasterPage& page)>;
  using LineCallback = std::function<bool(const IPPRasterPage& page,
                                          uint32_t y, const uint8_t* line)>;

  enum class Error : uint8_t {
    None,
    UnknownFormat,  ///< neither PWG raster nor URF
    Unsupported,    ///< color space or number of bits
    TooLarge,       ///< see setMaxLineBytes()
    Malformed,      ///< invalid compressed data
    Aborted,        ///< a callback has returned false
  };

  /// Called before the first line of a page: return false to abort
  void onPageStart(PageCallback callback) { onPageStart_ = callback; }
  /// Called for each line from top to bottom: return false to abort
  void onLine(LineCallback callback) { onLine_ = callback; }
  /// Called after the last line of a page: return false to abort
  void onPageEnd(PageCallback callback) { onPageEnd_ = callback; }
  /// Limit for the memory: the default supports A4 in color with 600 dpi
  void setMaxLineBytes(size_t bytes) { maxLineBytes_ = bytes; }

  /// Starts a new document
  void begin() {
    page_ = IPPRasterPage();
    error_ = Error::None;
    isUrf_ = false;
    expectHeader(State::Sync, 4);
  }

  /// Releases the memory. Returns true if the document was complete.
  bool end() {
    bool result = error_ == Error::None && state_ == State::PageHeader &&
                  filled_ == 0 && page_.number > 0;
    if (!result && error_ == Error::None && state_ != State::Idle)
      ippLogError("raster: the document is incomplete");
    IPPVector<uint8_t, Allocator>().swap(buffer_);
    filled_ = 0;
    state_ = State::Idle;
    return result;
  }

  /// Decodes the next part of the document. Returns false on error.
  bool write(const uint8_t* data, size_t len) {
    while (len > 0) {
      if (error_ != Error::None || state_ == State::Idle) return false;
      switch (state_) {
        case State::Repeat:
          lineRepeat_ = static_cast<uint32_t>(*data) + 1;
          state_ = State::Code;
          data++;
          len--;
          break;
        case State::Code:
          startRun(*data);
          data++;
          len--;
          break;
        default: {
          // collects headers and pixels
          size_t n = needed_ - filled_;
          if (n > len) n = len;
          memcpy(buffer_.data() + filled_, data, n);
          filled_ += n;
          data += n;
          len -= n;
          if (filled_ == needed_) processBlock();
        }
      }
    }
    return error_ == Error::None;
  }

  Error error() const { return error_; }

  const char* errorText() const {
    switch (error_) {
      case Error::None: return "";
      case Error::UnknownFormat: return "unknown format";
      case Error::Unsupported: return "unsupported color format";
      case Error::TooLarge: return "page is too large";
      case Error::Malformed: return "malformed data";
      case Error::Aborted: return "aborted";
    }
    return "";
  }

  /// The actual (or last) page: page().number is the number of pages so far
  const IPPRasterPage& page() const { return page_; }

 private:
  enum class State : uint8_t {
    Idle, Sync, UrfHeader, PageHeader, Repeat, Code, RepeatedPixel, Pixels
  };
  static constexpr size_t pwgHeaderSize = 1796;
  static constexpr size_t urfHeaderSize = 32;
  static constexpr uint32_t maxPixels = 1000000;

  PageCallback onPageStart_;
  LineCallback onLine_;
  PageCallback onPageEnd_;
  size_t maxLineBytes_ = 32768;

  State state_ = State::Idle;
  Error error_ = Error::None;
  bool isUrf_ = false;
  IPPRasterPage page_;
  IPPVector<uint8_t, Allocator> buffer_;  // header or line
  size_t filled_ = 0;            // position in the buffer
  size_t needed_ = 0;            // end of the block that we read
  size_t runBytes_ = 0;          // size of the repeated pixels
  uint32_t lineRepeat_ = 0;
  uint32_t y_ = 0;

  void fail(Error error) {
    if (error_ != Error::None) return;
    error_ = error;
    ippLogError("raster:", errorText());
  }

  void expectHeader(State state, size_t size) {
    state_ = state;
    buffer_.resize(size);
    filled_ = 0;
    needed_ = size;
  }

  uint32_t number(size_t pos) const {
    return (static_cast<uint32_t>(buffer_[pos]) << 24) |
           (static_cast<uint32_t>(buffer_[pos + 1]) << 16) |
           (static_cast<uint32_t>(buffer_[pos + 2]) << 8) | buffer_[pos + 3];
  }

  /// A header, a pixel or a sequence of pixels is complete
  void processBlock() {
    switch (state_) {
      case State::Sync:
        if (memcmp(buffer_.data(), "RaS2", 4) == 0) {
          expectHeader(State::PageHeader, pwgHeaderSize);
        } else if (memcmp(buffer_.data(), "UNIR", 4) == 0) {
          isUrf_ = true;
          expectHeader(State::UrfHeader, 8);
        } else {
          fail(Error::UnknownFormat);
        }
        break;
      case State::UrfHeader:
        if (memcmp(buffer_.data(), "AST", 4) != 0) {
          fail(Error::UnknownFormat);
          break;
        }
        page_.totalPages = number(4);
        expectHeader(State::PageHeader, urfHeaderSize);
        break;
      case State::PageHeader:
        startPage();
        break;
      case State::RepeatedPixel: {
        size_t unit = pixelBytes();
        // each byte is a copy of the byte one pixel before
        for (size_t j = unit; j < runBytes_; j++)
          buffer_[filled_ - unit + j] = buffer_[filled_ - unit + j - unit];
        filled_ += runBytes_ - unit;
        endRun();
        break;
      }
      case State::Pixels:
        endRun();
        break;
      default:
        break;
    }
  }

  /// The compression works with bytes if a pixel is smaller
  size_t pixelBytes() const {
    return page_.bitsPerPixel < 8 ? 1 : page_.bitsPerPixel / 8;
  }

  void startPage() {
    uint32_t bits = 0;
    bool isSupported = isUrf_ ? readUrfHeader(bits) : readPwgHeader(bits);
    if (!isSupported) return fail(Error::Unsupported);
    if (page_.width == 0 || page_.height == 0) return fail(Error::Malformed);
    if (page_.width > maxPixels || page_.height > maxPixels)
      return fail(Error::TooLarge);
    page_.bitsPerPixel = static_cast<uint8_t>(bits);
    uint32_t bytes = (page_.width * bits + 7) / 8;
    if (!isUrf_ && number(392) != bytes) return fail(Error::Malformed);
    if (bytes > maxLineBytes_) return fail(Error::TooLarge);
    page_.bytesPerLine = bytes;
    page_.number++;
    buffer_.resize(bytes);
    y_ = 0;
    startLine();
    if (onPageStart_ && !onPageStart_(page_)) fail(Error::Aborted);
  }

  bool readPwgHeader(uint32_t& bits) {
    page_.xDpi = number(276);
    page_.yDpi = number(280);
    page_.width = number(372);
    page_.height = number(376);
    page_.totalPages = number(452);
    bits = number(388);
    // only pixels in which the colors are together
    if (number(396) != 0) return false;
    switch (number(400)) {
      case 0:   // luminance
      case 18:  // sGray
        page_.colorSpace = IPPColorSpace::Gray;
        return bits == 1 || bits == 8;
      case 1:   // RGB
      case 19:  // sRGB
      case 20:  // Adobe RGB
        page_.colorSpace = IPPColorSpace::RGB;
        return bits == 24;
      case 3:
        page_.colorSpace = IPPColorSpace::Black;
        return bits == 1 || bits == 8;
      case 6:
        page_.colorSpace = IPPColorSpace::CMYK;
        return bits == 32;
      default:
        return false;
    }
  }

  bool readUrfHeader(uint32_t& bits) {
    bits = buffer_[0];
    page_.width = number(12);
    page_.height = number(16);
    page_.xDpi = page_.yDpi = number(20);
    switch (buffer_[1]) {
      case 0:  // sGray
      case 4:  // gray
        page_.colorSpace = IPPColorSpace::Gray;
        return bits == 8;
      case 1:  // sRGB
      case 3:  // Adobe RGB
      case 5:  // RGB
        page_.colorSpace = IPPColorSpace::RGB;
        return bits == 24;
      case 6:
        page_.colorSpace = IPPColorSpace::CMYK;
        return bits == 32;
      default:
        return false;
    }
  }

  void startLine() {
    filled_ = 0;
    state_ = State::Repeat;
  }

  void startRun(uint8_t code) {
    size_t open = page_.bytesPerLine - filled_;
    if (code == 128) {
      // the rest of the line is white
      bool isLight = page_.colorSpace == IPPColorSpace::Gray ||
                     page_.colorSpace == IPPColorSpace::RGB;
      memset(buffer_.data() + filled_, isLight ? 0xFF : 0, open);
      filled_ += open;
      endRun();
      return;
    }
    size_t count = code < 128 ? code + 1u : 257u - code;
    runBytes_ = count * pixelBytes();
    if (runBytes_ > open) return fail(Error::Malformed);
    if (code < 128) {
      needed_ = filled_ + pixelBytes();
      state_ = State::RepeatedPixel;
    } else {
      needed_ = filled_ + runBytes_;
      state_ = State::Pixels;
    }
  }

  void endRun() {
    if (filled_ < page_.bytesPerLine) {
      state_ = State::Code;
      return;
    }
    // some encoders repeat the last line too often
    for (; lineRepeat_ > 0 && y_ < page_.height; lineRepeat_--, y_++) {
      if (onLine_ && !onLine_(page_, y_, buffer_.data()))
        return fail(Error::Aborted);
    }
    if (y_ < page_.height) return startLine();
    if (onPageEnd_ && !onPageEnd_(page_)) return fail(Error::Aborted);
    expectHeader(State::PageHeader, isUrf_ ? urfHeaderSize : pwgHeaderSize);
  }
};

using IPPRasterReader = IPPRasterReaderT<>;
