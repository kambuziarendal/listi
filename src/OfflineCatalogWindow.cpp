// SPDX-License-Identifier: MIT
#include "OfflineCatalog.h"
#include "CatalogNameChanges.h"
#include <Alert.h>
#include "DisplayPathBytes.h"
#include "MessageStore.h"
#include "ReadWorker.h"
#include <Button.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <Messenger.h>
#include <Path.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "OfflineCatalogWindow"


namespace Listi {
namespace {
constexpr uint32 kCapture = 'ofcp', kFind = 'offd', kDone = 'ofdn', kCheck = 'ofck',
                 kChecked = 'ofcd', kRefresh = 'ofrf', kRaise = 'ofrs';
bool AddSource(BMessage &m, const CatalogSource &source) {
  return m.AddString("root", source.root.c_str()) == B_OK &&
         m.AddInt64("device", source.device) == B_OK && m.AddInt64("node", source.node) == B_OK &&
         m.AddInt64("created", source.created) == B_OK && m.AddInt32("nanos", source.nanos) == B_OK &&
         m.AddString("volume_key", source.volumeKey.c_str()) == B_OK;
}

CatalogSource MessageSource(const BMessage &m) {
  return {m.GetString("root", ""), m.GetInt64("device", -1), m.GetInt64("node", -1),
          m.GetInt64("created", 0), m.GetInt32("nanos", 0), m.GetString("volume_key", "")};
}

struct CaptureResult {
  std::atomic<bool> closed{false}, ready{false};
  OfflineCatalog catalog;
  std::string error;
};

class CatalogReader : public ReadWorker {
  BMessenger window;
  std::shared_ptr<CaptureResult> result;
public:
  CatalogReader(BMessenger target, std::shared_ptr<CaptureResult> capture)
      : ReadWorker("offline catalog reader"), window(target), result(std::move(capture)) {}
  void MessageReceived(BMessage *m) override {
    if (m->what == kCapture || m->what == kRefresh) {
      try {
        result->error.clear();
        const auto expected = MessageSource(*m);
        const bool refreshing = m->what == kRefresh;
        result->catalog = OfflineCatalog::Capture(refreshing ? expected.root : m->GetString("folder", ""),
            [&] { return !result->closed.load(); }, refreshing ? &expected : nullptr);
      } catch (const std::exception &e) {
        result->error = e.what();
      }
      result->ready.store(true);
      if (!result->closed.load()) window.SendMessage(kDone);
    } else if (m->what == kCheck) {
      const auto source = MessageSource(*m);
      BMessage checked(kChecked);
      checked.AddBool("present", source.SourcePresent());
      checked.AddInt64("serial", m->GetInt64("serial", -1));
      window.SendMessage(&checked);
    } else ReadWorker::MessageReceived(m);
  }
};

class CatalogWindow : public BWindow {
  BTextControl *folder, *name, *companion;
  BButton *capture, *refresh, *find;
  BStringView *status, *origin;
  BTextView *results;
  std::string file, count;
  OfflineCatalog catalog;
  std::shared_ptr<CaptureResult> result = std::make_shared<CaptureResult>();
  ReadWorker *reader = nullptr;
  int64 serial = 0;
  bool capturing = false, reviewingRefresh = false;

  void UpdateButtons() {
    capture->SetLabel(catalog.root.empty() ? "Catalog folder" : "Replace catalog");
    capture->SetEnabled(reader && !file.empty() && !capturing);
    refresh->SetEnabled(reader && !catalog.root.empty() && !file.empty() && !capturing);
    find->SetEnabled(!catalog.root.empty() && !capturing);
  }
  void Lookup() {
    if (catalog.root.empty() || capturing) return;
    ++serial;
    const bool paired = companion->Text()[0] != 0;
    std::vector<std::string> hits;
    try {
      hits = paired ? catalog.PairedNames(name->Text(), companion->Text()) : catalog.Matches(name->Text());
    } catch (const std::invalid_argument &error) {
      results->SetText("");
      count.clear();
      status->SetText(error.what());
      return;
    }
    std::string text;
    constexpr size_t displayLimit = 200;
    for (size_t i = 0; i < hits.size() && i < displayLimit; ++i)
      text += DisplayPathBytes(hits[i]) + "\n";
    results->SetText(text.c_str());
    count = std::to_string(hits.size()) + (hits.size() == 1 ? " match." : " matches.");
    if (paired) count += " Exact names recorded in the same folder; contents not verified.";
    if (hits.size() > displayLimit) count += " Showing the first 200.";
    origin->SetText(("Last known paths from " + DisplayPathBytes(catalog.root)).c_str());
    status->SetText(("Catalog snapshot: source not checked. " + count).c_str());
    if (!reader) return;
    BMessage check(kCheck);
    if (check.AddInt64("serial", serial) == B_OK && AddSource(check, catalog))
      reader->PostMessage(&check);
  }
public:
  explicit CatalogWindow(const char *initial)
      : BWindow(BRect(0, 0, 690, 375), B_TRANSLATE("Offline file catalog"), B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS) {
    folder = new BTextControl("catalog source", B_TRANSLATE("Source folder:"), initial[0] == '/' ? initial : "", nullptr);
    capture = new BButton("catalog folder", B_TRANSLATE("Catalog folder"), new BMessage(kCapture));
    refresh = new BButton("refresh catalog", B_TRANSLATE("Refresh catalog"), new BMessage(kRefresh));
    name = new BTextControl("catalog query", B_TRANSLATE("Name:"), "", new BMessage(kFind));
    name->SetToolTip(B_TRANSLATE("Substring search, or an exact name when a companion is entered."));
    companion = new BTextControl("catalog companion", B_TRANSLATE("Second name (optional):"), "", new BMessage(kFind));
    companion->SetToolTip(B_TRANSLATE("With two names, find exact, case-sensitive pairs in the same recorded folder."));
    find = new BButton("search catalog", B_TRANSLATE("Search catalog"), new BMessage(kFind));
    origin = new BStringView("origin", B_TRANSLATE("Last known paths"));
    origin->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
    status = new BStringView("catalog status", B_TRANSLATE("No saved catalog."));
    results = new BTextView("catalog results");
    results->MakeEditable(false);
    BLayoutBuilder::Group<>(this, B_VERTICAL)
        .SetInsets(B_USE_DEFAULT_SPACING)
        .AddGroup(B_HORIZONTAL).Add(folder).Add(capture).End()
        .AddGroup(B_HORIZONTAL).Add(name).Add(find).Add(refresh).End()
        .Add(companion)
        .Add(origin).Add(new BScrollView("scroll", results, 0, false, true)).Add(status);
    reader = new CatalogReader(BMessenger(this), result);
    if (!StartReadWorker(reader)) status->SetText(B_TRANSLATE("Could not start the catalog reader."));
    try {
      BPath path;
      if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK ||
          path.Append("Listi_offline_catalog") != B_OK)
        throw std::runtime_error("Cannot locate the catalog settings.");
      catalog = OfflineCatalog::Read(path.Path());
      file = path.Path();
      Lookup();
    } catch (const std::exception &e) {
      status->SetText(e.what());
    }
    UpdateButtons();
    CenterOnScreen();
  }
  ~CatalogWindow() override {
    result->closed.store(true);
    RetireReadWorker(reader);
  }
  void MessageReceived(BMessage *m) override {
    switch (m->what) {
    case kRaise: Activate(); return;
    case kFind: Lookup(); return;
    case kCapture:
    case kRefresh: {
      const bool refreshing = m->what == kRefresh;
      if (!(refreshing ? refresh : capture)->IsEnabled()) return;
      BMessage scan(m->what);
      const bool prepared = refreshing ? AddSource(scan, catalog)
                                       : scan.AddString("folder", folder->Text()) == B_OK;
      if (!prepared || reader->PostMessage(&scan) != B_OK) {
        status->SetText(B_TRANSLATE("Could not start the catalog scan."));
        return;
      }
      ++serial;
      reviewingRefresh = refreshing;
      capturing = true;
      UpdateButtons();
      status->SetText(B_TRANSLATE("Cataloging filenames…"));
      return;
    }
    case kDone:
      if (!capturing || !result->ready.exchange(false)) return;
      capturing = false;
      try {
        if (!result->error.empty()) throw std::runtime_error(result->error);
        const auto changes = reviewingRefresh ? CatalogNameChanges(catalog.names, result->catalog.names) : std::string();
        result->catalog.Save(file);
        catalog = std::move(result->catalog);
        Lookup();
        if (reviewingRefresh)
          (new BAlert("Catalog refresh", changes.c_str(), B_TRANSLATE("Close")))->Go(nullptr);
      } catch (const SettingsReplacedError &e) {
        catalog = std::move(result->catalog);
        Lookup();
        ++serial;
        status->SetText(e.what());
      } catch (const std::exception &e) {
        status->SetText(e.what());
      }
      UpdateButtons();
      return;
    case kChecked:
      if (m->GetInt64("serial", -1) == serial) {
        const char *state = m->GetBool("present", false) ? "Source folder present; snapshot only. "
                                                        : "Offline: source folder unavailable. ";
        status->SetText((state + count).c_str());
      }
      return;
    default: BWindow::MessageReceived(m);
    }
  }
};
}

void OpenOfflineCatalog(const char *initialFolder) {
  // All main windows share one catalog and one writer.
  static std::mutex lock;
  static BMessenger window;
  std::lock_guard<std::mutex> guard(lock);
  if (window.IsValid() && window.SendMessage(kRaise) == B_OK) return;
  auto *view = new CatalogWindow(initialFolder);
  window = BMessenger(view);
  view->Show();
}
}
