/* Reference for interop_raster: decodes a file with libcups to PNM
   cups_raster <input> <output> [rgb]
   With rgb the gray pages are written as RGB */
#include <cups/raster.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  int fd = open(argv[1], O_RDONLY);
  FILE* out = fopen(argv[2], "wb");
  cups_raster_t* raster = fd < 0 ? NULL : cupsRasterOpen(fd, CUPS_RASTER_READ);
  if (raster == NULL || out == NULL) return 2;
  cups_page_header2_t header;
  int pages = 0;
  int rgb = argc > 3;
  while (cupsRasterReadHeader2(raster, &header)) {
    int type = header.cupsBitsPerPixel == 1 ? 4 : header.cupsBitsPerPixel == 8 ? 5 : 6;
    int copies = type == 5 && rgb ? 3 : 1;
    if (copies == 3) type = 6;
    fprintf(out, "P%d\n%u %u\n", type, header.cupsWidth, header.cupsHeight);
    if (type != 4) fprintf(out, "255\n");
    unsigned char* line = malloc(header.cupsBytesPerLine);
    for (unsigned y = 0; y < header.cupsHeight; y++) {
      if (cupsRasterReadPixels(raster, line, header.cupsBytesPerLine) == 0) return 1;
      if (copies == 1) fwrite(line, 1, header.cupsBytesPerLine, out);
      for (unsigned x = 0; copies == 3 && x < 3 * header.cupsWidth; x++) fputc(line[x / 3], out);
    }
    free(line);
    pages++;
  }
  cupsRasterClose(raster);
  fclose(out);
  return pages > 0 ? 0 : 1;
}
