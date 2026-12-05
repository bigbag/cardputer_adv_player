#pragma once
#include <M5Cardputer.h>
inline int64_t esp_timer_get_time() { return static_cast<int64_t>(nativeNow) * 1000; }
