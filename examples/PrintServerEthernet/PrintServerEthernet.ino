// A network printer which writes the received text to Serial, using Ethernet.
// Only the network classes are different from the WiFi example.

#include <SPI.h>
#include <Ethernet.h>
#ifdef HOST_DESKTOP
#include <WiFi.h>  // Arduino-Emulator: provides EthernetServer
#endif
#include <TinyIPP.h>

#ifndef IPP_PORT
#define IPP_PORT 631
#endif

byte mac[] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED};

EthernetServer tcp(IPP_PORT);
IPPServer printer("Arduino Printer");

void setup() {
  Serial.begin(115200);
  IPPLogger::instance().begin(Serial, IPPLogger::Info);

  if (!Ethernet.begin(mac)) {
    Serial.println("Ethernet has failed");
    while (true) delay(1000);
  }

  printer.setFormats({IPPFormat::Text, IPPFormat::OctetStream});
  printer.setOutput(Serial);
  printer.setMaxConnections(2);  // the W5100 has only 4 sockets
  printer.begin(tcp);

  Serial.print("ipp://");
  Serial.print(Ethernet.localIP());
  Serial.print(":");
  Serial.print(IPP_PORT);
  Serial.println(printer.path());
}

void loop() {
  Ethernet.maintain();
  printer.loop();
}
