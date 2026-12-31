// A network printer which writes the received text to Serial, using WiFi.
//
// Print from Linux or macOS with e.g.
//   ipptool -tv -f document.txt -d filetype=text/plain
//       ipp://<ip address>/ipp/print print-job.test

#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>  // or e.g. WiFiS3.h, WiFiNINA.h
#endif
#include <TinyIPP.h>

#ifndef IPP_PORT
#define IPP_PORT 631
#endif

const char* ssid = "your-ssid";
const char* password = "your-password";

WiFiServer tcp(IPP_PORT);
IPPServer printer("Arduino Printer");

void setup() {
  Serial.begin(115200);
  IPPLogger::instance().begin(Serial, IPPLogger::Info);

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(500);

  printer.setLocation("Workshop");
  printer.setFormats({IPPFormat::Text, IPPFormat::OctetStream});
  printer.setOutput(Serial);  // or Serial1 with a thermal printer
  printer.begin(tcp);

  // To make the printer visible in the network (ESP32: include ESPmDNS.h)
  // MDNS.begin("arduino-printer");
  // printer.advertise(MDNS, IPP_PORT);

  Serial.print("ipp://");
  Serial.print(WiFi.localIP());
  Serial.print(":");
  Serial.print(IPP_PORT);
  Serial.println(printer.path());
}

void loop() { printer.loop(); }
