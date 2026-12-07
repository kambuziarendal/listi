// SPDX-License-Identifier: MIT
#include "FileProperties.h"
#include "BulkRename.h"
#include "FileClipboard.h"
#include <Clipboard.h>
#include "FileDetails.h"
#include "Pane.h"
#include "FileListExportWindow.h"
#include <Entry.h>
#include <fcntl.h>
#include <RadioButton.h>
#include "PropertiesWindow.h"
#include <Application.h>
#include <Alert.h>
#include <fs_index.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Node.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <atomic>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <unistd.h>

namespace {
std::atomic_bool failNextRead{false};
std::atomic_int fixtureWrites{0};
}

Listi::PropertySnapshot RealRead(Listi::PropertySession *)
    asm("__real__ZN5Listi15PropertySession4ReadEv");
Listi::PropertySnapshot WrappedRead(Listi::PropertySession *session)
    asm("__wrap__ZN5Listi15PropertySession4ReadEv");
Listi::PropertySnapshot WrappedRead(Listi::PropertySession *session) {
  if (failNextRead.exchange(false))
    throw std::runtime_error("Injected properties refresh failure");
  return RealRead(session);
}

ssize_t RealWrite(BNode *, const char *, type_code, off_t, const void *, size_t)
    asm("__real__ZN5BNode9WriteAttrEPKcjlPKvm");
ssize_t WrappedWrite(BNode *, const char *, type_code, off_t, const void *, size_t)
    asm("__wrap__ZN5BNode9WriteAttrEPKcjlPKvm");
ssize_t WrappedWrite(BNode *node, const char *name, type_code type, off_t offset,
                     const void *data, size_t size) {
  if (BString(name) == "Listi:ui-label" || BString(name) == "Listi:ui-draft")
    ++fixtureWrites;
  return RealWrite(node, name, type, offset, data, size);
}

namespace {
constexpr const char *kLabel = "Listi:ui-label", *kNumber = "Listi:ui-number";

void Check(bool condition, const char *name) {
  if (!condition)
    throw std::runtime_error(name);
  std::cout << "PASS " << name << std::endl;
}

template <class F> bool Await(F condition) {
  const auto deadline = system_time() + 5000000;
  do {
    if (condition())
      return true;
    snooze(10000);
  } while (system_time() < deadline);
  return false;
}

struct Fixture {
  std::string root, first, second, third;
  std::vector<std::string> extra;
  Fixture() {
    char pattern[] = "/boot/home/listi-column-ui-XXXXXX";
    if (!mkdtemp(pattern))
      throw std::runtime_error("mkdtemp failed");
    root = pattern;
    first = root + "/first";
    second = root + "/second";
    third = root + "/third";
  }
  ~Fixture() {
    for (const auto &path : extra)
      unlink(path.c_str());
    unlink(first.c_str());
    unlink(second.c_str());
    unlink(third.c_str());
    rmdir(root.c_str());
  }
  void Extra(const char *name, type_code type, const char *value) {
    extra.push_back(root + "/" + name);
    std::ofstream(extra.back()) << "sort fixture";
    Listi::PropertySession file(extra.back());
    file.Save(nullptr, kNumber, type, value);
  }
};

struct WindowLock {
  BWindow *window;
  explicit WindowLock(BWindow *owner) : window(owner) {
    if (!window->Lock())
      throw std::runtime_error("could not lock test window");
  }
  ~WindowLock() { window->Unlock(); }
};

class Windows {
  std::vector<BMessenger> windows;

public:
  void Add(BWindow *window) { windows.emplace_back(window); }
  ~Windows() {
    for (auto it = windows.rbegin(); it != windows.rend(); ++it) {
      if (!it->LockTarget())
        continue;
      BLooper *looper = nullptr;
      it->Target(&looper);
      looper->Quit();
    }
  }
};

BButton *FindButton(BView *view, const char *label) {
  if (auto button = dynamic_cast<BButton *>(view))
    if (BString(button->Label()) == label)
      return button;
  for (int32 i = 0; i < view->CountChildren(); ++i)
    if (auto result = FindButton(view->ChildAt(i), label))
      return result;
  return nullptr;
}

bool Click(BWindow &window, const char *label) {
  for (int32 i = 0; i < window.CountChildren(); ++i)
    if (auto button = FindButton(window.ChildAt(i), label))
      return button->IsEnabled() && button->Invoke() == B_OK;
  return false;
}

BColumnListView &List(BView &scope, const char *name) {
  auto list = dynamic_cast<BColumnListView *>(scope.FindView(name));
  if (!list)
    throw std::runtime_error("missing native list");
  return *list;
}

std::string Cell(BRow &row, int32 column) {
  auto field = dynamic_cast<BStringField *>(row.GetField(column));
  return field ? field->String() : "";
}

int32 PropertyColumn(BColumnListView &list, const char *name) {
  for (int32 i = 0; i < list.CountColumns(); ++i) {
    auto *column = list.ColumnAt(i);
    BString title;
    column->GetColumnName(&title);
    if (title == name) return column->LogicalFieldNum();
  }
  throw std::runtime_error(std::string("Missing Properties column: ") + name);
}

void SelectAttribute(BColumnListView &list, const char *name) {
  for (int32 i = 0; i < list.CountRows(); ++i) {
    auto row = list.RowAt(i);
    if (Cell(*row, 0) == name) {
      list.DeselectAll();
      list.AddToSelection(row);
      return;
    }
  }
  throw std::runtime_error("attribute not found in Properties");
}

std::set<std::pair<std::string, std::string>> Values(BColumnListView &list) {
  std::set<std::pair<std::string, std::string>> values;
  for (int32 i = 0; i < list.CountRows(); ++i) {
    auto row = list.RowAt(i);
    const auto label = Cell(*row, 3);
    if (!label.empty())
      values.emplace(label, Cell(*row, 4));
  }
  return values;
}

void CheckOptionalDates(Pane &owner, const Preferences &prefs) {
  PaneModel model;
  for (const char *name : {"epoch", "unknown", "pre-epoch"}) {
    auto row = std::make_unique<PaneEntry>();
    row->name = row->path = name;
    row->modifiedKnown = row->name != "unknown";
    row->modified = row->name == "pre-epoch" ? -1 : 0;
    model.Add(std::move(row));
  }
  model.Filter("");
  model.Sort({2, true});
  Check(model.Visible()[0]->name == "unknown" && model.Visible()[1]->name == "pre-epoch",
        "model separates missing dates from both epoch and older dates");
  auto *window = new BWindow(BRect(60, 60, 800, 360), "Optional file dates", B_TITLED_WINDOW, 0);
  auto *details = CreateFileDetails(&owner, &model, prefs);
  BLayoutBuilder::Group<>(window, B_VERTICAL).Add(details);
  details->Append(0);
  window->Show();
  window->Lock();
  auto &list = List(*details, "files");
  auto *date = list.ColumnAt(2);
  BDateField *epoch = nullptr, *unknown = nullptr, *older = nullptr;
  for (int i = 0; i < list.CountRows(); ++i) {
    auto *row = list.RowAt(i);
    const std::string name = static_cast<BStringField *>(row->GetField(0))->String();
    auto *field = static_cast<BDateField *>(row->GetField(2));
    date->DrawField(field, BRect(0, 0, 270, 25), list.ScrollView());
    if (name == "epoch") epoch = field;
    if (name == "unknown") unknown = field;
    if (name == "pre-epoch") older = field;
  }
  Check(epoch && unknown && older && *epoch->ClippedString() && !*unknown->ClippedString(),
        "Details formats epoch but leaves an unknown timestamp blank");
  Check(date->CompareFields(unknown, older) < 0 && date->CompareFields(epoch, unknown) > 0 &&
        date->CompareFields(older, epoch) < 0, "native column orders unknown separately from dates");
  window->Quit();
}

bool ContainsStatus(BWindow &window, const char *text) {
  auto status = dynamic_cast<BStringView *>(window.FindView("property status"));
  return status && BString(status->Text()).FindFirst(text) >= 0;
}
}

int main() {
  BApplication app("application/x-vnd.Listi-AttributeColumnsUITest");
  try {
    Fixture f;
    Windows windows;
    std::ofstream(f.first) << "first is larger";
    std::ofstream(f.second) << "second";
    std::ofstream(f.third) << "third";
    Check(chmod(f.first.c_str(), 0644) == 0, "set known starting permissions");
    Listi::PropertySession first(f.first), second(f.second);
    first.Save(nullptr, kLabel, B_STRING_TYPE, "alpha");
    first.Save(nullptr, kNumber, B_INT32_TYPE, "-14");
    second.Save(nullptr, kLabel, B_STRING_TYPE, "");

    const std::string longPrefix(199, 'a');
    first.Save(nullptr, "test:two-byte", B_STRING_TYPE, longPrefix + "Øtail");
    first.Save(nullptr, "test:four-byte", B_STRING_TYPE, longPrefix + "🌍tail");
    const std::vector<std::pair<std::string, time_t>> dates = {
        {f.first, -2208988800LL}, {f.second, 0}, {f.third, 946684800}};
    for (const auto &[path, date] : dates) {
      const timespec times[2] = {{date, 0}, {date, 0}};
      Check(utimensat(AT_FDCWD, path.c_str(), times, 0) == 0, "set chronology fixture");
    }
    Preferences prefs;
    prefs.folderViews[f.root].mode = 1; // Same remembered Icons view in both panes.
    auto left = new Pane(0, prefs);
    auto right = new Pane(1, prefs);
    auto browser = new BWindow(BRect(20, 40, 1000, 520), "Columns UI fixture",
                               B_TITLED_WINDOW, 0);
    BLayoutBuilder::Group<>(browser, B_HORIZONTAL).Add(left).Add(right);
    windows.Add(browser);
    browser->Show();
    {
      WindowLock lock(browser);
      left->Navigate(f.root.c_str());
      right->Navigate(f.root.c_str());
    }
    Check(Await([&] {
            WindowLock lock(browser);
            return !left->IsScanning() && !right->IsScanning() &&
                   left->CurrentView() == 1 && right->CurrentView() == 1 &&
                   f.root == left->Path() && f.root == right->Path();
          }),
          "both panes start in their shared remembered Icons view");

    CheckOptionalDates(*left, prefs);
    const int setupWrites = fixtureWrites.load();
    const auto device = first.Read().stat.st_dev;
    index_info beforeIndex{};
    const bool hadIndex = fs_stat_index(device, kLabel, &beforeIndex) == 0;
    Check(hadIndex || errno == ENOENT, "read the prior volume index state");
    OpenFileProperties(f.first, BMessenger(left));
    BWindow *properties = nullptr;
    for (int32 i = 0; i < app.CountWindows(); ++i) {
      auto candidate = app.WindowAt(i);
      if (candidate && BString(candidate->Title()) == "Listi: Properties") {
        properties = candidate;
        break;
      }
    }
    Check(properties != nullptr, "actual native Properties window opened");
    windows.Add(properties);
    Check(Await([&] {
            WindowLock lock(properties);
            return ContainsStatus(*properties, "Properties loaded.");
          }),
          "Properties read both stored synthetic attributes");
    {
      WindowLock lock(properties);
      auto attributes = dynamic_cast<BColumnListView *>(
          properties->FindView("property attributes"));
      Check(attributes != nullptr, "Properties exposes its attribute list");
      const auto preview = PropertyColumn(*attributes, "Value / preview");
      const auto bytes = PropertyColumn(*attributes, "Bytes");
      BNode storedAttributes(f.first.c_str());
      for (const auto &sample : {std::make_pair("test:two-byte", "Øtail"),
                                 std::make_pair("test:four-byte", "🌍tail")}) {
        SelectAttribute(*attributes, sample.first);
        auto *row = attributes->CurrentSelection();
        Check(Cell(*row, preview) == longPrefix + "...",
              "Properties truncates the preview before a multibyte glyph");
        const auto expected = longPrefix + sample.second;
        auto *size = dynamic_cast<BSizeField *>(row->GetField(bytes));
        BString stored;
        Check(size && size->Size() == off_t(expected.size() + 1) &&
                  storedAttributes.ReadAttrString(sample.first, &stored) == B_OK && stored == expected.c_str(),
              "Properties shows the full byte count and leaves the stored string intact");
      }
      SelectAttribute(*attributes, kLabel);
      auto permissions = dynamic_cast<BTextControl *>(
          properties->FindView("property permissions"));
      BMessage edit('pred'), create('prnw'), save('prsv');
      properties->MessageReceived(&edit);
      Check(permissions && permissions->IsEnabled(),
            "inspecting an unchanged attribute leaves permission editing available");
      properties->MessageReceived(&create);
      auto key = dynamic_cast<BTextControl *>(properties->FindView("attribute name"));
      auto value = dynamic_cast<BTextView *>(properties->FindView("attribute value"));
      Check(key && value, "new attribute editor is available");
      key->SetText("Listi:ui-draft");
      value->SetText("saved independently");
      permissions->SetText("0600");
      // Changing mode elsewhere must not rebase the pending permission edit.
      Check(chmod(f.first.c_str(), 0640) == 0, "simulate external permission edit");
      failNextRead = true;
      properties->MessageReceived(&save);
    }
    Check(Await([&] {
      WindowLock lock(properties);
      return ContainsStatus(*properties, "Metadata saved, but refresh failed");
    }), "attribute write and subsequent read failure are reported separately");
    {
      WindowLock lock(properties);
      auto mode = dynamic_cast<BTextControl *>(properties->FindView("property permissions"));
      BNode stored(f.first.c_str());
      Check(Listi::AttributeCell(stored, "Listi:ui-draft") == "saved independently" &&
                mode && std::string(mode->Text()) == "0600" &&
                fixtureWrites == setupWrites + 1 && !properties->QuitRequested(),
            "saved attribute is on disk; only the unrelated permission draft blocks closing");
      Check(Click(*properties, "Refresh"), "retry the read with a pending permission draft");
    }
    Check(Await([&] {
            WindowLock lock(properties);
            return ContainsStatus(*properties, "Attribute saved.");
          }), "two drafts allow the attribute to be saved first");
    {
      WindowLock lock(properties);
      auto permissions = dynamic_cast<BTextControl *>(
          properties->FindView("property permissions"));
      Check(permissions->IsEnabled() && std::string(permissions->Text()) == "0600",
            "attribute refresh preserves the pending permission text");
      BMessage apply('prpm');
      properties->MessageReceived(&apply);
    }
    Check(Await([&] {
            WindowLock lock(properties);
            return ContainsStatus(*properties, "Permissions changed");
          }), "permission draft retains its original expected mode");
    {
      WindowLock lock(properties);
      BMessage discard('prdc');
      properties->MessageReceived(&discard);
      SelectAttribute(*dynamic_cast<BColumnListView *>(
                          properties->FindView("property attributes")), kLabel);
      Check(Click(*properties, "Make searchable…"), "index action asks before making the volume searchable");
    }
    Check(Await([&] {
            for (int32 i = 0; i < app.CountWindows(); ++i) {
              auto alert = dynamic_cast<BAlert *>(app.WindowAt(i));
              if (!alert || alert->LockWithTimeout(100000) != B_OK) continue;
              auto cancel = alert->ButtonAt(0);
              bool ok = !alert->IsHidden() && cancel && cancel->IsDefault() &&
                        cancel->Invoke() == B_OK;
              alert->Unlock();
              if (ok) return true;
            }
            return false;
          }), "cancel the default choice in the native volume confirmation");
    {
      WindowLock lock(properties);
      index_info info;
      const bool hasIndex = fs_stat_index(device, kLabel, &info) == 0;
      Check(hasIndex == hadIndex && (hasIndex ? info.type == beforeIndex.type : errno == ENOENT),
            "cancelling the volume action leaves indexes untouched");
      Check(Click(*properties, "Show in Details"),
            "selected string attribute is sent to the originating pane");
    }
    Check(
        Await([&] {
          WindowLock lock(browser);
          auto &list = List(*left, "files");
          return !left->IsScanning() && left->CurrentView() == 0 &&
                 left->PaneOverride() == -1 && right->CurrentView() == 1 &&
                 List(*right, "files").CountColumns() == 3 &&
                 list.CountColumns() == 5 &&
                 Values(list) ==
                     std::set<std::pair<std::string, std::string>>{
                         {"alpha", "Draft"}, {"(empty)", "Draft"}, {"(missing)", "Draft"}};
        }),
        "Details shows stored, empty and absent values without changing the other pane");

    {
      WindowLock lock(properties);
      Check(Click(*properties, "Edit selected"),
            "editable attribute can still be opened");
    }
    Check(
        Await([&] {
          WindowLock lock(properties);
          auto editor = dynamic_cast<BTextView *>(
              properties->FindView("attribute value"));
          if (!editor || !editor->IsEditable() ||
              BString(editor->Text()) != "alpha")
            return false;
          editor->SetText("edited");
          auto attributes = static_cast<BColumnListView *>(
              properties->FindView("property attributes"));
          SelectAttribute(*attributes, kNumber);
          return Click(*properties, "Show in Details");
        }),
        "a second column can be requested without discarding an open edit draft");
    Check(
        Await([&] {
          WindowLock lock(browser);
          auto &list = List(*left, "files");
          if (left->IsScanning() || list.CountColumns() != 6)
            return false;
          return Values(list) == std::set<std::pair<std::string, std::string>>{
                                     {"alpha", "-14"},
                                     {"(empty)", "(missing)"},
                                     {"(missing)", "(missing)"}};
        }),
        "both columns show the matching typed attributes for each native row");
    second.Save(nullptr, kNumber, B_INT32_TYPE, "2");
    Listi::PropertySession(f.third).Save(nullptr, kNumber, B_INT32_TYPE, "10");
    f.Extra("string-negative", B_STRING_TYPE, "-14");
    f.Extra("string-ten", B_STRING_TYPE, "10");
    f.Extra("string-two", B_STRING_TYPE, "2");
    f.Extra("wide-first", B_UINT64_TYPE, "18446744073709551615");
    f.Extra("wide-second", B_UINT64_TYPE, "18446744073709551614");
    {
      WindowLock lock(browser);
      left->Reload();
    }
    Check(
        Await([&] {
          WindowLock lock(browser);
          auto &list = List(*left, "files");
          return !left->IsScanning() && list.CountRows() == 9;
        }),
        "refreshed Details contains both numeric and numeric-looking string cells");
    {
      WindowLock lock(browser);
      auto &list = List(*left, "files");
      auto attribute = list.ColumnAt(4);
      list.SetSortColumn(attribute, false, true);
      BMessage state;
      list.SaveState(&state);
      Check(state.GetInt32("sortID", -1) == 4,
            "the native Details list is sorted by an attribute column");
    }
    Check(
        Await([&] {
          WindowLock lock(browser);
          auto &list = List(*left, "files");
          std::vector<std::string> ordered;
          for (int32 i = 0; i < list.CountRows(); ++i) {
            auto cell = Cell(*list.RowAt(i), 4);
            if (!cell.empty())
              ordered.push_back(std::move(cell));
          }
          return ordered == std::vector<std::string>{"-14",
                                                     "2",
                                                     "10",
                                                     "18446744073709551614",
                                                     "18446744073709551615",
                                                     "-14",
                                                     "10",
                                                     "2"};
        }),
        "numbers sort by value including exact uint64, while strings sort as text");
    for (bool selectedOnly : {false, true}) {
      std::vector<std::string> names;
      {
        WindowLock lock(browser);
        auto &list = List(*left, "files");
        list.DeselectAll();
        for (int32 i = 0; i < list.CountRows(); ++i) {
          const std::string name = Cell(*list.RowAt(i), 0);
          if (name == "..") continue;
          if (i % 2) list.AddToSelection(list.RowAt(i));
          if (!selectedOnly || i % 2) names.push_back(name);
        }
        // Haiku's programmatic AddToSelection changes the outline only. A
        // user gesture also notifies the pane, which owns the export selection.
        list.SelectionChanged();
        if (selectedOnly)
          Check(left->Selected().size() == names.size(), "pane received selected rows");
        Listi::ShowFileListExport(*left);
      }
      BWindow *exporter = nullptr;
      for (int32 i = 0; i < app.CountWindows(); ++i)
        if (std::string(app.WindowAt(i)->Title()) == "Export file list")
          exporter = app.WindowAt(i);
      Check(exporter != nullptr, "export dialog opened");
      const std::string leaf = selectedOnly ? "listi-selected.csv" : "listi-visible.csv";
      // Save outside the watched fixture so the first export cannot change the second.
      const std::string output = f.root + "-" + leaf;
      f.extra.push_back(output);
      {
        WindowLock lock(exporter);
        auto radio = static_cast<BRadioButton *>(exporter->FindView(selectedOnly ? "selected" : "all"));
        radio->SetValue(B_CONTROL_ON);
        BMessage refresh('scop');
        exporter->MessageReceived(&refresh);
        auto preview = static_cast<BTextView *>(exporter->FindView("preview"));
        std::string sample = preview->Text();
        size_t at = 0;
        for (size_t i = 0; i < std::min(size_t(3), names.size()); ++i) {
          at = sample.find("\"" + names[i] + "\",", at);
          Check(at != std::string::npos, "preview follows panel order");
          ++at;
        }
        entry_ref folder;
        Check(get_ref_for_path("/boot/home", &folder) == B_OK, "CSV output folder");
        BMessage save(B_SAVE_REQUESTED);
        save.AddRef("directory", &folder);
        save.AddString("name", output.substr(output.rfind('/') + 1).c_str());
        exporter->MessageReceived(&save);
      }
      std::ifstream saved(output);
      std::string line;
      Check(bool(std::getline(saved, line)), "CSV header saved");
      for (const auto &name : names)
        Check(std::getline(saved, line) && line.find("\"" + name + "\",") == 0,
              "saved CSV follows panel order");
      Check(!std::getline(saved, line), "no extra CSV rows");
    }
    BClipboard pathsClipboard("Listi-column-order-test");
    for (bool ascending : {true, false}) {
      const auto expected = ascending ? std::vector<std::string>{f.second, f.first}
                                      : std::vector<std::string>{f.first, f.second};
      for (bool header : {true, false}) {
        {
          WindowLock lock(browser);
          auto &list = List(*left, "files");
          left->Sort({0, true});
          if (header)
            list.SetSortColumn(list.ColumnAt(1), false, ascending);
          else
            left->Sort({1, ascending});
        }
        Check(Await([&] {
          WindowLock lock(browser);
          std::vector<std::string> visible;
          for (const auto *row : left->DisplayedRows())
            if (row->path == f.first || row->path == f.second)
              visible.push_back(row->path);
          return visible == expected;
        }), "native header and menu size sort order settles");
        WindowLock lock(browser);
        auto &list = List(*left, "files");
        list.DeselectAll();
        for (int32 i = 0; i < list.CountRows(); ++i) {
          auto *row = list.RowAt(i);
          if (Cell(*row, 0) == "first" || Cell(*row, 0) == "second")
            list.AddToSelection(row);
        }
        list.SelectionChanged();
        const auto selected = left->Selected();
        Listi::BulkRenameOptions options;
        options.number = true;
        auto job = Listi::FreezeBulkRename(f.root, selected, left->SelectedLocalIdentities());
        const auto preview = Listi::PreviewBulkRename(job, options);
        Check(preview.rows.size() == 2 && preview.rows[0].after == Listi::Leaf(expected[0]) + " 1" &&
              preview.rows[1].after == Listi::Leaf(expected[1]) + " 2",
              "Bulk Rename numbering matches the visible size order");
        Listi::PutPathsAsText(selected, &pathsClipboard);
        Check(Listi::ReadClipboardText(&pathsClipboard) == expected[0] + "\n" + expected[1],
              "Copy Paths matches the visible size order");
      }
    }
    for (bool ascending : {true, false}) {
      {
        WindowLock lock(browser);
        left->Sort({2, ascending});
      }
      Check(Await([&] {
        WindowLock lock(browser);
        std::vector<std::string> paths;
        for (const auto *entry : left->DisplayedRows())
          if (entry->path == f.first || entry->path == f.second || entry->path == f.third)
            paths.push_back(entry->path);
        const std::vector<std::string> expected = ascending
            ? std::vector<std::string>{f.first, f.second, f.third}
            : std::vector<std::string>{f.third, f.second, f.first};
        return paths == expected;
      }), "Details sorts 1900, 1970 and 2000 chronologically");
    }
    {
      WindowLock lock(browser);
      auto display = dynamic_cast<BMenuField *>(left->FindView("display mode"));
      auto clear = display
                       ? display->Menu()->FindItem("Clear attribute columns")
                       : nullptr;
      Check(clear && static_cast<BInvoker *>(clear)->Invoke() == B_OK,
            "clear via the actual pane menu item");
    }
    Check(
        Await([&] {
          WindowLock lock(browser);
          auto &list = List(*left, "files");
          BMessage state;
          list.SaveState(&state);
          return !left->IsScanning() && left->CurrentView() == 1 &&
                 right->CurrentView() == 1 && list.CountColumns() == 3 &&
                 state.GetInt32("sortID", -1) == 2 && !state.GetBool("sortascending", true) &&
                 List(*right, "files").CountColumns() == 3;
        }),
        "clearing custom columns restores the remembered view without changing a standard primary sort");

    BNode node(f.first.c_str());
    Check(Listi::AttributeCell(node, kLabel) == "alpha",
          "showing, sorting and clearing columns did not write the draft");
    {
      WindowLock lock(properties);
      auto editor =
          dynamic_cast<BTextView *>(properties->FindView("attribute value"));
      Check(editor && editor->IsEditable() &&
                BString(editor->Text()) == "edited",
            "editable Properties draft remains intact");
      failNextRead = true;
      Check(Click(*properties, "Save attribute"),
            "draft saves through Properties");
    }
    Check(Await([&] {
      WindowLock lock(properties);
      return ContainsStatus(*properties, "Metadata saved, but refresh failed");
    }), "existing attribute saved even when its refreshed snapshot is unavailable");
    {
      WindowLock lock(properties);
      Check(Listi::AttributeCell(node, kLabel) == "edited" && fixtureWrites == setupWrites + 2 &&
                properties->QuitRequested() && !Click(*properties, "Save attribute"),
            "a saved edit is not a pending draft or eligible for another Save");
      BMessage discard('prdc');
      properties->MessageReceived(&discard);
      Check(ContainsStatus(*properties, "Saved changes remain on disk") &&
                Click(*properties, "Refresh"), "Discard never claims to undo the saved value; Refresh retries");
    }
    Check(Await([&] {
            WindowLock lock(properties);
            return ContainsStatus(*properties, "Properties loaded.") &&
                   Listi::AttributeCell(node, kLabel) == "edited" &&
                   Listi::AttributeCell(node, kNumber) == "-14" &&
                   fixtureWrites == setupWrites + 2;
          }),
          "read-only retry reloads the saved edit without a second attribute write");
    {
      WindowLock lock(properties);
      auto *list = dynamic_cast<BColumnListView *>(
          properties->FindView("property attributes"));
      SelectAttribute(*list, kLabel);
      Check(Cell(*list->CurrentSelection(), PropertyColumn(*list, "Value / preview")) == "edited",
            "Properties displays the newly committed value after retry");
      list->SetFocusRow(list->CurrentSelection(), true);
      Check(chmod(f.first.c_str(), 0064) == 0, "set a mode with no owner bits");
      BMessage refresh('prrf');
      properties->MessageReceived(&refresh);
    }
    Check(Await([&] {
            WindowLock lock(properties);
            if (!ContainsStatus(*properties, "Properties loaded."))
              return false;
            auto *list = dynamic_cast<BColumnListView *>(
                properties->FindView("property attributes"));
            auto *selection = list->CurrentSelection();
            return selection && list->FocusRow() == selection &&
                   Cell(*selection, 0) == kLabel;
          }), "refresh keeps the selected attribute and its live keyboard row");
    {
      WindowLock lock(properties);
      auto *mode = dynamic_cast<BTextControl *>(
          properties->FindView("property permissions"));
      Check(mode && std::string(mode->Text()) == "064",
            "mode with no owner bits is displayed as three octal digits");
      BMessage apply('prpm');
      properties->MessageReceived(&apply);
    }
    Check(Await([&] {
            WindowLock lock(properties);
            return ContainsStatus(*properties, "Properties loaded.");
          }), "Apply accepts the unchanged permission text");
    Fixture other;
    {
      WindowLock lock(browser);
      auto &view = prefs.folderViews.at(f.root);
      view = {0, PaneSort{3, false}, kNumber};
      view.columns = std::vector<std::string>{kLabel, kNumber};
      prefs.folderViews[other.root] = {0, PaneSort{0, true}, {}};
      right->SetFolderViews(prefs.folderViews);
      right->Navigate(other.root.c_str());
    }
    Check(Await([&] {
      WindowLock lock(browser);
      return !right->IsScanning() && right->LocationValid() && other.root == right->Path();
    }), "control folder opens before the remembered attribute visit");
    {
      WindowLock lock(browser);
      right->Navigate(f.root.c_str());
    }
    Check(Await([&] {
      WindowLock lock(browser);
      auto &list = List(*right, "files");
      if (right->IsScanning() || list.CountColumns() != 6) return false;
      BString label, title;
      list.ColumnAt(3)->GetColumnName(&label);
      list.ColumnAt(4)->GetColumnName(&title);
      std::vector<std::string> paths;
      for (const auto *entry : right->DisplayedRows())
        if (entry->path == f.first || entry->path == f.second || entry->path == f.third)
          paths.push_back(entry->path);
      return label == kLabel && title == kNumber && paths == std::vector<std::string>{f.third, f.second, f.first};
    }), "visible nonsorting column is restored alongside the numeric descending primary");
    {
      WindowLock lock(browser);
      right->Navigate(other.root.c_str());
    }
    Check(Await([&] {
      WindowLock lock(browser);
      return !right->IsScanning() && List(*right, "files").CountColumns() == 4 &&
             right->Sorting().column == 0 && right->Sorting().ascending;
    }), "folder-only attribute does not leak into the control folder");
    Fixture grouped;
    const std::vector<std::pair<std::string, unsigned>> files{
        {"a.txt", 1}, {"b.png", 2}, {"c.TXT", 3}, {"d.png", 4}};
    for (const auto &[name, bytes] : files) {
      grouped.extra.push_back(grouped.root + "/" + name);
      std::ofstream(grouped.extra.back()) << std::string(bytes, 'x');
    }
    {
      WindowLock lock(browser);
      auto &view = prefs.folderViews[grouped.root];
      view.mode = 0;
      view.groupByType = true;
      view.sorting = PaneSort{1, true};
      right->SetFolderViews(prefs.folderViews);
      right->Navigate(grouped.root.c_str());
    }
    auto fileOrder = [&](const std::vector<std::string> &expected) {
      return Await([&] {
        WindowLock lock(browser);
        if (right->IsScanning() || !right->LocationValid() || right->Path() != grouped.root)
          return false;
        std::vector<std::string> actual;
        for (const auto *entry : right->DisplayedRows())
          if (!entry->parent) actual.push_back(entry->name);
        return actual == expected;
      });
    };
    Check(fileOrder({"b.png", "d.png", "a.txt", "c.TXT"}),
          "grouped Details keeps case-folded types together and sorts sizes within each group");
    {
      WindowLock lock(browser);
      right->Sort({1, false});
    }
    Check(fileOrder({"c.TXT", "a.txt", "d.png", "b.png"}),
          "descending size preserves contiguous type groups and reverses each group's internal order");
    FolderView named;
    {
      WindowLock lock(browser);
      named = right->CaptureFolderLayout();
    }
    {
      WindowLock lock(browser);
      BMessage toggle(kGroupByType);
      right->MessageReceived(&toggle);
    }
    Check(fileOrder({"d.png", "c.TXT", "b.png", "a.txt"}),
          "turning off grouping restores the full size order without changing its direction");
    {
      WindowLock lock(browser);
      right->ApplyFolderLayout(named);
    }
    Check(fileOrder({"c.TXT", "a.txt", "d.png", "b.png"}),
          "applying the captured layout restores grouping and its independent primary size order");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "FAIL: " << error.what() << std::endl;
    return 1;
  }
}
