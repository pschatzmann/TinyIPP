# Design and Limitations

## Structure

| File | |
|---|---|
| `IPPServer.h`, `IPPClient.h` | the API |
| `IPPJob.h` | job of the server |
| `IPPNetwork.h` | adapters for the network libraries |
| `IPPHttp.h` | HTTP/1.1 |
| `IPPCodec.h`, `IPPMessage.h` | binary format and data model |
| `IPPTypes.h` | constants |
| `IPPRasterReader.h`, `IPPMonochrome.h` | optional: raster pages (`TinyIPPRaster.h`) |
| `IPPLogger.h` | logging |

## Memory

- Documents are streamed. Responses are generated twice: first to determine the length and then to send them, so they do not need any buffer.
- Each connection uses about 2 x 512 bytes: see `TINYIPP_BUFFER_SIZE`.
- The attributes of a request are limited to 8 KB (`setMaxRequestBytes()`), those of a response to 32 KB (`setMaxResponseBytes()`).

The C++ standard library is needed, so the 8 bit AVR boards are not supported.

## Logging

```cpp
IPPLogger::instance().begin(Serial, IPPLogger::Debug);
```

## Supported Operations of the Server

Print-Job, Validate-Job, Create-Job, Send-Document, Close-Job, Cancel-Job, Cancel-My-Jobs, Get-Jobs, Get-Job-Attributes, Get-Printer-Attributes, Identify-Printer (with `onIdentify()`).

## Limitations

- Only raster pages can be decoded: all other documents are passed on as they are.
- The server has no queue: it processes one job at a time, and `loop()` blocks while a document is received.
- No authentication: everybody in the network can print and cancel jobs. Do not expose the server to the internet.
- No compressed documents, Print-URI, or jobs with several documents.
- AirPrint is not supported yet: URF can be decoded, but the additional mDNS subtype and attributes are missing.
