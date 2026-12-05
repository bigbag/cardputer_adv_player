#pragma once

#include "types.hpp"

class ViewNavigation {
 public:
  static constexpr size_t kCount = 5;

  Screen screen() const { return picking_ ? Screen::Views : stack_[depth_ - 1]; }
  Screen selection() const { return view(pick_); }

  static Screen view(size_t index) {
    constexpr Screen views[] = {Screen::Browse, Screen::Recent, Screen::Playing,
                                Screen::Settings, Screen::System};
    return views[index % kCount];
  }

  static const char* label(Screen screen) {
    switch (screen) {
      case Screen::Browse: return "Browse";
      case Screen::Recent: return "Recent";
      case Screen::Playing: return "Playing";
      case Screen::Settings: return "Settings";
      case Screen::System: return "System";
      case Screen::Views: return "Views";
    }
    return "";
  }

  void show(Screen target) {
    picking_ = false;
    if (target == Screen::Browse || target == Screen::Playing) {
      depth_ = 1;
      if (target == Screen::Playing) stack_[depth_++] = target;
      return;
    }
    for (size_t i = 0; i < depth_; ++i) {
      if (stack_[i] == target) {
        depth_ = i + 1;
        return;
      }
    }
    stack_[depth_++] = target;
  }

  void back() {
    if (picking_) picking_ = false;
    else if (depth_ > 1) --depth_;
  }

  void toggle(Screen target) {
    if (screen() == target) back();
    else show(target);
  }

  void togglePicker() {
    picking_ = !picking_;
    if (picking_) {
      for (size_t i = 0; i < kCount; ++i) {
        if (view(i) == stack_[depth_ - 1]) pick_ = i;
      }
    }
  }

  void movePicker(int delta) {
    pick_ = (static_cast<int>(pick_) + delta + static_cast<int>(kCount)) % kCount;
  }

  void acceptPicker() { show(selection()); }

 private:
  Screen stack_[kCount]{Screen::Browse};
  size_t depth_ = 1;
  size_t pick_ = 0;
  bool picking_ = false;
};
