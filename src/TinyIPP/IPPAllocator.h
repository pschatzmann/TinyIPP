/**
 * @file IPPAllocator.h
 * @brief Allocator which uses the PSRAM if it is available
 */
#pragma once

#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include <memory>
#include <new>
#include <vector>

#include "IPPLogger.h"

#if defined(ESP32)
#include <esp_heap_caps.h>
#endif

/// Vector which gets its memory from the (rebound) allocator
template <class T, class Allocator>
using IPPVector =
    std::vector<T, typename std::allocator_traits<
                       Allocator>::template rebind_alloc<T>>;

/// Allocates in the PSRAM of the platform: nullptr if there is none or if it is
/// full. The memory must be compatible with free().
inline void* ippPsramMalloc(size_t bytes) {
#if defined(ESP32)
  return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#elif defined(ARDUINO_ARCH_RP2040) && defined(RP2350_PSRAM_CS)
  return pmalloc(bytes);
#else
  (void)bytes;
  return nullptr;
#endif
}

/**
 * @brief The default allocator. It uses the PSRAM on the ESP32 and on RP2350
 * boards which define RP2350_PSRAM_CS. The last resort is the normal memory, if
 * there is no PSRAM or if it is full: so the same sketch works on all boards.
 *
 * Use the standard allocator if you do not want this:
 * @code
 * IPPServerT<std::allocator<uint8_t>> printer("My Printer");
 * @endcode
 *
 * The content of the String objects stays in the normal memory.
 */
template <class T = uint8_t>
class IPPAllocatorPSRAM {
 public:
  using value_type = T;

  IPPAllocatorPSRAM() = default;
  template <class U>
  IPPAllocatorPSRAM(const IPPAllocatorPSRAM<U>&) {}

  T* allocate(size_t count) {
    void* result = nullptr;
    if (count <= SIZE_MAX / sizeof(T)) {
      result = ippPsramMalloc(count * sizeof(T));
      // last resort: the normal memory
      if (result == nullptr) result = malloc(count * sizeof(T));
    }
    if (result == nullptr) {
      ippLogError("out of memory");
      // the same behavior as the standard allocator
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
      throw std::bad_alloc();
#else
      abort();
#endif
    }
    return static_cast<T*>(result);
  }

  /// free() supports both types of memory on all platforms
  void deallocate(T* data, size_t) { free(data); }
};

template <class T, class U>
bool operator==(const IPPAllocatorPSRAM<T>&, const IPPAllocatorPSRAM<U>&) {
  return true;
}
template <class T, class U>
bool operator!=(const IPPAllocatorPSRAM<T>&, const IPPAllocatorPSRAM<U>&) {
  return false;
}
