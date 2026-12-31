# Document Formats

IPP describes the format of a document with a mime type. The server announces its formats, and the client selects one of them and converts the document if necessary.

The usual types are available as constants. Any other text works as well.

| Constant | Mime type | Content | Processing on a microcontroller |
|---|---|---|---|
| `IPPFormat::Text` | `text/plain` | plain text | easy |
| `IPPFormat::PwgRaster` | `image/pwg-raster` | finished pages as pixels | easy: with `IPPRasterReader` |
| `IPPFormat::Urf` | `image/urf` | finished pages as pixels (Apple) | easy: with `IPPRasterReader` |
| `IPPFormat::Jpeg` | `image/jpeg` | a picture | with a JPEG decoder library |
| `IPPFormat::Png` | `image/png` | a picture | with a PNG decoder library |
| `IPPFormat::Pdf` | `application/pdf` | document | only store or forward |
| `IPPFormat::PostScript` | `application/postscript` | document | only store or forward |
| `IPPFormat::Pcl` | `application/vnd.hp-PCL` | PCL 5 printer language | only store or forward |
| `IPPFormat::PclXl` | `application/vnd.hp-PCLXL` | PCL 6 printer language | only store or forward |
| `IPPFormat::Pclm` | `application/PCLm` | pages as pixels in a PDF structure | only store or forward |
| `IPPFormat::OpenXps` | `application/oxps` | document (Windows) | only store or forward |
| `IPPFormat::OctetStream` | `application/octet-stream` | unknown or native commands, e.g. ESC/POS or ZPL | pass on to the printer |

## Which one should I use?

Server:

| Your device | Formats |
|---|---|
| prints dots: thermal printer, e-paper, plotter, display | `PwgRaster`, and `Text` if it has fonts |
| an existing printer that you connect to the network | the languages of this printer, e.g. `Pcl`, `PostScript`, or `OctetStream` |
| stores or forwards documents | `Pdf`, `Jpeg` |

Computers can convert anything to PWG raster, so with this format you can print from any application without a printer driver.

Client: use a format from `getPrinterInfo()`. Most office printers support `Pdf`, `Jpeg` or `PwgRaster`; plain text is often missing.

## Raster Pages

```cpp
#include <TinyIPP.h>
#include <TinyIPPRaster.h>

IPPRasterReader raster;

raster.onLine([](const IPPRasterPage& page, uint32_t y, const uint8_t* line) {
  // page.width, page.bitsPerPixel, page.colorSpace ... or page.gray(line, x)
  return true;  // false aborts the job
});

printer.setFormats({IPPFormat::PwgRaster});
printer.setResolution(203);
printer.onJobStart([](IPPJob&) { raster.begin(); return true; });
printer.onJobData([](IPPJob&, const uint8_t* data, size_t len) {
  return raster.write(data, len);
});
printer.onJobEnd([](IPPJob&) { raster.end(); });
```

`IPPRasterReader` supports PWG raster and URF with 1 bit black, 8 bit gray, 24 bit RGB and 32 bit CMYK. It keeps only one line in memory: with 300 dpi, A4 needs 2.5 KB in gray and 7.5 KB in color. `onPageStart()` and `onPageEnd()` report the pages.

Select the resolution and the media that match your device, so that the computer does the scaling.

## Black and White

`IPPMonochrome` converts the lines to 1 bit per pixel (1 = black, the highest bit is on the left) and scales down pages which are too wide:

```cpp
IPPMonochrome mono;

mono.setWidth(384);  // dots of the device
mono.setMode(IPPMonochrome::Mode::Dither);  // or Threshold for sharp text and bar codes
mono.onLine([](uint32_t y, const uint8_t* bits, size_t bytes) {
  // send the dots to the device
  return true;
});
raster.onPageStart([](const IPPRasterPage& page) { return mono.begin(page); });
raster.onLine([](const IPPRasterPage&, uint32_t, const uint8_t* line) {
  return mono.write(line);
});
```

See the PrintServerThermal example, which prints on a 58 mm thermal printer.

URF can be decoded, but the server does not announce itself for AirPrint yet: see [Design and Limitations](Design.md).
