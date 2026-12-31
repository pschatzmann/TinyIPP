// Converts a PWG raster or URF file to PDF: the parameters are the environment
// variables INPUT and OUTPUT
#include <Arduino.h>
#include <TinyIPPPDF.h>

#include <cstdio>

class FilePrint : public Print {
 public:
  FILE* file = nullptr;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* data, size_t len) override { return fwrite(data, 1, len, file); }
};

int main() {
  const char* input = getenv("INPUT");
  const char* output = getenv("OUTPUT");
  if (input == nullptr || output == nullptr) return 2;
  FILE* in = fopen(input, "rb");
  FilePrint out;
  out.file = fopen(output, "wb");
  if (in == nullptr || out.file == nullptr) return 2;

  IPPRasterToPDF converter;
  bool ok = converter.begin(out);
  uint8_t buffer[512];
  size_t n;
  while (ok && (n = fread(buffer, 1, sizeof(buffer), in)) > 0) ok = converter.write(buffer, n);
  ok = converter.end() && ok;
  if (!ok) printf("error: %s\n", converter.reader().errorText());
  fclose(in);
  return fclose(out.file) == 0 && ok ? 0 : 1;
}
