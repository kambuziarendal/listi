// SPDX-License-Identifier: MIT
#include "HexWindow.h"
#include "AdaptiveScrollView.h"
#include "HexPage.h"
#include "InspectorContent.h"
#include "ThemeTextView.h"
#include "UnavailableVolume.h"
#include "WindowOverview.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "HexWindow"


namespace Inspector {
namespace {
constexpr uint32 kPrevious = 'hxpr', kNext = 'hxnx';
class HexWindow : public Listi::WorkingWindow {
public:
  explicit HexWindow(const std::string &path)
      : WorkingWindow(BRect(110, 90, 890, 570), "Hex view", "Hex view",
                      B_AUTO_UPDATE_SIZE_LIMITS), path(path), input(path) {
    Describe("Hex view: " + Listi::LocationLeaf(path), path);
    text = new ThemeTextView("hex bytes", B_DOCUMENT_BACKGROUND_COLOR,
                             B_DOCUMENT_TEXT_COLOR);
    text->SetFontAndColor(be_fixed_font);
    text->MakeEditable(false);
    text->SetWordWrap(false);
    auto *scroll = new Listi::AdaptiveScrollView("hex scroll", text, true);
    status = new BStringView("hex position", "");
    previous = new BButton("hex previous", B_TRANSLATE("Previous page"), new BMessage(kPrevious));
    next = new BButton("hex next", B_TRANSLATE("Next page"), new BMessage(kNext));
    BLayoutBuilder::Group<>(this, B_VERTICAL)
        .SetInsets(B_USE_WINDOW_INSETS)
        .Add(scroll)
        .AddGroup(B_HORIZONTAL)
          .Add(status).AddGlue().Add(previous).Add(next)
        .End();
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    Display(0);
  }
  void MessageReceived(BMessage *message) override {
    if (message->what == kPrevious && previous->IsEnabled())
      Display(offset - kHexPageSize);
    else if (message->what == kNext && next->IsEnabled())
      Display(offset + kHexPageSize);
    else
      WorkingWindow::MessageReceived(message);
  }

private:
  const std::string path;
  Input input;
  off_t offset = 0;
  ThemeTextView *text;
  BStringView *status;
  BButton *previous, *next;

  void Display(off_t start) {
    try {
      if (Listi::InterruptedVolumes().ContainsResolved(path))
        throw std::runtime_error(Listi::kUnavailableVolumeText);
      const auto page = ReadHexPage(input, start);
      offset = start;
      text->SetText(page.text.c_str());
      text->ScrollTo(0, 0);
      const auto position = page.bytes == 0 ? "Empty file" :
          "Bytes " + std::to_string(start) + " to " +
          std::to_string(start + off_t(page.bytes) - 1) + " of " +
          std::to_string(page.length);
      status->SetText(position.c_str());
      previous->SetEnabled(start > 0);
      next->SetEnabled(page.length - start > kHexPageSize);
    } catch (const std::exception &error) {
      text->SetText("");
      status->SetText(error.what());
      previous->SetEnabled(false);
      next->SetEnabled(false);
    }
  }
};
}
void OpenHexWindow(const std::string &path) {
  if (path.empty() || path.front() != '/' || !Listi::ParseLocation(path).Local())
    throw std::runtime_error("Hex view requires one local regular file.");
  if (Listi::InterruptedVolumes().ContainsResolved(path))
    throw std::runtime_error(Listi::kUnavailableVolumeText);
  (new HexWindow(path))->Show();
}
}
