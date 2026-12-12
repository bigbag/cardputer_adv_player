#include "storage.hpp"
#include "config.hpp"
#include "path_utils.hpp"
#include <cstring>

#ifdef UNIT_TEST
#include <mutex>
#else
#include <SPI.h>
#include <common/FsUtf.h>
#include <common/upcase.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#endif

namespace {
SdFs card;
#ifdef UNIT_TEST
std::mutex mutex;
using Lock = std::lock_guard<std::mutex>;
#else
StaticSemaphore_t mutexBuffer;
SemaphoreHandle_t mutex = xSemaphoreCreateMutexStatic(&mutexBuffer);
class Lock {
 public:
  explicit Lock(SemaphoreHandle_t handle) : handle_(handle) { xSemaphoreTake(handle_, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(handle_); }
 private:
  SemaphoreHandle_t handle_;
};
#endif

bool readable() {
  Lock lock(mutex);
  uint8_t sector[512];
  return card.card() && card.card()->readSector(0, sector);
}

// SdFat removes leading spaces and trailing spaces and dots from each component.
bool exactPath(const char* path) {
  if (!path || !*path) return false;
  for (const char* p = path; *p; ++p) {
    if (*p == ' ' && (p == path || p[-1] == '/')) return false;
    if ((*p == ' ' || *p == '.') && (!p[1] || p[1] == '/')) return false;
  }
  return true;
}

bool sameName(const char* a, const char* b) {
  const char* endA = a + std::strlen(a);
  const char* endB = b + std::strlen(b);
  while (a < endA && b < endB) {
    uint32_t x, y;
    a = FsUtf::mbToCp(a, endA, &x);
    b = FsUtf::mbToCp(b, endB, &y);
    if (!a || !b) return true;  // Invalid text cannot prove that a file is missing.
    if (x == y) continue;
    if (x > UINT16_MAX || y > UINT16_MAX || toUpcase(x) != toUpcase(y)) return false;
  }
  return a == endA && b == endB;
}
}  // namespace

namespace storage {

bool begin(uint32_t hz) {
  Lock lock(mutex);
#ifdef UNIT_TEST
  return card.begin(hz);
#else
  pinMode(cfg::kSdCs, OUTPUT);
  digitalWrite(cfg::kSdCs, HIGH);
  SPI.begin(cfg::kSdSck, cfg::kSdMiso, cfg::kSdMosi, cfg::kSdCs);
  return card.begin(SdSpiConfig(cfg::kSdCs, SHARED_SPI, hz, &SPI));
#endif
}

void end() { Lock lock(mutex); card.end(); }
bool exists(const char* path) { Lock lock(mutex); return exactPath(path) && card.exists(path); }
bool mkdir(const char* path) { Lock lock(mutex); return card.mkdir(path); }
bool remove(const char* path) { Lock lock(mutex); return card.remove(path); }
bool rename(const char* from, const char* to) { Lock lock(mutex); return card.rename(from, to); }

Status status(const char* path) {
  if (!exactPath(path) || path[0] != '/' || std::strlen(path) >= cfg::kMaxPathLen) {
    return Status::Unsupported;
  }
  if (!readable()) return Status::Unavailable;
  if (exists(path)) return Status::Present;

  char parent[cfg::kMaxPathLen];
  char missing[cfg::kMaxNameLen];
  path::fileName(missing, sizeof(missing), path);
  path::parent(parent, sizeof(parent), path);
  File directory;
  while (!directory.open(parent)) {
    if (std::strcmp(parent, "/") == 0) return Status::Unavailable;
    path::fileName(missing, sizeof(missing), parent);
    char* slash = std::strrchr(parent, '/');
    if (slash == parent) parent[1] = '\0';
    else *slash = '\0';
  }
  if (!directory.isDirectory()) return Status::Missing;
  EntryName name;
  bool isDirectory;
  for (;;) {
    switch (directory.next(name, isDirectory)) {
      case Next::End: return readable() ? Status::Missing : Status::Unavailable;
      case Next::Error: return Status::Unavailable;
      case Next::Skipped:
        if (sameName(name, missing)) return Status::Unsupported;
        break;
      case Next::Entry:
        // A listed entry that fails to open is not a confirmed deletion.
        if (sameName(name, missing)) return Status::Unavailable;
        break;
    }
  }
}

File::~File() { close(); }

bool File::open(const char* path, Mode mode) {
  Lock lock(mutex);
  if (file_.isOpen() && !file_.close()) return false;
  if (!exactPath(path)) return false;
  return file_.open(&card, path, mode == Mode::Read ? O_RDONLY : O_WRONLY | O_CREAT | O_TRUNC);
}

bool File::openAudio(const char* path) {
  if (!open(path)) return false;
  if (isDirectory() || size() > UINT32_MAX) {
    close();
    return false;
  }
  return true;
}

File::operator bool() const { Lock lock(mutex); return file_.isOpen(); }
bool File::isDirectory() const { Lock lock(mutex); return file_.isDir(); }
int File::available() { Lock lock(mutex); return file_.available(); }
int File::read() { Lock lock(mutex); return file_.read(); }
size_t File::read(uint8_t* destination, size_t bytes) {
  Lock lock(mutex);
  const int count = file_.read(destination, bytes);
  return count < 0 ? 0 : static_cast<size_t>(count);
}
size_t File::write(const uint8_t* source, size_t bytes) {
  Lock lock(mutex);
  return file_.write(source, bytes);
}
bool File::seek(uint32_t position) { Lock lock(mutex); return file_.seekSet(position); }
uint64_t File::position() const { Lock lock(mutex); return file_.curPosition(); }
uint64_t File::size() const { Lock lock(mutex); return file_.fileSize(); }
uint32_t File::firstCluster() const { Lock lock(mutex); return file_.firstCluster(); }
bool File::sync() { Lock lock(mutex); return file_.sync(); }
bool File::close() { Lock lock(mutex); return !file_.isOpen() || file_.close(); }

Next File::next(EntryName& name, bool& directory) {
  Lock lock(mutex);
  FsFile entry;
  const uint64_t start = file_.curPosition();
  if (!entry.openNext(&file_, O_RDONLY)) {
    if (file_.getError()) return Next::Error;
    const uint64_t end = file_.curPosition();
    if (card.fatType() == FAT_TYPE_EXFAT || start == end) return Next::End;

    // SdFat stops on a bad FAT long-name checksum without setting getError().
    DirFat_t last;
    if (!file_.seekSet(end - sizeof(last)) || file_.read(&last, sizeof(last)) != sizeof(last)) {
      return Next::Error;
    }
    const uint8_t first = last.name[0];
    if (first == FAT_NAME_FREE || first == FAT_NAME_DELETED || first == '.' ||
        !isFatFileOrSubdir(&last)) return Next::End;
    return Next::Error;
  }
  const size_t length = entry.getName(name, sizeof(name));
  directory = entry.isDir();
  const bool closed = entry.close();
  if (!length || !closed) return Next::Error;
  if (length >= cfg::kMaxNameLen || !exactPath(name)) return Next::Skipped;
  return Next::Entry;
}

}  // namespace storage
