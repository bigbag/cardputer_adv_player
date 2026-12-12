#include "settings.hpp"
#include "config.hpp"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cctype>
#include <cerrno>

#include "storage.hpp"
#include <Arduino.h>

// Save settings through a temporary file.
// Create the directory if necessary.
// Write the temporary file and check the exact byte count and final size.
// Rename the current config to the backup before promoting the temporary file.
// A failed promotion restores the backup, so a complete config always survives.
// Load the canonical config, else the backup, else the legacy root file.
static constexpr uint32_t kIdleTimeouts[] = {0, 300000, 1800000, 3600000};

void Settings::applyDefaults() {
  volume_ = cfg::kDefaultVolumePercent;
  brightness_ = cfg::kDisplayBrightness;
  displayTimeoutMs_ = cfg::kDisplayTimeoutMs;
  idleTimeoutMs_ = 0;
  autoNext_ = true;
  themeIndex_ = 0;
  cursor_ = 0;
  lastPath_[0] = '\0';
  lastPositionMs_ = 0;
  browserLocation_ = {};
  recent_.clear();
}


void Settings::setLastPath(const char* absPath) {
  if (!absPath) absPath = "";
  if (std::strcmp(lastPath_, absPath) == 0) return;
  if (std::strlen(absPath) >= cfg::kMaxPathLen) return;
  std::strncpy(lastPath_, absPath, cfg::kMaxPathLen - 1);
  lastPath_[cfg::kMaxPathLen - 1] = '\0';
  lastPositionMs_ = 0;
  if (lastPath_[0] == '/') recent_.touch(lastPath_, 0);
}




void Settings::setLastPositionMs(uint32_t positionMs) {
  lastPositionMs_ = positionMs;
  if (lastPath_[0] == '/') recent_.touch(lastPath_, positionMs);
}


void Settings::syncLastFromRecent() {
  const RecentEntry* e = recent_.entry(0);
  if (!e) {
    lastPath_[0] = '\0';
    lastPositionMs_ = 0;
    return;
  }
  std::strncpy(lastPath_, e->path, cfg::kMaxPathLen - 1);
  lastPath_[cfg::kMaxPathLen - 1] = '\0';
  lastPositionMs_ = e->positionMs;
}

bool Settings::removeRecent(size_t i) {
  if (!recent_.removeAt(i)) return false;
  syncLastFromRecent();
  return true;
}


void Settings::setBrowserLocation(const BrowserLocation& location) {
  if (location.path[0] == '/') {
    std::strncpy(browserLocation_.path, location.path,
                 sizeof(browserLocation_.path) - 1);
  } else {
    browserLocation_.path[0] = '\0';
  }
  browserLocation_.path[sizeof(browserLocation_.path) - 1] = '\0';
  std::strncpy(browserLocation_.item, location.item,
               sizeof(browserLocation_.item) - 1);
  browserLocation_.item[sizeof(browserLocation_.item) - 1] = '\0';
}

void Settings::clamp() {
  if (volume_ < 0) volume_ = 0;
  if (volume_ > 100) volume_ = 100;
  if (brightness_ < 10) brightness_ = 10;
  if (themeIndex_ >= themes::kCount) themeIndex_ = 0;
}

bool Settings::parseLine(const char* line) {
  while (*line && std::isspace(static_cast<unsigned char>(*line))) ++line;
  if (*line == '\0' || *line == '#' || *line == ';') return false;

  const char* eq = std::strchr(line, '=');
  if (!eq) return false;

  char key[24];
  // Paths need space for kMaxPathLen bytes. Other values are short.
  char val[cfg::kMaxPathLen];
  size_t klen = static_cast<size_t>(eq - line);
  while (klen > 0 && std::isspace(static_cast<unsigned char>(line[klen - 1]))) --klen;
  if (klen == 0 || klen >= sizeof(key)) return false;
  std::memcpy(key, line, klen);
  key[klen] = '\0';

  for (char* p = key; *p; ++p) {
    *p = static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
  }

  const bool preserveValue = std::strcmp(key, "browser_item") == 0;
  const char* v = eq + 1;
  if (!preserveValue) {
    while (*v && std::isspace(static_cast<unsigned char>(*v))) ++v;
  }
  size_t vlen = std::strlen(v);
  if (!preserveValue) {
    while (vlen > 0 && std::isspace(static_cast<unsigned char>(v[vlen - 1]))) --vlen;
  }
  const bool pathTooLong = vlen >= cfg::kMaxPathLen;
  if (vlen >= sizeof(val)) vlen = sizeof(val) - 1;
  std::memcpy(val, v, vlen);
  val[vlen] = '\0';

  if (std::strcmp(key, "volume") == 0 || std::strcmp(key, "vol") == 0) {
    volume_ = std::atoi(val);
  } else if (std::strcmp(key, "brightness") == 0 || std::strcmp(key, "bright") == 0) {
    int b = std::atoi(val);
    if (b < 0) b = 0;
    if (b > 255) b = 255;
    brightness_ = static_cast<uint8_t>(b);
  } else if (std::strcmp(key, "timeout") == 0 || std::strcmp(key, "timeout_ms") == 0) {
    char* end = nullptr;
    errno = 0;
    const unsigned long timeout = std::strtoul(val, &end, 10);
    if (errno == 0 && std::isdigit(static_cast<unsigned char>(val[0])) &&
        end != val && *end == '\0' && timeout <= 0xFFFFFFFFul) {
      displayTimeoutMs_ = static_cast<uint32_t>(timeout);
    }
  } else if (std::strcmp(key, "idle_timeout_ms") == 0) {
    char* end = nullptr;
    errno = 0;
    const unsigned long timeout = std::strtoul(val, &end, 10);
    idleTimeoutMs_ = 0;
    if (errno == 0 && std::isdigit(static_cast<unsigned char>(val[0])) &&
        end != val && *end == '\0') {
      for (uint32_t option : kIdleTimeouts) {
        if (timeout == option) idleTimeoutMs_ = option;
      }
    }
  } else if (std::strcmp(key, "autonext") == 0) {
    autoNext_ = (std::strcmp(val, "1") == 0 || std::strcmp(val, "true") == 0 ||
                 std::strcmp(val, "on") == 0 || std::strcmp(val, "yes") == 0);
  } else if (std::strcmp(key, "theme") == 0) {
    if (std::isdigit(static_cast<unsigned char>(val[0]))) {
      themeIndex_ = static_cast<size_t>(std::atoi(val));
    } else {
      for (size_t i = 0; i < themes::kCount; ++i) {
        const char* n = themes::name(i);
        bool match = true;
        for (size_t k = 0;; ++k) {
          char a = val[k];
          char b = n[k];
          if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
          if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
          if (a != b) {
            match = false;
            break;
          }
          if (a == '\0') break;
        }
        if (match) {
          themeIndex_ = i;
          break;
        }
      }
    }
  } else if (std::strcmp(key, "last_path") == 0 || std::strcmp(key, "lastpath") == 0) {
    if (pathTooLong) return false;
    if (val[0] == '/') {
      std::strncpy(lastPath_, val, cfg::kMaxPathLen - 1);
      lastPath_[cfg::kMaxPathLen - 1] = '\0';
    } else {
      lastPath_[0] = '\0';
    }
  } else if (std::strcmp(key, "last_position_ms") == 0) {
    char* end = nullptr;
    errno = 0;
    const unsigned long value = std::strtoul(val, &end, 10);
    const bool valid = errno == 0 && end != val && *end == '\0' &&
                       std::isdigit(static_cast<unsigned char>(val[0])) &&
                       value <= 0xFFFFFFFFul;
    if (valid) lastPositionMs_ = static_cast<uint32_t>(value);
  } else if (std::strcmp(key, "browser_path") == 0) {
    if (pathTooLong) return false;
    if (val[0] == '/') {
      std::strncpy(browserLocation_.path, val, sizeof(browserLocation_.path) - 1);
      browserLocation_.path[sizeof(browserLocation_.path) - 1] = '\0';
    } else {
      browserLocation_.path[0] = '\0';
    }
  } else if (std::strncmp(key, "recent_", 7) == 0) {
    char* idxEnd = nullptr;
    errno = 0;
    const unsigned long idx = std::strtoul(key + 7, &idxEnd, 10);
    if (errno != 0 || idxEnd == key + 7 || idx >= cfg::kRecentCount) return false;
    const RecentEntry* existing = recent_.entry(static_cast<size_t>(idx));
    if (std::strcmp(idxEnd, "_path") == 0) {
      if (pathTooLong) return false;
      const uint32_t pos = existing ? existing->positionMs : 0;
      recent_.setSlot(static_cast<size_t>(idx), val[0] == '/' ? val : "", pos);
    } else if (std::strcmp(idxEnd, "_position_ms") == 0) {
      char* end = nullptr;
      errno = 0;
      const unsigned long value = std::strtoul(val, &end, 10);
      const bool valid = errno == 0 && end != val && *end == '\0' &&
                         std::isdigit(static_cast<unsigned char>(val[0])) &&
                         value <= 0xFFFFFFFFul;
      if (valid) {
        const size_t slot = static_cast<size_t>(idx);
        if (existing) {
          recent_.setPosition(slot, static_cast<uint32_t>(value));
        } else {
          recent_.setSlot(slot, "", static_cast<uint32_t>(value));
        }
      }
    } else {
      return false;
    }
  } else if (std::strcmp(key, "browser_item") == 0) {
    std::strncpy(browserLocation_.item, val, sizeof(browserLocation_.item) - 1);
    browserLocation_.item[sizeof(browserLocation_.item) - 1] = '\0';
  } else {
    return false;
  }


  return true;
}

void Settings::load() {
  applyDefaults();

  storage::File f;
  const char* path = nullptr;
  const char* candidates[] = {kConfigPath, kConfigBackupPath, kConfigLegacyPath};
  for (const char* candidate : candidates) {
    if (!f.open(candidate) || f.isDirectory()) {
      if (storage::status(candidate) == storage::Status::Missing) continue;
      Serial.printf("[cfg] open read failed %s\n", candidate);
      return;
    }
    // SdFat can leave an empty destination after a failed rename.
    if (f.size()) {
      path = candidate;
      break;
    }
    if (!f.close()) return;
  }
  if (!path) {
    Serial.println("[cfg] no saved config — defaults");
    return;
  }

  char line[cfg::kMaxPathLen + 24];
  size_t n = 0;
  int parsed = 0;
  while (f.available()) {
    int c = f.read();
    if (c < 0) break;
    if (c == '\r') continue;
    if (c == '\n' || n + 1 >= sizeof(line)) {
      line[n] = '\0';
      if (n > 0 && parseLine(line)) ++parsed;
      n = 0;
      if (c != '\n') {
        while (f.available()) {
          int d = f.read();
          if (d == '\n' || d < 0) break;
        }
      }
      continue;
    }
    line[n++] = static_cast<char>(c);
  }
  if (n > 0) {
    line[n] = '\0';
    if (parseLine(line)) ++parsed;
  }
  f.close();
  clamp();
  recent_.compact();
  if (lastPath_[0] == '/') {
    recent_.touch(lastPath_, lastPositionMs_);
  } else if (recent_.size() > 0) {
    syncLastFromRecent();
  }



  Serial.printf("[cfg] loaded %s (%d keys) vol=%d bright=%u timeout=%lu theme=%s autonext=%d\n",
                path, parsed, volume_, brightness_,
                static_cast<unsigned long>(displayTimeoutMs_),
                themes::name(themeIndex_), autoNext_ ? 1 : 0);

  // Remove the legacy file only after the new config is complete on the card.
  // A failed save keeps it for the next boot.
  if (path == kConfigLegacyPath) {
    if (save()) {
      storage::remove(kConfigLegacyPath);
    } else {
      Serial.println("[cfg] migration save failed — keeping /asvmp3.cfg");
    }
  }
}

static bool prepareConfig(bool& hasMain) {
  hasMain = false;
  storage::File main;
  if (!main.open(Settings::kConfigPath)) {
    return storage::status(Settings::kConfigPath) == storage::Status::Missing;
  }
  if (main.isDirectory() || (!main.size() && main.firstCluster())) return false;
  hasMain = main.size() != 0;
  if (!main.close()) return false;
  return hasMain || storage::remove(Settings::kConfigPath);
}

// An interrupted rename can leave two names for the same cluster chain.
static bool safeToDiscard(const char* path) {
  storage::File other;
  if (!other.open(path) || other.isDirectory()) return false;
  const uint32_t cluster = other.firstCluster();
  if (!other.close()) return false;
  if (!cluster) return true;
  storage::File main;
  if (!main.open(Settings::kConfigPath)) {
    return storage::status(Settings::kConfigPath) == storage::Status::Missing;
  }
  return main.firstCluster() != cluster && main.close();
}

bool Settings::save() {
  clamp();

  // Create the config directory. The browser skips names that start with ".".
  if (!storage::exists(kConfigDir)) {
    if (!storage::mkdir(kConfigDir)) {
      Serial.printf("[cfg] SAVE FAIL mkdir %s\n", kConfigDir);
      return false;
    }
    Serial.printf("[cfg] created %s\n", kConfigDir);
  }

  // Write the temporary file before replacing the config file.
  const auto tmp = storage::status(kConfigTmpPath);
  if (tmp != storage::Status::Missing &&
      (tmp != storage::Status::Present || !safeToDiscard(kConfigTmpPath))) return false;

  storage::File f;
  if (!f.open(kConfigTmpPath, storage::Mode::Write)) {
    Serial.printf("[cfg] SAVE FAIL open %s\n", kConfigTmpPath);
    return false;
  }

  // Track the exact byte count to detect an incomplete write.
  size_t written = 0;
  size_t expected = 0;
  auto wr = [&](const char* s) {
    const size_t n = std::strlen(s);
    expected += n;
    const size_t w = f.write(reinterpret_cast<const uint8_t*>(s), n);
    written += w;
    return w == n;
  };

  char line[cfg::kMaxPathLen + 24];
  bool ok = true;
  ok = ok && wr("# asvmp3 settings\n");
  std::snprintf(line, sizeof(line), "volume=%d\n", volume_);
  ok = ok && wr(line);
  std::snprintf(line, sizeof(line), "brightness=%u\n", static_cast<unsigned>(brightness_));
  ok = ok && wr(line);
  std::snprintf(line, sizeof(line), "timeout_ms=%lu\n",
                static_cast<unsigned long>(displayTimeoutMs_));
  ok = ok && wr(line);
  std::snprintf(line, sizeof(line), "idle_timeout_ms=%lu\n",
                static_cast<unsigned long>(idleTimeoutMs_));
  ok = ok && wr(line);
  std::snprintf(line, sizeof(line), "theme=%s\n", themes::name(themeIndex_));
  ok = ok && wr(line);
  std::snprintf(line, sizeof(line), "autonext=%s\n", autoNext_ ? "on" : "off");
  ok = ok && wr(line);
  std::snprintf(line, sizeof(line), "last_path=%s\n", lastPath_);
  ok = ok && wr(line);
  std::snprintf(line, sizeof(line), "last_position_ms=%lu\n",
                static_cast<unsigned long>(lastPositionMs_));
  ok = ok && wr(line);
  std::snprintf(line, sizeof(line), "browser_path=%s\n", browserLocation_.path);
  ok = ok && wr(line);
  std::snprintf(line, sizeof(line), "browser_item=%s\n", browserLocation_.item);
  ok = ok && wr(line);
  for (size_t i = 0; i < recent_.size(); ++i) {
    const RecentEntry* e = recent_.entry(i);
    if (!e) break;
    std::snprintf(line, sizeof(line), "recent_%u_path=%s\n",
                  static_cast<unsigned>(i), e->path);
    ok = ok && wr(line);
    std::snprintf(line, sizeof(line), "recent_%u_position_ms=%lu\n",
                  static_cast<unsigned>(i), static_cast<unsigned long>(e->positionMs));
    ok = ok && wr(line);
  }


  const bool synced = f.sync();
  const uint64_t sz = f.size();
  const bool closed = f.close();

  // Exact counts and final size prove the temporary file is complete.
  if (!ok || !synced || !closed || written != expected || sz != expected) {
    Serial.printf("[cfg] SAVE FAIL incomplete temporary file %u/%u — discard tmp\n",
                  static_cast<unsigned>(sz), static_cast<unsigned>(expected));
    storage::remove(kConfigTmpPath);
    return false;
  }

  // Keep the current config as the recovery backup while promoting the new one.
  bool hadMain;
  if (!prepareConfig(hadMain)) {
    storage::remove(kConfigTmpPath);
    return false;
  }
  if (hadMain) {
    const auto backup = storage::status(kConfigBackupPath);
    if (backup != storage::Status::Missing &&
        (backup != storage::Status::Present || !safeToDiscard(kConfigBackupPath) ||
         !storage::remove(kConfigBackupPath))) {
      storage::remove(kConfigTmpPath);
      return false;
    }
    if (!storage::rename(kConfigPath, kConfigBackupPath)) {
      Serial.printf("[cfg] SAVE FAIL backup rename %s\n", kConfigPath);
      storage::remove(kConfigTmpPath);
      return false;
    }
  }
  if (!storage::rename(kConfigTmpPath, kConfigPath)) {
    bool hasDestination;
    if (!prepareConfig(hasDestination) || hasDestination) {
      Serial.println("[cfg] SAVE FAIL promotion — keeping backup");
      return false;
    }
    storage::remove(kConfigTmpPath);
    if (hadMain && !storage::rename(kConfigBackupPath, kConfigPath)) {
      Serial.println("[cfg] SAVE FAIL restore — keeping backup");
    }
    return false;
  }
  if (storage::exists(kConfigBackupPath)) storage::remove(kConfigBackupPath);

  Serial.printf("[cfg] saved %s vol=%d bright=%u timeout=%lu theme=%s autonext=%s (%u bytes)\n",
                kConfigPath, volume_, static_cast<unsigned>(brightness_),
                static_cast<unsigned long>(displayTimeoutMs_),
                themes::name(themeIndex_), autoNext_ ? "on" : "off",
                static_cast<unsigned>(sz));
  return true;
}

SettingsSnapshot Settings::snapshot() const {
  SettingsSnapshot s{};
  s.volumePercent = volume_;
  s.brightness = brightness_;
  s.displayTimeoutMs = displayTimeoutMs_;
  s.idleTimeoutMs = idleTimeoutMs_;
  s.autoNext = autoNext_;
  s.themeIndex = themeIndex_;
  s.cursor = cursor_;
  return s;
}

void Settings::setVolumePercent(int v) {
  if (v < 0) v = 0;
  if (v > 100) v = 100;
  volume_ = v;
}

void Settings::adjustVolume(int delta) { setVolumePercent(volume_ + delta); }

void Settings::setBrightness(uint8_t b) { brightness_ = b; }

void Settings::adjustBrightness(int delta) {
  int v = static_cast<int>(brightness_) + delta;
  if (v < 10) v = 10;
  if (v > 255) v = 255;
  brightness_ = static_cast<uint8_t>(v);
}

void Settings::cycleDisplayTimeout() {
  if (displayTimeoutMs_ == 5000) {
    displayTimeoutMs_ = 10000;
  } else if (displayTimeoutMs_ == 10000) {
    displayTimeoutMs_ = 30000;
  } else if (displayTimeoutMs_ == 30000) {
    displayTimeoutMs_ = 60000;
  } else if (displayTimeoutMs_ == 60000) {
    displayTimeoutMs_ = 0;
  } else {
    displayTimeoutMs_ = 5000;
  }
}

void Settings::cycleIdleTimeout(int delta) {
  constexpr int count = sizeof(kIdleTimeouts) / sizeof(kIdleTimeouts[0]);
  int index = 0;
  while (index < count - 1 && kIdleTimeouts[index] != idleTimeoutMs_) ++index;
  index = (index + (delta < 0 ? count - 1 : 1)) % count;
  idleTimeoutMs_ = kIdleTimeouts[index];
}

void Settings::setAutoNext(bool on) { autoNext_ = on; }
void Settings::toggleAutoNext() { autoNext_ = !autoNext_; }

void Settings::setThemeIndex(size_t i) {
  if (i >= themes::kCount) i = 0;
  themeIndex_ = i;
}

void Settings::cycleTheme(int delta) {
  int i = static_cast<int>(themeIndex_) + delta;
  while (i < 0) i += static_cast<int>(themes::kCount);
  while (i >= static_cast<int>(themes::kCount)) i -= static_cast<int>(themes::kCount);
  themeIndex_ = static_cast<size_t>(i);
}

void Settings::moveCursor(int delta) {
  int c = static_cast<int>(cursor_) + delta;
  if (c < 0) c = static_cast<int>(kCount) - 1;
  if (c >= static_cast<int>(kCount)) c = 0;
  cursor_ = static_cast<size_t>(c);
}

const char* Settings::label(size_t index) const {
  switch (index) {
    case 0: return "Theme";
    case 1: return "Volume";
    case 2: return "Brightness";
    case 3: return "Scr timeout";
    case 4: return "Auto-next";
    case 5: return "Idle off";
    default: return "?";
  }
}

void Settings::formatValue(size_t index, char* buf, size_t cap) const {
  if (!buf || cap == 0) return;
  switch (index) {
    case 0:
      snprintf(buf, cap, "%s", themes::name(themeIndex_));
      break;
    case 1:
      snprintf(buf, cap, "%d%%", volume_);
      break;
    case 2:
      snprintf(buf, cap, "%d%%",
               static_cast<int>((static_cast<int>(brightness_) * 100 + 127) / 255));
      break;
    case 3:
      if (displayTimeoutMs_ == 0) {
        snprintf(buf, cap, "never");
      } else {
        snprintf(buf, cap, "%lus", static_cast<unsigned long>(displayTimeoutMs_ / 1000));
      }
      break;
    case 4:
      snprintf(buf, cap, "%s", autoNext_ ? "ON" : "OFF");
      break;
    case 5:
      if (idleTimeoutMs_ == 0) {
        snprintf(buf, cap, "never");
      } else {
        snprintf(buf, cap, "%lum", static_cast<unsigned long>(idleTimeoutMs_ / 60000));
      }
      break;
    default:
      buf[0] = '\0';
      break;
  }
}
