# Client

`IPPClient` works with any Arduino `Client`.

```cpp
WiFiClient tcp;
IPPClient printer(tcp);
printer.begin("ipp://192.168.1.20:631/ipp/print");
```

The path depends on the printer: `/ipp/print` is the usual one, CUPS queues use `/printers/<name>`.

## Printing

All methods return the job id, or -1 on error.

```cpp
// text or data in memory
printer.print("Hello\f", IPPFormat::Text);
printer.print(data, size, IPPFormat::Jpeg);

// from a stream, e.g. a file
printer.print(file, file.size(), IPPFormat::Pdf);

// generated on the fly
printer.beginJob(IPPFormat::Text);
printer.println("Temperature: 21.5");
int32_t id = printer.endJob();
```

The printer must support the format, and many do not support plain text: see [Document Formats](Formats.md). Check it with `getPrinterInfo()`.

## Options

```cpp
IPPJobOptions options;
options.jobName = "Report";
options.copies = 2;
options.media = "iso_a4_210x297mm";
options.sides = "two-sided-long-edge";
options.colorMode = "monochrome";
options.fidelity = true;  // reject the job if an option is not supported
printer.print(file, file.size(), IPPFormat::Pdf, options);
```

## Information and Jobs

```cpp
IPPPrinterInfo info;
if (printer.getPrinterInfo(info) && info.supportsFormat(IPPFormat::Pdf)) ...

printer.waitForJob(id);
printer.cancelJob(id);
std::vector<IPPJobInfo> jobs;
printer.getJobs(jobs);
```

## Errors

`errorMessage()` explains why a call has failed; `status()` has the IPP status and `httpStatus()` the HTTP status.

## Other Operations

```cpp
IPPMessage request = printer.createRequest(IPPOperation::GetPrinterAttributes);
request.groups[0].add(IPPAttribute::keyword("requested-attributes", "marker-levels"));
IPPMessage response;
if (printer.execute(request, response)) {
  const IPPAttribute* levels = response.find(IPPTag::Printer, "marker-levels");
}
```
