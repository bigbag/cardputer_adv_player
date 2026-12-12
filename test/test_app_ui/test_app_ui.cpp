#include <unity.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <M5Cardputer.h>
#include <SdFat.h>
#include "audio_out.hpp"
#include "sd_browser.hpp"
#include "decoders/decoder.hpp"
#include "decoders/wav_decoder.hpp"
#include "decoders/mp3_decoder.hpp"
#include "ui.hpp"
#include "input.hpp"
#include "idle_timeout.hpp"
#include "bookmark_checkpoint.hpp"

// Inject audio-task publication without running a FreeRTOS task on the host.
#define private public
#include "player.hpp"
#include "app.hpp"
#undef private

bool AudioOut::begin() { return true; }
void AudioOut::end() {}

static void seed(const char* path, const char* text = "audio") {
  sdMock.files[path] = std::vector<uint8_t>(text, text + std::strlen(text));
}

static void active(App& app, const char* path, uint32_t position = 0) {
  std::strcpy(app.player_.currentPath_, path);
  std::strcpy(app.player_.currentName_, std::strrchr(path, '/') + 1);
  app.player_.publishedPositionMs_.store(position);
  app.player_.state_.store(PlayState::Playing);
}

static void draw(App& app, uint32_t now = 100, bool force = false) {
  app.ui_.render(app.navigation_.screen(), app.viewSnapshot(), app.player_.snapshot(),
                 app.settings_, app.input_.locked(), now, force,
                 app.navigation_.selection());
}

static bool text(const char* value) {
  const auto& commands = M5Cardputer.Display.commands;
  return std::any_of(commands.begin(), commands.end(), [&](const NativeDraw& op) {
    return op.kind == NativeDraw::Text && op.text == value;
  });
}

static void saveImage(const char* name) {
  const char* dir = std::getenv("UI_SNAPSHOT_DIR");
  if (dir) M5Cardputer.Display.saveSvg(std::string(dir) + "/" + name + ".svg");
}

void test_recent_distinguishes_names_and_scrolls_all_five_entries() {
  App app;
  app.settings_.load();
  app.browser_.begin();
  for (const char* path : {"/root.mp3", "/Podcasts/intro.wav", "/Books/C/02.mp3",
                           "/Books/A/01.mp3", "/Books/B/01.mp3"}) {
    app.settings_.setLastPath(path);
    app.settings_.setLastPositionMs(12000);
  }
  app.ui_.begin();
  app.navigation_.show(Screen::Recent);
  draw(app, 100, true);
  TEST_ASSERT_TRUE(text("/Books/A"));
  TEST_ASSERT_TRUE(text("/Books/B"));
  TEST_ASSERT_FALSE(text("/"));
  TEST_ASSERT_EQUAL_UINT(5, app.settings_.recentCount());
  for (const auto& op : M5Cardputer.Display.commands) {
    if (op.kind == NativeDraw::Text &&
        (op.text.find(".mp3") != std::string::npos || op.text == "/")) {
      TEST_ASSERT_LESS_OR_EQUAL(cfg::kScreenH - cfg::kHintBarH, op.y + op.h);
    }
  }
  saveImage("recent");
  for (int i = 0; i < 4; ++i) app.handle(Action::Down);
  M5Cardputer.Display.commands.clear();
  draw(app, 200);
  TEST_ASSERT_TRUE(text("/Podcasts"));
  TEST_ASSERT_TRUE(text("/"));
  TEST_ASSERT_FALSE(text("/Books/A"));
  TEST_ASSERT_EQUAL_UINT(2, app.recentSnapshot().scroll);
  saveImage("recent-bottom");
  app.handle(Action::Up);
  TEST_ASSERT_EQUAL_UINT(2, app.recentSnapshot().scroll);
}

void test_selected_utf8_path_scrolls_without_moving_other_rows() {
  App app;
  app.settings_.load();
  app.settings_.setLastPath("/Other/01.mp3");
  app.settings_.setLastPath(u8"/Книги/Длинное название каталога для различения записей/01.mp3");
  app.ui_.begin();
  app.navigation_.show(Screen::Recent);
  draw(app, 100, true);
  M5Cardputer.Display.commands.clear();
  draw(app, 1700);
  bool shifted = false;
  for (const auto& op : M5Cardputer.Display.commands) {
    if (op.kind == NativeDraw::Text && op.text.find(u8"/Книги") == 0) {
      shifted = op.x < 4;
      TEST_ASSERT_TRUE(op.clipped);
    }
  }
  TEST_ASSERT_TRUE(shifted);
  TEST_ASSERT_FALSE(text("/Other"));
  saveImage("recent-long");
}

void test_marquee_updates_do_not_blank_text() {
  App app;
  const char* name = u8"Длинное название файла для проверки плавной прокрутки.mp3";
  const char* directory = u8"/Книги/Длинное название каталога для проверки прокрутки";
  const std::string track = std::string(directory) + "/" + name;
  seed((std::string("/") + name).c_str());
  app.browser_.begin();
  app.browser_.listCurrent();
  app.settings_.load();
  app.settings_.setLastPath(track.c_str());
  active(app, track.c_str(), 65000);
  app.ui_.begin();
  for (Screen screen : {Screen::Browse, Screen::Recent, Screen::Playing}) {
    app.navigation_.show(screen);
    app.settings_.setLastPositionMs(0);
    draw(app, 100, true);
    for (uint32_t now : {1700u, 1780u, 1860u}) {
      if (now == 1860) app.settings_.setLastPositionMs(UINT32_MAX);
      M5Cardputer.Display.commands.clear();
      draw(app, now);
      unsigned updated = 0;
      for (const auto& label : M5Cardputer.Display.commands) {
        if (label.kind != NativeDraw::Text ||
            (label.text != name && label.text != directory)) continue;
        updated |= label.text == name ? 1u : 2u;
        TEST_ASSERT_TRUE(label.buffered);
        TEST_ASSERT_TRUE(label.clipped);
        TEST_ASSERT_LESS_THAN(label.clipX, label.x);
        for (const auto& op : M5Cardputer.Display.commands) {
          if (op.kind != NativeDraw::Fill || op.buffered) continue;
          const bool overlaps = op.x < label.clipX + label.clipW && op.x + op.w > label.clipX &&
                                op.y < label.clipY + label.clipH && op.y + op.h > label.clipY;
          TEST_ASSERT_FALSE_MESSAGE(overlaps, label.text.c_str());
        }
      }
      TEST_ASSERT_EQUAL_UINT(screen == Screen::Browse ? 1 : 3, updated);
    }
  }
}

void test_auto_next_keeps_recent_selection_by_directory() {
  App app;
  app.settings_.load();
  for (const char* path : {"/C/01.mp3", "/B/01.mp3", "/A/01.mp3"}) app.settings_.setLastPath(path);
  app.recentCursor_ = 1;
  active(app, "/D/01.mp3", 500);
  app.updateBookmark(100);
  TEST_ASSERT_EQUAL_STRING("/B/01.mp3", app.settings_.recentEntry(app.recentCursor_)->path);
  active(app, "/B/02.mp3", 900);
  app.updateBookmark(200);
  TEST_ASSERT_EQUAL_STRING("/B/02.mp3", app.settings_.recentEntry(app.recentCursor_)->path);
  TEST_ASSERT_EQUAL_UINT32(900, app.settings_.recentEntry(app.recentCursor_)->positionMs);
  TEST_ASSERT_EQUAL_UINT(4, app.settings_.recentCount());
  TEST_ASSERT_EQUAL_UINT(0, app.recentCursor_);
  active(app, "/B/03.mp3", 50);
  app.updateBookmark(300);
  TEST_ASSERT_EQUAL_STRING("/B/03.mp3", app.settings_.recentEntry(app.recentCursor_)->path);
  TEST_ASSERT_EQUAL_UINT32(50, app.settings_.recentEntry(app.recentCursor_)->positionMs);
  TEST_ASSERT_EQUAL_UINT(4, app.settings_.recentCount());
}

void test_evicted_recent_selection_stays_in_range() {
  App app;
  app.settings_.load();
  for (const char* path : {"/E/01.mp3", "/D/01.mp3", "/C/01.mp3", "/B/01.mp3", "/A/01.mp3"}) app.settings_.setLastPath(path);
  app.recentCursor_ = 4;
  active(app, "/F/01.mp3");
  app.updateBookmark(100);
  TEST_ASSERT_NOT_NULL(app.settings_.recentEntry(app.recentCursor_));
  TEST_ASSERT_EQUAL_STRING("/D/01.mp3", app.settings_.recentEntry(app.recentCursor_)->path);
}

void test_adjacent_lookup_preserves_browser_viewport() {
  App app;
  sdMock.dirs.insert("/Music");
  seed("/Music/a.mp3");
  seed("/Music/b.mp3");
  for (int i = 0; i < 20; ++i) {
    char name[24];
    std::snprintf(name, sizeof(name), "/%02d.mp3", i);
    seed(name);
  }
  app.browser_.begin();
  app.browser_.listCurrent();
  app.browser_.setCursor(16);
  app.browser_.moveCursor(-6);
  const size_t cursor = app.browser_.cursor();
  const size_t scroll = app.browser_.scroll();
  app.player_.begin(&app.audio_, &app.browser_);
  active(app, "/Music/a.mp3");
  app.player_.nextTrack();
  TEST_ASSERT_EQUAL_STRING("/", app.browser_.path());
  TEST_ASSERT_EQUAL_UINT(cursor, app.browser_.cursor());
  TEST_ASSERT_EQUAL_UINT(scroll, app.browser_.scroll());
}

void test_unavailable_sd_preserves_recent_bookmark() {
  App app;
  app.settings_.load();
  app.settings_.setLastPath("/missing.mp3");
  app.settings_.setLastPositionMs(123456);
  app.browser_.begin();
  sdMock.available = false;
  app.playRecent();
  TEST_ASSERT_EQUAL_UINT(1, app.settings_.recentCount());
  TEST_ASSERT_EQUAL_STRING("/missing.mp3", app.settings_.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_UINT32(123456, app.settings_.recentEntry(0)->positionMs);
  TEST_ASSERT_FALSE(app.browser_.sdOk());
}

void test_unreadable_recent_directory_preserves_bookmark() {
  App app;
  app.settings_.load();
  app.settings_.setLastPath("/Music/missing.mp3");
  app.settings_.setLastPositionMs(123456);
  sdMock.dirs.insert("/Music");
  app.browser_.begin();
  sdMock.failList.insert("/Music");
  app.playRecent();
  TEST_ASSERT_EQUAL_UINT(1, app.settings_.recentCount());
  TEST_ASSERT_EQUAL_STRING("/Music/missing.mp3", app.settings_.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_UINT32(123456, app.settings_.recentEntry(0)->positionMs);
}

void test_directory_read_error_restores_previous_browser_location() {
  App app;
  sdMock.dirs.insert("/Music");
  seed("/song.mp3");
  app.browser_.begin();
  TEST_ASSERT_TRUE(app.browser_.listCurrent());
  sdMock.failList.insert("/Music");
  TEST_ASSERT_FALSE(app.browser_.openPath("/Music"));
  TEST_ASSERT_EQUAL_STRING("/", app.browser_.path());
  TEST_ASSERT_EQUAL_UINT(2, app.browser_.count());
}

void test_root_directory_read_error_marks_card_unavailable() {
  App app;
  app.browser_.begin();
  sdMock.failList.insert("/");
  TEST_ASSERT_FALSE(app.browser_.listCurrent());
  TEST_ASSERT_FALSE(app.browser_.sdOk());
}

void test_recent_keeps_a_case_variant_beyond_the_browser_byte_limit() {
  App app;
  const std::string prefix = "/" + std::string(246, 'a');
  const auto saved = prefix + u8"\u026b\u026b.mp3";
  const auto renamed = prefix + u8"\u2c62\u2c62.mp3";
  seed(renamed.c_str());
  sdMock.failOpenRead.insert(saved);
  app.settings_.setLastPath(saved.c_str());
  app.settings_.setLastPositionMs(123456);
  app.browser_.begin();
  TEST_ASSERT_EQUAL_INT(static_cast<int>(FileStatus::Missing),
                        static_cast<int>(app.browser_.fileStatus("/missing.mp3")));
  app.playRecent();
  TEST_ASSERT_EQUAL_UINT(1, app.settings_.recentCount());
  TEST_ASSERT_EQUAL_STRING(saved.c_str(), app.settings_.lastPath());
  TEST_ASSERT_EQUAL_UINT32(123456, app.settings_.lastPositionMs());
  TEST_ASSERT_TRUE(app.browser_.sdOk());
}

void test_unsupported_recent_path_keeps_browse_available() {
  App app;
  seed("/ song.mp3");
  seed("/song.mp3");
  app.browser_.begin();
  app.settings_.setLastPath("/ song.mp3");
  app.settings_.setLastPositionMs(123456);
  app.playRecent();
  TEST_ASSERT_EQUAL_UINT(1, app.settings_.recentCount());
  TEST_ASSERT_EQUAL_STRING("/ song.mp3", app.settings_.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_UINT32(123456, app.settings_.recentEntry(0)->positionMs);
  TEST_ASSERT_EQUAL_STRING("", app.player_.currentPath());
  TEST_ASSERT_TRUE(app.browser_.sdOk());
  TEST_ASSERT_TRUE(app.browser_.listCurrent());
  TEST_ASSERT_TRUE(app.browser_.revealPlayedFile("/song.mp3"));
  TEST_ASSERT_EQUAL_STRING("song.mp3", app.browser_.entries()[app.browser_.cursor()].name);
}

void test_browser_skips_names_that_alias_other_entries() {
  App app;
  seed("/ song.mp3");
  seed("/song.mp3");
  seed("/ Music/one.mp3");
  seed("/Music/one.mp3");
  app.browser_.begin();
  TEST_ASSERT_TRUE(app.browser_.listCurrent());
  TEST_ASSERT_TRUE(app.browser_.truncated());
  TEST_ASSERT_EQUAL_UINT(2, app.browser_.count());
  TEST_ASSERT_EQUAL_STRING("Music", app.browser_.entries()[0].name);
  TEST_ASSERT_EQUAL_STRING("song.mp3", app.browser_.entries()[1].name);
  TEST_ASSERT_FALSE(app.browser_.openPath("/ Music"));
  TEST_ASSERT_TRUE(app.browser_.openPath("/Music"));
}

void test_browser_rejects_an_exfat_directory_without_a_stream() {
  App app;
  sdMock.fatType = FAT_TYPE_EXFAT;
  seed("/Music/a.mp3");
  seed("/Music/b.mp3");
  app.browser_.begin();
  TEST_ASSERT_TRUE(app.browser_.listCurrent());
  sdMock.badStream.insert("/Music/b.mp3");
  TEST_ASSERT_FALSE(app.browser_.openPath("/Music"));
  TEST_ASSERT_EQUAL_STRING("/", app.browser_.path());
  sdMock.badStream.insert("/Music");
  TEST_ASSERT_FALSE(app.browser_.listCurrent());
  TEST_ASSERT_FALSE(app.browser_.sdOk());
}

void test_utf8_names_respect_byte_limit_without_partial_entries() {
  App app;
  std::string valid;
  for (int i = 0; i < 125; ++i) valid += "é";
  valid += ".mp3";
  std::string tooLong = valid.substr(0, 250) + "é.mp3";
  seed(("/" + valid).c_str());
  seed(("/" + tooLong).c_str());
  app.browser_.begin();
  TEST_ASSERT_TRUE(app.browser_.listCurrent());
  TEST_ASSERT_TRUE(app.browser_.truncated());
  TEST_ASSERT_EQUAL_UINT(1, app.browser_.count());
  TEST_ASSERT_EQUAL_STRING(valid.c_str(), app.browser_.entries()[0].name);
}

void test_missing_active_file_does_not_return_after_save() {
  App app;
  app.settings_.load();
  app.settings_.setLastPath("/missing.mp3");
  active(app, "/missing.mp3", 123456);
  app.browser_.begin();
  app.playRecent();
  app.updateBookmark(1000);
  TEST_ASSERT_EQUAL_UINT(0, app.settings_.recentCount());
  TEST_ASSERT_EQUAL_STRING("", app.player_.currentPath());
  Settings restarted;
  restarted.load();
  TEST_ASSERT_EQUAL_UINT(0, restarted.recentCount());
}

void test_missing_other_file_preserves_active_file() {
  App app;
  app.settings_.load();
  app.settings_.setLastPath("/Missing/01.mp3");
  app.settings_.setLastPath("/Active/01.mp3");
  active(app, "/Active/01.mp3", 3456);
  app.recentCursor_ = 1;
  app.browser_.begin();
  app.playRecent();
  TEST_ASSERT_EQUAL_UINT(1, app.settings_.recentCount());
  TEST_ASSERT_EQUAL_STRING("/Active/01.mp3", app.settings_.recentEntry(0)->path);
  TEST_ASSERT_EQUAL_UINT32(3456, app.settings_.recentEntry(0)->positionMs);
}

void test_sd_retry_does_not_overwrite_loaded_bookmark() {
  App app;
  app.settings_.load();
  active(app, "/old-card.mp3", 999);
  seed(Settings::kConfigPath, "last_path=/new-card.mp3\nlast_position_ms=4321\n");
  app.handle(Action::Enter);
  app.updateBookmark(1000);
  TEST_ASSERT_EQUAL_STRING("/new-card.mp3", app.settings_.lastPath());
  TEST_ASSERT_EQUAL_UINT32(4321, app.settings_.lastPositionMs());
  TEST_ASSERT_EQUAL_STRING("", app.player_.currentPath());
  app.handle(Action::TogglePlayer);
  TEST_ASSERT_EQUAL(Screen::Browse, app.navigation_.screen());
}

void test_carousel_cancel_open_and_nested_returns() {
  App app;
  app.begin();
  active(app, "/loaded.mp3");
  for (Screen origin : {Screen::Browse, Screen::Playing, Screen::Recent, Screen::Settings, Screen::System}) {
    app.navigation_.show(origin);
    app.handle(Action::Views);
    TEST_ASSERT_EQUAL(Screen::Views, app.navigation_.screen());
    app.handle(Action::VolUp);
    app.handle(Action::Back);
    TEST_ASSERT_EQUAL(origin, app.navigation_.screen());
  }
  app.navigation_.show(Screen::Browse);
  app.handle(Action::Views);
  app.handle(Action::VolUp);
  app.handle(Action::Enter);
  TEST_ASSERT_EQUAL(Screen::Recent, app.navigation_.screen());
  app.handle(Action::Settings);
  app.handle(Action::System);
  app.handle(Action::Back);
  TEST_ASSERT_EQUAL(Screen::Settings, app.navigation_.screen());
  app.handle(Action::Back);
  TEST_ASSERT_EQUAL(Screen::Recent, app.navigation_.screen());
  app.handle(Action::Back);
  TEST_ASSERT_EQUAL(Screen::Browse, app.navigation_.screen());
  app.handle(Action::Views);
  app.handle(Action::VolDown);
  TEST_ASSERT_EQUAL(Screen::System, app.navigation_.selection());
  draw(app, 100, true);
  saveImage("views");
}

void test_carousel_keeps_icons_above_their_labels_across_wraparound() {
  App app;
  app.begin();
  app.handle(Action::Views);
  for (const char* title : {"Browse", "Recent", "Playing", "Settings", "System", "Browse"}) {
    auto& commands = M5Cardputer.Display.commands;
    commands.clear();
    draw(app);
    const auto& theme = app.settings_.theme();
    TEST_ASSERT_TRUE(text(title));
    TEST_ASSERT_EQUAL(std::strcmp(title, "Playing") == 0, text("Open a file in Browse"));
    int labels = 0;
    for (const auto& label : commands) {
      if (label.kind != NativeDraw::Text || label.y < cfg::kHeaderH ||
          label.y >= cfg::kScreenH - cfg::kHintBarH || label.text == "Open a file in Browse") continue;
      ++labels;
      TEST_ASSERT_EQUAL_HEX16(label.text == title ? theme.selectFg : theme.fg, label.color);
      TEST_ASSERT_TRUE_MESSAGE(std::any_of(commands.begin(), commands.end(), [&](const NativeDraw& op) {
        return op.kind != NativeDraw::Text && op.color == label.color &&
               op.y >= cfg::kHeaderH && op.y + op.h <= label.y &&
               op.x >= label.x && op.x + op.w <= label.x + label.w;
      }), label.text.c_str());
    }
    TEST_ASSERT_EQUAL(3, labels);
    app.handle(Action::VolUp);
  }
}

void test_carousel_does_not_open_player_without_track() {
  App app;
  app.handle(Action::Views);
  app.handle(Action::VolUp);
  app.handle(Action::VolUp);
  TEST_ASSERT_EQUAL(Screen::Playing, app.navigation_.selection());
  app.handle(Action::Enter);
  TEST_ASSERT_EQUAL(Screen::Views, app.navigation_.screen());
}

void test_carousel_revisits_do_not_create_back_cycles() {
  App app;
  app.navigation_.show(Screen::Recent);
  app.navigation_.show(Screen::Settings);
  app.navigation_.show(Screen::System);
  app.handle(Action::Views);
  app.handle(Action::VolDown);
  app.handle(Action::Enter);
  TEST_ASSERT_EQUAL(Screen::Settings, app.navigation_.screen());
  app.handle(Action::Back);
  TEST_ASSERT_EQUAL(Screen::Recent, app.navigation_.screen());
}

void test_cursor_change_only_repaints_changed_browse_rows() {
  App app;
  seed("/a.mp3"); seed("/b.mp3"); seed("/c.mp3");
  app.browser_.begin(); app.browser_.listCurrent(); app.ui_.begin();
  draw(app, 100, true);
  M5Cardputer.Display.commands.clear();
  M5Cardputer.Keyboard.state.word = {'.'};
  M5Cardputer.Keyboard.count = 1;
  nativeNow = 110;
  app.loop();
  TEST_ASSERT_TRUE(text("a.mp3"));
  TEST_ASSERT_TRUE(text("b.mp3"));
  TEST_ASSERT_FALSE(text("c.mp3"));
  saveImage("browse");
}

void test_wake_renders_only_post_command_screen() {
  App app;
  app.ui_.begin();
  app.ui_.setDisplayOn(false);
  M5Cardputer.Display.commands.clear();
  M5Cardputer.Keyboard.state.word = {'r'};
  M5Cardputer.Keyboard.count = 1;
  app.loop();
  TEST_ASSERT_EQUAL(Screen::Recent, app.navigation_.screen());
  TEST_ASSERT_FALSE(text("No SD card"));
  TEST_ASSERT_TRUE(text("No recent files"));
}

void test_folder_marker_survives_long_label() {
  App app;
  sdMock.dirs.insert("/A very long folder name that cannot fit on one display row");
  app.browser_.begin(); app.browser_.listCurrent(); app.ui_.begin();
  draw(app, 100, true);
  TEST_ASSERT_TRUE(text("/"));
}

void test_maximum_path_and_resume_time_remain_visible() {
  App app;
  app.settings_.load();
  const std::string path = "/" + std::string(250, 'a') + ".mp3";
  app.settings_.setLastPath(path.c_str());
  app.settings_.setLastPositionMs(UINT32_MAX);
  app.ui_.begin();
  app.navigation_.show(Screen::Recent);
  draw(app, 100, true);
  TEST_ASSERT_TRUE(text("71582:47"));
  TEST_ASSERT_EQUAL_STRING(path.c_str(), app.settings_.recentEntry(0)->path);
  M5Cardputer.Display.commands.clear();
  draw(app, 1700);
  int timeLeft = cfg::kScreenW;
  for (const auto& op : M5Cardputer.Display.frame) {
    if (op.kind == NativeDraw::Text && op.text == "71582:47") timeLeft = op.x;
  }
  bool clipped = false;
  for (const auto& op : M5Cardputer.Display.commands) {
    if (op.kind == NativeDraw::Text && op.text.size() == 254) {
      clipped = op.clipped && op.x < 4;
      TEST_ASSERT_LESS_THAN(timeLeft, op.clipX + op.clipW);
    }
  }
  TEST_ASSERT_TRUE(clipped);
}

void test_scrolling_handles_clock_wrap_and_display_off() {
  App app;
  app.settings_.load();
  app.settings_.setLastPath("/A long directory whose name is wider than the entire screen/01.mp3");
  app.ui_.begin();
  app.navigation_.show(Screen::Recent);
  draw(app, UINT32_MAX - 500, true);
  M5Cardputer.Display.commands.clear();
  draw(app, 1200);
  bool shifted = false;
  for (const auto& op : M5Cardputer.Display.commands) {
    if (op.kind == NativeDraw::Text && op.text.find("/A long") == 0) shifted = op.x < 4;
  }
  TEST_ASSERT_TRUE(shifted);
  app.ui_.setDisplayOn(false);
  M5Cardputer.Display.commands.clear();
  draw(app, 2000);
  TEST_ASSERT_TRUE(M5Cardputer.Display.commands.empty());
}

void test_failed_shutdown_save_keeps_device_awake() {
  for (bool unavailable : {false, true}) {
    sdMock.reset();
    seed(Settings::kConfigPath, "idle_timeout_ms=300000\n");
    App app;
    app.settings_.load();
    app.browser_.begin();
    app.ui_.begin();
    app.idleTimeout_.reset(0);
    sdMock.available = !unavailable;
    sdMock.failOpenWrite = true;
    nativeNow = 300001;
    app.updateIdlePower(nativeNow, PlayState::Paused);
    TEST_ASSERT_FALSE(M5.Power.off);
    draw(app, nativeNow, true);
    TEST_ASSERT_TRUE(text("Save fail (SD?)"));
  }
}

void test_sync_and_close_failures_prevent_shutdown() {
  for (bool failSync : {true, false}) {
    sdMock.reset();
    M5.Power = {};
    seed(Settings::kConfigPath, "idle_timeout_ms=300000\nlast_position_ms=1000\n");
    App app;
    app.settings_.load();
    app.browser_.begin();
    app.ui_.begin();
    app.idleTimeout_.reset(0);
    sdMock.failSync = failSync;
    sdMock.failClose = !failSync;
    nativeNow = 300001;
    app.updateIdlePower(nativeNow, PlayState::Paused);
    TEST_ASSERT_FALSE(M5.Power.off);
    const auto& config = sdMock.files[Settings::kConfigPath];
    TEST_ASSERT_EQUAL_STRING("idle_timeout_ms=300000\nlast_position_ms=1000\n",
                             std::string(config.begin(), config.end()).c_str());
  }
}

void test_theme_change_redraws_recent_paths_and_selection() {
  App app;
  app.settings_.load();
  app.settings_.setLastPath("/Books/A/01.mp3");
  app.settings_.setLastPath("/Books/B/01.mp3");
  app.navigation_.show(Screen::Recent);
  app.ui_.begin();
  draw(app, 100, true);
  app.settings_.setThemeIndex(6);
  M5Cardputer.Display.commands.clear();
  draw(app, 200);
  TEST_ASSERT_TRUE(text("/Books/A"));
  TEST_ASSERT_TRUE(text("/Books/B"));
  bool selected = false;
  for (const auto& op : M5Cardputer.Display.commands) {
    if (op.kind == NativeDraw::Fill && op.y == cfg::kHeaderH && op.h == cfg::kRecentRowH) {
      selected = op.color == themes::get(6).selectBg;
    }
  }
  TEST_ASSERT_TRUE(selected);
}

void test_auxiliary_surfaces_and_toast_restore() {
  App app;
  app.settings_.load(); app.ui_.begin();
  draw(app, 100, true); saveImage("no-sd");
  app.navigation_.show(Screen::Recent);
  draw(app, 200); saveImage("recent-empty");
  app.navigation_.show(Screen::Settings);
  draw(app, 300); saveImage("settings");
  app.navigation_.show(Screen::System);
  draw(app, 400); saveImage("system");
  active(app, u8"/Книги/Солярис/01.mp3", 65000);
  app.navigation_.show(Screen::Playing);
  draw(app, 500); saveImage("playing");
  TEST_ASSERT_TRUE(text(u8"/Книги/Солярис"));
  app.ui_.showToast("Save fail (SD?)", 600);
  draw(app, 600);
  M5Cardputer.Display.commands.clear();
  draw(app, 2200);
  TEST_ASSERT_TRUE(text("01.mp3"));
  TEST_ASSERT_FALSE(text("Save fail (SD?)"));
  app.ui_.render(Screen::Playing, app.viewSnapshot(), app.player_.snapshot(), app.settings_, true, 2300);
  TEST_ASSERT_TRUE(text("LOCKED: Fn+L unlock"));
  saveImage("locked");
}

void test_replacement_toast_erases_previous_bounds() {
  App app;
  app.settings_.load();
  app.ui_.begin();
  active(app, "/Books/A/01.mp3");
  app.navigation_.show(Screen::Playing);
  draw(app, 100, true);
  app.ui_.showToast("Save fail (SD?)", 200);
  draw(app, 200);
  NativeDraw oldBox{};
  for (const auto& op : M5Cardputer.Display.commands) {
    if (op.kind == NativeDraw::Fill && op.h == M5Cardputer.Display.fontHeight() + 8 &&
        op.color == app.settings_.theme().fg) oldBox = op;
  }
  TEST_ASSERT_GREATER_THAN(0, oldBox.w);
  M5Cardputer.Display.commands.clear();
  app.ui_.showToast("Last track", 300);
  draw(app, 300);
  bool erased = false;
  for (const auto& op : M5Cardputer.Display.commands) {
    if (op.kind == NativeDraw::Fill && op.color == app.settings_.theme().bg &&
        op.x <= oldBox.x && op.y <= oldBox.y &&
        op.x + op.w >= oldBox.x + oldBox.w && op.y + op.h >= oldBox.y + oldBox.h) erased = true;
  }
  TEST_ASSERT_TRUE(erased);
  TEST_ASSERT_TRUE(text("Last track"));
  saveImage("toast-replaced");
}

void test_every_view_uses_readable_text_without_overflow() {
  App app;
  app.settings_.load();
  app.browser_.begin();
  for (int i = 1; i <= 6; ++i) {
    char path[16];
    std::snprintf(path, sizeof(path), "/%02d.mp3", i);
    seed(path);
  }
  app.browser_.listCurrent();
  app.settings_.setLastPath(u8"/Книги/Жизнь/01.mp3");
  active(app, u8"/Книги/Жизнь/01.mp3", 65000);
  app.ui_.begin();
  for (Screen screen : {Screen::Browse, Screen::Recent, Screen::Playing,
                         Screen::Settings, Screen::System, Screen::Views}) {
    if (screen == Screen::Views) app.handle(Action::Views);
    else app.navigation_.show(screen);
    M5Cardputer.Display.commands.clear();
    draw(app, 100, true);
    if (screen == Screen::Browse) {
      TEST_ASSERT_TRUE(text("05.mp3"));
      TEST_ASSERT_FALSE(text("06.mp3"));
    }
    bool titleSeen = false;
    for (const auto& op : M5Cardputer.Display.commands) {
      if (op.kind != NativeDraw::Text) continue;
      TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(16, op.h, op.text.c_str());
      TEST_ASSERT_TRUE_MESSAGE(op.color == app.settings_.theme().fg ||
                               op.color == app.settings_.theme().selectFg, op.text.c_str());
      if (screen == Screen::Views) {
        const bool title = op.text == ViewNavigation::label(app.navigation_.selection());
        TEST_ASSERT_EQUAL_INT_MESSAGE(title ? 24 : 16, op.h, op.text.c_str());
        titleSeen = titleSeen || title;
      }
      TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(0, op.y, op.text.c_str());
      TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(cfg::kScreenH, op.y + op.h, op.text.c_str());
      if (op.clipped) {
        TEST_ASSERT_GREATER_OR_EQUAL(op.h, op.clipH);
        TEST_ASSERT_LESS_OR_EQUAL(cfg::kScreenW, op.clipX + op.clipW);
      } else {
        TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(0, op.x, op.text.c_str());
        TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(cfg::kScreenW, op.x + op.w, op.text.c_str());
      }
    }
    if (screen == Screen::Views) TEST_ASSERT_TRUE(titleSeen);
  }
}

void test_settings_scrolls_to_the_last_setting() {
  App app;
  app.settings_.load();
  app.ui_.begin();
  app.navigation_.show(Screen::Settings);
  draw(app, 100, true);
  TEST_ASSERT_TRUE(text("Theme"));
  TEST_ASSERT_TRUE(text("Auto-next"));
  TEST_ASSERT_FALSE(text("Idle off"));
  for (size_t i = 1; i < Settings::kCount; ++i) app.handle(Action::Down);
  M5Cardputer.Display.commands.clear();
  draw(app, 200);
  TEST_ASSERT_TRUE(text("Idle off"));
  TEST_ASSERT_TRUE(text("Volume"));
  TEST_ASSERT_FALSE(text("Theme"));
  for (const auto& op : M5Cardputer.Display.commands) {
    if (op.kind == NativeDraw::Text && op.text == "Idle off") {
      TEST_ASSERT_LESS_OR_EQUAL(cfg::kScreenH - cfg::kHintBarH, op.y + op.h);
    }
  }
  saveImage("settings-bottom");
}

void test_recent_directory_uses_full_foreground_contrast() {
  for (size_t theme : {0u, 1u, 2u, 4u, 5u, 6u}) {
    App app;
    app.settings_.load();
    app.settings_.setThemeIndex(theme);
    app.settings_.setLastPath("/Books/A/01.mp3");
    app.settings_.setLastPath("/Books/B/01.mp3");
    app.ui_.begin();
    app.navigation_.show(Screen::Recent);
    M5Cardputer.Display.commands.clear();
    draw(app, 100, true);
    bool found = false;
    for (const auto& op : M5Cardputer.Display.commands) {
      if (op.kind == NativeDraw::Text && op.text == "/Books/A") {
        found = true;
        TEST_ASSERT_EQUAL_HEX16(app.settings_.theme().fg, op.color);
      }
    }
    TEST_ASSERT_TRUE(found);
  }
}

void test_color_theme_roles_load_from_saved_names_and_indices() {
  const struct { const char* config; const char* name; } cases[] = {
      {"theme=VGA\n", "VGA"},
      {"theme=3\n", "VGA"},
      {"theme=Monokai\n", "Monokai"},
      {"theme=7\n", "Monokai"},
  };
  for (const auto& item : cases) {
    sdMock.reset();
    seed(Settings::kConfigPath, item.config);
    sdMock.dirs.insert("/Books");
    seed("/a.mp3");
    seed("/b.mp3");
    App app;
    app.settings_.load();
    app.settings_.setVolumePercent(65);
    app.settings_.setLastPath("/Books/A/01.mp3");
    app.settings_.setLastPath("/Books/B/02.mp3");
    app.browser_.begin();
    app.browser_.listCurrent();
    app.browser_.setCursor(2);
    active(app, "/Books/A/01.mp3", 65000);
    app.player_.publishedDurationMs_.store(120000);
    app.ui_.begin();
    const Theme& theme = app.settings_.theme();
    const auto textColor = [](const char* value) {
      const auto& commands = M5Cardputer.Display.commands;
      const auto it = std::find_if(commands.begin(), commands.end(), [&](const NativeDraw& op) {
        return op.kind == NativeDraw::Text && op.text == value;
      });
      TEST_ASSERT_TRUE_MESSAGE(it != commands.end(), value);
      return it->color;
    };
    for (Screen screen : {Screen::Browse, Screen::Recent, Screen::Playing,
                           Screen::Settings, Screen::System, Screen::Views}) {
      if (screen == Screen::Views) app.handle(Action::Views);
      else app.navigation_.show(screen);
      M5Cardputer.Display.commands.clear();
      draw(app, 100, true);
      switch (screen) {
        case Screen::Browse:
          TEST_ASSERT_EQUAL_HEX16(theme.accent, textColor("SD:/"));
          TEST_ASSERT_EQUAL_HEX16(theme.accent, textColor("Books"));
          TEST_ASSERT_EQUAL_HEX16(theme.fg, textColor("a.mp3"));
          TEST_ASSERT_NOT_EQUAL(textColor("a.mp3"), textColor("Books"));
          TEST_ASSERT_EQUAL_HEX16(theme.selectFg, textColor("b.mp3"));
          break;
        case Screen::Recent:
          TEST_ASSERT_EQUAL_HEX16(theme.fg, textColor("01.mp3"));
          TEST_ASSERT_EQUAL_HEX16(theme.accent, textColor("/Books/A"));
          TEST_ASSERT_EQUAL_HEX16(theme.selectFg, textColor("/Books/B"));
          break;
        case Screen::Playing:
          TEST_ASSERT_EQUAL_HEX16(theme.fg, textColor("01.mp3"));
          TEST_ASSERT_EQUAL_HEX16(theme.accent, textColor("/Books/A"));
          TEST_ASSERT_EQUAL_HEX16(theme.accent, textColor("PLAY"));
          TEST_ASSERT_EQUAL_HEX16(theme.accent, textColor("01:05 / 02:00"));
          TEST_ASSERT_TRUE(std::any_of(M5Cardputer.Display.commands.begin(),
                                      M5Cardputer.Display.commands.end(), [&](const NativeDraw& op) {
            return op.kind == NativeDraw::Fill && op.color == theme.accent;
          }));
          break;
        case Screen::Settings:
          TEST_ASSERT_EQUAL_HEX16(theme.fg, textColor("Volume"));
          TEST_ASSERT_EQUAL_HEX16(theme.accent, textColor("65%"));
          TEST_ASSERT_EQUAL_HEX16(theme.selectFg, textColor(item.name));
          break;
        case Screen::System:
          TEST_ASSERT_EQUAL_HEX16(theme.accent, textColor("System"));
          TEST_ASSERT_EQUAL_HEX16(theme.fg, textColor("Cardputer-ADV"));
          break;
        case Screen::Views:
          TEST_ASSERT_EQUAL_HEX16(theme.selectFg, textColor("System"));
          TEST_ASSERT_EQUAL_HEX16(theme.fg, textColor("Settings"));
          TEST_ASSERT_EQUAL_HEX16(theme.fg, textColor("Browse"));
          break;
      }
      char image[32];
      std::snprintf(image, sizeof(image), "%s-%s", item.name, ViewNavigation::label(screen));
      saveImage(image);
    }
    app.navigation_.show(Screen::Browse);
    app.browser_.setCursor(0);
    M5Cardputer.Display.commands.clear();
    draw(app, 200);
    TEST_ASSERT_EQUAL_HEX16(theme.selectFg, textColor("Books"));
    app.browser_.setCursor(2);
    M5Cardputer.Display.commands.clear();
    draw(app, 300);
    TEST_ASSERT_EQUAL_HEX16(theme.accent, textColor("Books"));
    app.navigation_.show(Screen::Recent);
    draw(app, 400);
    app.settings_.setThemeIndex(0);
    M5Cardputer.Display.commands.clear();
    draw(app, 500);
    TEST_ASSERT_EQUAL_HEX16(app.settings_.theme().fg, textColor("/Books/A"));
  }
}

void setUp() { sdMock.reset(); M5Cardputer.Keyboard = {}; M5Cardputer.Display.reset(); M5.Power = {}; nativeNow = 100; }
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_recent_distinguishes_names_and_scrolls_all_five_entries);
  RUN_TEST(test_selected_utf8_path_scrolls_without_moving_other_rows);
  RUN_TEST(test_marquee_updates_do_not_blank_text);
  RUN_TEST(test_auto_next_keeps_recent_selection_by_directory);
  RUN_TEST(test_evicted_recent_selection_stays_in_range);
  RUN_TEST(test_adjacent_lookup_preserves_browser_viewport);
  RUN_TEST(test_unavailable_sd_preserves_recent_bookmark);
  RUN_TEST(test_unreadable_recent_directory_preserves_bookmark);
  RUN_TEST(test_directory_read_error_restores_previous_browser_location);
  RUN_TEST(test_utf8_names_respect_byte_limit_without_partial_entries);
  RUN_TEST(test_root_directory_read_error_marks_card_unavailable);
  RUN_TEST(test_recent_keeps_a_case_variant_beyond_the_browser_byte_limit);
  RUN_TEST(test_unsupported_recent_path_keeps_browse_available);
  RUN_TEST(test_browser_skips_names_that_alias_other_entries);
  RUN_TEST(test_browser_rejects_an_exfat_directory_without_a_stream);
  RUN_TEST(test_missing_active_file_does_not_return_after_save);
  RUN_TEST(test_missing_other_file_preserves_active_file);
  RUN_TEST(test_sd_retry_does_not_overwrite_loaded_bookmark);
  RUN_TEST(test_carousel_cancel_open_and_nested_returns);
  RUN_TEST(test_carousel_keeps_icons_above_their_labels_across_wraparound);
  RUN_TEST(test_carousel_does_not_open_player_without_track);
  RUN_TEST(test_carousel_revisits_do_not_create_back_cycles);
  RUN_TEST(test_cursor_change_only_repaints_changed_browse_rows);
  RUN_TEST(test_wake_renders_only_post_command_screen);
  RUN_TEST(test_folder_marker_survives_long_label);
  RUN_TEST(test_auxiliary_surfaces_and_toast_restore);
  RUN_TEST(test_maximum_path_and_resume_time_remain_visible);
  RUN_TEST(test_scrolling_handles_clock_wrap_and_display_off);
  RUN_TEST(test_failed_shutdown_save_keeps_device_awake);
  RUN_TEST(test_sync_and_close_failures_prevent_shutdown);
  RUN_TEST(test_theme_change_redraws_recent_paths_and_selection);
  RUN_TEST(test_replacement_toast_erases_previous_bounds);
  RUN_TEST(test_every_view_uses_readable_text_without_overflow);
  RUN_TEST(test_settings_scrolls_to_the_last_setting);
  RUN_TEST(test_recent_directory_uses_full_foreground_contrast);
  RUN_TEST(test_color_theme_roles_load_from_saved_names_and_indices);
  return UNITY_END();
}
