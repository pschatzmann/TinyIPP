# Desktop Build and Tests

The sketches and tests run on Linux with the [Arduino-Emulator](https://github.com/pschatzmann/Arduino-Emulator), which is downloaded automatically.

```
cmake -S . -B build
cmake --build build -j4
ctest --test-dir build -j4 --output-on-failure
```

| Option | Default | |
|---|---|---|
| `TINYIPP_BUILD_TESTS` | ON | tests |
| `TINYIPP_BUILD_EXAMPLES` | ON | example sketches |
| `TINYIPP_MDNS_EXAMPLE` | ON | example which needs TinyMDNS (downloaded) |
| `TINYIPP_SANITIZE` | OFF | AddressSanitizer and UBSan |
| `TINYIPP_TLS` | OFF | TLS in the emulator |
| `TINYIPP_EXAMPLE_PORT` | 8631 | port of the example servers |
| `TINYIPP_EXAMPLE_PRINTER` | `ipp://localhost:8631/ipp/print` | printer of the example clients |
| `FETCHCONTENT_SOURCE_DIR_ARDUINO_EMULATOR` | | use a local copy of the emulator |

## Running the Examples

```
./build/examples/PrintServerWiFi
./build/examples/PrintClientWiFi    # in another terminal
```

## Tests

- `codec`, `codec-random`: encoding, invalid and randomly changed messages
- `server`, `client`: with simulated connections
- `loopback`: client and server with real connections
- `ipptool-ipp-1.1`, `ipptool-ipp-2.0`: the server with the test files of CUPS
- `raster`: decoding and conversion of pages
- `cups-raster`: pages created by Ghostscript, compared with the decoder of CUPS
- `ippeveprinter`: the client with the printer simulation of CUPS

The tests with CUPS are only available if `ipptool`, `ippeveprinter`, `gs` and the CUPS development files are installed.

## Use in your own Project

```cmake
add_subdirectory(TinyIPP)
target_link_libraries(my_app PRIVATE TinyIPP::TinyIPP)
```

You need to provide the Arduino API, e.g. with the emulator.
