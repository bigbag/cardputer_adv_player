#pragma once

#include <cstdint>

// Each exFAT file needs a stream record and one name record per 15 UTF-16 units.
inline bool validExFatStream(const uint8_t* record, int bytes, uint8_t secondaryCount) {
  return bytes == 32 && record[0] == 0xc0 && record[3] != 0 &&
         secondaryCount >= 1 + (record[3] + 14) / 15;
}
