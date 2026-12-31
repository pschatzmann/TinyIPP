// Decoding of pages and conversion to black and white
#include "TestUtils.h"

#include <TinyIPPRaster.h>

#include <cmath>

struct Image {
  uint32_t width, height, bits;
  IPPColorSpace space;
  std::vector<std::string> lines;
};

static uint32_t seed = 1;
static uint32_t nextRandom() {
  seed = seed * 1103515245u + 12345u;
  return (seed >> 8) & 0xFFFFu;
}

static std::string be32(uint32_t v) {
  std::string s;
  for (int shift = 24; shift >= 0; shift -= 8) s += static_cast<char>(v >> shift);
  return s;
}

/// Image with equal lines, repeated pixels and random pixels
static Image makeImage(uint32_t w, uint32_t h, uint32_t bits, IPPColorSpace space) {
  Image img{w, h, bits, space, {}};
  size_t unit = bits < 8 ? 1 : bits / 8;
  size_t bytes = (w * bits + 7) / 8;
  while (img.lines.size() < h) {
    std::string line;
    while (line.size() < bytes) {
      std::string pixel;
      for (size_t j = 0; j < unit; j++) pixel += static_cast<char>(nextRandom());
      for (uint32_t n = nextRandom() % 3 ? 1 : nextRandom() % 300; n > 0; n--) line += pixel;
    }
    line.resize(bytes);
    for (uint32_t n = nextRandom() % 3 ? 1 : nextRandom() % 300; n > 0 && img.lines.size() < h; n--)
      img.lines.push_back(line);
  }
  return img;
}

static std::string compress(const Image& img) {
  std::string out;
  size_t unit = img.bits < 8 ? 1 : img.bits / 8;
  for (size_t y = 0; y < img.lines.size();) {
    const std::string& line = img.lines[y];
    size_t n = 1;
    while (n < 256 && y + n < img.lines.size() && img.lines[y + n] == line) n++;
    out += static_cast<char>(n - 1);
    y += n;
    auto same = [&](size_t a, size_t b) {
      return b + unit <= line.size() && line.compare(a, unit, line, b, unit) == 0;
    };
    for (size_t x = 0; x < line.size();) {
      size_t run = 1;
      while (run < 128 && same(x, x + run * unit)) run++;
      if (run > 1 || x + unit >= line.size()) {
        out += static_cast<char>(run - 1);
        out += line.substr(x, unit);
        x += run * unit;
        continue;
      }
      while (run < 128 && x + run * unit < line.size() &&
             !same(x + run * unit, x + (run + 1) * unit)) run++;
      out += static_cast<char>(run == 1 ? 0 : 257 - run);
      out += line.substr(x, run * unit);
      x += run * unit;
    }
  }
  return out;
}

static std::string pwg(const std::vector<Image>& pages) {
  std::string out = "RaS2";
  for (const Image& img : pages) {
    std::string head(1796, 0);
    auto set = [&](size_t pos, uint32_t v) { head.replace(pos, 4, be32(v)); };
    static const uint32_t spaces[] = {18, 19, 3, 6};
    set(276, 300);
    set(280, 300);
    set(372, img.width);
    set(376, img.height);
    set(388, img.bits);
    set(392, (img.width * img.bits + 7) / 8);
    set(400, spaces[static_cast<int>(img.space)]);
    set(452, static_cast<uint32_t>(pages.size()));
    out += head + compress(img);
  }
  return out;
}

static std::string urf(const std::vector<Image>& pages) {
  std::string out("UNIRAST\0", 8);
  out += be32(static_cast<uint32_t>(pages.size()));
  for (const Image& img : pages) {
    std::string head(32, 0);
    head[0] = static_cast<char>(img.bits);
    head[1] = img.space == IPPColorSpace::RGB ? 1 : 0;
    head.replace(12, 12, be32(img.width) + be32(img.height) + be32(300));
    out += head + compress(img);
  }
  return out;
}

/// Decodes the data in parts and compares the result
static void compare(const std::string& data, const std::vector<Image>& pages, size_t part) {
  IPPRasterReader reader;
  size_t started = 0, ended = 0;
  bool same = true;
  reader.onPageStart([&](const IPPRasterPage& page) {
    const Image& img = pages[started++];
    CHECK_EQ(page.number, started);
    CHECK_EQ(page.totalPages, pages.size());
    CHECK(page.width == img.width && page.height == img.height);
    CHECK(page.bitsPerPixel == img.bits && page.colorSpace == img.space);
    CHECK_EQ(page.xDpi, 300u);
    return true;
  });
  uint32_t lines = 0;
  reader.onLine([&](const IPPRasterPage& page, uint32_t y, const uint8_t* line) {
    const std::string& expected = pages[started - 1].lines[y];
    if (y != lines++ || memcmp(expected.data(), line, page.bytesPerLine) != 0) same = false;
    return true;
  });
  reader.onPageEnd([&](const IPPRasterPage& page) {
    CHECK_EQ(lines, page.height);
    lines = 0;
    ended++;
    return true;
  });
  reader.begin();
  for (size_t pos = 0; pos < data.size(); pos += part) {
    size_t n = data.size() - pos < part ? data.size() - pos : part;
    if (!reader.write(reinterpret_cast<const uint8_t*>(data.data()) + pos, n)) {
      printf("%s\n", reader.errorText());
      break;
    }
  }
  CHECK(reader.end());
  CHECK(same);
  CHECK_EQ(started, pages.size());
  CHECK_EQ(ended, pages.size());
}

static void testDecode() {
  std::vector<Image> all;
  for (uint32_t width : {1u, 7u, 129u, 700u}) {
    all.push_back(makeImage(width, 30, 1, IPPColorSpace::Black));
    all.push_back(makeImage(width, 600, 8, IPPColorSpace::Gray));
    all.push_back(makeImage(width, 30, 24, IPPColorSpace::RGB));
    all.push_back(makeImage(width, 30, 32, IPPColorSpace::CMYK));
  }
  std::vector<Image> apple = {makeImage(500, 100, 8, IPPColorSpace::Gray),
                              makeImage(500, 1, 24, IPPColorSpace::RGB)};
  for (size_t part : {1u, 3u, 512u, 10000000u}) {
    compare(pwg(all), all, part);
    compare(urf(apple), apple, part);
  }
}

static IPPRasterReader::Error errorOf(const std::string& data, size_t maxLine = 32768) {
  IPPRasterReader reader;
  reader.setMaxLineBytes(maxLine);
  reader.begin();
  reader.write(reinterpret_cast<const uint8_t*>(data.data()), data.size());
  IPPRasterReader::Error error = reader.error();
  bool complete = reader.end();
  CHECK(!complete || error == IPPRasterReader::Error::None);
  return error;
}

static void testErrors() {
  using E = IPPRasterReader::Error;
  std::string data = pwg({makeImage(100, 20, 8, IPPColorSpace::Gray)});
  CHECK(errorOf("%PDF-1.4") == E::UnknownFormat);
  CHECK(errorOf("UNIRxxxxxxxx") == E::UnknownFormat);
  CHECK(errorOf(data, 99) == E::TooLarge);
  CHECK(errorOf(data, 100) == E::None);
  auto change = [&](size_t pos, uint32_t v) {
    std::string copy = data;
    copy.replace(pos + 4, 4, be32(v));
    return copy;
  };
  CHECK(errorOf(change(388, 16)) == E::Unsupported);
  CHECK(errorOf(change(400, 99)) == E::Unsupported);
  CHECK(errorOf(change(372, 0)) == E::Malformed);
  CHECK(errorOf(change(392, 50)) == E::Malformed);
  CHECK(errorOf(change(372, 0xFFFFFFFF)) == E::TooLarge);

  std::string head = data.substr(0, 4 + 1796);
  // the run is longer than the line
  CHECK(errorOf(head + std::string("\x00\x7F\x00", 3)) == E::Malformed);
  // too many lines are ignored; code 128 fills the line
  int lines = 0;
  IPPRasterReader reader;
  reader.onLine([&](const IPPRasterPage&, uint32_t, const uint8_t* line) {
    CHECK(line[0] == 5 && line[1] == 5 && line[2] == 255 && line[99] == 255);
    lines++;
    return true;
  });
  reader.begin();
  std::string body = head + std::string("\xFF\x01\x05\x80", 4);
  CHECK(reader.write(reinterpret_cast<const uint8_t*>(body.data()), body.size()));
  CHECK(reader.end());
  CHECK_EQ(lines, 20);
  CHECK(!reader.write(reinterpret_cast<const uint8_t*>("x"), 1));  // no begin()

  // incomplete, aborted
  reader.begin();
  CHECK(reader.write(reinterpret_cast<const uint8_t*>(data.data()), data.size() - 1));
  CHECK(!reader.end());
  reader.onLine([](const IPPRasterPage&, uint32_t y, const uint8_t*) { return y < 3; });
  reader.begin();
  CHECK(!reader.write(reinterpret_cast<const uint8_t*>(data.data()), data.size()));
  CHECK(reader.error() == E::Aborted);

  // random changes must not crash
  for (int j = 0; j < 3000; j++) {
    std::string bad = j % 2 ? pwg({makeImage(40, 10, 24, IPPColorSpace::RGB)})
                            : urf({makeImage(40, 10, 8, IPPColorSpace::Gray)});
    size_t start = j % 4 < 2 ? 0 : bad.size() / 2;
    for (int k = 0; k < 5; k++)
      bad[start + nextRandom() % (bad.size() - start)] = static_cast<char>(nextRandom());
    errorOf(bad);
  }
}

struct Mono {
  uint32_t width = 0, height = 0;
  std::vector<std::string> lines;
  double black() const {
    double count = 0;
    for (const std::string& line : lines)
      for (uint32_t x = 0; x < width; x++)
        if (line[x / 8] & (0x80 >> (x % 8))) count++;
    return count / width / height;
  }
};

static Mono convert(IPPMonochrome& mono, const Image& img, uint32_t xDpi = 300, uint32_t yDpi = 300) {
  IPPRasterPage page;
  page.width = img.width;
  page.height = img.height;
  page.bitsPerPixel = static_cast<uint8_t>(img.bits);
  page.colorSpace = img.space;
  page.xDpi = xDpi;
  page.yDpi = yDpi;
  Mono result;
  mono.onLine([&](uint32_t y, const uint8_t* bits, size_t bytes) {
    CHECK_EQ(y, result.lines.size());
    result.lines.push_back(std::string(reinterpret_cast<const char*>(bits), bytes));
    return true;
  });
  CHECK(mono.begin(page));
  for (const std::string& line : img.lines)
    CHECK(mono.write(reinterpret_cast<const uint8_t*>(line.data())));
  result.width = mono.width();
  result.height = mono.height();
  CHECK_EQ(result.lines.size(), result.height);
  mono.end();
  return result;
}

static Image flat(uint32_t w, uint32_t h, uint8_t value) {
  return Image{w, h, 8, IPPColorSpace::Gray, std::vector<std::string>(h, std::string(w, static_cast<char>(value)))};
}

static void testMonochrome() {
  using Mode = IPPMonochrome::Mode;
  // black and white pages are not changed
  Image source = makeImage(96, 50, 1, IPPColorSpace::Black);
  for (Mode mode : {Mode::Dither, Mode::Threshold}) {
    IPPMonochrome mono;
    mono.setMode(mode);
    CHECK(convert(mono, source).lines == source.lines);
  }
  // the dithered area has the correct brightness
  for (int value : {0, 32, 64, 128, 200, 255}) {
    IPPMonochrome mono;
    double expected = 1.0 - value / 255.0;
    CHECK(std::fabs(convert(mono, flat(300, 300, static_cast<uint8_t>(value))).black() - expected) < 0.01);
    mono.setWidth(127);
    CHECK(std::fabs(convert(mono, flat(300, 300, static_cast<uint8_t>(value))).black() - expected) < 0.02);
    mono.setMode(Mode::Threshold);
    CHECK(convert(mono, flat(300, 300, static_cast<uint8_t>(value))).black() == (value < 128 ? 1.0 : 0.0));
  }
  // size
  IPPMonochrome mono;
  mono.setWidth(384);
  Mono small = convert(mono, flat(2480, 3508, 0));
  CHECK_EQ(small.width, 384u);
  CHECK_EQ(small.height, 543u);
  CHECK_EQ(convert(mono, flat(200, 100, 0)).width, 200u);
  CHECK_EQ(convert(mono, flat(384, 100, 0), 300, 600).height, 50u);
  CHECK_EQ(convert(mono, flat(384, 100, 0), 600, 300).height, 200u);
  mono.setWidth(384, true);
  Mono big = convert(mono, flat(100, 50, 0));
  CHECK_EQ(big.width, 384u);
  CHECK_EQ(big.height, 192u);
  CHECK(big.black() == 1.0);
  // scaling is an average: a black half stays a black half
  Image half = flat(1000, 1000, 255);
  for (std::string& line : half.lines) line.replace(0, 500, std::string(500, 0));
  mono.setWidth(80);
  Mono result = convert(mono, half);
  for (const std::string& line : result.lines)
    CHECK(line == std::string(5, '\xFF') + std::string(5, 0));
  // colors
  Image color{4, 1, 24, IPPColorSpace::RGB, {std::string("\xFF\xFF\xFF\0\0\0\xFF\xFF\0\0\0\xFF", 12)}};
  mono.setWidth(0);
  mono.setMode(Mode::Threshold);
  CHECK(convert(mono, color).lines[0] == std::string("\x50"));
  Image cmyk{4, 1, 32, IPPColorSpace::CMYK, {std::string("\0\0\0\0\0\0\0\xFF\xFF\xFF\xFF\xFF\0\0\xFF\0", 16)}};
  CHECK(convert(mono, cmyk).lines[0] == std::string("\x60"));
  // not supported
  IPPRasterPage page;
  CHECK(!mono.begin(page));
}

int main() {
  testDecode();
  testErrors();
  testMonochrome();
  return testResult();
}
