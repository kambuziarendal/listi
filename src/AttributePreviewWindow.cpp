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

namespace Listi {
namespace {
constexpr uint32 kPreview = 'atpv', kChanged = 'atch', kReady = 'atrd';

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
};
struct Delivery {
  std::atomic<bool> cancelled{false};
  std::mutex lock;
  std::vector<Observation> rows;
};

class PreviewReader : public ReadWorker {
public:
  PreviewReader(std::shared_ptr<const std::vector<SearchHit>> hits,
                std::string name, type_code type, std::shared_ptr<Delivery> result,
                BMessenger target)
      : ReadWorker("search attribute preview"), hits(std::move(hits)),
        name(std::move(name)), type(type), result(std::move(result)), target(target) {}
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
        auto old = PropertySession(hit.path).Inspect(name, hit.device, hit.node);
        if (!old) {
          row.current = "(missing)";
          row.note = "Not present";
        } else {
          row.current = AttributeTypeName(old->type) + ": " +
              (old->editable ? DisplayValue(old->type, old->text) : old->text);
          if (old->type != type)
            row.note = "Type conflict; no conversion";
          else if (!old->editable)
            row.note = "Value is inspection only";
          else
            row.note = "Same type";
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
  std::string name;
  type_code type;
  std::shared_ptr<Delivery> result;
  BMessenger target;
};

class PreviewWindow : public BWindow {
public:
  explicit PreviewWindow(std::vector<SearchHit> selection)
      : BWindow(BRect(100, 90, 1050, 540), "Preview search attributes",
                B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
        hits(std::make_shared<const std::vector<SearchHit>>(std::move(selection))) {
    name = new BTextControl("preview attribute name", "Name:", "", nullptr);
    value = new BTextControl("preview attribute value", "Proposed value:", "", nullptr);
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
    typeField = new BMenuField("preview attribute type", "Type:", types);
    table = new AdaptiveColumnList("attribute preview rows", B_WILL_DRAW | B_NAVIGABLE, B_FANCY_BORDER);
    table->SetSortingEnabled(false);
    for (const char *label : {"Selected result", "Current type and value", "Proposed type and value", "Status"})
      table->AddColumn(new BStringColumn(label, 230, 90, 32767, B_TRUNCATE_MIDDLE), table->CountColumns());
    status = new BStringView("preview attribute status", "");
    preview = new BButton("read attribute preview", "Preview", new BMessage(kPreview));
    BLayoutBuilder::Group<>(this, B_VERTICAL, 6)
        .SetInsets(B_USE_WINDOW_INSETS)
        .AddGroup(B_HORIZONTAL, 6).Add(name).Add(typeField).End()
        .Add(value).Add(table).Add(status)
        .AddGroup(B_HORIZONTAL, 6).AddGlue().Add(preview)
          .Add(new BButton("cancel attribute preview", "Cancel", new BMessage(B_QUIT_REQUESTED))).End();
    types->SetTargetForItems(this);
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    Reset();
  }
  ~PreviewWindow() override {
    if (result)
      result->cancelled = true;
    RetireReadWorker(reader);
  }
  void MessageReceived(BMessage *message) override {
    switch (message->what) {
    case kChanged:
      if (!reader) Reset();
      break;
    case kPreview:
      if (!reader) Start();
      break;
    case kReady:
      if (reader) Finish();
      break;
    default: BWindow::MessageReceived(message);
    }
  }
private:
  std::shared_ptr<const std::vector<SearchHit>> hits;
  std::shared_ptr<Delivery> result;
  ReadWorker *reader = nullptr;
  std::string proposed;
  BTextControl *name, *value;
  BPopUpMenu *types;
  BMenuField *typeField;
  BColumnListView *table;
  BButton *preview;
  BStringView *status;
  void Controls(bool enabled) {
    name->SetEnabled(enabled);
    value->SetEnabled(enabled);
    preview->SetEnabled(enabled);
    typeField->SetEnabled(enabled);
  }
  void Reset() {
    ClearColumnRows(*table);
    status->SetText((std::to_string(hits->size()) + " selected. Preview only; no files are changed.").c_str());
  }
  void Start() {
    Reset();
    try {
      ValidateAttributeName(name->Text());
      auto type = type_code(types->FindMarked()->Message()->GetInt32("type", 0));
      EncodeAttribute(type, value->Text());
      proposed = AttributeTypeName(type) + ": " + DisplayValue(type, value->Text());
      result = std::make_shared<Delivery>();
      reader = new PreviewReader(hits, name->Text(), type, result, BMessenger(this));
      if (!StartReadWorker(reader) || reader->PostMessage(kPreview) != B_OK)
        throw std::runtime_error("Could not start reading attributes.");
      Controls(false);
      status->SetText("Reading selected results…");
    } catch (const std::exception &error) {
      RetireReadWorker(reader);
      status->SetText(error.what());
    }
  }
  void Finish() {
    RetireReadWorker(reader);
    std::lock_guard<std::mutex> guard(result->lock);
    for (size_t i = 0; i < result->rows.size(); ++i) {
      const auto &observation = result->rows[i];
      auto row = new BRow;
      row->SetField(new BStringField((*hits)[i].path.c_str()), 0);
      row->SetField(new BStringField(observation.current.c_str()), 1);
      row->SetField(new BStringField(proposed.c_str()), 2);
      row->SetField(new BStringField(observation.note.c_str()), 3);
      table->AddRow(row);
    }
    Controls(true);
    status->SetText((std::to_string(result->rows.size()) + " results inspected. No files changed.").c_str());
  }
};
}
void OpenAttributePreview(std::vector<SearchHit> hits) {
  (new PreviewWindow(std::move(hits)))->Show();
}
}
