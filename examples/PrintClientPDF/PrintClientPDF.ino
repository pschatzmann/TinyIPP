// Creates a PDF document and prints it on a network printer, using WiFi. The
// document is sent while it is created, so it does not need any memory.
//
// Needs https://github.com/pschatzmann/TinyPDF

#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>  // or e.g. WiFiS3.h, WiFiNINA.h
#endif
#include <TinyIPP.h>
#include <TinyPDF.h>

#ifndef IPP_PRINTER
#define IPP_PRINTER "ipp://192.168.1.20/ipp/print"
#endif

const char* ssid = "your-ssid";
const char* password = "your-password";

WiFiClient tcp;  // WiFiClientSecure for ipps
IPPClient printer(tcp);
PDFDocument pdf(printer);  // writes to the print job

/// Draws the values as bar chart: x, y is the bottom left corner
void drawChart(float x, float y, const int* values, int count) {
  const float barWidth = 30;
  pdf.setFont(PDFFont::Helvetica, 9);
  for (int j = 0; j < count; j++) {
    float left = x + 10 + j * (barWidth + 10);
    float height = values[j] * 4;
    pdf.setFillColor(PDFColor(70, 130, 180));
    pdf.fillRect(left, y - height, barWidth, height);
    pdf.drawText(left + barWidth / 2, y - height - 4, String(values[j]), PDFAlign::Center);
  }
  pdf.drawLine(x, y, x + 10 + count * (barWidth + 10), y);
}

bool createReport() {
  const int temperatures[] = {18, 19, 22, 25, 24, 21, 19};

  pdf.setTitle("Sensor report");
  pdf.begin(PDFPageSize::a4());  // must match the media of the job
  pdf.setFont(PDFFont::HelveticaBold, 20);
  pdf.println("Sensor report");
  pdf.setFont(PDFFont::Helvetica, 12);
  pdf.print("Uptime in ms: ");
  pdf.println(millis());
  pdf.println("Temperatures in °C:");
  drawChart(36, 220, temperatures, 7);
  return pdf.end();
}

void setup() {
  Serial.begin(115200);
  IPPLogger::instance().begin(Serial, IPPLogger::Warn);  // shows the errors
  PDFLogger::instance().begin(Serial);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(500);

  printer.begin(IPP_PRINTER);

  IPPJobOptions options;
  options.jobName = "Sensor report";
  options.media = "iso_a4_210x297mm";

  int32_t id = -1;
  if (printer.beginJob(IPPFormat::Pdf, options)) {
    if (createReport()) {
      id = printer.endJob();
    } else {
      printer.abortJob();  // do not print incomplete documents
    }
  }

  if (id < 0) {
    Serial.print("Printing has failed: ");
    Serial.println(printer.errorMessage());
    return;
  }
  Serial.print("Job ");
  Serial.println(id);
  Serial.println(printer.waitForJob(id) ? "Printed" : printer.errorMessage());
}

void loop() { delay(1000); }
