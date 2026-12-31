// Prints a text on a network printer, using WiFi.

#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>  // or e.g. WiFiS3.h, WiFiNINA.h
#endif
#include <TinyIPP.h>

#ifndef IPP_PRINTER
#define IPP_PRINTER "ipp://192.168.1.20/ipp/print"
#endif

const char* ssid = "your-ssid";
const char* password = "your-password";

WiFiClient tcp;  // WiFiClientSecure for ipps
IPPClient printer(tcp);

void setup() {
  Serial.begin(115200);
  IPPLogger::instance().begin(Serial, IPPLogger::Warn);  // shows the errors
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(500);

  printer.begin(IPP_PRINTER);

  IPPJobOptions options;
  options.jobName = "Sensor report";

  // Not all printers support text: see the PrinterInfo example
  printer.beginJob(IPPFormat::Text, options);
  printer.println("Sensor report");
  printer.print("Uptime in ms: ");
  printer.println(millis());
  printer.print("\f");  // form feed: ejects the page
  int32_t id = printer.endJob();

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
