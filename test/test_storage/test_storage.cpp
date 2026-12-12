#include <unity.h>
#include <SdFat.h>
#include "storage.hpp"
#include <cstring>
#include <string>
#include <thread>

void setUp() { sdMock.reset(); }
void tearDown() {}

void test_audio_size_is_checked_before_narrowing() {
  sdMock.files["/track.mp3"] = {1, 2, 3};
  storage::File file;
  for (uint64_t size : {uint64_t{0xffffffff}, uint64_t{0x100000000}, uint64_t{0x100000001}}) {
    sdMock.fileSizes["/track.mp3"] = size;
    TEST_ASSERT_EQUAL(size <= UINT32_MAX, file.openAudio("/track.mp3"));
    if (size <= UINT32_MAX) TEST_ASSERT_EQUAL_UINT64(size, file.size());
    else TEST_ASSERT_FALSE(static_cast<bool>(file));
    file.close();
  }
  TEST_ASSERT_FALSE(file.openAudio("/"));
}

void test_audio_reads_seek_and_never_truncate() {
  sdMock.files["/track.wav"] = {1, 2, 3, 4};
  storage::File file;
  TEST_ASSERT_TRUE(file.openAudio("/track.wav"));
  uint8_t bytes[4]{};
  TEST_ASSERT_EQUAL_UINT(2, file.read(bytes, 2));
  TEST_ASSERT_EQUAL_UINT8(1, bytes[0]);
  TEST_ASSERT_EQUAL_UINT8(2, bytes[1]);
  TEST_ASSERT_TRUE(file.seek(3));
  TEST_ASSERT_EQUAL_UINT(1, file.read(bytes, 4));
  TEST_ASSERT_EQUAL_UINT8(4, bytes[0]);
  TEST_ASSERT_EQUAL_UINT64(4, file.position());
  TEST_ASSERT_EQUAL_UINT(0, file.write(bytes, 1));
  TEST_ASSERT_EQUAL_UINT(4, sdMock.files["/track.wav"].size());
  sdMock.failRead = true;
  TEST_ASSERT_EQUAL_UINT(0, file.read(bytes, 4));
}

void test_directory_names_are_complete_utf8_and_errors_are_not_eof() {
  const std::string boundary = "/" + std::string(249, 'a') + u8"Ё.mp3";
  const std::string oversized = "/" + std::string(250, 'a') + u8"Ё.mp3";
  sdMock.files[boundary] = {1};
  sdMock.files[oversized] = {2};
  storage::File dir;
  TEST_ASSERT_TRUE(dir.open("/"));
  char name[256];
  bool directory = true;
  int entries = 0, skipped = 0;
  for (;;) {
    const auto result = dir.next(name, sizeof(name), directory);
    if (result == storage::Next::End) break;
    if (result == storage::Next::TooLong) { ++skipped; continue; }
    TEST_ASSERT_EQUAL_INT(static_cast<int>(storage::Next::Entry), static_cast<int>(result));
    TEST_ASSERT_EQUAL_STRING(boundary.c_str() + 1, name);
    TEST_ASSERT_FALSE(directory);
    ++entries;
  }
  TEST_ASSERT_EQUAL_INT(1, entries);
  TEST_ASSERT_EQUAL_INT(1, skipped);
  sdMock.failList.insert("/");
  TEST_ASSERT_EQUAL_INT(static_cast<int>(storage::Next::Error),
                        static_cast<int>(dir.next(name, sizeof(name), directory)));
}

void test_status_preserves_bookmarks_on_io_failure() {
  sdMock.files[u8"/Книги/01.mp3"] = {1};
  auto check = [](storage::Status expected, const char* path) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(storage::status(path)));
  };
  check(storage::Status::Present, u8"/Книги/01.mp3");
  check(storage::Status::Missing, u8"/Книги/missing.mp3");
  check(storage::Status::Missing, "/missing/folder/01.mp3");
  sdMock.failOpenRead.insert(u8"/Книги/01.mp3");
  check(storage::Status::Unavailable, u8"/Книги/01.mp3");
  sdMock.failOpenRead.clear();
  sdMock.failOpenRead.insert(u8"/Книги");
  check(storage::Status::Unavailable, u8"/Книги/missing.mp3");
  sdMock.failOpenRead.clear();
  sdMock.failList.insert(u8"/Книги");
  check(storage::Status::Unavailable, u8"/Книги/missing.mp3");
  sdMock.failList.clear();
  sdMock.available = false;
  check(storage::Status::Unavailable, u8"/Книги/01.mp3");
}

void test_status_does_not_delete_a_case_variant_after_a_failed_lookup() {
  sdMock.files[u8"/Книги/Ёж.mp3"] = {1};
  sdMock.failOpenRead.insert(u8"/Книги/Ёж.mp3");
  TEST_ASSERT_EQUAL_INT(static_cast<int>(storage::Status::Unavailable),
                        static_cast<int>(storage::status(u8"/Книги/ёж.MP3")));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(storage::Status::Missing),
                        static_cast<int>(storage::status(u8"/Книги/Еж.mp3")));
  sdMock.failOpenRead.insert(u8"/Книги");
  TEST_ASSERT_EQUAL_INT(static_cast<int>(storage::Status::Unavailable),
                        static_cast<int>(storage::status(u8"/КНИГИ/Ёж.mp3")));
}

void test_fat_checksum_failure_is_not_a_complete_listing() {
  sdMock.files["/a.mp3"] = {1};
  sdMock.files["/broken name.mp3"] = {2};
  sdMock.files["/z.mp3"] = {3};
  sdMock.badLfn.insert("/broken name.mp3");
  storage::File dir;
  TEST_ASSERT_TRUE(dir.open("/"));
  char name[256];
  bool folder;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(storage::Next::Entry),
                        static_cast<int>(dir.next(name, sizeof(name), folder)));
  TEST_ASSERT_EQUAL_STRING("a.mp3", name);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(storage::Next::Error),
                        static_cast<int>(dir.next(name, sizeof(name), folder)));
  sdMock.failOpenRead.insert("/z.mp3");
  TEST_ASSERT_EQUAL_INT(static_cast<int>(storage::Status::Unavailable),
                        static_cast<int>(storage::status("/z.mp3")));
}

void test_playback_reads_survive_concurrent_settings_writes() {
  sdMock.files["/track.mp3"] = std::vector<uint8_t>(1024, 0x5a);
  storage::File audio;
  TEST_ASSERT_TRUE(audio.openAudio("/track.mp3"));
  bool saved = true;
  std::thread writer([&] {
    for (int i = 0; i < 100; ++i) {
      storage::File config;
      const uint8_t value = static_cast<uint8_t>(i);
      if (!config.open("/config", storage::Mode::Write) ||
          config.write(&value, 1) != 1 || !config.sync() || !config.close()) saved = false;
    }
  });
  bool readOk = true;
  for (int i = 0; i < 100; ++i) {
    uint8_t bytes[128]{};
    if (!audio.seek(0) || audio.read(bytes, sizeof(bytes)) != sizeof(bytes)) readOk = false;
    for (uint8_t value : bytes) if (value != 0x5a) readOk = false;
  }
  writer.join();
  TEST_ASSERT_TRUE(saved);
  TEST_ASSERT_TRUE(readOk);
  TEST_ASSERT_EQUAL_UINT8(99, sdMock.files["/config"][0]);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_audio_size_is_checked_before_narrowing);
  RUN_TEST(test_audio_reads_seek_and_never_truncate);
  RUN_TEST(test_directory_names_are_complete_utf8_and_errors_are_not_eof);
  RUN_TEST(test_status_preserves_bookmarks_on_io_failure);
  RUN_TEST(test_status_does_not_delete_a_case_variant_after_a_failed_lookup);
  RUN_TEST(test_fat_checksum_failure_is_not_a_complete_listing);
  RUN_TEST(test_playback_reads_survive_concurrent_settings_writes);
  return UNITY_END();
}
