#pragma once

#include <SdFat.h>
#include <cstddef>
#include <cstdint>

namespace storage {

enum class Mode { Read, Write };
enum class Next { Entry, End, Skipped, Error };
using EntryName = char[255 * 4 + 1];
enum class Status { Present, Missing, Unsupported, Unavailable };

bool begin(uint32_t hz);
// Stop the audio task and close all files before unmounting.
void end();
bool exists(const char* path);
bool mkdir(const char* path);
bool remove(const char* path);
bool rename(const char* from, const char* to);
Status status(const char* path);

class File {
 public:
  File() = default;
  ~File();
  File(const File&) = delete;
  File& operator=(const File&) = delete;

  bool open(const char* path, Mode mode = Mode::Read);
  bool openAudio(const char* path);
  explicit operator bool() const;
  bool isDirectory() const;
  int available();
  int read();
  size_t read(uint8_t* destination, size_t bytes);
  size_t write(const uint8_t* source, size_t bytes);
  bool seek(uint32_t position);
  uint64_t position() const;
  uint64_t size() const;
  uint32_t firstCluster() const;
  bool sync();
  bool close();
  Next next(EntryName& name, bool& directory);

 private:
  FsFile file_;
};

}  // namespace storage
