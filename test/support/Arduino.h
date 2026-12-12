#pragma once

#include <cstdint>

#ifdef NATIVE_UI
inline uint32_t nativeNow = 0;
inline uint32_t millis() { return nativeNow; }
inline void delay(uint32_t ms) { nativeNow += ms; }
#endif

struct NativeSerial {
  void begin(unsigned long) {}
  void println(const char* = "") {}
  void printf(const char*, ...) {}
  void flush() {}
};
inline NativeSerial Serial;
