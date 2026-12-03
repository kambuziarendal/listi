// SPDX-License-Identifier: MIT
#include "Common.h"
#include "FileOperation.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "Pane.h"
#include "SearchResultsView.h"
#include <Application.h>
#include <Button.h>
#include <CheckBox.h>
#include <ColumnTypes.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <NodeInfo.h>
#include <Entry.h>
#include <Path.h>
#include <Query.h>
#include <Volume.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <fs_attr.h>
#include <iterator>

namespace fs = std::filesystem;
namespace {
template <class F> void Wait(const char *step, F condition) {
  for (int i = 0; i < 800; ++i) {
    if (condition()) return;
    snooze(10000);
  }
  fprintf(stderr, "Timed out: %s\n", step);
  abort();
}
BWindow *Window(BApplication &app, const char *title) {
  BWindow *found = nullptr;
  Wait(title, [&] {
    for (int i = 0; i < app.CountWindows(); ++i) {
      auto window = app.WindowAt(i);
      if (window && !strcmp(window->Title(), title)) found = window;
    }
    return found;
  });
  return found;
}
template <class F> bool Locked(BWindow &window, F action) {
  assert(window.Lock());
  bool ok = action();
  window.Unlock();
  return ok;
}
BButton *Button(BView *view, const char *label) {
  auto button = dynamic_cast<BButton *>(view);
  if (button && !strcmp(button->Label(), label)) return button;
  for (int i = 0; i < view->CountChildren(); ++i)
    if (auto found = Button(view->ChildAt(i), label)) return found;
  return nullptr;
}
void Click(BWindow &window, const char *label) {
  Wait(label, [&] {
    return Locked(window, [&] {
      for (int i = 0; i < window.CountChildren(); ++i)
        if (auto button = Button(window.ChildAt(i), label))
          return !button->IsHidden() && button->IsEnabled() && button->Invoke() == B_OK;
      return false;
    });
  });
}
void Menu(BWindow &browser, uint32 command) {
  assert(Locked(browser, [&] {
    auto menu = static_cast<BMenuBar *>(browser.FindView("menu"));
    auto item = menu->FindItem(command);
    return item && item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK;
  }));
}
void Draft(BWindow &window, const char *expected, const char *replacement) {
  Click(window, "File comment…");
  Wait("comment editor", [&] {
    return Locked(window, [&] {
      auto name = static_cast<BTextControl *>(window.FindView("attribute name"));
      auto value = static_cast<BTextView *>(window.FindView("attribute value"));
      if (strcmp(name->Text(), "Media:Comment") || !value->IsEditable()) return false;
      assert(!name->IsEnabled() && !strcmp(value->Text(), expected));
      value->SetText(replacement);
      return true;
    });
  });
}
std::string Bytes(const fs::path &path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
bool HasComment(const fs::path &path, const std::string &expected) {
  BNode node(path.c_str());
  attr_info info;
  if (node.GetAttrInfo("Media:Comment", &info) != B_OK ||
      info.type != B_STRING_TYPE || info.size != off_t(expected.size() + 1)) return false;
  std::string bytes(info.size, '\0');
  return node.ReadAttr("Media:Comment", info.type, 0, bytes.data(), bytes.size()) == info.size &&
         bytes == expected + '\0';
}
}

int main() {
  BApplication app("application/x-vnd.Listi-file-comment-test");
  char pattern[] = "/boot/home/Listi-comment-XXXXXX";
  assert(mkdtemp(pattern));
  const fs::path fixture(pattern), root = fixture / "scope", source = root / "proof.png";
  assert(fs::create_directory(root));
  const std::string payload("image\0proof", 11);
  std::ofstream(source, std::ios::binary) << payload;
  std::ofstream(root / "other.png") << payload;
  BNode node(source.c_str());
  BNodeInfo info(&node);
  assert(info.SetType("image/png") == B_OK);
  int32 marker = 711;
  assert(node.WriteAttr("Listi:marker", B_INT32_TYPE, 0, &marker, sizeof(marker)) == sizeof(marker));

  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  BrowserRequest request;
  request.path = root.c_str();
  auto browser = CreateMainWindow(prefs, {}, {}, false, {}, false, request);
  browser->Show();
  Wait("select proof.png", [&] {
    return Locked(*browser, [&] {
      auto &pane = static_cast<Listi::PanelTools *>(browser->FindView("first panel tools"))->Files();
      if (pane.IsScanning() || root != pane.Path()) return false;
      pane.Activate();
      pane.MatchPattern("proof.png", true);
      return pane.Selected() == std::vector<std::string>{source.string()};
    });
  });
  Menu(*browser, kProperties);
  auto properties = Window(app, "Listi: Properties");
  Draft(*properties, "", "Longer original comment");
  Click(*properties, "Save comment");
  Wait("created native string", [&] { return HasComment(source, "Longer original comment"); });
  Draft(*properties, "Longer original comment", "Harbor light");
  Click(*properties, "Save comment");
  Wait("edited native string", [&] { return HasComment(source, "Harbor light"); });
  Draft(*properties, "Harbor light", "discard this");
  Click(*properties, "Discard draft");
  Wait("discard completed", [&] {
    return Locked(*properties, [&] {
      auto status = static_cast<BStringView *>(properties->FindView("property status"));
      return strstr(status->Text(), "Draft cleared") != nullptr;
    });
  });
  Draft(*properties, "Harbor light", "Harbor light");
  assert(properties->Lock() && properties->QuitRequested());
  properties->Quit();
  char mime[B_MIME_TYPE_LENGTH];
  int32 readback = 0;
  assert(HasComment(source, "Harbor light") && Bytes(source) == payload &&
         info.GetType(mime) == B_OK && !strcmp(mime, "image/png") &&
         node.ReadAttr("Listi:marker", B_INT32_TYPE, 0, &readback, sizeof(readback)) == sizeof(readback) &&
         readback == marker);
  puts("PASS Files > Properties > File comment: create, read, shorten and discard; independent native type, bytes, MIME and marker");

  // A matching sibling outside the scope must not appear in the search.
  const auto outside = fixture / "proof.png";
  std::ofstream(outside) << "out of scope";
  BNode sibling(outside.c_str());
  const char comment[] = "Harbor light";
  assert(sibling.WriteAttr("Media:Comment", B_STRING_TYPE, 0, comment, sizeof(comment)) == sizeof(comment));
  const char predicate[] = "(name==\"*.png\")&&(Media:Comment==\"Harbor light\")";
  node_ref identity;
  assert(node.GetNodeRef(&identity) == B_OK);
  BVolume volume(identity.device);
  BQuery query;
  assert(query.SetVolume(&volume) == B_OK && query.SetPredicate(predicate) == B_OK && query.Fetch() == B_OK);
  BEntry entry;
  BPath path;
  bool foundSource = false, foundSibling = false;
  status_t next;
  while ((next = query.GetNextEntry(&entry)) == B_OK) {
    assert(entry.GetPath(&path) == B_OK);
    if (source == path.Path()) foundSource = true;
    if (outside == path.Path()) foundSibling = true;
  }
  fprintf(stderr, "BQuery end=%d scope=%s source=%d outside=%d\n", int(next), root.c_str(), foundSource, foundSibling);
  assert(next == B_ENTRY_NOT_FOUND && foundSource && foundSibling);
  Menu(*browser, kSearch);
  auto search = Window(app, "Listi: Find files");
  assert(search->Lock());
  auto formula = static_cast<BCheckBox *>(search->FindView("bfs formula"));
  formula->SetValue(B_CONTROL_ON);
  assert(formula->Invoke() == B_OK);
  auto expression = static_cast<BTextControl *>(search->FindView("search expression"));
  expression->SetText(predicate);
  search->Unlock();
  Click(*search, "Search");
  std::string previousStatus;
  Wait("only the commented image in the scoped query", [&] {
    return Locked(*search, [&] {
      auto results = static_cast<Listi::SearchResultsView *>(search->FindView("search results"));
      auto status = static_cast<BStringView *>(search->FindView("search status"));
      if (previousStatus != status->Text()) {
        previousStatus = status->Text();
        fprintf(stderr, "scope=%s submitted=%s formula=%d expression=%s status=%s rows=%d\n",
                static_cast<BTextControl *>(search->FindView("search scope"))->Text(),
                static_cast<BStringView *>(search->FindView("result scope"))->Text(),
                int(formula->Value()), expression->Text(), status->Text(), int(results->CountRows()));
        for (int i = 0; i < results->CountRows(); ++i)
          fprintf(stderr, "row: %s/%s\n", static_cast<BStringField *>(results->RowAt(i)->GetField(1))->String(),
                  static_cast<BStringField *>(results->RowAt(i)->GetField(0))->String());
      }
      return strstr(status->Text(), "Complete snapshot") && results->CountRows() == 1 &&
             !strcmp(static_cast<BStringField *>(results->RowAt(0)->GetField(0))->String(), "proof.png") &&
             root == static_cast<BStringField *>(results->RowAt(0)->GetField(1))->String();
    });
  });
  assert(search->Lock());
  search->Quit();
  assert(browser->Lock());
  browser->Quit();
  puts("PASS Find files > BFS formula: comment and indexed name find only the tagged image");

  auto dest = root / "copies";
  assert(fs::create_directory(dest));
  auto result = Listi::Run({Listi::Action::Copy, {source.string()}, dest.string()}, {});
  assert(result.completed == 1 && result.errors.empty() && !result.copyLimitations &&
         Bytes(dest / "proof.png") == payload && HasComment(dest / "proof.png", "Harbor light"));
  puts("PASS BFS copy retains exact payload and typed comment");
  if (const char *fat = getenv("LISTI_TEST_FAT_DIR")) {
    std::string scratch = (fs::path(fat) / "Listi-comment-XXXXXX").string();
    assert(mkdtemp(scratch.data()));
    auto copy = fs::path(scratch) / "proof.png";
    bool confirmed = false;
    Listi::Hooks hooks;
    hooks.confirmFatCopy = [&](const auto &from, const auto &to) {
      confirmed = from == source && to == scratch;
      return confirmed;
    };
    result = Listi::Run({Listi::Action::Copy, {source.string()}, scratch}, hooks);
    for (const auto &error : result.errors) fprintf(stderr, "%s\n", error.c_str());
    BNode copied(copy.c_str());
    attr_info unused;
    assert(confirmed && result.completed == 1 && result.errors.empty() && result.copyLimitations &&
           copied.InitCheck() == B_OK && copied.GetAttrInfo("Media:Comment", &unused) != B_OK &&
           Bytes(copy) == payload && HasComment(source, "Harbor light"));
    printf("PASS FAT copy: %s; exact payload, no destination comment, source intact\n",
           result.outcomes.front().detail.c_str());
    fs::remove_all(scratch);
  }
  if (getenv("LISTI_KEEP_COMMENT_FIXTURE"))
    printf("Tracker fixture: %s\n", source.c_str());
  else
    fs::remove_all(fixture);
}
