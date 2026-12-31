// Decodes a PWG raster or URF file to PNM: the parameters are the environment
// variables INPUT and OUTPUT. With WIDTH we write the monochrome version.
#include <Arduino.h>
#include <TinyIPPRaster.h>

#include <cstdio>

int main() {
  const char* input = getenv("INPUT");
  const char* output = getenv("OUTPUT");
  const char* width = getenv("WIDTH");
  if (input == nullptr || output == nullptr) return 2;
  FILE* in = fopen(input, "rb");
  FILE* out = fopen(output, "wb");
  if (in == nullptr || out == nullptr) return 2;

  IPPMonochrome mono;
  if (width != nullptr) mono.setWidth(static_cast<uint32_t>(atoi(width)));
  mono.onLine([&](uint32_t, const uint8_t* bits, size_t bytes) {
    return fwrite(bits, 1, bytes, out) == bytes;
  });
  IPPRasterReader reader;
  reader.onPageStart([&](const IPPRasterPage& page) {
    if (width != nullptr) {
      if (!mono.begin(page)) return false;
      fprintf(out, "P4\n%u %u\n", static_cast<unsigned>(mono.width()), static_cast<unsigned>(mono.height()));
      return true;
    }
    int type = page.bitsPerPixel == 1 ? 4 : page.bitsPerPixel == 8 ? 5 : 6;
    fprintf(out, "P%d\n%u %u\n", type, static_cast<unsigned>(page.width), static_cast<unsigned>(page.height));
    if (type != 4) fprintf(out, "255\n");
    return true;
  });
  reader.onLine([&](const IPPRasterPage& page, uint32_t, const uint8_t* line) {
    if (width != nullptr) return mono.write(line);
    return fwrite(line, 1, page.bytesPerLine, out) == page.bytesPerLine;
  });
  reader.begin();
  uint8_t buffer[512];
  size_t n;
  while ((n = fread(buffer, 1, sizeof(buffer), in)) > 0)
    if (!reader.write(buffer, n)) break;
  if (reader.error() != IPPRasterReader::Error::None) printf("error: %s\n", reader.errorText());
  bool ok = reader.end();
  printf("%u pages\n", static_cast<unsigned>(reader.page().number));
  fclose(in);
  fclose(out);
  return ok ? 0 : 1;
}
