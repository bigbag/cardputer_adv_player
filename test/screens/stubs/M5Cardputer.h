#pragma once

#include <M5GFX.h>
#include <cstdint>

inline constexpr uint32_t nativeNow = 3723000;

struct ScreenshotDisplay : M5Canvas {
  // The LCD backlight does not change framebuffer pixels.
  void setBrightness(uint8_t) {}
};

struct ScreenshotCardputer {
  ScreenshotDisplay Display;
};
inline ScreenshotCardputer M5Cardputer;

struct ScreenshotPower {
  int getBatteryVoltage() const { return 3900; }
};
struct ScreenshotM5 {
  ScreenshotPower Power;
};
inline ScreenshotM5 M5;

struct ScreenshotEsp {
  const char* getChipModel() const { return "ESP32-S3"; }
  unsigned getCpuFreqMHz() const { return 240; }
  unsigned getChipCores() const { return 2; }
  unsigned getFlashChipSize() const { return 8 * 1024 * 1024; }
  unsigned getFreeHeap() const { return 100 * 1024; }
};
inline ScreenshotEsp ESP;
