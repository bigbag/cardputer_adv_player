#pragma once
#include "types.hpp"
#include "settings.hpp"
#include "theme.hpp"
#include "battery_reading.hpp"
#include <cstdint>

class Ui {
 public:
  void begin();
  void showToast(const char* text, uint32_t nowMs);
  bool render(Screen screen,
              const BrowseSnapshot& browse,
              const PlayerSnapshot& player,
              const Settings& settings,
              bool locked,
              uint32_t nowMs,
              bool force = false,
              Screen selectedView = Screen::Browse);

  void setDisplayOn(bool on);
  bool displayOn() const { return displayOn_; }
  void setBrightness(uint8_t b);

 private:
  void drawBrowse(const BrowseSnapshot& b, bool full, uint32_t nowMs);
  void drawPlaying(const PlayerSnapshot& p, bool full, uint32_t nowMs);
  void drawRecent(const BrowseSnapshot& b, const Settings& s, bool full, uint32_t nowMs);
  void drawViews(Screen selected, bool hasTrack);
  void drawHeader(const char* text, bool path = false);
  void drawSelectedText(char* text, int x, int y, int right, uint16_t fg, uint16_t bg,
                        bool redraw, uint32_t nowMs);

  void drawPlayingProgress(const PlayerSnapshot& p);
  void drawSettings(const Settings& s);
  void drawSystem(const BrowseSnapshot& b, uint32_t nowMs, bool full);
  void drawBattery();
  void drawHint(const char* text);
  void drawToastIfAny(uint32_t nowMs);
  bool browseChanged(const BrowseSnapshot& b) const;
  bool playerChanged(const PlayerSnapshot& p) const;
  bool playerChromeChanged(const PlayerSnapshot& p) const;
  bool settingsChanged(const Settings& s) const;
  bool recentTimesChanged(const Settings& s) const;
  void rememberRecentTimes(const Settings& s);

  void rememberBrowse(const BrowseSnapshot& b);
  void rememberPlayer(const PlayerSnapshot& p);
  void rememberSettings(const Settings& s);
  void applyTheme(const Theme& t);

  Theme theme_{};
  Toast toast_{};
  Screen lastScreen_{Screen::Browse};
  bool hasLastBrowse_ = false;
  bool hasLastPlayer_ = false;
  bool hasLastSettings_ = false;
  bool displayOn_ = true;
  bool locked_ = false;
  BatteryReading battery_;
  uint32_t lastSystemMs_ = 0;
  bool wakeRedraw_ = true;
  bool scrolling_ = false;
  bool textTick_ = false;
  uint32_t textStartedMs_ = 0;
  uint32_t lastScrollDrawMs_ = 0;
  Screen lastSelectedView_ = Screen::Browse;

  char lastPath_[cfg::kMaxPathLen]{};
  DirEntry lastEntries_[cfg::kMaxDirEntries]{};
  size_t lastCount_ = 0;
  size_t lastCursor_ = 0;
  size_t lastScroll_ = 0;
  bool lastTruncated_ = false;
  bool lastSdOk_ = false;
  uint32_t lastRecentPos_[cfg::kRecentCount]{};
  size_t lastRecentCount_ = 0;


  PlayerSnapshot lastPlayer_{};
  SettingsSnapshot lastSettings_{};
  uint32_t lastToastExp_ = 0;
  char lastHint_[40]{};
};
