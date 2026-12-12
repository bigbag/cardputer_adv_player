#include "sd_browser.hpp"
#include "path_utils.hpp"
#include "config.hpp"

#include "storage.hpp"
#include <Arduino.h>
#include <cstring>
#include <algorithm>

static int cmpInsensitive(const char* a, const char* b) {
  while (*a && *b) {
    int ca = (*a >= 'A' && *a <= 'Z') ? (*a + 32) : *a;
    int cb = (*b >= 'A' && *b <= 'Z') ? (*b + 32) : *b;
    if (ca != cb) return ca - cb;
    ++a;
    ++b;
  }
  return static_cast<unsigned char>(*a) - static_cast<unsigned char>(*b);
}

static bool isAudioName(const char* name) {
  return path::kindFromName(name) != EntryKind::Dir;
}

static bool isAbsolutePath(const char* path) {
  return path && path[0] == '/';
}

bool SdBrowser::begin() {
  // Start at cfg::kSdSpiHz. Try the next speed only if the mount fails.
  static const uint32_t kSpeeds[] = {
      cfg::kSdSpiHz,  // 4 MHz by default
      10000000u,
      15000000u,
  };

  sdOk_ = false;
  history_.clear();
  for (uint32_t hz : kSpeeds) {
    storage::end();
    delay(20);
    if (storage::begin(hz)) {
      sdOk_ = true;
      Serial.printf("[sd] mount ok @ %lu Hz\n", static_cast<unsigned long>(hz));
      break;
    }
    Serial.printf("[sd] mount fail @ %lu Hz\n", static_cast<unsigned long>(hz));
  }

  if (sdOk_) {
    std::strcpy(path_, "/");
    // App lists the folder after begin. Do not scan the same folder here.
  } else {
    Serial.println("[sd] No card or unsupported filesystem");
  }
  return sdOk_;
}

bool SdBrowser::remount() {
  storage::end();
  sdOk_ = false;
  return begin();
}

bool SdBrowser::sdOk() const { return sdOk_; }

FileStatus SdBrowser::fileStatus(const char* absPath) {
  if (!sdOk_) return FileStatus::Unavailable;
  switch (storage::status(absPath)) {
    case storage::Status::Present: return FileStatus::Present;
    case storage::Status::Missing: return FileStatus::Missing;
    case storage::Status::Unsupported: return FileStatus::Unsupported;
    case storage::Status::Unavailable:
      sdOk_ = false;
      return FileStatus::Unavailable;
  }
  return FileStatus::Unavailable;
}

bool SdBrowser::listCurrent() {
  count_ = 0;
  truncated_ = false;
  cursor_ = 0;
  scroll_ = 0;
  if (!sdOk_) return false;
  storage::File dir;
  if (!dir.open(path_) || !dir.isDirectory()) {
    if (std::strcmp(path_, "/") == 0) sdOk_ = false;
    return false;
  }

  bool readFailed = false;
  storage::EntryName name;
  while (true) {
    bool isDir = false;
    const storage::Next result = dir.next(name, isDir);
    if (result == storage::Next::End) break;
    if (result == storage::Next::Error) {
      truncated_ = true;
      readFailed = true;
      break;
    }
    if (result == storage::Next::Skipped) {
      truncated_ = true;
      continue;
    }
    if (name[0] == '\0' || name[0] == '.') continue;
    if (!isDir && !isAudioName(name)) continue;
    if (count_ >= cfg::kMaxDirEntries) {
      truncated_ = true;
      break;
    }
    std::strcpy(entries_[count_].name, name);
    entries_[count_].kind = isDir ? EntryKind::Dir : path::kindFromName(name);
    ++count_;
  }

  dir.close();
  sortEntries();
  Serial.printf("[sd] list %s → %u entries%s\n", path_,
                static_cast<unsigned>(count_), truncated_ ? " (trunc)" : "");
  if (readFailed && std::strcmp(path_, "/") == 0) sdOk_ = false;
  return !readFailed;
}

bool SdBrowser::enter(const char* name) {
  if (!name) return false;

  char childPath[cfg::kMaxPathLen];
  if (!path::join(childPath, sizeof(childPath), path_, name)) return false;

  char parentPath[cfg::kMaxPathLen];
  std::strncpy(parentPath, path_, sizeof(parentPath) - 1);
  parentPath[sizeof(parentPath) - 1] = '\0';
  const size_t parentCursor = cursor_;
  const size_t parentScroll = scroll_;

  if (!openPathInternal(childPath, false)) return false;
  history_.push(parentPath, parentCursor, parentScroll);
  return true;
}

bool SdBrowser::up() {
  BrowserHistoryFrame frame{};
  if (history_.peek(&frame)) {
    if (!openPathInternal(frame.path, false)) return false;
    restoreListPosition(frame.cursor, frame.scroll);
    history_.discardTop();
    return true;
  }

  if (std::strcmp(path_, "/") == 0) return false;
  char parentPath[cfg::kMaxPathLen];
  path::parent(parentPath, sizeof(parentPath), path_);
  return openPathInternal(parentPath, false);
}

bool SdBrowser::openPathInternal(const char* absPath, bool clearHistory) {
  if (!isAbsolutePath(absPath) || std::strlen(absPath) >= sizeof(path_)) return false;

  char oldPath[cfg::kMaxPathLen];
  std::strncpy(oldPath, path_, sizeof(oldPath) - 1);
  oldPath[sizeof(oldPath) - 1] = '\0';
  const size_t oldCursor = cursor_;
  const size_t oldScroll = scroll_;

  std::strncpy(path_, absPath, sizeof(path_) - 1);
  path_[sizeof(path_) - 1] = '\0';
  if (!listCurrent()) {
    std::strncpy(path_, oldPath, sizeof(path_) - 1);
    path_[sizeof(path_) - 1] = '\0';
    if (listCurrent()) restoreListPosition(oldCursor, oldScroll);
    return false;
  }
  if (clearHistory) history_.clear();
  return true;
}

bool SdBrowser::openPath(const char* absPath) {
  return openPathInternal(absPath, true);
}

const char* SdBrowser::path() const { return path_; }
const DirEntry* SdBrowser::entries() const { return entries_; }
size_t SdBrowser::count() const { return count_; }
bool SdBrowser::truncated() const { return truncated_; }
size_t SdBrowser::cursor() const { return cursor_; }

void SdBrowser::setCursor(size_t i) {
  cursor_ = (count_ > 0 && i < count_) ? i : 0;
  ensureScroll();
}

void SdBrowser::moveCursor(int delta) {
  if (count_ == 0) return;
  int pos = static_cast<int>(cursor_) + delta;
  if (pos < 0) pos = 0;
  if (pos >= static_cast<int>(count_)) pos = static_cast<int>(count_) - 1;
  cursor_ = static_cast<size_t>(pos);
  ensureScroll();
}

size_t SdBrowser::scroll() const { return scroll_; }

bool SdBrowser::nextAudioAfter(const char* fileName, char* outPath, size_t outCap) {
  if (!fileName || !outPath || outCap == 0 || count_ == 0) return false;

  size_t startIdx = count_;
  for (size_t i = 0; i < count_; ++i) {
    if (cmpInsensitive(entries_[i].name, fileName) == 0) {
      startIdx = i;
      break;
    }
  }

  for (size_t i = startIdx + 1; i < count_; ++i) {
    if (entries_[i].kind != EntryKind::Dir) {
      return path::join(outPath, outCap, path_, entries_[i].name);
    }
  }
  return false;
}

bool SdBrowser::revealPath(const char* absPath) {
  if (!absPath || absPath[0] != '/' || !sdOk_) return false;
  if (!storage::exists(absPath)) return false;

  char dir[cfg::kMaxPathLen];
  char name[cfg::kMaxNameLen];
  path::parent(dir, sizeof(dir), absPath);
  path::fileName(name, sizeof(name), absPath);
  if (name[0] == '\0') return false;

  if (!openPathInternal(dir, false)) return false;
  for (size_t i = 0; i < count_; ++i) {
    if (cmpInsensitive(entries_[i].name, name) == 0) {
      setCursor(i);
      return true;
    }
  }
  return false;  // No listed entry matches the file.
}

bool SdBrowser::revealPlayedFile(const char* absPath) {
  char savedPath[cfg::kMaxPathLen];
  std::strncpy(savedPath, path_, sizeof(savedPath) - 1);
  savedPath[sizeof(savedPath) - 1] = '\0';
  const size_t savedCursor = cursor_;
  const size_t savedScroll = scroll_;

  if (absPath && absPath[0] == '/' && count_ > 0 && cursor_ < count_) {
    char dir[cfg::kMaxPathLen];
    char name[cfg::kMaxNameLen];
    path::parent(dir, sizeof(dir), absPath);
    path::fileName(name, sizeof(name), absPath);
    if (name[0] != '\0' && cmpInsensitive(path_, dir) == 0 &&
        cmpInsensitive(entries_[cursor_].name, name) == 0) {
      return true;
    }
  }

  if (!revealPath(absPath)) {
    if (std::strcmp(path_, savedPath) != 0 || cursor_ != savedCursor ||
        scroll_ != savedScroll) {
      if (openPathInternal(savedPath, false)) {
        restoreListPosition(savedCursor, savedScroll);
      }
    }
    return false;
  }
  history_.pushIfViewChanged(savedPath, savedCursor, savedScroll, path_, cursor_);
  return true;
}

bool SdBrowser::prevAudioBefore(const char* fileName, char* outPath, size_t outCap) {
  if (!fileName || !outPath || outCap == 0 || count_ == 0) return false;

  size_t startIdx = count_;
  for (size_t i = 0; i < count_; ++i) {
    if (cmpInsensitive(entries_[i].name, fileName) == 0) {
      startIdx = i;
      break;
    }
  }
  if (startIdx == 0 || startIdx >= count_) return false;

  for (size_t i = startIdx; i-- > 0;) {
    if (entries_[i].kind != EntryKind::Dir) {
      return path::join(outPath, outCap, path_, entries_[i].name);
    }
  }
  return false;
}

void SdBrowser::restoreListPosition(size_t cursor, size_t scroll) {
  BrowserHistory::clampPosition(count_, cfg::kMaxVisibleRows, &cursor, &scroll);
  cursor_ = cursor;
  scroll_ = scroll;
}

BrowserLocation SdBrowser::location() const {
  BrowserLocation out{};
  std::strncpy(out.path, path_, sizeof(out.path) - 1);
  if (count_ > 0 && cursor_ < count_) {
    std::strncpy(out.item, entries_[cursor_].name, sizeof(out.item) - 1);
  }
  return out;
}

bool SdBrowser::restoreLocationInternal(const BrowserLocation& location,
                                        bool clearHistory) {
  auto restoreRoot = [&]() {
    openPathInternal("/", clearHistory);
    return false;
  };

  // An empty path is the legacy default with no saved location. It restores root.
  if (location.path[0] == '\0') {
    return openPathInternal("/", clearHistory);
  }
  if (!isAbsolutePath(location.path) ||
      !openPathInternal(location.path, clearHistory)) {
    return restoreRoot();
  }

  // An empty selection is valid only for an empty folder. In a nonempty
  // folder, the saved item is missing and the browser resets to root.
  if (location.item[0] == '\0') {
    return count_ == 0 ? true : restoreRoot();
  }
  for (size_t i = 0; i < count_; ++i) {
    if (cmpInsensitive(entries_[i].name, location.item) == 0) {
      setCursor(i);
      return true;
    }
  }
  return restoreRoot();
}

bool SdBrowser::restoreLocation(const BrowserLocation& location) {
  return restoreLocationInternal(location, true);
}

bool SdBrowser::restoreLocationPreservingHistory(const BrowserLocation& location, size_t scroll) {
  const bool restored = restoreLocationInternal(location, false);
  if (restored) restoreListPosition(cursor_, scroll);
  // A failed temporary restore falls back to root and makes the saved
  // history frames stale.
  if (!restored) history_.clear();
  return restored;
}

BrowseSnapshot SdBrowser::snapshot() const {
  BrowseSnapshot s{};
  std::strncpy(s.path, path_, cfg::kMaxPathLen - 1);
  s.path[cfg::kMaxPathLen - 1] = '\0';
  s.entries = entries_;
  s.count = count_;
  s.cursor = cursor_;
  s.scroll = scroll_;
  s.truncated = truncated_;
  s.sdOk = sdOk_;
  return s;
}

void SdBrowser::sortEntries() {
  // Sort directories first, then names case-insensitively. The list has at
  // most 256 entries, so std::sort is fast enough.
  std::sort(entries_, entries_ + count_, [](const DirEntry& a, const DirEntry& b) {
    if (a.kind == EntryKind::Dir && b.kind != EntryKind::Dir) return true;
    if (a.kind != EntryKind::Dir && b.kind == EntryKind::Dir) return false;
    return cmpInsensitive(a.name, b.name) < 0;
  });
}

void SdBrowser::ensureScroll() {
  if (cursor_ < scroll_) {
    scroll_ = cursor_;
  } else if (cursor_ >= scroll_ + cfg::kMaxVisibleRows) {
    scroll_ = cursor_ - cfg::kMaxVisibleRows + 1;
  }
}
