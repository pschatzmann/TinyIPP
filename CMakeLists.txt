# Desktop build with the Arduino-Emulator:
#
#  cmake -S . -B build
#  cmake --build build -j4
#  ctest --test-dir build --output-on-failure

cmake_minimum_required(VERSION 3.14)

project(TinyIPP
  VERSION 0.1.0
  DESCRIPTION "Header-only IPP print server and client for Arduino"
  LANGUAGES C CXX)

# The emulator calls project() as well, so keep our own copy
set(TINYIPP_VERSION ${PROJECT_VERSION})

include(GNUInstallDirs)
include(FetchContent)
include(CMakePackageConfigHelpers)

# ---- header-only target
add_library(TinyIPP INTERFACE)
add_library(TinyIPP::TinyIPP ALIAS TinyIPP)
target_include_directories(TinyIPP INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(TinyIPP INTERFACE cxx_std_11)

# ---- options
set(_tinyipp_top_level OFF)
if(CMAKE_PROJECT_NAME STREQUAL PROJECT_NAME)
  set(_tinyipp_top_level ON)
endif()
option(TINYIPP_BUILD_TESTS "Build the tests" ${_tinyipp_top_level})
option(TINYIPP_BUILD_EXAMPLES "Build the example sketches for the desktop" ${_tinyipp_top_level})
option(TINYIPP_SANITIZE "Build with AddressSanitizer and UBSan" OFF)
# TinyPDF is optional: we use the copy next to this directory if there is one
set(_tinypdf_dir ${CMAKE_CURRENT_SOURCE_DIR}/../TinyPDF)
set(_tinypdf_found OFF)
if(EXISTS ${_tinypdf_dir}/src/TinyPDF.h OR DEFINED FETCHCONTENT_SOURCE_DIR_TINYPDF)
  set(_tinypdf_found ON)
endif()
option(TINYIPP_PDF "Build the tests and examples which need TinyPDF" ${_tinypdf_found})
option(TINYIPP_TLS "Build the emulator with TLS, to print with ipps" OFF)

if(TINYIPP_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g -O1)
  add_link_options(-fsanitize=address,undefined)
endif()

# ---- Arduino-Emulator: the Arduino API on the desktop. Use a local copy with
# -DFETCHCONTENT_SOURCE_DIR_ARDUINO_EMULATOR=/path/to/Arduino-Emulator
if((TINYIPP_BUILD_TESTS OR TINYIPP_BUILD_EXAMPLES) AND NOT TARGET arduino_emulator)
  set(USE_HTTPS ${TINYIPP_TLS} CACHE BOOL "" FORCE)
  FetchContent_Declare(arduino_emulator
    GIT_REPOSITORY https://github.com/pschatzmann/Arduino-Emulator.git
    GIT_TAG 5a1d8f91e534a3784f7c08bfe69b9466eeeade46)
  FetchContent_GetProperties(arduino_emulator)
  if(NOT arduino_emulator_POPULATED)
    FetchContent_Populate(arduino_emulator)
    # EXCLUDE_FROM_ALL: do not install the emulator
    add_subdirectory(${arduino_emulator_SOURCE_DIR} ${arduino_emulator_BINARY_DIR} EXCLUDE_FROM_ALL)
  endif()
endif()

# ---- TinyPDF: we need only the headers. Use a local copy with
# -DFETCHCONTENT_SOURCE_DIR_TINYPDF=/path/to/TinyPDF
if(TINYIPP_PDF AND (TINYIPP_BUILD_TESTS OR TINYIPP_BUILD_EXAMPLES))
  if(EXISTS ${_tinypdf_dir}/src/TinyPDF.h AND NOT DEFINED FETCHCONTENT_SOURCE_DIR_TINYPDF)
    set(TINYIPP_PDF_INCLUDE ${_tinypdf_dir}/src)
  else()
    FetchContent_Declare(tinypdf
      GIT_REPOSITORY https://github.com/pschatzmann/TinyPDF.git
      GIT_TAG main)
    FetchContent_GetProperties(tinypdf)
    if(NOT tinypdf_POPULATED)
      FetchContent_Populate(tinypdf)
    endif()
    set(TINYIPP_PDF_INCLUDE ${tinypdf_SOURCE_DIR}/src)
  endif()
elseif(NOT TINYIPP_PDF)
  message(STATUS "TINYIPP_PDF is off: the PDF tests and examples are skipped")
endif()

if(TINYIPP_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()
if(TINYIPP_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

# ---- installation
install(TARGETS TinyIPP EXPORT TinyIPPTargets)
install(DIRECTORY src/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        FILES_MATCHING PATTERN "*.h")
install(EXPORT TinyIPPTargets
        NAMESPACE TinyIPP::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/TinyIPP)
configure_package_config_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/TinyIPPConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/TinyIPPConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/TinyIPP)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/TinyIPPConfigVersion.cmake
  VERSION ${TINYIPP_VERSION}
  COMPATIBILITY SameMajorVersion)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/TinyIPPConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/TinyIPPConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/TinyIPP)
