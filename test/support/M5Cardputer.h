#pragma once

#include <cstdint>
#include <vector>
#ifdef NATIVE_UI
#include "native_display.hpp"
#include "FS.h"
inline uint32_t nativeNow = 0;
inline uint32_t millis() { return nativeNow; }
inline void delay(uint32_t ms) { nativeNow += ms; }
struct NativePower {
  bool off = false;
  int getBatteryVoltage() const { return 3900; }
  void powerOff() { off = true; }
};
struct NativeM5 {
  NativePower Power;
  int config() const { return 0; }
  int getBoard() const { return 0; }
};
inline NativeM5 M5;
struct NativeEsp {
  const char* getChipModel() const { return "ESP32-S3"; }
  unsigned getCpuFreqMHz() const { return 240; }
  unsigned getChipCores() const { return 2; }
  unsigned getFlashChipSize() const { return 8 * 1024 * 1024; }
  unsigned getFreeHeap() const { return 100 * 1024; }
};
inline NativeEsp ESP;
#endif

class Keyboard_Class {
 public:
  struct KeysState {
    bool tab = false;
    bool fn = false;
    bool shift = false;
    bool ctrl = false;
    bool opt = false;
    bool alt = false;
    bool del = false;
    bool enter = false;
    bool space = false;
    uint8_t modifiers = 0;
    std::vector<char> word;
    std::vector<uint8_t> hid_keys;
    std::vector<uint8_t> modifier_keys;
  };

  bool isChange() {
    const bool changed = count != lastCount_;
    lastCount_ = count;
    return changed;
  }
  uint8_t isPressed() const { return count; }
  KeysState& keysState() { return state; }

  KeysState state;
  uint8_t count = 0;

 private:
  uint8_t lastCount_ = 0;
};

struct NativeCardputer {
  Keyboard_Class Keyboard;
#ifdef NATIVE_UI
  NativeDisplay Display;
  void begin(int, bool) {}
  void update() {}
#endif
};

inline NativeCardputer M5Cardputer;
