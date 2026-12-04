// SPDX-License-Identifier: MIT
#include "ColumnRows.h"
#include "BulkRenameWindow.h"
#include "BulkRename.h"
#include "BoundedNameRegex.h"
#include "JobSnapshot.h"
#include "MessageStore.h"
#include "StoredFields.h"
#include "Common.h"
#include <Button.h>
#include <CheckBox.h>
#include "AdaptiveColumnList.h"
#include <ColumnTypes.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <Path.h>
#include <String.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <charconv>
#include <cstring>
#include <stdexcept>

namespace {
constexpr uint32 kOptionsChanged = 'broc', kPreview = 'brpv', kApply = 'brap',
                 kSelectRow = 'brsr', kSetName = 'brsn', kResetName = 'brrn',
                 kRowNameChanged = 'brne', kTagMode = 'brtm',
                 kSaveRecipe = 'brsv', kLoadRecipe = 'brld',
                 kRecipeFormat = 'br01';

std::string RecipeFile() {
  BPath path;
  if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK ||
      path.Append("Listi_rename_recipe") != B_OK)
    throw std::runtime_error("Cannot find user settings.");
  return path.Path();
}

void SaveRecipe(const Listi::BulkRenameOptions &rules) {
  if (rules.number && (rules.digits < 1 || rules.digits > 9))
    throw std::runtime_error("Number width must be from 1 to 9.");
  if (rules.musicTemplate && rules.musicTemplate->empty())
    throw std::runtime_error("Enter a music name template.");

  if (rules.regex && !rules.search.empty()) {
    const Listi::BoundedNameRegex pattern(rules.search);
    if (!pattern.Error().empty())
      throw std::runtime_error("Invalid regular expression: " + pattern.Error());
  }

  using Listi::CheckStoredField;
  BMessage message(kRecipeFormat);
  CheckStoredField(message.AddString("find", rules.search.c_str()));
  CheckStoredField(message.AddString("replace", rules.replacement.c_str()));
  if (rules.regex)
    CheckStoredField(message.AddBool("regex", true));
  CheckStoredField(message.AddString("prefix", rules.prefix.c_str()));
  CheckStoredField(message.AddString("suffix", rules.suffix.c_str()));
  CheckStoredField(message.AddBool("number", rules.number));
  CheckStoredField(message.AddBool("mtime", rules.expandDate));
  CheckStoredField(message.AddBool("exifdate", rules.expandCapture));
  CheckStoredField(message.AddUInt32("start", rules.start));
  CheckStoredField(message.AddUInt32("digits", rules.digits));
  CheckStoredField(message.AddBool("fromTags", rules.musicTemplate.has_value()));
  CheckStoredField(message.AddString("template", rules.musicTemplate.value_or("").c_str()));
  Listi::SaveMessageStore(RecipeFile(), message);
}

Listi::BulkRenameOptions LoadRecipe() {
  const auto message = Listi::LoadMessageStore(RecipeFile(), true);
  if (message.what == 'none')
    throw std::runtime_error("No saved rename recipe.");

  Listi::BulkRenameOptions rules;
  const char *find, *replace, *prefix, *suffix, *musicTemplate;
  bool fromTags;
  bool regex = false;
  const auto regexStatus = message.FindBool("regex", &regex);
  if (message.what != kRecipeFormat ||
      (regexStatus != B_NAME_NOT_FOUND && regexStatus != B_OK) ||
      message.FindString("find", &find) != B_OK ||
      message.FindString("replace", &replace) != B_OK ||
      message.FindString("prefix", &prefix) != B_OK ||
      message.FindString("suffix", &suffix) != B_OK ||
      message.FindString("template", &musicTemplate) != B_OK ||
      message.FindBool("fromTags", &fromTags) != B_OK ||
      message.FindBool("number", &rules.number) != B_OK ||
      message.FindBool("mtime", &rules.expandDate) != B_OK ||
      message.FindBool("exifdate", &rules.expandCapture) != B_OK ||
      message.FindUInt32("start", &rules.start) != B_OK ||
      message.FindUInt32("digits", &rules.digits) != B_OK ||
      rules.digits < 1 || rules.digits > 9 ||
      (fromTags && !*musicTemplate))
    throw std::runtime_error("Invalid rename recipe.");

  rules.regex = regexStatus == B_OK && regex;
  rules.search = find;
  rules.replacement = replace;
  rules.prefix = prefix;
  rules.suffix = suffix;
  if (fromTags)
    rules.musicTemplate = musicTemplate;
  return rules;
}

unsigned Number(const BTextControl *field, const char *error) {
  unsigned value;
  const char *begin = field->Text(), *end = begin + strlen(begin);
  const auto parsed = std::from_chars(begin, end, value);
  if (parsed.ec != std::errc() || parsed.ptr != end)
    throw std::runtime_error(error);
  return value;
}

class BulkRenameWindow : public BWindow {
  const Listi::Job frozen;
  const BMessenger owner;
  bool submitted = false;
  Listi::BulkRenameOptions previewOptions;
  Listi::BulkRenamePreview preview;
  std::map<std::string, std::string> overrides;
  BTextControl *rowName;
  BButton *setName, *resetName, *apply;
  BTextControl *search, *replacement, *prefix, *suffix, *start, *digits;
  BCheckBox *number, *expandDate, *expandCapture, *fromTags, *regex;
  BTextControl *musicTemplate;
  BColumnListView *rows;
  BStringView *status, *hint, *recipeStatus;
  int32 editedRow = -1;
  bool previewInvalidated = false;

  BTextControl *Field(const char *label, const char *initial = "") {
    auto field = new BTextControl(label, label, initial, nullptr);
    field->SetModificationMessage(new BMessage(kOptionsChanged));
    return field;
  }

  bool FromTags() const { return fromTags->Value() == B_CONTROL_ON; }

  void UpdateRuleControls() {
    const bool tags = FromTags();
    for (auto field : {search, replacement, prefix, suffix})
      field->SetEnabled(!tags);
    regex->SetEnabled(!tags);
    expandDate->SetEnabled(!tags);
    expandCapture->SetEnabled(!tags);
    number->SetEnabled(!tags);
    start->SetEnabled(!tags && number->Value() == B_CONTROL_ON);
    digits->SetEnabled(start->IsEnabled());
    musicTemplate->SetEnabled(tags);
    if (tags)
      hint->SetText("Template fields: {track}, {title}, {artist}, {album}. File extensions are kept.");
    else if (regex->Value() == B_CONTROL_ON)
      hint->SetText("Regex is case-sensitive. Use $1 to $9 for groups and $$ for a dollar sign.");
    else
      hint->SetText("Replacements are case-sensitive. File extensions are kept.");
  }

  Listi::BulkRenameOptions Options() const {
    Listi::BulkRenameOptions options;
    if (FromTags()) {
      options.musicTemplate = musicTemplate->Text();
      return options;
    }
    options.regex = regex->Value() == B_CONTROL_ON;
    options.search = search->Text();
    options.replacement = replacement->Text();
    options.prefix = prefix->Text();
    options.suffix = suffix->Text();
    options.expandCapture = expandCapture->Value() == B_CONTROL_ON;
    options.expandDate = expandDate->Value() == B_CONTROL_ON;
    options.number = number->Value() == B_CONTROL_ON;
    options.overrides = overrides;
    if (options.number) {
      options.start = Number(start, "Enter a nonnegative starting number.");
      options.digits = Number(digits, "Enter a number width from 1 to 9.");
    }
    return options;
  }

  void RestoreRules(const Listi::BulkRenameOptions &rules) {
    overrides.clear();
    regex->SetValue(rules.regex ? B_CONTROL_ON : B_CONTROL_OFF);
    search->SetText(rules.search.c_str());
    replacement->SetText(rules.replacement.c_str());
    prefix->SetText(rules.prefix.c_str());
    suffix->SetText(rules.suffix.c_str());
    number->SetValue(rules.number ? B_CONTROL_ON : B_CONTROL_OFF);
    expandDate->SetValue(rules.expandDate ? B_CONTROL_ON : B_CONTROL_OFF);
    expandCapture->SetValue(rules.expandCapture ? B_CONTROL_ON : B_CONTROL_OFF);
    start->SetText(std::to_string(rules.start).c_str());
    digits->SetText(std::to_string(rules.digits).c_str());
    fromTags->SetValue(rules.musicTemplate ? B_CONTROL_ON : B_CONTROL_OFF);
    musicTemplate->SetText(rules.musicTemplate.value_or("{track} - {title}").c_str());
    UpdateRuleControls();
    Render();
  }

  bool HasCurrentPreview() const {
    if (previewInvalidated)
      return false;
    try {
      const auto current = Options();
      return current.musicTemplate == previewOptions.musicTemplate &&
             current.prefix == previewOptions.prefix &&
             current.suffix == previewOptions.suffix &&
             current.regex == previewOptions.regex &&
             current.search == previewOptions.search &&
             current.replacement == previewOptions.replacement &&
             current.expandCapture == previewOptions.expandCapture &&
             current.expandDate == previewOptions.expandDate &&
             current.number == previewOptions.number &&
             current.start == previewOptions.start &&
             current.digits == previewOptions.digits &&
             current.overrides == previewOptions.overrides;
    } catch (const std::runtime_error &) {
      return false;
    }
  }

  int32 SelectedRow() const {
    auto *selected = rows->CurrentSelection();
    return selected ? rows->IndexOf(selected) : -1;
  }

  void UpdateRowEditor() {
    editedRow = SelectedRow();
    const bool selected = editedRow >= 0 && size_t(editedRow) < preview.rows.size();
    rowName->SetText(selected ? preview.rows[editedRow].after.c_str() : "");
    const bool editable = selected && !FromTags();
    rowName->SetEnabled(editable);
    setName->SetEnabled(editable);
    resetName->SetEnabled(editable &&
                          overrides.count(frozen.sources[editedRow]));
  }

  bool HasPendingName() const {
    return editedRow >= 0 && size_t(editedRow) < preview.rows.size() &&
           preview.rows[editedRow].after != rowName->Text();
  }

  void UpdateStatus() {
    const bool current = HasCurrentPreview();
    const bool pending = HasPendingName();
    apply->SetEnabled(!submitted && current && !pending && preview.HasValidChanges());
    if (!preview.error.empty()) {
      status->SetText(preview.error.c_str());
    } else if (!current) {
      status->SetText("Update the preview to check the new names.");
    } else if (pending) {
      status->SetText("Click Set name to include the edit in the preview.");
    } else {
      BString summary;
      summary << int32(preview.changed) << " name changes";
      if (preview.blocked)
        summary << ", " << int32(preview.blocked) << " blocked rows";
      status->SetText(summary.String());
    }
  }

  void Render(int32 selected = -1) {
    Listi::ClearColumnRows(*rows);
    preview = {};
    previewInvalidated = false;
    try {
      previewOptions = Options();
      preview = Listi::PreviewBulkRename(frozen, previewOptions);
    } catch (const std::runtime_error &error) {
      preview.error = error.what();
    }
    for (const auto &entry : preview.rows) {
      auto row = new BRow();
      row->SetField(new BStringField(entry.before.c_str()), 0);
      row->SetField(new BStringField(entry.after.c_str()), 1);
      row->SetField(new BStringField(
                        !entry.error.empty() ? entry.error.c_str()
                        : entry.before == entry.after ? "Unchanged"
                                                     : "Valid name"),
                    2);
      rows->AddRow(row);
    }
    if (selected >= 0 && size_t(selected) < preview.rows.size())
      rows->SetFocusRow(rows->RowAt(selected), true);
    UpdateRowEditor();
    UpdateStatus();
  }

public:
  BulkRenameWindow(Listi::Job job, BMessenger target)
      : BWindow(BRect(130, 120, 930, 650), "Listi: Bulk rename",
                B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
        frozen(std::move(job)), owner(target) {
    search = Field("Find:");
    replacement = Field("Replace with:");
    regex = new BCheckBox("rename-regex", "Regular expression",
                          new BMessage(kOptionsChanged));
    prefix = Field("Prefix:");
    suffix = Field("Suffix:");
    start = Field("Start at:", "1");
    digits = Field("Minimum digits:", "1");
    fromTags = new BCheckBox("rename-from-tags", "Rename from tags", new BMessage(kTagMode));
    musicTemplate = new BTextControl("music-template", "Template:", "{track} - {title}", nullptr);
    musicTemplate->SetModificationMessage(new BMessage(kOptionsChanged));
    expandDate = new BCheckBox("expand rename date",
        "Expand {mtime} in prefix and suffix (file modification date, YYYY-MM-DD)",
        new BMessage(kOptionsChanged));
    expandCapture = new BCheckBox("expand capture date",
        "Expand {exifdate} in prefix and suffix (JPEG capture date, DateTimeOriginal)",
        new BMessage(kOptionsChanged));
    number = new BCheckBox("Add number", new BMessage(kOptionsChanged));
    rows = new Listi::AdaptiveColumnList("rename preview", B_WILL_DRAW | B_NAVIGABLE,
                               B_FANCY_BORDER);
    rows->AddColumn(
        new BStringColumn("Current name", 215, 100, 1000, B_TRUNCATE_MIDDLE), 0);
    rows->AddColumn(
        new BStringColumn("New name", 215, 100, 1000, B_TRUNCATE_MIDDLE), 1);
    rows->AddColumn(
        new BStringColumn("Status", 325, 100, 1200, B_TRUNCATE_END), 2);
    rows->SetSortingEnabled(false);
    rows->SetSelectionMode(B_SINGLE_SELECTION_LIST);
    rows->SetSelectionMessage(new BMessage(kSelectRow));
    rows->SetTarget(this);
    rows->SetExplicitMinSize(BSize(630, 200));
    rowName = new BTextControl("row-name", "Selected new name:", "", nullptr);
    rowName->SetModificationMessage(new BMessage(kRowNameChanged));
    setName = new BButton("set-row-name", "Set name", new BMessage(kSetName));
    resetName = new BButton("reset-row-name", "Use rules",
                            new BMessage(kResetName));
    hint = new BStringView("rename hint", "");
    status = new BStringView("rename status", "");
    recipeStatus = new BStringView("recipe status", "One recipe; rules only.");
    apply = new BButton("apply-rename", "Apply rename", new BMessage(kApply));
    apply->SetEnabled(false);
    BLayoutBuilder::Group<>(this, B_VERTICAL, 8)
        .SetInsets(10)
        .Add(new BStringView("rename folder", frozen.destinationFolder.c_str()))
        .AddGroup(B_HORIZONTAL, 10)
            .Add(search)
            .Add(replacement)
            .Add(regex)
        .End()
        .AddGroup(B_HORIZONTAL, 10)
            .Add(prefix)
            .Add(suffix)
        .End()
        .AddGroup(B_HORIZONTAL, 10)
            .Add(number)
            .Add(start)
            .Add(digits)
        .End()
        .Add(expandDate)
        .Add(expandCapture)
        .AddGroup(B_HORIZONTAL, 10)
            .Add(fromTags)
            .Add(musicTemplate)
        .End()
        .AddGroup(B_HORIZONTAL, 8)
            .Add(new BButton("save-recipe", "Save recipe", new BMessage(kSaveRecipe)))
            .Add(new BButton("load-recipe", "Load recipe", new BMessage(kLoadRecipe)))
            .Add(recipeStatus)
            .AddGlue()
        .End()
        .Add(hint)
        .Add(rows, 1)
        .AddGroup(B_HORIZONTAL, 8)
            .Add(rowName)
            .Add(setName)
            .Add(resetName)
        .End()
        .Add(status)
        .Add(new BStringView("rename storage",
            "On BFS, files are copied to new nodes. Allow time and free space for the batch."))
        .AddGroup(B_HORIZONTAL, 8)
            .Add(new BButton("update-preview", "Update preview",
                             new BMessage(kPreview)))
            .AddGlue()
            .Add(new BButton("close-rename", "Close", new BMessage(B_QUIT_REQUESTED)))
            .Add(apply)
        .End();
    for (auto field : {search, replacement, prefix, suffix, start, digits, musicTemplate, rowName})
      field->SetTarget(this);
    UpdateRuleControls();
    Render();
    search->MakeFocus();
  }

  void MessageReceived(BMessage *message) override {
    switch (message->what) {
    case kBulkRename:
      Activate();
      break;
    case kTagMode:
      UpdateRuleControls();
      Render();
      break;
    case kOptionsChanged:
      UpdateRuleControls();
      if (!HasCurrentPreview()) {
        previewInvalidated = true;
        preview.error.clear();
        Listi::ClearColumnRows(*rows);
        UpdateRowEditor();
      }
      UpdateStatus();
      break;
    case kSaveRecipe:
      try {
        SaveRecipe(Options());
        recipeStatus->SetText("Rules saved. Files are unchanged.");
      } catch (const std::runtime_error &error) {
        recipeStatus->SetText(error.what());
      }
      break;
    case kLoadRecipe:
      try {
        RestoreRules(LoadRecipe());
        recipeStatus->SetText("Recipe loaded. Review the new preview.");
      } catch (const std::runtime_error &error) {
        recipeStatus->SetText(error.what());
      }
      break;
    case kPreview: {
      // A refresh checks the filesystem again; it does not submit or discard
      // the selected row's text. Only Set name commits that draft.
      const int32 selected = SelectedRow();
      const bool keepDraft = selected == editedRow && HasPendingName();
      const std::string draft = keepDraft ? rowName->Text() : "";
      Render(selected);
      if (keepDraft && editedRow == selected) {
        rowName->SetText(draft.c_str());
        UpdateStatus();
      }
      break;
    }
    case kSelectRow:
      if (editedRow != SelectedRow())
        UpdateRowEditor();
      UpdateStatus();
      break;
    case kRowNameChanged:
      UpdateStatus();
      break;
    case kSetName:
    case kResetName: {
      const auto index = SelectedRow();
      if (!FromTags() && HasCurrentPreview() && index == editedRow && index >= 0 &&
          size_t(index) < preview.rows.size()) {
        const auto &source = frozen.sources[index];
        if (message->what == kSetName)
          overrides[source] = rowName->Text();
        else
          overrides.erase(source);
        Render(index);
      }
      break;
    }
    case kApply: {
      if (submitted || !HasCurrentPreview() || HasPendingName() || !preview.HasValidChanges())
        break;
      try {
        auto request = Listi::EncodeJob(preview.job, kBulkRenameAccepted);
        if (owner.SendMessage(&request) != B_OK) {
          status->SetText("The main window is no longer available. Nothing was queued.");
          break;
        }
        submitted = true;
        apply->SetEnabled(false);
        PostMessage(B_QUIT_REQUESTED);
      } catch (const std::exception &error) {
        status->SetText(error.what());
      }
      break;
    }
    default:
      BWindow::MessageReceived(message);
      break;
    }
  }
};
} // namespace

namespace Listi {
BMessenger OpenBulkRenameWindow(Job job, BMessenger owner) {
  auto window = new BulkRenameWindow(std::move(job), owner);
  BMessenger messenger(window);
  window->Show();
  return messenger;
}
}
