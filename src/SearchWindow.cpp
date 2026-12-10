// SPDX-License-Identifier: MIT
#include "ScanRows.h"
#include "AttributePreviewWindow.h"
#include "ReadWorker.h"
#include "PaneNavigationState.h"
#include "SearchWindow.h"
#include "ShelfCollections.h"
#include "Common.h"
#include "DisplayPathBytes.h"
#include "ExplicitSubmit.h"
#include "FileClipboard.h"
#include "FileSearch.h"
#include "SearchWorker.h"
#include "SearchResultsView.h"
#include "SearchHistory.h"
#include "QueryBuilder.h"
#include "StoredFields.h"
#include "UnavailableVolume.h"
#include "ViewVisibility.h"
#include <sys/stat.h>
#include <Application.h>
#include <GroupView.h>
#include <MessageRunner.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Button.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <Looper.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <memory>
#include <stdexcept>
#include <utility>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SearchWindow"

namespace {
using namespace Listi;
constexpr uint32 kStart = 'ssrt', kStop = 'sstp', kHit = 'shit',
                 kFinished = 'sfin', kSave = 'sqsv', kForget = 'sqfg',
                 kLoad = 'sqld', kName = 'sqnm', kMode = 'smod',
                 kClearFilters = 'sclr', kDeliveryCheck = 'sdck',
                 kRemember = 'shon', kErase = 'shcl', kRecall = 'shld',
                 kSection = 'ssec', kOrder = 'sord', kPreviewAttributes = 'spat',
                 kCopyResultsReport = 'srpt', kSaveResultCollection = 'srcl';
class SearchView : public BGroupView {
  bool embedded;
  BPopUpMenu *sectionMenu = nullptr, *orderMenu;
  BGroupView *sections[4]{};
  QueryBuilder *builder;
  int32 section = 0;
  bool initialized = false;
  BMessenger owner;
  int32 pane;
  BTextControl *root, *secondRoot, *expression, *name, *collectionName;
  BTextControl *extension, *minimum, *maximum, *fromDate, *throughDate;
  BCheckBox *createdDate, *groupReport;
  BButton *clearFilters;
  BPopUpMenu *savedMenu;
  BMenuField *savedField;
  BButton *save, *forget;
  BCheckBox *remember = nullptr;
  BButton *eraseHistory = nullptr;
  BMenuField *recent = nullptr;
  SavedSearches saved;
  std::string chosen;
  bool chosenChanged = false;
  ScanRows receivedRows;
  int64 storeRevision = 0, resultRevision = 0;
  bool writable = true, saving = false, initial = true, hasSnapshot = false;
  BMessage shownCriteria;
  std::string reportStatus;
  std::vector<SearchHit> pending;
  BCheckBox *predicate, *content, *contentIndex, *trash, *live;
  BStringView *status, *selected, *scope, *hint;
  BButton *start, *stop, *show, *openList, *preview, *copyReport, *saveCollection;
  SearchResultsView *results;
  Listi::ReadWorker *worker = nullptr;
  std::shared_ptr<std::atomic<int64>> generation;
  std::shared_ptr<std::atomic<int64>> failedSerial =
      std::make_shared<std::atomic<int64>>(-1);
  std::unique_ptr<BMessageRunner> deliveryTimer;
  int64 serial = 0;
  bool busy = false;
  static BStringView *Line(const char *name, const char *text) {
    auto view = new BStringView(name, text);
    view->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
    view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    view->SetTruncation(B_TRUNCATE_MIDDLE);
    view->SetToolTip(text);
    return view;
  }
  void Status(const std::string &text) {
    status->SetText(text.c_str());
    status->SetToolTip(text.c_str());
  }
  void SetReportStatus(const std::string &text) {
    reportStatus = text;
    auto action = std::make_unique<BMessage>(kCopyResultsReport);
    const bool bound = action->AddInt64("serial", serial) == B_OK;
    copyReport->SetMessage(bound ? action.release() : nullptr);
    copyReport->SetEnabled(bound && !busy);
    Status(text);
  }
  void ClearReport() {
    saveCollection->SetEnabled(false);
    reportStatus.clear();
    copyReport->SetEnabled(false);
  }
  void Busy(bool value) {
    busy = value;
    if (!busy)
      deliveryTimer.reset();
    start->SetEnabled(!busy);
    stop->SetEnabled(busy);
    root->SetEnabled(!busy);
    secondRoot->SetEnabled(!busy && !predicate->Value());
    expression->SetEnabled(!busy);
    predicate->SetEnabled(!busy && !content->Value());
    content->SetEnabled(!busy && !predicate->Value());
    contentIndex->SetEnabled(!busy && content->Value());
    trash->SetEnabled(!busy);
    for (auto field : {extension, minimum, maximum, fromDate, throughDate})
      field->SetEnabled(!busy);
    createdDate->SetEnabled(!busy);
    clearFilters->SetEnabled(!busy);
    live->SetEnabled(!busy && predicate->Value() == B_CONTROL_ON);
    if (busy) copyReport->SetEnabled(false);
  }
  SearchFilters Filters() const {
    return {extension->Text(),   minimum->Text(),
            maximum->Text(),     fromDate->Text(),
            throughDate->Text(), createdDate->Value() == B_CONTROL_ON};
  }
  void Filters(const SearchFilters &f) {
    extension->SetText(f.extension.c_str());
    minimum->SetText(f.minimumSize.c_str());
    maximum->SetText(f.maximumSize.c_str());
    fromDate->SetText(f.fromDate.c_str());
    throughDate->SetText(f.throughDate.c_str());
    createdDate->SetValue(f.created);
  }
  bool ValidateFilters(const SearchRequest &request) {
    try {
      CompileSearchFilters(request.filters);
      if (request.predicate && !request.secondRoot.empty())
        throw std::runtime_error("Clear the second folder before using a BFS formula.");
      if (!request.ValidSecondRoot())
        throw std::runtime_error("Enter an absolute local path for the second folder.");
      if (request.expression.empty() &&
          (request.predicate || request.content || !request.filters.Active()))
        throw std::runtime_error(
            "Enter search text, a name, a file filter, or a BFS formula.");
      return true;
    } catch (const std::exception &e) {
      Status(e.what());
      return false;
    }
  }
  SearchRequest Criteria() const {
    SearchRequest request;
    request.root = root->Text();
    request.expression = expression->Text();
    request.predicate = predicate->Value() == B_CONTROL_ON;
    request.secondRoot = secondRoot->Text();
    request.content = content->Value() == B_CONTROL_ON;
    request.contentIndex = request.content && contentIndex->Value() == B_CONTROL_ON;
    request.includeTrash = trash->Value() == B_CONTROL_ON;
    request.filters = Filters();
    return request;
  }
  void StoreControls() {
    save->SetEnabled(writable && !saving &&
                     !(chosenChanged && chosen == name->Text()));
    forget->SetEnabled(writable && !saving && !chosenChanged && !chosen.empty() &&
                       chosen == name->Text());
    name->SetEnabled(!saving);
    savedField->SetEnabled(!saving);
  }
  void Store(const BMessage &m) {
    if (m.HasInt32("version") && m.GetInt64("revision", 0) < storeRevision)
      return;
    SavedSearches next;
    try {
      next = SavedSearches::FromMessage(m);
    } catch (const std::exception &) {
      writable = saving = false;
      StoreControls();
      Status(B_TRANSLATE("Could not refresh the complete saved searches. Reopen the search editor."));
      return;
    }
    if (!m.HasString("chosen") && !chosen.empty() && !chosenChanged) {
      const auto *before = saved.Find(chosen);
      const auto *after = next.Find(chosen);
      if (before && after) {
        BMessage previous, current;
        chosenChanged = !before->WriteTo(previous) || !after->WriteTo(current) ||
                        !previous.HasSameData(current, true, true);
      } else
        chosenChanged = !after;
    }
    saved = std::move(next);
    if (m.HasString("chosen")) {
      chosenChanged = false;
      chosen = m.GetString("chosen", "");
      name->SetText(chosen.c_str());
    }
    storeRevision = m.GetInt64("revision", 0);
    writable = m.GetBool("writable", false);
    saving = m.GetBool("saving", false);
    while (auto item = savedMenu->RemoveItem(int32(0)))
      delete item;
    auto fresh = new BMessage(kLoad);
    fresh->AddString("name", "");
    savedMenu->AddItem(new BMenuItem(B_TRANSLATE("New search"), fresh));
    for (const auto &item : saved.Items()) {
      auto pick = new BMessage(kLoad);
      pick->AddString("name", item.name.c_str());
      const auto label = item.name + (item.request.secondRoot.empty() ? "" : B_TRANSLATE(" (two folders)"));
      auto entry = new BMenuItem(label.c_str(), pick);
      savedMenu->AddItem(entry);
      entry->SetMarked(item.name == chosen);
    }
    savedMenu->SetTargetForItems(this);
    if (!saved.Find(chosen))
      savedMenu->ItemAt(0)->SetMarked(true);
    StoreControls();
    if (m.HasString("error"))
      Status(m.GetString("error", B_TRANSLATE("Save failed.")));
    else if (chosenChanged)
      Status(B_TRANSLATE("Saved search changed elsewhere. Reload it or save under another name."));
    else if (m.GetBool("committed", false))
      Status(chosen.empty() ? B_TRANSLATE("Saved search forgotten.") :
                              B_TRANSLATE("Search criteria saved. Results are never stored."));
  }
  void Cancel() {
    if (!busy)
      return;
    BMessage request(kStop);
    request.AddInt64("serial", serial);
    ++serial;
    generation->store(serial);
    if (worker)
      worker->PostMessage(&request);
    pending.clear();
    Busy(false);
    Status(B_TRANSLATE("Stopped: ") + std::to_string(results->CountRows()) +
           B_TRANSLATE(" results. No longer updating."));
  }

public:
  SearchView(BMessenger target, int32 which, const char *path,
             const BMessage &store, bool compact)
      : BGroupView("file search", B_VERTICAL, compact ? 4 : 8),
        embedded(compact), owner(target), pane(which),
        generation(std::make_shared<std::atomic<int64>>(0)) {
    root = new BTextControl("search scope", B_TRANSLATE("Folder (including subfolders):"), path, nullptr);
    secondRoot = new BTextControl("second search scope", B_TRANSLATE("Second folder (optional):"), "", nullptr);
    secondRoot->SetToolTip(B_TRANSLATE("Search a second local folder with the same criteria. BFS formulas and live searches use one folder."));
    expression =
        new BTextControl("search expression", B_TRANSLATE("Name contains:"), "", nullptr);
    root->TextView()->SetMaxBytes(B_PATH_NAME_LENGTH - 1);
    secondRoot->TextView()->SetMaxBytes(B_PATH_NAME_LENGTH - 1);
    expression->TextView()->SetMaxBytes(4096);
    predicate =
        new BCheckBox("bfs formula", B_TRANSLATE("BFS formula"), new BMessage(kMode));
    content = new BCheckBox("content search", B_TRANSLATE("Search file contents"), new BMessage(kMode));
    content->SetToolTip(B_TRANSLATE("Find exact, case-sensitive text in ordinary files in this folder and its subfolders."));
    contentIndex = new BCheckBox("persistent content index", B_TRANSLATE("Use persistent content index"), nullptr);
    contentIndex->SetToolTip(B_TRANSLATE("Remember small local BFS file signatures in your private cache to rule out nonmatches."));
    live = new BCheckBox("live results", B_TRANSLATE("Live"), nullptr);
    trash = new BCheckBox("include trash", B_TRANSLATE("Include Trash"), nullptr);
    extension = new BTextControl("file extension", B_TRANSLATE("Extension:"), "", nullptr);
    minimum = new BTextControl("minimum size", B_TRANSLATE("Min size:"), "", nullptr);
    maximum = new BTextControl("maximum size", B_TRANSLATE("Max size:"), "", nullptr);
    fromDate = new BTextControl("from date", B_TRANSLATE("From:"), "", nullptr);
    throughDate = new BTextControl("through date", B_TRANSLATE("Through:"), "", nullptr);
    createdDate = new BCheckBox("creation date", B_TRANSLATE("Use creation date"), nullptr);
    clearFilters = new BButton("clear file filters", B_TRANSLATE("Clear filters"),
                               new BMessage(kClearFilters));
    for (auto field : {extension, minimum, maximum, fromDate, throughDate}) {
      field->TextView()->SetMaxBytes(255);
      if (!compact)
        field->SetExplicitMinSize(BSize(180, B_SIZE_UNSET));
    }
    extension->SetToolTip(
        B_TRANSLATE("File extension, case-insensitive, e.g. pdf or tar.gz. Not MIME or wildcards."));
    for (auto field : {minimum, maximum})
      field->SetToolTip(
          B_TRANSLATE("Inclusive size: whole bytes or B, kB, MB, GB, TB (decimal) or KiB, MiB, GiB, TiB (binary). Blank means no bound."));
    for (auto field : {fromDate, throughDate})
      field->SetToolTip(
          B_TRANSLATE("YYYY-MM-DD in local time. Both calendar days included. Blank means no bound."));
    createdDate->SetToolTip(
        B_TRANSLATE("Unchecked: last modification. Checked: native creation time, not metadata-change time."));
    hint = Line(
        "search hint",
        B_TRANSLATE("Names: literal, case-insensitive. Each folder stays on its volume; no link traversal."));
    scope = Line("result scope", which == 0
                                     ? B_TRANSLATE("Show original uses the left panel.")
                                     : B_TRANSLATE("Show original uses the right panel."));
    status = Line(
        "search status",
        B_TRANSLATE("Choose a folder and search. Results are a snapshot, not a live query."));
    selected = Line("search selected",
                    B_TRANSLATE("Select a result to see its full original path."));
    start = new BButton("start search", B_TRANSLATE("Search"), new BMessage(kStart));
    openList = new BButton("open search list", B_TRANSLATE("Open as file list"), new BMessage(kOpenSearchList));
    openList->SetToolTip(B_TRANSLATE("Run the current criteria in a file panel to select and act on the matching originals."));
    stop = new BButton("stop search", B_TRANSLATE("Stop"), new BMessage(kStop));
    show = new BButton("show original",
                       compact ? B_TRANSLATE("Show original") : B_TRANSLATE("Show original in panel"),
                       new BMessage(kShowSearchResult));
    preview = new BButton("preview search attributes", B_TRANSLATE("Preview attributes…"),
                          new BMessage(kPreviewAttributes));
    groupReport = new BCheckBox("group report", B_TRANSLATE("Group report by folder"), nullptr);
    copyReport = new BButton("copy results report", B_TRANSLATE("Copy results report"), nullptr);
    copyReport->SetEnabled(false);
    copyReport->SetToolTip(B_TRANSLATE("Copy the displayed paths and search status as text. Stop a running or live search first."));
    collectionName = new BTextControl("result collection name", B_TRANSLATE("Collection name:"), "", nullptr);
    saveCollection = new BButton("save results as collection", B_TRANSLATE("Save results as collection"), nullptr);
    saveCollection->SetEnabled(false);
    saveCollection->SetToolTip(B_TRANSLATE("Save all displayed hits as a new named collection, without changing the Shelf."));
    results = new SearchResultsView(target, which);
    orderMenu = new BPopUpMenu("result order");
    const char *orders[] = {B_TRANSLATE("As found"), B_TRANSLATE("Name ↑"), B_TRANSLATE("Name ↓"), B_TRANSLATE("Folder ↑"), B_TRANSLATE("Folder ↓")};
    for (int32 i = 0; i < 5; ++i) {
      auto message = new BMessage(kOrder);
      message->AddInt32("order", i);
      orderMenu->AddItem(new BMenuItem(orders[i], message));
    }
    orderMenu->ItemAt(0)->SetMarked(true);
    auto orderField = new BMenuField("result order", B_TRANSLATE("Sort:"), orderMenu);
    savedMenu = new BPopUpMenu("saved searches");
    savedField = new BMenuField("saved searches", B_TRANSLATE("Saved:"), savedMenu);
    savedField->SetExplicitMinSize(BSize(130, B_SIZE_UNSET));
    savedField->SetExplicitMaxSize(BSize(220, B_SIZE_UNSET));
    name = new BTextControl("search name", B_TRANSLATE("Name:"), "", nullptr);
    name->TextView()->SetMaxBytes(80);
    name->SetModificationMessage(new BMessage(kName));
    save = new BButton("save search", B_TRANSLATE("Save"), new BMessage(kSave));
    forget = new BButton("forget search", B_TRANSLATE("Forget"), new BMessage(kForget));
    BuildSections(orderField);
    Store(store);
    Busy(false);
    show->SetEnabled(false);
    preview->SetEnabled(false);
    results->UpdateColors();
  }

  void BuildSections(BMenuField *orderField) {
    // Keep the everyday name search short. Criteria and saved searches use
    // the same controls and worker as the standalone form, on demand.
    sectionMenu = new BPopUpMenu("search section");
    const char *labels[] = {B_TRANSLATE("Results"), B_TRANSLATE("File filters"), B_TRANSLATE("Saved searches"), B_TRANSLATE("Query builder")};
    for (int32 i = 0; i < 4; ++i) {
      auto pick = new BMessage(kSection);
      pick->AddInt32("section", i);
      sectionMenu->AddItem(new BMenuItem(labels[i], pick));
      if (i < 3) sections[i] = new BGroupView(B_VERTICAL, 4);
    }
    sections[3] = builder = new QueryBuilder;
    sectionMenu->ItemAt(0)->SetMarked(true);
    auto sectionField = new BMenuField("search section", nullptr, sectionMenu);
    sectionField->SetToolTip(B_TRANSLATE("Choose results, file filters, saved searches or the query builder"));
    BLayoutBuilder::Group<>(sections[0], B_VERTICAL, 4)
        .Add(root)
        .Add(secondRoot)
        .Add(expression)
        .AddGroup(B_HORIZONTAL, 4)
        .Add(content).Add(contentIndex).AddGlue()
        .End()
        .AddGroup(B_HORIZONTAL, 4)
        .Add(start)
        .Add(stop)
        .AddGlue()
        .Add(openList)
        .Add(show)
        .End()
        .Add(results)
        .AddGroup(B_HORIZONTAL, 4)
        .Add(selected)
        .Add(preview)
        .End()
        .AddGroup(B_HORIZONTAL, 4)
        .Add(groupReport)
        .Add(copyReport)
        .End()
        .AddGroup(B_HORIZONTAL, 4)
        .Add(collectionName)
        .Add(saveCollection)
        .End();
    BLayoutBuilder::Group<>(sections[1], B_VERTICAL, 3)
        .Add(extension)
        .Add(minimum)
        .Add(maximum)
        .Add(fromDate)
        .Add(throughDate)
        .Add(createdDate)
        .AddGroup(B_HORIZONTAL, 4)
        .Add(predicate)
        .Add(live)
        .Add(trash)
        .End()
        .Add(clearFilters)
        .Add(hint)
        .AddGlue();
    BLayoutBuilder::Group<> savedSection(sections[2], B_VERTICAL, 4);
    savedSection.Add(savedField)
        .Add(name)
        .AddGroup(B_HORIZONTAL, 4)
        .Add(save)
        .Add(forget)
        .End();
    remember = new BCheckBox("remember searches", B_TRANSLATE("Remember recent searches"), new BMessage(kRemember));
    eraseHistory = new BButton("clear search history", B_TRANSLATE("Clear search history"), new BMessage(kErase));
    recent = new BMenuField("recent searches", B_TRANSLATE("Recent:"), new BPopUpMenu("Choose a search"));
    savedSection.Add(remember).Add(recent).Add(eraseHistory);
    savedSection.AddGlue();
    BLayoutBuilder::Group<>(this, B_VERTICAL, 4)
        .SetInsets(4)
        .AddGroup(B_HORIZONTAL, 4)
        .Add(sectionField)
        .Add(orderField)
        .End()
        .Add(sections[0])
        .Add(sections[1])
        .Add(sections[2])
        .Add(sections[3])
        .Add(scope)
        .Add(status);
    sections[1]->Hide();
    sections[2]->Hide();
    sections[3]->Hide();
  }

  void RefreshHistory() {
    auto menu = recent->Menu();
    while (auto item = menu->RemoveItem(int32(0)))
      delete item;
    const auto history = SearchHistory::Read();
    remember->SetValue(history.enabled);
    eraseHistory->SetEnabled(!history.entries.empty());
    recent->SetEnabled(!history.entries.empty());
    for (const auto &entry : history.entries) {
      auto item = SavedSearch::FromMessage(entry);
      const auto &request = item.request;
      const auto &filters = request.filters;
      std::string label = request.predicate ? B_TRANSLATE("BFS: ") : request.content ? B_TRANSLATE("Text: ") : "";
      if (request.content && request.contentIndex) label = B_TRANSLATE("Text (persistent index requested): ");
      label += DisplayPathBytes(request.expression);
      if (!filters.extension.empty()) label += B_TRANSLATE(" ext:") + filters.extension;
      if (!filters.minimumSize.empty()) label += B_TRANSLATE(" min:") + filters.minimumSize;
      if (!filters.maximumSize.empty()) label += B_TRANSLATE(" max:") + filters.maximumSize;
      if (!filters.fromDate.empty()) label += B_TRANSLATE(" from:") + filters.fromDate;
      if (!filters.throughDate.empty()) label += B_TRANSLATE(" through:") + filters.throughDate;
      if (filters.created) label += B_TRANSLATE(" (creation date)");
      if (request.includeTrash) label += B_TRANSLATE(" (include Trash)");
      if (item.live) label += B_TRANSLATE(" (live)");
      label += " | " + DisplayPathBytes(request.root);
      if (!request.secondRoot.empty())
        label += B_TRANSLATE(" | Second folder: ") + DisplayPathBytes(request.secondRoot);
      auto pick = new BMessage(kRecall);
      CheckStoredField(pick->AddMessage("criteria", &entry));
      menu->AddItem(new BMenuItem(label.c_str(), pick));
    }
    menu->SetTargetForItems(this);
  }

  void SelectSection(int32 next) {
    if (!sectionMenu || next < 0 || next > 3 || next == section)
      return;
    sections[section]->Hide();
    section = next;
    sections[section]->Show();
    if (section == 2) {
      try { RefreshHistory(); }
      catch (const std::exception &e) { Status(e.what()); }
    }
    sectionMenu->ItemAt(section)->SetMarked(true);
  }

  void AllAttached() override {
    BGroupView::AllAttached();
    // Controls and asynchronous updates belong to this search, not the host
    // window (which may contain a second independent search).
    for (BControl *control : std::initializer_list<BControl *>{
             root, secondRoot, expression, name, predicate, content, start, stop, show, openList, preview, save, forget,
             clearFilters, remember, eraseHistory, copyReport, saveCollection})
      control->SetTarget(this);
    savedMenu->SetTargetForItems(this);
    if (sectionMenu)
      sectionMenu->SetTargetForItems(this);
    orderMenu->SetTargetForItems(this);
    StartWatching(BMessenger(be_app), kSearchHistoryChanged);
    results->SetReceiver(this);
    if (!initialized) {
      for (auto field : {root, secondRoot, expression, extension, minimum, maximum, fromDate,
                         throughDate})
        field->TextView()->AddFilter(
            new Listi::ExplicitSubmit(BMessenger(this), BMessage(kStart)));
      worker = NewSearchWorker(BMessenger(this), generation, failedSerial);
      Listi::StartReadWorker(worker);
      initialized = true;
    }
  }

  void DetachedFromWindow() override {
    StopWatching(BMessenger(be_app), kSearchHistoryChanged);
    BGroupView::DetachedFromWindow();
  }

  ~SearchView() {
    generation->fetch_add(1);
    Listi::RetireReadWorker(worker);
  }
  void MessageReceived(BMessage *m) override {
    switch (m->what) {
    case kSearchStore:
      Store(*m);
      break;
    case kName:
      StoreControls();
      break;
    case B_OBSERVER_NOTICE_CHANGE:
      if (section == 2 && m->GetInt32(B_OBSERVE_WHAT_CHANGE, 0) == kSearchHistoryChanged) {
        try { RefreshHistory(); }
        catch (const std::exception &e) { Status(e.what()); }
      }
      break;
    case kRemember:
    case kErase:
      {
        try {
          if (m->what == kErase)
            SearchHistory::Clear();
          else
            SearchHistory::SetEnabled(m->GetInt32("be:value", remember->Value()) == B_CONTROL_ON);
          RefreshHistory();
          Status(m->what == kErase ? B_TRANSLATE("Search history cleared.") :
                 remember->Value() ? B_TRANSLATE("Search history on.") : B_TRANSLATE("Search history off."));
        } catch (const std::exception &e) {
          try {
            RefreshHistory();
          } catch (const std::exception &) {
            recent->SetEnabled(false);
            eraseHistory->SetEnabled(false);
          }
          Status(e.what());
        }
      }
      break;
    case kRecall:
    case kLoad: {
      if (saving)
        break;
      const std::string requested = m->GetString("name", "");
      if (!requested.empty() && !saved.Find(requested)) {
        Status(B_TRANSLATE("That saved search no longer exists."));
        break;
      }
      SavedSearch historical;
      const SavedSearch *item = saved.Find(requested);
      bool missing = false;
      if (m->what == kRecall) {
        try {
          BMessage entry;
          if (m->FindMessage("criteria", &entry) != B_OK || !SearchHistory::Read().Contains(entry))
            throw std::runtime_error("That recent search is no longer in history.");
          historical = SavedSearch::FromMessage(entry);
          item = &historical;
          savedMenu->ItemAt(0)->SetMarked(true);
          const auto unavailable = [](const std::string &path) {
            struct stat folder;
            return InterruptedVolumes().ContainsResolved(path) ||
                stat(path.c_str(), &folder) || !S_ISDIR(folder.st_mode);
          };
          missing = unavailable(item->request.root) ||
              (!item->request.secondRoot.empty() && unavailable(item->request.secondRoot));
        } catch (const std::exception &e) {
          Status(e.what());
          break;
        }
      }
      Cancel();
      ClearReport();
      secondRoot->SetText("");
      chosenChanged = false;
      chosen = requested;
      name->SetText(chosen.c_str());
      if (item) {
        root->SetText(item->request.root.c_str());
        secondRoot->SetText(item->request.secondRoot.c_str());
        expression->SetText(item->request.expression.c_str());
        predicate->SetValue(item->request.predicate);
        content->SetValue(item->request.content);
        contentIndex->SetValue(item->request.contentIndex);
        trash->SetValue(item->request.includeTrash);
        live->SetValue(item->live);
        Filters(item->request.filters);
      } else {
        expression->SetText("");
        predicate->SetValue(0);
        content->SetValue(0);
        contentIndex->SetValue(0);
        trash->SetValue(0);
        live->SetValue(0);
        Filters({});
      }
      hasSnapshot = false;
      results->Clear();
      results->InvalidateLayout();
      show->SetEnabled(false);
      preview->SetEnabled(false);
      selected->SetText("");
      selected->SetToolTip("");
      scope->SetText(pane == 0 ? B_TRANSLATE("Show original uses the left panel.")
                               : B_TRANSLATE("Show original uses the right panel."));
      scope->SetToolTip(scope->Text());
      BMessenger(this).SendMessage(kMode);
      StoreControls();
      SelectSection(0);
      expression->MakeFocus();
      if (!missing)
        Status(B_TRANSLATE("Criteria loaded. Press Search to obtain current results."));
      else if (!item->request.secondRoot.empty())
        Status(B_TRANSLATE("A recorded folder is unavailable. Restore access or search the folders that are available."));
      else
        Status(B_TRANSLATE("Recorded folder is unavailable. Choose an existing folder before searching."));
      break;
    }
    case kSave:
    case kForget: {
      if (!writable || saving || (chosenChanged && chosen == name->Text()))
        break;
      if (m->what == kForget && (chosen.empty() || chosen != name->Text()))
        break;
      BMessage edit(kSearchEdit);
      // The owner addresses embedded searches by view, standalone by window.
      const char *incomplete = B_TRANSLATE("Could not prepare the complete saved-search edit. Nothing was submitted.");
      if (edit.AddMessenger("searchEditor", embedded ? BMessenger(this) : BMessenger(Window())) != B_OK ||
          edit.AddInt64("revision", storeRevision) != B_OK ||
          edit.AddBool("remove", m->what == kForget) != B_OK ||
          edit.AddBool("replace", !chosen.empty() && chosen == name->Text()) != B_OK) {
        Status(incomplete);
        break;
      }
      if (!chosen.empty() && chosen == name->Text()) {
        if (const auto *previous = saved.Find(chosen)) {
          BMessage expected;
          if (!previous->WriteTo(expected) || edit.AddMessage("expectedSearch", &expected) != B_OK) {
            Status(incomplete);
            break;
          }
        }
      }
      if (m->what == kForget) {
        if (edit.AddString("name", name->Text()) != B_OK) {
          Status(incomplete);
          break;
        }
      } else {
        SavedSearch item{name->Text(), Criteria(), live->Value() == B_CONTROL_ON};
        if (!ValidateFilters(item.request))
          break;
        if (!item.WriteTo(edit)) {
          Status(incomplete);
          break;
        }
      }
      if (owner.SendMessage(&edit) == B_OK) {
        saving = true;
        StoreControls();
      } else
        Status(
            B_TRANSLATE("Could not queue saved search. Previous criteria are unchanged."));
      break;
    }
    case kClearFilters:
      if (!busy) {
        Filters({});
        Status(B_TRANSLATE("File filters cleared. Search expression is unchanged."));
      }
      break;
    case kOrder:
      results->Order(m->GetInt32("order", -1));
      break;
    case kSection:
      SelectSection(m->GetInt32("section", -1));
      break;
    case kSearch:
      SelectSection(0);
      if (busy)
        results->MakeFocus();
      else
        expression->MakeFocus();
      break;
    case kMode: {
      bool formula = predicate->Value() == B_CONTROL_ON;
      if (formula && *secondRoot->Text()) {
        predicate->SetValue(B_CONTROL_OFF);
        formula = false;
        Status(B_TRANSLATE("Clear the second folder before using a BFS formula."));
      }
      if (!formula)
        live->SetValue(0);
      live->SetEnabled(formula && !busy);
      Listi::SetViewVisible(secondRoot, !formula);
      secondRoot->SetEnabled(!formula && !busy);
      const bool inFiles = content->Value() == B_CONTROL_ON;
      contentIndex->SetEnabled(inFiles && !busy);
      predicate->SetEnabled(!inFiles && !busy);
      content->SetEnabled(!formula && !busy);
      expression->SetLabel(formula ? B_TRANSLATE("BFS formula:") : inFiles ? B_TRANSLATE("Text contains:") : B_TRANSLATE("Name contains:"));
      const char *text =
          formula
              ? B_TRANSLATE("Example: name==\"*.txt\". Native indexed BFS syntax; Live keeps this folder updated.")
              : inFiles ? B_TRANSLATE("File contents: literal, case-sensitive bytes; no link traversal.")
              : B_TRANSLATE("Names: literal, case-insensitive. Each folder stays on its volume; no link traversal.");
      hint->SetText(text);
      hint->SetToolTip(text);
      break;
    }
    case kDiscardSimilar:
      builder->DiscardSuggestion();
      SelectSection(0);
      Status(B_TRANSLATE("Suggestion discarded."));
      break;
    case kFindSimilar: {
      if (busy || saving) {
        Status(B_TRANSLATE("Finish the current search or save before finding similar files."));
        break;
      }
      try {
        const std::string path = m->GetString("path", "");
        builder->FromFile(path, m->GetInt64("device", -1), m->GetInt64("inode", -1));
        pane = m->GetInt32("pane", pane);
        BMessage fresh(kLoad);
        MessageReceived(&fresh);
        savedMenu->ItemAt(0)->SetMarked(true);
        const auto folder = path.substr(0, path.rfind('/'));
        root->SetText(folder.empty() ? "/" : folder.c_str());
        SelectSection(3);
        Status(B_TRANSLATE("Based on ") + path + B_TRANSLATE(". Review the criteria before searching its folder."));
      } catch (const std::exception &error) {
        Status(error.what());
      }
      break;
    }
    case kPreviewBuiltQuery: {
      if (busy || saving) {
        Status(B_TRANSLATE("Finish the current search or save before previewing."));
        break;
      }
      try {
        const auto query = builder->Criteria();
        // A generated preview is a new draft, never an edit of a named search.
        BMessage fresh(kLoad);
        MessageReceived(&fresh);
        savedMenu->ItemAt(0)->SetMarked(true);
        expression->SetText(query.expression.c_str());
        predicate->SetValue(B_CONTROL_ON);
        Filters(query.filters);
        BMessage mode(kMode);
        MessageReceived(&mode);
        BMessage startPreview(kStart);
        MessageReceived(&startPreview);
      } catch (const std::exception &error) {
        Status(error.what());
      }
      break;
    }
    case kStart: {
      if (busy)
        break;
      BMessage request(kStart);
      const auto criteria = Criteria();
      if (!ValidateFilters(criteria))
        break;
      if (!criteria.WriteCriteria(request)) {
        Status(B_TRANSLATE("Could not prepare complete search criteria."));
        break;
      }
      SelectSection(0);
      ClearReport();
      ++serial;
      generation->store(serial);
      resultRevision = 0;
      initial = true;
      pending.clear();
      if (!hasSnapshot || !shownCriteria.HasSameData(request, true, true)) {
        hasSnapshot = false;
        results->Clear();
        results->InvalidateLayout();
        show->SetEnabled(false);
        preview->SetEnabled(false);
        selected->SetText("");
        selected->SetToolTip("");
      }
      shownCriteria = request;
      request.AddInt64("serial", serial);
      request.AddBool("live", live->Value() == B_CONTROL_ON);
      BString description(pane == 0 ? B_TRANSLATE("Left panel | ") : B_TRANSLATE("Right panel | "));
      description << criteria.root.c_str();
      if (!criteria.secondRoot.empty())
        description << B_TRANSLATE(" | Second folder: ") << DisplayPathBytes(criteria.secondRoot).c_str();
      description << (criteria.content ? B_TRANSLATE(" | Text: ") : " | ") << criteria.expression.c_str();
      const auto &filters = criteria.filters;
      if (filters.Active()) {
        description << B_TRANSLATE(" | Files");
        if (!filters.extension.empty())
          description << B_TRANSLATE(" | extension: ") << filters.extension.c_str();
        if (!filters.minimumSize.empty())
          description << B_TRANSLATE(" | min: ") << filters.minimumSize.c_str();
        if (!filters.maximumSize.empty())
          description << B_TRANSLATE(" | max: ") << filters.maximumSize.c_str();
        if (!filters.fromDate.empty() || !filters.throughDate.empty()) {
          description << (filters.created ? B_TRANSLATE(" | created: ") : B_TRANSLATE(" | modified: "));
          description << filters.fromDate.c_str() << B_TRANSLATE(" through ")
                      << filters.throughDate.c_str();
        }
      }
      scope->SetText(description);
      scope->SetToolTip(description);
      Busy(true);
      Status(hasSnapshot ? B_TRANSLATE("Refreshing the last complete snapshot...")
                         : B_TRANSLATE("Searching... Stop keeps only the results received so far."));
      BMessage check(kDeliveryCheck);
      deliveryTimer = std::make_unique<BMessageRunner>(BMessenger(this), &check, 250000);
      if (!worker) {
        worker = NewSearchWorker(BMessenger(this), generation, failedSerial);
        Listi::StartReadWorker(worker);
      }
      if (!worker || deliveryTimer->InitCheck() != B_OK ||
          worker->PostMessage(&request) != B_OK) {
        Busy(false);
        SetReportStatus(hasSnapshot ? B_TRANSLATE("Stale: last complete snapshot. Could not start search.")
                                    : B_TRANSLATE("Incomplete: could not start search."));
      } else {
        try {
          SearchHistory::Record({"", criteria, live->Value() == B_CONTROL_ON});
        } catch (const std::exception &e) {
          Status(std::string(B_TRANSLATE("Search started; history not confirmed: ")) + e.what());
        }
      }
      break;
    }
    case kDeliveryCheck:
      if (busy && failedSerial->load() == serial) {
        Cancel();
        SetReportStatus(hasSnapshot ? B_TRANSLATE("Stale: last complete snapshot. Delivery failed; start again to retry.")
                                    : B_TRANSLATE("Incomplete: search results could not be delivered. Start again to retry."));
      }
      break;
    case kStop:
      if (busy) {
        Cancel();
        const int32 count = results->CountRows();
        SetReportStatus(std::string(hasSnapshot ? B_TRANSLATE("Stale: stopped; last complete snapshot. ") : B_TRANSLATE("Stopped: ")) +
                        std::to_string(count) + (count == 1 ? B_TRANSLATE(" result kept.") : B_TRANSLATE(" results kept.")));
      }
      break;
    case kSaveResultCollection:
      if (!busy && saveCollection->IsEnabled() && m->GetInt64("serial", -1) == serial) {
        try {
          const auto label = ShelfCollections::Name(collectionName->Text());
          const auto snapshot = results->CollectionSnapshot();
          ShelfCollections::SaveCurrent(ShelfCollections::SettingsFile(), label, snapshot, nullptr);
          Status(B_TRANSLATE("Saved “") + label + B_TRANSLATE("” with ") + std::to_string(snapshot.entries.size()) + B_TRANSLATE(" references."));
        } catch (const std::exception &error) {
          Status(error.what());
        }
      }
      break;
    case kCopyResultsReport:
      if (!busy && copyReport->IsEnabled() && m->GetInt64("serial", -1) == serial) {
        try {
          PutClipboardText(results->ResultsReport(shownCriteria.GetString("root", ""), reportStatus,
                                                  shownCriteria.GetString("secondRoot", ""),
                                                  groupReport->Value() == B_CONTROL_ON));
          Status(reportStatus + B_TRANSLATE(" Report copied."));
        } catch (const std::exception &e) {
          Status(e.what());
        }
      }
      break;
    case kSearchBegin:
      if (!busy || m->GetInt64("serial", -1) != serial)
        break;
      if (m->GetInt64("revision", -1) <= resultRevision)
        break;
      resultRevision = m->GetInt64("revision", -1);
      receivedRows = {};
      initial = m->GetBool("initial", false);
      pending.clear();
      break;
    case kHit: {
      if (!busy || m->GetInt64("serial", -1) != serial)
        break;
      if (resultRevision == 0 || m->GetInt64("revision", -1) != resultRevision)
        break;
      receivedRows.Read(*m, "hit", [&](const BMessage &item) {
        SearchHit hit{item.GetString("path", ""), item.GetInt64("device", -1),
                      item.GetInt64("node", -1)};
        if (hit.path.empty() || hit.path[0] != '/' || hit.device < 0 ||
            hit.node < 0) {
          receivedRows.failed = true;
          return;
        }
        if (initial && !hasSnapshot)
          results->Add(hit);
        else
          pending.push_back(hit);
      });
      if (initial && !hasSnapshot)
        Status(B_TRANSLATE("Searching: ") + std::to_string(results->CountRows()) +
               B_TRANSLATE(" results. Snapshot in progress."));
      break;
    }
    case kFinished: {
      if (!busy || m->GetInt64("serial", -1) != serial)
        break;
      if (m->GetInt64("revision", -1) != resultRevision)
        break;
      const auto issue = SearchSnapshotIssue(*m, receivedRows);
      const bool updating = m->GetBool("live", false);
      if (issue.empty()) {
        if (!initial || hasSnapshot) {
          results->Reconcile(pending);
          BMessenger(this).SendMessage(kSearchResultPicked);
        }
        hasSnapshot = true;
      }
      pending.clear();
      Busy(updating);
      if (!updating && issue.empty() && results->CountRows() > 0) {
        auto action = std::make_unique<BMessage>(kSaveResultCollection);
        if (action->AddInt64("serial", serial) == B_OK) {
          saveCollection->SetMessage(action.release());
          saveCollection->SetEnabled(true);
        }
      }
      const std::string state = !issue.empty()
          ? (hasSnapshot ? B_TRANSLATE("Stale: showing the last complete snapshot") : B_TRANSLATE("Incomplete search"))
          : (updating ? B_TRANSLATE("Live") : B_TRANSLATE("Complete snapshot"));
      std::string indexStatus;
      if (m->HasInt64("indexRuledOut"))
        indexStatus = B_TRANSLATE(" Content index ruled out ") + std::to_string(m->GetInt64("indexRuledOut", 0)) +
                      B_TRANSLATE("; indexed ") + std::to_string(m->GetInt64("indexBuilt", 0)) + ".";
      if (m->HasInt64("odtExtractions"))
        indexStatus += B_TRANSLATE(" ODT extractions: ") + std::to_string(m->GetInt64("odtExtractions", 0)) + ".";
      SetReportStatus(state + B_TRANSLATE(": ") + std::to_string(results->CountRows()) +
                      B_TRANSLATE(" results; ") + std::to_string(m->GetInt64("visited", 0)) +
                      B_TRANSLATE(" examined; ") + std::to_string(m->GetInt64("skipped", 0)) +
                      B_TRANSLATE(" skipped.") + indexStatus + (issue.empty() ? "" : " " + issue));
      break;
    }
    case kSearchResultPicked: {
      const auto *hit = results->SelectedHit();
      const bool any = results->CurrentSelection() != nullptr;
      const std::string displayPath = hit ? DisplayPathBytes(hit->path) : "";
      selected->SetText(hit ? displayPath.c_str() : any ? B_TRANSLATE("Multiple results selected") : "");
      selected->SetToolTip(displayPath.c_str());
      preview->SetEnabled(any);
      show->SetEnabled(hit != nullptr);
      break;
    }
    case kPreviewAttributes: {
      auto hits = results->SelectedHits();
      if (!hits.empty())
        OpenAttributePreview(std::move(hits));
      break;
    }
    case kOpenSearchList: {
      auto criteria = Criteria();
      if (!ValidateFilters(criteria))
        break;
      SavedSearch query{name->Text(), criteria,
                        criteria.predicate && live->Value() == B_CONTROL_ON};
      BMessage request(kOpenSearchList);
      if (!query.WriteTo(request)) {
        Status(B_TRANSLATE("Could not prepare complete search criteria."));
        break;
      }
      request.AddInt32("pane", pane);
      owner.SendMessage(&request);
      break;
    }
    case kShowSearchResult: {
      const auto *hit = results->SelectedHit();
      if (hit)
        results->ShowOriginal(*hit);
      break;
    }
    case B_COLORS_UPDATED:
      BGroupView::MessageReceived(m);
      results->UpdateColors();
      break;
    default:
      BGroupView::MessageReceived(m);
      break;
    }
  }
};

class SearchWindow : public BWindow {
  SearchView *content;
public:
  SearchWindow(BMessenger target, int32 which, const char *path,
               const BMessage &store)
      : BWindow(BRect(90, 90, 1000, 720), B_TRANSLATE("Listi: Find files"), B_TITLED_WINDOW,
                B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS) {
    content = new SearchView(target, which, path, store, false);
    BLayoutBuilder::Group<>(this, B_VERTICAL, 0).Add(content);
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(kStop));
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    BMessenger(content).SendMessage(kSearch);
  }

  void MessageReceived(BMessage *message) override {
    // Preserve the window messenger contract for callers outside Smiðja.
    switch (message->what) {
    case kFindSimilar:
    case kSearch:
      Activate();
      // fall through
    case kSearchStore:
    case kStart:
    case kStop:
      content->MessageReceived(message);
      break;
    default:
      BWindow::MessageReceived(message);
    }
  }
};
} // namespace

BView *CreatePanelSearch(BMessenger owner, int32 pane, const char *root,
                         const BMessage &store) {
  return new SearchView(owner, pane, root, store, true);
}

BMessenger OpenFileSearch(BMessenger owner, int32 pane, const char *root,
                          const BMessage &store) {
  auto window = new SearchWindow(owner, pane, root, store);
  BMessenger result(window);
  window->Show();
  return result;
}
