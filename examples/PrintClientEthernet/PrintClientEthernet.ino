// Prints a text on a network printer, using Ethernet.
// Only the network classes are different from the WiFi example.

#include <SPI.h>
#include <Ethernet.h>
#include <TinyIPP.h>

#ifndef IPP_PRINTER
#define IPP_PRINTER "ipp://192.168.1.20/ipp/print"
#endif

byte mac[] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED};

EthernetClient tcp;
IPPClient printer(tcp);

void setup() {
  Serial.begin(115200);
  IPPLogger::instance().begin(Serial, IPPLogger::Warn);  // shows the errors
  if (!Ethernet.begin(mac)) {
    Serial.println("Ethernet has failed");
    return;
  }

  printer.begin(IPP_PRINTER);
  int32_t id = printer.print("Hello from Arduino\r\n\f", IPPFormat::Text);
  if (id < 0) {
    Serial.print("Printing has failed: ");
    Serial.println(printer.errorMessage());
  } else {
    Serial.print("Job ");
    Serial.println(id);
  }
}

void loop() { delay(1000); }
