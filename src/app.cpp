#include "app.hpp"
#include "path_utils.hpp"
#include "config.hpp"
#include <M5Cardputer.h>
#include "storage.hpp"
#include <cstring>

void App::begin() {
  Serial.begin(115200);
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  M5Cardputer.Display.setRotation(1);

  Serial.printf("[app] board=%d\n", static_cast<int>(M5.getBoard()));

  if (!audio_.begin()) {
    Serial.println("[app] audio begin FAILED");
  }
  // Mount the SD card before loading /.asvmp3/config.cfg.
  browser_.begin();
  browser_.listCurrent();
  settings_.load();
  Serial.printf("[app] cfg vol=%d bright=%u timeout=%lu theme=%u autonext=%d\n",
                settings_.volumePercent(), settings_.brightness(),
                static_cast<unsigned long>(settings_.displayTimeoutMs()),
                static_cast<unsigned>(settings_.themeIndex()),
                settings_.autoNext() ? 1 : 0);

  player_.begin(&audio_, &browser_);
  ui_.begin();
  input_.begin();

  applySettings();
  // Create the config file if the card does not contain one.
  if (browser_.sdOk() && storage::status(Settings::kConfigPath) == storage::Status::Missing) {
    saveSettings(true);
  }

  // The browser location is independent of the last played track.
  restoreBrowserLocation();
  resumeLastTrack();

  lastActivityMs_ = millis();
  idleTimeout_.reset(lastActivityMs_);
  ui_.render(navigation_.screen(), viewSnapshot(), player_.snapshot(), settings_,
             input_.locked(), lastActivityMs_, true, navigation_.selection());

}

void App::applySettings() {
  player_.setVolumePercent(settings_.volumePercent());
  player_.setAutoNext(settings_.autoNext());
  ui_.setBrightness(settings_.brightness());
  if (ui_.displayOn()) {
    M5Cardputer.Display.setBrightness(settings_.brightness());
  }
}

void App::openSettings() {
  navigation_.show(Screen::Settings);
}

void App::closeSettings() {
  // Settings changes request a save before this method runs.
  applySettings();
  navigation_.back();
}

void App::persistSettings() {
  applySettings();
  saveSettings(true);
}

bool App::updateBookmark(uint32_t nowMs) {
  const char* currentPath = player_.currentPath();
  if (!currentPath || currentPath[0] != '/') return bookmarkCheckpoint_.due(nowMs);

  const PlayerSnapshot player = player_.snapshot();
  const bool trackChanged = std::strcmp(currentPath, settings_.lastPath()) != 0;
  char selectedPath[cfg::kMaxPathLen];
  const RecentEntry* selected = trackChanged ? settings_.recentEntry(recentCursor_) : nullptr;
  if (selected) std::strcpy(selectedPath, selected->path);
  const uint32_t position = player.state == PlayState::Done ? 0 : player.positionMs;
  settings_.setLastPath(currentPath);
  settings_.setLastPositionMs(position);
  if (selected) {
    for (size_t i = 0; i < settings_.recentCount(); ++i) {
      if (RecentList::sameDirectory(settings_.recentEntry(i)->path, selectedPath)) {
        recentCursor_ = i;
        break;
      }
    }
    if (recentCursor_ >= settings_.recentCount()) recentCursor_ = settings_.recentCount() - 1;
  }
  return bookmarkCheckpoint_.update(nowMs, player.state, position, trackChanged);
}

bool App::saveSettings(bool showError) {
  updateBookmark(millis());
  const bool saved = browser_.sdOk() && settings_.save();
  const uint32_t now = millis();
  bookmarkCheckpoint_.attempted(now, saved);
  if (saved) {
    browserLocationDirty_ = false;
    browserLocationFailures_ = 0;
  } else {
    browserLocationChangedAtMs_ = now;
    if (browserLocationFailures_ < 8) ++browserLocationFailures_;
    if (showError) ui_.showToast("Save fail (SD?)", now);
  }
  return saved;
}

void App::rememberBrowserLocation() {
  settings_.setBrowserLocation(browser_.location());
  browserLocationDirty_ = true;
  browserLocationChangedAtMs_ = millis();
  browserLocationFailures_ = 0;
}

void App::flushBrowserLocation(bool showError) {
  if (!browserLocationDirty_) return;
  saveSettings(showError);
}

void App::restoreBrowserLocation() {
  if (!browser_.restoreLocation(settings_.browserLocation())) {
    Serial.println("[app] browser location unavailable — root");
  }
}

void App::resumeLastTrack() {
  if (!browser_.sdOk()) return;

  const char* last = settings_.lastPath();
  if (!last || last[0] != '/' || !storage::exists(last)) {
    if (last && last[0] == '/') {
      Serial.printf("[app] last track missing: %s\n", last);
    }
    return;
  }

  Serial.printf("[app] resume last: %s\n", last);
  if (player_.open(last, settings_.lastPositionMs(), true)) {
    navigation_.show(Screen::Playing);
  }
}

void App::noteActivity(uint32_t nowMs) {
  lastActivityMs_ = nowMs;
  idleTimeout_.reset(nowMs);
  if (!ui_.displayOn()) {
    ui_.setDisplayOn(true);
    M5Cardputer.Display.setBrightness(settings_.brightness());
  }
}

void App::updateDisplayPower(uint32_t nowMs) {
  if (!ui_.displayOn()) return;
  const uint32_t timeout = settings_.displayTimeoutMs();
  if (timeout == 0) return;  // 0 disables the timeout
  if ((nowMs - lastActivityMs_) >= timeout) {
    Serial.println("[app] display off (timeout)");
    ui_.setDisplayOn(false);
  }
}

void App::updateIdlePower(uint32_t nowMs, PlayState state) {
  if (!idleTimeout_.expired(nowMs, settings_.idleTimeoutMs(),
                            state == PlayState::Playing)) return;

  if (!saveSettings(true)) {
    noteActivity(millis());
    return;
  }
  player_.stop();
  audio_.end();
  storage::end();
  Serial.println("[app] idle off (deep sleep)");
  Serial.flush();
  M5.Power.powerOff();
}

void App::loop() {
  const uint32_t now = millis();
  M5Cardputer.update();
  // Record completion before service() can replace the finished track.
  if (updateBookmark(millis())) saveSettings(true);
  player_.service();

  Action a = input_.poll(navigation_.screen());
  if (a != Action::None) {
    noteActivity(now);
    if (a != Action::ToggleLock) handle(a);
  }

  char errBuf[48];
  if (player_.takeError(errBuf, sizeof(errBuf))) {
    noteActivity(now);
    ui_.showToast(errBuf, now);
    if (player_.snapshot().state == PlayState::Error) {
      if (navigation_.screen() == Screen::Browse || navigation_.screen() == Screen::Playing) {
        navigation_.show(Screen::Browse);
      }
    }
  }
  if (updateBookmark(millis())) saveSettings(true);


  if (browserLocationDirty_) {
    const uint32_t delayMs =
        cfg::kBrowserLocationSaveDelayMs * (1u + browserLocationFailures_);
    if (millis() - browserLocationChangedAtMs_ >= delayMs) flushBrowserLocation(false);
  }

  const PlayerSnapshot player = player_.snapshot();
  ui_.render(navigation_.screen(), viewSnapshot(), player, settings_,
             input_.locked(), now, false, navigation_.selection());

  updateDisplayPower(now);
  updateIdlePower(millis(), player.state);

  delay(10);
}

void App::handle(Action a) {
  const Screen screen = navigation_.screen();
  if (a == Action::Views) {
    if (screen == Screen::Browse) {
      rememberBrowserLocation();
      flushBrowserLocation(true);
    }
    navigation_.togglePicker();
    return;
  }
  if (screen == Screen::Views) {
    if (a == Action::VolUp || a == Action::Down) navigation_.movePicker(1);
    else if (a == Action::VolDown || a == Action::Up) navigation_.movePicker(-1);
    else if (a == Action::Back) navigation_.back();
    else if (a == Action::Enter || a == Action::Space) {
      if (navigation_.selection() == Screen::Playing && player_.currentPath()[0] != '/') {
        ui_.showToast("Nothing playing", millis());
      } else {
        navigation_.acceptPicker();
      }
    }
    return;
  }
  if (a == Action::System) {
    if (screen == Screen::Browse) {
      rememberBrowserLocation();
      flushBrowserLocation(true);
    }
    navigation_.toggle(Screen::System);
    return;
  }
  if (screen == Screen::System) {
    if (a == Action::Back) navigation_.back();
    return;
  }
  if (a == Action::Settings && screen != Screen::Settings) {
    if (screen == Screen::Browse) {
      rememberBrowserLocation();
      flushBrowserLocation(true);
    }
    openSettings();
    return;
  }
  if (a == Action::TogglePlayer && screen != Screen::Settings) {
    if (screen == Screen::Playing) {
      navigation_.show(Screen::Browse);
    } else if (player_.currentPath()[0] == '/') {
      if (screen == Screen::Browse) {
        rememberBrowserLocation();
        flushBrowserLocation(true);
      }
      navigation_.show(Screen::Playing);
    } else {
      ui_.showToast("Nothing playing", millis());
    }
    return;
  }
  if (a == Action::Recent && screen != Screen::Settings) {
    if (screen == Screen::Browse) {
      rememberBrowserLocation();
      flushBrowserLocation(true);
    }
    navigation_.toggle(Screen::Recent);
    if (recentCursor_ >= settings_.recentCount()) recentCursor_ = 0;
    return;
  }
  switch (screen) {
    case Screen::Browse: handleBrowse(a); break;
    case Screen::Playing: handlePlaying(a); break;
    case Screen::Settings: handleSettings(a); break;
    case Screen::Recent: handleRecent(a); break;
    case Screen::System:
    case Screen::Views: break;
  }
}

void App::handleBrowse(Action a) {
  switch (a) {
    case Action::Up:
      browser_.moveCursor(-1);
      break;
    case Action::Down:
      browser_.moveCursor(1);
      break;
    case Action::Enter: {
      if (!browser_.sdOk()) {
        Serial.println("[app] SD retry");
        player_.clearTrack();
        bookmarkCheckpoint_ = {};
        if (browser_.remount()) {
          settings_.load();
          applySettings();
          restoreBrowserLocation();
        }
        break;
      }
      if (browser_.count() == 0) break;
      const DirEntry& e = browser_.entries()[browser_.cursor()];
      if (e.kind == EntryKind::Dir) {
        browser_.enter(e.name);
      } else {
        playSelection();
      }
      break;
    }
    case Action::Space: {
      if (!browser_.sdOk() || browser_.count() == 0) break;
      const DirEntry& e = browser_.entries()[browser_.cursor()];
      if (e.kind != EntryKind::Dir) {
        playSelection();
      }
      break;
    }
    case Action::Back:
      browser_.up();
      break;
    default:
      break;
  }

  // A successful file selection switches to the Playing screen.
  // playSelection() records the browser location before it starts playback.
  if (navigation_.screen() == Screen::Browse &&
      (a == Action::Up || a == Action::Down || a == Action::Enter ||
       a == Action::Space || a == Action::Back)) {
    rememberBrowserLocation();
  }
}

void App::handlePlaying(Action a) {
  switch (a) {
    case Action::Space:
      player_.togglePause();
      break;
    case Action::VolUp:
      player_.adjustVolume(cfg::kVolumeStepPercent);
      settings_.setVolumePercent(player_.volumePercent());
      persistSettings();
      break;
    case Action::VolDown:
      player_.adjustVolume(-cfg::kVolumeStepPercent);
      settings_.setVolumePercent(player_.volumePercent());
      persistSettings();
      break;
    case Action::SeekFwd:
      player_.seekRelative(cfg::kSeekStepSeconds);
      break;
    case Action::SeekBack:
      player_.seekRelative(-cfg::kSeekStepSeconds);
      break;
    case Action::NextTrack:
      updateBookmark(millis());
      if (!player_.nextTrack()) {
        ui_.showToast("Last track", millis());
      }
      break;
    case Action::PrevTrack:
      updateBookmark(millis());
      player_.prevTrack();
      break;
    case Action::Back:
      navigation_.show(Screen::Browse);
      break;
    default:
      break;
  }
}

void App::handleSettings(Action a) {
  bool changed = false;
  switch (a) {
    case Action::Up:
      settings_.moveCursor(-1);
      break;
    case Action::Down:
      settings_.moveCursor(1);
      break;
    case Action::VolUp:
    case Action::SeekFwd:
      switch (settings_.cursor()) {
        case 0: settings_.cycleTheme(+1); changed = true; break;
        case 1:
          settings_.adjustVolume(+cfg::kVolumeStepPercent);
          player_.setVolumePercent(settings_.volumePercent());
          changed = true;
          break;
        case 2:
          settings_.adjustBrightness(+15);
          ui_.setBrightness(settings_.brightness());
          M5Cardputer.Display.setBrightness(settings_.brightness());
          changed = true;
          break;
        case 3: settings_.cycleDisplayTimeout(); changed = true; break;
        case 4:
          settings_.toggleAutoNext();
          player_.setAutoNext(settings_.autoNext());
          changed = true;
          break;
        case 5: settings_.cycleIdleTimeout(+1); changed = true; break;
        default: break;
      }
      break;
    case Action::VolDown:
    case Action::SeekBack:
      switch (settings_.cursor()) {
        case 0: settings_.cycleTheme(-1); changed = true; break;
        case 1:
          settings_.adjustVolume(-cfg::kVolumeStepPercent);
          player_.setVolumePercent(settings_.volumePercent());
          changed = true;
          break;
        case 2:
          settings_.adjustBrightness(-15);
          ui_.setBrightness(settings_.brightness());
          M5Cardputer.Display.setBrightness(settings_.brightness());
          changed = true;
          break;
        case 3:
          // Four forward steps equal one backward step in the cycle.
          settings_.cycleDisplayTimeout();
          settings_.cycleDisplayTimeout();
          settings_.cycleDisplayTimeout();
          settings_.cycleDisplayTimeout();
          changed = true;
          break;
        case 4:
          settings_.toggleAutoNext();
          player_.setAutoNext(settings_.autoNext());
          changed = true;
          break;
        case 5: settings_.cycleIdleTimeout(-1); changed = true; break;
        default: break;
      }
      break;
    case Action::Enter:
    case Action::Space:
      switch (settings_.cursor()) {
        case 0: settings_.cycleTheme(+1); changed = true; break;
        case 3: settings_.cycleDisplayTimeout(); changed = true; break;
        case 4:
          settings_.toggleAutoNext();
          player_.setAutoNext(settings_.autoNext());
          changed = true;
          break;
        case 5: settings_.cycleIdleTimeout(+1); changed = true; break;
        default: break;
      }
      break;
    case Action::Back:
    case Action::Settings:
      closeSettings();
      break;
    default:
      break;
  }
  if (changed) {
    persistSettings();
  }
}

void App::playSelection() {
  char absPath[cfg::kMaxPathLen];
  const DirEntry& e = browser_.entries()[browser_.cursor()];
  if (!path::join(absPath, sizeof(absPath), browser_.path(), e.name)) return;
  rememberBrowserLocation();
  updateBookmark(millis());
  const uint32_t startPosition = std::strcmp(absPath, settings_.lastPath()) == 0
                                     ? settings_.lastPositionMs() : 0;
  Serial.printf("[app] play %s\n", absPath);
  if (player_.open(absPath, startPosition)) {
    flushBrowserLocation(true);
    navigation_.show(Screen::Playing);
  }
}

void App::handleRecent(Action a) {
  const size_t n = settings_.recentCount();
  switch (a) {
    case Action::Up:
      if (n > 0 && recentCursor_ > 0) --recentCursor_;
      break;
    case Action::Down:
      if (n > 0 && recentCursor_ + 1 < n) ++recentCursor_;
      break;
    case Action::Enter:
    case Action::Space:
      playRecent();
      break;
    case Action::Back:
      navigation_.back();
      break;
    default:
      break;
  }
}

void App::playRecent() {
  const RecentEntry* e = settings_.recentEntry(recentCursor_);
  if (!e) return;
  char path[cfg::kMaxPathLen];
  std::strncpy(path, e->path, sizeof(path) - 1);
  path[sizeof(path) - 1] = '\0';
  const uint32_t startPosition = e->positionMs;

  const FileStatus status = browser_.fileStatus(path);
  if (status == FileStatus::Unsupported) {
    ui_.showToast("Unsupported path", millis());
    return;
  }
  if (status == FileStatus::Unavailable) {
    ui_.showToast("No SD card", millis());
    return;
  }
  if (status == FileStatus::Missing) {
    ui_.showToast("Missing", millis());
    if (std::strcmp(player_.currentPath(), path) == 0) player_.clearTrack();
    settings_.removeRecent(recentCursor_);
    if (recentCursor_ >= settings_.recentCount() && recentCursor_ > 0) {
      --recentCursor_;
    }
    saveSettings(true);
    return;
  }

  updateBookmark(millis());
  Serial.printf("[app] recent %s\n", path);
  if (player_.open(path, startPosition)) {
    if (browser_.revealPlayedFile(path)) rememberBrowserLocation();
    saveSettings(true);
    navigation_.show(Screen::Playing);
  }
}

BrowseSnapshot App::viewSnapshot() {
  return navigation_.screen() == Screen::Recent ? recentSnapshot() : browser_.snapshot();
}

BrowseSnapshot App::recentSnapshot() {
  const size_t n = settings_.recentCount();
  BrowserHistory::clampPosition(n, cfg::kRecentVisibleRows, &recentCursor_, &recentScroll_);
  for (size_t i = 0; i < n; ++i) {
    const RecentEntry* e = settings_.recentEntry(i);
    recentEntries_[i] = {};
    if (!e) continue;
    std::strcpy(recentEntries_[i].name, e->path);
    recentEntries_[i].kind = path::kindFromName(e->path);
  }
  BrowseSnapshot b{};
  std::strncpy(b.path, "Recent", sizeof(b.path) - 1);
  b.entries = recentEntries_;
  b.count = n;
  b.cursor = recentCursor_;
  b.scroll = recentScroll_;
  b.truncated = false;
  b.sdOk = browser_.sdOk();
  return b;
}

