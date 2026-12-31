# The sketches on the desktop. Port 631 needs special rights, so we use 8631.
set(TINYIPP_EXAMPLE_PORT 8631 CACHE STRING "Port of the example print servers")
set(TINYIPP_EXAMPLE_PRINTER "ipp://localhost:8631/ipp/print" CACHE STRING
    "Printer which is used by the example clients")

foreach(sketch PrintServerWiFi PrintServerEthernet PrintServerJobs PrintServerThermal
        PrintClientWiFi PrintClientEthernet PrinterInfo)
  arduino_sketch(${sketch} ${sketch}/${sketch}.ino
    LIBRARIES TinyIPP
    DEFINITIONS HOST_DESKTOP IPP_PORT=${TINYIPP_EXAMPLE_PORT}
                THERMAL_SERIAL=Serial
                IPP_PRINTER="${TINYIPP_EXAMPLE_PRINTER}")
endforeach()

# Printer which announces itself with TinyMDNS. We need only the header: the
# CMake file of the library would build its tests as well. Use a local copy with
# -DFETCHCONTENT_SOURCE_DIR_TINYMDNS=/path/to/TinyMDNS
option(TINYIPP_MDNS_EXAMPLE "Build the example which needs TinyMDNS" ON)
if(TINYIPP_MDNS_EXAMPLE)
  FetchContent_Declare(tinymdns
    GIT_REPOSITORY https://github.com/pschatzmann/TinyMDNS.git
    GIT_TAG main)  # needs setIP()
  FetchContent_GetProperties(tinymdns)
  if(NOT tinymdns_POPULATED)
    FetchContent_Populate(tinymdns)
  endif()
  arduino_sketch(PrintServerMDNS PrintServerMDNS/PrintServerMDNS.ino
    LIBRARIES TinyIPP
    DEFINITIONS HOST_DESKTOP IPP_PORT=${TINYIPP_EXAMPLE_PORT})
  target_include_directories(PrintServerMDNS PRIVATE ${tinymdns_SOURCE_DIR}/src)
endif()

# Sketches which create PDF documents with TinyPDF
if(TINYIPP_PDF)
  foreach(sketch PrintClientPDF PrintServerPDF)
    arduino_sketch(${sketch} ${sketch}/${sketch}.ino
      LIBRARIES TinyIPP
      DEFINITIONS HOST_DESKTOP IPP_PORT=${TINYIPP_EXAMPLE_PORT}
                  PDF_FOLDER=""
                  IPP_PRINTER="${TINYIPP_EXAMPLE_PRINTER}")
    target_include_directories(${sketch} PRIVATE ${TINYIPP_PDF_INCLUDE})
  endforeach()
endif()
