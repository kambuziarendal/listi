// SPDX-License-Identifier: MIT
#include "OfflineGuide.h"
#include "ImagePreview.h"
#include "ShortcutHintInput.h"

#include <Alert.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Path.h>
#include <image.h>
#include <algorithm>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "OfflineGuide"


namespace Listi {
namespace {
constexpr char kGuidePath[] = "packages/listi/docs/user/guide";
constexpr char kOverview[] = "index.md";
constexpr char kMenuLabel[] = "Offline workflow guide";

bool IsReadableFile(const BPath &path) {
  BEntry entry(path.Path());
  return entry.IsFile() && std::ifstream(path.Path()).good();
}

bool GuideAvailable(const BPath &directory) {
  BPath overview(directory);
  return overview.Append(kOverview) == B_OK && IsReadableFile(overview);
}

BPath GuideDirectory() {
  char installedGuide[B_PATH_NAME_LENGTH];
  if (find_path(B_APP_IMAGE_SYMBOL, B_FIND_PATH_DOCUMENTATION_DIRECTORY, kGuidePath,
                installedGuide, sizeof(installedGuide)) == B_OK) {
    BPath directory(installedGuide);
    if (GuideAvailable(directory))
      return directory;
  }
  for (const directory_which root : {B_USER_DOCUMENTATION_DIRECTORY, B_SYSTEM_DOCUMENTATION_DIRECTORY,
                                    B_USER_NONPACKAGED_DOCUMENTATION_DIRECTORY,
                                    B_SYSTEM_NONPACKAGED_DOCUMENTATION_DIRECTORY}) {
    BPath directory;
    if (find_directory(root, &directory) == B_OK && directory.Append(kGuidePath) == B_OK &&
        GuideAvailable(directory))
      return directory;
  }
  return {};
}

bool IsChapterName(std::string_view leaf) {
  return leaf.size() > 3 && leaf.substr(leaf.size() - 3) == ".md" &&
         leaf.find('/') == std::string_view::npos;
}

void AddChapter(BMenu &menu, const char *title, const char *leaf) {
  auto *message = new BMessage(kOpenOfflineGuide);
  message->AddString("chapter", leaf);
  menu.AddItem(new ShortcutMenuItem(title, message, 0, 0));
}

class OfflineGuideMenu : public ShortcutMenu<BMenu> {
public:
  OfflineGuideMenu() : ShortcutMenu<BMenu>(kMenuLabel) {
    AddChapter(*this, "Overview", kOverview);
  }

  bool AddDynamicItem(add_state state) override {
    if (state != B_INITIAL_ADD || CountItems() > 1)
      return false;
    const BPath directory = GuideDirectory();
    if (directory.InitCheck() != B_OK)
      return false;

    std::vector<std::pair<std::string, std::string>> chapters;
    BDirectory guide(directory.Path());
    BEntry chapter;
    while (guide.GetNextEntry(&chapter) == B_OK) {
      BPath path;
      if (!chapter.IsFile() || chapter.GetPath(&path) != B_OK ||
          !IsChapterName(path.Leaf()) || std::string_view(path.Leaf()) == kOverview)
        continue;

      std::ifstream file(path.Path());
      std::string title;
      if (std::getline(file, title) && title.compare(0, 2, "# ") == 0)
        chapters.emplace_back(title.substr(2), path.Leaf());
    }
    if (!chapters.empty())
      AddSeparatorItem();
    std::sort(chapters.begin(), chapters.end());
    for (const auto &[title, leaf] : chapters)
      AddChapter(*this, title.c_str(), leaf.c_str());
    return false;
  }
};
}

BMenu *MakeOfflineGuideMenu() {
  return new OfflineGuideMenu();
}

void OpenOfflineGuide(const char *leaf) {
  BPath path = GuideDirectory();
  if (path.InitCheck() == B_OK && IsChapterName(leaf) && path.Append(leaf) == B_OK &&
      IsReadableFile(path)) {
    ImagePreview::OpenWindow(path.Path());
    return;
  }
  auto *alert = new BAlert(kMenuLabel,
                           "The offline guide chapter is missing or unreadable. "
                           B_TRANSLATE("Install the complete Listi package to restore it."),
                           B_TRANSLATE("Close"), nullptr, nullptr, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
  alert->Go(nullptr);
}
}
