#include <unity.h>
#include "settings.hpp"
#include <SdFat.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// Seed one file in the fake SD card.
static void seed(const char* path, const char* text) {
  sdMock.files[path] = std::vector<uint8_t>(text, text + std::strlen(text));
}

// Return the full content of one file, or "" when it is absent.
static std::string textOf(const char* path) {
  auto it = sdMock.files.find(path);
  if (it == sdMock.files.end()) return std::string();
  return std::string(it->second.begin(), it->second.end());
}

void test_round_trip_persists_the_pair() {
  Settings settings;
  settings.load();
  settings.setLastPath("/Music/book.mp3");
  settings.setLastPositionMs(42000);
  TEST_ASSERT_TRUE(settings.save());
  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigTmpPath));

  Settings restarted;
  restarted.load();
  TEST_ASSERT_EQUAL_STRING("/Music/book.mp3", restarted.lastPath());
  TEST_ASSERT_EQUAL_UINT32(42000, restarted.lastPositionMs());
  TEST_ASSERT_TRUE(textOf(Settings::kConfigPath).find("last_position_ms=42000") !=
                   std::string::npos);
}

void test_browser_item_spaces_round_trip() {
  Settings settings;
  settings.load();
  BrowserLocation location{};
  std::strcpy(location.path, "/Music");
  std::strcpy(location.item, " song.mp3 ");
  settings.setBrowserLocation(location);
  TEST_ASSERT_TRUE(settings.save());

  Settings restarted;
  restarted.load();
  TEST_ASSERT_EQUAL_STRING("/Music", restarted.browserLocation().path);
  TEST_ASSERT_EQUAL_STRING(" song.mp3 ", restarted.browserLocation().item);
}

void test_changed_path_resets_position_same_path_keeps_it() {
  Settings settings;
  settings.load();
  settings.setLastPath("/Music/a.mp3");
  settings.setLastPositionMs(100);
  TEST_ASSERT_EQUAL_UINT32(100, settings.lastPositionMs());

  settings.setLastPath("/Music/a.mp3");
  TEST_ASSERT_EQUAL_UINT32(100, settings.lastPositionMs());

  settings.setLastPath("/Music/b.mp3");
  TEST_ASSERT_EQUAL_UINT32(0, settings.lastPositionMs());
  TEST_ASSERT_EQUAL_UINT(1, settings.recentCount());
  TEST_ASSERT_EQUAL_STRING("/Music/b.mp3", settings.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_UINT32(0, settings.recentEntry(0)->positionMs);
}

void test_pair_loads_in_any_line_order() {
  seed(Settings::kConfigPath,
       "last_position_ms=2500\nlast_path=/m/f.mp3\n");
  Settings first;
  first.load();
  TEST_ASSERT_EQUAL_STRING("/m/f.mp3", first.lastPath());
  TEST_ASSERT_EQUAL_UINT32(2500, first.lastPositionMs());

  seed(Settings::kConfigPath,
       "last_path=/m/f.mp3\nlast_position_ms=2500\n");
  Settings second;
  second.load();
  TEST_ASSERT_EQUAL_STRING("/m/f.mp3", second.lastPath());
  TEST_ASSERT_EQUAL_UINT32(2500, second.lastPositionMs());
}

void test_old_config_without_position_loads_zero() {
  seed(Settings::kConfigPath, "volume=50\nlast_path=/old/song.mp3\n");
  Settings settings;
  settings.load();
  TEST_ASSERT_EQUAL_STRING("/old/song.mp3", settings.lastPath());
  TEST_ASSERT_EQUAL_UINT32(0, settings.lastPositionMs());
  TEST_ASSERT_EQUAL_INT(50, settings.volumePercent());
}

void test_invalid_position_values_are_rejected() {
  seed(Settings::kConfigPath,
       "last_position_ms=-5\nlast_position_ms=abc\nlast_position_ms=12x\n"
       "last_position_ms=4294967296\nlast_path=/x.mp3\n");
  Settings settings;
  settings.load();
  TEST_ASSERT_EQUAL_UINT32(0, settings.lastPositionMs());

  // A value at the uint32 limit is valid. An invalid value never clobbers it.
  seed(Settings::kConfigPath,
       "last_position_ms=4294967295\nlast_position_ms=1x\n");
  Settings boundary;
  boundary.load();
  TEST_ASSERT_EQUAL_UINT32(4294967295u, boundary.lastPositionMs());
}

void test_brightness_parse_clamps_without_wrapping() {
  seed(Settings::kConfigPath, "brightness=-1\n");
  Settings negative;
  negative.load();
  TEST_ASSERT_EQUAL_UINT8(10, negative.brightness());

  seed(Settings::kConfigPath, "brightness=300\n");
  Settings overflow;
  overflow.load();
  TEST_ASSERT_EQUAL_UINT8(255, overflow.brightness());
}

void test_timeout_parse_rejects_garbage() {
  seed(Settings::kConfigPath, "timeout_ms=abc\n");
  Settings letters;
  letters.load();
  TEST_ASSERT_EQUAL_UINT32(10000, letters.displayTimeoutMs());

  seed(Settings::kConfigPath, "timeout_ms=-1\ntimeout_ms=10x\n");
  Settings wrapped;
  wrapped.load();
  TEST_ASSERT_EQUAL_UINT32(10000, wrapped.displayTimeoutMs());

  seed(Settings::kConfigPath, "timeout_ms=0\n");
  Settings never;
  never.load();
  TEST_ASSERT_EQUAL_UINT32(0, never.displayTimeoutMs());
}

void test_timeout_parse_rejects_overflow() {
  seed(Settings::kConfigPath, "timeout_ms=4294967295\n");
  Settings limit;
  limit.load();
  TEST_ASSERT_EQUAL_UINT32(4294967295u, limit.displayTimeoutMs());

  seed(Settings::kConfigPath, "timeout_ms=30000\ntimeout_ms=4294967296\n");
  Settings overflow;
  overflow.load();
  TEST_ASSERT_EQUAL_UINT32(30000, overflow.displayTimeoutMs());

  seed(Settings::kConfigPath, "timeout_ms=30000\ntimeout_ms=10x\n");
  Settings trailed;
  trailed.load();
  TEST_ASSERT_EQUAL_UINT32(30000, trailed.displayTimeoutMs());

}

void test_short_write_keeps_the_previous_config() {
  Settings settings;
  settings.load();
  settings.setLastPath("/m/one.mp3");
  settings.setLastPositionMs(1000);
  TEST_ASSERT_TRUE(settings.save());

  settings.setLastPositionMs(2000);
  sdMock.shortWrites = 1;
  TEST_ASSERT_FALSE(settings.save());
  sdMock.shortWrites = 0;

  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigTmpPath));
  TEST_ASSERT_TRUE(textOf(Settings::kConfigPath).find("last_position_ms=1000") !=
                   std::string::npos);

  Settings restarted;
  restarted.load();
  TEST_ASSERT_EQUAL_UINT32(1000, restarted.lastPositionMs());
}

void test_sync_and_close_failures_keep_the_previous_config() {
  for (bool failSync : {true, false}) {
    sdMock.reset();
    Settings settings;
    settings.setLastPath("/m/one.mp3");
    settings.setLastPositionMs(1000);
    TEST_ASSERT_TRUE(settings.save());
    settings.setLastPositionMs(2000);
    sdMock.failSync = failSync;
    sdMock.failClose = !failSync;
    TEST_ASSERT_FALSE(settings.save());
    sdMock.failSync = false;
    sdMock.failClose = false;
    TEST_ASSERT_TRUE(textOf(Settings::kConfigPath).find("last_position_ms=1000") !=
                     std::string::npos);
    Settings restarted;
    restarted.load();
    TEST_ASSERT_EQUAL_UINT32(1000, restarted.lastPositionMs());
  }
}

void test_backup_rename_failure_keeps_the_current_config() {
  Settings settings;
  settings.load();
  settings.setLastPath("/m/one.mp3");
  settings.setLastPositionMs(1000);
  TEST_ASSERT_TRUE(settings.save());

  settings.setLastPositionMs(2000);
  sdMock.failRenameSrc.insert(Settings::kConfigPath);
  TEST_ASSERT_FALSE(settings.save());
  sdMock.failRenameSrc.clear();

  TEST_ASSERT_TRUE(textOf(Settings::kConfigPath).find("last_position_ms=1000") !=
                   std::string::npos);
  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigTmpPath));
  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigBackupPath));
}

void test_promotion_failure_restores_the_previous_config() {
  Settings settings;
  settings.load();
  settings.setLastPath("/m/one.mp3");
  settings.setLastPositionMs(1000);
  TEST_ASSERT_TRUE(settings.save());

  settings.setLastPositionMs(2000);
  sdMock.failRenameSrc.insert(Settings::kConfigTmpPath);
  TEST_ASSERT_FALSE(settings.save());
  sdMock.failRenameSrc.clear();

  TEST_ASSERT_TRUE(textOf(Settings::kConfigPath).find("last_position_ms=1000") !=
                   std::string::npos);
  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigTmpPath));
  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigBackupPath));

  Settings restarted;
  restarted.load();
  TEST_ASSERT_EQUAL_UINT32(1000, restarted.lastPositionMs());
}

void test_partial_promotion_preserves_the_last_bookmark() {
  for (bool blockCleanup : {false, true}) {
    sdMock.reset();
    Settings settings;
    settings.setLastPath("/m/one.mp3");
    settings.setLastPositionMs(1000);
    TEST_ASSERT_TRUE(settings.save());
    settings.setLastPositionMs(2000);
    sdMock.failAfterCreate.insert(Settings::kConfigTmpPath);
    if (blockCleanup) sdMock.failRemove.insert(Settings::kConfigPath);
    TEST_ASSERT_FALSE(settings.save());

    Settings restarted;
    restarted.load();
    TEST_ASSERT_EQUAL_STRING("/m/one.mp3", restarted.lastPath());
    TEST_ASSERT_EQUAL_UINT32(1000, restarted.lastPositionMs());
    if (blockCleanup) {
      TEST_ASSERT_FALSE(restarted.save());
      sdMock.failRemove.clear();
    }
    sdMock.failAfterCreate.clear();
    TEST_ASSERT_TRUE(restarted.save());
    restarted.load();
    TEST_ASSERT_EQUAL_UINT32(1000, restarted.lastPositionMs());
  }
}

void test_partial_restore_does_not_hide_the_backup() {
  seed(Settings::kConfigPath, "last_path=/book.mp3\nlast_position_ms=1234\n");
  Settings settings;
  settings.load();
  settings.setLastPositionMs(2000);
  sdMock.failRenameSrc.insert(Settings::kConfigTmpPath);
  sdMock.failAfterCreate.insert(Settings::kConfigBackupPath);
  TEST_ASSERT_FALSE(settings.save());
  Settings restarted;
  restarted.load();
  TEST_ASSERT_EQUAL_UINT32(1234, restarted.lastPositionMs());
}

void test_retry_does_not_unlink_shared_config_clusters() {
  for (const char* other : {Settings::kConfigTmpPath, Settings::kConfigBackupPath}) {
    sdMock.reset();
    seed(Settings::kConfigPath, "last_path=/book.mp3\nlast_position_ms=1234\n");
    sdMock.files[other] = sdMock.files[Settings::kConfigPath];
    sdMock.firstClusters[other] = sdMock.firstClusters[Settings::kConfigPath] = 7;
    Settings settings;
    settings.load();
    settings.setLastPositionMs(2000);
    TEST_ASSERT_FALSE(settings.save());
    TEST_ASSERT_TRUE(sdMock.files.count(other));
    settings.load();
    TEST_ASSERT_EQUAL_UINT32(1234, settings.lastPositionMs());
  }
}

void test_failed_lookup_cannot_discard_a_shared_temporary_file() {
  for (const char* failed : {Settings::kConfigPath, Settings::kConfigTmpPath}) {
    sdMock.reset();
    Settings settings;
    settings.setLastPath("/book.mp3");
    settings.setLastPositionMs(1234);
    TEST_ASSERT_TRUE(settings.save());
    settings.setLastPositionMs(2000);
    sdMock.failAfterLink.insert(Settings::kConfigTmpPath);
    TEST_ASSERT_FALSE(settings.save());
    const auto linked = textOf(Settings::kConfigTmpPath);
    TEST_ASSERT_FALSE(linked.empty());
    TEST_ASSERT_EQUAL_STRING(linked.c_str(), textOf(Settings::kConfigPath).c_str());
    const auto backup = textOf(Settings::kConfigBackupPath);
    TEST_ASSERT_TRUE(backup.find("last_position_ms=1234\n") != std::string::npos);

    sdMock.failAfterLink.clear();
    sdMock.failOpenRead.insert(failed);
    settings.setLastPositionMs(3000);
    TEST_ASSERT_FALSE(settings.save());
    TEST_ASSERT_EQUAL_STRING(linked.c_str(), textOf(Settings::kConfigTmpPath).c_str());
    TEST_ASSERT_EQUAL_STRING(linked.c_str(), textOf(Settings::kConfigPath).c_str());
    TEST_ASSERT_EQUAL_STRING(backup.c_str(), textOf(Settings::kConfigBackupPath).c_str());
  }
}

void test_restart_with_only_a_backup_recovers_and_heals() {
  Settings settings;
  settings.load();
  settings.setLastPath("/m/one.mp3");
  settings.setLastPositionMs(1000);
  TEST_ASSERT_TRUE(settings.save());

  // The promotion and the restore both fail. The backup holds the last
  // complete config.
  settings.setLastPositionMs(2000);
  sdMock.failRenameSrc.insert(Settings::kConfigTmpPath);
  sdMock.failRenameSrc.insert(Settings::kConfigBackupPath);
  TEST_ASSERT_FALSE(settings.save());
  sdMock.failRenameSrc.clear();

  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigPath));
  TEST_ASSERT_TRUE(sdMock.files.count(Settings::kConfigBackupPath));
  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigTmpPath));

  Settings restarted;
  restarted.load();
  TEST_ASSERT_EQUAL_STRING("/m/one.mp3", restarted.lastPath());
  TEST_ASSERT_EQUAL_UINT32(1000, restarted.lastPositionMs());

  // The next successful save rebuilds the canonical config.
  TEST_ASSERT_TRUE(restarted.save());
  Settings healed;
  healed.load();
  TEST_ASSERT_EQUAL_UINT32(1000, healed.lastPositionMs());
  TEST_ASSERT_TRUE(sdMock.files.count(Settings::kConfigPath));
}

void test_incomplete_tmp_file_is_never_loaded() {
  seed(Settings::kConfigTmpPath, "volume=1\nlast_path=/tmp/song.mp3\n");
  Settings settings;
  settings.load();
  TEST_ASSERT_EQUAL_INT(cfg::kDefaultVolumePercent, settings.volumePercent());
  TEST_ASSERT_EQUAL_STRING("", settings.lastPath());
  TEST_ASSERT_EQUAL_UINT32(0, settings.lastPositionMs());
}

void test_legacy_migration_writes_config_and_removes_legacy() {
  seed(Settings::kConfigLegacyPath,
       "volume=40\nlast_path=/legacy/song.mp3\nlast_position_ms=7000\n");
  Settings settings;
  settings.load();
  TEST_ASSERT_EQUAL_STRING("/legacy/song.mp3", settings.lastPath());
  TEST_ASSERT_EQUAL_UINT32(7000, settings.lastPositionMs());
  TEST_ASSERT_TRUE(sdMock.files.count(Settings::kConfigPath));
  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigLegacyPath));
}

void test_failed_migration_keeps_the_legacy_file() {
  seed(Settings::kConfigLegacyPath,
       "volume=40\nlast_path=/legacy/song.mp3\n");
  sdMock.shortWrites = 1;
  Settings settings;
  settings.load();
  sdMock.shortWrites = 0;

  TEST_ASSERT_EQUAL_INT(40, settings.volumePercent());
  TEST_ASSERT_TRUE(sdMock.files.count(Settings::kConfigLegacyPath));
  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigPath));
  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigTmpPath));
}

void test_failed_file_operations_report_failure() {
  Settings settings;
  settings.load();
  settings.setLastPath("/m/x.mp3");
  settings.setLastPositionMs(5);

  sdMock.failOpenWrite = true;
  TEST_ASSERT_FALSE(settings.save());
  sdMock.failOpenWrite = false;
  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigPath));

  sdMock.reset();
  sdMock.failMkdir = true;
  TEST_ASSERT_FALSE(settings.save());
  sdMock.failMkdir = false;
  TEST_ASSERT_FALSE(sdMock.files.count(Settings::kConfigPath));
}

void test_stale_backup_removal_failure_keeps_the_current_bookmark() {
  Settings settings;
  settings.load();
  settings.setLastPath("/m/one.mp3");
  settings.setLastPositionMs(1000);
  TEST_ASSERT_TRUE(settings.save());
  seed(Settings::kConfigBackupPath, "last_path=/old.mp3\nlast_position_ms=10\n");
  sdMock.failRemove.insert(Settings::kConfigBackupPath);
  settings.setLastPositionMs(2000);
  TEST_ASSERT_FALSE(settings.save());

  Settings restarted;
  restarted.load();
  TEST_ASSERT_EQUAL_STRING("/m/one.mp3", restarted.lastPath());
  TEST_ASSERT_EQUAL_UINT32(1000, restarted.lastPositionMs());
  sdMock.failRemove.clear();
  TEST_ASSERT_TRUE(settings.save());
  restarted.load();
  TEST_ASSERT_EQUAL_UINT32(2000, restarted.lastPositionMs());
}

void test_stale_temporary_file_can_be_truncated_when_remove_fails() {
  seed(Settings::kConfigTmpPath, "last_path=/old.mp3\nlast_position_ms=1000\n");
  sdMock.failRemove.insert(Settings::kConfigTmpPath);
  Settings settings;
  settings.load();
  settings.setLastPath("/new.mp3");
  settings.setLastPositionMs(2000);
  TEST_ASSERT_TRUE(settings.save());

  Settings restarted;
  restarted.load();
  TEST_ASSERT_EQUAL_STRING("/new.mp3", restarted.lastPath());
  TEST_ASSERT_EQUAL_UINT32(2000, restarted.lastPositionMs());
}

void test_changed_directory_keeps_previous_bookmark() {
  Settings settings;
  settings.load();
  settings.setLastPath("/a/01.mp3");
  settings.setLastPositionMs(100);
  settings.setLastPath("/b/01.mp3");
  settings.setLastPositionMs(200);

  TEST_ASSERT_EQUAL_UINT(2, settings.recentCount());
  TEST_ASSERT_EQUAL_STRING("/b/01.mp3", settings.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_UINT32(200, settings.recentEntry(0)->positionMs);
  TEST_ASSERT_EQUAL_STRING("/a/01.mp3", settings.recentEntry(1)->path);
  TEST_ASSERT_EQUAL_UINT32(100, settings.recentEntry(1)->positionMs);
}

void test_recent_round_trip_persists_five_directory_bookmarks() {
  Settings settings;
  settings.load();
  for (unsigned i = 1; i <= 5; ++i) {
    char path[16];
    std::snprintf(path, sizeof(path), "/%u/01.mp3", i);
    settings.setLastPath(path);
    settings.setLastPositionMs(i * 11);
  }
  settings.setLastPath("/3/02.mp3");
  settings.setLastPositionMs(330);
  TEST_ASSERT_TRUE(settings.save());

  Settings restarted;
  restarted.load();
  TEST_ASSERT_EQUAL_STRING("/3/02.mp3", restarted.lastPath());
  TEST_ASSERT_EQUAL_UINT32(330, restarted.lastPositionMs());
  TEST_ASSERT_EQUAL_UINT(5, restarted.recentCount());
  TEST_ASSERT_EQUAL_STRING("/3/02.mp3", restarted.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_UINT32(330, restarted.recentEntry(0)->positionMs);
  TEST_ASSERT_EQUAL_STRING("/5/01.mp3", restarted.recentEntry(1)->path);
  TEST_ASSERT_EQUAL_UINT32(55, restarted.recentEntry(1)->positionMs);
  TEST_ASSERT_EQUAL_STRING("/4/01.mp3", restarted.recentEntry(2)->path);
  TEST_ASSERT_EQUAL_STRING("/2/01.mp3", restarted.recentEntry(3)->path);
  TEST_ASSERT_EQUAL_STRING("/1/01.mp3", restarted.recentEntry(4)->path);
  TEST_ASSERT_EQUAL_UINT32(11, restarted.recentEntry(4)->positionMs);
}

void test_old_config_seeds_recent_from_last_path() {
  seed(Settings::kConfigPath, "last_path=/old/song.mp3\nlast_position_ms=9\n");
  Settings settings;
  settings.load();
  TEST_ASSERT_EQUAL_UINT(1, settings.recentCount());
  TEST_ASSERT_EQUAL_STRING("/old/song.mp3", settings.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_UINT32(9, settings.recentEntry(0)->positionMs);
}

void test_sixth_recent_directory_drops_oldest() {
  Settings settings;
  settings.load();
  settings.setLastPath("/1/01.mp3");
  settings.setLastPath("/2/01.mp3");
  settings.setLastPath("/3/01.mp3");
  settings.setLastPath("/4/01.mp3");
  settings.setLastPath("/5/01.mp3");
  settings.setLastPath("/6/01.mp3");
  TEST_ASSERT_EQUAL_UINT(5, settings.recentCount());
  TEST_ASSERT_EQUAL_STRING("/6/01.mp3", settings.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_STRING("/2/01.mp3", settings.recentEntry(4)->path);
  TEST_ASSERT_NULL(settings.recentEntry(5));
}

void test_remove_recent_syncs_last_path() {
  Settings settings;
  settings.load();
  settings.setLastPath("/a/01.mp3");
  settings.setLastPositionMs(1);
  settings.setLastPath("/b/01.mp3");
  settings.setLastPositionMs(2);
  TEST_ASSERT_TRUE(settings.removeRecent(0));
  TEST_ASSERT_EQUAL_STRING("/a/01.mp3", settings.lastPath());
  TEST_ASSERT_EQUAL_UINT32(1, settings.lastPositionMs());
  TEST_ASSERT_EQUAL_UINT(1, settings.recentCount());
}

void test_recent_keys_load_when_last_path_is_absent() {
  seed(Settings::kConfigPath,
       "recent_0_path=/r0/01.mp3\nrecent_0_position_ms=10\n"
       "recent_1_path=/r1/01.mp3\nrecent_1_position_ms=20\n");
  Settings settings;
  settings.load();
  TEST_ASSERT_EQUAL_STRING("/r0/01.mp3", settings.lastPath());
  TEST_ASSERT_EQUAL_UINT32(10, settings.lastPositionMs());
  TEST_ASSERT_EQUAL_UINT(2, settings.recentCount());
  TEST_ASSERT_EQUAL_STRING("/r1/01.mp3", settings.recentEntry(1)->path);
  TEST_ASSERT_EQUAL_UINT32(20, settings.recentEntry(1)->positionMs);
}

void test_last_path_wins_over_recent_slot_zero() {
  seed(Settings::kConfigPath,
       "recent_0_path=/Book/old.mp3\nrecent_0_position_ms=1\n"
       "recent_1_path=/Other/keep.mp3\nrecent_1_position_ms=2\n"
       "last_path=/Book/now.mp3\nlast_position_ms=9\n");
  Settings settings;
  settings.load();
  TEST_ASSERT_EQUAL_STRING("/Book/now.mp3", settings.lastPath());
  TEST_ASSERT_EQUAL_UINT32(9, settings.lastPositionMs());
  TEST_ASSERT_EQUAL_UINT(2, settings.recentCount());
  TEST_ASSERT_EQUAL_STRING("/Book/now.mp3", settings.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_UINT32(9, settings.recentEntry(0)->positionMs);
  TEST_ASSERT_EQUAL_STRING("/Other/keep.mp3", settings.recentEntry(1)->path);
  TEST_ASSERT_EQUAL_UINT32(2, settings.recentEntry(1)->positionMs);
}

void test_old_recent_slots_keep_latest_file_per_directory() {
  seed(Settings::kConfigPath,
       "recent_0_path=/BookA/03.mp3\nrecent_0_position_ms=300\n"
       "recent_1_path=/BookA/02.mp3\nrecent_1_position_ms=222000\n"
       "recent_2_path=/BookB/01.mp3\nrecent_2_position_ms=90\n"
       "recent_3_path=/BookA/01.mp3\nrecent_3_position_ms=100\n"
       "recent_4_path=/BookB/00.mp3\nrecent_4_position_ms=80\n");
  Settings settings;
  settings.load();
  TEST_ASSERT_EQUAL_UINT(2, settings.recentCount());
  TEST_ASSERT_EQUAL_STRING("/BookA/03.mp3", settings.lastPath());
  TEST_ASSERT_EQUAL_UINT32(300, settings.lastPositionMs());
  TEST_ASSERT_EQUAL_STRING("/BookB/01.mp3", settings.recentEntry(1)->path);
  TEST_ASSERT_EQUAL_UINT32(90, settings.recentEntry(1)->positionMs);
  TEST_ASSERT_TRUE(settings.save());
  Settings restarted;
  restarted.load();
  TEST_ASSERT_EQUAL_UINT(2, restarted.recentCount());
  TEST_ASSERT_EQUAL_STRING("/BookA/03.mp3", restarted.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_UINT32(300, restarted.recentEntry(0)->positionMs);
  TEST_ASSERT_EQUAL_STRING("/BookB/01.mp3", restarted.recentEntry(1)->path);
  TEST_ASSERT_EQUAL_UINT32(90, restarted.recentEntry(1)->positionMs);
}

void test_recent_position_after_path_keeps_path() {
  seed(Settings::kConfigPath,
       "recent_0_path=/book.mp3\nrecent_0_position_ms=1234\n");
  Settings settings;
  settings.load();
  TEST_ASSERT_EQUAL_UINT(1, settings.recentCount());
  TEST_ASSERT_EQUAL_STRING("/book.mp3", settings.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_UINT32(1234, settings.recentEntry(0)->positionMs);
}

void test_old_config_save_writes_recent_keys() {
  seed(Settings::kConfigPath, "last_path=/old/song.mp3\nlast_position_ms=9\n");
  Settings settings;
  settings.load();
  TEST_ASSERT_TRUE(settings.save());
  const std::string text = textOf(Settings::kConfigPath);
  TEST_ASSERT_TRUE(text.find("recent_0_path=/old/song.mp3") != std::string::npos);
  TEST_ASSERT_TRUE(text.find("recent_0_position_ms=9") != std::string::npos);
}

void test_set_last_path_rejects_overlong_without_truncating_recent() {
  Settings settings;
  settings.load();
  settings.setLastPath("/ok.mp3");
  settings.setLastPositionMs(42000);

  char tooLong[cfg::kMaxPathLen + 2];
  tooLong[0] = '/';
  for (size_t i = 1; i < cfg::kMaxPathLen; ++i) tooLong[i] = 'a';
  tooLong[cfg::kMaxPathLen] = '\0';
  TEST_ASSERT_EQUAL_UINT(cfg::kMaxPathLen, std::strlen(tooLong));
  settings.setLastPath(tooLong);

  char relative[cfg::kMaxPathLen + 2];
  for (size_t i = 0; i < cfg::kMaxPathLen; ++i) relative[i] = 'b';
  relative[cfg::kMaxPathLen] = '\0';
  TEST_ASSERT_EQUAL_UINT(cfg::kMaxPathLen, std::strlen(relative));
  TEST_ASSERT_TRUE(relative[0] != '/');
  settings.setLastPath(relative);

  TEST_ASSERT_EQUAL_STRING("/ok.mp3", settings.lastPath());
  TEST_ASSERT_EQUAL_UINT32(42000, settings.lastPositionMs());
  TEST_ASSERT_EQUAL_UINT(1, settings.recentCount());
  TEST_ASSERT_EQUAL_STRING("/ok.mp3", settings.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_UINT32(42000, settings.recentEntry(0)->positionMs);
}



void test_overlong_recent_path_key_is_not_loaded_truncated() {
  std::string text = "recent_0_path=/";
  text.append(cfg::kMaxPathLen - 1, 'a');
  text += "\n";
  seed(Settings::kConfigPath, text.c_str());

  Settings settings;
  settings.load();
  TEST_ASSERT_EQUAL_UINT(0, settings.recentCount());
  TEST_ASSERT_EQUAL_STRING("", settings.lastPath());
}




void test_theme_cycle_reaches_monokai_and_restores_saved_selection() {
  seed(Settings::kConfigPath, "theme=Blood\n");
  Settings settings;
  settings.load();
  settings.cycleTheme(1);
  TEST_ASSERT_EQUAL_STRING("Monokai", settings.theme().name);
  TEST_ASSERT_TRUE(settings.save());

  Settings restarted;
  restarted.load();
  TEST_ASSERT_EQUAL_STRING("Monokai", restarted.theme().name);
  restarted.cycleTheme(1);
  TEST_ASSERT_EQUAL_STRING("Phosphor", restarted.theme().name);
  restarted.cycleTheme(-1);
  TEST_ASSERT_EQUAL_STRING("Monokai", restarted.theme().name);
}

void setUp() { sdMock.reset(); }
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_round_trip_persists_the_pair);
  RUN_TEST(test_browser_item_spaces_round_trip);
  RUN_TEST(test_changed_path_resets_position_same_path_keeps_it);
  RUN_TEST(test_pair_loads_in_any_line_order);
  RUN_TEST(test_old_config_without_position_loads_zero);
  RUN_TEST(test_invalid_position_values_are_rejected);
  RUN_TEST(test_brightness_parse_clamps_without_wrapping);
  RUN_TEST(test_timeout_parse_rejects_garbage);
  RUN_TEST(test_timeout_parse_rejects_overflow);
  RUN_TEST(test_short_write_keeps_the_previous_config);
  RUN_TEST(test_sync_and_close_failures_keep_the_previous_config);
  RUN_TEST(test_backup_rename_failure_keeps_the_current_config);
  RUN_TEST(test_promotion_failure_restores_the_previous_config);
  RUN_TEST(test_partial_promotion_preserves_the_last_bookmark);
  RUN_TEST(test_partial_restore_does_not_hide_the_backup);
  RUN_TEST(test_retry_does_not_unlink_shared_config_clusters);
  RUN_TEST(test_failed_lookup_cannot_discard_a_shared_temporary_file);
  RUN_TEST(test_restart_with_only_a_backup_recovers_and_heals);
  RUN_TEST(test_incomplete_tmp_file_is_never_loaded);
  RUN_TEST(test_legacy_migration_writes_config_and_removes_legacy);
  RUN_TEST(test_failed_migration_keeps_the_legacy_file);
  RUN_TEST(test_failed_file_operations_report_failure);
  RUN_TEST(test_stale_backup_removal_failure_keeps_the_current_bookmark);
  RUN_TEST(test_stale_temporary_file_can_be_truncated_when_remove_fails);
  RUN_TEST(test_changed_directory_keeps_previous_bookmark);
  RUN_TEST(test_recent_round_trip_persists_five_directory_bookmarks);
  RUN_TEST(test_old_config_seeds_recent_from_last_path);
  RUN_TEST(test_sixth_recent_directory_drops_oldest);
  RUN_TEST(test_remove_recent_syncs_last_path);
  RUN_TEST(test_recent_keys_load_when_last_path_is_absent);
  RUN_TEST(test_last_path_wins_over_recent_slot_zero);
  RUN_TEST(test_old_recent_slots_keep_latest_file_per_directory);
  RUN_TEST(test_recent_position_after_path_keeps_path);
  RUN_TEST(test_old_config_save_writes_recent_keys);
  RUN_TEST(test_set_last_path_rejects_overlong_without_truncating_recent);
  RUN_TEST(test_overlong_recent_path_key_is_not_loaded_truncated);
  RUN_TEST(test_theme_cycle_reaches_monokai_and_restores_saved_selection);




  return UNITY_END();
}
