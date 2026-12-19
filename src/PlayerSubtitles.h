// SPDX-License-Identifier: MIT
#pragma once
#include "Subtitles.h"
#include <FilePanel.h>
#include <View.h>
#include <memory>

namespace Listi {
class PlayerSubtitles {
public:
  static constexpr uint32 Menu = 'fsrm', Choice = 'fsrc', File = 'fsrf';
  void Reset();
  void Show(BHandler* target, BPoint where, const std::string& movie);
  void Receive(BHandler* target, BMessage& message, const std::string& movie);
  std::string_view Text(int64_t position) const {
    return enabled ? SubtitleAt(cues, position) : std::string_view{};
  }
  bool Enabled() const { return enabled; }
  bool Failed() const { return failed; }
private:
  int64 revision = 0;
  bool enabled = false, failed = false;
  std::unique_ptr<BFilePanel> picker;
  std::string loaded;
  Subtitles cues;
};
void DrawSubtitles(BView& view, std::string_view text, float bottomMargin = 0);
}
