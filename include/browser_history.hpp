#pragma once

#include "config.hpp"
#include <cstddef>
#include <cstring>

struct BrowserHistoryFrame {
  char path[cfg::kMaxPathLen]{};
  size_t cursor = 0;
  size_t scroll = 0;
};

class BrowserHistory {
 public:
  static constexpr size_t kCapacity = 16;

  bool push(const char* path, size_t cursor, size_t scroll) {
    if (!path || path[0] != '/') return false;
    if (size_ >= kCapacity) {
      for (size_t i = 1; i < size_; ++i) frames_[i - 1] = frames_[i];
      --size_;
    }
    BrowserHistoryFrame& frame = frames_[size_++];
    std::strncpy(frame.path, path, sizeof(frame.path) - 1);
    frame.path[sizeof(frame.path) - 1] = '\0';
    frame.cursor = cursor;
    frame.scroll = scroll;
    return true;
  }

  bool pushIfViewChanged(const char* savedPath, size_t savedCursor, size_t savedScroll,
                         const char* currentPath, size_t currentCursor) {
    if (!savedPath || !currentPath) return false;
    if (std::strcmp(savedPath, currentPath) == 0 && savedCursor == currentCursor) {
      return savedPath[0] == '/';
    }
    return push(savedPath, savedCursor, savedScroll);
  }

  bool peek(BrowserHistoryFrame* out) const {
    if (!out || size_ == 0) return false;
    *out = frames_[size_ - 1];
    return true;
  }

  void discardTop() {
    if (size_ > 0) --size_;
  }

  void clear() { size_ = 0; }
  size_t size() const { return size_; }

  static void clampPosition(size_t count, size_t visibleRows,
                            size_t* cursor, size_t* scroll) {
    if (!cursor || !scroll || count == 0 || visibleRows == 0) {
      if (cursor) *cursor = 0;
      if (scroll) *scroll = 0;
      return;
    }
    if (*cursor >= count) *cursor = count - 1;
    const size_t maxScroll = count > visibleRows ? count - visibleRows : 0;
    if (*scroll > maxScroll) *scroll = maxScroll;
    if (*cursor < *scroll) {
      *scroll = *cursor;
    } else if (*cursor >= *scroll + visibleRows) {
      *scroll = *cursor - visibleRows + 1;
    }
  }

 private:
  BrowserHistoryFrame frames_[kCapacity]{};
  size_t size_ = 0;
};
