// SPDX-License-Identifier: MIT
#include "FileSearch.h"
#include "SavedSearches.h"
#include "SearchResultsView.h"
#include "SearchWindow.h"
#include "Shelf.h"
#include <stdexcept>
#include "SearchWorker.h"
#include "VirtualFile.h"
#include <Application.h>
#include <Button.h>
#include <ColumnTypes.h>
#include <Node.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <cstring>
#include <fstream>
#include <fs_attr.h>
#include <map>
#include <sys/stat.h>
#include <unistd.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <cassert>
#include <cstdio>
#include <string>

static void PreviewSelectedAttributes(BApplication &app) {
  char root[] = "/boot/home/Listi-attribute-preview-XXXXXX";
  assert(mkdtemp(root));
  const char *attr = "test:preview";
  std::vector<Listi::SearchHit> hits;
  for (const char *leaf : {"empty", "missing", "conflict", "replaced", "unselected"}) {
    const std::string path = std::string(root) + "/" + leaf;
    assert(std::ofstream(path) << leaf);
    struct stat st;
    assert(lstat(path.c_str(), &st) == 0);
    hits.push_back({path, int64(st.st_dev), int64(st.st_ino)});
  }
  const int32 number = 17;
  assert(BNode(hits[0].path.c_str()).WriteAttr(attr, B_STRING_TYPE, 0, "", 1) == 1);
  assert(BNode(hits[2].path.c_str()).WriteAttr(attr, B_INT32_TYPE, 0, &number, 4) == 4);
  assert(BNode(hits[4].path.c_str()).WriteAttr(attr, B_STRING_TYPE, 0, "keep", 5) == 5);
  const auto original = hits[3].path + ".original";
  assert(rename(hits[3].path.c_str(), original.c_str()) == 0);
  assert(std::ofstream(hits[3].path) << "replacement");

  auto host = new BWindow(BRect(40, 40, 800, 560), "Find files fixture", B_TITLED_WINDOW, 0);
  auto search = CreatePanelSearch(BMessenger(), 0, root, Listi::SavedSearches().Message());
  host->AddChild(search);
  host->Show();
  assert(host->Lock());
  auto list = dynamic_cast<Listi::SearchResultsView *>(search->FindView("search results"));
  auto open = dynamic_cast<BButton *>(search->FindView("preview search attributes"));
  assert(list && open);
  for (const auto &hit : hits) list->Add(hit);
  for (int i = 0; i < 4; ++i) list->AddToSelection(list->RowAt(i));
  list->Order(2);
  assert(list->SelectedHits().size() == 4 && !list->SelectedHit());
  bool rejectedReplacement = false;
  try {
    list->CollectionSnapshot();
  } catch (const std::runtime_error &) {
    rejectedReplacement = true;
  }
  assert(rejectedReplacement);
  BMessage changed(Listi::kSearchResultPicked);
  search->MessageReceived(&changed);
  assert(open->IsEnabled() && static_cast<BInvoker *>(open)->Invoke() == B_OK);
  host->Unlock();

  BWindow *dialog = nullptr;
  for (int i = 0; i < 200 && !dialog; ++i) {
    for (int j = 0; j < app.CountWindows(); ++j) {
      auto window = app.WindowAt(j);
      if (window && !strcmp(window->Title(), "Preview search attributes")) dialog = window;
    }
    if (!dialog) snooze(10000);
  }
  assert(dialog && dialog->Lock());
  auto field = dynamic_cast<BTextControl *>(dialog->FindView("preview attribute name"));
  auto proposed = dynamic_cast<BTextControl *>(dialog->FindView("preview attribute value"));
  auto preview = dynamic_cast<BButton *>(dialog->FindView("read attribute preview"));
  auto rows = dynamic_cast<BColumnListView *>(dialog->FindView("attribute preview rows"));
  auto cancel = dynamic_cast<BButton *>(dialog->FindView("cancel attribute preview"));
  assert(field && proposed && preview && rows && cancel);
  field->SetText(attr);
  proposed->SetText("new");
  assert(static_cast<BInvoker *>(preview)->Invoke() == B_OK);
  for (int i = 0; i < 300 && rows->CountRows() != 4; ++i) {
    dialog->Unlock();
    snooze(10000);
    assert(dialog->Lock());
  }
  assert(rows->CountRows() == 4);
  std::map<std::string, std::pair<std::string, std::string>> seen;
  for (int i = 0; i < rows->CountRows(); ++i) {
    auto cell = [&](int col) { return std::string(static_cast<BStringField *>(rows->RowAt(i)->GetField(col))->String()); };
    assert(cell(2) == "String: \"new\"");
    seen[cell(0)] = {cell(1), cell(3)};
  }
  assert(seen.size() == 4 && !seen.count(hits[4].path));
  assert(seen.at(hits[0].path).first == "String: \"\"");
  assert(seen.at(hits[1].path).first == "(missing)");
  assert(seen.at(hits[2].path) == std::make_pair(std::string("Int32: 17"), std::string("Type conflict; no conversion")));
  assert(seen.at(hits[3].path).first == "(unavailable)");
  assert(seen.at(hits[3].path).second.find("replaced") != std::string::npos);
  auto picker = dynamic_cast<BMenuField *>(dialog->FindView("preview attribute type"));
  assert(picker && picker->Menu());
  auto integer = picker->Menu()->FindItem("Int32");
  assert(integer && static_cast<BInvoker *>(integer)->Invoke() == B_OK);
  proposed->SetText("23");
  assert(static_cast<BInvoker *>(preview)->Invoke() == B_OK);
  bool sawInteger = false;
  for (int i = 0; i < 300 && !sawInteger; ++i) {
    dialog->Unlock();
    snooze(10000);
    assert(dialog->Lock());
    if (rows->CountRows() == 4) {
      for (int j = 0; j < rows->CountRows(); ++j) {
        auto row = rows->RowAt(j);
        if (std::string(static_cast<BStringField *>(row->GetField(0))->String()) == hits[2].path)
          sawInteger = std::string(static_cast<BStringField *>(row->GetField(2))->String()) == "Int32: 23" &&
                       std::string(static_cast<BStringField *>(row->GetField(3))->String()) == "Same type";
      }
    }
  }
  assert(sawInteger);
  BMessenger closeCheck(dialog);
  assert(static_cast<BInvoker *>(cancel)->Invoke() == B_OK);
  dialog->Unlock();
  for (int i = 0; i < 200 && closeCheck.IsValid(); ++i) snooze(10000);
  assert(!closeCheck.IsValid());
  assert(host->Lock());
  host->Quit();

  for (size_t i = 0; i < hits.size(); ++i) {
    const auto &hit = hits[i];
    BNode node(hit.path.c_str());
    attr_info info;
    if (i == 1 || i == 3) {
      assert(node.GetAttrInfo(attr, &info) == B_ENTRY_NOT_FOUND);
    } else {
      assert(node.GetAttrInfo(attr, &info) == B_OK);
      if (i == 2) {
        int32 n = 0;
        assert(info.type == B_INT32_TYPE && info.size == 4 &&
               node.ReadAttr(attr, info.type, 0, &n, 4) == 4 && n == number);
      } else {
        char bytes[5];
        const char *expected = i == 0 ? "" : "keep";
        assert(info.type == B_STRING_TYPE && info.size == off_t(strlen(expected) + 1));
        assert(node.ReadAttr(attr, info.type, 0, bytes, info.size) == info.size);
        assert(memcmp(bytes, expected, info.size) == 0);
      }
    }
    std::ifstream file(hit.path);
    std::string content;
    std::getline(file, content);
    assert(content == (i == 3 ? "replacement" : hit.path.substr(hit.path.rfind('/') + 1)));
    assert(unlink(hit.path.c_str()) == 0);
  }
  assert(unlink(original.c_str()) == 0 && rmdir(root) == 0);
  puts("Search action previews only selected, identity-checked BFS attributes; Cancel preserves all files");
}

static void ApplySelectedAttributes(BApplication &app) {
  char root[] = "/boot/home/Listi-apply-attributes-XXXXXX";
  assert(mkdtemp(root));
  auto path = [&](const std::string &leaf) { return std::string(root) + "/" + leaf; };
  const char *attr = "test:batch";
  const std::vector<std::string> names{"hit-existing","hit-missing","hit-changed","hit-replaced",
                                        "hit-appeared","hit-conflict","hit-unselected"};
  for (const auto &leaf : names) assert(std::ofstream(path(leaf)) << leaf);
  auto writeNumber = [&](const std::string &leaf, int32 n) {
    assert(BNode(path(leaf).c_str()).WriteAttr(attr, B_INT32_TYPE, 0, &n, sizeof(n)) == sizeof(n));
  };
  writeNumber("hit-existing", 12);
  writeNumber("hit-changed", 45);
  writeNumber("hit-replaced", 67);
  writeNumber("hit-unselected", 89);
  assert(BNode(path("hit-conflict").c_str()).WriteAttr(attr, B_STRING_TYPE, 0, "old", 4) == 4);
  BMessenger find = OpenFileSearch(BMessenger(), 0, root, Listi::SavedSearches().Message());
  assert(find.LockTarget());
  BLooper *looper = nullptr;
  find.Target(&looper);
  auto *window = dynamic_cast<BWindow *>(looper);
  assert(window);
  auto *list = dynamic_cast<Listi::SearchResultsView *>(window->FindView("search results"));
  auto *expression = dynamic_cast<BTextControl *>(window->FindView("search expression"));
  auto *start = dynamic_cast<BButton *>(window->FindView("start search"));
  auto *open = dynamic_cast<BButton *>(window->FindView("preview search attributes"));
  auto *searchStatus = dynamic_cast<BStringView *>(window->FindView("search status"));
  auto *search = window->FindView("file search");
  assert(list && expression && start && open && searchStatus && search);
  auto invoke = [](BInvoker *control) { assert(control->Invoke() == B_OK); };
  auto waitFor = [](BWindow *locked, auto ready) {
    for (int i = 0; i < 500 && !ready(); ++i) {
      locked->Unlock();
      snooze(10000);
      assert(locked->Lock());
    }
    assert(ready());
  };
  expression->SetText("hit-");
  invoke(start);
  waitFor(window, [&] { return list->CountRows() == int(names.size()) &&
                                strstr(searchStatus->Text(), "Complete snapshot"); });
  for (int i = 0; i < list->CountRows(); ++i) {
    auto *row = list->RowAt(i);
    if (std::string(static_cast<BStringField *>(row->GetField(0))->String()) != "hit-unselected")
      list->AddToSelection(row);
  }
  BMessage picked(Listi::kSearchResultPicked);
  search->MessageReceived(&picked);
  assert(open->IsEnabled());
  assert(list->SelectedHits().size() == 6);
  const auto all = list->CollectionSnapshot();
  assert(all.entries.size() == names.size());
  for (int i = 0; i < list->CountRows(); ++i) {
    auto *field = static_cast<BStringField *>(list->RowAt(i)->GetField(0));
    assert(all.entries[i].path == path(field->String()));
  }
  invoke(open);
  window->Unlock();

  BWindow *dialog = nullptr;
  for (int i = 0; i < 300 && !dialog; ++i) {
    for (int j = 0; j < app.CountWindows(); ++j) {
      auto *w = app.WindowAt(j);
      if (w && !strcmp(w->Title(), "Preview search attributes")) dialog = w;
    }
    if (!dialog) snooze(10000);
  }
  assert(dialog && dialog->Lock());
  auto *field = dynamic_cast<BTextControl *>(dialog->FindView("preview attribute name"));
  auto *value = dynamic_cast<BTextControl *>(dialog->FindView("preview attribute value"));
  auto *type = dynamic_cast<BMenuField *>(dialog->FindView("preview attribute type"));
  auto *preview = dynamic_cast<BButton *>(dialog->FindView("read attribute preview"));
  auto *apply = dynamic_cast<BButton *>(dialog->FindView("apply attribute preview"));
  auto *rows = dynamic_cast<BColumnListView *>(dialog->FindView("attribute preview rows"));
  auto *status = dynamic_cast<BStringView *>(dialog->FindView("preview attribute status"));
  assert(field && value && type && preview && apply && rows && status);
  assert(!apply->IsEnabled());
  field->SetText(attr);
  invoke(type->Menu()->FindItem("Int32"));
  value->SetText("23");
  invoke(preview);
  waitFor(dialog, [&] { return rows->CountRows() == 6 && apply->IsEnabled(); });
  // Even a pending Apply message must not accept edits before kChanged arrives.
  value->SetText("24");
  dialog->MessageReceived(apply->Message());
  assert(!apply->IsEnabled());
  invoke(preview);
  waitFor(dialog, [&] { return rows->CountRows() == 6 && apply->IsEnabled(); });

  writeNumber("hit-changed", 46);
  writeNumber("hit-appeared", 85);
  assert(rename(path("hit-replaced").c_str(), path("held").c_str()) == 0);
  assert(std::ofstream(path("hit-replaced")) << "replacement");
  writeNumber("hit-replaced", 67); // Identical type and old bytes, wrong node.
  invoke(apply);
  waitFor(dialog, [&] { return strstr(status->Text(), "Applied and verified: 2 of 6") != nullptr; });
  assert(!apply->IsEnabled());
  std::map<std::string,std::string> states;
  for (int i = 0; i < rows->CountRows(); ++i) {
    auto *row = rows->RowAt(i);
    states[static_cast<BStringField *>(row->GetField(0))->String()] =
        static_cast<BStringField *>(row->GetField(3))->String();
  }
  assert(states.size() == 6 && !states.count(path("hit-unselected")));
  for (const char *leaf : {"hit-existing", "hit-missing"})
    assert(states.at(path(leaf)) == "Applied and verified");
  assert(states.at(path("hit-changed")).find("changed") != std::string::npos);
  assert(states.at(path("hit-appeared")).find("exists") != std::string::npos);
  assert(states.at(path("hit-replaced")).find("replaced") != std::string::npos);
  assert(states.at(path("hit-conflict")).find("Type conflict") != std::string::npos);
  dialog->Quit();
  assert(window->Lock());
  window->Quit();

  const std::map<std::string,int32> values{{"hit-existing",24},{"hit-missing",24},
      {"hit-changed",46},{"hit-replaced",67},{"held",67},{"hit-appeared",85},{"hit-unselected",89}};
  for (const auto &entry : values) {
    BNode node(path(entry.first).c_str());
    attr_info info;
    int32 stored = 0;
    assert(node.GetAttrInfo(attr, &info) == B_OK && info.type == B_INT32_TYPE &&
           info.size == sizeof(stored) && node.ReadAttr(attr, info.type, 0, &stored, sizeof(stored)) ==
           sizeof(stored) && stored == entry.second);
  }
  BNode conflict(path("hit-conflict").c_str());
  attr_info info;
  char text[4];
  assert(conflict.GetAttrInfo(attr, &info) == B_OK && info.type == B_STRING_TYPE &&
         info.size == sizeof(text) && conflict.ReadAttr(attr, info.type, 0, text, sizeof(text)) ==
         sizeof(text) && !memcmp(text, "old", sizeof(text)));
  for (auto leaf : names) {
    std::string content;
    std::getline(std::ifstream(path(leaf)), content, '\0');
    assert(content == (leaf == "hit-replaced" ? "replacement" : leaf));
    assert(unlink(path(leaf).c_str()) == 0);
  }
  std::string heldContent;
  std::getline(std::ifstream(path("held")), heldContent, '\0');
  assert(heldContent == "hit-replaced");
  assert(unlink(path("held").c_str()) == 0 && rmdir(root) == 0);
  puts("Find files applies only the frozen typed selection; partial failures, unchanged file bytes and independent BFS readback verified");
}

int main() {
  BApplication app("application/x-vnd.Listi-SearchResultsTest");
  PreviewSelectedAttributes(app);
  ApplySelectedAttributes(app);
  auto window = new BWindow(BRect(40, 40, 600, 400), "Search results",
                            B_TITLED_WINDOW, 0);
  auto results = new Listi::SearchResultsView(BMessenger(), 0);
  window->AddChild(results);
  Listi::SearchHit first{"/b/notes", 1, 42};
  Listi::SearchHit second{"/a/notes", 1, 43};
  results->Add(first);
  results->Add(second);
  auto selected = results->RowAt(0);
  results->SetFocusRow(selected, false);
  results->AddToSelection(selected);
  results->Order(3); // Original folder, ascending.
  assert(results->RowAt(1) == selected);
  assert(results->CurrentSelection() == selected && results->FocusRow() == selected);
  results->Reconcile({first, second, {"/c/notes", 1, 44}, first});
  assert(results->CountRows() == 3);
  assert(results->SelectedHit() && results->SelectedHit()->path == first.path);
  // A new file at the same path must not silently inherit the selection.
  auto replacement = first;
  ++replacement.node;
  results->Reconcile({second, replacement});
  assert(results->CountRows() == 2 && !results->SelectedHit());
  results->Order(0); // As found: new live hits follow scan arrival, not path order.
  const Listi::SearchHit earlier{"/z/notes", 1, 45};
  const Listi::SearchHit later{"/d/notes", 1, 46};
  results->Reconcile({second, earlier, later, earlier});
  assert(results->CountRows() == 3);
  results->AddToSelection(results->RowAt(1));
  assert(results->SelectedHit()->path == earlier.path);
  results->DeselectAll();
  results->AddToSelection(results->RowAt(2));
  assert(results->SelectedHit()->path == later.path);
  window->Quit();
  auto searchWindow = new BWindow(BRect(40, 40, 600, 400), "Search",
                                  B_TITLED_WINDOW, 0);
  auto search = CreatePanelSearch(BMessenger(), 0, "/boot/home",
                                  Listi::SavedSearches().Message());
  searchWindow->AddChild(search);
  auto expression =
      dynamic_cast<BTextControl *>(searchWindow->FindView("search expression"));
  auto status =
      dynamic_cast<BStringView *>(searchWindow->FindView("search status"));
  auto *report = dynamic_cast<BButton *>(searchWindow->FindView("copy results report"));
  auto *collect = dynamic_cast<BButton *>(searchWindow->FindView("save results as collection"));
  assert(expression && status && report && !report->IsEnabled());
  assert(collect && !collect->IsEnabled());
  expression->SetText("notes");
  BMessage start(Listi::kSearchStart);
  search->MessageReceived(&start);
  assert(std::string(status->Text()).find("Searching") == 0);
  assert(!report->IsEnabled());
  // Deliver one batch on the window thread, before the queued worker can reply.
  BMessage begin(Listi::kSearchBegin);
  begin.AddInt64("serial", 1);
  begin.AddInt64("revision", 1);
  begin.AddBool("initial", true);
  search->MessageReceived(&begin);
  BMessage item;
  item.AddString("path", first.path.c_str());
  item.AddInt64("device", first.device);
  item.AddInt64("node", first.node);
  BMessage rows(Listi::kSearchRows);
  rows.AddInt64("serial", 1);
  rows.AddInt64("revision", 1);
  rows.AddMessage("hit", &item);
  search->MessageReceived(&rows);
  BMessage stop(Listi::kSearchStop);
  search->MessageReceived(&stop);
  assert(std::string(status->Text()).find("Stopped: 1 result kept.") == 0);
  assert(!collect->IsEnabled());
  assert(report->IsEnabled() && report->Message()->GetInt64("serial", -1) == 2);
  BMessage oldReport(*report->Message());
  // A complete A+B followed by a delivered prefix containing only A.
  // The selected B remains until absence is established by a complete update.
  search->MessageReceived(&start);
  assert(!report->IsEnabled());
  auto *table = dynamic_cast<Listi::SearchResultsView *>(search->FindView("search results"));
  assert(table);
  auto revisionResult = [&](int64 revision, bool includeSecond, const char *failure) {
    BMessage scanning(Listi::kSearchBegin), batch(Listi::kSearchRows), done(Listi::kSearchDone);
    for (auto *message : {&scanning, &batch, &done}) {
      message->AddInt64("serial", 3);
      message->AddInt64("revision", revision);
    }
    scanning.AddBool("initial", revision == 1);
    search->MessageReceived(&scanning);
    batch.AddMessage("hit", &item);
    if (includeSecond) {
      BMessage next(item);
      next.SetString("path", second.path.c_str());
      next.SetInt64("node", second.node);
      batch.AddMessage("hit", &next);
    }
    search->MessageReceived(&batch);
    done.AddInt64("rowTotal", includeSecond || std::string(failure) == "lost" ? 2 : 1);
    done.AddBool("live", true);
    if (std::string(failure) == "error") done.AddString("error", "Volume scan limit: matches may be missing.");
    if (std::string(failure) == "skipped") done.AddInt64("skipped", 1);
    if (std::string(failure) == "limited") done.AddBool("limited", true);
    if (std::string(failure) == "cancelled") done.AddBool("cancelled", true);
    search->MessageReceived(&done);
  };
  revisionResult(1, true, "");
  assert(table->CountRows() == 2 && !report->IsEnabled());
  table->AddToSelection(table->RowAt(1));
  int64 epoch = 1;
  for (const char *failure : {"limited", "skipped", "error", "cancelled", "lost"}) {
    revisionResult(++epoch, false, failure);
    assert(table->CountRows() == 2 && table->SelectedHit() && table->SelectedHit()->path == second.path);
    assert(std::string(status->Text()).find("Stale") == 0);
    if (std::string(failure) == "error")
      assert(std::string(status->Text()).find("Volume scan limit") != std::string::npos);
  }
  revisionResult(++epoch, false, "");
  assert(table->CountRows() == 1 && !table->SelectedHit() && std::string(status->Text()).find("Live") == 0);
  search->MessageReceived(&stop);
  assert(report->IsEnabled() && report->Message()->GetInt64("serial", -1) == 4);
  const std::string stopped = status->Text();
  search->MessageReceived(&oldReport);
  assert(stopped == status->Text());
  const auto output = table->ResultsReport("/boot/home", stopped);
  assert(output.find("Status: Stale: stopped; last complete snapshot.") != std::string::npos &&
         output.find("Displayed results: 1") != std::string::npos &&
         output.find(Listi::EncodePath(first.path)) != std::string::npos &&
         output.find(Listi::EncodePath(second.path)) == std::string::npos);
  auto *save = dynamic_cast<BButton *>(search->FindView("save search"));
  auto *forget = dynamic_cast<BButton *>(search->FindView("forget search"));
  auto *name = dynamic_cast<BTextControl *>(search->FindView("search name"));
  assert(save && forget && name);
  Listi::SavedSearch savedSearch;
  savedSearch.name = "Notes";
  savedSearch.request.root = "/boot/home";
  savedSearch.request.expression = "first";
  Listi::SavedSearches store;
  store.Put(savedSearch, false);
  int64 revision = 0;
  auto update = [&] {
    auto snapshot = store.Message();
    snapshot.what = kSearchStore;
    snapshot.AddInt64("revision", ++revision);
    snapshot.AddBool("writable", true);
    search->MessageReceived(&snapshot);
  };
  update();
  BMessage load('sqld');
  load.AddString("name", "Notes");
  search->MessageReceived(&load);
  assert(!report->IsEnabled());
  expression->SetText("unfinished work");
  auto other = savedSearch;
  other.name = "Music";
  store.Put(other, false);
  update();
  assert(save->IsEnabled() && forget->IsEnabled());

  // Another editor changed only a nested filter of the loaded search.
  // Receiving its new revision is not consent to overwrite that change.
  savedSearch.request.filters.extension = "pdf";
  store.Put(savedSearch, true);
  update();
  assert(!save->IsEnabled() && !forget->IsEnabled());
  assert(std::string(expression->Text()) == "unfinished work");
  assert(std::string(status->Text()).find("changed elsewhere") != std::string::npos);
  auto *extension = dynamic_cast<BTextControl *>(search->FindView("file extension"));
  assert(extension && std::string(extension->Text()).empty());
  name->SetText("Notes copy");
  BMessage renameDraft('sqnm');
  search->MessageReceived(&renameDraft);
  assert(save->IsEnabled() && !forget->IsEnabled());
  search->MessageReceived(&load);
  assert(save->IsEnabled() && forget->IsEnabled());
  assert(std::string(extension->Text()) == "pdf");

  store.Remove("Notes");
  update();
  assert(!save->IsEnabled() && !forget->IsEnabled());
  expression->SetText("preserve me");
  search->MessageReceived(&load); // A stale menu invocation.
  assert(std::string(expression->Text()) == "preserve me");
  assert(std::string(status->Text()) == "That saved search no longer exists.");
  searchWindow->Quit();
  puts("Search result ordering, live reconciliation and stop status OK");
}
