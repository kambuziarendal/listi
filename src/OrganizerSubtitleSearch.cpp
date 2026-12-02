// SPDX-License-Identifier: MIT
#include "MediaOrganizer.h"
#include "PlainUtf8.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <Roster.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <filesystem>
#include <stdexcept>

namespace Listi {
namespace {
constexpr uint32 search = 'mosu';
class SubtitleDialog : public BWindow {
public:
  explicit SubtitleDialog(std::string title)
    : BWindow(BRect(50,50,550,170),"Find subtitles",B_TITLED_WINDOW,B_AUTO_UPDATE_SIZE_LIMITS) {
    query = new BTextControl("query","Search text:",title.c_str(),nullptr);
    status = new BStringView("service","Search OpenSubtitles via DuckDuckGo using this title.");
    BLayoutBuilder::Group<>(this,B_VERTICAL).SetInsets(8).Add(query).Add(status)
      .Add(new BButton("search","Search OpenSubtitles",new BMessage(search)));
    CenterOnScreen();
  }
  void MessageReceived(BMessage* m) override {
    if (m->what != search) { BWindow::MessageReceived(m); return; }
    std::string text = query->Text();
    if (text.empty() || text.size()>255 || !ValidPlainUtf8(text) ||
        text.find_first_of("/\\:\r\n\t") != std::string::npos) {
      status->SetText("Enter a title, not a path or URL."); return;
    }
    static const char hex[] = "0123456789ABCDEF";
    std::string url = "https://duckduckgo.com/?q=site%3Aopensubtitles.org%20";
    for (unsigned char c : text) {
      if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
        url += char(c);
      else { url += '%'; url += hex[c>>4]; url += hex[c&15]; }
    }
    const char* argv[] = {url.c_str()};
    auto result = be_roster->Launch("application/x-vnd.Be.URL.https",1,argv);
    if (result == B_OK || result == B_ALREADY_RUNNING) PostMessage(B_QUIT_REQUESTED);
    else status->SetText("No browser accepted the search.");
  }
private:
  BTextControl* query;
  BStringView* status;
};
}
void OpenSubtitleSearch(const std::string& path, dev_t dev, ino_t ino) {
  struct stat st{};
  if (lstat(path.c_str(),&st) || !S_ISREG(st.st_mode) || st.st_dev!=dev || st.st_ino!=ino ||
      ClassifyLocalMediaFile(path,st)!=LocalMediaKind::Video)
    throw std::runtime_error("Select one unchanged local movie or episode.");
  (new SubtitleDialog(std::filesystem::path(path).stem().string()))->Show();
}
}
