// Print server for the tests with ipptool. The parameters are environment
// variables, because the emulator declares main() without arguments:
// PORT and (optional) OUTPUT, the file for the printed data
#include <WiFi.h>
#include <TinyIPP.h>

#include <cstdio>

int main() {
  const char* port = getenv("PORT");
  const char* output = getenv("OUTPUT");
  if (port == nullptr) return 2;
  WiFiServer tcp(atoi(port));
  IPPServer printer("Interop");
  FILE* file = output != nullptr ? fopen(output, "wb") : nullptr;
  printer.setFormats({"application/pdf", "image/pwg-raster", "image/jpeg",
                      "text/plain", "application/octet-stream"});
  printer.setMaxCopies(99);
  printer.setColor(true);
  printer.setDuplex(true);
  printer.setLocation("Test");
  printer.onIdentify([]() {});
  printer.onJobData([&](IPPJob&, const uint8_t* data, size_t len) {
    if (file != nullptr) {
      fwrite(data, 1, len, file);
      fflush(file);
    }
    return true;
  });
  printer.begin(tcp);
  while (true) printer.loop();
}
