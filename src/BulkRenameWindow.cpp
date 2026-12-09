// SPDX-License-Identifier: MIT
#include "ColumnRows.h"
#include "BulkRenameWindow.h"
#include "BulkRename.h"
#include "BulkRenameRecipes.h"
#include "RenameReferences.h"
#include "JobSnapshot.h"
#include "NamedEntry.h"
#include "ClipboardLock.h"
#include "Common.h"
#include <Application.h>
#include <Clipboard.h>
#include <Button.h>
#include <CheckBox.h>
#include "AdaptiveColumnList.h"
#include <ColumnTypes.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <String.h>
#include <StringView.h>
#include <StorageDefs.h>
#include <TextControl.h>
#include <Window.h>
#include <charconv>
#include <cstring>
#include <string_view>
#include <stdexcept>
#include <string>
#include <vector>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "BulkRenameWindow"


namespace {
constexpr uint32 kOptionsChanged = 'broc', kPreview = 'brpv', kApply = 'brap',
                 kSelectRow = 'brsr', kSetName = 'brsn', kResetName = 'brrn',
                 kPasteNames = 'brps', kReferences = 'brrf',
                 kRowNameChanged = 'brne', kTagMode = 'brtm',
                 kSaveRecipe = 'brsv', kLoadRecipe = 'brld',
                 kLoadNamedRecipe = 'brln', kRenameRecipe = 'brrc';

std::string RecipeFile(const char *leaf) {
  BPath path;
  if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK ||
      path.Append(leaf) != B_OK)
    throw std::runtime_error("Cannot find user settings.");
  return path.Path();
}

unsigned Number(const BTextControl *field, const char *error) {
  unsigned value;
  const char *begin = field->Text(), *end = begin + strlen(begin);
  const auto parsed = std::from_chars(begin, end, value);
  if (parsed.ec != std::errc() || parsed.ptr != end)
    throw std::runtime_error(error);
  return value;
}

std::vector<std::string> ParsePastedNames(const void *data, ssize_t length,
                                          size_t expected) {
  if (!data || length < 0)
    throw std::runtime_error("The clipboard has no plain-text names.");
  std::string_view text(static_cast<const char *>(data), size_t(length));
  std::vector<std::string> names;
  while (!text.empty() && names.size() < expected) {
    const size_t newline = text.substr(0, B_FILE_NAME_LENGTH + 1).find('\n');
    auto line = text.substr(0, newline);
    if (newline != text.npos && !line.empty() && line.back() == '\r')
      line.remove_suffix(1);
    if (line.size() >= B_FILE_NAME_LENGTH)
      throw std::runtime_error("That name is too long. Use fewer characters.");
    names.emplace_back(line);
    Listi::ValidateEntryLeaf(names.back());
    if (newline == text.npos)
      text = {};
    else
      text.remove_prefix(newline + 1);
  }
  if (!text.empty() || names.size() != expected)
    throw std::runtime_error("Paste one name per selected row, in displayed order.");
  return names;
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
  BButton *pasteNames, *references;
  BTextControl *search, *replacement, *prefix, *suffix, *start, *digits;
  BCheckBox *number, *expandDate, *expandCapture, *fromTags, *regex;
  BTextControl *musicTemplate, *recipeName;
  BButton *loadNamedRecipe, *renameRecipe;
  std::optional<Listi::NamedRenameRecipe> loadedRecipe;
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
      hint->SetText(B_TRANSLATE("Template fields: {track}, {title}, {artist}, {album}. Type {{ or }} for a literal brace. File extensions are kept."));
    else if (regex->Value() == B_CONTROL_ON)
      hint->SetText(B_TRANSLATE("Regex is case-sensitive. Use $1 to $9 for groups and $$ for a dollar sign."));
    else
      hint->SetText(B_TRANSLATE("Replacements are case-sensitive. File extensions are kept."));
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

  BCheckBox *keepRowNames;

  void RestoreRules(const Listi::BulkRenameOptions &rules) {
    if (keepRowNames->Value() == B_CONTROL_ON) {
      if (HasPendingName())
        throw std::runtime_error("Set or reset the edited row name before loading a recipe.");
      if (!overrides.empty() && (FromTags() || rules.musicTemplate))
        throw std::runtime_error("Row names cannot be combined with a music template. Uncheck Keep row names to replace them.");
    } else {
      overrides.clear();
    }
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

  void SelectRecipe(std::optional<Listi::NamedRenameRecipe> selected) {
    loadedRecipe = std::move(selected);
    renameRecipe->SetEnabled(loadedRecipe.has_value());
    recipeName->SetText(loadedRecipe ? loadedRecipe->name.c_str() : "");
  }

  void LoadNamedRecipe() {
    const auto recipes = Listi::LoadNamedRenameRecipes(RecipeFile("Listi_rename_recipes"));
    if (recipes.empty())
      throw std::runtime_error("No named rename recipes.");

    BPopUpMenu choices("Named recipes", false, false);
    for (const auto &[name, rules] : recipes)
      choices.AddItem(new BMenuItem(name.c_str(), nullptr));
    const auto anchor = loadNamedRecipe->Bounds().LeftBottom();
    if (const auto *selected = choices.Go(loadNamedRecipe->ConvertToScreen(anchor),
                                          false, true, false)) {
      const auto item = recipes.find(selected->Label());
      RestoreRules(item->second);
      SelectRecipe(Listi::NamedRenameRecipe{item->first, item->second});
      recipeStatus->SetText(B_TRANSLATE("Recipe loaded. Review the new preview."));
    }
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

  void PasteNames() {
    if (FromTags()) {
      status->SetText(B_TRANSLATE("Switch off Rename from tags before pasting names."));
      return;
    }
    if (HasPendingName()) {
      status->SetText(B_TRANSLATE("Set or discard the selected row edit before pasting names."));
      return;
    }
    if (submitted || !HasCurrentPreview() ||
        frozen.sources.size() != preview.rows.size()) {
      status->SetText(B_TRANSLATE("Update the ordinary preview before pasting names."));
      return;
    }

    std::vector<std::string> names;
    try {
      Listi::ClipboardLock lock(be_clipboard);
      const BMessage *contents = be_clipboard->Data();
      const void *data = nullptr;
      ssize_t length = 0;
      if (!contents || contents->FindData("text/plain", B_MIME_TYPE, &data, &length) != B_OK)
        throw std::runtime_error("The clipboard has no plain-text names.");
      names = ParsePastedNames(data, length, frozen.sources.size());
    } catch (const std::runtime_error &error) {
      status->SetText(error.what());
      return;
    }

    // Build the complete replacement before touching the live overrides.
    decltype(overrides) next;
    for (size_t i = 0; i < names.size(); ++i)
      next[frozen.sources[i]] = std::move(names[i]);
    overrides.swap(next);
    Render(SelectedRow());
  }

  void UpdateStatus() {
    const bool current = HasCurrentPreview();
    const bool pending = HasPendingName();
    pasteNames->SetEnabled(!submitted && !FromTags() && !pending && current &&
                           frozen.sources.size() == preview.rows.size());
    const bool ready = !submitted && current && !pending && preview.HasValidChanges();
    apply->SetEnabled(ready);
    references->SetEnabled(ready);
    if (!preview.error.empty()) {
      status->SetText(preview.error.c_str());
    } else if (!current) {
      status->SetText(B_TRANSLATE("Update the preview to check the new names."));
    } else if (pending) {
      status->SetText(B_TRANSLATE("Click Set name to include the edit in the preview."));
    } else {
      BString summary;
      summary << int32(preview.changed) << B_TRANSLATE(" name changes");
      if (preview.blocked)
        summary << ", " << int32(preview.blocked) << B_TRANSLATE(" blocked rows");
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
      : BWindow(BRect(130, 120, 930, 650), B_TRANSLATE("Listi: Bulk rename"),
                B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
        frozen(std::move(job)), owner(target), overrides(frozen.bulkNames) {
    search = Field("Find:");
    replacement = Field("Replace with:");
    regex = new BCheckBox("rename-regex", B_TRANSLATE("Regular expression"),
                          new BMessage(kOptionsChanged));
    prefix = Field("Prefix:");
    suffix = Field("Suffix:");
    start = Field("Start at:", "1");
    digits = Field("Minimum digits:", "1");
    fromTags = new BCheckBox("rename-from-tags", B_TRANSLATE("Rename from tags"), new BMessage(kTagMode));
    musicTemplate = new BTextControl("music-template", B_TRANSLATE("Template:"), "{track} - {title}", nullptr);
    musicTemplate->SetModificationMessage(new BMessage(kOptionsChanged));
    expandDate = new BCheckBox("expand rename date",
        B_TRANSLATE("Expand {mtime} in prefix and suffix (file modification date, YYYY-MM-DD)"),
        new BMessage(kOptionsChanged));
    expandCapture = new BCheckBox("expand capture date",
        B_TRANSLATE("Expand {exifdate} in prefix and suffix (JPEG capture date, DateTimeOriginal)"),
        new BMessage(kOptionsChanged));
    number = new BCheckBox(B_TRANSLATE("Add number"), new BMessage(kOptionsChanged));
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
    rowName = new BTextControl("row-name", B_TRANSLATE("Selected new name:"), "", nullptr);
    rowName->SetModificationMessage(new BMessage(kRowNameChanged));
    setName = new BButton("set-row-name", B_TRANSLATE("Set name"), new BMessage(kSetName));
    pasteNames = new BButton("paste-names", B_TRANSLATE("Paste names…"), new BMessage(kPasteNames));
    resetName = new BButton("reset-row-name", B_TRANSLATE("Use rules"),
                            new BMessage(kResetName));
    hint = new BStringView("rename hint", "");
    status = new BStringView("rename status", "");
    keepRowNames = new BCheckBox("keep recipe row names", B_TRANSLATE("Keep row names when loading a recipe"), nullptr);
    keepRowNames->SetValue(B_CONTROL_OFF);
    recipeName = new BTextControl("recipe-name", B_TRANSLATE("Recipe name:"), "", nullptr);
    loadNamedRecipe = new BButton("load-named-recipe", B_TRANSLATE("Load named…"),
                                  new BMessage(kLoadNamedRecipe));
    renameRecipe = new BButton("rename-recipe", B_TRANSLATE("Rename recipe"), new BMessage(kRenameRecipe));
    renameRecipe->SetEnabled(false);
    recipeStatus = new BStringView("recipe status", B_TRANSLATE("Leave the name blank for the quick recipe."));
    references = new BButton("review references", B_TRANSLATE("Review folder references…"), new BMessage(kReferences));
    apply = new BButton("apply-rename", B_TRANSLATE("Apply rename"), new BMessage(kApply));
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
            .Add(recipeName)
            .Add(new BButton("save-recipe", B_TRANSLATE("Save recipe"), new BMessage(kSaveRecipe)))
            .Add(new BButton("load-recipe", B_TRANSLATE("Load quick recipe"), new BMessage(kLoadRecipe)))
            .Add(loadNamedRecipe)
            .Add(renameRecipe)
        .End()
        .Add(keepRowNames)
        .Add(recipeStatus)
        .Add(hint)
        .Add(rows, 1)
        .AddGroup(B_HORIZONTAL, 8)
            .Add(rowName)
            .Add(setName)
            .Add(resetName)
            .Add(pasteNames)
        .End()
        .Add(status)
        .Add(new BStringView("rename storage",
            B_TRANSLATE("On BFS, files are copied to new nodes. Allow time and free space for the batch.")))
        .AddGroup(B_HORIZONTAL, 8)
            .Add(new BButton("update-preview", B_TRANSLATE("Update preview"),
                             new BMessage(kPreview)))
            .Add(references)
            .AddGlue()
            .Add(new BButton("close-rename", B_TRANSLATE("Close"), new BMessage(B_QUIT_REQUESTED)))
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
    case kReferences:
      if (!submitted && HasCurrentPreview() && !HasPendingName() && preview.HasValidChanges())
        Listi::ShowRenameReferences(preview);
      break;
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
        const auto rules = Options();
        if (*recipeName->Text()) {
          SelectRecipe(Listi::SaveNamedRenameRecipe(RecipeFile("Listi_rename_recipes"),
              recipeName->Text(), rules, loadedRecipe ? &*loadedRecipe : nullptr));
        } else {
          Listi::SaveRenameRecipe(RecipeFile("Listi_rename_recipe"), rules);
          SelectRecipe(std::nullopt);
        }
        recipeStatus->SetText(B_TRANSLATE("Rules saved. Files are unchanged."));
      } catch (const std::runtime_error &error) {
        recipeStatus->SetText(error.what());
      }
      break;
    case kLoadRecipe:
      try {
        const auto rules = Listi::LoadRenameRecipe(RecipeFile("Listi_rename_recipe"));
        RestoreRules(rules);
        SelectRecipe(std::nullopt);
        recipeStatus->SetText(B_TRANSLATE("Recipe loaded. Review the new preview."));
      } catch (const std::runtime_error &error) {
        recipeStatus->SetText(error.what());
      }
      break;
    case kLoadNamedRecipe:
      try {
        LoadNamedRecipe();
      } catch (const std::runtime_error &error) {
        recipeStatus->SetText(error.what());
      }
      break;
    case kRenameRecipe:
      if (loadedRecipe) {
        try {
          const auto oldName = loadedRecipe->name;
          SelectRecipe(Listi::RenameNamedRecipe(RecipeFile("Listi_rename_recipes"),
              *loadedRecipe, recipeName->Text()));
          recipeStatus->SetText(oldName == loadedRecipe->name
                                   ? B_TRANSLATE("Recipe name is unchanged.")
                                   : B_TRANSLATE("Recipe renamed. Rules and files are unchanged."));
        } catch (const std::runtime_error &error) {
          recipeStatus->SetText(error.what());
        }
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
    case kPasteNames:
      PasteNames();
      break;
    case kApply: {
      if (submitted || !HasCurrentPreview() || HasPendingName() || !preview.HasValidChanges())
        break;
      try {
        auto request = Listi::EncodeJob(preview.job, kBulkRenameAccepted);
        Listi::RequireJobField(request.AddMessenger("renameDialog", BMessenger(this)));
        if (owner.SendMessage(&request) != B_OK) {
          status->SetText(B_TRANSLATE("The main window is no longer available. Nothing was queued."));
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
