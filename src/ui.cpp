#include "ui.hpp"
#include "config.hpp"
#include "path_utils.hpp"
#include "view_navigation.hpp"
#include <M5Cardputer.h>
#include <esp_timer.h>
#include <cstdio>
#include <cstring>

static constexpr int kTextLineHeight = 16;
static uint16_t textPixels[cfg::kScreenW * kTextLineHeight];
static M5Canvas textCanvas;

static void drawFileText(char* text, int x, int y, int right = cfg::kScreenW - 2,
                         bool tail = false) {
  auto& d = M5Cardputer.Display;
  const int width = right - x;
  if (d.textWidth(text) > width) {
    const int available = width - d.textWidth("...");
    if (tail) {
      size_t start = 0;
      do {
        ++start;
        while ((static_cast<unsigned char>(text[start]) & 0xc0) == 0x80) ++start;
      } while (d.textWidth(text + start) > available);
      std::memmove(text + 3, text + start, std::strlen(text + start) + 1);
      std::memcpy(text, "...", 3);
    } else {
      const int end = d.textLength(text, available + 1);
      std::strcpy(text + end, "...");
    }
  }
  d.drawString(text, x, y);
}

static bool toastDeadlineReached(uint32_t nowMs, uint32_t expiresAtMs) {
  return expiresAtMs != 0 &&
         static_cast<int32_t>(nowMs - expiresAtMs) >= 0;
}

void Ui::begin() {
  applyTheme(themes::get(0));
  auto& d = M5Cardputer.Display;
  d.setRotation(1);
  d.setBrightness(cfg::kDisplayBrightness);
  d.fillScreen(theme_.bg);
  d.setTextSize(1);
  d.setFont(&fonts::efontJA_16);
  d.setAttribute(lgfx::attribute_t::utf8_switch, true);
  textCanvas.setBuffer(textPixels, cfg::kScreenW, kTextLineHeight, 16);
  textCanvas.setTextSize(1);
  textCanvas.setFont(&fonts::efontJA_16);
  textCanvas.setAttribute(lgfx::attribute_t::utf8_switch, true);
  hasLastBrowse_ = false;
  hasLastPlayer_ = false;
  hasLastSettings_ = false;
  battery_ = {};
  displayOn_ = true;
  lastHint_[0] = '\0';
}

void Ui::applyTheme(const Theme& t) {
  theme_ = t;
}

void Ui::setBrightness(uint8_t b) {
  if (displayOn_) {
    M5Cardputer.Display.setBrightness(b);
  }
}

void Ui::setDisplayOn(bool on) {
  if (on == displayOn_) return;
  displayOn_ = on;
  auto& d = M5Cardputer.Display;
  if (on) {
    // App restores the brightness through setBrightness after wake.
    hasLastBrowse_ = false;
    hasLastPlayer_ = false;
    hasLastSettings_ = false;
    battery_ = {};
    wakeRedraw_ = true;
  } else {
    d.setBrightness(0);
  }
}

void Ui::showToast(const char* text, uint32_t nowMs) {
  strncpy(toast_.text, text, sizeof(toast_.text) - 1);
  toast_.text[sizeof(toast_.text) - 1] = '\0';
  toast_.expiresAtMs = nowMs + cfg::kToastMs;
  if (toast_.expiresAtMs == 0) toast_.expiresAtMs = 1;
}

bool Ui::browseChanged(const BrowseSnapshot& b) const {
  if (!hasLastBrowse_) return true;
  if (b.sdOk != lastSdOk_) return true;
  if (b.count != lastCount_) return true;
  if (b.cursor != lastCursor_) return true;
  if (b.scroll != lastScroll_) return true;
  if (b.truncated != lastTruncated_) return true;
  if (std::strcmp(b.path, lastPath_) != 0) return true;
  if (b.entries) {
    for (size_t i = 0; i < b.count; ++i) {
      if (b.entries[i].kind != lastEntries_[i].kind) return true;
      if (std::strcmp(b.entries[i].name, lastEntries_[i].name) != 0) return true;
    }
  }
  return false;
}

bool Ui::playerChromeChanged(const PlayerSnapshot& p) const {
  if (!hasLastPlayer_) return true;
  if (p.state != lastPlayer_.state) return true;
  if (p.volumePercent != lastPlayer_.volumePercent) return true;
  if (std::strcmp(p.path, lastPlayer_.path) != 0) return true;
  return false;
}

bool Ui::playerChanged(const PlayerSnapshot& p) const {
  if (playerChromeChanged(p)) return true;
  if ((p.positionMs / 1000) != (lastPlayer_.positionMs / 1000)) return true;
  if ((p.durationMs / 1000) != (lastPlayer_.durationMs / 1000)) return true;
  if (p.durationEstimated != lastPlayer_.durationEstimated) return true;
  return false;
}

bool Ui::settingsChanged(const Settings& s) const {
  if (!hasLastSettings_) return true;
  SettingsSnapshot cur = s.snapshot();
  return cur.volumePercent != lastSettings_.volumePercent ||
         cur.brightness != lastSettings_.brightness ||
         cur.displayTimeoutMs != lastSettings_.displayTimeoutMs ||
         cur.idleTimeoutMs != lastSettings_.idleTimeoutMs ||
         cur.autoNext != lastSettings_.autoNext ||
         cur.themeIndex != lastSettings_.themeIndex ||
         cur.cursor != lastSettings_.cursor;
}

void Ui::rememberBrowse(const BrowseSnapshot& b) {
  lastSdOk_ = b.sdOk;
  lastCount_ = b.count;
  lastCursor_ = b.cursor;
  lastScroll_ = b.scroll;
  lastTruncated_ = b.truncated;
  std::strncpy(lastPath_, b.path, cfg::kMaxPathLen - 1);
  lastPath_[cfg::kMaxPathLen - 1] = '\0';
  if (b.entries) {
    for (size_t i = 0; i < b.count && i < cfg::kMaxDirEntries; ++i) {
      lastEntries_[i] = b.entries[i];
    }
  }
  hasLastBrowse_ = true;
}

void Ui::rememberPlayer(const PlayerSnapshot& p) {
  lastPlayer_ = p;
  hasLastPlayer_ = true;
}

void Ui::rememberSettings(const Settings& s) {
  lastSettings_ = s.snapshot();
  hasLastSettings_ = true;
}

bool Ui::recentTimesChanged(const Settings& s) const {
  return s.recentTimesDiffer(lastRecentPos_, lastRecentCount_);
}

void Ui::rememberRecentTimes(const Settings& s) {
  lastRecentCount_ = s.recentCount();
  for (size_t i = 0; i < lastRecentCount_ && i < cfg::kRecentCount; ++i) {
    const RecentEntry* e = s.recentEntry(i);
    lastRecentPos_[i] = e ? e->positionMs : 0;
  }
}



bool Ui::render(Screen screen,
                const BrowseSnapshot& browse,
                const PlayerSnapshot& player,
                const Settings& settings,
                bool locked,
                uint32_t nowMs,
                bool force,
                Screen selectedView) {
  if (!displayOn_) {
    if (toastDeadlineReached(nowMs, toast_.expiresAtMs)) {
      toast_.expiresAtMs = 0;
      lastToastExp_ = 0;
    }
    return false;
  }
  force = force || wakeRedraw_;
  wakeRedraw_ = false;
  if (locked != locked_) {
    locked_ = locked;
    force = true;
  }
  const int previousBatteryMv = battery_.millivolts();
  const int previousBatteryLevel = battery_.level();
  if (battery_.due(nowMs)) battery_.addSample(nowMs, M5.Power.getBatteryVoltage());
  const bool batteryChanged = battery_.level() != previousBatteryLevel;
  const bool batteryVoltageChanged = battery_.millivolts() != previousBatteryMv;

  const bool themeChanged = theme_.name != settings.theme().name;
  if (themeChanged) applyTheme(settings.theme());
  const bool screenSwitch = screen != lastScreen_;
  bool selectionChanged = screenSwitch || themeChanged || force;
  if (screen == Screen::Browse || screen == Screen::Recent) {
    selectionChanged = selectionChanged || !hasLastBrowse_ || browse.cursor != lastCursor_ ||
        browse.count != lastCount_ || std::strcmp(browse.path, lastPath_) != 0;
    if (!selectionChanged && browse.entries && browse.cursor < browse.count) {
      selectionChanged = std::strcmp(browse.entries[browse.cursor].name,
                                     lastEntries_[lastCursor_].name) != 0;
    }
  } else if (screen == Screen::Playing) {
    selectionChanged = selectionChanged || !hasLastPlayer_ ||
                       std::strcmp(player.path, lastPlayer_.path) != 0;
  }
  if (selectionChanged) {
    textStartedMs_ = nowMs;
    lastScrollDrawMs_ = nowMs;
    scrolling_ = false;
  }
  textTick_ = scrolling_ && nowMs - lastScrollDrawMs_ >= 80;

  const bool toastAppeared = toast_.expiresAtMs != 0 && toast_.expiresAtMs != lastToastExp_;
  const bool toastExpired = lastToastExp_ != 0 &&
      (toast_.expiresAtMs == 0 || toastDeadlineReached(nowMs, toast_.expiresAtMs));
  if (toastDeadlineReached(nowMs, toast_.expiresAtMs)) toast_.expiresAtMs = 0;
  bool dirty = force || themeChanged || screenSwitch || toastAppeared || toastExpired || textTick_;
  bool progressOnly = false;
  if (!dirty) {
    if (screen == Screen::Browse) {
      dirty = browseChanged(browse);
    } else if (screen == Screen::Recent) {
      dirty = browseChanged(browse) || recentTimesChanged(settings);
    } else if (screen == Screen::Playing) {
      dirty = playerChanged(player);
      progressOnly = dirty && !playerChromeChanged(player);
    } else if (screen == Screen::Settings) {
      dirty = settingsChanged(settings);
    } else if (screen == Screen::System) {
      dirty = batteryVoltageChanged || nowMs - lastSystemMs_ >= 1000 ||
              browse.sdOk != lastSdOk_;
    } else if (screen == Screen::Views) {
      dirty = selectedView != lastSelectedView_ ||
              (player.path[0] != '\0') != (lastPlayer_.path[0] != '\0');
    }
  }
  if (!dirty) {
    if (batteryChanged) drawBattery();
    return batteryChanged;
  }
  if (screenSwitch || themeChanged) {
    M5Cardputer.Display.fillScreen(theme_.bg);
    hasLastBrowse_ = false;
    hasLastPlayer_ = false;
    hasLastSettings_ = false;
    lastHint_[0] = '\0';
  }
  lastScreen_ = screen;
  const bool full = force || screenSwitch || themeChanged || toastExpired ||
                    (toastAppeared && lastToastExp_ != 0);
  if (screen == Screen::Browse) {
    drawBrowse(browse, full || !hasLastBrowse_, nowMs);
    rememberBrowse(browse);
  } else if (screen == Screen::Recent) {
    drawRecent(browse, settings, full || !hasLastBrowse_, nowMs);
    rememberBrowse(browse);
    rememberRecentTimes(settings);
  } else if (screen == Screen::Playing) {
    if (progressOnly) drawPlayingProgress(player);
    else drawPlaying(player, full || !hasLastPlayer_, nowMs);
    rememberPlayer(player);
  } else if (screen == Screen::Settings) {
    drawSettings(settings);
    rememberSettings(settings);
  } else if (screen == Screen::System) {
    drawSystem(browse, nowMs, full);
    lastSdOk_ = browse.sdOk;
  } else if (screen == Screen::Views) {
    drawViews(selectedView, player.path[0] != '\0');
    lastSelectedView_ = selectedView;
    rememberPlayer(player);
  }
  if ((!progressOnly && !textTick_) || full || batteryChanged) drawBattery();
  drawToastIfAny(nowMs);
  lastToastExp_ = toast_.expiresAtMs;
  lastScrollDrawMs_ = nowMs;
  return true;
}

void Ui::drawHeader(const char* text, bool path) {
  auto& d = M5Cardputer.Display;
  d.fillRect(0, 0, cfg::kScreenW, cfg::kHeaderH, theme_.bg);
  d.setTextColor(theme_.accent, theme_.bg);
  if (path) {
    char label[cfg::kMaxPathLen + 4];
    std::snprintf(label, sizeof(label), "%s", text);
    drawFileText(label, 4, 1, cfg::kScreenW - cfg::kBatteryWidgetW - 2, true);
  } else {
    d.drawString(text, 4, 1);
  }
}

void Ui::drawSelectedText(char* text, int x, int y, int right, uint16_t fg, uint16_t bg,
                          bool redraw, uint32_t nowMs) {
  auto& d = M5Cardputer.Display;
  const int overflow = d.textWidth(text) - (right - x);
  int offset = 0;
  if (overflow > 0) {
    scrolling_ = true;
    const uint32_t elapsed = nowMs - textStartedMs_;
    if (elapsed >= 1200) {
      const int phase = (((elapsed - 1200) / 80) * 3) % (2 * (overflow + 15));
      if (phase <= overflow) offset = phase;
      else if (phase <= overflow + 15) offset = overflow;
      else {
        offset = 2 * overflow + 15 - phase;
        if (offset < 0) offset = 0;
      }
    }
  }
  if (!redraw && (overflow <= 0 || nowMs - textStartedMs_ < 1200)) return;
  textCanvas.fillSprite(bg);
  textCanvas.setTextColor(fg, bg);
  textCanvas.drawString(text, -offset, 0);
  d.setClipRect(x, y, right - x, d.fontHeight());
  textCanvas.pushSprite(&d, x, y);
  d.waitDMA();
  d.clearClipRect();
}

void Ui::drawBrowse(const BrowseSnapshot& b, bool full, uint32_t nowMs) {
  auto& d = M5Cardputer.Display;
  if (!b.sdOk) {
    if (full || lastSdOk_) {
      d.fillRect(0, 0, cfg::kScreenW, cfg::kScreenH - cfg::kHintBarH, theme_.bg);
      drawHeader("Browse");
      d.setTextColor(theme_.fg, theme_.bg);
      d.drawString("No SD card", 4, cfg::kScreenH / 2 - 10);
      d.drawString("FAT16/FAT32/exFAT", 4, cfg::kScreenH / 2 + 6);
    }
    drawHint("Ent retry  V views");
    return;
  }
  if (full || std::strcmp(b.path, lastPath_) != 0 || !lastSdOk_) {
    char pathBuf[cfg::kMaxPathLen + 4];
    std::snprintf(pathBuf, sizeof(pathBuf), "SD:%s", b.path);
    drawHeader(pathBuf, true);
  }
  const bool listChanged = full || b.scroll != lastScroll_ || b.count != lastCount_ ||
                          std::strcmp(b.path, lastPath_) != 0 || !lastSdOk_;
  for (size_t row = 0; row < static_cast<size_t>(cfg::kMaxVisibleRows); ++row) {
    const size_t i = b.scroll + row;
    const int y = cfg::kHeaderH + row * cfg::kListRowH;
    const bool visible = i < b.count && b.entries;
    const bool selected = visible && i == b.cursor;
    bool changed = listChanged;
    if (!changed && visible) {
      changed = selected != (i == lastCursor_) ||
                b.entries[i].kind != lastEntries_[i].kind ||
                std::strcmp(b.entries[i].name, lastEntries_[i].name) != 0;
    }
    if (!changed && !(selected && textTick_)) continue;
    const uint16_t bg = selected ? theme_.selectBg : theme_.bg;
    if (changed) d.fillRect(0, y, cfg::kScreenW, cfg::kListRowH, bg);
    if (!visible) continue;
    const bool directory = b.entries[i].kind == EntryKind::Dir;
    const uint16_t fg = selected ? theme_.selectFg : (directory ? theme_.accent : theme_.fg);
    d.setTextColor(fg, bg);
    const int right = cfg::kScreenW - (directory ? 14 : 2);
    char name[cfg::kMaxNameLen];
    std::strcpy(name, b.entries[i].name);
    if (selected) drawSelectedText(name, 4, y + 2, right, fg, bg, changed, nowMs);
    else drawFileText(name, 4, y + 2, right);
    if (directory && changed) d.drawString("/", cfg::kScreenW - 10, y + 2);
  }
  if (b.count == 0 && (full || lastCount_ != 0)) {
    d.setTextColor(theme_.fg, theme_.bg);
    d.drawString("Folder is empty", 4, cfg::kHeaderH + 2);
  }
  char hint[40];
  std::snprintf(hint, sizeof(hint), "Ent Open  V Views %u/%u%s",
                static_cast<unsigned>(b.count > 0 ? b.cursor + 1 : 0),
                static_cast<unsigned>(b.count), b.truncated ? "*" : "");
  drawHint(hint);
}

void Ui::drawRecent(const BrowseSnapshot& b, const Settings& s, bool full, uint32_t nowMs) {
  static_assert(cfg::kHeaderH + cfg::kRecentVisibleRows * cfg::kRecentRowH <=
                cfg::kScreenH - cfg::kHintBarH, "Recent rows overlap the hint bar");
  auto& d = M5Cardputer.Display;
  if (full || b.cursor != lastCursor_ || b.count != lastCount_) {
    char header[24];
    std::snprintf(header, sizeof(header), "Recent %u/%u",
                  static_cast<unsigned>(b.count > 0 ? b.cursor + 1 : 0),
                  static_cast<unsigned>(b.count));
    drawHeader(header);
  }
  for (size_t row = 0; row < static_cast<size_t>(cfg::kRecentVisibleRows); ++row) {
    const size_t i = b.scroll + row;
    const int y = cfg::kHeaderH + row * cfg::kRecentRowH;
    const bool visible = i < b.count && b.entries;
    const bool selected = visible && i == b.cursor;
    const RecentEntry* entry = s.recentEntry(i);
    const bool timeChanged = visible && entry && entry->positionMs / 1000 != lastRecentPos_[i] / 1000;
    bool changed = full || b.count != lastCount_ || b.scroll != lastScroll_;
    if (!changed && visible) {
      changed = selected != (i == lastCursor_) ||
                std::strcmp(b.entries[i].name, lastEntries_[i].name) != 0 ||
                (!selected && timeChanged);
    }
    if (!changed && !timeChanged && !(selected && textTick_)) continue;
    const uint16_t bg = selected ? theme_.selectBg : theme_.bg;
    const uint16_t fg = selected ? theme_.selectFg : theme_.fg;
    if (changed) d.fillRect(0, y, cfg::kScreenW, cfg::kRecentRowH, bg);
    if (!visible) continue;
    char name[cfg::kMaxNameLen];
    char directory[cfg::kMaxPathLen];
    path::fileName(name, sizeof(name), b.entries[i].name);
    path::parent(directory, sizeof(directory), b.entries[i].name);
    char time[16]{};
    if (entry) {
      const uint32_t seconds = entry->positionMs / 1000;
      std::snprintf(time, sizeof(time), "%02lu:%02lu",
                    static_cast<unsigned long>(seconds / 60),
                    static_cast<unsigned long>(seconds % 60));
    }
    const int timeX = cfg::kScreenW - 2 - d.textWidth(time);
    const int nameRight = entry ? timeX - 6 : cfg::kScreenW - 2;
    d.setTextColor(fg, bg);
    if (selected) drawSelectedText(name, 4, y, nameRight, fg, bg, changed || timeChanged, nowMs);
    else drawFileText(name, 4, y, nameRight);
    d.setTextColor(selected ? theme_.selectFg : theme_.accent, bg);
    if (entry && (changed || timeChanged)) {
      if (!changed) d.fillRect(nameRight, y, cfg::kScreenW - 2 - nameRight, d.fontHeight(), bg);
      d.drawString(time, timeX, y);
    }
    const int directoryY = y + d.fontHeight();
    if (selected) drawSelectedText(directory, 4, directoryY, cfg::kScreenW - 2, fg, bg, changed, nowMs);
    else drawFileText(directory, 4, directoryY, cfg::kScreenW - 2, true);
  }
  if (b.count == 0 && (full || lastCount_ != 0)) {
    d.setTextColor(theme_.fg, theme_.bg);
    d.drawString("No recent files", 4, cfg::kHeaderH + 2);
  }
  drawHint(b.sdOk ? ";. Move  Ent Play  V Views" : "No SD: V Views > Browse");
}


void Ui::drawPlayingProgress(const PlayerSnapshot& p) {
  auto& d = M5Cardputer.Display;

  d.fillRect(0, 64, cfg::kScreenW, d.fontHeight(), theme_.bg);
  d.setTextColor(theme_.accent, theme_.bg);
  char timeBuf[24];
  if (p.durationMs == 0) {
    uint32_t posSec = p.positionMs / 1000;
    snprintf(timeBuf, sizeof(timeBuf), "%02lu:%02lu / --:--",
             static_cast<unsigned long>(posSec / 60),
             static_cast<unsigned long>(posSec % 60));
  } else {
    uint32_t posSec = p.positionMs / 1000;
    uint32_t durSec = p.durationMs / 1000;
    snprintf(timeBuf, sizeof(timeBuf), "%02lu:%02lu / %s%02lu:%02lu",
             static_cast<unsigned long>(posSec / 60),
             static_cast<unsigned long>(posSec % 60),
             p.durationEstimated ? "~" : "",
             static_cast<unsigned long>(durSec / 60),
             static_cast<unsigned long>(durSec % 60));
  }
  d.drawString(timeBuf, 4, 64);

  const int barY = 84;
  const int barW = 232;
  const int barX = (cfg::kScreenW - barW) / 2;
  const int barH = 8;
  d.fillRect(barX, barY, barW, barH, theme_.bg);
  d.drawRect(barX, barY, barW, barH, theme_.dim);
  if (p.durationMs > 0) {
    int fill = static_cast<int>((static_cast<uint64_t>(p.positionMs) * (barW - 2)) / p.durationMs);
    if (fill < 0) fill = 0;
    if (fill > barW - 2) fill = barW - 2;
    if (fill > 0) {
      d.fillRect(barX + 1, barY + 1, fill, barH - 2, theme_.accent);
    }
  }
}

void Ui::drawPlaying(const PlayerSnapshot& p, bool full, uint32_t nowMs) {
  auto& d = M5Cardputer.Display;
  if (full) {
    d.fillRect(0, 0, cfg::kScreenW, cfg::kScreenH - cfg::kHintBarH, theme_.bg);
    drawHeader("Playing");
  }
  d.setTextColor(theme_.accent, theme_.bg);
  if (full || p.state != lastPlayer_.state) {
    d.fillRect(88, 0, 78, cfg::kHeaderH, theme_.bg);
    const char* status = "IDLE";
    switch (p.state) {
      case PlayState::Playing: status = "PLAY"; break;
      case PlayState::Paused: status = "PAUSE"; break;
      case PlayState::Done: status = "DONE"; break;
      case PlayState::Error: status = "ERROR"; break;
      default: break;
    }
    d.drawString(status, 96, 1);
  }
  const bool pathChanged = full || std::strcmp(p.path, lastPlayer_.path) != 0;
  if (pathChanged || textTick_) {
    if (pathChanged) d.fillRect(0, 22, cfg::kScreenW, 36, theme_.bg);
    char name[cfg::kMaxNameLen];
    char directory[cfg::kMaxPathLen];
    path::fileName(name, sizeof(name), p.path);
    path::parent(directory, sizeof(directory), p.path);
    drawSelectedText(name, 4, 22, cfg::kScreenW - 2, theme_.fg, theme_.bg, pathChanged, nowMs);
    drawSelectedText(directory, 4, 42, cfg::kScreenW - 2, theme_.accent, theme_.bg, pathChanged, nowMs);
  }
  if (full || playerChanged(p)) drawPlayingProgress(p);
  if (full || p.volumePercent != lastPlayer_.volumePercent) {
    d.fillRect(0, 96, 110, d.fontHeight(), theme_.bg);
    d.setTextColor(theme_.fg, theme_.bg);
    char volume[16];
    std::snprintf(volume, sizeof(volume), "Vol %d%%", p.volumePercent);
    d.drawString(volume, 4, 96);
  }
  drawHint("Spc Pause  ,/ Vol  V Views");
}

static void drawViewIcon(Screen view, int cx, int cy, int scale, uint16_t color) {
  auto& d = M5Cardputer.Display;
  const int x = cx - 6 * scale;
  const int y = cy - 6 * scale;
  auto bar = [&](int left, int top, int w, int h) {
    d.fillRect(x + left * scale, y + top * scale, w * scale, h * scale, color);
  };
  switch (view) {
    case Screen::Browse:
      bar(0, 1, 6, 1);
      bar(0, 2, 1, 9);
      bar(5, 2, 1, 1);
      bar(1, 3, 11, 1);
      bar(11, 4, 1, 7);
      bar(1, 10, 10, 1);
      break;
    case Screen::Recent:
    case Screen::System:
      for (int i = 0; i < scale; ++i) {
        const int size = 12 * scale - 2 * i;
        d.drawRect(x + i, y + i, size, size, color);
      }
      if (view == Screen::Recent) {
        bar(5, 2, 1, 5);
        bar(6, 6, 4, 1);
      } else {
        bar(5, 2, 2, 2);
        bar(5, 5, 2, 5);
      }
      break;
    case Screen::Playing:
      for (int i = 0; i < 6 * scale; ++i) {
        d.fillRect(x, y + i, 2 * i + 1, 1, color);
        d.fillRect(x, y + 12 * scale - 1 - i, 2 * i + 1, 1, color);
      }
      break;
    case Screen::Settings:
      for (int i = 0; i < 3; ++i) {
        bar(0, 1 + 4 * i, 12, 1);
        bar(i == 1 ? 8 : 2, 4 * i, 2, 3);
      }
      break;
    case Screen::Views: break;
  }
}

void Ui::drawViews(Screen selected, bool hasTrack) {
  auto& d = M5Cardputer.Display;
  d.fillRect(0, 0, cfg::kScreenW, cfg::kScreenH - cfg::kHintBarH, theme_.bg);
  size_t index = 0;
  while (ViewNavigation::view(index) != selected) ++index;
  char header[24];
  std::snprintf(header, sizeof(header), "Views %u/%u", static_cast<unsigned>(index + 1),
                static_cast<unsigned>(ViewNavigation::kCount));
  drawHeader(header);
  const bool needsTrack = selected == Screen::Playing && !hasTrack;
  constexpr int center = cfg::kScreenW / 2;
  constexpr int side = 68;
  const int top = needsTrack ? 22 : 31;
  d.fillRect(side, top, cfg::kScreenW - 2 * side, 72, theme_.selectBg);
  auto drawItem = [&](Screen view, int cx, bool active) {
    const uint16_t fg = active ? theme_.selectFg : theme_.fg;
    drawViewIcon(view, cx, top + 24, active ? 3 : 2, fg);
    d.setTextColor(fg, active ? theme_.selectBg : theme_.bg);
    d.setFont(active ? &fonts::efontJA_24 : &fonts::efontJA_16);
    const char* label = ViewNavigation::label(view);
    d.drawString(label, cx - d.textWidth(label) / 2, top + (active ? 44 : 48));
  };
  drawItem(ViewNavigation::view(index + ViewNavigation::kCount - 1), side / 2, false);
  drawItem(selected, center, true);
  drawItem(ViewNavigation::view(index + 1), cfg::kScreenW - side / 2, false);
  if (needsTrack) {
    const char* message = "Open a file in Browse";
    d.drawString(message, center - d.textWidth(message) / 2, 98);
  }
  drawHint(",/ View  Ent Open  Bs Back");
}

void Ui::drawSettings(const Settings& s) {
  auto& d = M5Cardputer.Display;
  d.fillRect(0, 0, cfg::kScreenW, cfg::kScreenH - cfg::kHintBarH, theme_.bg);

  char header[24];
  std::snprintf(header, sizeof(header), "Settings %u/%u", static_cast<unsigned>(s.cursor() + 1),
                static_cast<unsigned>(Settings::kCount));
  drawHeader(header);

  const size_t first = s.cursor() < static_cast<size_t>(cfg::kMaxVisibleRows)
                           ? 0 : s.cursor() - cfg::kMaxVisibleRows + 1;
  for (size_t i = first; i < Settings::kCount && i < first + cfg::kMaxVisibleRows; ++i) {
    const int y = cfg::kHeaderH + static_cast<int>(i - first) * cfg::kListRowH;
    const bool sel = (i == s.cursor());
    const uint16_t bg = sel ? theme_.selectBg : theme_.bg;
    const uint16_t fg = sel ? theme_.selectFg : theme_.fg;
    d.fillRect(0, y, cfg::kScreenW, cfg::kListRowH, bg);
    d.setTextColor(fg, bg);

    char val[16];
    s.formatValue(i, val, sizeof(val));
    char line[40];
    snprintf(line, sizeof(line), "%s", s.label(i));
    d.drawString(line, 4, y + 1);

    const int vw = d.textWidth(val);
    d.setTextColor(sel ? theme_.selectFg : theme_.accent, bg);
    d.drawString(val, cfg::kScreenW - 4 - vw, y + 1);
  }

  drawHint(";. Move  ,/ Set  Bs Back");
}

void Ui::drawBattery() {
  auto& d = M5Cardputer.Display;
  const int x = cfg::kScreenW - cfg::kBatteryWidgetW;
  d.fillRect(x, 0, cfg::kBatteryWidgetW, cfg::kHeaderH, theme_.bg);
  d.setTextColor(theme_.fg, theme_.bg);
  const int level = battery_.level();
  char text[8];
  if (level < 0) {
    snprintf(text, sizeof(text), "--%%");
  } else {
    snprintf(text, sizeof(text), "~%d%%", level);
  }
  d.drawString(text, x + 2, 1);
  const int iconX = cfg::kScreenW - 22;
  d.drawRect(iconX, 3, 18, 12, theme_.fg);
  d.fillRect(iconX + 18, 6, 2, 6, theme_.fg);
  if (level > 0) {
    const int fill = (level * 14 + 99) / 100;
    d.fillRect(iconX + 2, 5, fill, 8, theme_.fg);
  }
}

void Ui::drawSystem(const BrowseSnapshot& b, uint32_t nowMs, bool full) {
  auto& d = M5Cardputer.Display;
  char line[40];
  d.setTextColor(theme_.fg, theme_.bg);
  if (full) {
    d.fillRect(0, 0, cfg::kScreenW, cfg::kScreenH - cfg::kHintBarH, theme_.bg);
    drawHeader("System");
    d.setTextColor(theme_.fg, theme_.bg);
    d.drawString("Cardputer-ADV", 4, 20);
    snprintf(line, sizeof(line), "%s %luMHz %uc", ESP.getChipModel(),
             static_cast<unsigned long>(ESP.getCpuFreqMHz()),
             static_cast<unsigned>(ESP.getChipCores()));
    d.drawString(line, 4, 39);
  }
  d.fillRect(0, 58, cfg::kScreenW, 55, theme_.bg);
  snprintf(line, sizeof(line), "Flash %luM  Heap %luK",
           static_cast<unsigned long>(ESP.getFlashChipSize() / (1024 * 1024)),
           static_cast<unsigned long>(ESP.getFreeHeap() / 1024));
  d.drawString(line, 4, 58);
  const uint64_t seconds = static_cast<uint64_t>(esp_timer_get_time()) / 1000000;
  snprintf(line, sizeof(line), "Uptime %luh %02lum %02lus",
           static_cast<unsigned long>(seconds / 3600),
           static_cast<unsigned long>((seconds / 60) % 60),
           static_cast<unsigned long>(seconds % 60));
  d.drawString(line, 4, 77);
  const int mv = battery_.millivolts();
  char voltage[16];
  if (mv > 0) snprintf(voltage, sizeof(voltage), "%d.%03dV", mv / 1000, mv % 1000);
  else std::strcpy(voltage, "--V");
  snprintf(line, sizeof(line), "SD %s  Bat %s", b.sdOk ? "OK" : "missing", voltage);
  d.drawString(line, 4, 96);
  drawHint("I/Bs Back  V Views");
  lastSystemMs_ = nowMs;
}

void Ui::drawHint(const char* text) {
  if (locked_) text = "LOCKED: Fn+L unlock";
  if (text && std::strcmp(text, lastHint_) == 0) {
    return;
  }
  auto& d = M5Cardputer.Display;
  int y = cfg::kScreenH - cfg::kHintBarH;
  d.fillRect(0, y, cfg::kScreenW, cfg::kHintBarH, theme_.bg);
  d.setTextColor(theme_.fg, theme_.bg);
  d.drawString(text, 2, y + 1);
  if (text) {
    std::strncpy(lastHint_, text, sizeof(lastHint_) - 1);
    lastHint_[sizeof(lastHint_) - 1] = '\0';
  }
}

void Ui::drawToastIfAny(uint32_t nowMs) {
  if (toast_.expiresAtMs == 0 || toastDeadlineReached(nowMs, toast_.expiresAtMs)) {
    return;
  }
  auto& d = M5Cardputer.Display;
  int tw = d.textWidth(toast_.text) + 8;
  if (tw > cfg::kScreenW - 4) tw = cfg::kScreenW - 4;
  int tx = (cfg::kScreenW - tw) / 2;
  const int height = d.fontHeight() + 8;
  const int ty = (cfg::kScreenH - height) / 2;
  d.fillRect(tx, ty, tw, height, theme_.fg);
  d.setTextColor(theme_.bg, theme_.fg);
  d.drawString(toast_.text, tx + 4, ty + 4);
}
