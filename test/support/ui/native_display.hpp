#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace fonts {
struct Font { int width; int height; };
inline const Font Font0{6, 8};
inline const Font efontJA_16{8, 16};
inline const Font efontJA_24{12, 24};
}
namespace lgfx { enum class attribute_t { utf8_switch }; }

struct NativeDraw {
  enum Kind { Fill, Rect, Text } kind;
  int x, y, w, h;
  uint16_t color;
  std::string text;
  bool clipped = false;
  int clipX = 0, clipY = 0, clipW = 240, clipH = 135;
  bool buffered = false;
};

class NativeDisplay {
 public:
  std::vector<NativeDraw> commands;
  std::vector<NativeDraw> frame;
  void reset() { commands.clear(); frame.clear(); font_ = &fonts::Font0; size_ = 1; clipped_ = false; }
  void setRotation(int) {}
  void setBrightness(uint8_t) {}
  void setAttribute(lgfx::attribute_t, bool) {}
  void waitDMA() {}
  void setTextSize(int size) { size_ = size; }
  const fonts::Font* getFont() const { return font_; }
  void setFont(const fonts::Font* font) { font_ = font; }
  int fontHeight() const { return font_->height * size_; }
  void setTextColor(uint16_t fg, uint16_t bg) { fg_ = fg; bg_ = bg; }
  void fillScreen(uint16_t color) { frame.clear(); fillRect(0, 0, 240, 135, color); }
  void fillRect(int x, int y, int w, int h, uint16_t color) { add({NativeDraw::Fill, x, y, w, h, color, {}}); }
  void drawRect(int x, int y, int w, int h, uint16_t color) { add({NativeDraw::Rect, x, y, w, h, color, {}}); }
  void setClipRect(int x, int y, int w, int h) { clipped_ = true; clipX_ = x; clipY_ = y; clipW_ = w; clipH_ = h; }
  void clearClipRect() { clipped_ = false; }
  int textWidth(const char* text) const {
    int width = 0;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
      if ((*p & 0xc0) != 0x80) width += (*p < 0xe0 ? font_->width : font_->height) * size_;
    }
    return width;
  }
  int textLength(const char* text, int width) const {
    int used = 0;
    for (int i = 0; text[i]; ++i) {
      const unsigned char c = text[i];
      if ((c & 0xc0) == 0x80) continue;
      used += (c < 0xe0 ? font_->width : font_->height) * size_;
      if (used >= width) return i;
    }
    return static_cast<int>(std::char_traits<char>::length(text));
  }
  void drawString(const char* text, int x, int y) {
    NativeDraw op{NativeDraw::Text, x, y, textWidth(text), font_->height * size_, fg_, text};
    op.clipped = clipped_; op.clipX = clipX_; op.clipY = clipY_; op.clipW = clipW_; op.clipH = clipH_;
    add(op);
  }
  // shortcut: SVG uses host glyphs; use LCD checks for font readability.
  void saveSvg(const std::string& path) const {
    std::ofstream out(path);
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 240 135\" width=\"240\" height=\"135\">";
    size_t id = 0;
    for (const auto& op : frame) {
      char color[8];
      std::snprintf(color, sizeof(color), "#%02x%02x%02x", ((op.color >> 11) & 31) * 255 / 31, ((op.color >> 5) & 63) * 255 / 63, (op.color & 31) * 255 / 31);
      if (op.clipped) {
        out << "<defs><clipPath id=\"c" << id << "\"><rect x=\"" << op.clipX << "\" y=\"" << op.clipY << "\" width=\"" << op.clipW << "\" height=\"" << op.clipH << "\"/></clipPath></defs><g clip-path=\"url(#c" << id << ")\">";
      }
      if (op.kind == NativeDraw::Text) {
        std::string escaped;
        for (char c : op.text) {
          if (c == '&') escaped += "&amp;";
          else if (c == '<') escaped += "&lt;";
          else if (c == '>') escaped += "&gt;";
          else escaped += c;
        }
        out << "<text x=\"" << op.x << "\" y=\"" << op.y + op.h - 2 << "\" font-family=\"monospace\" font-size=\"" << op.h << "\" textLength=\"" << op.w << "\" lengthAdjust=\"spacingAndGlyphs\" fill=\"" << color << "\">" << escaped << "</text>";
      } else {
        out << "<rect x=\"" << op.x << "\" y=\"" << op.y << "\" width=\"" << op.w << "\" height=\"" << op.h << "\" " << (op.kind == NativeDraw::Fill ? "fill" : "fill=\"none\" stroke") << "=\"" << color << "\"/>";
      }
      if (op.clipped) out << "</g>";
      ++id;
    }
    out << "</svg>";
  }
 private:
  friend class M5Canvas;
  void add(const NativeDraw& op) { commands.push_back(op); frame.push_back(op); }
  const fonts::Font* font_ = &fonts::Font0;
  int size_ = 1;
  uint16_t fg_ = 0xffff, bg_ = 0;
  bool clipped_ = false;
  int clipX_ = 0, clipY_ = 0, clipW_ = 240, clipH_ = 135;
};

class M5Canvas : public NativeDisplay {
 public:
  void setBuffer(void*, int width, int height, uint8_t) {
    reset();
    width_ = width;
    height_ = height;
  }
  void fillSprite(uint16_t color) {
    commands.clear();
    frame.clear();
    fillRect(0, 0, width_, height_, color);
  }
  void pushSprite(NativeDisplay* target, int x, int y) {
    const int left = std::max(x, target->clipped_ ? target->clipX_ : 0);
    const int top = std::max(y, target->clipped_ ? target->clipY_ : 0);
    const int right = std::min(x + width_, target->clipped_ ? target->clipX_ + target->clipW_ : 240);
    const int bottom = std::min(y + height_, target->clipped_ ? target->clipY_ + target->clipH_ : 135);
    if (left >= right || top >= bottom) return;
    for (auto op : frame) {
      op.x += x;
      op.y += y;
      op.clipped = true;
      op.clipX = left; op.clipY = top; op.clipW = right - left; op.clipH = bottom - top;
      op.buffered = true;
      target->add(op);
    }
  }
 private:
  int width_ = 0;
  int height_ = 0;
};
