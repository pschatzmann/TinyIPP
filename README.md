# TinyIPP

[![Arduino Library](https://img.shields.io/badge/Arduino-Library-blue.svg)](https://www.arduino.cc/reference/en/libraries/)
[![CMake](https://img.shields.io/badge/CMake-Supported-blue.svg)](https://github.com/pschatzmann/TinyIPP/blob/main/CMakeLists.txt)
[![License: Apache](https://img.shields.io/badge/License-Apache-yellow.svg)](https://opensource.org/licenses/Apache-2.0)

## Overview

A header-only __IPP (Internet Printing Protocol) server and client__ for Arduino. The server turns your microcontroller into a network printer; the client prints on network printers and CUPS queues.

### Usage Scenarios

Server:

- Put an old serial, USB or parallel printer on the network
- Print to receipt, label or thermal printers from any computer
- Drive plotters, displays or e-paper with "printed" content
- Store each printed document as PDF file on an SD card, or forward it
- Simulate a printer to test other software

Client:

- Print sensor reports, logs or alarms without a PC
- Print labels, tickets or receipts at the press of a button
- Create and print PDF documents with text, graphics and images
- Monitor the state of printers and their jobs

### Why a new Library?

The IPP projects for microcontrollers that I found are complete print server applications for specific boards and printers. TinyIPP is a building block for your own sketches:

- __Server and client__ in one library
- __Any network__: WiFi, Ethernet or whatever provides an Arduino `Client`
- __Small memory needs__: documents are streamed and never kept in memory
- __PSRAM__ is used automatically on the ESP32 and RP2350, if available
- __No mandatory dependencies__ besides the Arduino core
- __Tested on the desktop__, also against the IPP tools of CUPS

To make your printer show up in the print dialogs, combine it with [TinyMDNS](https://github.com/pschatzmann/TinyMDNS): it announces the printer on any network, see the [PrintServerMDNS](examples/PrintServerMDNS/PrintServerMDNS.ino) example.

The library transports documents in the [formats](https://github.com/pschatzmann/TinyIPP/wiki/Document-formats) which you offer (e.g. text, PDF, JPEG). For devices which print dots it can also decode raster pages line by line and convert them to black and white: so a small thermal printer can print from any application.

With [TinyPDF](https://github.com/pschatzmann/TinyPDF) you can create PDF documents: see the [PrintClientPDF](examples/PrintClientPDF/PrintClientPDF.ino) and [PrintServerPDF](examples/PrintServerPDF/PrintServerPDF.ino) examples.

## Documentation

- [Wiki](https://github.com/pschatzmann/TinyIPP/wiki): [Server](https://github.com/pschatzmann/TinyIPP/wiki/Server), [Client](https://github.com/pschatzmann/TinyIPP/wiki/Client), [Document Formats](https://github.com/pschatzmann/TinyIPP/wiki/Document-formats), [Networking](https://github.com/pschatzmann/TinyIPP/wiki/Networking), [Desktop Build](https://github.com/pschatzmann/TinyIPP/wiki/Desktop-build), [Design](https://github.com/pschatzmann/TinyIPP/wiki/Design)
- [Examples](examples)
- [Class Documentation](https://pschatzmann.github.io/TinyIPP/annotated.html)

## Installation in Arduino

You can download the library as zip and call include Library -> zip library. Or you can git clone this project into the Arduino libraries folder e.g. with

```
cd  ~/Documents/Arduino/libraries
git clone https://github.com/pschatzmann/TinyIPP.git
git clone https://github.com/pschatzmann/TinyPDF.git   # optional: PDF documents
git clone https://github.com/pschatzmann/TinyMDNS.git  # optional: announce the printer
```

TinyPDF is only needed if you create PDF documents or if you include `TinyIPPPDF.h`, TinyMDNS only for the PrintServerMDNS example.

I recommend to use git because you can easily update to the latest version just by executing the ```git pull``` command in the project folders.
