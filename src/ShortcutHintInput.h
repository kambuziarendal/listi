// SPDX-License-Identifier: MIT
#pragma once
#include <Button.h>
#include <MenuItem.h>
#include <Menu.h>
#include <PopUpMenu.h>
#include <Window.h>
#include <atomic>

namespace Listi {
inline constexpr const char *kMouseCommand = "listi:mouse-command";

// Haiku invokes a clicked menu item on the menu tracking thread. An
// accelerator or a direct Invoke() uses another thread. Enter/Space are the
// exception: KeyDown commits the selection and the tracker invokes it later.
template<class Base>
class ShortcutMenu : public Base {
public:
  using Base::Base;
  void AttachedToWindow() override {
    tracker = -1;
    keyboardChoice = false;
    this->SetTrackingHook([](BMenu *, void *cookie) {
      static_cast<ShortcutMenu *>(cookie)->tracker = find_thread(nullptr);
      return false; // observe only; never stop native menu tracking
    }, this);
    Base::AttachedToWindow();
  }
  void KeyDown(const char *bytes, int32 count) override {
    if (count && (*bytes == B_ENTER || *bytes == B_SPACE))
      keyboardChoice = true;
    Base::KeyDown(bytes, count);
  }
  bool MouseChoice() const { return tracker >= 0 && !keyboardChoice; }
  bool MouseInvocation() const { return MouseChoice() && tracker == find_thread(nullptr); }

private:
  std::atomic<thread_id> tracker{-1};
  std::atomic<bool> keyboardChoice{false};
};

class ShortcutMenuItem : public BMenuItem {
public:
  using BMenuItem::BMenuItem;
  status_t Invoke(BMessage *message = nullptr) override {
    auto *menu = dynamic_cast<ShortcutMenu<BMenu> *>(Menu());
    if (!menu || !menu->MouseInvocation() || message || !Message())
      return BMenuItem::Invoke(message);
    BMessage clicked(*Message());
    clicked.AddBool(kMouseCommand, true);
    return BMenuItem::Invoke(&clicked);
  }
};

class ShortcutButton : public BButton {
public:
  using BButton::BButton;
  status_t Invoke(BMessage *message = nullptr) override {
    // Synchronous Haiku controls invoke in MouseDown, asynchronous ones in
    // MouseUp. Neither KeyDown nor direct invocation is a mouse activation.
    if (!mouseDispatch || message || !Message())
      return BButton::Invoke(message);
    BMessage clicked(*Message());
    clicked.AddBool(kMouseCommand, true);
    return BButton::Invoke(&clicked);
  }
  void MouseDown(BPoint point) override {
    mouseDispatch = true;
    BButton::MouseDown(point);
    mouseDispatch = false;
  }
  void MouseUp(BPoint point) override {
    mouseDispatch = true;
    BButton::MouseUp(point);
    mouseDispatch = false;
  }

private:
  bool mouseDispatch = false;
};
}
