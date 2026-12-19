// SPDX-License-Identifier: MIT
#include "PlayerSubtitles.h"
#include "DisplayPathBytes.h"
#include <Catalog.h>
#include <MenuItem.h>
#include <Path.h>
#include <String.h>
#include <Message.h>
#include <Messenger.h>
#include <PopUpMenu.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FolderPlayer"

namespace Listi {
namespace {
enum Action : int32 { Off, Resume, Match, Browse };
std::string Leaf(const std::string& path) {
  return DisplayPathBytes(path.substr(path.rfind('/') + 1));
}
}

void PlayerSubtitles::Reset() {
  ++revision;
  picker.reset();
  cues.clear();
  loaded.clear();
  enabled = failed = false;
}

void PlayerSubtitles::Show(BHandler* target, BPoint where, const std::string& movie) {
  auto* menu = new BPopUpMenu("SRT", false, false);
  auto add = [&](std::string label, Action action, bool marked = false) {
    auto* message = new BMessage(Choice);
    message->AddInt64("revision", revision);
    message->AddInt32("action", action);
    auto* item = new BMenuItem(label.c_str(), message);
    menu->AddItem(item);
    item->SetMarked(marked);
  };
  add(B_TRANSLATE("Off"), Off, !enabled);
  if (!loaded.empty()) add(Leaf(loaded), Resume, enabled);
  const auto match = MatchingSrt(movie);
  if (!match.empty() && match != loaded) add(Leaf(match), Match);
  add(B_TRANSLATE("Choose SRT file…"), Browse);
  menu->SetTargetForItems(BMessenger(target));
  menu->SetAsyncAutoDestruct(true);
  menu->Go(where, true, true, true);
}

void PlayerSubtitles::Receive(BHandler* target, BMessage& message, const std::string& movie) {
  if (message.GetInt64("revision", -1) != revision) return;
  ++revision;
  picker.reset();
  failed = false;
  try {
    std::string path;
    if (message.what == File) {
      entry_ref ref;
      if (message.FindRef("refs", &ref) != B_OK) return;
      BPath selected(&ref);
      if (selected.InitCheck() != B_OK) throw std::runtime_error("Invalid path");
      path = selected.Path();
    } else {
      switch (message.GetInt32("action", -1)) {
        case Off: enabled = false; return;
        case Resume: enabled = !cues.empty(); return;
        case Browse: {
          BMessenger receiver(target);
          BMessage result(File);
          result.AddInt64("revision", revision);
          picker = std::make_unique<BFilePanel>(B_OPEN_PANEL, &receiver, nullptr,
                                               B_FILE_NODE, false, &result);
          picker->SetPanelDirectory(movie.substr(0, movie.rfind('/')).c_str());
          picker->Show();
          return;
        }
        case Match: path = MatchingSrt(movie); break;
        default: return;
      }
    }
    auto replacement = LoadSrt(path);
    cues.swap(replacement);
    loaded.swap(path);
    enabled = true;
  } catch (const std::exception&) {
    // Keep the previous selection and playback intact on failure.
    failed = true;
  }
}

void DrawSubtitles(BView& view, std::string_view text, float bottomMargin) {
  if (text.empty()) return;
  auto area = view.Bounds();
  area.bottom -= bottomMargin;
  if (area.Height() < 16) return;
  BFont font(be_bold_font);
  font.SetSize(std::clamp(area.Height() / 18.f, 11.f, 36.f));
  font_height metrics;
  font.GetHeight(&metrics);
  const float height = std::ceil(metrics.ascent + metrics.descent + metrics.leading);
  const int limit = std::clamp(int((area.Height() - 8) / height), 1, 4);
  BString lines[4];
  int count = 0;
  while (!text.empty() && count < limit) {
    auto newline = text.find('\n');
    auto line = text.substr(0, newline);
    lines[count].SetTo(line.data(), line.size());
    if (newline != text.npos && count + 1 == limit) lines[count] << "…";
    font.TruncateString(&lines[count++], B_TRUNCATE_END, std::max(1.f, area.Width() - 12));
    if (newline == text.npos) break;
    text.remove_prefix(newline + 1);
  }
  view.PushState();
  view.SetFont(&font);
  view.SetHighColor(0, 0, 0);
  view.SetLowColor(0, 0, 0);
  float top = area.bottom - height * count - 6;
  view.FillRect(BRect(area.left, top - 2, area.right, area.bottom));
  view.SetHighColor(255, 255, 255);
  for (int i = 0; i < count; ++i) {
    const float x = (area.Width() - font.StringWidth(lines[i].String())) / 2;
    view.DrawString(lines[i].String(), BPoint(x, top + metrics.ascent));
    top += height;
  }
  view.PopState();
}
}
