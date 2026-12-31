// A network printer which announces itself with mDNS, so that computers can
// find it without knowing the address.
//
// Needs the library https://github.com/pschatzmann/TinyMDNS, which works with
// any UDP class: for Ethernet replace the WiFi classes with EthernetServer and
// EthernetUDP.

#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>  // or e.g. WiFiS3.h, WiFiNINA.h
#endif
#include <WiFiUdp.h>
#define TINY_MDNS_MAX_PACKET 1024  // the description of the printer is long
#include <TinyMDNS.h>
#include <TinyIPP.h>

#ifndef IPP_PORT
#define IPP_PORT 631
#endif

const char* ssid = "your-ssid";
const char* password = "your-password";

WiFiServer tcp(IPP_PORT);
WiFiUDP udp;
IPPServer printer("Arduino Printer");
TinyMDNS mdns(udp);

void setup() {
  Serial.begin(115200);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(500);

  printer.setLocation("Workshop");
  printer.setFormats({IPPFormat::Text, IPPFormat::OctetStream});
  printer.setOutput(Serial);
  printer.begin(tcp);

  mdns.setIP(WiFi.localIP());
  if (!mdns.begin("arduino-printer")) Serial.println("mDNS has failed");
  mdns.setInstanceName("Arduino Printer");  // name in the print dialogs
  printer.advertise(mdns, IPP_PORT);

  Serial.print("ipp://arduino-printer.local:");
  Serial.print(IPP_PORT);
  Serial.println(printer.path());
}

void loop() {
  mdns.update();
  printer.loop();
}
