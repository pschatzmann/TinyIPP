// Network printer which does not need any paper: each printed document is stored
// as PDF file on a SD card, with the name of the print job.
//
// Needs https://github.com/pschatzmann/TinyPDF
//
// Linux: lpadmin -p pdf -E -v ipp://<ip address>/ipp/print -m everywhere

#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>  // or e.g. WiFiS3.h, WiFiNINA.h
#endif
#include <SD.h>
#include <SPI.h>
#include <TinyIPP.h>
#include <TinyIPPPDF.h>

#ifndef IPP_PORT
#define IPP_PORT 631
#endif
#ifndef PDF_FOLDER
#define PDF_FOLDER "/"
#endif

const char* ssid = "your-ssid";
const char* password = "your-password";
const int chipSelect = 5;  // change this to the pin of your board

WiFiServer tcp(IPP_PORT);
IPPServer printer("PDF Printer");
IPPPDFStore store;

void setup() {
  Serial.begin(115200);
  IPPLogger::instance().begin(Serial, IPPLogger::Warn);  // shows the errors
  PDFLogger::instance().begin(Serial);
  if (!SD.begin(chipSelect)) Serial.println("SD card failed");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(500);

  printer.setColor(true);
  printer.setResolution(150);  // higher values need more space
  store.onStored([](IPPJob&, const char* fileName) { Serial.println(fileName); });
  store.begin(printer, SD, FILE_WRITE, PDF_FOLDER);
  printer.begin(tcp);
}

void loop() { printer.loop(); }
