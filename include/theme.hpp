#pragma once

#include <cstdint>
#include <cstddef>

// Define RGB565 palettes for the 240x135 TFT.
// The sets include CRT phosphor colors and high-contrast display colors.
//
// Approximate RGB888 source colors follow.
// RGB565 uses bit order rrrrrggggggbbbbb.
//   P1 green   ~ #4AFF00
//   P3 amber   ~ #FFB000 / #FFB700
//   Cyan       ~ #00E5FF on dark blue
//   VGA        ~ default 16-color text palette
//   Matrix     ~ #00FF41 / #008F11 on black
//   Hot        ~ #FF2BD6 / #DE55AD on black
//   Blood      ~ #FF1A1A / #EF2021 on #0A0000
struct Theme {
  const char* name;
  uint16_t bg;
  uint16_t fg;
  uint16_t dim;
  uint16_t selectBg;
  uint16_t selectFg;
  uint16_t accent = fg;
};

namespace themes {

// 0 Phosphor — P1 green on black (default)
// 1 Amber    — P3 amber CRT
// 2 Cyan     — cyan on dark blue
// 3 VGA      — classic 16-color text palette
// 4 Matrix   — bright green on black
// 5 Hot      — magenta on black
// 6 Blood    — crimson on near-black
// 7 Monokai  — light text, green accents, cyan selection
constexpr size_t kCount = 8;

inline const Theme& get(size_t index) {
  static const Theme kAll[kCount] = {
      // Phosphor: bg #000000, fg #4AFF00, dim #1A8800
      {"Phosphor", 0x0000, 0x4FE0, 0x1440, 0x4FE0, 0x0000},
      // Amber: bg #000000, fg #FFB700, dim #A37000
      {"Amber", 0x0000, 0xFDA0, 0xA380, 0xFDA0, 0x0000},
      // Cyan: bg #001018, fg #00E5FF, dim #0088AA
      {"Cyan", 0x0083, 0x073F, 0x0455, 0x073F, 0x0083},
      // VGA: blue background, white text, yellow accents, cyan selection
      {"VGA", 0x0015, 0xFFFF, 0xAD55, 0x57FF, 0x0000, 0xFFEA},
      // Matrix: bg #000000, fg #00FF41, dim #008F11
      // #00FF41 → 0x07E8, #008F11 → 0x0462
      {"Matrix", 0x0000, 0x07E8, 0x0462, 0x07E8, 0x0000},
      // Hot: magenta text with readable secondary text
      {"Hot", 0x0000, 0xF95A, 0xDAB5, 0xF95A, 0x0000},
      // Blood: red text on near-black
      {"Blood", 0x0800, 0xF8C3, 0xE904, 0xF8C3, 0x0800},
      // Monokai: bg #272822, fg #F8F8F2, accent #A6E22E, selection #66D9EF
      {"Monokai", 0x2144, 0xFFDE, 0x738B, 0x66DD, 0x2144, 0xA705},
  };
  if (index >= kCount) index = 0;
  return kAll[index];
}

inline const char* name(size_t index) { return get(index).name; }

}  // namespace themes
