/**
 * @file IPPMonochrome.h
 * @brief Converts pages to black and white, optionally with a smaller size
 */
#pragma once

#include <functional>

#include "IPPRasterReader.h"

/**
 * @brief Converts the lines of an IPPRasterReader for devices which can only
 * print black dots, e.g. thermal printers or e-paper.
 *
 * The result has 1 bit per pixel: 1 is black and the highest bit is on the
 * left. The page is scaled down if it is wider than the device; the proportions
 * are kept. Only a few lines are kept in memory.
 *
 * @tparam Allocator for the lines: the default uses the PSRAM if possible
 */
template <class Allocator = IPPAllocatorPSRAM<>>
class IPPMonochromeT {
 public:
  using LineCallback =
      std::function<bool(uint32_t y, const uint8_t* bits, size_t bytes)>;

  enum class Mode : uint8_t {
    Dither,     ///< Floyd-Steinberg: for pictures and gray areas
    Threshold,  ///< sharp edges: for text and bar codes
  };

  /**
   * @brief Defines the width of the device in dots.
   * @param dots 0 to keep the size of the page
   * @param enlarge true if small pages should be enlarged to this width
   */
  void setWidth(uint32_t dots, bool enlarge = false) {
    deviceWidth_ = dots;
    enlarge_ = enlarge;
  }
  void setMode(Mode mode) { mode_ = mode; }
  /// Pixels which are darker are black (0 - 255): higher values print darker
  void setThreshold(uint8_t threshold) { threshold_ = threshold; }
  /// Receives the converted lines: return false to abort
  void onLine(LineCallback callback) { onLine_ = callback; }

  /// Starts a page. Returns false if the size is not supported.
  bool begin(const IPPRasterPage& page) {
    page_ = page;
    width_ = page.width;
    if (deviceWidth_ > 0 && (enlarge_ || page.width > deviceWidth_))
      width_ = deviceWidth_;
    if (width_ == 0 || width_ > maxWidth || page.height > maxHeight)
      return unsupported();

    // consider that the resolution might be different in both directions
    uint64_t numerator = static_cast<uint64_t>(page.height) * width_;
    uint64_t denominator = page.width;
    if (page.xDpi != page.yDpi && page.xDpi > 0 && page.yDpi > 0 &&
        page.xDpi <= maxDpi && page.yDpi <= maxDpi) {
      numerator *= page.xDpi;
      denominator *= page.yDpi;
    }
    uint64_t height = (numerator + denominator / 2) / denominator;
    if (height == 0) height = 1;
    if (height > maxHeight) return unsupported();
    height_ = static_cast<uint32_t>(height);

    sums_.assign(width_, 0);
    errors_.assign(width_ + 2, 0);
    nextErrors_.assign(width_ + 2, 0);
    bits_.assign((width_ + 7) / 8, 0);
    y_ = 0;
    source_ = 0;
    lines_ = 0;
    return true;
  }

  /// Processes the next line of the page. Returns false if it was aborted.
  bool write(const uint8_t* line) {
    for (uint32_t x = 0; x < width_; x++) {
      uint32_t end = sourceEnd(x, page_.width, width_);
      for (uint32_t j = sourceStart(x, page_.width, width_); j < end; j++)
        sums_[x] += page_.gray(line, j);
    }
    lines_++;
    return emitLines();
  }

  /// Releases the memory
  void end() {
    IPPVector<uint32_t, Allocator>().swap(sums_);
    IPPVector<int16_t, Allocator>().swap(errors_);
    IPPVector<int16_t, Allocator>().swap(nextErrors_);
    IPPVector<uint8_t, Allocator>().swap(bits_);
  }

  /// Size of the converted page: available after begin()
  uint32_t width() const { return width_; }
  uint32_t height() const { return height_; }

 private:
  static constexpr uint32_t maxWidth = 65535;
  static constexpr uint32_t maxHeight = 1000000;
  static constexpr uint32_t maxDpi = 10000;

  uint32_t deviceWidth_ = 0;
  bool enlarge_ = false;
  Mode mode_ = Mode::Dither;
  uint8_t threshold_ = 128;
  LineCallback onLine_;
  IPPRasterPage page_;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  uint32_t y_ = 0;       // next output line
  uint32_t source_ = 0;  // number of processed input lines
  uint32_t lines_ = 0;   // number of input lines in sums_
  IPPVector<uint32_t, Allocator> sums_;
  IPPVector<int16_t, Allocator> errors_;
  IPPVector<int16_t, Allocator> nextErrors_;
  IPPVector<uint8_t, Allocator> bits_;

  static bool unsupported() {
    ippLogError("monochrome: page size is not supported");
    return false;
  }

  /// First source pixel of the result pixel
  static uint32_t sourceStart(uint32_t pos, uint32_t from, uint32_t to) {
    return static_cast<uint32_t>(static_cast<uint64_t>(pos) * from / to);
  }

  /// End of the source pixels: at least one pixel
  static uint32_t sourceEnd(uint32_t pos, uint32_t from, uint32_t to) {
    uint32_t end = sourceStart(pos + 1, from, to);
    uint32_t start = sourceStart(pos, from, to);
    return end > start ? end : start + 1;
  }

  /// Provides all lines for which we have the complete input
  bool emitLines() {
    source_++;
    bool isUsed = false;
    while (y_ < height_ && sourceEnd(y_, page_.height, height_) <= source_) {
      convertLine();
      isUsed = true;
      if (onLine_ && !onLine_(y_, bits_.data(), bits_.size())) return false;
      y_++;
    }
    if (isUsed) {
      sums_.assign(width_, 0);
      lines_ = 0;
    }
    return true;
  }

  void convertLine() {
    bits_.assign(bits_.size(), 0);
    for (uint32_t x = 0; x < width_; x++) {
      uint32_t count = sourceEnd(x, page_.width, width_) -
                       sourceStart(x, page_.width, width_);
      int32_t value = static_cast<int32_t>(sums_[x] / (count * lines_));
      // the errors are stored with an offset of 1 and multiplied by 16
      if (mode_ == Mode::Dither) value += errors_[x + 1] / 16;
      bool isBlack = value < threshold_;
      if (isBlack) bits_[x / 8] |= static_cast<uint8_t>(0x80 >> (x % 8));
      if (mode_ == Mode::Dither) {
        int32_t error = value - (isBlack ? 0 : 255);
        addError(errors_[x + 2], error * 7);
        addError(nextErrors_[x], error * 3);
        addError(nextErrors_[x + 1], error * 5);
        addError(nextErrors_[x + 2], error);
      }
    }
    if (mode_ == Mode::Dither) {
      errors_.swap(nextErrors_);
      nextErrors_.assign(nextErrors_.size(), 0);
    }
  }

  static void addError(int16_t& target, int32_t value) {
    int32_t sum = target + value;
    if (sum > 32000) sum = 32000;
    if (sum < -32000) sum = -32000;
    target = static_cast<int16_t>(sum);
  }
};

using IPPMonochrome = IPPMonochromeT<>;
