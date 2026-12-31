# Networking

The library does not include any network header: you select the network in the sketch.

| Network | Server | Client |
|---|---|---|
| WiFi (ESP32, ESP8266, Pico W, UNO R4, ...) | `WiFiServer` | `WiFiClient` |
| Ethernet library (W5100, W5500) | `EthernetServer` | `EthernetClient` |
| ESP32 with `ETH.h` | `NetworkServer` | `NetworkClient` |

`IPPServer::begin()` accepts any class which has `begin()` and `accept()`, or only `available()` in older libraries. The differences are resolved at compile time.

On the ESP32 use `ETH.h`, which is part of the core, instead of the Ethernet library.

## Several Networks

```cpp
printer.begin(wifiServer);
printer.begin(ethernetServer);
```

## Your own Network

- Implement `IPPNetwork` and `IPPConnection` and pass the object to `begin()`, or
- accept the connection yourself and call `printer.handleClient(client)`.

## Connections

Clients keep their connections open. The server serves 3 connections and closes unused ones after 10 seconds: see `setMaxConnections()` and `setKeepAlive()`. The W5100 has only 4 sockets, so 2 connections are a good choice there.

## TLS

The client supports `ipps` if you use a secure client, e.g. `WiFiClientSecure`. For a `Client` without TLS, `ipps` uris do not work.

If your server class provides TLS connections, call `printer.setSecure(true)` to announce `ipps` uris.

## mDNS

`advertise()` announces the printer, so that computers can find it. It works with

- [TinyMDNS](https://github.com/pschatzmann/TinyMDNS): for any board and network which provides a UDP class
- the `MDNS` object of the ESP32, ESP8266 and RP2040 cores

```cpp
#define TINY_MDNS_MAX_PACKET 1024
#include <TinyMDNS.h>
...
WiFiUDP udp;  // or EthernetUDP
TinyMDNS mdns(udp);

mdns.setIP(WiFi.localIP());
mdns.begin("arduino-printer");
mdns.setInstanceName("Arduino Printer");
printer.advertise(mdns, 631);
```

Call `mdns.update()` in the loop. TinyMDNS sends nothing if the description does not fit into `TINY_MDNS_MAX_PACKET`, so increase it as shown. See the PrintServerMDNS example.

A client can find the printers:

```cpp
int count = mdns.queryService("ipp", "tcp");
for (int j = 0; j < count; j++) {
  String path = "/";
  path += mdns.txt(j, "rp");
  printer.begin(mdns.IP(j).toString().c_str(), mdns.port(j), path.c_str());
}
```
