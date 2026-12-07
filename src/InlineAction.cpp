// SPDX-License-Identifier: MIT
#include "InlineAction.h"
#include "Common.h"
#include "NamedEntry.h"
#include "RenameDate.h"
#include "JobSnapshot.h"
#include <CheckBox.h>
#include "MainWindow.h"
#include "AdaptiveScrollView.h"
#include <StringView.h>
#include "ConnectionView.h"
#include "ExplicitSubmit.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <TextControl.h>
#include <TextView.h>
#include "ThemeTextView.h"
#include <string>
#include <utility>
namespace {
constexpr uint32 kAccept = 'iacc', kAlternate = 'ialt', kCancel = 'iccl',
                 kClosed = 'ican', kChoice = 'ichc', kThird = 'i3rd', kDatePreview = 'irdp';
}
InlineAction::InlineAction(BMessenger receiver, std::function<void()> beforeOpen)
    : BGroupView(B_VERTICAL, 5), target(receiver),
      beforeOpen(std::move(beforeOpen)) {}
BMessage InlineAction::Event(uint32 what) const {
  BMessage message(what);
  message.AddInt64("question", serial);
  return message;
}
void InlineAction::Close() {
  if (!pending)
    return;
  pending = false;
  ++serial;
  Hide();
  name = nullptr;
  nameHint = nullptr;
  expandDate = nullptr;
  expandCapture = nullptr;
  captureDate.reset();
  datePreview = nullptr;
  options = nullptr;
  choicePreview = {};
  choiceText = nullptr;
  choiceAccept = nullptr;
  previewedOption = -1;
  result.MakeEmpty();
  // Destroy connection password controls immediately, not on the next prompt.
  while (auto child = ChildAt(0)) {
    RemoveChild(child);
    delete child;
  }
}
void InlineAction::FocusQuestion() {
  if (!pending)
    return;
  if (auto *address = FindView("network address"))
    address->MakeFocus(true);
  else if (name)
    name->MakeFocus(true);
  else if (auto *cancel = FindView("Cancel"))
    cancel->MakeFocus(true);
}
bool InlineAction::Ask(const char *text, const char *button,
                       const BMessage &accepted, const char *initial,
                       const char *alternative, const char *third,
                       const std::vector<std::string> &choices, ChoicePreview preview) {
  if (pending) {
    FocusQuestion();
    return false;
  }
  if (beforeOpen)
    beforeOpen();
  ++serial;
  result = accepted;
  auto explanation = new ThemeTextView("question", B_PANEL_BACKGROUND_COLOR,
                                       B_PANEL_TEXT_COLOR);
  explanation->SetText(text);
  explanation->SetToolTip(text);
  explanation->MakeEditable(false);
  explanation->MakeSelectable(false);
  explanation->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
  explanation->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
  explanation->SetHighUIColor(B_PANEL_TEXT_COLOR);
  explanation->SetExplicitMinSize(BSize(300, 35));
  explanation->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 75));
  choicePreview = std::move(preview);
  if (choicePreview) {
    choiceText = explanation;
    auto *scroll = new Listi::AdaptiveScrollView("output names", explanation, false);
    scroll->SetExplicitMinSize(BSize(300, 70));
    scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 125));
    AddChild(scroll);
  } else if (accepted.HasString("preview") && accepted.HasMessage("restoreTarget")) {
    auto *scroll = new Listi::AdaptiveScrollView("restore destinations", explanation, false);
    scroll->SetExplicitMinSize(BSize(300, 58));
    scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 100));
    AddChild(scroll);
  } else
    AddChild(explanation);
  if (initial) {
    name = new BTextControl("Name:", initial, nullptr);
    AddChild(name);
    name->SetTarget(this);
    name->TextView()->AddFilter(
        new Listi::ExplicitSubmit(BMessenger(this), Event(kAccept)));
  }
  if (name && result.HasString("newEntryIn")) {
    nameHint = new BStringView(
        "name hint",
        "Choose an unused name. Existing entries are never replaced.");
    nameHint->SetExplicitMinSize(BSize(200, B_SIZE_UNSET));
    nameHint->SetTruncation(B_TRUNCATE_END);
    AddChild(nameHint);
  }
  if (name && result.HasString("renameDate")) {
    expandDate = new BCheckBox("expand rename date",
        "Expand {mtime} in name (file modification date, YYYY-MM-DD)",
        new BMessage(Event(kDatePreview)));
    AddChild(expandDate);
    expandDate->SetTarget(this);
    expandCapture = new BCheckBox("expand capture date",
        "Expand {exifdate} in name (JPEG capture date, DateTimeOriginal)",
        new BMessage(Event(kDatePreview)));
    AddChild(expandCapture);
    expandCapture->SetTarget(this);
    name->SetModificationMessage(new BMessage(Event(kDatePreview)));
    datePreview = new BStringView("date name preview", "");
    datePreview->SetExplicitMinSize(BSize(200, B_SIZE_UNSET));
    datePreview->SetTruncation(B_TRUNCATE_MIDDLE);
    AddChild(datePreview);
    UpdateDatePreview();
  }
  if (!choices.empty()) {
    options = new BPopUpMenu("Output formats");
    for (const auto &choice : choices) {
      auto item = new BMenuItem(choice.c_str(), choicePreview ? new BMessage(Event(kChoice)) : nullptr);
      options->AddItem(item);
      item->SetTarget(this);
    }
    options->ItemAt(0)->SetMarked(true);
    AddChild(new BMenuField("output format", "Format:", options));
  }
  auto cancel = new BButton("Cancel", "Cancel", new BMessage(Event(kCancel)));
  auto buttons = new BGroupView(B_HORIZONTAL, 8);
  BLayoutBuilder::Group<>(buttons, B_HORIZONTAL, 8)
      .AddGlue()
      .Add(cancel);
  if (button) {
    auto accept = new BButton(button, new BMessage(Event(kAccept)));
    buttons->AddChild(accept);
    accept->SetTarget(this);
    if (choicePreview) choiceAccept = accept;
  }
  if (alternative) {
    auto alternate = new BButton(alternative, new BMessage(Event(kAlternate)));
    buttons->AddChild(alternate);
    alternate->SetTarget(this);
  }
  if (third) {
    auto extra = new BButton(third, new BMessage(Event(kThird)));
    buttons->AddChild(extra);
    extra->SetTarget(this);
  }
  AddChild(buttons);
  cancel->SetTarget(this);
  pending = true;
  if (choicePreview) UpdateChoicePreview();
  Show();
  if (name) {
    name->MakeFocus(true);
    name->TextView()->SelectAll();
  } else {
    cancel->MakeFocus(true);
  }
  return true;
}
bool InlineAction::Connect(BMessenger pane) {
  if (pending) {
    FocusQuestion();
    return false;
  }
  if (beforeOpen)
    beforeOpen();
  ++serial;
  AddChild(CreateConnectionView(pane, BMessenger(this), Event(kCancel)));
  pending = true;
  Show();
  return true;
}
std::string InlineAction::ProposedName() {
  std::string value = name->Text();
  if (expandDate->Value() == B_CONTROL_ON)
    value = Listi::ExpandRenameDate(value, result.GetString("renameDate", ""));
  if (expandCapture->Value() == B_CONTROL_ON && value.find("{exifdate}") != std::string::npos) {
    if (!captureDate)
      captureDate = Listi::ReadRenameCaptureDate(Listi::DecodeJob(result));
    value = Listi::ExpandCaptureDate(value, *captureDate);
  }
  return value;
}
void InlineAction::UpdateDatePreview() {
  std::string hint;
  try {
    hint = "New name: " + ProposedName();
  } catch (const std::runtime_error &error) {
    hint = error.what();
  }
  datePreview->SetText(hint.c_str());
  datePreview->SetToolTip(hint.c_str());
}
void InlineAction::UpdateChoicePreview() {
  previewedOption = options->IndexOf(options->FindMarked());
  std::string text;
  bool allowed = false;
  try {
    allowed = choicePreview(previewedOption, text);
  } catch (const std::exception &e) {
    text = e.what();
  }
  choiceText->SetText(text.c_str());
  choiceText->ScrollTo(0, 0);
  choiceText->Parent()->InvalidateLayout();
  choiceAccept->SetEnabled(allowed);
}
void InlineAction::MessageReceived(BMessage *message) {
  if (message->what == kChoice) {
    if (choicePreview && message->GetInt64("question", -1) == serial)
      UpdateChoicePreview();
    return;
  }
  if (message->what == kDatePreview) {
    if (datePreview && message->GetInt64("question", -1) == serial)
      UpdateDatePreview();
    return;
  }
  if (message->what != kAccept && message->what != kAlternate &&
      message->what != kThird && message->what != kCancel) {
    BGroupView::MessageReceived(message);
    return;
  }
  if (!pending || message->GetInt64("question", -1) != serial)
    return;
  if (message->what == kAccept && choicePreview) {
    const auto shown = previewedOption;
    UpdateChoicePreview();
    if (!choiceAccept->IsEnabled() || shown != previewedOption) return;
  }
  BMessage accepted(result);
  if (message->what != kCancel) {
    if (name) {
      std::string value = name->Text();
      if (datePreview) {
        try {
          value = ProposedName();
          if (value != name->Text()) {
            Listi::ValidateNewEntryName(result.GetString("destinationFolder", ""), value);
            const std::string pattern = name->Text();
            if (expandDate->Value() && pattern.find("{mtime}") != std::string::npos)
              Listi::RequireJobField(accepted.AddBool("usedRenameDate", true));
            if (expandCapture->Value() && pattern.find("{exifdate}") != std::string::npos)
              Listi::RequireJobField(accepted.AddString("usedCaptureDate", captureDate->c_str()));
          }
        } catch (const std::exception &error) {
          datePreview->SetText(error.what());
          datePreview->SetToolTip(error.what());
          return;
        }
      }
      if (nameHint) {
        try {
          Listi::ValidateNewEntryName(result.GetString("newEntryIn", ""),
                                      value);
        } catch (const std::exception &e) {
          nameHint->SetText(e.what());
          nameHint->SetToolTip(e.what());
          name->MakeFocus(true);
          return;
        }
      }
      if (value.empty() || (result.what != kFolderLayoutNamed && !result.GetBool("placeLabel", false) &&
                            (value == "." || value == ".." ||
                             value.find('/') != std::string::npos))) {
        name->SetToolTip("Enter one file or folder name, without a slash");
        return;
      }
      if (accepted.AddString("name", value.c_str()) != B_OK) {
        PostMainWindowNotice("Cannot prepare the confirmation. Nothing was submitted.");
        return;
      }
    }
    const int32 which = message->what == kThird ? 3 : message->what == kAlternate ? 2 : 1;
    if ((options && accepted.AddInt32("option", options->IndexOf(options->FindMarked())) != B_OK) ||
        accepted.AddInt32("which", which) != B_OK) {
      PostMainWindowNotice("Cannot prepare the confirmation. Nothing was submitted.");
      return;
    }
  }
  BMessage closed = Event(kInlineClosed);
  Close();
  // No queued close event may cancel an unrelated later question.
  if (message->what != kCancel && accepted.what != kClosed)
    target.SendMessage(&accepted);
  target.SendMessage(&closed);
}
