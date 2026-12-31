# Server

`IPPServer` receives print jobs. Call `begin()` with the server object of your network library and `loop()` in the Arduino loop.

## Processing the Documents

The simplest way is to write everything to a `Print`:

```cpp
printer.setOutput(Serial1);
```

Or use callbacks:

| Method | Called |
|---|---|
| `onJobStart(bool(IPPJob&))` | before the first data: `false` rejects the job |
| `onJobData(bool(IPPJob&, const uint8_t*, size_t))` | for each part of the document: `false` aborts the job |
| `onJobEnd(void(IPPJob&))` | once per started job. Check `job.state`: it might be aborted or canceled |
| `onJobState(void(IPPJob&))` | for each change of the job state |
| `onIdentify(void())` | when a user wants to find the printer |

`IPPJob` provides `id`, `name`, `user`, `format`, `copies()` and the other requested options with `option("sides")`. The options are deleted when the job is final.

## Description of the Printer

Call these methods before `begin()`:

| Method | Default |
|---|---|
| `setInfo()`, `setLocation()`, `setMakeAndModel()` | |
| `setFormats({...})` | `application/octet-stream`, `text/plain` |
| `setMedia({...})` with [PWG names](https://ftp.pwg.org/pub/pwg/standards/std-pwgmsn20-20130328-5101.1.pdf) | `iso_a4_210x297mm`, `na_letter_8.5x11in` |
| `setMargins(top, bottom, left, right)` in 1/100 mm | 423 |
| `setResolution(dpi)` | 300 |
| `setColor(bool)`, `setDuplex(bool)` | false |
| `setMaxCopies(n)`: your sketch must print the copies | 1 |
| `setPath()` | `/ipp/print` |
| `setAttribute()`: adds or replaces any printer attribute | |

Clients choose the document format from the list in `setFormats()`: offer only what your device can process. See [Document Formats](Formats.md).

## Slow Devices

By default a job is completed as soon as it was received. If printing takes longer, take over the control:

```cpp
printer.setAutoComplete(false);
...
printer.completeJob(id);  // or abortJob(id)
```

Until then other jobs are answered with "busy", and the clients try again. See the PrintServerJobs example.

## Printer State

```cpp
printer.setReady(false, "media-empty");  // stopped: jobs are answered with "busy"
printer.setReady(true);
printer.setAcceptingJobs(false);         // reject all new jobs
```

A status page is available in the browser at `http://<address>:<port>/`.

## Printing from a Computer

Linux (CUPS):

```
ipptool -tv -f document.txt -d filetype=text/plain ipp://<address>/ipp/print print-job.test
```

To create a permanent queue, use `lpadmin -p arduino -E -v ipp://<address>/ipp/print -m everywhere`. This needs a server that offers `application/pdf`, `image/pwg-raster` or `image/jpeg`.
