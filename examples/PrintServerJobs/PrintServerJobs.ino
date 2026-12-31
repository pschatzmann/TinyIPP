// Full control with callbacks: the job is reported as completed only after the
// (simulated) device has finished to print.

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
IPPServer printer("Job Printer");

int32_t activeJob = 0;        // job which is printing
unsigned long printedAt = 0;  // time when the device has finished

bool startJob(IPPJob& job) {
  Serial.print("Job from ");
  Serial.print(job.user);
  Serial.print(", format ");
  Serial.print(job.format);
  Serial.print(", copies ");
  Serial.println(job.copies());
  return true;  // false rejects the job
}

bool processData(IPPJob& job, const uint8_t* data, size_t len) {
  // Send the data to your device or write it to a file
  (void)job;
  (void)data;
  Serial.print("Bytes: ");
  Serial.println(static_cast<unsigned long>(len));
  return true;  // false aborts the job
}

void endJob(IPPJob& job) {
  if (job.isFinal()) return;  // canceled or aborted
  activeJob = job.id;
  printedAt = millis() + 3000;
}

void setup() {
  Serial.begin(115200);
  IPPLogger::instance().begin(Serial, IPPLogger::Warn);  // shows the errors
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(500);

  printer.setFormats({IPPFormat::Pdf, IPPFormat::Jpeg, IPPFormat::Text});
  printer.setMedia({"iso_a4_210x297mm", "iso_a5_148x210mm"});
  printer.setMaxCopies(9);
  printer.setDuplex(true);
  printer.onJobStart(startJob);
  printer.onJobData(processData);
  printer.onJobEnd(endJob);
  printer.onIdentify([]() { Serial.println("Here I am!"); });
  printer.setAutoComplete(false);  // we call completeJob()
  printer.begin(tcp);
}

void loop() {
  printer.loop();
  if (activeJob != 0 && static_cast<long>(millis() - printedAt) >= 0) {
    printer.completeJob(activeJob);
    activeJob = 0;
  }
}
