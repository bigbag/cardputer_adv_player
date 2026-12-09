#include <M5Cardputer.h>
#include "ui.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

extern "C" void* tdefl_write_image_to_png_file_in_memory(
    const void* image, int width, int height, int channels, size_t* length);

static bool savePng(const std::filesystem::path& path) {
  std::array<uint8_t, cfg::kScreenW * cfg::kScreenH * 3> pixels;
  auto& display = M5Cardputer.Display;
  if (display.width() != cfg::kScreenW || display.height() != cfg::kScreenH) {
    std::fprintf(stderr, "Unexpected display size\n");
    return false;
  }
  display.readRectRGB(0, 0, cfg::kScreenW, cfg::kScreenH, pixels.data());
  size_t length = 0;
  void* png = tdefl_write_image_to_png_file_in_memory(
      pixels.data(), cfg::kScreenW, cfg::kScreenH, 3, &length);
  if (!png) {
    std::fprintf(stderr, "Cannot encode %s\n", path.c_str());
    return false;
  }
  FILE* file = std::fopen(path.c_str(), "wb");
  bool ok = false;
  if (file) {
    ok = std::fwrite(png, 1, length, file) == length;
    if (std::fclose(file) != 0) ok = false;
  }
  std::free(png);
  if (!ok) std::fprintf(stderr, "Cannot write %s\n", path.c_str());
  else std::printf("%s\n", path.c_str());
  return ok;
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "Usage: screens <output directory>\n");
    return 2;
  }
  const std::filesystem::path output(argv[1]);
  std::error_code error;
  std::filesystem::create_directories(output, error);
  if (error) {
    std::fprintf(stderr, "Cannot create %s: %s\n", output.c_str(), error.message().c_str());
    return 1;
  }
  auto& display = M5Cardputer.Display;
  display.setColorDepth(16);
  if (!display.createSprite(cfg::kScreenH, cfg::kScreenW)) {
    std::fprintf(stderr, "Cannot allocate display\n");
    return 1;
  }

  Settings settings;
  settings.load();
  settings.setLastPath("/Books/Orbit/Chapter 03.mp3");
  settings.setLastPositionMs(1254000);
  settings.setLastPath("/Podcasts/Science/Episode 12.mp3");
  settings.setLastPositionMs(482000);
  settings.setLastPath("/Music/Ambient/01 - First Light.mp3");
  settings.setLastPositionMs(83000);

  const DirEntry files[] = {
      {"Extras", EntryKind::Dir},
      {"Live", EntryKind::Dir},
      {"01 - First Light.mp3", EntryKind::Mp3},
      {u8"02 - Сумерки.mp3", EntryKind::Mp3},
      {"03 - Rain.wav", EntryKind::Wav},
  };
  const BrowseSnapshot browse{"/Music/Ambient", files, 5, 2, 0, false, true};
  std::array<DirEntry, cfg::kRecentCount> recentFiles{};
  for (size_t i = 0; i < settings.recentCount(); ++i) {
    std::strcpy(recentFiles[i].name, settings.recentEntry(i)->path);
    recentFiles[i].kind = EntryKind::Mp3;
  }
  const BrowseSnapshot recent{"/", recentFiles.data(), settings.recentCount(),
                              0, 0, false, true};
  const PlayerSnapshot player{PlayState::Playing, "/Music/Ambient/01 - First Light.mp3",
                              83000, 245000, settings.volumePercent(), 44100};
  const struct {
    Screen screen;
    const char* name;
  } shots[] = {
      {Screen::Browse, "browse"}, {Screen::Recent, "recent"},
      {Screen::Playing, "playing"}, {Screen::Settings, "settings"},
      {Screen::System, "system"}, {Screen::Views, "views"},
  };
  for (const auto& shot : shots) {
    Ui ui;
    ui.begin();
    const auto& list = shot.screen == Screen::Recent ? recent : browse;
    for (uint32_t sample = 0; sample < cfg::kBatterySamples; ++sample) {
      ui.render(shot.screen, list, player, settings, false,
                nativeNow + sample * cfg::kBatterySampleMs, true, Screen::Playing);
    }
    if (!savePng(output / (std::string(shot.name) + ".png"))) return 1;
  }
  return 0;
}
