// SPDX-License-Identifier: MIT
#pragma once
#include "ShortcutHintInput.h"
#include "WindowKeyFilter.h"
#include <Font.h>

namespace Listi {
// Show a focus-only key without registering a window-wide accelerator or
// changing the label that Haiku's menu scripting looks up.
class FileListKeyMenuItem : public ShortcutMenuItem {
public:
  FileListKeyMenuItem(const char *label, BMessage *message,
                      char shortcut = 0, uint32 modifiers = 0)
      : ShortcutMenuItem(label, message, shortcut, modifiers),
        hint(WindowKeyFilter::DeleteShortcut(message->what)) {}

protected:
  void GetContentSize(float *width, float *height) override {
    BMenuItem::GetContentSize(width, height);
    if (width) *width += Menu()->StringWidth("  ") + Menu()->StringWidth(hint);
  }

  void DrawContent() override {
    BMenuItem::DrawContent();
    auto *menu = Menu();
    const float hintOffset = menu->StringWidth(Label()) + menu->StringWidth("  ");
    const float limit = menu->MaxContentWidth();
    if (limit > 0 && hintOffset + menu->StringWidth(hint) > limit)
      return;
    font_height font;
    menu->GetFontHeight(&font);
    BPoint start = ContentLocation();
    start.x += hintOffset;
    start.y += font.ascent;
    menu->DrawString(hint, start);
  }

private:
  const char *hint;
};
}
