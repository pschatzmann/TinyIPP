// Network printer for a serial thermal printer (58 mm, ESC/POS) which prints
// anything: the computer sends finished pages as PWG raster, and we convert
// them to black dots. Plain text is just forwarded.
//
// Linux: lpadmin -p thermal -E -v ipp://<ip address>/ipp/print -m everywhere

#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>  // or e.g. WiFiS3.h, WiFiNINA.h
#endif
#include <TinyIPP.h>
#include <TinyIPPRaster.h>

#ifndef IPP_PORT
#define IPP_PORT 631
#endif
#ifndef THERMAL_SERIAL
#define THERMAL_SERIAL Serial1
#endif

const char* ssid = "your-ssid";
const char* password = "your-password";

const unsigned long baudRate = 9600;  // see the self test page of the printer
const uint32_t dots = 384;            // 48 mm with 203 dpi

WiFiServer tcp(IPP_PORT);
IPPServer printer("Thermal Printer");
IPPRasterReader raster;
IPPMonochrome mono;

/// Sends lines to the printer as bit images (GS v 0). White lines are held
/// back, so that we do not waste paper at the end of the page.
class ThermalOutput {
 public:
  explicit ThermalOutput(Print& out) : out_(out) {}

  void begin() {
    const uint8_t init[] = {0x1B, '@'};
    out_.write(init, sizeof(init));
    count_ = 0;
    blank_ = 0;
  }

  void line(const uint8_t* bits, size_t bytes) {
    bool isWhite = true;
    for (size_t j = 0; j < bytes; j++)
      if (bits[j] != 0) isWhite = false;
    if (isWhite) {
      blank_++;
      return;
    }
    for (; blank_ > 0; blank_--) add(nullptr, 0);
    add(bits, bytes);
  }

  /// End of the page: feed the paper to the edge
  void end() {
    flush();
    blank_ = 0;
    const uint8_t feed[] = {0x1B, 'd', 3};
    out_.write(feed, sizeof(feed));
  }

 private:
  static const size_t lineBytes = dots / 8;
  static const uint8_t maxLines = 24;
  Print& out_;
  uint8_t block_[maxLines * lineBytes];
  uint8_t count_ = 0;
  uint32_t blank_ = 0;

  void add(const uint8_t* bits, size_t bytes) {
    uint8_t* target = block_ + count_ * lineBytes;
    memset(target, 0, lineBytes);
    if (bytes > lineBytes) bytes = lineBytes;
    if (bytes > 0) memcpy(target, bits, bytes);
    if (++count_ == maxLines) flush();
  }

  void flush() {
    if (count_ == 0) return;
    const uint8_t head[] = {0x1D, 'v', '0', 0, (uint8_t)lineBytes, 0, count_, 0};
    out_.write(head, sizeof(head));
    out_.write(block_, count_ * lineBytes);
    count_ = 0;
  }
};

ThermalOutput thermal(THERMAL_SERIAL);

bool isRaster(const IPPJob& job) { return job.format == IPPFormat::PwgRaster; }

bool startJob(IPPJob&) {
  thermal.begin();
  raster.begin();
  return true;
}

bool processData(IPPJob& job, const uint8_t* data, size_t len) {
  if (isRaster(job)) return raster.write(data, len);
  return THERMAL_SERIAL.write(data, len) == len;
}

void endJob(IPPJob& job) {
  if (isRaster(job)) {
    raster.end();
    mono.end();
  } else {
    thermal.end();
  }
}

void setup() {
  Serial.begin(115200);
  IPPLogger::instance().begin(Serial, IPPLogger::Warn);  // shows the errors
  THERMAL_SERIAL.begin(baudRate);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(500);

  // The printable area, so that the pages have exactly the width of the printer
  printer.setMedia({"custom_48x210mm_48x210mm", "custom_48x100mm_48x100mm"});
  printer.setMargins(0, 0, 0, 0);
  printer.setResolution(203);
  printer.setFormats({IPPFormat::PwgRaster, IPPFormat::Text});
  printer.onJobStart(startJob);
  printer.onJobData(processData);
  printer.onJobEnd(endJob);

  // page -> black and white -> thermal printer
  mono.setWidth(dots);  // pages which are too wide are scaled down
  mono.onLine([](uint32_t, const uint8_t* bits, size_t bytes) {
    thermal.line(bits, bytes);
    return true;
  });
  raster.onPageStart([](const IPPRasterPage& page) { return mono.begin(page); });
  raster.onLine([](const IPPRasterPage&, uint32_t, const uint8_t* line) {
    return mono.write(line);
  });
  raster.onPageEnd([](const IPPRasterPage&) {
    thermal.end();
    return true;
  });

  printer.begin(tcp);
}

void loop() { printer.loop(); }
