# We want to see only our own warnings
get_target_property(_emulator_dirs arduino_emulator INTERFACE_INCLUDE_DIRECTORIES)

function(tinyipp_executable name source)
  add_executable(${name} ${source})
  target_link_libraries(${name} PRIVATE TinyIPP arduino_emulator)
  target_include_directories(${name} SYSTEM PRIVATE ${_emulator_dirs})
  target_compile_options(${name} PRIVATE -Wall -Wextra)
endfunction()

find_package(Threads REQUIRED)
foreach(test codec server client loopback raster allocator)
  tinyipp_executable(test_${test} test_${test}.cpp)
  add_test(NAME ${test} COMMAND test_${test})
  set_tests_properties(${test} PROPERTIES TIMEOUT 120)
endforeach()
foreach(seed 12345 23456 34567 45678)
  add_test(NAME codec-random-${seed} COMMAND test_codec)
  set_tests_properties(codec-random-${seed} PROPERTIES
    ENVIRONMENT SEED=${seed} TIMEOUT 120)
endforeach()
target_link_libraries(test_loopback PRIVATE Threads::Threads)

# The same tests with the standard allocator
foreach(test server client loopback raster)
  tinyipp_executable(test_${test}_std test_${test}.cpp)
  target_compile_definitions(test_${test}_std PRIVATE TINYIPP_TEST_STD)
  add_test(NAME ${test}-std COMMAND test_${test}_std)
  set_tests_properties(${test}-std PROPERTIES TIMEOUT 120)
endforeach()
target_link_libraries(test_loopback_std PRIVATE Threads::Threads)

if(TINYIPP_PDF)
  tinyipp_executable(test_pdf test_pdf.cpp)
  target_include_directories(test_pdf PRIVATE ${TINYIPP_PDF_INCLUDE})
  add_test(NAME pdf COMMAND test_pdf)
  set_tests_properties(pdf PROPERTIES TIMEOUT 120)
endif()

# ---- Tests with the tools of CUPS, if they are installed
find_program(IPPTOOL ipptool)
find_program(IPPEVEPRINTER ippeveprinter)
set(_interop ${CMAKE_CURRENT_SOURCE_DIR}/interop)
if(IPPTOOL)
  get_filename_component(_prefix ${IPPTOOL} DIRECTORY)
  find_path(IPPTOOL_DATA ipp-1.1.test
    PATHS ${_prefix}/../share/cups/ipptool /usr/share/cups/ipptool
    NO_DEFAULT_PATH)
endif()

if(IPPTOOL AND IPPTOOL_DATA)
  tinyipp_executable(interop_server interop/interop_server.cpp)
  foreach(suite ipp-1.1 ipp-2.0)
    add_test(NAME ipptool-${suite}
      COMMAND ${_interop}/run_ipptool.sh $<TARGET_FILE:interop_server>
              ${IPPTOOL} ${suite}.test ${IPPTOOL_DATA}/document-a4.pdf application/pdf)
    set_tests_properties(ipptool-${suite} PROPERTIES TIMEOUT 120)
  endforeach()
else()
  message(STATUS "ipptool not found: the server interoperability tests are skipped")
endif()

if(IPPEVEPRINTER AND IPPTOOL_DATA)
  tinyipp_executable(interop_client interop/interop_client.cpp)
  add_test(NAME ippeveprinter
    COMMAND ${_interop}/run_ippeveprinter.sh $<TARGET_FILE:interop_client>
            ${IPPEVEPRINTER} ${IPPTOOL_DATA}/document-a4.pdf)
  set_tests_properties(ippeveprinter PROPERTIES TIMEOUT 120)
else()
  message(STATUS "ippeveprinter not found: the client interoperability test is skipped")
endif()

find_program(GHOSTSCRIPT gs)
if(IPPTOOL)
  find_path(CUPS_INCLUDE cups/raster.h HINTS ${_prefix}/../include)
  find_library(CUPS_LIBRARY cups HINTS ${_prefix}/../lib)
  find_library(CUPS_IMAGE_LIBRARY cupsimage HINTS ${_prefix}/../lib)
endif()
if(GHOSTSCRIPT AND IPPTOOL_DATA AND CUPS_INCLUDE AND CUPS_LIBRARY AND CUPS_IMAGE_LIBRARY)
  tinyipp_executable(interop_raster interop/interop_raster.cpp)
  add_executable(cups_raster interop/cups_raster.c)
  target_include_directories(cups_raster PRIVATE ${CUPS_INCLUDE})
  target_link_libraries(cups_raster PRIVATE ${CUPS_IMAGE_LIBRARY} ${CUPS_LIBRARY})
  add_test(NAME cups-raster
    COMMAND ${_interop}/run_raster.sh $<TARGET_FILE:interop_raster>
            $<TARGET_FILE:cups_raster> ${GHOSTSCRIPT} ${IPPTOOL_DATA}/document-a4.pdf)
  set_tests_properties(cups-raster PROPERTIES TIMEOUT 120)

  find_program(PDFIMAGES pdfimages)
  find_program(PDFINFO pdfinfo)
  if(TINYIPP_PDF AND PDFIMAGES AND PDFINFO)
    tinyipp_executable(interop_pdf interop/interop_pdf.cpp)
    target_include_directories(interop_pdf PRIVATE ${TINYIPP_PDF_INCLUDE})
    add_test(NAME raster-to-pdf
      COMMAND ${_interop}/run_pdf.sh $<TARGET_FILE:interop_pdf>
              $<TARGET_FILE:cups_raster> ${GHOSTSCRIPT} ${PDFIMAGES}
              ${PDFINFO} ${IPPTOOL_DATA}/document-a4.pdf)
    set_tests_properties(raster-to-pdf PROPERTIES TIMEOUT 120)
  endif()
else()
  message(STATUS "Ghostscript or libcups not found: the raster interoperability test is skipped")
endif()
