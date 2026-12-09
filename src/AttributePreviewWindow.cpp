// SPDX-License-Identifier: MIT
#include "AttributePreviewWindow.h"
#include "AdaptiveColumnList.h"
#include "ColumnRows.h"
#include "FileProperties.h"
#include "ReadWorker.h"
#include "UnavailableVolume.h"
#include <Button.h>
#include <ColumnTypes.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <fs_attr.h>
#include <Window.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AttributePreviewWindow"


namespace Listi {
namespace {
constexpr uint32 kPreview = 'atpv', kChanged = 'atch', kReady = 'atrd',
                 kApply = 'atap', kApplied = 'atdn';
std::atomic<unsigned> activeWrites{0};

std::string DisplayValue(type_code type, const std::string &text) {
  if (type != B_STRING_TYPE)
    return text;
  std::string quoted = "\"";
  for (char c : text) {
    switch (c) {
    case '\n': quoted += "\\n"; break;
    case '\r': quoted += "\\r"; break;
    case '\t': quoted += "\\t"; break;
    case '"': case '\\': quoted += '\\'; [[fallthrough]];
    default: quoted += c;
    }
  }
  return quoted + '"';
}

struct Observation {
  std::string current, note;
  std::optional<FileAttribute> old;
  // Keep eligible nodes pinned until Apply or discard, including absent attrs.
  std::unique_ptr<PropertySession> session;
  bool applied = false;
};
struct Delivery {
  std::atomic<bool> cancelled{false};
  std::mutex lock;
  std::vector<Observation> rows;
  std::string name, value;
  type_code type;
};

class PreviewReader : public ReadWorker {
public:
  PreviewReader(std::shared_ptr<const std::vector<SearchHit>> hits,
                std::shared_ptr<Delivery> result,
                BMessenger target)
      : ReadWorker("search attribute preview"), hits(std::move(hits)),
        result(std::move(result)), target(target) {}
  void MessageReceived(BMessage *message) override {
    if (message->what != kPreview) {
      ReadWorker::MessageReceived(message);
      return;
    }
    std::vector<Observation> rows;
    rows.reserve(hits->size());
    for (const auto &hit : *hits) {
      if (result->cancelled)
        return;
      Observation row;
      try {
        if (InterruptedVolumes().ContainsResolved(hit.path))
          throw std::runtime_error(kUnavailableVolumeText);
        auto session = std::make_unique<PropertySession>(hit.path);
        bool writableKind = false;
        auto old = session->Inspect(result->name, hit.device, hit.node, &writableKind);
        if (!old) {
          row.current = "(missing)";
          row.note = "Not present";
        } else {
          row.current = AttributeTypeName(old->type) + ": " +
              (old->editable ? DisplayValue(old->type, old->text) : old->text);
          if (old->type != result->type)
            row.note = "Type conflict; no conversion";
          else if (!old->editable)
            row.note = "Value is inspection only";
          else
            row.note = "Same type";
        }
        if (!writableKind)
          row.note = "Link or special file; inspection only";
        else if (!old || (old->editable && old->type == result->type)) {
          row.session = std::move(session);
          row.old = std::move(old);
        }
      } catch (const std::exception &error) {
        row.current = "(unavailable)";
        row.note = error.what();
      }
      rows.push_back(std::move(row));
    }
    {
      std::lock_guard<std::mutex> guard(result->lock);
      result->rows = std::move(rows);
    }
    target.SendMessage(kReady);
  }
private:
  std::shared_ptr<const std::vector<SearchHit>> hits;
  std::shared_ptr<Delivery> result;
  BMessenger target;
};

class PreviewWindow : public BWindow {
public:
  explicit PreviewWindow(std::vector<SearchHit> selection)
      : BWindow(BRect(100, 90, 1050, 540), B_TRANSLATE("Preview search attributes"),
                B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
        hits(std::make_shared<const std::vector<SearchHit>>(std::move(selection))) {
    name = new BTextControl("preview attribute name", B_TRANSLATE("Name:"), "", nullptr);
    value = new BTextControl("preview attribute value", B_TRANSLATE("Proposed value:"), "", nullptr);
    name->TextView()->SetMaxBytes(B_ATTR_NAME_LENGTH - 1);
    value->TextView()->SetMaxBytes(4096);
    name->SetModificationMessage(new BMessage(kChanged));
    value->SetModificationMessage(new BMessage(kChanged));
    types = new BPopUpMenu("preview types");
    types->SetRadioMode(true);
    for (auto type : EditableAttributeTypes) {
      auto pick = new BMessage(kChanged);
      pick->AddInt32("type", type);
      types->AddItem(new BMenuItem(AttributeTypeName(type).c_str(), pick));
    }
    types->ItemAt(0)->SetMarked(true);
    typeField = new BMenuField("preview attribute type", B_TRANSLATE("Type:"), types);
    table = new AdaptiveColumnList("attribute preview rows", B_WILL_DRAW | B_NAVIGABLE, B_FANCY_BORDER);
    table->SetSortingEnabled(false);
    for (const char *label : {"Selected result", "Type and value at preview", "Proposed type and value", "Status"})
      table->AddColumn(new BStringColumn(label, 230, 90, 32767, B_TRUNCATE_MIDDLE), table->CountColumns());
    status = new BStringView("preview attribute status", "");
    preview = new BButton("read attribute preview", B_TRANSLATE("Preview"), new BMessage(kPreview));
    apply = new BButton("apply attribute preview", B_TRANSLATE("Apply to eligible results"), new BMessage(kApply));
    close = new BButton("cancel attribute preview", B_TRANSLATE("Cancel"), new BMessage(B_QUIT_REQUESTED));
    BLayoutBuilder::Group<>(this, B_VERTICAL, 6)
        .SetInsets(B_USE_WINDOW_INSETS)
        .AddGroup(B_HORIZONTAL, 6).Add(name).Add(typeField).End()
        .Add(value).Add(table).Add(status)
        .AddGroup(B_HORIZONTAL, 6).AddGlue().Add(preview)
          .Add(apply).Add(close).End();
    types->SetTargetForItems(this);
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    Reset();
  }
  ~PreviewWindow() override {
    if (result)
      result->cancelled = true;
    RetireReadWorker(reader);
    if (writer.joinable()) {
      writer.join();
      --activeWrites;
    }
  }
  bool QuitRequested() override { return !writer.joinable(); }
  void MessageReceived(BMessage *message) override {
    switch (message->what) {
    case kChanged:
      if (!reader && !writer.joinable()) Reset();
      break;
    case kPreview:
      if (!reader && !writer.joinable()) Start();
      break;
    case kReady:
      if (reader) Finish();
      break;
    case kApply:
      if (!reader && !writer.joinable() && apply->IsEnabled()) Apply();
      break;
    case kApplied:
      if (writer.joinable()) {
        writer.join();
        --activeWrites;
        Present(true);
      }
      break;
    default: BWindow::MessageReceived(message);
    }
  }
private:
  std::shared_ptr<const std::vector<SearchHit>> hits;
  std::shared_ptr<Delivery> result;
  ReadWorker *reader = nullptr;
  std::thread writer;
  std::string proposed;
  BTextControl *name, *value;
  BPopUpMenu *types;
  BMenuField *typeField;
  BColumnListView *table;
  BButton *preview, *apply, *close;
  BStringView *status;
  void Controls(bool enabled) {
    name->SetEnabled(enabled);
    value->SetEnabled(enabled);
    preview->SetEnabled(enabled);
    typeField->SetEnabled(enabled);
  }
  void Reset() {
    result.reset();
    apply->SetEnabled(false);
    close->SetLabel(B_TRANSLATE("Cancel"));
    ClearColumnRows(*table);
    status->SetText((std::to_string(hits->size()) + " selected. Preview before applying changes.").c_str());
  }
  void Start() {
    Reset();
    try {
      ValidateAttributeName(name->Text());
      auto type = type_code(types->FindMarked()->Message()->GetInt32("type", 0));
      EncodeAttribute(type, value->Text());
      proposed = AttributeTypeName(type) + ": " + DisplayValue(type, value->Text());
      result = std::make_shared<Delivery>();
      result->name = name->Text();
      result->type = type;
      result->value = value->Text();
      reader = new PreviewReader(hits, result, BMessenger(this));
      if (!StartReadWorker(reader) || reader->PostMessage(kPreview) != B_OK)
        throw std::runtime_error("Could not start reading attributes.");
      Controls(false);
      status->SetText(B_TRANSLATE("Reading selected results…"));
    } catch (const std::exception &error) {
      RetireReadWorker(reader);
      status->SetText(error.what());
    }
  }
  bool MatchesRequest() const {
    return result && result->name == name->Text() && result->value == value->Text() &&
           result->type == type_code(types->FindMarked()->Message()->GetInt32("type", 0));
  }
  void Finish() {
    RetireReadWorker(reader);
    if (!MatchesRequest()) {
      Controls(true);
      Reset();
      return;
    }
    Present(false);
  }
  void Apply() {
    if (!MatchesRequest()) {
      Reset();
      return;
    }
    try {
      writer = std::thread([plan = result, selection = hits, target = BMessenger(this)] {
        for (size_t i = 0; i < plan->rows.size(); ++i) {
          auto &row = plan->rows[i];
          if (!row.session) continue;
          try {
            if (InterruptedVolumes().ContainsResolved((*selection)[i].path))
              throw std::runtime_error(kUnavailableVolumeText);
            row.session->Save(row.old ? &*row.old : nullptr, plan->name, plan->type, plan->value);
            row.applied = true;
            row.note = "Applied and verified";
          } catch (const std::exception &error) {
            row.note = error.what(); // Includes the recovery path for an uncertain write.
          }
          row.session.reset();
        }
        target.SendMessage(kApplied);
      });
      ++activeWrites;
      Controls(false);
      apply->SetEnabled(false);
      close->SetEnabled(false);
      status->SetText(B_TRANSLATE("Applying previewed changes…"));
    } catch (const std::exception &error) {
      status->SetText(error.what());
    }
  }
  void Present(bool afterApply) {
    std::lock_guard<std::mutex> guard(result->lock);
    ClearColumnRows(*table);
    size_t eligible = 0, applied = 0;
    for (size_t i = 0; i < result->rows.size(); ++i) {
      const auto &observation = result->rows[i];
      eligible += observation.session != nullptr;
      applied += observation.applied;
      auto row = new BRow;
      row->SetField(new BStringField((*hits)[i].path.c_str()), 0);
      row->SetField(new BStringField(observation.current.c_str()), 1);
      row->SetField(new BStringField(proposed.c_str()), 2);
      row->SetField(new BStringField(observation.note.c_str()), 3);
      table->AddRow(row);
    }
    Controls(true);
    close->SetEnabled(true);
    apply->SetEnabled(!afterApply && eligible != 0);
    if (afterApply) {
      close->SetLabel(B_TRANSLATE("Close"));
      status->SetText(("Applied and verified: " + std::to_string(applied) + " of " +
                       std::to_string(hits->size()) + " selected. See each row for the outcome.").c_str());
    } else {
      status->SetText((std::to_string(eligible) + " of " + std::to_string(hits->size()) +
                       " eligible. No files changed.").c_str());
    }
  }
};
}
bool SearchAttributeWriteBusy() { return activeWrites.load() != 0; }
void OpenAttributePreview(std::vector<SearchHit> hits) {
  (new PreviewWindow(std::move(hits)))->Show();
}
}
