// Shows the description of a printer and its jobs.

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

WiFiClient tcp;
IPPClient printer(tcp);

void setup() {
  Serial.begin(115200);
  IPPLogger::instance().begin(Serial, IPPLogger::Warn);  // shows the errors
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(500);

  printer.begin(IPP_PRINTER);

  IPPPrinterInfo info;
  if (!printer.getPrinterInfo(info)) {
    Serial.println(printer.errorMessage());
    return;
  }
  Serial.print("Name: ");
  Serial.println(info.name);
  Serial.print("Model: ");
  Serial.println(info.makeAndModel);
  Serial.print("Accepting jobs: ");
  Serial.println(info.acceptingJobs ? "yes" : "no");
  for (const String& format : info.formats) {
    Serial.print("Format: ");
    Serial.println(format);
  }

  std::vector<IPPJobInfo> jobs;
  if (printer.getJobs(jobs)) {
    for (const IPPJobInfo& job : jobs) {
      Serial.print("Job ");
      Serial.print(job.id);
      Serial.print(": ");
      Serial.print(job.name);
      Serial.print(" ");
      Serial.println(ippJobStateText(job.state));
    }
  }
}

void loop() { delay(1000); }
