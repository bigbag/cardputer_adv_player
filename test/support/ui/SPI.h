#pragma once
#include <M5Cardputer.h>
constexpr int OUTPUT = 1;
constexpr int HIGH = 1;
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
struct NativeSpi { void begin(int, int, int, int) {} };
inline NativeSpi SPI;
