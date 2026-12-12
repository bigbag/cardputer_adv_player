#pragma once

#include "Arduino.h"
#include "exfat_directory.hpp"
#include <algorithm>
#include <climits>
#include <codecvt>
#include <cstdint>
#include <cstring>
#include <locale>
#include <map>
#include <set>
#include <string>
#include <vector>

constexpr int O_RDONLY = 0;
constexpr int O_WRONLY = 1;
constexpr int O_CREAT = 2;
constexpr int O_TRUNC = 4;
constexpr uint8_t FAT_TYPE_EXFAT = 64;
constexpr uint8_t FAT_NAME_FREE = 0;
constexpr uint8_t FAT_NAME_DELETED = 0xe5;
struct DirFat_t {
  uint8_t name[11], attributes, rest[20];
};
inline bool isFatFileOrSubdir(const DirFat_t* entry) { return !(entry->attributes & 0x08); }

namespace FsUtf {
inline const char* mbToCp(const char* str, const char* end, uint32_t* cp) {
  std::mbstate_t state{};
  const char* next;
  char32_t value, *out;
  std::codecvt_utf8<char32_t> utf8;
  utf8.in(state, str, end, next, &value, &value + 1, out);
  if (out == &value) return nullptr;
  *cp = value;
  return next;
}
}

inline uint16_t toUpcase(uint16_t value) {
  static const std::locale locale("C.UTF-8");
  return std::toupper(static_cast<wchar_t>(value), locale);
}

struct NativeSdState {
  std::map<std::string, std::vector<uint8_t>> files;
  std::set<std::string> dirs{"/"};
  std::map<std::string, uint64_t> fileSizes;
  std::map<std::string, uint32_t> firstClusters;
  bool available = true;
  int shortWrites = 0;
  std::set<std::string> failRenameSrc, failRemove, failList, failOpenRead;
  std::set<std::string> failAfterCreate, badLfn;
  std::set<std::string> failAfterLink, badStream;
  uint8_t fatType = 32;
  bool failOpenWrite = false, failMkdir = false;
  bool failSync = false, failClose = false, failRead = false;

  void reset() { *this = NativeSdState{}; }
  bool isDir(const std::string& path) const {
    if (dirs.count(path)) return true;
    const std::string prefix = path == "/" ? "/" : path + "/";
    for (const auto& file : files) if (file.first.compare(0, prefix.size(), prefix) == 0) return true;
    for (const auto& dir : dirs) if (dir.compare(0, prefix.size(), prefix) == 0) return true;
    return false;
  }
};
inline NativeSdState sdMock;

class SdFs {
 public:
  bool begin(uint32_t) { return sdMock.available; }
  void end() {}
  uint8_t fatType() const { return sdMock.fatType; }
  SdFs* card() { return this; }
  bool readSector(uint32_t, uint8_t*) { return sdMock.available && !sdMock.failRead; }
  bool exists(const char* path) {
    return sdMock.available && !sdMock.failOpenRead.count(path) &&
           (sdMock.files.count(path) || sdMock.isDir(path));
  }
  bool mkdir(const char* path) {
    if (!sdMock.available || sdMock.failMkdir) return false;
    sdMock.dirs.insert(path);
    return true;
  }
  bool remove(const char* path) {
    return sdMock.available && !sdMock.failRemove.count(path) && sdMock.files.erase(path) > 0;
  }
  bool rename(const char* from, const char* to) {
    if (!sdMock.available || sdMock.failRenameSrc.count(from) || exists(to)) return false;
    auto found = sdMock.files.find(from);
    if (found == sdMock.files.end()) return false;
    if (sdMock.failAfterCreate.count(from)) {
      sdMock.files[to] = {};
      return false;
    }
    if (sdMock.failAfterLink.count(from)) {
      sdMock.files[to] = found->second;
      sdMock.firstClusters[from] = sdMock.firstClusters[to] = 7;
      return false;
    }
    sdMock.files[to] = std::move(found->second);
    sdMock.files.erase(found);
    return true;
  }
};

class FsFile {
 public:
  bool open(SdFs*, const char* path, int flags = O_RDONLY) {
    if (open_ || !path || !sdMock.available) return false;
    const bool writing = flags & O_WRONLY;
    if ((writing && sdMock.failOpenWrite) || (!writing && sdMock.failOpenRead.count(path))) return false;
    directory_ = sdMock.isDir(path);
    if (writing && directory_) return false;
    if (writing && (flags & O_CREAT)) sdMock.files[path];
    if (!directory_ && !sdMock.files.count(path)) return false;
    if (writing && (flags & O_TRUNC)) sdMock.files[path].clear();
    path_ = path;
    open_ = true;
    writable_ = writing;
    position_ = 0;
    error_ = 0;
    index_ = 0;
    entries_.clear();
    if (directory_) {
      const std::string prefix = path_ == "/" ? "/" : path_ + "/";
      std::set<std::string> children;
      auto add = [&](const std::string& child) {
        if (child.compare(0, prefix.size(), prefix) != 0 || child.size() <= prefix.size()) return;
        const size_t slash = child.find('/', prefix.size());
        children.insert(child.substr(0, slash));
      };
      for (const auto& dir : sdMock.dirs) add(dir);
      for (const auto& file : sdMock.files) add(file.first);
      entries_.assign(children.begin(), children.end());
    }
    return true;
  }
  bool openNext(FsFile* dir, int = O_RDONLY) {
    if (!sdMock.available || sdMock.failList.count(dir->path_)) { dir->error_ = 1; return false; }
    dir->position_ += sizeof(DirFat_t);
    if (dir->index_ == dir->entries_.size()) return false;
    const auto& path = dir->entries_[dir->index_++];
    if (sdMock.badLfn.count(path)) return false;
    if (sdMock.fatType == FAT_TYPE_EXFAT) {
      uint8_t stream[32] = {0xc0, 1, 0, 1};
      if (sdMock.badStream.count(path)) stream[0] = 0xc1;
      if (!validExFatStream(stream, sizeof(stream), 2)) {
        dir->error_ = 1;
        return false;
      }
    }
    // Directory enumeration can expose an entry whose content cannot be opened.
    const bool failed = sdMock.failOpenRead.erase(path) != 0;
    const bool ok = open(nullptr, path.c_str());
    if (failed) sdMock.failOpenRead.insert(path);
    return ok;
  }
  bool isOpen() const { return open_; }
  bool isDir() const { return open_ && directory_; }
  uint8_t getError() const { return error_; }
  size_t getName(char* name, size_t capacity) {
    if (!open_ || !sdMock.available || !capacity) return 0;
    const std::string basename = path_.substr(path_.find_last_of('/') + 1);
    const size_t count = std::min(capacity - 1, basename.size());
    std::memcpy(name, basename.data(), count);
    name[count] = '\0';
    return count;
  }
  uint32_t firstCluster() const {
    const auto it = sdMock.firstClusters.find(path_);
    return it == sdMock.firstClusters.end() ? 0 : it->second;
  }
  uint64_t fileSize() const {
    if (!open_ || directory_) return 0;
    const auto override = sdMock.fileSizes.find(path_);
    return override == sdMock.fileSizes.end() ? sdMock.files.at(path_).size() : override->second;
  }
  uint64_t curPosition() const { return position_; }
  int available() const { return static_cast<int>(std::min<uint64_t>(fileSize() - position_, INT_MAX)); }
  int read(DirFat_t* entry, size_t count) {
    if (!directory_ || count != sizeof(*entry)) return -1;
    const size_t slot = position_ / sizeof(*entry);
    *entry = {};
    if (slot < entries_.size()) entry->name[0] = 'A';
    position_ += count;
    return count;
  }
  int read(uint8_t* output, size_t count) {
    if (!open_ || directory_ || !sdMock.available || sdMock.failRead) { error_ = 1; return -1; }
    const auto& data = sdMock.files.at(path_);
    if (position_ >= data.size()) return 0;
    count = std::min(count, data.size() - static_cast<size_t>(position_));
    std::memcpy(output, data.data() + position_, count);
    position_ += count;
    return static_cast<int>(count);
  }
  int read() { uint8_t value; return read(&value, 1) == 1 ? value : -1; }
  size_t write(const uint8_t* source, size_t count) {
    if (!open_ || !writable_ || !sdMock.available || !count) return 0;
    if (sdMock.shortWrites > 0) { --sdMock.shortWrites; --count; }
    auto& data = sdMock.files.at(path_);
    data.resize(static_cast<size_t>(position_) + count);
    std::memcpy(data.data() + position_, source, count);
    position_ += count;
    return count;
  }
  bool seekSet(uint32_t position) {
    if (!open_ || !sdMock.available || (!directory_ && position > fileSize())) return false;
    position_ = position;
    return true;
  }
  bool sync() { return open_ && sdMock.available && !sdMock.failSync; }
  bool close() {
    const bool ok = sdMock.available && !sdMock.failClose;
    open_ = false;
    return ok;
  }

 private:
  std::string path_;
  std::vector<std::string> entries_;
  size_t index_ = 0;
  uint64_t position_ = 0;
  uint8_t error_ = 0;
  bool open_ = false, directory_ = false, writable_ = false;
};
